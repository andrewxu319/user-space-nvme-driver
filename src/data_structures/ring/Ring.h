#pragma once

// abstract interface for the lock-free ring buffer

#include <concepts>
#include <optional>
#include <type_traits>

#include "utils/types.h"

namespace nvme_driver::data_structures::ring
{
// if ring holds a Nullable, pop() returns T instead of std::optional<T>. i don't think anyone will pass an optional to a ring though
template <typename T>
concept NullablePtr = std::constructible_from<T, std::nullptr_t> && std::equality_comparable_with<T, std::nullptr_t>;

template <typename T>
concept NullableOptional = std::constructible_from<T, std::nullopt_t> && std::equality_comparable_with<T, std::nullopt_t>;

template <typename T>
concept Nullable = (NullablePtr<T> || NullableOptional<T>);

template <typename T>
concept SpeculativelyCopyable = (std::is_trivially_copyable_v<T> && sizeof(T) <= line); // the cache line threshold is a bit arbitrary. can tweak

template <typename F, typename T> // constrained type goes first
concept RingCallback = std::is_nothrow_invocable_v<F&, size_t, T&>;

template <typename R>
concept Ring = requires(R& ring, R::ValueT item) {
    { ring.push(item) } noexcept -> std::same_as<bool>;
    { ring.pop() } noexcept -> std::same_as<std::conditional_t<Nullable<typename R::ValueT>, typename R::ValueT, std::optional<typename R::ValueT>>>;
};

}