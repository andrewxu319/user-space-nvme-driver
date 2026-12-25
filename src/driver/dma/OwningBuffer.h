// raii wrapper for iommu_dmabuf to handle deallocation when constructor errors

#pragma once

#include <vfn/iommu.h>
#include <vfn/nvme.h>

#include <cstddef>

namespace nvme_driver::dma
{

class OwningBuffer {
public:
    explicit OwningBuffer(iommu_ctx* iommu_context, size_t size);
    ~OwningBuffer();
    OwningBuffer(const OwningBuffer& other) = delete;
    OwningBuffer(OwningBuffer&& other) noexcept;
    OwningBuffer& operator=(const OwningBuffer& other) = delete;
    OwningBuffer& operator=(OwningBuffer&& other) noexcept;

    iommu_dmabuf raw;
};

}