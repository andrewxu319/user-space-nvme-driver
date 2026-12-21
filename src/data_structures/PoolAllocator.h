// deallocate() doesn't have safety checks. also doesn't check for double deallocations

#pragma once

#include "data_structures/AllocationPolicy.h"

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
class PoolAllocator {
public:
    PoolAllocator(Index capacity);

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

private:
    Index ptrToIdx(T* ptr) const noexcept; // no safety checks!

    std::unique_ptr<Node[]> data_;
    Index capacity_;
    Index freelist_;
    static constexpr Index full_marker{ std::numeric_limits<Index>::max() };
};

static_assert(AllocationPolicy<PoolAllocator<int, size_t>, int, size_t>);

template <TriviallyAllocatable T, AllocatorIndex Index>
PoolAllocator<T, Index>::PoolAllocator(Index capacity)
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
std::pair<T*, Index> PoolAllocator<T, Index>::allocate(Args&&... args) noexcept {
    if (isFull()) return { nullptr, full_marker };

    Index found_idx{ freelist_ };
    Node& found{ data_[found_idx] };

    freelist_ = found.next;

    std::construct_at(&found.value, std::forward<Args>(args)...);
    return { &found.value, found_idx };
}

template <TriviallyAllocatable T, AllocatorIndex Index>
void PoolAllocator<T, Index>::deallocate(T* node) noexcept {
    deallocate(ptrToIdx(node));
}

template <TriviallyAllocatable T, AllocatorIndex Index>
void PoolAllocator<T, Index>::deallocate(Index node) noexcept {
    data_[node].next = freelist_;
    freelist_        = node;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
T& PoolAllocator<T, Index>::get(Index node) noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
const T& PoolAllocator<T, Index>::get(Index node) const noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
bool PoolAllocator<T, Index>::isFull() const noexcept {
    return freelist_ == full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index>
Index PoolAllocator<T, Index>::ptrToIdx(T* ptr) const noexcept {
    Node* node_ptr{ reinterpret_cast<Node*>(ptr) };
    return static_cast<Index>(node_ptr - data_.get());
}

}