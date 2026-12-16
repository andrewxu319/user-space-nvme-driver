#pragma once

#include "Queue.h"
#include "data_structures/PoolAllocator.h"

namespace nvme_driver
{

class SubmissionQueue {
public:
    SubmissionQueue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride, uint16_t cqid);
    ~SubmissionQueue();
    SubmissionQueue(const SubmissionQueue& other) = delete;
    SubmissionQueue(SubmissionQueue&& other) noexcept = delete;
    SubmissionQueue& operator=(const SubmissionQueue& other) = delete;
    SubmissionQueue& operator=(SubmissionQueue&& other) noexcept = delete;

    QueueStatus post(IoSqe& sqe); // push to queue, but dont notify controller yet
    QueueStatus ringDoorbell();
    void complete(uint16_t cid);

    Queue<IoSqe> queue_;

private:
    struct InFlightCmd {
        ;
    };

    PoolAllocator<InFlightCmd, uint32_t> in_flight_;
    uint32_t tail_;
    uint32_t published_tail_;
    uint16_t cqid_; // qid of corresponding cq
};

}