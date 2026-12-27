#pragma once

#include "driver/Request.h"

namespace nvme_driver
{

class RequestHandle {
public:
    RequestHandle() = delete;
    explicit RequestHandle(Request& req);
    RequestHandle(const RequestHandle& other) = delete;
    RequestHandle(RequestHandle&& other) noexcept;
    RequestHandle& operator=(const RequestHandle& other) = delete;
    RequestHandle& operator=(RequestHandle&& other) noexcept;
    ~RequestHandle();

    Request* unbind();

    Request* req;
};

}