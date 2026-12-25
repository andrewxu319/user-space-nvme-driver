#include "driver_tests.h"

#include "driver/CompletionQueue.h"
#include "driver/NvmeDriver.h"
#include "driver/SubmissionQueue.h"
#include "driver/dma/Allocator.h"
#include "driver/dma/ScopedBuffer.h"
#include "runtime/Config.h"
#include "runtime/Reactor.h"
#include "utils/logging.h"

#include <algorithm>
#include <array>
#include <execution>
#include <print>
#include <ranges>
#include <span>
#include <thread>

// using uint32_t everywhere because dma::ScopedBuffer takes uint32_t...
// this whole thing has become a bit of an integer type conversion/mismatch fiasco. fix at some point

namespace nvme_driver::testing::driver
{

bool testFlush(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    Qid cqid{ driver.addCq(32) };
    Qid sqid{ driver.addSq(32, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 512u }>>(std::array{ 2uz }) };

    auto cqe_req_handle_expected{ driver.submitIoCmdSync({ IoSqe::Opcode::Flush, Sqe::Psdt::Prp, false, false, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, sqid, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(cqe_req_handle_expected.has_value());

    const Cqe& cqe{ *cqe_req_handle_expected };
    logging::printCqe(cqe);
    return cqe.getStatus().sc == Cqe::StatusCode::Success;
}

bool testWriteReadOneBlock(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    Qid cqid{ driver.addCq(32) };
    Qid sqid{ driver.addSq(32, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 512u }>>(std::array{ 2uz }) };

    size_t lba{ driver.lba };
    uint16_t num_blocks{ 1 };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf.raw. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    // UPDATE: makeDmaAllocator() already checks this
    uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
    uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    dma::ScopedBuffer wr_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(wr_buf.raw.getSize() > 0);
    dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(rd_buf.raw.getSize() > 0);

    uint32_t* wr_arr{ reinterpret_cast<uint32_t*>(wr_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, wr_arr, wr_arr + arr_size_elements, 0xDEADBEEF); // no reason to do this. i just want to. why not

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    // send write request
    auto wr_cqe_req_handle_expected{ driver.submitIoCmdSync({ IoSqe::Opcode::Write, Sqe::Psdt::Prp, false, false, 1, 0, wr_buf.raw.getIova(), 0,
                                                              1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                              0, // slba upper 32 bits
                                                              (static_cast<uint32_t>(num_blocks - 1)) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
                                                              0, 0, 0 },
                                                            sqid, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(wr_cqe_req_handle_expected.has_value());
    const Cqe& wr_cqe{ *wr_cqe_req_handle_expected };
    logging::checkCondition(wr_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(wr_cqe);

    // send read request
    auto rd_cqe_req_handle_expected{ driver.submitIoCmdSync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_buf.raw.getIova(), 0,
                                                              1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                              0, // slba upper 32 bits
                                                              static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
                                                              0, 0, 0 },
                                                            sqid, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(rd_cqe_req_handle_expected.has_value());
    const Cqe& rd_cqe{ *rd_cqe_req_handle_expected };
    logging::checkCondition(rd_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(rd_cqe);

    return (memcmp(wr_arr, rd_arr, arr_size_bytes) == 0);
}

bool testWriteReadMultiPage(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    Qid cqid{ driver.addCq(32) };
    Qid sqid{ driver.addSq(32, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 65536u }>>(std::array{ 4uz }) };

    size_t lba{ driver.lba };
    uint32_t page_size{ static_cast<uint32_t>(driver.device_page_size) };

    constexpr uint32_t num_pages{ 16 };
    uint16_t num_blocks{ static_cast<uint16_t>(num_pages * (page_size / lba)) };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf.raw. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
    uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    dma::ScopedBuffer wr_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(wr_buf.raw.getSize() > 0);
    dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(rd_buf.raw.getSize() > 0);

    uint32_t* wr_arr{ reinterpret_cast<uint32_t*>(wr_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, wr_arr, wr_arr + arr_size_elements, 0xDEADBEEF); // no reason to do this. i just want to. why not

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    // create prp lists for both buffers. put them in the prp2 fields. doing it like this because why not
    auto page_indices{ std::views::iota(uint32_t{ 1 }, num_pages) };
    auto fill_prp_list{
        [page_indices, page_size](auto& prp_list, Iova base) {
            std::for_each(std::execution::par_unseq, page_indices.begin(), page_indices.end(), [&prp_list, base, page_size](uint32_t page_idx) {
                prp_list[page_idx - 1] = base + page_idx * page_size;
            });
        }
    };
    //
    dma::ScopedBuffer wr_prp_list_buf{ page_size, dma_allocator };
    logging::checkCondition(wr_prp_list_buf.raw.getSize() > 0);
    std::array<Iova, num_pages - 1>* wr_prp_list{ new (wr_prp_list_buf.raw.getVaddr()) std::array<Iova, num_pages - 1>{ } };
    Iova wr_prp1{ wr_buf.raw.getIova() };
    Iova wr_prp2{ wr_prp_list_buf.raw.getIova() };
    fill_prp_list(*wr_prp_list, wr_prp1);
    //
    dma::ScopedBuffer rd_prp_list_buf{ page_size, dma_allocator };
    logging::checkCondition(rd_prp_list_buf.raw.getSize() > 0);
    std::array<Iova, num_pages - 1>* rd_prp_list{ new (rd_prp_list_buf.raw.getVaddr()) std::array<Iova, num_pages - 1>{ } };
    Iova rd_prp1{ rd_buf.raw.getIova() };
    Iova rd_prp2{ rd_prp_list_buf.raw.getIova() };
    fill_prp_list(*rd_prp_list, rd_prp1);

    // send write request
    auto wr_cqe_req_handle_expected{ driver.submitIoCmdSync({ IoSqe::Opcode::Write, Sqe::Psdt::Prp, false, false, 1, 0, wr_prp1, wr_prp2,
                                                              1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                              0, // slba upper 32 bits
                                                              (static_cast<uint32_t>(num_blocks - 1)) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
                                                              0, 0, 0 },
                                                            sqid, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(wr_cqe_req_handle_expected.has_value());
    const Cqe& wr_cqe{ *wr_cqe_req_handle_expected };
    logging::checkCondition(wr_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(wr_cqe);

    // send read request
    auto rd_cqe_req_handle_expected{ driver.submitIoCmdSync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_prp1, rd_prp2,
                                                              1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                              0, // slba upper 32 bits
                                                              static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
                                                              0, 0, 0 },
                                                            sqid, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    logging::checkCondition(rd_cqe_req_handle_expected.has_value());
    const Cqe& rd_cqe{ *rd_cqe_req_handle_expected };
    logging::checkCondition(rd_cqe.getStatus().sc == Cqe::StatusCode::Success);
    logging::printCqe(rd_cqe);

    return (memcmp(wr_arr, rd_arr, arr_size_bytes) == 0);
}

bool testAsync(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    Qid cqid{ driver.addCq(32) };
    Qid sqid{ driver.addSq(32, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 512u }>>(std::array{ 2uz }) };

    size_t lba{ driver.lba };
    uint16_t num_blocks{ 1 };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf.raw. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
    uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    dma::ScopedBuffer wr_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(wr_buf.raw.getSize() > 0);
    dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(rd_buf.raw.getSize() > 0);

    uint32_t* wr_arr{ reinterpret_cast<uint32_t*>(wr_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, wr_arr, wr_arr + arr_size_elements, 0xDEADBEEF); // no reason to do this. i just want to. why not

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    // send write request
    static constexpr std::string_view wr_ctx{ "Write command callback context successfully interpreted" };
    constexpr auto wr_callback_lambda{
        [&](const std::string_view* ctx, const Request& req) noexcept {
            const Cqe& cqe{ req.cqe };
            logging::checkCondition(cqe.getStatus().sc == Cqe::StatusCode::Success);
            logging::checkCondition(ctx->length() == wr_ctx.length());
            // logging::printCqe(cqe);
            std::println("{}", *ctx);
        }
    };
    Callback wr_callback{ Callback::make<wr_callback_lambda, const std::string_view>(&wr_ctx) };
    auto wr_req_handle_expected{ driver.submitIoCmdAsync({ IoSqe::Opcode::Write, Sqe::Psdt::Prp, false, false, 1, 0, wr_buf.raw.getIova(), 0,
                                                           1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                           0, // slba upper 32 bits
                                                           (static_cast<uint32_t>(num_blocks - 1)) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
                                                           0, 0, 0 },
                                                         wr_callback, sqid) };
    logging::checkCondition(wr_req_handle_expected.has_value());

    // send read request
    static constexpr std::string_view rd_ctx{ "Read command callback context successfully interpreted" };
    constexpr auto rd_callback_lambda{
        [&](const std::string_view* ctx, const Request& req) noexcept {
            const Cqe& cqe{ req.cqe };
            logging::checkCondition(cqe.getStatus().sc == Cqe::StatusCode::Success);
            logging::checkCondition(ctx->length() == rd_ctx.length());
            // logging::printCqe(cqe);
            std::println("{}", *ctx);
        }
    };
    Callback rd_callback{ Callback::make<rd_callback_lambda, const std::string_view>(&rd_ctx) };
    auto rd_req_handle_expected{ driver.submitIoCmdAsync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_buf.raw.getIova(), 0,
                                                           1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                           0, // slba upper 32 bits
                                                           static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
                                                           0, 0, 0 },
                                                         rd_callback, sqid) };
    logging::checkCondition(rd_req_handle_expected.has_value());

    std::this_thread::sleep_for(std::chrono::seconds(2)); // wait for commands to complete

    uint32_t reaped{ };
    while (reaped < 2) {
        reaped += driver.poll(cqid, 2);
    }

    return (memcmp(wr_arr, rd_arr, arr_size_bytes) == 0);
}

// give the queues very small depths and write more than they can handle. when the queues are full, they should drop reject any new commands
bool testSqFull(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    constexpr uint32_t depth{ 4 };
    Qid cqid{ driver.addCq(depth) };
    Qid sqid{ driver.addSq(depth, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 512u }>>(std::array{ 32uz }) };

    size_t lba{ driver.lba };
    uint16_t num_blocks{ 1 };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf.raw. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
    uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(rd_buf.raw.getSize() > 0);

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    int success_count{ };
    int failure_count{ };

    constexpr int attempts{ 30 };
    std::vector<std::optional<RequestHandle>> req_handles{ }; // this solves the problem of each RequestHandle going out of scope at the end of its loop iteration. move them into a persistent owning array
    req_handles.reserve(depth - 1);
    std::array<int, attempts> output{ }; // same lifetime issue but for i. set to -1 if the attempt succeeds
    std::ranges::iota(output, 0);
    std::array<int, attempts> expected{ output };
    expected[0] = -1;
    expected[1] = -1;
    expected[2] = -1;
    for (int i{ }; i < attempts; i++) {
        // send read request
        constexpr auto rd_callback_lambda{
            [](int* ctx, const Request& req) noexcept {
                const Cqe& cqe{ req.cqe };
                logging::checkCondition(cqe.getStatus().sc == Cqe::StatusCode::Success);
                // logging::printCqe(cqe);
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                std::println("Request {} successfully completed", *ctx);
                *ctx = -1;
            }
        };
        Callback rd_callback{ Callback::make<rd_callback_lambda, int>(&output[i]) }; // ctx is the attempt #
        auto rd_req_handle_expected{ driver.submitIoCmdAsync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_buf.raw.getIova(), 0,
                                                               1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                               0, // slba upper 32 bits
                                                               static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
                                                               0, 0, 0 },
                                                             rd_callback, sqid) };

        if (rd_req_handle_expected.has_value()) {
            success_count++;
            req_handles.push_back(std::move(*rd_req_handle_expected));
        } else if (rd_req_handle_expected.error() == NvmeDriver::Status::Full) {
            failure_count++;
        } else {
            logging::checkCondition(false);
        }
    }

    std::this_thread::sleep_for(std::chrono::seconds(2)); // wait for commands to complete

    driver.poll(cqid);

    std::println("{} commands successfully post ({} expected), {} failures from full SQ ({} expected)", success_count, depth - 1, failure_count, attempts - depth + 1);

    return (success_count == depth - 1) && (failure_count == attempts - depth + 1) && (output == expected);
}

// similar to testSqFull, but the first 3 requests get orphaned (RequestHandle's go out of scope before requests are complete). we should usually see no successfully completed requests (depending on timing technically), because all subsequent requests would have been rejected due to a full sq, and later when the requests get completed, their callbacks don't execute since they are orphaned. the first 3 requests did execute though in terms of disk operation. if this was a write operation, the write would have succeeded with no callback (which is expected)
bool testOrphan(const std::string& bdf) {
    NvmeDriver driver{ bdf };
    constexpr uint32_t depth{ 4 };
    Qid cqid{ driver.addCq(depth) };
    Qid sqid{ driver.addSq(depth, cqid) };
    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<std::array{ 512u }>>(std::array{ 2uz }) };

    size_t lba{ driver.lba };
    uint16_t num_blocks{ 1 };
    // make sure for each buffer, dma buffer size >= num_blocks * lba, ESPECIALLY for rd_buf.raw. this prevents out of bounds writes. basically round up to the nearest lba from arr_size
    uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
    uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
    logging::checkCondition(rd_buf.raw.getSize() > 0);

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    int success_count{ };
    int failure_count{ };

    constexpr int attempts{ 30 };
    std::vector<std::optional<RequestHandle>> req_handles{ }; // this solves the problem of each RequestHandle going out of scope at the end of its loop iteration. move them into a persistent owning array
    req_handles.reserve(depth - 1);
    std::array<int, attempts> output{ }; // same lifetime issue but for i. set to -1 if the attempt succeeds
    std::ranges::iota(output, 0);
    std::array<int, attempts> expected{ output }; // no callback should run, so output shouldn't be mutated
    for (int i{ }; i < attempts; i++) {
        // send read request
        constexpr auto rd_callback_lambda{
            [](int* ctx, const Request& req) noexcept {
                const Cqe& cqe{ req.cqe };
                logging::checkCondition(cqe.getStatus().sc == Cqe::StatusCode::Success);
                // logging::printCqe(cqe);
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                std::println("Request {} successfully completed", *ctx);
                *ctx = -1;
            }
        };
        Callback rd_callback{ Callback::make<rd_callback_lambda, int>(&output[i]) }; // ctx is the attempt #
        auto rd_req_handle_expected{ driver.submitIoCmdAsync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_buf.raw.getIova(), 0,
                                                               1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                               0, // slba upper 32 bits
                                                               static_cast<uint32_t>(num_blocks - 1), // nlb = num_blocks - 1, fua = 0, lr = 0
                                                               0, 0, 0 },
                                                             rd_callback, sqid) };

        if (rd_req_handle_expected.has_value()) {
            // orphan the first depth - 1 requests. make them go out of scope at the end of loop iteration
            if (i >= depth - 1) {
                req_handles.push_back(std::move(*rd_req_handle_expected));
            }
        } else {
            logging::checkCondition(rd_req_handle_expected.error() == NvmeDriver::Status::Full);
        }
    }

    std::this_thread::sleep_for(std::chrono::seconds(2)); // wait for commands to complete

    driver.poll(cqid);

    return output == expected;
}
}