// counterpart to Submitter---interface for threads that handle callbacks

// MAKE THIS COPYABLE

#pragma once

#include "data_structures/ring/Spmc.h"
#include "data_structures/ring/Spsc.h"
#include "runtime/Runtime.h"

#include <limits>
#include <thread>

namespace nvme_driver::runtime
{

template <bool Share> // whether multiple threads can share the completer / make it copyable
class Completer {
public:
    Completer();
    ~Completer() = default;
    Completer(const Completer& other) requires (Share)
    = default;
    Completer(Completer&& other) noexcept = default;
    Completer& operator=(const Completer& other) requires (Share)
    default;
    Completer& operator=(Completer&& other) noexcept = default;

    void run(std::stop_token stop_token);
    size_t poll(size_t limit = std::numeric_limits<size_t>::max()); // if, for example, submitter & completer are the same thread, we want poll(), not run()

    bool pushRing(Request* req) noexcept;

    using Ring = std::conditional_t<Share, data_structures::ring::Spmc, data_structures::ring::Spsc>;

private:
    Ring ring_;
};

template <bool Share>
Completer<Share>::Completer()
    : ring_{ } {
}

template <bool Share>
void Completer<Share>::run(std::stop_token stop_token) {
    while (!stop_token.stop_requested()) {
        poll();
    }
}

template <bool Share>
size_t Completer<Share>::poll(size_t limit) {
    size_t reaped{ };

    while (reaped < limit) {
        Request* req{ ring_.pop() };
        if (!req) break;
        SubmitterCtxBase* submitter_ctx{ static_cast<SubmitterCtxBase*>(req->callback.ctx) };
        {
            Request::Handle{ req };
            req->client_callback();
            // free req because we don't need it anymore
        }
        submitter_ctx->num_in_flight.fetch_sub(1, std::memory_ordering_release);
    }

    return reaped;
}

template <bool Share>
bool Completer<Share>::pushRing(Request* req) noexcept {
    return ring_.push(req);
}

}