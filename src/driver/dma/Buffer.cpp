#include "Buffer.h"

#include <utility>

namespace nvme_driver::dma
{

Buffer::Buffer(Iova iova, std::byte* vaddr, uint32_t size, uint8_t size_class_idx)
    : iova_{ iova },
      vaddr_{ vaddr },
      size_{ size },
      size_class_idx_{ size_class_idx } {
}

Buffer::Buffer(Buffer&& other) noexcept
    : iova_{ std::exchange(other.iova_, 0) },
      vaddr_{ std::exchange(other.vaddr_, nullptr) },
      size_{ std::exchange(other.size_, 0) },
      size_class_idx_{ std::exchange(other.size_class_idx_, 0) } {
}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
    if (&other == this) return *this;
    iova_           = std::exchange(other.iova_, 0);
    vaddr_          = std::exchange(other.vaddr_, nullptr);
    size_           = std::exchange(other.size_, 0);
    size_class_idx_ = std::exchange(other.size_class_idx_, 0);

    return *this;
}

Iova Buffer::getIova() const {
    return iova_;
}

std::byte* Buffer::getVaddr() const {
    return vaddr_;
}

uint32_t Buffer::getSize() const {
    return size_;
}

Buffer::operator bool() const noexcept {
    return size_ != 0;
}

}