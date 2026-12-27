#include "NvmeCtrl.h"

#include "utils/logging.h"
#include "utils/types.h"

#include <vfn/nvme.h>

#include <cstring>
#include <stdexcept>

namespace nvme_driver
{

// rewrite of nvme_init()
NvmeCtrl::NvmeCtrl(const std::string& bdf)
    : raw_{ },
      admin_queue_mutex_{ } {
    logging::checkStatus(nvme_ctrl_init(&raw_, bdf.c_str(), nullptr));

    // make sure to call destructor on exception, because destructor doesn't run if constructor throws
    try {
        iommu_ctx* context{ __iommu_ctx(&raw_) };

        logging::checkStatus(nvme_reset(&raw_));

        logging::checkStatus(nvme_configure_adminq(&raw_, 0x0));

        logging::checkStatus(nvme_enable(&raw_));

        // stop early if device is an nvme administrative controller (no io queues)
        if (raw_.flags & NVME_CTRL_F_ADMINISTRATIVE)
            return;

        nvme_cmd cmd{
            .opcode = NVME_ADMIN_SET_FEATURES,
        };
        cmd.features.fid   = NVME_FEAT_FID_NUM_QUEUES;
        cmd.features.cdw11 = NVME_FIELD_SET(raw_.opts.nsqr, FEAT_NRQS_NSQR) | NVME_FIELD_SET(raw_.opts.ncqr, FEAT_NRQS_NCQR);
        struct nvme_cqe cqe;
        logging::checkStatus(nvme_admin(&raw_, &cmd, NULL, 0, &cqe));

        raw_.config.nsqa = std::min(raw_.opts.nsqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NSQR))); // num sq's allocated & requested
        raw_.config.ncqa = std::min(raw_.opts.ncqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NCQR))); // num cq's allocated & requested

        __autovar_s(iommu_dmabuf) buffer{ };
        logging::checkStatus(iommu_get_dmabuf(context, &buffer, NVME_IDENTIFY_DATA_SIZE, IOMMU_MAP_EPHEMERAL));

        cmd.identify = (struct nvme_cmd_identify){
            .opcode = NVME_ADMIN_IDENTIFY,
            .cns    = NVME_IDENTIFY_CNS_CTRL,
        };
        logging::checkStatus(nvme_admin(&raw_, &cmd, buffer.vaddr, buffer.len, NULL));

        uint32_t sgls;
        std::memcpy(&sgls, static_cast<std::byte*>(buffer.vaddr) + NVME_IDENTIFY_CTRL_SGLS, sizeof(sgls));
        if (sgls) {
            uint32_t alignment{ NVME_FIELD_GET(sgls, IDENTIFY_CTRL_SGLS_ALIGNMENT) };

            raw_.flags |= NVME_CTRL_F_SGLS_SUPPORTED;

            if (alignment == NVME_IDENTIFY_CTRL_SGLS_ALIGNMENT_DWORD)
                raw_.flags |= NVME_CTRL_F_SGLS_DWORD_ALIGNMENT;
        }
    } catch (...) {
        nvme_close(&raw_);
        throw std::runtime_error("NvmeCtrl initialization failed!");
    }
}

NvmeCtrl::~NvmeCtrl() {
    nvme_close(&raw_);
}

void NvmeCtrl::sendAdminCommand(nvme_cmd& cmd) {
    std::scoped_lock l{ admin_queue_mutex_ };
    logging::checkStatus(nvme_sync(&raw_, raw_.adminq.sq, &cmd, NULL, 0, NULL));
}

const std::byte* NvmeCtrl::readReg(uint32_t offset) const {
    return static_cast<const std::byte*>(raw_.regs) + offset;
}

iommu_ctx* NvmeCtrl::getIommuCtx() const {
    return raw_.pci.dev.ctx;
}

const decltype(nvme_ctrl::config)& NvmeCtrl::getQueueConfig() const {
    return raw_.config; // mqes is 0-based
}

std::byte* NvmeCtrl::getDoorbells() const {
    return static_cast<std::byte*>(raw_.doorbells);
}
}
