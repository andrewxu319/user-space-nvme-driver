// deallocate() doesn't have safety checks. also doesn't check for double deallocations

#pragma once

#include "memory_allocators/AllocationPolicy.h"

#include <array>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>

namespace nvme_driver
{

template <TriviallyAllocatable T, AllocatorIndex Index = size_t>
class Pool {
public:
    Pool(Index capacity);

    union Node {
        Index next;
        T value;
    };

    template <typename... Args>
    requires std::is_nothrow_constructible_v<T, Args...>
    std::pair<T*, Index> allocate(Args&&... args) noexcept; // return value pointer & index (used as cid)
    void deallocate(T* node) noexcept;
    void deallocate(Index node) noexcept;
    T& get(Index node) noexcept;
    const T& get(Index node) const noexcept;

    bool isFull() const noexcept;
    Index getNumFree() const noexcept; // number of currently allocated objects

private:
    Index ptrToIdx(T* ptr) const noexcept; // no safety checks!

    std::unique_ptr<Node[]> data_;
    Index capacity_;
    Index freelist_;
    static constexpr Index full_marker{ std::numeric_limits<Index>::max() };
};

// must put this here because AllocationPolicy needs to see full class before determining validity
static_assert(AllocationPolicy<Pool<int, size_t>, int, size_t>);

template <TriviallyAllocatable T, AllocatorIndex Index>
Pool<T, Index>::Pool(Index capacity)
    : data_{ std::make_unique<Node[]>(capacity) },
      capacity_{ capacity },
      freelist_{ } {
    for (Index i{ }; i < capacity - 1; i++) {
        data_[i].next = i + 1;
    }
    data_[capacity - 1].next = full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
template <typename... Args>
requires std::is_nothrow_constructible_v<T, Args...>
std::pair<T*, Index> Pool<T, Index>::allocate(Args&&... args) noexcept {
    if (isFull()) return { nullptr, full_marker };

    Index found_idx{ freelist_ };
    Node& found{ data_[found_idx] };

    freelist_ = found.next;

    std::construct_at(&found.value, std::forward<Args>(args)...);
    return { &found.value, found_idx };
}

template <TriviallyAllocatable T, AllocatorIndex Index>
void Pool<T, Index>::deallocate(T* node) noexcept {
    deallocate(ptrToIdx(node));
}

template <TriviallyAllocatable T, AllocatorIndex Index>
void Pool<T, Index>::deallocate(Index node) noexcept {
    data_[node].next = freelist_;
    freelist_        = node;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
T& Pool<T, Index>::get(Index node) noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
const T& Pool<T, Index>::get(Index node) const noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
Index Pool<T, Index>::getNumFree() const noexcept {
    // this is only used for testing / debugging, so i'm going to make this traverse the free list instead of adding an extra field to the class to track the number of free slots
    Index count{ };
    Index current{ freelist_ };
    while (current != full_marker) {
        count++;
        current = data_[current].next;
    }
    return count;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
bool Pool<T, Index>::isFull() const noexcept {
    return freelist_ == full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
Index Pool<T, Index>::ptrToIdx(T* ptr) const noexcept {
    Node* node_ptr{ reinterpret_cast<Node*>(ptr) };
    return static_cast<Index>(node_ptr - data_.get());
}

}