#pragma once

#include "NvmeCtrl.h"

#include "CompletionQueue.h"
#include "SubmissionQueue.h"

#include <vfn/nvme.h>

#include <chrono>
#include <cstring>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace nvme_driver
{

class NvmeDriver {
public:
    enum class Status {
        Success,
        GenericError, // implement later
        Full,
        Timeout
    };

    explicit NvmeDriver(const std::string& bdf = "0000:01:00.0"); // bus, device, function

    Qid addCq(uint32_t depth);
    Qid addSq(uint32_t depth, Qid cqid);

    DmaBuf dmaAllocate(size_t size);

    std::expected<Cqe, Status> submitIoCmdSync(const IoSqe& cmd, Qid sqid, std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max());
    std::expected<RequestHandle, Status> submitIoCmdAsync(const IoSqe& cmd, Callback callback, Qid sqid); // maybe add deadlines later, but don't see a need now (ane might be too complex)

    enum Opcode : uint8_t{
        Flush = 0x00,
        Write = 0x01,
        Read = 0x02
    };

    size_t lba; // bytes
    size_t device_page_size; // bytes

private:
    NvmeCtrl ctrl_;
    static constexpr size_t max_queue_pairs{ 64 };
    std::array<std::optional<CompletionQueue>, max_queue_pairs> cqs_; // vector of queues causes move/copy on reallocation. also this makes sure we can do random deletion. indices are qid's
    std::array<std::optional<SubmissionQueue>, max_queue_pairs> sqs_; // DO NOT USE SLOT 0 (reserved for admin queue)
    Qid curr_cqid_; // currently assume no queue removals. with removals, loop through cqs_ and sqs_ to find a free one
    Qid curr_sqid_; // currently assume no queue removals. with removals, loop through cqs_ and sqs_ to find a free one
    uint8_t doorbell_stride_;
};

}