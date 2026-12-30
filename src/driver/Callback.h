// req MIGHT NOT BE NEEDED?? DECIDE LATER

#pragma once

#include <cassert>
#include <concepts>
#include <functional>
#include <type_traits>

namespace nvme_driver
{

class Request;

template <typename FnType, typename T>
concept IsValidCallbackFn = std::is_nothrow_invocable_v<FnType, T*, Request&>;

/**
 * why make everything noexcept: want to make cq reap() atomic, otherwise there can be garbage cq behavior if the callback throws & modifies state
 * other rules:
 * * do not let fn_ call reap()
 * * do not let fn_ free the Request / Request::Handle
 * might decide one day to assert these with cmbc or something
 */
class Callback {
public:
    using Fn = void (*)(void* ctx, Request&) noexcept; // not const Request& because the callback can deallocate the request (e.g. in the runtime)

    constexpr Callback() noexcept = default; // uninitialized
    constexpr Callback(Fn fn, void* ctx) noexcept; // make it constexpr so we can make() at compile time e.g. put it time in a constinit variable

    void operator()(Request& req) const noexcept;

    // create a Callback object from a function
    template <auto F, typename T> // function, context type
    requires (IsValidCallbackFn<decltype(F), T>)
    static constexpr Callback make(T* ctx) noexcept;

    static const Callback nop; // constexpr

    void* ctx;

private:
    Fn fn_;
};

constexpr Callback::Callback(Fn fn, void* ctx) noexcept
    : fn_{ fn },
      ctx{ ctx } {
}

// constexpr fn/variable can only be used in header at compile time if they're visible to header at compile time
// also nop must come after the constructor
constexpr Callback Callback::nop{ [](void*, Request&) noexcept { }, nullptr };

inline void Callback::operator()(Request& req) const noexcept {
    assert(fn_);
    fn_(ctx, req);
}

// to pass a const pointer (let's say const std::string*), do: make<..., const std::string>(...). T can also be automatically deduced & match ctx's constness
template <auto F, typename T>
requires (IsValidCallbackFn<decltype(F), T>)
constexpr Callback Callback::make(T* ctx) noexcept {
    return {
        [](void* ctx, Request& req) noexcept { // type erasure!!
        // turn any callable (one of many callabla types) into a function pointer
        // cast non-const storage back to original type, whether it's const or not
        std::invoke(F, static_cast<T*>(ctx), req);
    },
        const_cast<void*>(static_cast<const void*>(ctx)) // unconditionally remove const for storage. otherwise compilation error if you pass a const pointer
    };
}

}