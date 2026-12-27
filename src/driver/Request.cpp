#include "Request.h"

#include "driver/SubmissionQueue.h"

namespace nvme_driver
{

void Request::HandleDestructor::operator()(Request* req) const noexcept {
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