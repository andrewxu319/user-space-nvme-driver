#pragma once

#include "driver/Queue.h"
#include "driver/SubmissionQueue.h"
#include "utils/config.h"

#include <array>
#include <limits>
#include <optional>
#include <vector>

namespace nvme_driver
{

class NvmeDriver;

class CompletionQueue : public Queue<Cqe> {
public:
    CompletionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt);

    class PassKey {
    private:
        friend class SubmissionQueue;
        PassKey() = default;
    };

    void addSq(SubmissionQueue* sq, PassKey);
    void removeSq(Qid qid, PassKey);

    uint32_t reap(uint32_t limit = std::numeric_limits<uint32_t>::max());

private:
    std::array<SubmissionQueue*, config::max_num_queues> sqs_; // flat array indexed by qid
    uint32_t head_;
    std::optional<uint16_t> interrupt_vector_;
    uint8_t phase_;
#ifndef NDEBUG
    bool reaping_; // prevent reentrant calls to reap()
#endif
};

}