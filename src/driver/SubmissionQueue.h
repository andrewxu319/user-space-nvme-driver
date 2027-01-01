#pragma once

#include "driver/Queue.h"
#include "driver/Request.h"
#include "memory_allocators/Pool.h"

#include <expected>
#include <optional>

namespace nvme_driver
{

class CompletionQueue;

class SubmissionQueue : public Queue<IoSqe> {
public:
    SubmissionQueue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride, CompletionQueue& cq);

    enum class Status {
        Success,
        Full,
        Timeout
    };

    std::expected<Cqe, Status> submitIoCmdSync(const IoSqe& cmd, std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max());
    Request::Handle submitIoCmdAsync(const IoSqe& cmd, Callback callback, Callback client_callback = Callback::nop); // maybe add deadlines later, but don't see a need now (ane might be too complex)

    // for batched submissions
    Request::Handle post(const IoSqe& sqe, Callback callback = Callback::nop, Callback client_callback = Callback::nop); // push to queue, but dont notify controller yet
    bool ringDoorbell();

    uint32_t poll(uint32_t limit = std::numeric_limits<uint32_t>::max());
    void deallocate(Request& req);

    CompletionQueue& cq;

private:
    friend class CompletionQueue;

    void complete(const Cqe& cqe);

    Pool<Request, uint32_t> in_flight_; // BIG TODO: MAKE THIS THREAD SAFE. maybe make Pool lock free? allow double frees but not double allocates?
    uint32_t tail_;
    uint32_t published_tail_; // 1 + last published entry. where the next entry goes. purpose: avoid redundant doorbell writes
    uint32_t depth_;
    uint32_t num_free_;
};

}