#include "DmaBuf.h"

#include "utils/logging.h"

namespace nvme_driver
{

DmaBuf::DmaBuf(iommu_ctx* iommu_context, size_t size) {
    // allocate 1 or more pages of dma memory to store the queue's proper contents
    logging::checkStatus(iommu_get_dmabuf(iommu_context, &raw, size, 0x0));

}

DmaBuf::~DmaBuf() {
    iommu_put_dmabuf(&raw);
}

DmaBuf::DmaBuf(DmaBuf&& other) noexcept
    : raw{ std::exchange(other.raw, {}) }
{
}

DmaBuf& DmaBuf::operator=(DmaBuf&& other) noexcept {
    std::swap(raw, other.raw);
    return *this;
}

}