#pragma once

#include <NvmeCtrl.h>

#include <DmaBuf.h>

#include <vfn/nvme.h>

#include <concepts>
#include <cstddef>

namespace nvme_driver
{


enum class QueueStatus : uint8_t {
    Success = 0,
    Error, // todo: add more error types
    Redundant // don't need to ring doorbell bc we already did elsewhere
};

using Sqe = nvme_cmd;
using Cqe = nvme_cqe;
template <typename T>
concept QueueEntry = std::same_as<T, Sqe> || std::same_as<T, Cqe>;

template <QueueEntry T>
class Queue {
public:
    Queue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride);

    DmaBuf dma_buf_; // descriptor of the dma buffer (one or more pages)
    NvmeCtrl& ctrl_;
    uint32_t depth_;
    volatile uint32_t* doorbell_;
    uint16_t qid_;
    uint8_t doorbell_stride_;
};

template <QueueEntry T>
Queue<T>::Queue(NvmeCtrl& ctrl, uint16_t qid, uint32_t depth, uint8_t doorbell_stride)
    : dma_buf_{ __iommu_ctx(ctrl.get()), depth * sizeof(T) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    ctrl_{ ctrl },
    depth_{ depth },
    doorbell_{ reinterpret_cast<volatile uint32_t*>(static_cast<std::byte*>(ctrl.get()->doorbells) + (2 * qid + std::same_as<T, Sqe>) * (4 << doorbell_stride)) },
    qid_{ qid },
    doorbell_stride_{ doorbell_stride }
{
    assert(1 <= qid && qid <= ctrl.get()->config.nsqa + 1);
    assert(depth <= ctrl.get()->config.mqes + 1);
    assert(depth > 1);
}

}