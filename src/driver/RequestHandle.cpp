#include "RequestHandle.h"

#include "driver/SubmissionQueue.h"

namespace nvme_driver
{

RequestHandle::RequestHandle(Request& req)
    : req{ &req } {
}

RequestHandle::RequestHandle(RequestHandle&& other) noexcept {
    req       = other.req;
    other.req = nullptr;
}

RequestHandle& RequestHandle::operator=(RequestHandle&& other) noexcept {
    if (&other != this) {
        if (req) {
            req->sq->deallocate(*req);
        }
        req       = other.req;
        other.req = nullptr;
    }
    return *this;
}

RequestHandle::~RequestHandle() {
    if (req) {
        assert(req->state != Request::State::Orphan); // orphan means destructor has ALREADY been called => impossible here
        if (req->state == Request::State::InFlight || req->state == Request::State::Callback) {
            // let Sq::complete() deallocate. deadlines will be implemented similarly for async (don't run the callback / make it nop)
            req->state    = Request::State::Orphan;
            req->callback = Callback::nop;
        } else {
            req->sq->deallocate(*req);
        }
        req = nullptr;
    }
}

Request* RequestHandle::unbind() {
    Request* req_cpy{ req };
    req = nullptr;
    return req_cpy;
}

}