// deallocate() doesn't have safety checks. also doesn't check for double deallocations

#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

namespace nvme_driver
{

template <typename T>
concept TriviallyPoolable = std::is_object_v<T> && !std::is_const_v<T> && std::is_trivially_default_constructible_v<T> && std::is_trivially_destructible_v<T>;

template <TriviallyPoolable T, std::unsigned_integral IndexT = size_t>
class PoolAllocator {
public:
    PoolAllocator(IndexT capacity);

    union Node {
        IndexT next;
        T value;
    };

    template <typename... Args>
    std::pair<T*, IndexT> allocate(Args&&... args); // return value pointer & index (used as cid)
    void deallocate(T* node);
    void deallocate(IndexT node);
    T& get(IndexT node);
    const T& get(IndexT node) const;
    bool isFull() const;

private:
    IndexT ptrToIdx(T* ptr) const; // no safety checks!

    std::unique_ptr<Node[]> data_;
    IndexT capacity_;
    IndexT freelist_;
    static constexpr IndexT full_marker{ std::numeric_limits<IndexT>::max() };
};

template <TriviallyPoolable T, std::unsigned_integral IndexT>
PoolAllocator<T, IndexT>::PoolAllocator(IndexT capacity)
    : data_{ std::make_unique<Node[]>(capacity) },
      capacity_{ capacity },
      freelist_{} {
    for (IndexT i{}; i < capacity - 1; i++) {
        data_[i].next = i + 1;
    }
    data_[capacity - 1].next = full_marker;
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
template <typename... Args>
std::pair<T*, IndexT> PoolAllocator<T, IndexT>::allocate(Args&&... args) {
    if (isFull()) return { nullptr, full_marker };

    IndexT found_idx{ freelist_ };
    Node& found{ data_[found_idx] };

    freelist_ = found.next;

    std::construct_at(&found.value, std::forward<Args>(args)...);
    return { &found.value, found_idx };
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
void PoolAllocator<T, IndexT>::deallocate(T* node) {
    deallocate(ptrToIdx(node));
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
void PoolAllocator<T, IndexT>::deallocate(IndexT node) {
    data_[node].next = freelist_;
    freelist_        = node;
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
T& PoolAllocator<T, IndexT>::get(IndexT node) {
    return data_[node].value;
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
const T& PoolAllocator<T, IndexT>::get(IndexT node) const {
    return data_[node].value;
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
bool PoolAllocator<T, IndexT>::isFull() const {
    return freelist_ == full_marker;
}

template <TriviallyPoolable T, std::unsigned_integral IndexT>
IndexT PoolAllocator<T, IndexT>::ptrToIdx(T* ptr) const {
    Node* node_ptr{ reinterpret_cast<Node*>(ptr) };
    return static_cast<IndexT>(node_ptr - data_.get());
}

}