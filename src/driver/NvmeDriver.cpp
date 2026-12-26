#include "NvmeDriver.h"

#include "driver/IoSqe.h"
#include "utils/sys.h"
#include "utils/types.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace nvme_driver
{

NvmeDriver::NvmeDriver(const std::string& bdf)
    : ctrl_{ bdf },
      cqs_{ },
      sqs_{ },
      cqids_{ config::max_num_queues },
      sqids_{ config::max_num_queues },
      cqs_mutex_{ },
      sqs_mutex_{ } {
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

    sqids_.allocate(); // get qid 0
    cqids_.allocate(); // get qid 0
}

std::optional<CqHandle> NvmeDriver::makeCq(uint32_t depth) {
    Qid cqid;
    {
        std::scoped_lock l{ cqs_mutex_ };
        cqid = cqids_.allocate().second;
    }
    assert(cqid > 0);
    if (cqid == cqids_.full_marker) {
        return std::nullopt;
    }

    static constexpr std::optional<uint16_t> interrupt_vector{ std::nullopt }; // maybe implement later
    cqs_[cqid].emplace(ctrl_, cqid, depth, doorbell_stride_, interrupt_vector);
    CompletionQueue& cq{ *cqs_[cqid] };

    nvme_cmd cmd{ .create_cq{
        .opcode = NVME_ADMIN_CREATE_CQ,
        .prp1   = cq.getDmaBufIova(),
        .qid    = cqid,
        .qsize  = static_cast<uint16_t>(depth - 1),
        .qflags = static_cast<uint16_t>(NVME_Q_PC | (interrupt_vector ? NVME_CQ_IEN : 0x0)),
        .iv     = interrupt_vector.value_or(0),
    } };
    ctrl_.sendAdminCommand(cmd);

    // can't use make_optional because constructor is private => std::optional can't call it
    // return value is a temporary => goes in move constructor automatically
    return CqHandle{ cq, *this };
}

std::optional<SqHandle> NvmeDriver::makeSq(uint32_t depth, CqHandle& cq_handle) {
    assert(cq_handle && "Invalid CQ handle!");
    if (!cq_handle) {
        return std::nullopt;
    }

    Qid sqid;
    {
        std::scoped_lock l{ sqs_mutex_ };
        sqid = sqids_.allocate().second;
    }
    assert(sqid > 0);
    if (sqid == sqids_.full_marker) {
        return std::nullopt;
    }

    sqs_[sqid].emplace(ctrl_, sqid, depth, doorbell_stride_, *cq_handle);
    SubmissionQueue& sq{ *sqs_[sqid] };
    nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1   = sq.getDmaBufIova(),
        .qid    = sqid,
        .qsize  = static_cast<uint16_t>(depth - 1),
        .qflags = NVME_Q_PC,
        .cqid   = cq_handle->getQid() } };
    ctrl_.sendAdminCommand(cmd);

    // can't do rvo because constructor is private => std::optional can't call it
    // return value is a temporary => goes in move constructor automatically
    return SqHandle{ sq, *this };
}

void NvmeDriver::destroyCq(Qid qid) {
    nvme_cmd cmd{
        .delete_q{
            .opcode = NVME_ADMIN_DELETE_CQ,
            .qid    = qid,
        }
    };
    ctrl_.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate

    cqs_[qid] = std::nullopt;

    std::scoped_lock l{ cqs_mutex_ };
    cqids_.deallocate(qid);
}

void NvmeDriver::destroySq(Qid qid) {
    nvme_cmd cmd{
        .delete_q{
            .opcode = NVME_ADMIN_DELETE_SQ,
            .qid    = qid,
        }
    };
    ctrl_.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate

    sqs_[qid] = std::nullopt;

    std::scoped_lock l{ sqs_mutex_ };
    sqids_.deallocate(qid);
}

}