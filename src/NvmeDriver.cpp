#include "NvmeDriver.h"

#include "types.h"
#include "CompletionQueue.h"
#include "SubmissionQueue.h"
#include "utils/logging.h"
#include "utils/sys.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace nvme_driver
{

// parts of this is a c++ rewrite of nvme_init()
NvmeDriver::NvmeDriver(const std::string& bdf)
    : ctrl_{ bdf },
    curr_qid_{ 0 }
{
    static_assert(std::endian::native == std::endian::little);
	
	__autovar_s(iommu_dmabuf) buffer{};
	
	iommu_ctx* context{ __iommu_ctx(ctrl_.get()) };

	logging::check_status(nvme_reset(ctrl_.get()));

	logging::check_status(nvme_configure_adminq(ctrl_.get(), 0x0));

	logging::check_status(nvme_enable(ctrl_.get()));

	// stop early if device is an nvme administrative controller (no io queues)
	if (ctrl_.get()->flags & NVME_CTRL_F_ADMINISTRATIVE)
		return;

	nvme_cmd cmd{
		.opcode = NVME_ADMIN_SET_FEATURES,
	};
	cmd.features.fid = NVME_FEAT_FID_NUM_QUEUES;
	cmd.features.cdw11 = NVME_FIELD_SET(ctrl_.get()->opts.nsqr, FEAT_NRQS_NSQR) | NVME_FIELD_SET(ctrl_.get()->opts.ncqr, FEAT_NRQS_NCQR);
	struct nvme_cqe cqe;
	logging::check_status(nvme_admin(ctrl_.get(), &cmd, NULL, 0, &cqe));

	ctrl_.get()->config.nsqa = std::min(ctrl_.get()->opts.nsqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NSQR))); // num sq's allocated & requested
	ctrl_.get()->config.ncqa = std::min(ctrl_.get()->opts.ncqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NCQR))); // num cq's allocated & requested

	logging::check_status(iommu_get_dmabuf(context, &buffer, NVME_IDENTIFY_DATA_SIZE, IOMMU_MAP_EPHEMERAL));

	cmd.identify = (struct nvme_cmd_identify) {
		.opcode = NVME_ADMIN_IDENTIFY,
		.cns = NVME_IDENTIFY_CNS_CTRL,
	};
	logging::check_status(nvme_admin(ctrl_.get(), &cmd, buffer.vaddr, buffer.len, NULL));

	uint32_t sgls;
	std::memcpy(&sgls, static_cast<std::byte*>(buffer.vaddr) + NVME_IDENTIFY_CTRL_SGLS, sizeof(sgls));
	if (sgls) {
		uint32_t alignment{ NVME_FIELD_GET(sgls, IDENTIFY_CTRL_SGLS_ALIGNMENT) };

		ctrl_.get()->flags |= NVME_CTRL_F_SGLS_SUPPORTED;

		if (alignment == NVME_IDENTIFY_CTRL_SGLS_ALIGNMENT_DWORD)
			ctrl_.get()->flags |= NVME_CTRL_F_SGLS_DWORD_ALIGNMENT;
	}

	// end of nvme_init()

	uint64_t cap{ mmio_read64(static_cast<char*>(ctrl_.get()->regs) + NVME_REG_CAP) };
    logging::check_condition(cap != std::numeric_limits<uint64_t>::max());
	doorbell_stride_ = NVME_FIELD_GET(cap, CAP_DSTRD);

	CompletionQueue cq{ ctrl_, 0, 32, doorbell_stride_ };
	SubmissionQueue sq{ ctrl_, 1, 32, doorbell_stride_, 0 };
}

int NvmeDriver::submitCmd(int qid, bool op_write) {
	return 0;
}

}