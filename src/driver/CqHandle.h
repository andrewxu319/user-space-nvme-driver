// TODO: merge with SqHandle & template

#pragma once

#include "driver/CompletionQueue.h"

namespace nvme_driver
{

class NvmeDriver;

class CqHandle {
public:
    explicit CqHandle() = default; // empty handle
    ~CqHandle();
    CqHandle(const CqHandle& other) = delete;
    CqHandle(CqHandle&& other) noexcept;
    CqHandle& operator=(const CqHandle& other) = delete;
    CqHandle& operator=(CqHandle&& other) noexcept;

    CompletionQueue& operator*() const noexcept;
    CompletionQueue* operator->() const noexcept;
    explicit operator bool() const noexcept;

private:
    friend class NvmeDriver;

    CqHandle(CompletionQueue& cq, NvmeDriver& driver);
    CompletionQueue* raw_{}; // default constructor doesnt initialize pointers to nullptr
    NvmeDriver* driver_{};
};

}