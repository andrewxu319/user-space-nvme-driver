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

class CompletionQueue {
public:
    class PassKey {
    private:
        friend class SubmissionQueue;
        PassKey() = default;
    };

    CompletionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt);
    ~CompletionQueue();
    CompletionQueue(const CompletionQueue& other)                = delete;
    CompletionQueue(CompletionQueue&& other) noexcept            = delete;
    CompletionQueue& operator=(const CompletionQueue& other)     = delete;
    CompletionQueue& operator=(CompletionQueue&& other) noexcept = delete;

    void addSq(SubmissionQueue* sq, PassKey);
    void removeSq(Qid qid, PassKey);

    uint32_t reap(uint32_t limit = std::numeric_limits<uint32_t>::max());

    Queue<Cqe> queue;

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