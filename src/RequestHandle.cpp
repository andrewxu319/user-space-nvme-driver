#include "RequestHandle.h"

#include "SubmissionQueue.h"

namespace nvme_driver
{

RequestHandle::RequestHandle(Request& req)
    : req_{ &req }
{
}

RequestHandle::RequestHandle(RequestHandle&& other) noexcept {
    other.req_ = nullptr;
    req_ = other.req_;
}

RequestHandle& RequestHandle::operator=(RequestHandle&& other) noexcept {
    if (&other != this) {
        other.req_ = nullptr;
        if (req_) {
            req_->sq->deallocate(*req_);
        }
        req_ = other.req_;
    }
    return *this;
}

RequestHandle::~RequestHandle() {
    if (req_) {
        if (req_->state != Request::State::Orphan) {
            req_->sq->deallocate(*req_);
        }
        req_ = nullptr;
    }
}

}