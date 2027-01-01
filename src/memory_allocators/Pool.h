// deallocate() doesn't have safety checks. also doesn't check for double deallocations

#pragma once

#include "memory_allocators/AllocationPolicy.h"
#include "utils/types.h"

#include <array>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>

namespace nvme_driver
{

// use heap if InlineCapacity == -1, otherwise use stack with capacity equal to InlineCapacity. use -1 to allow empty inline pools
template <TriviallyAllocatable T, AllocatorIndex Index = size_t, BasicLockable Lock = NoLock, int64_t InlineCapacity = -1>
class Pool {
    static constexpr bool inline_{ InlineCapacity >= 0 };

public:
    Pool() requires (inline_);
    explicit Pool(Index capacity) requires (!inline_);

    ~Pool()                 = default;
    Pool(const Pool& other) = delete;
    Pool(Pool&& other) noexcept;
    Pool& operator=(const Pool& other) = delete;
    Pool& operator=(Pool&& other) noexcept;

    union Node {
        Index next;
        T value;

        ~Node() { } // destructor is deleted by default because it doesn't know which to delete
    };

    template <typename... Args>
    requires std::is_nothrow_constructible_v<T, Args...>
    std::pair<T*, Index> allocate(Args&&... args) noexcept; // return value pointer & index (used as cid)
    void deallocate(T* node) noexcept;
    void deallocate(Index node) noexcept;
    T& get(Index node) noexcept;
    const T& get(Index node) const noexcept;

    Index getNumFree() const noexcept; // number of currently allocated objects

    static constexpr Index full_marker{ std::numeric_limits<Index>::max() };

private:
    bool isFull() const noexcept;
    Index ptrToIdx(T* ptr) const noexcept; // no safety checks!

    [[no_unique_address]] mutable Lock lock_; // use locks because of low contention
    std::conditional_t<inline_, std::array<Node, (inline_ ? InlineCapacity : 0)>, std::unique_ptr<Node[]>> data_;
    Index freelist_;
};

// must put this here because AllocationPolicy needs to see full class before determining validity
static_assert(AllocationPolicy<Pool<int, size_t, std::mutex, -1>, int, size_t>);
static_assert(AllocationPolicy<Pool<int, size_t, std::mutex, 0>, int, size_t>);
static_assert(AllocationPolicy<Pool<int, size_t, std::mutex, 100>, int, size_t>);

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Pool<T, Index, Lock, InlineCapacity>::Pool()
    requires (inline_)
    : data_{ },
      freelist_{ } {
    for (Index i{ }; i < InlineCapacity - 1; i++) {
        data_[i].next = i + 1;
    }
    data_[InlineCapacity - 1].next = full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Pool<T, Index, Lock, InlineCapacity>::Pool(Index capacity)
    requires (!inline_)
    : data_{ std::make_unique<Node[]>(capacity) },
      freelist_{ } {
    for (Index i{ }; i < capacity - 1; i++) {
        data_[i].next = i + 1;
    }
    data_[capacity - 1].next = full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Pool<T, Index, Lock, InlineCapacity>::Pool(Pool&& other) noexcept
    : data_{ std::move(other.data_) },
      freelist_{ std::exchange(other.freelist_, 0) } {
    if constexpr (inline_) {
        other.data_.fill(full_marker, 0);
    }
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Pool<T, Index, Lock, InlineCapacity>& Pool<T, Index, Lock, InlineCapacity>::operator=(Pool&& other) noexcept {
    if (&other == this) {
        return *this;
    }

    data_     = std::move(other.data_);
    freelist_ = std::exchange(other.freelist_, 0);

    if constexpr (inline_) {
        other.data_.fill(full_marker, 0);
    }

    return *this;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
template <typename... Args>
requires std::is_nothrow_constructible_v<T, Args...>
std::pair<T*, Index> Pool<T, Index, Lock, InlineCapacity>::allocate(Args&&... args) noexcept {
    std::scoped_lock l{ lock_ };

    if (isFull()) return { nullptr, full_marker };

    Index found_idx{ freelist_ };
    Node& found{ data_[found_idx] };

    freelist_ = found.next;

    std::construct_at(&found.value, std::forward<Args>(args)...);
    return { &found.value, found_idx };
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
void Pool<T, Index, Lock, InlineCapacity>::deallocate(T* node) noexcept {
    deallocate(ptrToIdx(node));
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
void Pool<T, Index, Lock, InlineCapacity>::deallocate(Index node) noexcept {
    std::scoped_lock l{ lock_ };
    std::destroy_at(&data_[node].value); // Node's deleter doesnt actually destroy it
    data_[node].next = freelist_;
    freelist_        = node;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
T& Pool<T, Index, Lock, InlineCapacity>::get(Index node) noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
const T& Pool<T, Index, Lock, InlineCapacity>::get(Index node) const noexcept {
    return data_[node].value;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Index Pool<T, Index, Lock, InlineCapacity>::getNumFree() const noexcept {
    // this is only used for testing / debugging, so i'm going to make this traverse the free list instead of adding an extra field to the class to track the number of free slots
    std::scoped_lock l{ lock_ };
    Index count{ };
    Index current{ freelist_ };
    while (current != full_marker) {
        count++;
        current = data_[current].next;
    }
    return count;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
bool Pool<T, Index, Lock, InlineCapacity>::isFull() const noexcept {
    return freelist_ == full_marker;
}

template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock, int64_t InlineCapacity>
Index Pool<T, Index, Lock, InlineCapacity>::ptrToIdx(T* ptr) const noexcept {
    Node* node_ptr{ reinterpret_cast<Node*>(ptr) };
    if constexpr (inline_) {
        return static_cast<Index>(node_ptr - data_.data());
    } else {
        return static_cast<Index>(node_ptr - data_.get());
    }
}

// empty inline version
template <TriviallyAllocatable T, AllocatorIndex Index, BasicLockable Lock>
class Pool<T, Index, Lock, 0> {
public:
    Pool()                                 = default;
    Pool(const Pool& other)                = delete;
    Pool(Pool&& other) noexcept            = default;
    Pool& operator=(const Pool& other)     = delete;
    Pool& operator=(Pool&& other) noexcept = default;

    union Node {
        Index next;
        T value;

        ~Node() { } // destructor is deleted by default because it doesn't know which to delete
    };

    template <typename... Args>
    requires std::is_nothrow_constructible_v<T, Args...>
    std::pair<T*, Index> allocate(Args&&... args) noexcept { std::unreachable(); }
    void deallocate(T* node) noexcept { std::unreachable(); }
    void deallocate(Index node) noexcept { std::unreachable(); }
    T& get(Index node) noexcept { std::unreachable(); }
    const T& get(Index node) const noexcept { std::unreachable(); }

    Index getNumFree() const noexcept { std::unreachable(); } // number of currently allocated objects
};

}