#include "NvmeCtrl.h"

#include "utils/logging.h"

namespace nvme_driver
{

NvmeCtrl::NvmeCtrl(const std::string& bdf)
    : raw{}
{
    logging::checkStatus(nvme_ctrl_init(&raw, bdf.c_str(), nullptr));
}

NvmeCtrl::~NvmeCtrl()
{
    nvme_close(&raw);
}

void NvmeCtrl::sendAdminCommand(nvme_cmd& cmd) {
    logging::checkStatus(nvme_sync(&raw, raw.adminq.sq, &cmd, NULL, 0, NULL));
}

}
