#pragma once

#include <NvmeCtrl.h>

#include <DmaBuf.h>
#include <utils/logging.h>

#include <vfn/nvme/ctrl.h>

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
    Queue(const NvmeCtrl& ctrl, int qid, size_t depth, uint8_t doorbell_stride, int cqid) requires std::same_as<EntryT, Sqe>;
    // cq constructor
    Queue(const NvmeCtrl& ctrl, int qid, size_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector = std::nullopt) requires std::same_as<EntryT, Cqe>;
    Queue(const Queue& other) = delete;
    Queue(Queue&& other) noexcept = delete;
    ~Queue();
    Queue& operator=(const Queue& other) = delete;
    Queue& operator=(Queue&& other) noexcept = delete;

private:
    DmaBuf dma_buf_; // descriptor of the dma buffer (one or more pages)
    const NvmeCtrl& ctrl_;
    int qid_;
    [[no_unique_address]] std::conditional_t<std::same_as<EntryT, Sqe>, int, Empty> cqid_; // for sq only: qid of corresponding cq
    size_t depth_;
    uint32_t doorbell_;
    [[no_unique_address]] std::conditional_t<std::same_as<EntryT, Cqe>, std::optional<uint16_t>, Empty> interrupt_vector_;
    uint8_t doorbell_stride_;
};

// sq constructor
template <QueueEntry EntryT>
Queue<EntryT>::Queue(const NvmeCtrl& ctrl, int qid, size_t depth, uint8_t doorbell_stride, int cqid)
requires std::same_as<EntryT, Sqe>
    : DmaBuf{ ctrl.get(), depth * sizeof(EntryT) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    ctrl_{ ctrl },
    qid_{ qid },
    cqid_{ cqid },
    depth_{ depth },
    doorbell_{ static_cast<std::byte*>(ctrl.get()->doorbells) + 2 * qid * (4 << doorbell_stride) },
    doorbell_stride_{ doorbell_stride }
{
    assert(qid >= 0);
    assert(depth <= ctrl->config.mqes + 1);
    assert(depth > 1);

    union nvme_cmd cmd{ .create_sq{
        .opcode = NVME_ADMIN_CREATE_SQ,
        .prp1 = dma_buf_.get()->iova,
        .qid = qid,
        .qsize = depth - 1,
        .qflags = NVME_Q_PC,
        .cqid = cqid
    } };
    logging::check_status(__admin(ctrl_.get(), &cmd));
}

// cq constructor
template <QueueEntry EntryT>
Queue<EntryT>::Queue(const NvmeCtrl& ctrl, int qid, size_t depth, uint8_t doorbell_stride, std::optional<uint16_t> interrupt_vector)
requires std::same_as<EntryT, Cqe>
    : DmaBuf{ ctrl.get(), depth * sizeof(EntryT) }, // allocate 1 or more pages of dma memory to store the queue's proper contents
    ctrl_{ ctrl },
    qid_{ qid },
    depth_{ depth },
    doorbell_{ static_cast<std::byte*>(ctrl.get()->doorbells) + (2 * qid + 1) * (4 << doorbell_stride) },
    interrupt_vector_{ interrupt_vector },
    doorbell_stride_{ doorbell_stride }
{
    assert(qid >= 0);
    assert(depth <= ctrl->config.mqes + 1);
    assert(depth > 1);

    union nvme_cmd cmd{ .create_cq{
        .opcode = NVME_ADMIN_CREATE_CQ,
        .prp1 = dma_buf_.get()->iova,
        .qid = qid,
        .qsize = depth - 1,
        .qflags = NVME_Q_PC | (interrupt_vector ? NVME_CQ_IEN : 0x0),
        .iv = interrupt_vector.value_or(0)
    } };
    logging::check_status(__admin(ctrl_.get(), &cmd));
}

template <QueueEntry EntryT>
Queue<EntryT>::~Queue() {
    union nvme_cmd cmd{
        .delete_q{
            .opcode = std::same_as<EntryT, Sqe> ? NVME_ADMIN_DELETE_SQ : NVME_ADMIN_DELETE_CQ,
            .qid = qid_
        }
    };
    logging::check_status(__admin(&ctrl_, &cmd)); // exception in destructor is fine because implicit noexcept prevents exception from propagating => immediately terminate
}

}