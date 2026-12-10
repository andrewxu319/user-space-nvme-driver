#pragma once

#include "Queue.h"

#include <optional>

namespace nvme_driver
{

class CompletionQueue {
public:
    CompletionQueue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt);
    ~CompletionQueue();
    CompletionQueue(const CompletionQueue& other) = delete;
    CompletionQueue(CompletionQueue&& other) noexcept = delete;
    CompletionQueue& operator=(const CompletionQueue& other) = delete;
    CompletionQueue& operator=(CompletionQueue&& other) noexcept = delete;

    QueueStatus reap();

private:
    Queue<Cqe> queue_;
    uint32_t head_;
    std::optional<uint16_t> interrupt_vector_;
    uint8_t phase_;
};

}