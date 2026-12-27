// wrote this a while ago

#include <array>
#include <atomic>
#include <bit>
#include <optional>

template <typename T, size_t Capacity>
class Spsc {
public:
    Spsc();
    bool push_back(T item);
    std::optional<T> pop_front(T* dest);
    bool empty();
    bool full();

private:
    static constexpr size_t arr_capacity_{ Capacity + 1 };
    std::array<T, arr_capacity_> data_;
    alignas(std::hardware_destructive_interference_size) std::atomic<size_t> start_; // exclusive
    alignas(std::hardware_destructive_interference_size) std::atomic<size_t> end_; // inclusive

    static_assert(std::has_single_bit(arr_capacity_), "Ring capacity must be one less than a power of 2!");
};

template <typename T, size_t Capacity>
Spsc<T, Capacity>::Spsc()
    : data_{ },
      start_{ 0 },
      end_{ 0 } { }

template <typename T, size_t Capacity>
bool Spsc<T, Capacity>::push_back(T item) {
    size_t end_local{ end_.load(std::memory_order_relaxed) };
    size_t start_local{ start_.load(std::memory_order_acquire) };
    // theres a chance we pop_front now => false failure
    if ((end_local + 1) % arr_capacity_ == start_local) { // if full
        return false;
    }

    data_[end_local] = item;
    end_.store((end_local + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return true;
}

template <typename T, size_t Capacity>
std::optional<T> Spsc<T, Capacity>::pop_front(T* dest) {
    size_t start_local{ start_.load(std::memory_order_relaxed) };
    size_t end_local{ end_.load(std::memory_order_acquire) };
    if (start_local == end_local) {
        return std::nullopt;
    }

    T result{ data_[start_local] };
    start_.store((start_ + 1) % arr_capacity_, std::memory_order_release); // for mpmc: might have to do compare-exchange
    return result;
}

template <typename T, size_t Capacity>
bool Spsc<T, Capacity>::empty() {
    return start_.load(std::memory_order_relaxed) == end_.load(std::memory_order_relaxed);
}

template <typename T, size_t Capacity>
bool Spsc<T, Capacity>::full() {
    return ((end_.load(std::memory_order_relaxed) + 1) % arr_capacity_) == start_.load(std::memory_order_relaxed);
}

// T& operator[] (size_t idx) {
//	return data_[(start_ + idx + 1) % arr_capacity_ ];
// }