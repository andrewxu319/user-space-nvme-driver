// incomplete. work on this & merge back into spmc.h if actually needed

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

template <typename T, size_t Capacity, bool Inline = true> // implicitly: `requires (!SpeculativelyCopyable<T>)`. but this is the generic version, so not needed
class Spmc {
public:
    Spmc();
    bool push(T item) noexcept;
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept;
    bool isEmpty() noexcept;
    bool isFull() noexcept;

private:
    static constexpr size_t arr_capacity_{ Capacity + 1 };
    std::conditional_t<Inline, std::array<T, arr_capacity_>, std::vector<T>> data_; // if not inlined, data_ gets its own cache line => vector's extra storage doesnt matter. using this instead of unique_ptr<array> simplifies the code
    alignas(line) std::atomic<size_t> head_; // inclusive. next slot to pop
    alignas(line) std::atomic<size_t> tail_; // exclusive. next empty slot (to push into)

    static_assert(std::has_single_bit(arr_capacity_), "Ring capacity must be one less than a power of 2!");
};

template <typename T, size_t Capacity, bool Inline>
Spmc<T, Capacity, Inline>::Spmc()
    : data_{ },
      head_{ 0 },
      tail_{ 0 } {
    if constexpr (!Inline) {
        data_.resize(Capacity);
    }
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::push(T item) noexcept { // if T is moveable, it gets move constructed into item
    size_t tail_local{ tail_.load(std::memory_order_relaxed) }; // relaxed bc producer is the only one that writes to tail => store is always visible
    size_t head_local{ head_.load(std::memory_order_acquire) };
    // theres a chance we pop now => false failure
    if (tail_local + 1) % arr_capacity_ == head_local) { // if full
        return false;
    }

    data_[tail_local] = std::move(item); // todo: if we actually use this for something moveable, optimize away the extra move. or maybe compiler already does it?
    tail_.store(tail_local + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return true;
}

// need a claimed & a published counter
template <typename T, size_t Capacity, bool Inline>
std::conditional_t<Nullable<T>, T, std::optional<T>> Spmc<T, Capacity, Inline>::pop() noexcept {
    size_t head_local{ head_.load(std::memory_order_acquire) }; // multiple threads can write to head
    size_t tail_local{ tail_.load(std::memory_order_acquire) };
    if (head_local == tail_local) {
        // do this to avoid assuming default constructibility
        if constexpr (NullablePtr<T>) {
            return nullptr;
        } else {
            return std::nullopt;
        }
    }

    T result{ std::move(data_[head_local]) };
    head_.store((head_local + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return result;
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::isEmpty() noexcept {
    return head_.load(std::memory_order_relaxed) == tail_.load(std::memory_order_relaxed);
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::isFull() noexcept {
    return ((tail_.load(std::memory_order_relaxed) + 1) % arr_capacity_) == head_.load(std::memory_order_relaxed);
}

// T& operator[] (size_t idx) {
//	return data_[(head_ + idx + 1) % arr_capacity_ ];
// }

}