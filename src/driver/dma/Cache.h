// per-thread cache of dma buffer views

#pragma once

#include "driver/dma/Allocator.h"

#include <numeric>

namespace nvme_driver::dma
{

template <RangeAllocationPolicy Policy, std::array Capacities> // array of size_t's. Capacities can have zero entries? verify or handle this case
class Cache {
public:
    explicit Cache(Allocator<Policy>& allocator);
    ~Cache();
    Cache(const Cache& other)            = delete;
    Cache(Cache&& other) noexcept        = delete;
    Cache& operator=(const Cache& other) = delete;
    Cache& operator=(Cache&& other)      = delete; // ADD LATER. pretty sure the default one doesnt work because of deallocation at destruction

    template <uint32_t Size>
    Buffer allocate() noexcept;
    Buffer allocate(uint32_t size) noexcept;

    template <uint32_t Size>
    void deallocate(Buffer&& buffer) noexcept;
    void deallocate(Buffer&& buffer) noexcept;

    size_t getNumFree(uint8_t size_class_idx) noexcept; // get number of chunks cached in that size class. used for testing

private:
    static constexpr size_t total_capacity_{ std::accumulate(Capacities.begin(), Capacities.end(), std::size_t{ 0 }) }; // total number of chunks across all size classes]
    static constexpr std::array<size_t, Policy::num_size_classes> size_class_base_indices_{
        []() {
            std::array<size_t, Policy::num_size_classes> result{ };
            std::exclusive_scan(Capacities.begin(), Capacities.end(), result.begin(), size_t{ 0 });
            return result;
        }()
    }; // start indices in data_ for each size class

    std::array<Buffer, total_capacity_> data_;
    std::array<size_t, Policy::num_size_classes> tops_; // top pointers for the stacks of each size class' stack. exclusive
    Allocator<Policy>& allocator_;

    static_assert(Capacities.size() == Policy::num_size_classes && std::same_as<typename decltype(Capacities)::value_type, size_t>); // enforce Capacities size & value type
    static_assert(std::ranges::all_of(Capacities, [](size_t capacity) { return capacity >= 2; }));
};

template <RangeAllocationPolicy Policy, std::array Capacities>
Cache<Policy, Capacities>::Cache(Allocator<Policy>& allocator)
    : data_{ },
      tops_{ size_class_base_indices_ }, // base == top means cache is empty
      allocator_{ allocator } {
}

template <RangeAllocationPolicy Policy, std::array Capacities>
Cache<Policy, Capacities>::~Cache() {
    // not the hot path. do whatever you want
    for (uint8_t size_class_idx{ }; size_class_idx < Policy::num_size_classes; size_class_idx++) {
        size_t base_idx{ size_class_base_indices_[size_class_idx] };
        size_t& top{ tops_[size_class_idx] };

        while (top > base_idx) {
            top--;
            allocator_.deallocate(std::move(data_[top])); // no reason to template here. code bloat
        }
    }
}

template <RangeAllocationPolicy Policy, std::array Capacities>
template <uint32_t Size>
Buffer Cache<Policy, Capacities>::allocate() noexcept {
    constexpr uint8_t size_class_idx{ Policy::getSizeClassIdx(Size) };
    constexpr uint32_t size_class{ Policy::size_classes[size_class_idx] }; // reduce template bloat by rounding up to nearest size for allocate() template

    if constexpr (Capacities[size_class_idx] == 0) {
        return allocator_.template allocate<size_class>();
    }

    constexpr size_t base_idx{ size_class_base_indices_[size_class_idx] };
    size_t& top{ tops_[size_class_idx] };

    // cache empty
    if (top == base_idx) {
        // if empty, fill the cache halfway. can also remove the /2
        constexpr size_t chunks_to_fill{ Capacities[size_class_idx] / 2 };
        for (; top < base_idx + chunks_to_fill; top++) {
            data_[top] = allocator_.template allocate<size_class>();
            if (!data_[top]) break; // fine to override, because new top hasn't been published yet
        }
    }

    // check if empty again (because fill attempts might have all failed)
    if (top == base_idx) {
        return { };
    }

    top--;
    return std::move(data_[top]);
}

template <RangeAllocationPolicy Policy, std::array Capacities>
Buffer Cache<Policy, Capacities>::allocate(uint32_t size) noexcept {
    uint8_t size_class_idx{ Policy::getSizeClassIdx(size) }; // TODO: check asm to make sure this gets reused in SegregatedPool::allocate()

    if (Capacities[size_class_idx] == 0) {
        return allocator_.allocate(size);
    }

    size_t base_idx{ size_class_base_indices_[size_class_idx] };
    size_t& top{ tops_[size_class_idx] };

    // cache empty
    if (top == base_idx) {
        // if empty, fill the cache halfway. can also remove the /2
        size_t chunks_to_fill{ Capacities[size_class_idx] / 2 };
        for (; top < base_idx + chunks_to_fill; top++) {
            data_[top] = allocator_.allocate(size);
            if (!data_[top]) break; // fine to override, because new top hasn't been published yet
        }
    }

    // check if empty again (because fill attempts might have all failed)
    if (top == base_idx) {
        return { };
    }

    top--;
    return std::move(data_[top]);
}

template <RangeAllocationPolicy Policy, std::array Capacities>
template <uint32_t Size>
void Cache<Policy, Capacities>::deallocate(Buffer&& buffer) noexcept {
    constexpr uint8_t size_class_idx{ Policy::getSizeClassIdx(Size) }; // get this at compile time instead of loading it in from buffer
    constexpr uint32_t size_class{ Policy::size_classes[size_class_idx] }; // reduce template bloat by rounding up to nearest size for deallocate() template

    assert(buffer);
    assert(size_class_idx == buffer.size_class_idx_);

    if constexpr (Capacities[size_class_idx] == 0) {
        return allocator_.template deallocate<size_class>(std::move(buffer));
    }

    constexpr size_t base_idx{ size_class_base_indices_[size_class_idx] };
    size_t& top{ tops_[size_class_idx] };

    if (top == base_idx + Capacities[size_class_idx]) {
        // cache full
        allocator_.template deallocate<size_class>(std::move(buffer));
    } else {
        data_[top] = std::move(buffer);
        top++;
    }
}

template <RangeAllocationPolicy Policy, std::array Capacities>
void Cache<Policy, Capacities>::deallocate(Buffer&& buffer) noexcept {
    uint8_t size_class_idx{ buffer.size_class_idx_ };

    assert(buffer);
    assert(Capacities[size_class_idx] != 0);

    if (Capacities[size_class_idx] == 0) {
        return allocator_.deallocate(std::move(buffer));
    }

    size_t base_idx{ size_class_base_indices_[size_class_idx] };
    size_t& top{ tops_[size_class_idx] };

    if (top == base_idx + Capacities[size_class_idx]) {
        // cache full
        allocator_.deallocate(std::move(buffer));
    } else {
        data_[top] = std::move(buffer);
        top++;
    }
}

// not on hot path
template <RangeAllocationPolicy Policy, std::array Capacities>
size_t Cache<Policy, Capacities>::getNumFree(uint8_t size_class_idx) noexcept {
    size_t base_idx{ size_class_base_indices_[size_class_idx] };
    size_t top{ tops_[size_class_idx] };

    return top - base_idx;
}

}