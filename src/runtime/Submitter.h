// 1 channel per submitter, ie each submitter maps to 1 completer (but not vice versa)
// later todo: allow choosing the completer at submission. make completer an array of rings

#pragma once

#include "driver/Callback.h"
#include "runtime/Channel.h"
#include "runtime/Config.h"
#include "utils/types.h"

#include <atomic>
#include <optional>

namespace nvme_driver::runtime
{

template <Config config>
struct SubmitterCtx {
    // different threads might access the fields at the same time & write to num_in_flight
    // TODO: figure out whether to align sq and completer to cache line
    [[no_unique_address]] ConditionalVar<SqHandle, config.client_submitters> sq;
    [[no_unique_address]] ConditionalVar<Completer<Agent::Client, config>*, config.client_completers> completer;
    alignas(line) std::atomic<size_t> num_in_flight; // used by drain()

    // only used when config.client_completers
    static void reap_callback_fn(SubmitterCtx<config>* ctx, const Request& req) noexcept {
        if contexpr (config.client_completers) {
            assert(completer);
            // we should be in Reactor, in reap()
            Completer<Agent::Client, config>* completer{ ctx->completer };
            completer->pushRing(&req); // req passes client_callback to completer
        } else {
            // not sure? might need an extra complete() function to decrement submitter's in_flight counter => 2 callbacks either way
        }
    };
};

// essentially a moveable handle + underlying resource pattern. but since Submitter/Completer are the only ones exposed to the application, we use short names for those and avoid calling these handles
// didn't make this a unique_ptr because then we'd have to template SubmitterCtx on mode
template <ChannelMode mode, Config config>
class Submitter {
public:
    Submitter(SubmitterCtx& ctx, Reactor& reactor); // use reference to make sure we don't try to call the constructor in the application with a bad ctx pointer
    ~Submitter();
    Submitter(const Submitter& other) = delete;
    Submitter(Submitter&& other) noexcept;
    Submitter& operator=(const ChanneL& other) = delete;
    Submitter& operator=(Submitter&& other) noexcept;

    bool submit(const IoSqe& cmd, Callback client_callback);
    void drain(); // waits for all of its in flight requests to complete. call this in the destructor

private:
    SubmitterCtx<config>* ctx_;
    Reactor* reactor_;
};

template <ChannelMode mode, Config config>
Submitter<mode, config>::Submitter(SubmitterCtx& ctx, Reactor& reactor)
    : ctx_{ &ctx },
      reactor_{ &reactor } {
}

template <ChannelMode mode, Config config>
bool Submitter<mode, config>::submit(const IoSqe& cmd, Callback client_callback) {
    // construct reap_callback in the reactor to make the pool smaller

    if constexpr (mode.submitter == Agent::Client) {
        std::expected<Request::Handle, SubmissionQueue::Status> req_expected;
        if constexpr (mode.completer == Agent::Client) {
            // thread-safe because this sq is private to us
            Callback reap_callback{ Callback::make<SubmitterCtx<config>::reap_callback_fn, SubmitterCtx<config>>{ ctx_ } }; // pointer access optimized away
            req_expected = ctx_->sq->submitIoCmdAsync(cmd, reap_callback, client_callback);
        } else {
            req_expected = ctx_->sq->submitIoCmdAsync(cmd, client_callback);
        }
        if (!req_expected.has_value) {
            return false;
        }
        req_expected->release();

    } else {
        if (!reactor_->pushSubmissionRing(cmd, client_callback, ctx_)) {
            return false;
        }
    }

    ctx_->num_in_flight.fetch_add(1, std::memory_order_relaxed); // TODO: think more about ordering

    return true;
}
}