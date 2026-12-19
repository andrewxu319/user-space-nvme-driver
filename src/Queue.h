#pragma once

#include "Cqe.h"
#include "DmaBuf.h"
#include "IoSqe.h"
#include "NvmeCtrl.h"
#include "utils/types.h"

#include <vfn/nvme.h>

#include <concepts>
#include <cstddef>
#include <cstring>
#include <memory>

namespace nvme_driver
{

enum class QueueStatus : uint8_t {
    Success = 0,
    Full, // todo: add more error types
    Redundant // don't need to ring doorbell bc we already did elsewhere
};

template <typename T>
concept QueueEntry = std::same_as<T, IoSqe> || std::same_as<T, Cqe>;

template <QueueEntry T>
class Queue {
public:
    Queue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride);

    DmaBuf dma_buf_; // descriptor of the dma buffer (one or more pages)
    T* entries_;
    NvmeCtrl& ctrl_;
    uint32_t depth_;
    volatile uint32_t* doorbell_;
    Qid qid_;
    uint8_t doorbell_stride_;
};

template <QueueEntry T>
Queue<T>::Queue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride)
    : dma_buf_{ __iommu_ctx(ctrl.get()), depth * sizeof(T) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    entries_{ static_cast<T*>(dma_buf_.get()->vaddr) },
    ctrl_{ ctrl },
    depth_{ depth },
    doorbell_{ reinterpret_cast<volatile uint32_t*>(static_cast<std::byte*>(ctrl.get()->doorbells) + (2 * qid + std::same_as<T, Cqe>) * (4 << doorbell_stride)) },
    qid_{ qid },
    doorbell_stride_{ doorbell_stride }
{
    assert(depth <= ctrl.get()->config.mqes + 1);
    assert(depth > 1);

    // ideally do entries_{ std::start_lifetime_as_array<T>(dma_buf_.get()->vaddr, depth) }, but my compiler doesn't have it yet
    // work in std::byte* for strict aliasing
    std::byte* base{ static_cast<std::byte*>(dma_buf_.get()->vaddr) };
    for (uint32_t i{}; i < depth; i++) {
        new (base + i * sizeof(T)) T{};
    }
}

}