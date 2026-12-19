#pragma once

#include "Queue.h"
#include "SubmissionQueue.h"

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

    CompletionQueue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt);
    ~CompletionQueue();
    CompletionQueue(const CompletionQueue& other) = delete;
    CompletionQueue(CompletionQueue&& other) noexcept = delete;
    CompletionQueue& operator=(const CompletionQueue& other) = delete;
    CompletionQueue& operator=(CompletionQueue&& other) noexcept = delete;

    void addSq(SubmissionQueue* sq, PassKey);
    void removeSq(SubmissionQueue* sq, PassKey);

    QueueStatus reap();

    Queue<Cqe> queue_;

private:
    std::vector<SubmissionQueue*> sqs_; // linearly searched for qid. longer list = slower
    uint32_t head_;
    std::optional<uint16_t> interrupt_vector_;
    uint8_t phase_;
};

}