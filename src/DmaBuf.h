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
    ~DmaBuf();
    DmaBuf(const DmaBuf& other) = delete;
    DmaBuf(DmaBuf&& other) noexcept;
    DmaBuf& operator=(const DmaBuf& other) = delete;
    DmaBuf& operator=(DmaBuf&& other) noexcept;

    iommu_dmabuf raw;
};

}