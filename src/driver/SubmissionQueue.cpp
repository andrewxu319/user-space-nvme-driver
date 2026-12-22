#include "SubmissionQueue.h"

#include "driver/CompletionQueue.h"
#include "utils/logging.h"
#include "utils/types.h"

#include <chrono>
#include <cstring>

namespace nvme_driver
{

SubmissionQueue::SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, CompletionQueue& cq)
    : queue{ ctrl, qid, depth, doorbell_stride },
      cq{ cq },
      in_flight_{ depth - 1 },
      tail_{},
      published_tail_{},
      depth_{ depth },
      occupancy_{} {
    assert(1 <= qid && qid <= ctrl.getQueueConfig().nsqa);

    nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1   = queue.dma_buf.raw.iova,
        .qid    = qid,
        .qsize  = static_cast<uint16_t>(depth - 1),
        .qflags = NVME_Q_PC,
        .cqid   = cq.queue.qid } };
    ctrl.sendAdminCommand(cmd);

    cq.addSq(this, {});
}

SubmissionQueue::~SubmissionQueue() {
    nvme_cmd cmd{
        .delete_q{
            .opcode = NVME_ADMIN_DELETE_SQ,
            .qid    = queue.qid }
    };
    queue.ctrl.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate
}

// nullopt means full. this is the only error condition possible
std::optional<RequestHandle> SubmissionQueue::post(const IoSqe& sqe, Callback callback) {
    if (occupancy_ >= depth_ - 1) {
        return std::nullopt;
    }
    auto [req, cid]{ in_flight_.allocate(
        sqe,
        Cqe{},
        callback,
        this,
        std::chrono::steady_clock::now().time_since_epoch(),
        Request::State::InFlight
    ) };
    if (!req) {
        return std::nullopt;
    }
    req->sqe.setCid(cid);

    occupancy_++;

    queue.entries[tail_] = req->sqe;

    if (++tail_ == queue.depth) [[unlikely]] {
        tail_ = 0;
    }

    return std::optional<RequestHandle>{ std::in_place, *req }; // no rvo for optional. `RequestHandle{ *req }` results in a move
}

// true for success. false for redundant
bool SubmissionQueue::ringDoorbell() {
    if (tail_ == published_tail_) {
        return false;
    }

    // memory barrier
    wmb();

    *reinterpret_cast<volatile uint32_t*>(queue.doorbell) = tail_;
    published_tail_                                       = tail_;

    return true;
}

void SubmissionQueue::deallocate(Request& req) {
    assert(req.state == Request::State::Zombie // completed successfully, then freed
           || req.state == Request::State::Pending); // abandoned by caller
    // in the orphan and callback cases, complete() deallocates them
    req.state = Request::State::Free;
    in_flight_.deallocate(req.cqe.raw.cid);
}

void SubmissionQueue::complete(const Cqe& cqe) {
    occupancy_--;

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