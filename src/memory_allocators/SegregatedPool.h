#pragma once

#include "Pool.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <iterator>
#include <limits>

namespace nvme_driver
{

template <uint32_t... SizeClasses>
class SegregatedPool {
public:
    static constexpr uint8_t num_size_classes{ sizeof...(SizeClasses) };
    static constexpr std::array<uint32_t, num_size_classes> size_classes{ SizeClasses... };
    static constexpr uint32_t largest_size_class{ size_classes[0] };

    template <std::convertible_to<size_t>... Capacities> // can't directly unpack size_t
    requires (sizeof...(Capacities) == num_size_classes)
    explicit SegregatedPool(Capacities... size_class_capacities);

    template <uint32_t Size>
    requires (Size <= largest_size_class)
    MemoryRange allocate() noexcept;
    MemoryRange allocate(uint32_t size) noexcept;

    template <uint32_t Size>
    requires (Size <= largest_size_class)
    void deallocate(size_t offset) noexcept;
    void deallocate(MemoryRange memory_range) noexcept;
    // bool isFull() const noexcept;

    size_t capacity; // total capacity

private:
    std::array<Pool<MemoryRange, size_t>, num_size_classes> pools_;
    std::array<size_t, num_size_classes> size_class_offsets_; // "base offset" for each class size

    static_assert(num_size_classes > 0 && num_size_classes <= (std::numeric_limits<uint8_t>::max()));
    static_assert((std::has_single_bit(SizeClasses) && ...), "Size classes must be powers of 2!");
    static_assert(std::ranges::is_sorted(std::array<uint32_t, num_size_classes>{ SizeClasses... }, std::ranges::greater{}), "Size classes must be in descending order!");
};

template <uint32_t... SizeClasses>
template <std::convertible_to<size_t>... Capacities>
requires (sizeof...(Capacities) == SegregatedPool<SizeClasses...>::num_size_classes)
SegregatedPool<SizeClasses...>::SegregatedPool(Capacities... size_class_capacities) // units are chunk counts
    : pools_{ Pool<MemoryRange, size_t>(size_class_capacities)... },
      size_class_offsets_{} {
    std::array<size_t, num_size_classes> size_class_capacities_arr{ static_cast<size_t>(size_class_capacities)... }; // arguments passed via Args&&... can't be deducted as size_t. an integer literal gets interpreted as int
    size_t running_sum{};
    for (uint8_t i{}; i < num_size_classes; i++) {
        size_class_offsets_[i] = running_sum;
        running_sum += size_class_capacities_arr[i] * size_classes[i];
    }
    capacity = running_sum;
}

template <uint32_t... SizeClasses>
template <uint32_t Size>
requires (Size <= SegregatedPool<SizeClasses...>::largest_size_class)
MemoryRange SegregatedPool<SizeClasses...>::allocate() noexcept {
    constexpr uint8_t size_class_idx{ static_cast<uint8_t>(num_size_classes - 1 - ((Size > SizeClasses) + ...)) }; // count how many chunk sizes are less than or equal to Size, then do arithmetic
    auto& [memory_range, chunk_idx]{ pools_[size_class_idx].allocate() };
    if (!memory_range) {
        return MemoryRange{ 0, 0, 0 }; // 0 size => invalid
    }
    constexpr uint32_t chunk_size{ size_classes[size_class_idx] };
    memory_range->offset         = size_class_offsets_[size_class_idx] + chunk_idx * chunk_size;
    memory_range->size           = chunk_size;
    memory_range->size_class_idx = size_class_idx;
    return memory_range ? *memory_range : MemoryRange{ 0, 0 }; // check if full => failed. potentially make this branchless?
}

template <uint32_t... SizeClasses>
MemoryRange SegregatedPool<SizeClasses...>::allocate(uint32_t size) noexcept {
    assert(size <= SegregatedPool<SizeClasses...>::largest_size_class);
    uint8_t size_class_idx{ static_cast<uint8_t>(num_size_classes - 1 - ((size > SizeClasses) + ...)) }; // simd trick. vectorized compare, then accumulate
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

template <uint32_t... SizeClasses>
template <uint32_t Size>
requires (Size <= SegregatedPool<SizeClasses...>::largest_size_class)
void SegregatedPool<SizeClasses...>::deallocate(size_t offset) noexcept {
    constexpr uint8_t size_class_idx{ static_cast<uint8_t>(num_size_classes - 1 - ((Size > SizeClasses) + ...)) }; // count how many chunk sizes are less than or equal to Size, then do arithmetic
    constexpr uint32_t size_class{ size_classes[size_class_idx] };
    size_t size_class_offset{ size_class_offsets_[size_class_idx] };
    size_t offset_within_size_class{ offset - size_class_offset };
    size_t idx{ offset_within_size_class / size_class };
    pools_[size_class_idx].deallocate(idx);
}

template <uint32_t... SizeClasses>
void SegregatedPool<SizeClasses...>::deallocate(MemoryRange memory_range) noexcept {
    size_t size_class_offset{ size_class_offsets_[memory_range.size_class_idx] };
    size_t offset_within_size_class{ memory_range.offset - size_class_offset };
    assert(memory_range.size == size_classes[memory_range.size_class_idx]);
    int shift{ std::countr_zero(memory_range.size) }; // neither division is automatically turned into shifts because both are indexed at runtime
    size_t idx{ offset_within_size_class >> shift };
    pools_[memory_range.size_class_idx].deallocate(idx);
}

}