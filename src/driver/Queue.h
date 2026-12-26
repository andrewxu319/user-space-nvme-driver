#pragma once

#include "driver/Cqe.h"
#include "driver/IoSqe.h"
#include "driver/NvmeCtrl.h"
#include "driver/dma/OwningBuffer.h"
#include "utils/types.h"

#include <vfn/nvme.h>

#include <concepts>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>

namespace nvme_driver
{

template <typename T>
concept QueueEntry = std::same_as<T, IoSqe> || std::same_as<T, Cqe>;

template <QueueEntry T>
class alignas(std::hardware_destructive_interference_size) Queue { // prevent false sharing between different queues
public:
    Qid getQid() const;
    uint32_t getDepth() const;
    const Iova getDmaBufIova() const;

protected:
    Queue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride);

    dma::OwningBuffer dma_buf_; // metadata of the dma buffer (one or more pages)
    T* entries_;
    uint32_t depth_; // actual usable depth is 1 less than this because head == tail means empty
    volatile uint32_t* doorbell_;
    Qid qid_;
};

template <QueueEntry T>
Queue<T>::Queue(NvmeCtrl& ctrl, Qid qid, uint32_t depth, uint8_t doorbell_stride)
    : dma_buf_{ ctrl.getIommuCtx(), depth * sizeof(T) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
      entries_{ static_cast<T*>(dma_buf_.raw.vaddr) },
      depth_{ depth },
      doorbell_{ reinterpret_cast<volatile uint32_t*>(ctrl.getDoorbells() + (2 * qid + std::same_as<T, Cqe>)*(4 << doorbell_stride)) },
      qid_{ qid } {
    assert(depth <= ctrl.getQueueConfig().mqes + 1); // mqes is 0-based
    assert(depth > 1);

    // ideally do entries{ std::start_lifetime_as_array<T>(dma_buf_.raw->vaddr, depth) }, but my compiler doesn't have it yet
    // work in std::byte* for strict aliasing
    std::byte* base{ static_cast<std::byte*>(dma_buf_.raw.vaddr) };
    for (uint32_t i{ }; i < depth; i++) {
        new (base + i * sizeof(T)) T{ };
    }
}

template <QueueEntry T>
Qid Queue<T>::getQid() const {
    return qid_;
}

template <QueueEntry T>
uint32_t Queue<T>::getDepth() const {
    return depth_;
}

template <QueueEntry T>
const Iova Queue<T>::getDmaBufIova() const {
    return dma_buf_.raw.iova;
}

}