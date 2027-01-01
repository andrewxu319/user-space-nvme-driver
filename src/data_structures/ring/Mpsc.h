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
class Mpsc {
public:
    Mpsc();
    bool push(T item) noexcept;
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept;

    using ValueT = T; // helps the Ring concept

private:
    std::conditional_t<Inline, std::array<T, Capacity>, std::vector<T>> data_; // if not inlined, data_ gets its own cache line => vector's extra storage doesnt matter. using this instead of unique_ptr<array> simplifies the code
    std::conditional_t<Inline, std::array<std::atomic<size_t>, Capacity>, std::vector<std::atomic<size_t>>> seq_; // "index of the most recent completed push in this slot". the point of this is to prevent popping from an ongoing push. it is not related to keeping pushes separate / making sure producers get different slots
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

static_assert(Ring<Mpsc<int, 256, true>>);

template <typename T, size_t Capacity, bool Inline>
Mpsc<T, Capacity, Inline>::Mpsc()
    : data_{ },
      seq_{ },
      head_{ 0 },
      tail_{ 0 } {
    if constexpr (!Inline) {
        data_.resize(Capacity); // value initializes
        seq_.resize(Capacity);
    }
}

template <typename T, size_t Capacity, bool Inline>
bool Mpsc<T, Capacity, Inline>::push(T item) noexcept { // if T is moveable, it gets move constructed into item
    while (true) {
        size_t tail_local{ tail_.load(std::memory_order_relaxed) }; // relaxed bc we verify it again later. it's not a sufficient condition to modify anything (before the cas at least), i.e. no hidden dependency
        size_t head_local{ head_.load(std::memory_order_acquire) };
        // theres a chance we pop now => false failure
        if (tail_local >= head_local + Capacity) { // if full
            return false;
        }

        if (!tail_.compare_exchange_strong(tail_local, tail_local + 1, std::memory_order_relaxed, std::memory_order_relaxed)) {
            continue;
        }

        data_[tail_local % Capacity] = std::move(item); // todo: if we actually use this for something moveable, optimize away the extra move. or maybe compiler already does it?
        seq_[tail_local % Capacity].store(tail_local / Capacity + 1, std::memory_order_release);
        return true;
    }
}

template <typename T, size_t Capacity, bool Inline>
std::conditional_t<Nullable<T>, T, std::optional<T>> Mpsc<T, Capacity, Inline>::pop() noexcept {
    size_t head_local{ head_.load(std::memory_order_relaxed) }; // relaxed bc consumer is the only one that writes to head => store is always visible

    // empty: don't need a head_local == tail_local check here. the seq_local check covers the empty case

    size_t seq_local{ seq_[head_local % Capacity].load(std::memory_order_acquire) }; // use acquire bc copying out the result depends on the result of this. pairs with the store to seq_ in push()
    if (seq_local < head_local / Capacity + 1) {
        // this prevents popping from a slot with an ongoing push
        // if empty, we also go into this branch (can verify by working it out on paper)
        return null_;
    }

    T result{ std::move(data_[head_local % Capacity]) };
    head_.store(head_local + 1, std::memory_order_release); // use release bc this must come after copying out the result. for mpmc: might have to do compare-exchange
    return result;
}

}