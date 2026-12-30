#pragma once

#include "Pool.h"

#include "utils/types.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <iterator>
#include <limits>
#include <mutex>

namespace nvme_driver
{

template <std::array SizeClasses, BasicLockable Lock = std::mutex> // array of uint32_t's
class SegregatedPool {
public:
    static constexpr uint8_t num_size_classes{ SizeClasses.size() };
    static constexpr std::array<uint32_t, num_size_classes> size_classes{ SizeClasses };
    static constexpr uint32_t largest_size_class{ size_classes[0] };

    explicit SegregatedPool(std::array<size_t, num_size_classes> size_class_capacities);

    static constexpr uint8_t getSizeClassIdx(uint32_t size) noexcept;

    template <uint32_t Size>
    MemoryRange allocate() noexcept
        requires (Size <= largest_size_class);
    [[gnu::always_inline]] MemoryRange allocate(uint32_t size) noexcept; // add always_inline to try to make the compiler reuse the result of getSizeClassIdx() in Cache.h

    template <uint32_t Size>
    void deallocate(size_t offset) noexcept // is this even worth build around?
        requires (Size <= largest_size_class);
    void deallocate(MemoryRange memory_range) noexcept;

    // TODO: put this in the concept
    size_t getNumFree(uint8_t size_class_idx) noexcept; // get number of chunks cached in that size class. used for testing. make size_class_idx a runtime parameter to avoid template bloat

    size_t capacity; // total capacity

private:
    static constexpr bool has_lock_{ !std::is_same_v<Lock, NoLock> };
    struct alignas(has_lock_ ? line : 0) SizeClass { // no lock => single threaded => false sharing doesnt matter
        Pool<MemoryRange, size_t, Lock> pool;
        size_t offset; // "base offset" for each class size. doesnt change after initialization
    };
    std::array<SizeClass, num_size_classes> size_class_info_;

    static_assert(std::same_as<typename decltype(SizeClasses)::value_type, uint32_t>); // enforce SizeClasses value type
    static_assert(num_size_classes > 0 && num_size_classes <= (std::numeric_limits<uint8_t>::max()));
    static_assert((std::ranges::all_of(SizeClasses, [](uint32_t size) {
                      return std::has_single_bit(size) && size > 0;
                  })),
                  "Size classes must be powers of 2 and nonzero!"); // TODO: check if power of 2 constraint is needed
    static_assert(std::ranges::is_sorted(SizeClasses, std::ranges::greater{ }), "Size classes must be in descending order!");
    static_assert(std::ranges::adjacent_find(SizeClasses) == SizeClasses.end(), "Size classes must be unique! Merge identical size classes to fix.");
};

static_assert(RangeAllocationPolicy<SegregatedPool<std::array{ 8192u, 2048u, 512u }>>);

template <std::array SizeClasses, BasicLockable Lock>
SegregatedPool<SizeClasses, Lock>::SegregatedPool(std::array<size_t, num_size_classes> size_class_capacities) // units are chunk counts
    : size_class_info_{ // clang-format off
          std::apply([](auto... capacities) {
              return std::array<SizeClass, num_size_classes>{
                  SizeClass{ Pool<MemoryRange, size_t, Lock>{ capacities }, 0 }...
              };
          }, size_class_capacities)
      } // clang-format on
{
    size_t running_sum{ };
    for (uint8_t i{ }; i < num_size_classes; i++) {
        size_class_info_[i].offset = running_sum;
        running_sum += size_class_capacities[i] * size_classes[i];
    }
    capacity = running_sum;
}

template <std::array SizeClasses, BasicLockable Lock>
constexpr uint8_t SegregatedPool<SizeClasses, Lock>::getSizeClassIdx(uint32_t size) noexcept {
    assert(size <= largest_size_class);
    return static_cast<uint8_t>(
        std::ranges::count_if(size_classes, [size](uint32_t size_class) {
        return size_class >= size;
    }) - 1
    ); // simd trick. vectorized compare, then accumulate
}

template <std::array SizeClasses, BasicLockable Lock>
template <uint32_t Size>
MemoryRange SegregatedPool<SizeClasses, Lock>::allocate() noexcept
    requires (Size <= largest_size_class)
{
    constexpr uint8_t size_class_idx{ getSizeClassIdx(Size) };

    auto [memory_range, chunk_idx]{ size_class_info_[size_class_idx].pool.allocate() };

    if (!memory_range) {
        return MemoryRange{ 0, 0, 0 }; // 0 size => invalid
    }

    // not critical section. already claimed / acquired this slot
    constexpr uint32_t chunk_size{ size_classes[size_class_idx] };
    memory_range->offset         = size_class_info_[size_class_idx].offset + chunk_idx * chunk_size;
    memory_range->size           = chunk_size;
    memory_range->size_class_idx = size_class_idx;
    return memory_range ? *memory_range : MemoryRange{ 0, 0 }; // check if full => failed. potentially make this branchless?
}

template <std::array SizeClasses, BasicLockable Lock>
MemoryRange SegregatedPool<SizeClasses, Lock>::allocate(uint32_t size) noexcept {
    assert(size <= largest_size_class);
    uint8_t size_class_idx{ getSizeClassIdx(size) };

    auto [memory_range, chunk_idx]{ size_class_info_[size_class_idx].pool.allocate() };

    if (!memory_range) {
        return MemoryRange{ 0, 0, 0 }; // 0 size => invalid
    }

    // not critical section. already claimed / acquired this slot
    uint32_t chunk_size{ size_classes[size_class_idx] };
    memory_range->offset         = size_class_info_[size_class_idx].offset + chunk_idx * chunk_size;
    memory_range->size           = chunk_size;
    memory_range->size_class_idx = size_class_idx;
    return memory_range ? *memory_range : MemoryRange{ 0, 0 }; // check if full => failed. potentially make this branchless?
}

template <std::array SizeClasses, BasicLockable Lock>
template <uint32_t Size>
void SegregatedPool<SizeClasses, Lock>::deallocate(size_t offset) noexcept
    requires (Size <= largest_size_class)
{
    constexpr uint8_t size_class_idx{ getSizeClassIdx(Size) };
    constexpr uint32_t size_class{ size_classes[size_class_idx] };

    size_t size_class_offset{ size_class_info_[size_class_idx].offset };
    size_t offset_within_size_class{ offset - size_class_offset };
    size_t idx{ offset_within_size_class / size_class };

    size_class_info_[size_class_idx].pool.deallocate(idx);
}

template <std::array SizeClasses, BasicLockable Lock>
void SegregatedPool<SizeClasses, Lock>::deallocate(MemoryRange memory_range) noexcept {
    size_t size_class_offset{ size_class_info_[memory_range.size_class_idx].offset };
    size_t offset_within_size_class{ memory_range.offset - size_class_offset };
    int shift{ std::countr_zero(memory_range.size) }; // neither division is automatically turned into shifts because both are indexed at runtime
    size_t idx{ offset_within_size_class >> shift };
    assert(memory_range.size == size_classes[memory_range.size_class_idx]);

    size_class_info_[memory_range.size_class_idx].pool.deallocate(idx);
}

template <std::array SizeClasses, BasicLockable Lock>
size_t SegregatedPool<SizeClasses, Lock>::getNumFree(uint8_t size_class_idx) noexcept {
    return size_class_info_[size_class_idx].pool.getNumFree();
}

}