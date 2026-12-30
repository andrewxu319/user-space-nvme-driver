// counterpart to Submitter---interface for threads that handle callbacks

// MAKE THIS COPYABLE

#pragma once

#include "data_structures/ring/Ring.h"
#include "data_structures/ring/Spmc.h"
#include "data_structures/ring/Spsc.h"
#include "runtime/Config.h"
#include "runtime/Submitter.h"
#include "utils/logging.h"

#include <limits>
#include <thread>

namespace nvme_driver::runtime
{

// since rings can be different types depending on capacity & consumer count, we need to store the raw bytes in Reactor & cast into the correct type in Completer
// use a wrapper to force the rings to be aligned. this is because rings have member variables that are aligned => forces the class itself to be aligned to thel largest alignment size of its members
struct alignas(line) CompleterRingBytes {
    std::array<std::byte, std::max(sizeof(data_structures::ring::Spmc<Request*, 1, false>), sizeof(data_structures::ring::Spsc<Request*, 1, false>))> bytes; // should be the same, but just in case
};

template <Channel channel>
class Completer {
public:
    using Ring = std::conditional_t<channel.share_completer, data_structures::ring::Spmc<Request*, channel.completer_ring_capacity, false>, data_structures::ring::Spsc<Request*, channel.completer_ring_capacity, false>>;
    static_assert(sizeof(Ring) <= sizeof(CompleterRingBytes));
    using RingHandle = std::shared_ptr<Ring>;

    explicit Completer(RingHandle ring);
    ~Completer() = default;
    Completer(const Completer& other) requires (channel.share_completer)
    = default;
    Completer(Completer&& other) noexcept = default;
    Completer& operator=(const Completer& other) requires (channel.share_completer)
    = default;
    Completer& operator=(Completer&& other) noexcept = default;

    void run(std::stop_token stop_token);
    size_t poll(size_t limit = std::numeric_limits<size_t>::max()); // if, for example, submitter & completer are the same thread, we want poll(), not run()

    bool pushRing(Request* req) noexcept;

private:
    RingHandle ring_;
};

template <Channel channel>
Completer<channel>::Completer(RingHandle ring)
    : ring_{ std::move(ring) } {
    logging::checkCondition(ring_ != nullptr);
}

template <Channel channel>
void Completer<channel>::run(std::stop_token stop_token) {
    while (!stop_token.stop_requested()) {
        poll();
    }
}

template <Channel channel>
size_t Completer<channel>::poll(size_t limit) {
    size_t reaped{ };

    while (reaped < limit) {
        Request* req{ ring_->pop() };
        if (!req) break;
        SubmitterCtxBase* submitter_ctx{ static_cast<SubmitterCtxBase*>(req->callback.ctx) };
        {
            Request::Handle req_handle{ req };
            req->client_callback(*req);
            // free req because we don't need it anymore
        }
        submitter_ctx->num_in_flight.fetch_sub(1, std::memory_order_release);
        reaped++;
    }

    return reaped;
}

template <Channel channel>
bool Completer<channel>::pushRing(Request* req) noexcept {
    return ring_->push(req);
}

}