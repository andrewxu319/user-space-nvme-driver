// good place to do more compile time functional programming to generate expected outputs (definitely overkill)

#include "testing.h"

#include "driver/NvmeDriver.h"
#include "driver/dma/Allocator.h"
#include "driver/dma/Cache.h"
#include "driver/dma/ScopedBuffer.h"
#include "utils/logging.h"

#include <cstddef>
#include <execution>
#include <latch>
#include <ranges>
#include <thread>
#include <utility>

using namespace nvme_driver::dma;

namespace nvme_driver::testing::dma
{

class DmaTest : public ::testing::Test {
protected:
    NvmeDriver driver_{ bdf };

    struct Op {
        enum class Opcode {
            Allocate,
            Deallocate,
            Sync
        };

        static constexpr size_t invalid{ 0 }; // random value for dealloc_slot. definitely not the safest thing to do, but i dont want to overcomplicate it

        Opcode opcode;
        size_t latch_idx{ };
        uint32_t size{ };
        uint8_t size_class_idx{ };
        size_t dealloc_slot{ }; // slot to deallocate from
        bool use_templated_functions{ };
        size_t allocator_free_exp{ }; // expected # of free chunks in allocator
        size_t cache_free_exp{ }; // expected # of free chunks in allocator
        bool failure_exp{ }; // whether the allocation should fail due to running out of buffers
    };

    template <Op op_param>
    static bool testOp(auto& allocator, auto& cache, auto size_classes, auto& latches, std::optional<Buffer>& alloc_slot, std::optional<Buffer>& dealloc_slot) {
        static constexpr Op op{ op_param };
        if constexpr (op.opcode == Op::Opcode::Allocate) {
            if constexpr (op.use_templated_functions) {
                alloc_slot = std::move(cache.template allocate<op.size>());
            } else {
                alloc_slot = std::move(cache.allocate(op.size));
            }

            if constexpr (op.failure_exp) {
                EXPECT_TRUE(!(*alloc_slot)); // should be an invalid buffer handle
            } else {
                // iova and vaddr must be chunk aligned
                EXPECT_EQ(alloc_slot->getIova() % alloc_slot->getSize(), 0);
                EXPECT_EQ(reinterpret_cast<std::uintptr_t>(alloc_slot->getVaddr()) % alloc_slot->getSize(), 0);

                // check allocation size
                EXPECT_EQ(alloc_slot->getSize(), size_classes[op.size_class_idx]);
            }
        } else if constexpr (op.opcode == Op::Opcode::Deallocate) {
            if constexpr (op.use_templated_functions) {
                cache.template deallocate<op.size>(std::move(*dealloc_slot));
            } else {
                cache.deallocate(std::move(*dealloc_slot));
            }
            dealloc_slot = std::nullopt;
        } else {
            latches[op.latch_idx].arrive_and_wait();
            return true;
        }

        size_t allocator_free_actual{ allocator.policy.getNumFree(op.size_class_idx) };
        size_t cache_free_actual{ cache.getNumFree(op.size_class_idx) };

        logging::debugLog("DMA op: allocator free actual {} (expected {}), cache free actual {} (expected {}).", allocator_free_actual, op.allocator_free_exp, cache_free_actual, op.cache_free_exp);

        return (allocator_free_actual == op.allocator_free_exp) && (cache_free_actual == op.cache_free_exp);
    }

    template <std::array ops>
    static bool testOps(auto& allocator, auto& cache, auto size_classes, auto& buffers_in_use, auto& latches) { // pass buffer_in_use so we can test using those buffers to send commands
        // compiler deduces <size_t... idx> from the runtime arguments, which in turn come from std::make_index_sequence
        // common pattern---use immediately invoked lambda expression to initialize an object as a function of template parameters
        // loop doesnt work because ops[idx] is used as a template argument
        std::array<bool, ops.size()> results{ [&]<size_t... idx>(std::index_sequence<idx...>) {
            return std::array<bool, ops.size()>{
                testOp<ops[idx]>(allocator, cache, size_classes, latches, buffers_in_use[idx], buffers_in_use[ops[idx].dealloc_slot])...
            };
        }(std::make_index_sequence<ops.size()>{ }) };
        for (size_t i{ }; i < results.size(); i++) {
            EXPECT_TRUE(results[i]); // for easy inspection of the index
            if (!results[i]) {
                return false;
            }
        }
        return true;
    }

    template <typename... Arrs> // pack of Op arrays
    static consteval size_t countLatches(const Arrs&... arrs) {
        size_t count{ };
        auto fn{
            [&](const auto& arr) {
                for (const Op& op : arr) {
                    count = std::max(op.latch_idx + 1, count);
                }
            }
        };
        (fn(arrs), ...);
        return count;
    }

    template <size_t N>
    static std::array<std::latch, N> makeLatches(size_t num_threads) {
        auto makeLatch([&]<size_t>() { // template size_t to discard idx
            return std::latch{ static_cast<std::ptrdiff_t>(num_threads) };
        });
        return [&]<size_t... idx>(std::index_sequence<idx...>) {
            return std::array<std::latch, N>{ makeLatch.template operator()<idx>()... };
        }(std::make_index_sequence<N>{ });
    }
};

TEST_F(DmaTest, CacheBasic) {
    constexpr uint8_t num_size_classes{ 2 };
    constexpr std::array<uint32_t, num_size_classes> size_classes{ 4096u, 512u };
    constexpr std::array<size_t, num_size_classes> allocator_capacities{ 16uz, 16uz };
    constexpr std::array<size_t, num_size_classes> cache_capacities{ 8uz, 8uz };
    using Policy = SegregatedPool<size_classes>;
    constexpr size_t num_threads{ 1 };

    Allocator allocator{ driver_.makeDmaAllocator<Policy>(allocator_capacities) };
    Cache<Policy, cache_capacities> cache{ allocator };

    static constexpr std::array ops{
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, false, 12, 3, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 20, 1, Op::invalid, true, 12, 3, false },
        Op{ Op::Opcode::Sync, 0 }, // just to check it works
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 0, true, 12, 4, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 20, 1, 1, false, 12, 4 }
    };

    std::array<std::optional<Buffer>, ops.size()> buffers_in_use{ };
    auto latches{ makeLatches<countLatches(ops)>(num_threads) };
    EXPECT_TRUE(testOps<ops>(allocator, cache, size_classes, buffers_in_use, latches));
}

TEST_F(DmaTest, CacheEmptyFull) {
    constexpr uint8_t num_size_classes{ 2 };
    constexpr std::array<uint32_t, num_size_classes> size_classes{ 4096u, 512u };
    constexpr std::array<size_t, num_size_classes> allocator_capacities{ 16uz, 9uz }; // see if it works when capacities is not a power of 2
    constexpr std::array<size_t, num_size_classes> cache_capacities{ 8uz, 5uz };
    using Policy = SegregatedPool<size_classes>;
    constexpr size_t num_threads{ 1 };

    Allocator allocator{ driver_.makeDmaAllocator<Policy>(allocator_capacities) };
    Cache<Policy, cache_capacities> cache{ allocator };

    static constexpr std::array ops{
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 12, 3, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 12, 2, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 12, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 12, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 8, 3, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 8, 2, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 8, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 8, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 4, 3, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 4, 2, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 4, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 4, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 0, 3, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 0, 2, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 0, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 0, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 0, 0, true }, // full => failed
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 0, true, 0, 1, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 1, true, 0, 2, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 2, true, 0, 3, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 3, true, 0, 4, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 4, true, 0, 5, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 5, true, 0, 6, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 6, true, 0, 7, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 7, true, 0, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 8, true, 1, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 9, true, 2, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 10, true, 3, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 11, true, 4, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 12, true, 5, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 13, true, 6, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 14, true, 7, 8, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 15, true, 8, 8, false }, // our dma code assumes no double frees
        Op{ Op::Opcode::Allocate, Op::invalid, 2000, 0, Op::invalid, true, 8, 7, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 2000, 0, 33, true, 8, 8, false },

        // now check the other size class
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 7, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 7, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 5, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 5, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 3, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 3, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 1, 1, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 1, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 0, 0, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 0, 0, true }, // full => failed
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 35, true, 0, 1, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 36, true, 0, 2, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 37, true, 0, 3, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 38, true, 0, 4, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 39, true, 0, 5, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 40, true, 1, 5, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 41, true, 2, 5, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 42, true, 3, 5, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 43, true, 4, 5, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 4, 4, false },
        Op{ Op::Opcode::Deallocate, Op::invalid, 512, 1, 54, true, 4, 5, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 4, 4, false },
        Op{ Op::Opcode::Allocate, Op::invalid, 512, 1, Op::invalid, true, 4, 3, false },
        // keep the last 2 buffers to send some test commands. Allocator will free everything on destruction anyway
    };

    std::array<std::optional<Buffer>, ops.size()> buffers_in_use{ };
    auto latches{ makeLatches<countLatches(ops)>(num_threads) }; // this will be empty
    EXPECT_TRUE(testOps<ops>(allocator, cache, size_classes, buffers_in_use, latches));

    /////////////////////////////////////////////////////
    // copied from testing::driver_::testWriteReadOneBlock
    CqHandle cq{ driver_.makeCq(32) };
    SqHandle sq{ driver_.makeSq(32, cq) };

    constexpr uint32_t num_blocks{ 1 };
    constexpr uint32_t arr_size_bytes{ 512 };
    constexpr uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
    ScopedBuffer wr_buf{ std::move(*buffers_in_use[buffers_in_use.size() - 2]), cache };
    EXPECT_GT(wr_buf.raw.getSize(), 0);
    ScopedBuffer rd_buf{ std::move(*buffers_in_use[buffers_in_use.size() - 1]), cache };
    EXPECT_GT(rd_buf.raw.getSize(), 0);

    uint32_t* wr_arr{ reinterpret_cast<uint32_t*>(wr_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, wr_arr, wr_arr + arr_size_elements, 0xDEADBEEF); // no reason to do this. i just want to. why not

    uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
    std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

    // send write request
    auto wr_cqe_req_expected{ sq->submitIoCmdSync({ IoSqe::Opcode::Write, Sqe::Psdt::Prp, false, false, 1, 0, wr_buf.raw.getIova(), 0,
                                                    1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                    0, // slba upper 32 bits
                                                    (num_blocks - 1) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
                                                    0, 0, 0 },
                                                  std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    EXPECT_TRUE(wr_cqe_req_expected.has_value());
    const Cqe& wr_cqe{ *wr_cqe_req_expected };
    EXPECT_EQ(wr_cqe.getStatus().sc, Cqe::StatusCode::Success);
    logging::printCqe(wr_cqe);

    // send read request
    auto rd_cqe_req_expected{ sq->submitIoCmdSync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_buf.raw.getIova(), 0,
                                                    1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                    0, // slba upper 32 bits
                                                    num_blocks - 1, // nlb = num_blocks - 1, fua = 0, lr = 0
                                                    0, 0, 0 },
                                                  std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    EXPECT_TRUE(rd_cqe_req_expected.has_value());
    const Cqe& rd_cqe{ *rd_cqe_req_expected };
    EXPECT_EQ(rd_cqe.getStatus().sc, Cqe::StatusCode::Success);
    logging::printCqe(rd_cqe);

    EXPECT_EQ(memcmp(wr_arr, rd_arr, arr_size_bytes), 0);
}
} // namespace nvme_driver::testing::dma