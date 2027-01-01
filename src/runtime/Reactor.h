/**
 * reactor = i/o thread. owns one or more queue groups
 * 2 submission modes: via dedicated sqs or via a shared sq, managed by the reactor, through mpsc (or multiple spsc?) queues
 * 2 completion modes: either reactor sends completed requests back via 1 spsc per thread, or have another completion thread poll the cq & run callback functions
 * * logical consequence: have a setting for multiple completion threads, maybe mapping channel id to completion thread
 * * logical consequence: map every channel to its own application (submitter) thread => effectively identical as 1 spsc per thread
 * * decide who reaps the cq
 *
 * update: thought more about it. this boils down to 2 configurations for each channel: who submits the sqs (application thread or reactor) and who runs the callback functions (reactor, application thread, or some other thread). the reactor thread always polls the cq
 * and so this is really just { submission, callback } x { reactor, another thread }
 *
 * planning for deferred callbacks (on another thread): have a makeCallback() function that produces a Callback that pushes the original Callback onto a ring
 */

/**
 * fancy todo's:
 * * in makeChannel(), check channel channel against config to make sure channel is valid at compile time
 */

#pragma once

#include "data_structures/ring/Mpsc.h"
#include "driver/NvmeDriver.h"
#include "memory_allocators/Pool.h"
#include "runtime/Config.h"
#include "runtime/Submitter.h"
#include "utils/types.h"

#include <mutex>
#include <optional>
#include <thread>

namespace nvme_driver::runtime
{

// Config is a type deduced with ctad. Config is the actual config object
template <Config config>
class Reactor {
    using ConfigT = decltype(config);

    // 2 callback layers: outer callback called in reap() that pushes the inner callback (the actual client callback) into the completor queue. we'll call them "reap callback" and "client callback"

public:
    explicit Reactor(NvmeDriver& driver, uint32_t cq_depth, uint32_t shared_sq_depth);

    ~Reactor()                                   = default;
    Reactor(const Reactor& other)                = delete;
    Reactor(Reactor&& other) noexcept            = delete;
    Reactor& operator=(const Reactor& other)     = delete;
    Reactor& operator=(Reactor&& other) noexcept = delete;

    // specialization doesn't work because it can't change function parameters
    template <Channel channel>
    std::optional<Submitter<channel, config>> makeSubmitter(uint32_t sq_depth, Completer<channel>& completer); // convenient version that works for all channel configurations
    template <Channel channel>
    std::optional<Submitter<channel, config>> makeSubmitter(uint32_t sq_depth)
        requires (channel.completer == Agent::Reactor); // convenient version that works for either submitter agent
    template <Channel channel>
    std::optional<Submitter<channel, config>> makeSubmitter(Completer<channel>& completer)
        requires (channel.submitter == Agent::Reactor && channel.completer == Agent::Client);
    template <Channel channel>
    std::optional<Submitter<channel, config>> makeSubmitter()
        requires (channel.submitter == Agent::Reactor && channel.completer == Agent::Reactor);

    template <Channel channel>
    std::optional<Completer<channel>> makeCompleter()
        requires (channel.completer == Agent::Client);

    void deallocateSubmitterCtx(SubmitterCtx<config>* ctx);
    void deallocateCompleterCtx(CompleterRingBytes* ring); // take the bytes to avoid unnecessary template bloat

    // CALLED BY SUBMITTER THREAD
    bool pushSubmissionRing(const IoSqe& cmd, Callback client_callback, SubmitterCtxBase* ctx) noexcept; // pass pointer instead of index to save some arithmetic
    size_t pushSubmissionRing(std::span<const Submission> submissions, SubmitterCtxBase* ctx) noexcept;

    void run(std::stop_token stop_token); // continuously poll

private:
    CqHandle cq_; // declare this before the context so that context doesnt get destroyed while commands are still in flight

    // used to create / destroy submitters/completers. alloc/dealloc are not hot path, but access is, so we put it on the stack
    Pool<SubmitterCtx<config>, size_t, std::mutex, config.max_num_client_submitters> submitter_ctx_pool_;
    [[no_unique_address]] Pool<CompleterRingBytes, size_t, std::mutex, config.max_num_client_completers> completer_ctx_pool_; // store raw bytes because completer rings have differing types (but same size). add [[no_unique_address]] in case the pool is empty

    // shared cq channel
    struct SubmissionRingEntry {
        IoSqe cmd;
        Callback client_callback;
        [[no_unique_address]] ConditionalVar<SubmitterCtxBase*, config.submission_ring_mpsc> ctx;
    };
    using SubmissionRing = data_structures::ring::Mpsc<SubmissionRingEntry, config.submission_ring_capacity>;
    [[no_unique_address]] ConditionalVar<SubmissionRing, config.reactor_submitters> submission_ring_; // assume at least 2 producers bc otherwise no point using a shared sq
    [[no_unique_address]] ConditionalVar<SqHandle, config.reactor_submitters> shared_sq_;

    NvmeDriver& driver_;
};

template <Config config>
Reactor<config>::Reactor(NvmeDriver& driver, uint32_t cq_depth, uint32_t shared_sq_depth)
    : submitter_ctx_pool_{ },
      completer_ctx_pool_{ },
      submission_ring_{ },
      cq_{ driver.makeCq(cq_depth) },
      shared_sq_{ conditionallyEval<config.reactor_submitters>([&] { // clang-format off
          return driver.makeSq(shared_sq_depth, cq_);
      }) }, // clang-format on
      driver_{ driver } { }

template <Config config>
template <Channel channel>
std::optional<Submitter<channel, config>> Reactor<config>::makeSubmitter(uint32_t sq_depth, Completer<channel>& completer) {
    if constexpr (channel.submitter == Agent::Client && channel.completer == Agent::Reactor) {
        return makeSubmitter(sq_depth);
    } else if constexpr (channel.submitter == Agent::Reactor && channel.completer == Agent::Client) {
        return makeSubmitter(completer);
    } else if constexpr (channel.submitter == Agent::Reactor && channel.completer == Agent::Reactor) {
        return makeSubmitter();
    } else { // clang-format off
        SubmitterCtx<config>* ctx{
            submitter_ctx_pool_.allocate(
                conditionallyEval<config.client_submitters>([&]{
                    return driver_.makeSq(sq_depth, cq_);
                }
            ), &completer).first
        }; // clang-format on
        if (!ctx) [[unlikely]] {
            return std::nullopt;
        }
        return std::make_optional<Submitter<channel, config>>(*ctx, *this);
    }
}

template <Config config>
template <Channel channel>
std::optional<Submitter<channel, config>> Reactor<config>::makeSubmitter(uint32_t sq_depth)
    requires (channel.completer == Agent::Reactor)
{
    if constexpr (channel.submitter == Agent::Reactor) {
        return makeSubmitter<channel>();
    }

    // clang-format off
    SubmitterCtx<config>* ctx{
        submitter_ctx_pool_.allocate(
            conditionallyEval<config.client_submitters>([&]{
                return driver_.makeSq(sq_depth, cq_);
            }
        ), nullptr).first
    }; // clang-format on
    if (!ctx) [[unlikely]] {
        return std::nullopt;
    }
    return std::make_optional<Submitter<channel, config>>(*ctx, *this);
}

template <Config config>
template <Channel channel>
std::optional<Submitter<channel, config>> Reactor<config>::makeSubmitter(Completer<channel>& completer)
    requires (channel.submitter == Agent::Reactor && channel.completer == Agent::Client)
{ // clang-format off
    SubmitterCtx<config>* ctx{
        submitter_ctx_pool_.allocate(
            decltype(SubmitterCtx<config>::sq){}, // do this just to avoid implicit conversion. recall that this field is a ConditionalVar
            &completer
        ).first
    }; // clang-format on
    if (!ctx) [[unlikely]] {
        return std::nullopt;
    }
    return std::make_optional<Submitter<channel, config>>(*ctx, *this);
}

template <Config config>
template <Channel channel>
std::optional<Submitter<channel, config>> Reactor<config>::makeSubmitter()
    requires (channel.submitter == Agent::Reactor && channel.completer == Agent::Reactor)
{ // clang-format off
    SubmitterCtx<config>* ctx{
        submitter_ctx_pool_.allocate(
            decltype(SubmitterCtx<config>::sq){}, // do this just to avoid implicit conversion. recall that this field is a ConditionalVar
            nullptr
        ).first
    }; // clang-format on
    if (!ctx) [[unlikely]] {
        return std::nullopt;
    }
    return std::make_optional<Submitter<channel, config>>(*ctx, *this);
}

template <Config config>
template <Channel channel>
std::optional<Completer<channel>> Reactor<config>::makeCompleter()
    requires (channel.completer == Agent::Client)
{
    CompleterRingBytes* ring_bytes{ completer_ctx_pool_.allocate().first };
    if (!ring_bytes) {
        return std::nullopt;
    }

    using Ring = typename Completer<channel>::Ring;
    Ring* ring{ std::construct_at(reinterpret_cast<Ring*>(ring_bytes)) };
    auto deleter{ [this, ring_bytes](Ring* r) {
        std::destroy_at(r);
        completer_ctx_pool_.deallocate(ring_bytes);
    } };
    return std::make_optional<Completer<channel>>(std::shared_ptr<Ring>{ ring, deleter });
}

template <Config config>
void Reactor<config>::deallocateSubmitterCtx(SubmitterCtx<config>* ctx) {
    submitter_ctx_pool_.deallocate(ctx);
}

template <Config config>
void Reactor<config>::deallocateCompleterCtx(CompleterRingBytes* ring) {
    completer_ctx_pool_.deallocate(ring);
}

template <Config config>
bool Reactor<config>::pushSubmissionRing(const IoSqe& cmd, Callback client_callback, SubmitterCtxBase* ctx) noexcept {
    assert(client_callback.fn && client_callback.ctx && ctx);
    if constexpr (config.submission_ring_mpsc) {
        return submission_ring_.push({ cmd, client_callback, ctx });
    } else {
        std::unreachable(); // not yet implemented
    }
}

template <Config config>
size_t Reactor<config>::pushSubmissionRing(std::span<const Submission> submissions, SubmitterCtxBase* ctx) noexcept {
    assert(ctx);
    return submission_ring_.push(submissions.size(), [&](size_t i, SubmissionRingEntry& entry) {
        const Submission& submission{ submissions[i] };
        assert(entry.client_callback.fn && entry.client_callback.ctx);
        entry.cmd             = submission.cmd;
        entry.client_callback = submission.callback;
        if constexpr (config.submission_ring_mpsc) {
            entry.ctx = ctx;
        } else {
            std::unreachable(); // not yet implemented
        }
        i++;
    });
}

template <Config config>
void Reactor<config>::run(std::stop_token stop_token) {
    std::optional<SubmissionRingEntry> entry_optional{ };
    while (!stop_token.stop_requested()) {
        if constexpr (config.reactor_submitters) {
            // alternate posting to sq & reaping from cq
            if (entry_optional || (entry_optional = submission_ring_.pop())) { // if there's a previous rejected entry, retry. otherwise, get a new entry
                const SubmissionRingEntry& entry{ *entry_optional };

                SubmitterCtxBase* ctx;
                if constexpr (config.submission_ring_mpsc) {
                    ctx = entry.ctx;
                } else {
                    std::unreachable(); // not yet implemented
                }
                Callback reap_callback{ ctx->reap_callback_fn_ptr, ctx };
                // submit to shared sq
                // do this for both reactor & client completors, bc the callback determines how that part gets handled
                Request::Handle req{ shared_sq_->submitIoCmdAsync(entry.cmd, reap_callback, entry.client_callback) };
                if (req) {
                    req.release();
                    entry_optional.reset();
                }
                // else, sq full. we need to reap & retry with the same entry
            }
        }
        cq_->reap();
    }
}
}
