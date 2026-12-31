// 1 channel per submitter, ie each submitter maps to 1 completer (but not vice versa)
// later todo: allow choosing the completer at submission. make completer an array of rings

#pragma once

#include "driver/Callback.h"
#include "runtime/Config.h"
#include "utils/types.h"

#include <atomic>
#include <optional>
#include <thread>

namespace nvme_driver::runtime
{

template <Config config>
class Reactor;

template <Channel channel>
class Completer;

// have this base class so Completer can access num_in_flight without templating on config
struct SubmitterCtxBase {
    alignas(line) std::atomic<size_t> num_in_flight{ }; // used by drain()
private:
    [[maybe_unused]] char padding_[line - sizeof(num_in_flight)]; // pad manually. too tricky to manage alignment for ConditionalVars
};

template <Config config>
struct SubmitterCtx : public SubmitterCtxBase {
    // different threads might access the fields at the same time & write to num_in_flight
    // TODO: figure out whether to align sq and completer to cache line
    [[no_unique_address]] ConditionalVar<SqHandle, config.client_submitters> sq;
    [[no_unique_address]] ConditionalVar<void*, config.client_completers> completer; // one of two types

    SubmitterCtx(ConditionalVar<SqHandle, config.client_submitters> sq, ConditionalVar<void*, config.client_completers> completer) noexcept
        : sq{ std::move(sq) },
          completer{ completer } { }

    // need two levels of callbacks even in reactor completion, because the reactor needs to decrement in flight counter at the end
    template <Channel channel>
    static void reap_callback_fn(SubmitterCtxBase* ctx, Request& req) noexcept {
        if constexpr (channel.completer == Agent::Client) {
            SubmitterCtx<config>* ctx_typed{ static_cast<SubmitterCtx<config>*>(ctx) };
            Completer<channel>* completer{ static_cast<Completer<channel>*>(ctx_typed->completer) };
            bool status{ completer->pushRing(&req) }; // req passes client_callback to completer
            logging::checkCondition(status); // completer queue shouldnt get full at all
        } else {
            // channel.completer == Agent::Reactor
            {
                Request::Handle req_handle{ &req };
                req.client_callback(req);
            }
            ctx->num_in_flight.fetch_sub(1, std::memory_order_release);
        }
    };
};

// essentially a moveable handle + underlying resource pattern. but since Submitter/Completer are the only ones exposed to the application, we use short names for those and avoid calling these handles
// didn't make this a unique_ptr because then we'd have to template SubmitterCtx on channel
template <Channel channel, Config config>
class Submitter {
public:
    explicit Submitter(SubmitterCtx<config>& ctx, Reactor<config>& reactor); // use reference to make sure we don't try to call the constructor in the application with a bad ctx pointer
    ~Submitter();
    Submitter(const Submitter& other) = delete;
    Submitter(Submitter&& other) noexcept;
    Submitter& operator=(const Submitter& other) = delete;
    Submitter& operator=(Submitter&& other) noexcept;

    bool submit(const IoSqe& cmd, Callback client_callback);
    bool isDrained() const noexcept;
    
    template <typename F = void(*)()> // default to type of yield(). can't deduce this, so must provide explicitly
    void drain(F&& idle = std::this_thread::yield) const noexcept (std::is_nothrow_invocable_v<F&>); // waits for all of its in flight requests to complete. call this in the destructor

private:
    Reactor<config>* reactor_;
    SubmitterCtx<config>* ctx_; // not using a unique_ptr here because if i do that, the deleter will need to access reactor_. that requires storing reactor_ inside the unique_ptr, which makes retriving reactor_ for other purposes weird
};

template <Channel channel, Config config>
Submitter<channel, config>::Submitter(SubmitterCtx<config>& ctx, Reactor<config>& reactor)
    : ctx_{ &ctx },
      reactor_{ &reactor } {
}

template <Channel channel, Config config>
Submitter<channel, config>::~Submitter() {
    drain();
    if (reactor_) { // catch empty moved-from objects
        reactor_->deallocateSubmitterCtx(ctx_);
    }
}

template <Channel channel, Config config>
Submitter<channel, config>::Submitter(Submitter&& other) noexcept
    : ctx_{ std::move(other.ctx_) },
      reactor_{ std::exchange(other.reactor_, nullptr) } {
}

template <Channel channel, Config config>
Submitter<channel, config>& Submitter<channel, config>::operator=(Submitter&& other) noexcept {
    if (&other == this) {
        return *this;
    }

    ctx_     = std::move(other.ctx_);
    reactor_ = std::exchange(other.reactor_, nullptr);

    return *this;
}

template <Channel channel, Config config>
bool Submitter<channel, config>::submit(const IoSqe& cmd, Callback client_callback) {
    // construct reap_callback in the reactor to make the pool smaller

    // even for shared sq, we need to construct reap_callback here because the reactor doesn't have access to the channel parameter
    Callback reap_callback{ Callback::make<SubmitterCtx<config>::template reap_callback_fn<channel>, SubmitterCtxBase>(ctx_) }; // pointer access optimized away

    if constexpr (channel.submitter == Agent::Client) {
        // thread-safe because this sq is private to us
        auto req_expected{ ctx_->sq->submitIoCmdAsync(cmd, reap_callback, client_callback) };

        if (!req_expected) {
            return false;
        }
        req_expected->release();

    } else {
        if (!reactor_->pushSubmissionRing(cmd, reap_callback, client_callback)) {
            return false;
        }
    }

    ctx_->num_in_flight.fetch_add(1, std::memory_order_release);

    return true;
}

template <Channel channel, Config config>
bool Submitter<channel, config>::isDrained() const noexcept {
    return (ctx_->num_in_flight.load(std::memory_order_acquire) == 0);
}

template <Channel channel, Config config>
template <typename F>
void Submitter<channel, config>::drain(F&& idle) const noexcept (std::is_nothrow_invocable_v<F&>) {
    while (!isDrained()) {
        idle();
    }
}

}