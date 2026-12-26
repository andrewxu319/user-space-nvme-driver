#include "CqHandle.h"

#include "driver/NvmeDriver.h"

namespace nvme_driver
{

CqHandle::CqHandle(CompletionQueue& cq, NvmeDriver& driver)
    : raw_{ &cq },
      driver_{ &driver } {
}

CqHandle::~CqHandle() {
    if (driver_) { // check if the object is garbage/stale after being moved to another object
        driver_->destroyCq(raw_->getQid());
    }
}

CqHandle::CqHandle(CqHandle&& other) noexcept
    : raw_{ std::exchange(other.raw_, nullptr) },
      driver_{ std::exchange(other.driver_, nullptr) } {
}

CqHandle& CqHandle::operator=(CqHandle&& other) noexcept {
    if (&other == this) return *this;

    if (*this) {
        driver_->destroyCq(raw_->getQid());
    }

    raw_    = std::exchange(other.raw_, nullptr);
    driver_ = std::exchange(other.driver_, nullptr);

    return *this;
}

CompletionQueue& CqHandle::operator*() const noexcept {
    assert(*this);
    return *raw_;
}

CompletionQueue* CqHandle::operator->() const noexcept {
    assert(*this);
    return raw_;
}

CqHandle::operator bool() const noexcept {
    return raw_ != nullptr;
}
}