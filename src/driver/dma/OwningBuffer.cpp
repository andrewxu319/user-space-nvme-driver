#include "OwningBuffer.h"

#include "utils/logging.h"

namespace nvme_driver::dma
{

OwningBuffer::OwningBuffer(iommu_ctx* iommu_context, size_t size) {
    // allocate 1 or more pages of dma memory to store the queue's proper contents. zero initializes
    logging::checkStatus(iommu_get_dmabuf(iommu_context, &raw, size, 0x0));
}

OwningBuffer::~OwningBuffer() {
    iommu_put_dmabuf(&raw);
}

OwningBuffer::OwningBuffer(OwningBuffer&& other) noexcept
    : raw{ std::exchange(other.raw, { }) } {
}

OwningBuffer& OwningBuffer::operator=(OwningBuffer&& other) noexcept {
    std::swap(raw, other.raw);
    return *this;
}

}