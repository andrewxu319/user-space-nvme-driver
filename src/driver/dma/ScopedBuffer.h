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
concept Deallocatable = requires(T& t) {
    { p.deallocate(memory_range) } noexcept -> std::same_as<void>;
}

template <Deallocatable BufferSrc> // hard to pick names here. BufferSrc can either be an allocator or a cache
class ScopeBuffer {
public:
    ScopedBuffer

        Buffer raw;
    BufferSrc allocator;
};

}