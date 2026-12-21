#include "NvmeDriver.h"

#include "driver/IoSqe.h"
#include "utils/logging.h"
#include "utils/sys.h"
#include "utils/types.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace nvme_driver
{

NvmeDriver::NvmeDriver(const std::string& bdf)
    : cqs_{ },
      sqs_{ },
      ctrl_{ bdf },
      queues_state_mutex_{ },
      curr_cqid_{ 1 },
      curr_sqid_{ 1 } {
    static_assert(std::endian::native == std::endian::little);

    lba = 512;
    // // TODO: do namespace stuff, identify, get lba. see libvfn/examples/identify.c
    // nvme_cmd cmd{
    // 	.identify = {
    // 		.opcode = NVME_ADMIN_IDENTIFY,
    // 		.cns = cns,
    // 		.nsid = cpu_to_le32(nsid)
    // 	}
    // }

    // get doorbell stride
    uint64_t cap{ mmio_read64(const_cast<std::byte*>(ctrl_.readReg(NVME_REG_CAP))) }; // mmio_read64 doesn't mutate, but its parameter is not marked const
    logging::checkCondition(cap != std::numeric_limits<uint64_t>::max());
    doorbell_stride_ = NVME_FIELD_GET(cap, CAP_DSTRD);

    // get device_page_size
    uint32_t cc{ mmio_read32(const_cast<std::byte*>(ctrl_.readReg(NVME_REG_CC))) }; // mmio_read32 doesn't mutate, but its parameter is not marked const
    if (NVME_FIELD_GET(cc, CC_MPS) == 0) {
        device_page_size = 4096; // if mps==0, it defaults to 4096
    } else {
        device_page_size = 1ULL << (12 + NVME_FIELD_GET(cc, CC_MPS));
    }
    uint64_t mps_min{ 1ULL << (12 + NVME_FIELD_GET(cap, CAP_MPSMIN)) };
    uint64_t mps_max{ 1ULL << (12 + NVME_FIELD_GET(cap, CAP_MPSMAX)) };
    logging::checkCondition(device_page_size >= mps_min && device_page_size <= mps_max);
}

// todo: full status code
Qid NvmeDriver::addCq(uint32_t depth) {
    std::scoped_lock l{ queues_state_mutex_ };
    if (curr_cqid_ == cqs_.size()) return 0;
    logging::checkCondition(!cqs_[curr_cqid_].has_value());
    cqs_[curr_cqid_].emplace(ctrl_, curr_cqid_, depth, doorbell_stride_);
    curr_cqid_++;
    return curr_cqid_ - 1;
}

Qid NvmeDriver::addSq(uint32_t depth, Qid cqid) {
    std::scoped_lock l{ queues_state_mutex_ };
    if (curr_sqid_ == sqs_.size()) return 0;
    logging::checkCondition(!sqs_[curr_sqid_].has_value());
    logging::checkCondition(cqs_[cqid].has_value());

    sqs_[curr_sqid_].emplace(ctrl_, curr_sqid_, depth, doorbell_stride_, *cqs_[cqid]);
    curr_sqid_++;
    return curr_sqid_ - 1;
}

// TODO: assert that it's page-aligned
// make sure size >= num_blocks * lba. this prevents out of bounds writes. basically round up to the nearest lba from actual data size
dma::Buffer NvmeDriver::dmaAllocate(size_t size) {
    return dma::Buffer{ ctrl_.getIommuCtx(), size }; // rvo
}

std::expected<Cqe, NvmeDriver::Status> NvmeDriver::submitIoCmdSync(const IoSqe& cmd, Qid sqid, std::chrono::steady_clock::time_point deadline) {
    assert(sqid > 0);

    SubmissionQueue& sq{ *sqs_[sqid] };
    auto req_handle_opt{ sq.post(cmd) };
    if (!req_handle_opt) {
        return std::unexpected(Status::Full);
    }
    sq.ringDoorbell();

    CompletionQueue& cq{ *cqs_[sq.cq.queue.qid] }; // go thru cqs_ to get a non-const reference
    Request& req{ *req_handle_opt->req };

    while (req.state != Request::State::Callback) [[unlikely]] {
        cq.reap();
        if (std::chrono::steady_clock::now() >= deadline) [[unlikely]] {
            req.state = Request::State::Orphan;
            return std::unexpected(Status::Timeout);
        }
    }

    return req.cqe;
}

std::expected<RequestHandle, NvmeDriver::Status> NvmeDriver::submitIoCmdAsync(const IoSqe& cmd, Callback callback, Qid sqid) {
    assert(sqid > 0);

    SubmissionQueue& sq{ *sqs_[sqid] };
    auto req_handle_opt{ sq.post(cmd, callback) };
    if (!req_handle_opt) {
        return std::unexpected(Status::Full);
    }
    sq.ringDoorbell();

    return std::move(*req_handle_opt);
}

// TODO: prevent reentrant calls (callback calling poll())
// maybe also have timeouts
uint32_t NvmeDriver::poll(Qid cqid, uint32_t limit) {
    return cqs_[cqid]->reap(limit);
}

}