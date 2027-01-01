// wrote this a while ago

// TODO: heap storage?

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
class Spsc {
public:
    Spsc();
    bool push(T item) noexcept;
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept;

    using ValueT = T; // helps the Ring concept

private:
    std::conditional_t<Inline, std::array<T, Capacity>, std::vector<T>> data_; // if not inlined, data_ gets its own cache line => vector's extra storage doesnt matter. using this instead of unique_ptr<array> simplifies the code
    alignas(line) std::atomic<size_t> head_; // inclusive. next slot to pop
    alignas(line) std::atomic<size_t> tail_; // exclusive. next empty slot (to push into)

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

static_assert(Ring<Spsc<int, 256, true>>);

template <typename T, size_t Capacity, bool Inline>
Spsc<T, Capacity, Inline>::Spsc()
    : data_{ },
      head_{ 0 },
      tail_{ 0 } {
    if constexpr (!Inline) {
        data_.resize(Capacity); // value initializes
    }
}

template <typename T, size_t Capacity, bool Inline>
bool Spsc<T, Capacity, Inline>::push(T item) noexcept { // if T is moveable, it gets move constructed into item
    size_t tail_local{ tail_.load(std::memory_order_relaxed) }; // relaxed bc producer is the only one that writes to tail => store is always visible
    size_t head_local{ head_.load(std::memory_order_acquire) };
    // theres a chance we pop now => false failure
    if (tail_local == head_local + Capacity) { // if full
        return false;
    }

    data_[tail_local % Capacity] = std::move(item); // todo: if we actually use this for something moveable, optimize away the extra move. or maybe compiler already does it?
    tail_.store(tail_local + 1, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return true;
}

template <typename T, size_t Capacity, bool Inline>
std::conditional_t<Nullable<T>, T, std::optional<T>> Spsc<T, Capacity, Inline>::pop() noexcept {
    size_t head_local{ head_.load(std::memory_order_relaxed) }; // relaxed bc consumer is the only one that writes to head => store is always visible
    size_t tail_local{ tail_.load(std::memory_order_acquire) };
    if (head_local == tail_local) {
        return null_;
    }

    T result{ std::move(data_[head_local % Capacity]) };
    head_.store(head_local + 1, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return result;
}

}