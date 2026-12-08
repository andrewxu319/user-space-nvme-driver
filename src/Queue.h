#pragma once

#include <vfn/nvme/ctrl.h>
#include <vfn/iommu/dmabuf.h>

#include <cstddef>
#include <cstdint>

namespace nvme_driver
{

template <typename Entry>
class Queue {
public:
    Queue(nvme_ctrl* ctrl, int qid, size_t depth, uint8_t doorbell_stride);
    Queue(const Queue& other) = delete;
    Queue(Queue&& other) noexcept = delete;
    ~Queue();
    Queue& operator=(const Queue& other) = delete;
    Queue& operator=(Queue&& other) noexcept = delete;

private:
    iommu_dmabuf buf_descr_; // descriptor of the dma buffer (one or more pages)
    nvme_ctrl* ctrl_;
    int qid_;
    size_t depth_;
    uint8_t doorbell_stride_;
    uint32_t doorbell_;
};

template <typename Entry>
Queue<Entry>::Queue(nvme_ctrl* ctrl, int qid, size_t depth, uint8_t doorbell_stride)
    : ctrl_{ ctrl },
    qid_{ qid },
    depth_{ depth },
    doorbell_stride_{ doorbell_stride }
{
    assert(qid > 0);
    assert(depth > 1);
    iommu_get_dmabuf(__iommu_ctx(ctrl), &buf_descr_, depth * sizeof(Entry), 0x0);
    doorbell = 0;
}

template <typename Entry>
Queue<Entry>::~Queue() {
    ;
}

}