#include "SubmissionQueue.h"

#include "types.h"

#include <cstring>

namespace nvme_driver
{

SubmissionQueue::SubmissionQueue(NvmeCtrl &ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, uint16_t cqid)
    : queue_{ ctrl, qid, depth, doorbell_stride },
    in_flight_{ depth },
    tail_{},
    published_tail_{ depth - 1 },
    cqid_{ cqid }
{
    nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1 = queue_.dma_buf_.get()->iova,
        .qid = qid,
        .qsize = static_cast<uint16_t>(depth - 1),
        .qflags = NVME_Q_PC,
        .cqid = cqid
    } };
    ctrl.sendAdminCommand(cmd);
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

QueueStatus SubmissionQueue::post(IoSqe& sqe) {
    auto [cmd, cid]{ in_flight_.allocate() };
    if (!cmd) {
        return QueueStatus::Full;
    }

    sqe.sqe_.cid = cid;

    std::memcpy(static_cast<Sqe*>(queue_.dma_buf_.get()->vaddr) + tail_, &sqe.sqe_, sizeof(Sqe));

    if (++tail_ == queue_.depth_) [[unlikely]] {
        tail_ = 0;
    }

    return QueueStatus::Success;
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

void SubmissionQueue::complete(uint16_t cid) {
    in_flight_.deallocate(cid);
}

}