#include "data_structures/ring/Ring.h"
#include "utils/types.h"

#include <array>
#include <atomic>

template <typename T, size_t Capacity, size_t NumProducers, bool Inline = true>
class Spmc {
public:
    bool push(T item) noexcept { std::unreachable(); };
    std::conditional_t<Nullable<T>, T, std::optional<T>> pop() noexcept { std::unreachable(); };

    using ValueT = T; // helps the Ring concept
};

static_assert(Ring<Spmc<std::array<int, 512>, 256, true>>);
