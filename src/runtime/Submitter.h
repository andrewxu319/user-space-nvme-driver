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

template <Channel channel, Config config>
class Submitter;

template <Channel channel>
class Completer;

// have this base class so Completer can access num_in_flight without templating on config
struct SubmitterCtxBase {
    alignas(line) std::atomic<size_t> num_in_flight{ }; // used by drain()
    Callback::Fn reap_callback_fn_ptr{ }; // TODO: setters & getters for access control?

private:
    [[maybe_unused]] char padding_[line - sizeof(num_in_flight) - sizeof(reap_callback_fn_ptr)]; // pad manually. too tricky to manage alignment for ConditionalVars
};

template <Config config>
struct SubmitterCtx : public SubmitterCtxBase {
    // potential todo: move constructor / assignment operator?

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

struct Submission {
    IoSqe cmd;
    Callback callback;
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
    size_t submit(std::span<const Submission> submissions); // batched
    bool isDrained() const noexcept;

    template <typename F = void (*)()> // default to type of yield(). can't deduce this, so must provide explicitly
    void drain(F&& idle = std::this_thread::yield) const noexcept(std::is_nothrow_invocable_v<F&>); // waits for all of its in flight requests to complete. call this in the destructor

private:
    Reactor<config>* reactor_;
    SubmitterCtx<config>* ctx_; // not using a unique_ptr here because if i do that, the deleter will need to access reactor_. that requires storing reactor_ inside the unique_ptr, which makes retriving reactor_ for other purposes weird
};

template <Channel channel, Config config>
Submitter<channel, config>::Submitter(SubmitterCtx<config>& ctx, Reactor<config>& reactor)
    : ctx_{ &ctx },
      reactor_{ &reactor } {
    ctx.reap_callback_fn_ptr = Callback::make<SubmitterCtx<config>::template reap_callback_fn<channel>, SubmitterCtxBase>(nullptr).fn; // the argument doesn't matter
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

    drain();
    if (reactor_) { // catch empty moved-from objects
        reactor_->deallocateSubmitterCtx(ctx_);
    }

    ctx_     = std::move(other.ctx_);
    reactor_ = std::exchange(other.reactor_, nullptr);

    return *this;
}

template <Channel channel, Config config>
bool Submitter<channel, config>::submit(const IoSqe& cmd, Callback client_callback) {
    if constexpr (channel.submitter == Agent::Client) {
        Callback reap_callback{ ctx_->reap_callback_fn_ptr, ctx_ };
        Request::Handle req{ ctx_->sq->submitIoCmdAsync(cmd, reap_callback, client_callback) };
        if (!req) {
            return false;
        }
        req.release();

    } else {
        if (!reactor_->pushSubmissionRing(cmd, client_callback, ctx_)) {
            return false;
        }
    }

    ctx_->num_in_flight.fetch_add(1, std::memory_order_release);

    return true;
}

template <Channel channel, Config config>
size_t Submitter<channel, config>::submit(std::span<const Submission> submissions) {
    size_t submitted{ };
    if constexpr (channel.submitter == Agent::Client) {
        Callback reap_callback{ ctx_->reap_callback_fn_ptr, ctx_ };
        for (const Submission& submission : submissions) {
            const IoSqe& cmd{ submission.cmd };
            const Callback& client_callback{ submission.callback };
            assert(client_callback.fn && client_callback.ctx && ctx_);
            Request::Handle req{ ctx_->sq->post(cmd, reap_callback, client_callback) };
            if (!req) {
                break; // full. early exit
            }
            req.release();
            submitted++;
        }
        ctx_->sq->ringDoorbell();
    } else {
        submitted += reactor_->pushSubmissionRing(submissions, ctx_);
    }

    ctx_->num_in_flight.fetch_add(submitted, std::memory_order_release); // IMPORTANT: if eventually multiple threads can share a submitter, add submissions.size() to num_in_flight at the start, then subtract the difference at the end. this prevents premature drain by another thread

    return submitted;
}

template <Channel channel, Config config>
bool Submitter<channel, config>::isDrained() const noexcept {
    return (ctx_->num_in_flight.load(std::memory_order_acquire) == 0);
}

template <Channel channel, Config config>
template <typename F>
void Submitter<channel, config>::drain(F&& idle) const noexcept(std::is_nothrow_invocable_v<F&>) {
    while (!isDrained()) {
        idle();
    }
}

}