// raii wrapper for iommu_dmabuf to handle deallocation when constructor errors

#pragma once

#include <vfn/nvme.h>
#include <vfn/iommu/dmabuf.h>

#include <cstddef>

namespace nvme_driver
{

class DmaBuf {
public:
    explicit DmaBuf(iommu_ctx* iommu_context, size_t size);
    DmaBuf(const DmaBuf& other) = delete;
    DmaBuf(DmaBuf&& other) noexcept = delete;
    ~DmaBuf();
    DmaBuf& operator=(const DmaBuf& other) = delete;
    DmaBuf& operator=(DmaBuf&& other) = delete;

    iommu_dmabuf* get() noexcept;
    const iommu_dmabuf* get() const noexcept;

private:
    iommu_dmabuf dma_buf_;
    // iommu_ctx* iommu_context_;
    // size_t size_; // bytes
};

}