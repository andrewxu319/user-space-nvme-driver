#pragma once

#include "Request.h"
#include "RequestHandle.h"
#include "Queue.h"
#include "data_structures/PoolAllocator.h"

#include <expected>

namespace nvme_driver
{

class SubmissionQueue {
public:
    SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, uint16_t cqid);
    ~SubmissionQueue();
    SubmissionQueue(const SubmissionQueue& other) = delete;
    SubmissionQueue(SubmissionQueue&& other) noexcept = delete;
    SubmissionQueue& operator=(const SubmissionQueue& other) = delete;
    SubmissionQueue& operator=(SubmissionQueue&& other) noexcept = delete;

    std::expected<RequestHandle, QueueStatus> post(const IoSqe& sqe); // push to queue, but dont notify controller yet
    QueueStatus ringDoorbell();
    void deallocate(Request& req);
    void complete(const Cqe& cqe);

    Queue<IoSqe> queue_;
    const Qid cqid_; // qid of corresponding cq

private:
    PoolAllocator<Request, uint32_t> in_flight_;
    uint32_t tail_;
    uint32_t published_tail_;
    uint32_t depth_;
    uint32_t occupancy_;
};

}