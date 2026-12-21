#pragma once

#include "data_structures/PoolAllocator.h"
#include "driver/Queue.h"
#include "driver/Request.h"
#include "driver/RequestHandle.h"

#include <optional>

namespace nvme_driver
{

class CompletionQueue;

class SubmissionQueue {
public:
    SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, CompletionQueue& cq);
    ~SubmissionQueue();
    SubmissionQueue(const SubmissionQueue& other)                = delete;
    SubmissionQueue(SubmissionQueue&& other) noexcept            = delete;
    SubmissionQueue& operator=(const SubmissionQueue& other)     = delete;
    SubmissionQueue& operator=(SubmissionQueue&& other) noexcept = delete;

    std::optional<RequestHandle> post(const IoSqe& sqe, Callback callback = {}); // push to queue, but dont notify controller yet
    bool ringDoorbell();
    void deallocate(Request& req);
    void complete(const Cqe& cqe);

    Queue<IoSqe> queue;
    const CompletionQueue& cq;

private:
    PoolAllocator<Request, uint32_t> in_flight_;
    uint32_t tail_;
    uint32_t published_tail_; // 1 + last published entry. where the next entry goes. purpose: avoid redundant doorbell writes
    uint32_t depth_;
    uint32_t occupancy_;
};

}