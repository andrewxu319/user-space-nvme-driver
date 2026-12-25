#pragma once

#include "Pool.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <iterator>
#include <limits>

namespace nvme_driver
{

template <std::array SizeClasses> // array of uint32_t's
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
    std::array<Pool<MemoryRange, size_t>, num_size_classes> pools_;
    std::array<size_t, num_size_classes> size_class_offsets_; // "base offset" for each class size

    static_assert(std::same_as<typename decltype(SizeClasses)::value_type, uint32_t>); // enforce SizeClasses value type
    static_assert(num_size_classes > 0 && num_size_classes <= (std::numeric_limits<uint8_t>::max()));
    static_assert((std::ranges::all_of(SizeClasses, [](uint32_t size) {
                      return std::has_single_bit(size) && size > 0;
                  })),
                  "Size classes must be powers of 2 and nonzero!");
    static_assert(std::ranges::is_sorted(SizeClasses, std::ranges::greater{ }), "Size classes must be in descending order!");
};

static_assert(RangeAllocationPolicy<SegregatedPool<std::array{ 8192u, 2048u, 512u }>>);

template <std::array SizeClasses>
SegregatedPool<SizeClasses>::SegregatedPool(std::array<size_t, num_size_classes> size_class_capacities) // units are chunk counts
    : pools_{ std::apply([](auto... capacities) {
          return std::array{ Pool<MemoryRange, size_t>{ capacities }... }; // clang-format off
      }, size_class_capacities) }, // clang-format on
      size_class_offsets_{ } {
    size_t running_sum{ };
    for (uint8_t i{ }; i < num_size_classes; i++) {
        size_class_offsets_[i] = running_sum;
        running_sum += size_class_capacities[i] * size_classes[i];
    }
    capacity = running_sum;
}

template <std::array SizeClasses>
constexpr uint8_t SegregatedPool<SizeClasses>::getSizeClassIdx(uint32_t size) noexcept {
    assert(size <= largest_size_class);
    return static_cast<uint8_t>(
        std::ranges::count_if(size_classes, [size](uint32_t size_class) {
            return size_class >= size;
        })
        - 1
    ); // simd trick. vectorized compare, then accumulate
}

template <std::array SizeClasses>
template <uint32_t Size>
MemoryRange SegregatedPool<SizeClasses>::allocate() noexcept
    requires (Size <= largest_size_class)
{
    constexpr uint8_t size_class_idx{ getSizeClassIdx(Size) };
    auto [memory_range, chunk_idx]{ pools_[size_class_idx].allocate() };
    if (!memory_range) {
        return MemoryRange{ 0, 0, 0 }; // 0 size => invalid
    }
    constexpr uint32_t chunk_size{ size_classes[size_class_idx] };
    memory_range->offset         = size_class_offsets_[size_class_idx] + chunk_idx * chunk_size;
    memory_range->size           = chunk_size;
    memory_range->size_class_idx = size_class_idx;
    return memory_range ? *memory_range : MemoryRange{ 0, 0 }; // check if full => failed. potentially make this branchless?
}

template <std::array SizeClasses>
MemoryRange SegregatedPool<SizeClasses>::allocate(uint32_t size) noexcept {
    assert(size <= SegregatedPool<SizeClasses>::largest_size_class);
    uint8_t size_class_idx{ getSizeClassIdx(size) };
    auto [memory_range, chunk_idx]{ pools_[size_class_idx].allocate() };
    if (!memory_range) {
        return MemoryRange{ 0, 0, 0 }; // 0 size => invalid
    }
    uint32_t chunk_size{ size_classes[size_class_idx] };
    memory_range->offset         = size_class_offsets_[size_class_idx] + chunk_idx * chunk_size;
    memory_range->size           = chunk_size;
    memory_range->size_class_idx = size_class_idx;
    return memory_range ? *memory_range : MemoryRange{ 0, 0 }; // check if full => failed. potentially make this branchless?
}

template <std::array SizeClasses>
template <uint32_t Size>
void SegregatedPool<SizeClasses>::deallocate(size_t offset) noexcept
    requires (Size <= largest_size_class)
{
    constexpr uint8_t size_class_idx{ getSizeClassIdx(Size) };
    constexpr uint32_t size_class{ size_classes[size_class_idx] };
    size_t size_class_offset{ size_class_offsets_[size_class_idx] };
    size_t offset_within_size_class{ offset - size_class_offset };
    size_t idx{ offset_within_size_class / size_class };
    pools_[size_class_idx].deallocate(idx);
}

template <std::array SizeClasses>
void SegregatedPool<SizeClasses>::deallocate(MemoryRange memory_range) noexcept {
    size_t size_class_offset{ size_class_offsets_[memory_range.size_class_idx] };
    size_t offset_within_size_class{ memory_range.offset - size_class_offset };
    assert(memory_range.size == size_classes[memory_range.size_class_idx]);
    int shift{ std::countr_zero(memory_range.size) }; // neither division is automatically turned into shifts because both are indexed at runtime
    size_t idx{ offset_within_size_class >> shift };
    pools_[memory_range.size_class_idx].deallocate(idx);
}

template <std::array SizeClasses>
size_t SegregatedPool<SizeClasses>::getNumFree(uint8_t size_class_idx) noexcept {
    return pools_[size_class_idx].getNumFree();
}

}