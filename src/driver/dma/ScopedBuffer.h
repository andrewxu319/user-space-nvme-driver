// raii wrapper around Buffer that handles deallocation on destruction. optional to use

#pragma once

#include "driver/dma/Buffer.h"

#include <concepts>

namespace nvme_driver::dma
{

// maybe TODO: have a version for templated Size
// cache or allocator
constexpr uint32_t arbitrary_size{ 100 };
template <typename T>
concept AllocatorOrCache = requires(T& t, uint32_t size, Buffer buffer) {
    { t.allocate(size) } noexcept -> std::same_as<Buffer>;
    { t.deallocate(std::move(buffer)) } noexcept -> std::same_as<void>;
};

template <AllocatorOrCache BufferSrc> // hard to pick names here. BufferSrc can either be an allocator or a cache
class ScopedBuffer {
public:
    explicit ScopedBuffer(uint32_t size, BufferSrc& src);
    ScopedBuffer(Buffer&& buffer, BufferSrc& src);
    ~ScopedBuffer();
    ScopedBuffer(const ScopedBuffer& other)            = delete;
    ScopedBuffer(ScopedBuffer&& other)                 = default;
    ScopedBuffer& operator=(const ScopedBuffer& other) = delete;
    ScopedBuffer& operator=(ScopedBuffer&& other)      = delete; // we have a reference. cant rebind

    Buffer raw;
    BufferSrc& src;
};

template <AllocatorOrCache BufferSrc>
ScopedBuffer<BufferSrc>::ScopedBuffer(uint32_t size, BufferSrc& src)
    : raw{ src.allocate(size) },
      src{ src } {
}

template <AllocatorOrCache BufferSrc>
ScopedBuffer<BufferSrc>::ScopedBuffer(Buffer&& buffer, BufferSrc& src)
    : raw{ std::move(buffer) },
      src{ src } {
}

template <AllocatorOrCache BufferSrc>
ScopedBuffer<BufferSrc>::~ScopedBuffer() {
    src.deallocate(std::move(raw));
}

}