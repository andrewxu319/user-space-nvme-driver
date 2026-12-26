#include "SqHandle.h"

#include "driver/NvmeDriver.h"

namespace nvme_driver
{

SqHandle::SqHandle(SubmissionQueue& sq, NvmeDriver& driver)
    : raw_{ &sq },
      driver_{ &driver } {
}

SqHandle::~SqHandle() {
    if (driver_) { // check if the object is garbage/stale after being moved to another object
        driver_->destroySq(raw_->getQid());
    }
}

SqHandle::SqHandle(SqHandle&& other) noexcept
    : raw_{ std::exchange(other.raw_, nullptr) },
      driver_{ std::exchange(other.driver_, nullptr) } {
}

SqHandle& SqHandle::operator=(SqHandle&& other) noexcept {
    if (&other == this) return *this;

    if (*this) {
        driver_->destroySq(raw_->getQid());
    }

    raw_    = std::exchange(other.raw_, nullptr);
    driver_ = std::exchange(other.driver_, nullptr);

    return *this;
}

SubmissionQueue& SqHandle::operator*() const noexcept {
    assert(*this);
    return *raw_;
}

SubmissionQueue* SqHandle::operator->() const noexcept {
    assert(*this);
    return raw_;
}

SqHandle::operator bool() const noexcept {
    return raw_ != nullptr;
}
}