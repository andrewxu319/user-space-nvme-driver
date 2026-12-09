#include "NvmeCtrl.h"

#include "utils/logging.h"

namespace nvme_driver
{

NvmeCtrl::NvmeCtrl(const std::string& bdf)
    : ctrl_{}
{
    logging::check_status(nvme_ctrl_init(&ctrl_, bdf.c_str(), nullptr));
}

NvmeCtrl::~NvmeCtrl()
{
    nvme_close(&ctrl_);
}

nvme_ctrl* NvmeCtrl::get() noexcept
{
    return &ctrl_;
}

const nvme_ctrl *NvmeCtrl::get() const noexcept
{
    return &ctrl_;
}

void NvmeCtrl::sendAdminCommand(nvme_cmd& cmd) {
    logging::check_status(nvme_sync(&ctrl_, ctrl_.adminq.sq, &cmd, NULL, 0, NULL));
}

}
