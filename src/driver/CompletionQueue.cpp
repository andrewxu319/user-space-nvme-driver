#include "CompletionQueue.h"

#include "utils/logging.h"
#include "utils/types.h"

#include <algorithm>

namespace nvme_driver
{

CompletionQueue::CompletionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector)
    : Queue<Cqe>(ctrl, qid, depth, doorbell_stride),
      head_{ },
      interrupt_vector_{ interrupt_vector },
      phase_{ }
#ifndef NDEBUG
      ,
      reaping_{ }
#endif
{
    assert(1 <= qid && qid <= ctrl.getQueueConfig().ncqa + 1);
}

void CompletionQueue::addSq(SubmissionQueue* sq, PassKey) {
    logging::checkCondition(sqs_[sq->getQid()] == nullptr);
    sqs_[sq->getQid()] = sq;
}

void CompletionQueue::removeSq(Qid qid, PassKey) {
    logging::checkCondition(sqs_[qid] != nullptr);
    sqs_[qid] = nullptr;
}

uint32_t CompletionQueue::reap(uint32_t limit) {
#ifndef NDEBUG
    // prevent reentrant calls
    if (reaping_) return 0;
    reaping_ = true;
#endif

    uint32_t reaped{ }; // how many entries were reaped
    uint32_t old_head{ head_ };

    while (reaped < limit) { // TODO (maybe): max reap limit + return code indicating this
        const Cqe* cqe{ &entries_[head_] };
        if ((*reinterpret_cast<const volatile uint16_t*>(&cqe->raw.sfp) & 0x1) != phase_) { // if different
            dma_rmb(); // load barrier

            if (++head_ == depth_) [[unlikely]] {
                head_ = 0;
                phase_ ^= 0x1; // flip phase
            }

            reaped++;
            sqs_[cqe->raw.sqid]->complete(*cqe); // no error checking. might be nullptr
        } else {
            break;
        }
    }

    if (reaped == 0) { // no new cqe's since last reap
#ifndef NDEBUG
        reaping_ = false;
#endif
        return 0;
    }

    mb();
    *doorbell_ = head_;

#ifndef NDEBUG
    reaping_ = false;
#endif

    return reaped;
}

}