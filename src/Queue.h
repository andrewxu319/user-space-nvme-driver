#pragma once

#include <NvmeCtrl.h>

#include <DmaBuf.h>
#include <utils/logging.h>

#include <vfn/nvme.h>
// #include <vfn/nvme/ctrl.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace nvme_driver
{

struct Sqe {
    ;
};

struct Cqe {
    ;
};

struct Empty {};

template <typename T>
concept QueueEntry = std::same_as<T, Sqe> || std::same_as<T, Cqe>;

template <QueueEntry EntryT>
class Queue {
public:
    // sq constructor
    Queue(NvmeCtrl& ctrl, uint16_t qid, size_t depth, uint8_t doorbell_stride, uint16_t cqid) requires std::same_as<EntryT, Sqe>;
    // cq constructor
    Queue(NvmeCtrl& ctrl, uint16_t qid, size_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt) requires std::same_as<EntryT, Cqe>;
    Queue(const Queue& other) = delete;
    Queue(Queue&& other) noexcept = delete;
    ~Queue();
    Queue& operator=(const Queue& other) = delete;
    Queue& operator=(Queue&& other) noexcept = delete;

private:
    DmaBuf dma_buf_; // descriptor of the dma buffer (one or more pages)
    NvmeCtrl& ctrl_;
    size_t depth_;
    std::byte* doorbell_;
    [[no_unique_address]] std::conditional_t<std::same_as<EntryT, Cqe>, std::optional<uint16_t>, Empty> interrupt_vector_;
    uint16_t qid_;
    [[no_unique_address]] std::conditional_t<std::same_as<EntryT, Sqe>, uint16_t, Empty> cqid_; // for sq only: qid of corresponding cq
    uint8_t doorbell_stride_;
};

// sq constructor
template <QueueEntry EntryT>
Queue<EntryT>::Queue(NvmeCtrl& ctrl, uint16_t qid, size_t depth, uint8_t doorbell_stride, uint16_t cqid)
requires std::same_as<EntryT, Sqe>
    : dma_buf_{ __iommu_ctx(ctrl.get()), depth * sizeof(EntryT) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    ctrl_{ ctrl },
    depth_{ depth },
    doorbell_{ static_cast<std::byte*>(ctrl.get()->doorbells) + 2 * qid * (4 << doorbell_stride) },
    qid_{ qid },
    cqid_{ cqid },
    doorbell_stride_{ doorbell_stride }
{
    assert(1 <= qid && qid <= ctrl.get()->config.nsqa + 1);
    assert(depth <= ctrl.get()->config.mqes + 1);
    assert(depth > 1);

    nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1 = dma_buf_.get()->iova,
        .qid = qid,
        .qsize = static_cast<uint16_t>(depth - 1),
        .qflags = NVME_Q_PC,
        .cqid = cqid
    } };
    ctrl_.sendAdminCommand(cmd);
}

// cq constructor
template <QueueEntry EntryT>
Queue<EntryT>::Queue(NvmeCtrl& ctrl, uint16_t qid, size_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector)
requires std::same_as<EntryT, Cqe>
    : dma_buf_{ __iommu_ctx(ctrl.get()), depth * sizeof(EntryT) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    ctrl_{ ctrl },
    depth_{ depth },
    doorbell_{ static_cast<std::byte*>(ctrl.get()->doorbells) + (2 * qid + 1) * (4 << doorbell_stride) },
    interrupt_vector_{ interrupt_vector },
    qid_{ qid },
    doorbell_stride_{ doorbell_stride }
{
    assert(1 <= qid && qid <= ctrl.get()->config.nsqa + 1);
    assert(depth <= ctrl.get()->config.mqes + 1);
    assert(depth > 1);

    nvme_cmd cmd{ .create_cq{
        .opcode = NVME_ADMIN_CREATE_CQ,
        .prp1 = dma_buf_.get()->iova,
        .qid = qid,
        .qsize = static_cast<uint16_t>(depth - 1),
        .qflags = static_cast<uint16_t>(NVME_Q_PC | (interrupt_vector ? NVME_CQ_IEN : 0x0)),
        .iv = interrupt_vector.value_or(0)
    } };
    ctrl_.sendAdminCommand(cmd);
}

template <QueueEntry EntryT>
Queue<EntryT>::~Queue() {
    nvme_cmd cmd{
        .delete_q{
            .opcode = std::same_as<EntryT, Sqe> ? NVME_ADMIN_DELETE_SQ : NVME_ADMIN_DELETE_CQ,
            .qid = qid_
        }
    };
    ctrl_.sendAdminCommand(cmd); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate
}

}