// https://stackoverflow.com/questions/77103837/c20-use-concepts-to-enforce-interfaces-on-classes

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace nvme_driver
{

template <typename T>
concept TriviallyAllocatable = std::is_object_v<T> && std::is_trivially_default_constructible_v<T> && std::is_trivially_destructible_v<T> && !std::is_array_v<T> && std::same_as<T, std::remove_cv_t<T>>;

template <typename Handle>
concept AllocatorHandle = std::is_trivially_copyable_v<Handle> && std::is_trivially_default_constructible_v<Handle> && std::equality_comparable<Handle> && (sizeof(Handle) <= 16);

// for singular queues
template <typename Index>
concept AllocatorIndex = AllocatorHandle<Index> && std::unsigned_integral<Index> && !std::same_as<Index, bool>;

template <typename P, typename T, typename Handle>
concept AllocationPolicy = TriviallyAllocatable<T> && AllocatorHandle<Handle> && requires(P& p, const P& p_const, T* value_ptr, Handle handle) {
    { p.allocate() } noexcept -> std::same_as<std::pair<T*, Handle>>; // can't test the general templated case with Args...
    { p.deallocate(value_ptr) } noexcept -> std::same_as<void>;
    { p.deallocate(handle) } noexcept -> std::same_as<void>;
    { p.get(handle) } noexcept -> std::same_as<T&>;
    { p_const.get(handle) } noexcept -> std::same_as<const T&>;
    { p_const.isFull() } noexcept -> std::same_as<bool>;
};

struct MemoryRange {
    size_t offset;
    uint32_t size; // to make everything fit in 16 bytes. size of single nvme transfer always fits in uint32_t
    uint8_t size_class_idx; // no actual memory cost because of padding / alignment (16 bytes either way). for performance make sure any access to this is piggybacked off an access to some other field of MemoryRange. the benefit is saving a few arithmetic / maybe simd cycles to find the size class for a given size

    bool valid() const {
        return size != 0;
    }

    bool operator==(const MemoryRange&) const = default; // to satisfy AllocatorHandle equality_comparable
};
static_assert(AllocatorHandle<MemoryRange>);

constexpr size_t arbitrary_size{ 100 };

template <typename P>
concept RangeAllocationPolicy = requires(P& p, uint32_t size, MemoryRange memory_range) {
    { p.template allocate<arbitrary_size>() } noexcept -> std::same_as<MemoryRange>;
    { p.allocate(size) } noexcept -> std::same_as<MemoryRange>;
    { p.template deallocate<arbitrary_size>(memory_range.offset) } noexcept -> std::same_as<void>;
    { p.deallocate(memory_range) } noexcept -> std::same_as<void>;
    requires std::same_as<decltype(p.capacity), size_t>;
};

}