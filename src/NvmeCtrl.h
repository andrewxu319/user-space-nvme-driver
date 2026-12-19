// raii wrapper for nvme_ctrl to handle deallocation when constructor errors

#pragma once

#include <vfn/nvme.h>

#include <string>

namespace nvme_driver
{

class NvmeCtrl {
public:
    explicit NvmeCtrl(const std::string& bdf); // bus, device, function. why not string_view: libvfn's nvme_ctrl_init() expects a c string => length gets erased & null terminator not guaranteed
    NvmeCtrl(const NvmeCtrl& other) = delete;
    NvmeCtrl(NvmeCtrl&& other) noexcept = delete;
    ~NvmeCtrl();
    NvmeCtrl& operator=(const NvmeCtrl& other) = delete;
    NvmeCtrl& operator=(NvmeCtrl&& other) = delete;

    void sendAdminCommand(nvme_cmd& cmd);

    nvme_ctrl raw;
};

}