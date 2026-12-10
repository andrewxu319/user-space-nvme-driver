#include "CompletionQueue.h"

#include "types.h"

namespace nvme_driver
{

CompletionQueue::CompletionQueue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector)
    : queue_{ ctrl, qid, depth, doorbell_stride },
    head_{},
    interrupt_vector_{ interrupt_vector },
    phase_{}
{
    nvme_cmd cmd{ .create_cq{
        .opcode = NVME_ADMIN_CREATE_CQ,
        .prp1 = queue_.dma_buf_.get()->iova,
        .qid = qid,
        .qsize = static_cast<uint16_t>(depth - 1),
        .qflags = static_cast<uint16_t>(NVME_Q_PC | (interrupt_vector ? NVME_CQ_IEN : 0x0)),
        .iv = interrupt_vector.value_or(0)
    } };
    ctrl.sendAdminCommand(cmd);
}

CompletionQueue::~CompletionQueue() {
    nvme_cmd cmd{
        .delete_q{
            .opcode = NVME_ADMIN_DELETE_CQ,
            .qid = queue_.qid_
        }
    };
    queue_.ctrl_.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate
}

QueueStatus CompletionQueue::reap()
{
    bool reaped{};

    while (true) {
        const Cqe* curr{ static_cast<Cqe*>(queue_.dma_buf_.get()->vaddr) + head_ };
        if ((*reinterpret_cast<const volatile uint16_t*>(&curr->sfp) & 0x1) != phase_) { // if different
            reaped = true;
            if (++head_ == queue_.depth_) [[unlikely]] {
                head_ = 0;
                phase_ ^= 0x1; // flip phase
            }
        } else {
            break;
        }
    }

    if (!reaped) {
        return QueueStatus::Redundant;
    }

    dma_rmb(); // load barrier

    // do more stuff

    mb();
    *queue_.doorbell_ = head_;

    return QueueStatus::Success;
}

}