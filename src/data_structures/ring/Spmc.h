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
    Spmc();
    bool push(T item) noexcept;
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept;
    bool isEmpty() noexcept;
    bool isFull() noexcept;

private:
    static constexpr size_t arr_capacity_{ Capacity + 1 };
    std::conditional_t<Inline, std::array<T, arr_capacity_>, std::vector<T>> data_; // if not inlined, data_ gets its own cache line => vector's extra storage doesnt matter. using this instead of unique_ptr<array> simplifies the code
    alignas(line) std::atomic<size_t> start_; // exclusive
    alignas(line) std::atomic<size_t> end_; // inclusive

    static_assert(std::has_single_bit(arr_capacity_), "Ring capacity must be one less than a power of 2!");
};

template <typename T, size_t Capacity, bool Inline>
Spmc<T, Capacity, Inline>::Spmc()
    : data_{ },
      start_{ 0 },
      end_{ 0 } {
    if constexpr (!Inline) {
        data_.resize(Capacity);
    }
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::push(T item) noexcept { // if T is moveable, it gets move constructed into item
    size_t end_local{ end_.load(std::memory_order_relaxed) };
    size_t start_local{ start_.load(std::memory_order_acquire) };
    // theres a chance we pop now => false failure
    if ((end_local + 1) % arr_capacity_ == start_local) { // if full
        return false;
    }

    data_[end_local] = std::move(item); // todo: if we actually use this for something moveable, optimize away the extra move. or maybe compiler already does it?
    end_.store((end_local + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return true;
}

template <typename T, size_t Capacity, bool Inline>
std::conditional_t<Nullable<T>, T, std::optional<T>> Spmc<T, Capacity, Inline>::pop() noexcept {
    size_t start_local{ start_.load(std::memory_order_relaxed) };
    size_t end_local{ end_.load(std::memory_order_acquire) };
    if (start_local == end_local) {
        // do this to avoid assuming default constructibility
        if constexpr (NullablePtr<T>) {
            return nullptr;
        } else {
            return std::nullopt;
        }
    }

    T result{ std::move(data_[start_local]) };
    start_.store((start_local + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return result;
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::isEmpty() noexcept {
    return start_.load(std::memory_order_relaxed) == end_.load(std::memory_order_relaxed);
}

template <typename T, size_t Capacity, bool Inline>
bool Spmc<T, Capacity, Inline>::isFull() noexcept {
    return ((end_.load(std::memory_order_relaxed) + 1) % arr_capacity_) == start_.load(std::memory_order_relaxed);
}

// T& operator[] (size_t idx) {
//	return data_[(start_ + idx + 1) % arr_capacity_ ];
// }

}