#include "tests.h"

#include "CompletionQueue.h"
#include "DmaBuf.h"
#include "SubmissionQueue.h"
#include "utils/logging.h"
#include "utils/sys.h"

#include <algorithm>
#include <array>
#include <execution>
#include <print>
#include <span>

namespace nvme_driver::testing
{

Tests::Tests(const std::string &bdf)
    : driver_{ bdf }
{
}

void Tests::testFlush() {
    auto cqe_expected{ driver_.submitIoCmdSync({
        IoSqe::Opcode::Flush,
        Sqe::Psdt::Prp,
        false,
        false,
        1,
        0,
        0,
        0,
        0, 0, 0, 0, 0, 0
    }, 1, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(cqe_expected.has_value());

    logging::printCqe(*cqe_expected);
}

void Tests::testWriteReadOneBlock() {
    size_t lba{ driver_.lba };
    uint16_t num_blocks{ 1 };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    size_t arr_size_bytes{ num_blocks * lba };
    size_t arr_size_elements{ arr_size_bytes / sizeof(uint32_t) };
    DmaBuf wr_buf{ driver_.dmaAllocate(arr_size_bytes) };
    DmaBuf rd_buf{ driver_.dmaAllocate(arr_size_bytes) };

    uint32_t* wr_arr{ static_cast<uint32_t*>(wr_buf.raw.vaddr) };
    std::fill(std::execution::par_unseq, wr_arr, wr_arr + arr_size_elements, 0xDEADBEEF); // no reason to do this. i just want to. why not

    uint32_t* rd_arr{static_cast<uint32_t*>(rd_buf.raw.vaddr) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    // send write request
    auto wr_cqe_expected{ driver_.submitIoCmdSync({
        IoSqe::Opcode::Write,
        Sqe::Psdt::Prp,
        false,
        false,
        1,
        0,
        wr_buf.raw.iova,
        0,
        1000, // slba lower 32 bits: "starting lba". arbitrary block number
        0, // slba upper 32 bits
        (static_cast<uint32_t>(num_blocks - 1)) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
        0,
        0,
        0
    }, 1, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(wr_cqe_expected.has_value());
    const Cqe& wr_cqe{ *wr_cqe_expected };
    logging::checkCondition(wr_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(wr_cqe);
    
    // send read request
    auto rd_cqe_expected{ driver_.submitIoCmdSync({
        IoSqe::Opcode::Read,
        Sqe::Psdt::Prp,
        false,
        false,
        1,
        0,
        rd_buf.raw.iova,
        0,
        1000, // slba lower 32 bits: "starting lba". arbitrary block number
        0, // slba upper 32 bits
        static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
        0,
        0,
        0
    }, 1, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(rd_cqe_expected.has_value());
    const Cqe& rd_cqe{ *rd_cqe_expected };
    logging::checkCondition(rd_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(rd_cqe);

    std::println("Result: {}", memcmp(wr_arr, rd_arr, arr_size_bytes) == 0);
}

}