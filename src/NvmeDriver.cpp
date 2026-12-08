#include "NvmeDriver.h"

#include "types.h"
#include "utils/logging.h"
#include "utils/sys.h"

#include <algorithm>
#include <stdexcept>

namespace nvme_driver
{

NvmeDriver::NvmeDriver()
    : ctrl_{},
    curr_qid_{ 0 }
{
    static_assert(std::endian::native == std::endian::little);

	std::string bdf{ "0000:01:00.0" }; // bus device function
	
	struct iommu_ctx *ctx;

	uint16_t oacs;
	uint32_t sgls;

	__autovar_s(iommu_dmabuf) buffer = {};

	union nvme_cmd cmd = {};
	struct nvme_cqe cqe;

	logging::check_status(nvme_ctrl_init(&ctrl_, bdf.data(), 0x0));

	iommu_ctx* context{ __iommu_ctx(&ctrl_) };

	logging::check_status(nvme_reset(&ctrl_));

	logging::check_status(nvme_configure_adminq(&ctrl_, 0x0));

	logging::check_status(nvme_enable(&ctrl_));

	// stop early if device is an nvme administrative controller (no io queues)
	if (ctrl_.flags & NVME_CTRL_F_ADMINISTRATIVE)
		return;

	cmd = (union nvme_cmd) {
		.opcode = NVME_ADMIN_SET_FEATURES,
	};

	cmd.features.fid = NVME_FEAT_FID_NUM_QUEUES;
	cmd.features.cdw11 = cpu_to_le32(
		NVME_FIELD_SET(ctrl->opts.nsqr, FEAT_NRQS_NSQR) |
		NVME_FIELD_SET(ctrl->opts.ncqr, FEAT_NRQS_NCQR));

	if (nvme_admin(ctrl, &cmd, NULL, 0, &cqe)) {
		log_debug("could not set number of queues\n");
		return -1;
	}

	ctrl->config.nsqa = min_t(int, ctrl->opts.nsqr,
				  NVME_FIELD_GET(le32_to_cpu(cqe.dw0), FEAT_NRQS_NSQR));
	ctrl->config.ncqa = min_t(int, ctrl->opts.ncqr,
				  NVME_FIELD_GET(le32_to_cpu(cqe.dw0), FEAT_NRQS_NCQR));

	if (iommu_get_dmabuf(ctx, &buffer, NVME_IDENTIFY_DATA_SIZE, IOMMU_MAP_EPHEMERAL))
		return -1;

	cmd.identify = (struct nvme_cmd_identify) {
		.opcode = NVME_ADMIN_IDENTIFY,
		.cns = NVME_IDENTIFY_CNS_CTRL,
	};

	if (nvme_admin(ctrl, &cmd, buffer.vaddr, buffer.len, NULL))
		return -1;

	oacs = le16_to_cpu(*(leint16_t *)(buffer.vaddr + NVME_IDENTIFY_CTRL_OACS));
	// if (oacs & NVME_IDENTIFY_CTRL_OACS_DBCONFIG && nvme_init_dbconfig(ctrl))
	// 	return -1;

	sgls = le32_to_cpu(*(leint32_t *)(buffer.vaddr + NVME_IDENTIFY_CTRL_SGLS));
	if (sgls) {
		uint32_t alignment = NVME_FIELD_GET(sgls, IDENTIFY_CTRL_SGLS_ALIGNMENT);

		ctrl->flags |= NVME_CTRL_F_SGLS_SUPPORTED;

		if (alignment == NVME_IDENTIFY_CTRL_SGLS_ALIGNMENT_DWORD)
			ctrl->flags |= NVME_CTRL_F_SGLS_DWORD_ALIGNMENT;
	}

    uint64_t cap{ mmio_read64(ctrl_.regs + NVME_REG_CAP) };

    if (status) {
        throw std::runtime_error("NVMe init");
    }
}return 0;
}

int NvmeDriver::submitCmd(int qid, bool op_write) {
}

}