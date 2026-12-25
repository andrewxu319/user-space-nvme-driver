// raii wrapper for iommu_dmabuf to handle deallocation when constructor errors

#pragma once

#include "memory_allocators/AllocationPolicy.h"

#include "utils/types.h"

#include <bit>
#include <cstddef>

namespace nvme_driver::dma
{

template <RangeAllocationPolicy Policy>
class Allocator;

template <RangeAllocationPolicy Policy, std::array Capacities>
class Cache;

// maybe TODO: have a version for templated Size. but idk if that's even worth it
// we can save a few stores by letting Allocator and Cache operator on a Buffer::Raw & having Allocator pass Buffer::Raw to Cache... not doing that for no
class Buffer {
public:
    ~Buffer()                   = default;
    Buffer(const Buffer& other) = delete;
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(const Buffer& other) = delete;
    Buffer& operator=(Buffer&& other) noexcept;

    Iova getIova() const;
    std::byte* getVaddr() const;
    uint32_t getSize() const;

    explicit operator bool() const noexcept;

private:
    template <RangeAllocationPolicy Policy>
    friend class Allocator;

    template <RangeAllocationPolicy Policy, std::array Capacities>
    friend class Cache;

    Buffer() = default;
    Buffer(Iova iova, std::byte* vaddr, uint32_t size, uint8_t size_class_idx);

    Iova iova_;
    std::byte* vaddr_;
    uint32_t size_; // size of single nvme transfer always fits in uint32_t
    uint8_t size_class_idx_;
};

}