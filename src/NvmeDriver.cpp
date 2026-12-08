#include "NvmeDriver.h"

#include "types.h"
#include "utils/logging.h"
#include "utils/sys.h"

#include <algorithm>
#include <stdexcept>

namespace nvme_driver
{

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

	union nvme_cmd cmd{
		.opcode = NVME_ADMIN_SET_FEATURES,
	};
	cmd.features.fid = NVME_FEAT_FID_NUM_QUEUES;
	cmd.features.cdw11 = NVME_FIELD_SET(ctrl_.get()->opts.nsqr, FEAT_NRQS_NSQR) | NVME_FIELD_SET(ctrl_.get()->opts.ncqr, FEAT_NRQS_NCQR);
	struct nvme_cqe cqe;
	logging::check_status(nvme_admin(ctrl_.get(), &cmd, NULL, 0, &cqe));

	ctrl_.get()->config.nsqa = std::min(ctrl_.get()->opts.nsqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NSQR)));
	ctrl_.get()->config.ncqa = std::min(ctrl_.get()->opts.ncqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NCQR)));

	logging::check_status(iommu_get_dmabuf(context, &buffer, NVME_IDENTIFY_DATA_SIZE, IOMMU_MAP_EPHEMERAL));

	cmd.identify = (struct nvme_cmd_identify) {
		.opcode = NVME_ADMIN_IDENTIFY,
		.cns = NVME_IDENTIFY_CNS_CTRL,
	};
	logging::check_status(nvme_admin(ctrl_.get(), &cmd, buffer.vaddr, buffer.len, NULL));

	const std::span<const std::byte> buffer_data{ static_cast<const std::byte*>(buffer.vaddr), static_cast<size_t>(buffer.len) };
	uint16_t oacs{ read_field<uint16_t>(buffer_data, NVME_IDENTIFY_CTRL_OACS) };
	uint32_t sgls{ read_field<uint32_t>(buffer_data, NVME_IDENTIFY_CTRL_SGLS) };
	if (sgls) {
		uint32_t alignment{ NVME_FIELD_GET(sgls, IDENTIFY_CTRL_SGLS_ALIGNMENT) };

		ctrl_.get()->flags |= NVME_CTRL_F_SGLS_SUPPORTED;

		if (alignment == NVME_IDENTIFY_CTRL_SGLS_ALIGNMENT_DWORD)
			ctrl_.get()->flags |= NVME_CTRL_F_SGLS_DWORD_ALIGNMENT;
	}

    uint64_t cap{ mmio_read64(static_cast<char*>(ctrl_.get()->regs) + NVME_REG_CAP) };
}

int NvmeDriver::submitCmd(int qid, bool op_write) {
	return 0;
}

}