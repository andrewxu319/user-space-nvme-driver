#pragma once

#include "NvmeCtrl.h"

#include "driver/CompletionQueue.h"
#include "driver/SubmissionQueue.h"
#include "driver/dma/Allocator.h"
#include "driver/dma/OwningBuffer.h"
#include "utils/logging.h"

#include <vfn/nvme.h>

#include <chrono>
#include <cstring>
#include <expected>
#include <limits>
#include <mutex>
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

    template <RangeAllocationPolicy Policy, typename... Args>
    dma::Allocator<Policy> makeDmaAllocator(Args&&... args);

    std::expected<Cqe, Status> submitIoCmdSync(const IoSqe& cmd, Qid sqid, std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max());
    std::expected<RequestHandle, Status> submitIoCmdAsync(const IoSqe& cmd, Callback callback, Qid sqid); // maybe add deadlines later, but don't see a need now (ane might be too complex)
    uint32_t poll(Qid cqid, uint32_t limit = std::numeric_limits<uint32_t>::max());

    enum Opcode : uint8_t {
        Flush = 0x00,
        Write = 0x01,
        Read  = 0x02
    };

    size_t lba; // bytes
    size_t device_page_size; // bytes

private:
    NvmeCtrl ctrl_; // must be freed after cqs_ and sqs_
    std::array<std::optional<CompletionQueue>, config::max_num_queues> cqs_; // vector of queues causes move/copy on reallocation. also this makes sure we can do random deletion. indices are qid's
    std::array<std::optional<SubmissionQueue>, config::max_num_queues> sqs_; // DO NOT USE SLOT 0 (reserved for admin queue)
    std::mutex queues_state_mutex_; // protects cqs_ & sqs_ during queue creation/deletion, and curr_cqid_ & curr_sqid_
    Qid curr_cqid_; // currently assume no queue removals. with removals, loop through cqs_ and sqs_ to find a free one
    Qid curr_sqid_; // currently assume no queue removals. with removals, loop through cqs_ and sqs_ to find a free one
    uint8_t doorbell_stride_;
};

template <RangeAllocationPolicy Policy, typename... Args>
dma::Allocator<Policy> NvmeDriver::makeDmaAllocator(Args&&... args) {
    // there is probably a better way to do this
    if constexpr (requires { Policy::size_classes; }) { // SegregatedPool
        logging::checkCondition(Policy::size_classes.back() >= lba);
    }
    return { ctrl_.getIommuCtx(), std::forward<Args>(args)... };
}

}