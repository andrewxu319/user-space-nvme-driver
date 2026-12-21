#include "Buffer.h"

#include "utils/logging.h"

namespace nvme_driver::dma
{

Buffer::Buffer(iommu_ctx* iommu_context, size_t size) {
    // allocate 1 or more pages of dma memory to store the queue's proper contents
    logging::checkStatus(iommu_get_dmabuf(iommu_context, &raw, size, 0x0));
}

Buffer::~Buffer() {
    iommu_put_dmabuf(&raw);
}

Buffer::Buffer(Buffer&& other) noexcept
    : raw{ std::exchange(other.raw, { }) } {
}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
    std::swap(raw, other.raw);
    return *this;
}

}