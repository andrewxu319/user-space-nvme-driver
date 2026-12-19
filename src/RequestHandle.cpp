#include "RequestHandle.h"

#include "SubmissionQueue.h"

namespace nvme_driver
{

RequestHandle::RequestHandle(Request& req)
    : req_{ &req }
{
}

RequestHandle::RequestHandle(RequestHandle&& other) noexcept {
    req_ = other.req_;
    other.req_ = nullptr;
}

RequestHandle& RequestHandle::operator=(RequestHandle&& other) noexcept {
    if (&other != this) {
        if (req_) {
            req_->sq->deallocate(*req_);
        }
        req_ = other.req_;
        other.req_ = nullptr;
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