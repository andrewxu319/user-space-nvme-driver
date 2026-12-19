#include "CompletionQueue.h"

#include "utils/types.h"

#include <algorithm>

namespace nvme_driver
{

CompletionQueue::CompletionQueue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector)
    : queue_{ ctrl, qid, depth, doorbell_stride },
    head_{},
    interrupt_vector_{ interrupt_vector },
    phase_{}
{
    assert(1 <= qid && qid <= ctrl.get()->config.ncqa + 1);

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

void CompletionQueue::addSq(SubmissionQueue *sq, PassKey) {
    sqs_.push_back(sq);
}

void CompletionQueue::removeSq(SubmissionQueue *sq, PassKey) {
    sqs_.erase(std::find(sqs_.begin(), sqs_.end(), sq));
}

QueueStatus CompletionQueue::reap()
{
    uint32_t old_head{ head_ };

    while (true) { // TODO (maybe): max reap limit + return code indicating this
        const Cqe* cqe{ &queue_.entries_[head_] };
        if ((*reinterpret_cast<const volatile uint16_t*>(&cqe->cqe_.sfp) & 0x1) != phase_) { // if different
            dma_rmb(); // load barrier

            // TODO: change search to start where the prev search ended
            // loop thru all sq's to find which one matches the request's sqid
            auto it{ std::find_if(sqs_.begin(), sqs_.end(), [cqe](const SubmissionQueue* sq) {
                return sq->queue_.qid_ == cqe->cqe_.sqid;
            } ) };
            if (it != sqs_.end()) [[likely]] {
                (*it)->complete(*cqe);
            }

            if (++head_ == queue_.depth_) [[unlikely]] {
                head_ = 0;
                phase_ ^= 0x1; // flip phase
            }
        } else {
            break;
        }
    }

    if (head_ == old_head) {
        return QueueStatus::Redundant;
    }

    mb();
    *queue_.doorbell_ = head_;

    return QueueStatus::Success;
}

}