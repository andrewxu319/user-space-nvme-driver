#include "SubmissionQueue.h"

#include "CompletionQueue.h"
#include "utils/logging.h"
#include "utils/types.h"

#include <cstring>

namespace nvme_driver
{

SubmissionQueue::SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, CompletionQueue& cq)
    : queue_{ ctrl, qid, depth, doorbell_stride },
    cq_{ cq },
    in_flight_{ depth - 1 },
    tail_{},
    published_tail_{ depth - 1 },
    depth_{ depth },
    occupancy_{}
{
    assert(1 <= qid && qid <= ctrl.get()->config.nsqa + 1);

    nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1 = queue_.dma_buf_.get()->iova,
        .qid = qid,
        .qsize = static_cast<uint16_t>(depth - 1),
        .qflags = NVME_Q_PC,
        .cqid = cq.queue_.qid_
    } };
    ctrl.sendAdminCommand(cmd);

    cq.addSq(this, {});
}

SubmissionQueue::~SubmissionQueue() {
    nvme_cmd cmd{
        .delete_q{
            .opcode = NVME_ADMIN_DELETE_SQ,
            .qid = queue_.qid_
        }
    };
    queue_.ctrl_.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate
}

std::expected<RequestHandle, QueueStatus> SubmissionQueue::post(const IoSqe& sqe) {
    if (occupancy_ >= depth_ - 1) {
        return std::unexpected(QueueStatus::Full);
    }
    auto [req, cid]{ in_flight_.allocate() };
    if (!req) {
        return std::unexpected(QueueStatus::Full);
    }

    occupancy_++;

    req->sqe = sqe;
    req->sqe.setCid(cid);
    req->sq = this;
    req->state = Request::State::InFlight;

    queue_.entries_[tail_] = req->sqe;

    if (++tail_ == queue_.depth_) [[unlikely]] {
        tail_ = 0;
    }

    return RequestHandle{ *req };
}

QueueStatus SubmissionQueue::ringDoorbell() {
    if (tail_ == published_tail_) {
        return QueueStatus::Redundant;
    }

    // memory barrier
    wmb();

    *reinterpret_cast<volatile uint32_t*>(queue_.doorbell_) = tail_;

    return QueueStatus::Success;
}

void SubmissionQueue::deallocate(Request& req) {
    assert(req.state == Request::State::Pending || req.state == Request::State::Callback);
    req.state = Request::State::Free;
    in_flight_.deallocate(req.cqe.cqe_.cid);
}

void SubmissionQueue::complete(const Cqe& cqe) {
    uint16_t cid{ cqe.cqe_.cid };
    Request& req{ in_flight_.get(cid) };
    
    
    if (req.state == Request::State::Orphan) {
        in_flight_.deallocate(cid);
        return;
    }

    assert(req.state == Request::State::InFlight);
    req.state = Request::State::Callback;
    req.cqe = cqe;
}

}