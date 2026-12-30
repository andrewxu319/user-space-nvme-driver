#pragma once

#include "NvmeCtrl.h"

#include "driver/CompletionQueue.h"
#include "driver/CqHandle.h"
#include "driver/SqHandle.h"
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
    explicit NvmeDriver(const std::string& bdf = "0000:01:00.0"); // bus, device, function

    CqHandle makeCq(uint32_t depth);
    SqHandle makeSq(uint32_t depth, CqHandle& cq);

    template <RangeAllocationPolicy Policy, typename... Args>
    dma::Allocator<Policy> makeDmaAllocator(Args&&... args);

    enum Opcode : uint8_t {
        Flush = 0x00,
        Write = 0x01,
        Read  = 0x02
    };

    size_t lba; // bytes
    size_t device_page_size; // bytes

private:
    friend CqHandle::~CqHandle();
    friend CqHandle& CqHandle::operator=(CqHandle&&) noexcept;
    friend SqHandle::~SqHandle();
    friend SqHandle& SqHandle::operator=(SqHandle&&) noexcept;

    void destroyCq(Qid qid);
    void destroySq(Qid qid);

    NvmeCtrl ctrl_; // must be freed after cqs_ and sqs_
    // TODO: think about making pools of cqs & sqs, instead of cqids & sqids
    std::array<std::optional<CompletionQueue>, config::max_num_queues> cqs_; // vector of queues causes move/copy on reallocation. also this makes sure we can do random deletion. indices are qid's
    std::array<std::optional<SubmissionQueue>, config::max_num_queues> sqs_; // DO NOT USE SLOT 0 (reserved for admin queue)
    Pool<std::monostate, Qid> cqids_; // std::monostate means we don't care about the "values" of the allocated objects, only indices
    Pool<std::monostate, Qid> sqids_; // also, don't use 0. reserved for admin queues
    std::mutex cqs_mutex_; // protects cqs during queue creation/deletion
    std::mutex sqs_mutex_; // protects sqs during queue creation/deletion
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