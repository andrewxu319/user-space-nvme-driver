#include "SubmissionQueue.h"

#include "driver/CompletionQueue.h"
#include "utils/logging.h"
#include "utils/types.h"

#include <chrono>
#include <cstring>

namespace nvme_driver
{

SubmissionQueue::SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, CompletionQueue& cq)
    : Queue<IoSqe>(ctrl, qid, depth, doorbell_stride),
      cq{ cq },
      in_flight_{ depth - 1 },
      tail_{ },
      published_tail_{ },
      depth_{ depth },
      num_free_{ depth - 1 } {
    assert(1 <= qid && qid <= ctrl.getQueueConfig().nsqa);

    cq.addSq(this, { });
}

std::expected<Cqe, SubmissionQueue::Status> SubmissionQueue::submitIoCmdSync(const IoSqe& cmd, std::chrono::steady_clock::time_point deadline) {
    Request::Handle req_handle{ post(cmd) };
    if (!req_handle) {
        return std::unexpected(Status::Full);
    }
    ringDoorbell();

    Request& req{ *req_handle };

    while (req.state != Request::State::Callback && req.state != Request::State::Zombie) [[unlikely]] { // possible todo: which to short circuit?
        assert(req.state != Request::State::Orphan); // orphan only reachable after req goes out of scope
        cq.reap();
        if (std::chrono::steady_clock::now() >= deadline) [[unlikely]] {
            return std::unexpected(Status::Timeout);
        }
    }

    return req.cqe;
}

std::expected<Request::Handle, SubmissionQueue::Status> SubmissionQueue::submitIoCmdAsync(const IoSqe& cmd, Callback callback, Callback client_callback) {
    Request::Handle req_handle{ post(cmd, callback, client_callback) };
    if (!req_handle) {
        return std::unexpected(Status::Full);
    }
    ringDoorbell();

    return std::move(req_handle);
}

// maybe add have timeouts
uint32_t SubmissionQueue::poll(uint32_t limit) {
    return cq.reap(limit);
}

// nullopt means full. this is the only error condition possible
Request::Handle SubmissionQueue::post(const IoSqe& sqe, Callback callback, Callback client_callback) {
    if (num_free_ == 0) {
        return nullptr;
    }
    auto [req, cid]{ in_flight_.allocate(
        sqe,
        Cqe{ },
        callback,
        client_callback,
        this,
        // std::chrono::steady_clock::now().time_since_epoch(),
        Request::State::InFlight
    ) };
    if (!req) {
        return nullptr;
    }
    req->sqe.setCid(cid);

    num_free_--;

    entries_[tail_] = req->sqe;

    if (++tail_ == depth_) [[unlikely]] {
        tail_ = 0;
    }

    return Request::Handle{ req };
}

void SubmissionQueue::deallocate(Request& req) {
    assert(req.state == Request::State::Zombie // completed successfully, then freed
           || req.state == Request::State::Pending); // abandoned by caller
    // in the orphan and callback cases, complete() deallocates them
    req.state = Request::State::Free;
    in_flight_.deallocate(req.cqe.raw.cid);
}

// true for success. false for redundant
bool SubmissionQueue::ringDoorbell() {
    if (tail_ == published_tail_) {
        return false;
    }

    // memory barrier
    wmb();

    *reinterpret_cast<volatile uint32_t*>(doorbell_) = tail_;
    published_tail_                                  = tail_;

    return true;
}

void SubmissionQueue::complete(const Cqe& cqe) {
    num_free_++;

    uint16_t cid{ cqe.raw.cid };
    Request& req{ in_flight_.get(cid) };

    if (req.state == Request::State::Orphan) {
        in_flight_.deallocate(cid);
        return;
    }

    assert(req.state == Request::State::InFlight);
    req.cqe   = cqe;
    req.state = Request::State::Callback;

    req.callback(req);

    // this check is needed in multithreaded scenarios. request gets orphaned during the callback
    if (req.state == Request::State::Orphan) {
        in_flight_.deallocate(cid);
        return;
    }

    // common path. finished, but not freed by the caller yet
    req.state = Request::State::Zombie;
}

}