// 1 channel per submitter, ie each submitter maps to 1 completer (but not vice versa)
// later todo: allow choosing the completer at submission. make completer_ring an array of rings

#pragma once

#include "driver/Callback.h"
#include "driver/RequestHandle.h"
#include "runtime/Channel.h"
#include "utils/type.h"

#include <atomic>
#include <optional>

namespace nvme_driver::runtime
{

template <ChannelMode Mode>
class Submitter {
public:
    Submitter();
    ~Submitter();
    Submitter(const Submitter& other) = delete;
    Submitter(Submitter&& other) noexcept;
    Submitter& operator=(const ChanneL& other) = delete;
    Submitter& operator=(Submitter&& other) noexcept;

    std::optional<RequestHandle> submit(const IoSqe& cmd, Callback client_callback);
    void drain(); // waits for all of its in flight requests to complete. call this in the destructor

    struct State {
        [[no_unique_address]] ConditionalVar<SqHandle, Mode.submitter == Agent::Client> sq;
        alignas(std::hardware_destructive_interference_size) std::atomic<size_t> num_in_flight; // used by drain()
        [[no_unique_address]] ConditionalVar<Completer<Agent::Client>::Ring&, Mode.completer == Agent::Client> completer_ring;
    };

    State& state;
};

template <ChannelMode Mode>
std::optional<RequestHandle> Submitter<Mode>::submit(const IoSqe& cmd, Callback client_callback) {
    // completer == Client
    if constexpr (Mode.completer == Agent::Client) {
        static constexpr auto reap_callback_fn{ [](State* ctx, const Request& req) {
            // we should be in Reactor, in reap()
            Completer::Ring& completer_ring{ *ctx->completer_ring };
            completer_ring.push(&req);
        } };
        Callback reap_callback{ Callback::make<reap_callback_fn, State>{ &state } };
        // callback = reap_callback
        // client_callback = client_callback
    }

    // completer == Reactor

    if constexpr (Mode.submitter == Agent::Client) {
        //
    }

    return std::optional<RequestHandle>();
}

}