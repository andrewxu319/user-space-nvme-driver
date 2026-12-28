// 1 channel per submitter, ie each submitter maps to 1 completer (but not vice versa)
// later todo: allow choosing the completer at submission. make completer an array of rings

#pragma once

#include "driver/Callback.h"
#include "runtime/Runtime.h"
#include "utils/types.h"

#include <atomic>
#include <optional>

namespace nvme_driver::runtime
{

// have this base class so Completer can access num_in_flight without templating on config
struct SubmitterCtxBase {
    alignas(line) std::atomic<size_t> num_in_flight; // used by drain()
private:
    [[maybe_unused]] char padding_[line - sizeof(num_in_flight)]; // pad manually. too tricky to manage alignment for ConditionalVars
}

template <Config config>
struct SubmitterCtx : public SubmitterCtxBase {
    // different threads might access the fields at the same time & write to num_in_flight
    // TODO: figure out whether to align sq and completer to cache line
    [[no_unique_address]] ConditionalVar<SqHandle, config.client_submitters> sq;
    [[no_unique_address]] ConditionalVar<void*, config.client_completers> completer; // one of two types

    SubmitterCtx(ConditionalVar<SqHandle, config.client_submitters> sq, ConditionalVar<void*, config.client_completers> completer)
        : num_in_flight{ },
          sq{ sq },
          completer{ completer } { }

    // need two levels of callbacks even in reactor completion, because the reactor needs to decrement in flight counter at the end
    template <bool share_completer>
    static void reap_callback_fn(SubmitterCtxBase* ctx, Request& req) noexcept {
        if contexpr (config.client_completers) {
            SubmitterCtx<config>* ctx_typed{ static_cast<SubmitterCtx<config>*>(ctx) }; // need to pass a base ctx to prevent static_cast between the base and derived (they start at different addresses within the struct)
            Completer<share_completer>* completer{ static_cast<Completer<share_completer>*>(ctx_typed->completer) };
            bool status{ completer->pushRing(&req) }; // req passes client_callback to completer
            if (!status) {
                // TODO
            }
        } else {
            {
                Request::Handle req_handle{ &req };
                req.client_callback();
            }
            ctx->num_in_flight.fetch_sub(1, std::memory_order_release);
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
        // thread-safe because this sq is private to us
        Callback reap_callback{ Callback::make<SubmitterCtxBase::reap_callback_fn<mode.share_completer>, SubmitterCtxBase>{ ctx_ } }; // pointer access optimized away
        auto req_expected{ ctx_->sq->submitIoCmdAsync(cmd, reap_callback, client_callback) };

        if (!req_expected.has_value) {
            return false;
        }
        req_expected->release();

    } else {
        if (!reactor_->pushSubmissionRing(cmd, client_callback, ctx_)) {
            return false;
        }
    }

    ctx_->num_in_flight.fetch_add(1, std::memory_order_release);

    return true;
}
}