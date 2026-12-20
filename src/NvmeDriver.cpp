#include "NvmeDriver.h"

#include "IoSqe.h"
#include "utils/logging.h"
#include "utils/sys.h"
#include "utils/types.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace nvme_driver
{

// parts of this is a c++ rewrite of nvme_init()
NvmeDriver::NvmeDriver(const std::string& bdf)
    : ctrl_{ bdf },
	cqs_{},
	sqs_{},
    curr_cqid_{ 1 },
	curr_sqid_{ 1 }
{
    static_assert(std::endian::native == std::endian::little);
	
	{
		__autovar_s(iommu_dmabuf) buffer{};
		
		iommu_ctx* context{ __iommu_ctx(&ctrl_.raw) };

		logging::checkStatus(nvme_reset(&ctrl_.raw));

		logging::checkStatus(nvme_configure_adminq(&ctrl_.raw, 0x0));

		logging::checkStatus(nvme_enable(&ctrl_.raw));

		// stop early if device is an nvme administrative controller (no io queues)
		if (ctrl_.raw.flags & NVME_CTRL_F_ADMINISTRATIVE)
			return;

		nvme_cmd cmd{
			.opcode = NVME_ADMIN_SET_FEATURES,
		};
		cmd.features.fid = NVME_FEAT_FID_NUM_QUEUES;
		cmd.features.cdw11 = NVME_FIELD_SET(ctrl_.raw.opts.nsqr, FEAT_NRQS_NSQR) | NVME_FIELD_SET(ctrl_.raw.opts.ncqr, FEAT_NRQS_NCQR);
		struct nvme_cqe cqe;
		logging::checkStatus(nvme_admin(&ctrl_.raw, &cmd, NULL, 0, &cqe));

		ctrl_.raw.config.nsqa = std::min(ctrl_.raw.opts.nsqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NSQR))); // num sq's allocated & requested
		ctrl_.raw.config.ncqa = std::min(ctrl_.raw.opts.ncqr, static_cast<int>(NVME_FIELD_GET(cqe.dw0, FEAT_NRQS_NCQR))); // num cq's allocated & requested

		logging::checkStatus(iommu_get_dmabuf(context, &buffer, NVME_IDENTIFY_DATA_SIZE, IOMMU_MAP_EPHEMERAL));

		cmd.identify = (struct nvme_cmd_identify) {
			.opcode = NVME_ADMIN_IDENTIFY,
			.cns = NVME_IDENTIFY_CNS_CTRL,
		};
		logging::checkStatus(nvme_admin(&ctrl_.raw, &cmd, buffer.vaddr, buffer.len, NULL));

		uint32_t sgls;
		std::memcpy(&sgls, static_cast<std::byte*>(buffer.vaddr) + NVME_IDENTIFY_CTRL_SGLS, sizeof(sgls));
		if (sgls) {
			uint32_t alignment{ NVME_FIELD_GET(sgls, IDENTIFY_CTRL_SGLS_ALIGNMENT) };

			ctrl_.raw.flags |= NVME_CTRL_F_SGLS_SUPPORTED;

			if (alignment == NVME_IDENTIFY_CTRL_SGLS_ALIGNMENT_DWORD)
				ctrl_.raw.flags |= NVME_CTRL_F_SGLS_DWORD_ALIGNMENT;
		}

		// end of nvme_init()
	}

	{
		lba = 512;
		// // TODO: do namespace stuff, identify, get lba. see libvfn/examples/identify.c
		// nvme_cmd cmd{
		// 	.identify = {
		// 		.opcode = NVME_ADMIN_IDENTIFY,
		// 		.cns = cns,
		// 		.nsid = cpu_to_le32(nsid)
		// 	}
		// }
	}

	// get doorbell stride
	uint64_t cap{ mmio_read64(static_cast<char*>(ctrl_.raw.regs) + NVME_REG_CAP) };
    logging::checkCondition(cap != std::numeric_limits<uint64_t>::max());
	doorbell_stride_ = NVME_FIELD_GET(cap, CAP_DSTRD);

	// get device_page_size
	uint32_t cc{ mmio_read32(static_cast<char*>(ctrl_.raw.regs) + NVME_REG_CC) };
	device_page_size = NVME_FIELD_GET(cc, CC_MPS);
	if (device_page_size == 0) {
		device_page_size = 4096; // if mps==0, it defaults to 4096
	}
	uint64_t mps_min{ 1ULL << (12 + NVME_FIELD_GET(cap, CAP_MPSMIN)) };
	uint64_t mps_max{ 1ULL << (12 + NVME_FIELD_GET(cap, CAP_MPSMAX)) };
	logging::checkCondition(device_page_size >= mps_min && device_page_size <= mps_max);
}

// todo: full status code
Qid NvmeDriver::addCq(uint32_t depth) {
	if (curr_cqid_ == cqs_.size()) return 0;
	logging::checkCondition(!cqs_[curr_cqid_].has_value());
	cqs_[curr_cqid_].emplace(ctrl_, curr_cqid_, depth, doorbell_stride_);
	curr_cqid_++;
	return curr_cqid_ - 1;
}

Qid NvmeDriver::addSq(uint32_t depth, Qid cqid) {
	if (curr_sqid_ == sqs_.size()) return 0;
	logging::checkCondition(!sqs_[curr_sqid_].has_value());
	logging::checkCondition(cqs_[cqid].has_value());

	sqs_[curr_sqid_].emplace(ctrl_, curr_sqid_, depth, doorbell_stride_, *cqs_[cqid]);
	curr_sqid_++;
	return curr_sqid_ - 1;
}

// TODO: assert that it's page-aligned
// make sure size >= num_blocks * lba. this prevents out of bounds writes. basically round up to the nearest lba from actual data size
DmaBuf NvmeDriver::dmaAllocate(size_t size) {
    return DmaBuf{ __iommu_ctx(&ctrl_.raw), size }; // rvo
} 

std::expected<Cqe, NvmeDriver::Status> NvmeDriver::submitIoCmdSync(const IoSqe &cmd, Qid sqid, std::chrono::steady_clock::time_point deadline) {
	assert(sqid > 0);

	SubmissionQueue& sq{ *sqs_[sqid] };
    auto req_handle_expected{ sq.post(cmd) };
	if (!req_handle_expected) {
		logging::debugLog("Command submission failed with status code %d\n", static_cast<int>(req_handle_expected.error()));
		return std::unexpected(Status::GenericError );
	}
	sq.ringDoorbell();

	CompletionQueue& cq{ *cqs_[sq.cq.queue.qid] }; // go thru cqs_ to get a non-const reference
	Request& req{ *req_handle_expected->req };
	
	while (req.state != Request::State::Callback) [[unlikely]] {
		cq.reap();
		if (std::chrono::steady_clock::now() >= deadline) [[unlikely]] {
			req.state = Request::State::Orphan;
			return std::unexpected(Status::Timeout);
		}
	}

	return req.cqe;
}

std::expected<RequestHandle, NvmeDriver::Status> NvmeDriver::submitIoCmdAsync(const IoSqe &cmd, Callback callback, Qid sqid) {
	assert(sqid > 0);

	SubmissionQueue& sq{ *sqs_[sqid] };
    auto req_handle_expected{ sq.post(cmd, callback) };
	if (!req_handle_expected) {
		logging::debugLog("Command submission failed with status code %d\n", static_cast<int>(req_handle_expected.error()));
		return std::unexpected(Status::GenericError);
	}
	sq.ringDoorbell();

	return std::move(*req_handle_expected);
}

// TODO: prevent reentrant calls (callback calling poll())
// maybe also have timeouts
uint32_t NvmeDriver::poll(Qid cqid, uint32_t limit) {
	return cqs_[cqid]->reap(limit);
}

}