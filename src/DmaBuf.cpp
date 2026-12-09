#include "DmaBuf.h"

#include "utils/logging.h"

namespace nvme_driver
{

DmaBuf::DmaBuf(iommu_ctx* iommu_context, size_t size)
    // : iommu_context_{ iommu_context },
    // size_{ size }
{
    // allocate 1 or more pages of dma memory to store the queue's proper contents
    logging::check_status(iommu_get_dmabuf(iommu_context, &dma_buf_, size, 0x0));

}

DmaBuf::~DmaBuf() {
    iommu_put_dmabuf(&dma_buf_);
}

iommu_dmabuf* DmaBuf::get() noexcept
{
    return &dma_buf_;
}

const iommu_dmabuf* DmaBuf::get() const noexcept
{
    return &dma_buf_;
}

}