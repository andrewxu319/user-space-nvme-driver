// TODO: merge with CqHandle & template

#pragma once

#include "driver/SubmissionQueue.h"

namespace nvme_driver
{

class NvmeDriver;

class SqHandle {
public:
    explicit SqHandle() = default; // empty handle
    ~SqHandle();
    SqHandle(const SqHandle& other) = delete;
    SqHandle(SqHandle&& other) noexcept;
    SqHandle& operator=(const SqHandle& other) = delete;
    SqHandle& operator=(SqHandle&& other) noexcept;

    SubmissionQueue& operator*() const noexcept;
    SubmissionQueue* operator->() const noexcept;
    explicit operator bool() const noexcept;

private:
    friend class NvmeDriver;

    SqHandle(SubmissionQueue& sq, NvmeDriver& driver);
    SubmissionQueue* raw_{}; // default constructor doesnt initialize pointers to nullptr
    NvmeDriver* driver_{};
};

}