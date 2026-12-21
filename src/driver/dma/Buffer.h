// raii wrapper for iommu_dmabuf to handle deallocation when constructor errors

#pragma once

#include <vfn/iommu.h>
#include <vfn/nvme.h>

#include <cstddef>

namespace nvme_driver::dma
{

class Buffer {
public:
    explicit Buffer(iommu_ctx* iommu_context, size_t size);
    ~Buffer();
    Buffer(const Buffer& other) = delete;
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(const Buffer& other) = delete;
    Buffer& operator=(Buffer&& other) noexcept;

    iommu_dmabuf raw;
};

}