// raii wrapper for nvme_ctrl to handle deallocation when constructor errors

#pragma once

#include <vfn/nvme.h>

#include <string>

namespace nvme_driver
{

class NvmeCtrl {
public:
    explicit NvmeCtrl(const std::string& bdf); // bus, device, function
    NvmeCtrl(const NvmeCtrl& other) = delete;
    NvmeCtrl(NvmeCtrl&& other) noexcept = delete;
    ~NvmeCtrl();
    NvmeCtrl& operator=(const NvmeCtrl& other) = delete;
    NvmeCtrl& operator=(NvmeCtrl&& other) = delete;

    nvme_ctrl* get() noexcept;
    const nvme_ctrl* get() const noexcept;

    void sendAdminCommand(nvme_cmd& cmd);

private:
    nvme_ctrl ctrl_;
};

}