// TODO: BATCHED POP (template pop() to unroll loop if possible)
// let the caller own the pop buffer (bc each thread needs its own pop buffer)

// THIS IS A PLACEHOLDER. CODE IS IDENTICAL TO Spmc

#include "data_structures/ring/Ring.h"
#include "utils/types.h"

#include <array>
#include <atomic>
#include <bit>
#include <optional>
#include <vector>

namespace nvme_driver::data_structures::ring
{

template <typename T, size_t Capacity, bool Inline = true>
class Spmc {
public:
    bool push(T item) noexcept { std::unreachable(); };
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept { std::unreachable(); };

    using ValueT = T; // helps the Ring concept
};

static_assert(Ring<Spmc<std::array<int, 512>, 256, true>>);

/////////////////////////////////////////////////////////////

template <typename T, size_t Capacity, bool Inline>
requires (SpeculativelyCopyable<T>)
class Spmc<T, Capacity, Inline> {
public:
    Spmc();
    bool push(T item) noexcept;
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept;

    using ValueT = T; // helps the Ring concept

private:
    std::conditional_t<Inline, std::array<T, Capacity>, std::vector<T>> data_; // if not inlined, data_ gets its own cache line => vector's extra storage doesnt matter. using this instead of unique_ptr<array> simplifies the code

    // cache line
    alignas(line) std::atomic<size_t> head_; // inclusive. next slot to pop

    // cache line
    alignas(line) std::atomic<size_t> tail_; // exclusive. next empty slot (to push into)
    size_t head_cached_;

    // do this to avoid assuming default constructibility
    // can't use ternary operator because it needs the return types to be identical
    static constexpr auto null_{ [] {
        if constexpr (NullablePtr<T>) {
            return nullptr;
        } else {
            return std::nullopt;
        }
    }() };

    static_assert(std::has_single_bit(Capacity), "Ring capacity must be a power of 2!");
};

static_assert(Ring<Spmc<int, 256, true>>);

template <typename T, size_t Capacity, bool Inline>
requires (SpeculativelyCopyable<T>)
Spmc<T, Capacity, Inline>::Spmc()
    : data_{ },
      head_{ 0 },
      tail_{ 0 },
      head_cached_{ 0 } {
    if constexpr (!Inline) {
        data_.resize(Capacity); // value initializes
    }
}

template <typename T, size_t Capacity, bool Inline>
requires (SpeculativelyCopyable<T>)
bool Spmc<T, Capacity, Inline>::push(T item) noexcept {
    size_t tail_local{ tail_.load(std::memory_order_relaxed) }; // relaxed bc producer is the only one that writes to tail => store is always visible

    // theres a chance we pop now => false failure
    if (tail_local == head_cached_ + Capacity) { // if full
        size_t head_cached_new{ head_.load(std::memory_order_acquire) };
        if (head_cached_new == head_cached_) { // double check with new value. also, check equality with head_cached_new to safe an add... idk if that actually saves an add
            head_cached_ = head_cached_new;
            return false;
        }
        head_cached_ = head_cached_new;
    }

    data_[tail_local % Capacity] = item;
    tail_.store(tail_local + 1, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return true;
}

template <typename T, size_t Capacity, bool Inline>
requires (SpeculativelyCopyable<T>)
std::conditional_t<Nullable<T>, T, std::optional<T>> Spmc<T, Capacity, Inline>::pop() noexcept {
    // multiple consumers can try to pop the same item & copy out the contents, but only one succeeds

    size_t head_local{ head_.load(std::memory_order_acquire) }; // multiple threads can write to head
    size_t tail_local{ tail_.load(std::memory_order_acquire) };
    if (head_local == tail_local) {
        return null_;
    }

    T result{ data_[head_local % Capacity] };
    if (head_.compare_exchange_strong(head_local, head_local + 1, std::memory_order_release, std::memory_order_relaxed)) { // on failure, this is a load. release isn't legal. use relaxed because we don't need acquire
        return result;
    } else {
        return null_;
    }
}

}