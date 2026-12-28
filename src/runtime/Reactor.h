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
 * * in makeChannel(), check channel mode against config to make sure mode is valid at compile time
 */

#pragma once

#include "data_structures/ring/Mpsc.h"
#include "driver/NvmeDriver.h"
#include "memory_allocators/Pool.h"
#include "runtime/Runtime.h"
#include "utils/types.h"

#include <mutex>
#include <thread>

namespace nvme_driver::runtime
{

// Config is a type deduced with ctad. Config is the actual config object
template <Config config>
class Reactor {
    using ConfigT = decltype(config);
    using PolicyT = typename ConfigT::Policy;

    // 2 callback layers: outer callback called in reap() that pushes the inner callback (the actual client callback) into the completor queue. we'll call them "reap callback" and "client callback"

public:
    explicit Reactor(NvmeDriver& driver, uint32_t cq_depth, uint32_t shared_sq_depth);

    ~Reactor()                                   = default;
    Reactor(const Reactor& other)                = delete;
    Reactor(Reactor&& other) noexcept            = delete;
    Reactor& operator=(const Reactor& other)     = delete;
    Reactor& operator=(Reactor&& other) noexcept = delete;

    // specialization doesn't work because it can't change function parameters
    template <ChannelMode mode>
    Submitter<mode, config> makeSubmitter(uint32_t sq_depth, Completer<mode.share_completer>& completer)
        requires (mode.submitter == Agent::Client && mode.completer == Agent::Client);
    template <ChannelMode mode>
    Submitter<mode, config> makeSubmitter(uint32_t sq_depth)
        requires (mode.submitter == Agent::Client && mode.completer == Agent::Reactor);
    template <ChannelMode mode>
    Submitter<mode, config> makeSubmitter(Completer<mode.share_completer>& completer)
        requires (mode.submitter == Agent::Reactor && mode.completer == Agent::Client);
    template <ChannelMode mode>
    Submitter<mode, config> makeSubmitter()
        requires (mode.submitter == Agent::Reactor && mode.completer == Agent::Reactor);

    // CALLED BY SUBMITTER THREAD
    bool pushSubmissionRing(IoSqe cmd, Callback client_callback, SubmitterCtx<config>* ctx) noexcept; // pass pointer instead of index to save some arithmetic

    void run(std::stop_token stop_token); // continuously poll

private:
    Pool<SubmitterCtx<config>, size_t, std::mutex, config::max_num_client_submitters> submitter_context_pool_; // used to create / destroy submitters. alloc/dealloc are not hot path, but access is, so we put it on the stack

    // shared cq mode
    struct SubmissionRingEntry {
        IoSqe cmd;
        Callback client_callback;
        SubmitterCtx<config>* ctx;
    };
    using SubmissionRing = data_structures::ring::Mpsc<SubmissionRingEntry, config::submission_ring_capacity>;
    [[no_unique_address]] ConditionalVar<SubmissionRing, config.reactor_submitters> submission_ring_; // assume at least 2 producers bc otherwise no point using a shared sq
    CompletionQueue cq_;
    [[no_unique_address]] ConditionalVar<SubmissionQueue, config.reactor_submitter> shared_sq_;

    NvmeDriver& driver_;
};

template <Config config>
Reactor<config>::Reactor(NvmeDriver& driver, uint32_t cq_depth, uint32_t shared_sq_depth)
    : submitter_context_pool_{ },
      submission_ring_{ },
      cq_{ driver.makeCq(cq_depth) },
      shared_sq_{ driver.makeSq(shared_sq_depth, cq_) },
      driver_{ driver } { }

template <Config config>
template <ChannelMode mode>
std::optional<Submitter<mode, config>> Reactor<config>::makeSubmitter(uint32_t sq_depth, Completer<mode.share_completer>& completer)
    requires (mode.submitter == Agent::Client && mode.completer == Agent::Client)
{ // clang-format off
    Submitter<mode, config>* ptr{
        submitter_context_pool_.allocate([&]() { // must conditioanlly initialize this field because makeSq() has side effects
            if constexpr (config.client_submitters) {
                return driver_.makeSq(sq_depth, cq_);
            } else {
                return { };
            }
        }(),
        &completer,
        0).first
    }; // clang-format on
    if (!ptr) {
        return std::nullopt;
    }
    return std::make_optional<Submitter<mode, config>>{ *ptr };
}

template <Config config>
template <ChannelMode mode>
std::optional<Submitter<mode, config>> Reactor<config>::makeSubmitter(uint32_t sq_depth)
    requires (mode.submitter == Agent::Client && mode.completer == Agent::Reactor)
{ // clang-format off
    Submitter<mode, config>* ptr{
        submitter_context_pool_.allocate([&]() { // must conditioanlly initialize this field because makeSq() has side effects
            if constexpr (config.client_submitters) {
                return driver_.makeSq(sq_depth, cq_);
            } else {
                return { };
            }
        }(),
        nullptr,
        0).first
    }; // clang-format on
    if (!ptr) {
        return std::nullopt;
    }
    return std::make_optional<Submitter<mode, config>>{ *ptr };
}

template <Config config>
template <ChannelMode mode>
std::optional<Submitter<mode, config>> Reactor<config>::makeSubmitter(Completer<mode.share_completer>& completer)
    requires (mode.submitter == Agent::Reactor && mode.completer == Agent::Client)
{ // clang-format off
    Submitter<mode, config>* ptr{
        submitter_context_pool_.allocate(
        decltype(SubmitterCtx<config>::sq){}, // do this just to avoid implicit conversion. recall that this field is a ConditionalVar
        &completer,
        0).first
    }; // clang-format on
    if (!ptr) {
        return std::nullopt;
    }
    return std::make_optional<Submitter<mode, config>>{ *ptr };
}

template <Config config>
template <ChannelMode mode>
std::optional<Submitter<mode, config>> Reactor<config>::makeSubmitter()
    requires (mode.submitter == Agent::Reactor && mode.completer == Agent::Client)
{ // clang-format off
    Submitter<mode, config>* ptr{
        submitter_context_pool_.allocate(
        decltype(SubmitterCtx<config>::sq){}, // do this just to avoid implicit conversion. recall that this field is a ConditionalVar
        nullptr,
        0).first
    }; // clang-format on
    if (!ptr) {
        return std::nullopt;
    }
    return std::make_optional<Submitter<mode, config>>{ *ptr };
}

template <Config config>
bool Reactor<config>::pushSubmissionRing(IoSqe cmd, Callback client_callback) noexcept {
    return submission_ring_.push({ cmd, client_callback });
}

template <Config config>
void Reactor<config>::run(std::stop_token stop_token) {
    while (!stop_token.stop_requested()) {
        if constexpr (config.reactor_submitters) {
            // alternate posting to sq & reaping from cq
            if (auto entry_optional{ submission_ring_.pop() }) {
                const SubmissionRingEntry& entry{ *entry_optional };
                Callback reap_callback{ Callback::make<SubmitterCtx<config>::reap_callback_fn, SubmitterCtx<config>>{ entry.ctx } }; // pointer access optimized away

                bool status{ };

                // submit to shared sq
                // do this for both reactor & client completors, bc the callback determines how that part gets handled
                auto req_expected{ shared_sq_.submitIoCmdAsync(entry.cmd, reap_callback, entry.client_callback) };
                status = req_expected.has_value();
                if (status) {
                    req_expected->release();
                }

                if (!status) { // queue full
                    // TODO: notify submitter? retry?
                    continue;
                }
            }
        }
        cq_.reap();
    }
}
}
