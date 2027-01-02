#include "testing.h"

#include "driver/NvmeDriver.h"
#include "driver/dma/ScopedBuffer.h"
#include "runtime/Completer.h"
#include "runtime/Reactor.h"
#include "runtime/Submitter.h"

#include <gmock/gmock.h>

#include <algorithm>
#include <chrono>
#include <execution>
#include <ranges>
#include <thread>
#include <utility>

/**
 * testing plan: write a big chunk of blocks upfront, then make repeated reads of maybe varying sizes. then check correctness of the results.

 TODO: test drain
 */

using namespace nvme_driver::runtime;

namespace nvme_driver::testing::runtime
{

class RuntimeTest : public ::testing::Test {
protected:
    struct SubmitterConfig {
        size_t unique_completer_idx{ std::numeric_limits<size_t>::max() }; // if invalid
        uint32_t sq_depth{ };
        bool valid; // some threads don't have submitters. std::optional can't go in a template
    };

    struct CompleterConfig {
        size_t unique_completer_idx{ std::numeric_limits<size_t>::max() }; // if valid
        bool valid; // whether this thread is a completer. channel_config.completer == Agent::Client must also be true
    };

    struct ThreadConfig {
        Channel channel_config;
        SubmitterConfig submitter_config;
        CompleterConfig completer_config;
    };

    template <size_t NumThreads>
    struct Topology {
        Config config;
        uint32_t cq_depth;
        uint32_t shared_sq_depth;
        std::array<ThreadConfig, NumThreads> thread_configs;
        size_t num_threads{ NumThreads };

        consteval size_t getNumCompleters() const {
            auto completer_idxs{
                thread_configs
                | std::views::filter([](const ThreadConfig& thread_config) { return thread_config.completer_config.valid; })
                | std::views::transform([](const ThreadConfig& thread_config) { return thread_config.completer_config.unique_completer_idx; })
            };
            if (std::ranges::empty(completer_idxs)) {
                return 0;
            }
            return std::ranges::max(completer_idxs) + 1;
        }
    };

    struct Op {
        size_t tid;
        size_t size_blocks; // <= 9 on my qemu
    };

    struct OpWithBlockIdx {
        size_t tid;
        size_t size_blocks;
        size_t block_idx; // fill this with getBlockIdx during construction
    };

    template <Topology topology, auto workload, bool batch_submit = false>
    static bool run() {
        // workload setup
        // clang-format off
        static constexpr auto workload_info{ // can't unpack here. something to do with constexpr i forgot
            [&] {
                uint16_t block_idx{ };
                std::array<OpWithBlockIdx, workload.size()> result{ };
                for (size_t i{ }; i < workload.size(); i++) {
                    result[i] = {
                        workload[i].tid,
                        workload[i].size_blocks,
                        block_idx
                    };
                    block_idx += workload[i].size_blocks;
                }
                return std::pair{ result, block_idx };
            }()
        }; // clang-format on
        static constexpr auto workload_with_block_idx{ workload_info.first };
        static constexpr uint32_t num_blocks{ workload_info.second };

        NvmeDriver driver{ bdf };

        // assume these at compile time... deal with other possible sizes later. maybe just template all of the tests or make the page size & lba configurable at compile time
        static constexpr size_t lba{ 512 };
        static constexpr uint32_t device_page_size{ 4096 };
        EXPECT_EQ(lba, driver.lba);
        EXPECT_EQ(device_page_size, driver.device_page_size);

        // THIS PART IS ESSENTIALLY A COPY OF testWriteReadMultiPage
        static constexpr uint32_t elements_per_block{ static_cast<uint32_t>(lba / sizeof(uint32_t)) };
        static_assert(num_blocks <= 256); // smallest of common maximum transaction sizes allowed
        // TODO: assert this is less than transaction limit read from controller's mdts
        static constexpr uint32_t num_blocks_per_device_page{ static_cast<uint32_t>(device_page_size / lba) };
        static constexpr uint32_t num_device_pages{ (num_blocks + num_blocks_per_device_page - 1) / num_blocks_per_device_page }; // round up
        static constexpr uint32_t arr_size_bytes{ num_blocks * static_cast<uint32_t>(lba) };
        static constexpr uint32_t arr_size_elements{ arr_size_bytes / static_cast<uint32_t>(sizeof(uint32_t)) };
        size_t host_page_size{ sys::getHostPageSize() };
        [[assume((host_page_size != 0) && ((host_page_size & (host_page_size - 1)) == 0))]]; // host_page_size is a power of 2. compiler thinks std::has_single_bit has potential side effects
        size_t num_host_pages{ (arr_size_bytes + host_page_size - 1) / host_page_size };

        EXPECT_TRUE(std::ranges::all_of(workload, [=](size_t size_blocks) { return size_blocks <= (num_blocks_per_device_page + 1); }, &Op::size_blocks)); // all ops need to fit in 2 device pages (for now) because i don't feel like allocating more dma pages for prp lists every time. to fit in 2 pages the size must be at most this much (bc sub-buffers for each op might not be page aligned). on my qemu this is 9 blocks max

        CqHandle cq{ driver.makeCq(2) };
        SqHandle sq{ driver.makeSq(2, cq) };

        static constexpr uint32_t arr_size_class{ std::bit_ceil<uint32_t>(num_blocks * 512) }; // round size class up to nearest power of 2
        auto dma_allocator{ [&] {
            if constexpr (arr_size_class < device_page_size) {
                return driver.makeDmaAllocator<SegregatedPool<std::array{ device_page_size, arr_size_class }>>(std::array{ 2uz, 2uz }); // 2 for wr/rd arrays, 2 for prp lists
            } else if constexpr (arr_size_class == device_page_size) {
                return driver.makeDmaAllocator<SegregatedPool<std::array{ device_page_size }>>(std::array{ 4uz });
            } else {
                return driver.makeDmaAllocator<SegregatedPool<std::array{ arr_size_class, device_page_size }>>(std::array{ 2uz, 2uz });
            }
        }() };
        EXPECT_LE(arr_size_bytes, dma_allocator.policy.largest_size_class);
        // assume lba is 512. recompile if this is wrong i guess. or overestimate at compile time

        dma::ScopedBuffer wr_buf{ arr_size_bytes, dma_allocator };
        EXPECT_GT(wr_buf.raw.getSize(), 0);
        dma::ScopedBuffer rd_buf{ arr_size_bytes, dma_allocator };
        EXPECT_GT(rd_buf.raw.getSize(), 0);

        uint32_t* wr_arr{ reinterpret_cast<uint32_t*>(wr_buf.raw.getVaddr()) };
        auto wr_arr_indices{ std::views::iota(uint32_t{ 0 }, arr_size_elements) };
        static constexpr uint32_t arbitrary_offset{ 100 };
        std::for_each(std::execution::par_unseq, wr_arr_indices.begin(), wr_arr_indices.end(), [=](uint32_t i) {
            uint32_t block_idx{ i / elements_per_block };
            wr_arr[i] = block_idx + arbitrary_offset; // fill whole block with block idx + offset
        });

        uint32_t* rd_arr{ reinterpret_cast<uint32_t*>(rd_buf.raw.getVaddr()) };
        std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

        // create prp lists for both buffers. put them in the prp2 fields. doing it like this because why not
        auto page_indices{ std::views::iota(uint32_t{ 1 }, num_device_pages) }; // clang-format off
        auto fill_prp_list{
            [page_indices](auto& prp_list, Iova base) {
                std::for_each(std::execution::par_unseq, page_indices.begin(), page_indices.end(), [&prp_list, base](uint32_t page_idx) {
                    prp_list[page_idx - 1] = base + page_idx * device_page_size;
                });
            } // clang-format on
        };
        { //
            dma::ScopedBuffer wr_prp_list_buf{ device_page_size, dma_allocator };
            EXPECT_GT(wr_prp_list_buf.raw.getSize(), 0);
            std::array<Iova, num_device_pages - 1>* wr_prp_list{ new (wr_prp_list_buf.raw.getVaddr()) std::array<Iova, num_device_pages - 1>{ } };
            Iova wr_prp1{ wr_buf.raw.getIova() };
            Iova wr_prp2{ (num_device_pages == 2) ? (wr_buf.raw.getIova() + device_page_size) : wr_prp_list_buf.raw.getIova() };
            fill_prp_list(*wr_prp_list, wr_prp1);
            //
            dma::ScopedBuffer rd_prp_list_buf{ device_page_size, dma_allocator };
            EXPECT_GT(rd_prp_list_buf.raw.getSize(), 0);
            std::array<Iova, num_device_pages - 1>* rd_prp_list{ new (rd_prp_list_buf.raw.getVaddr()) std::array<Iova, num_device_pages - 1>{ } };
            Iova rd_prp1{ rd_buf.raw.getIova() };
            Iova rd_prp2{ (num_device_pages == 2) ? (rd_buf.raw.getIova() + device_page_size) : rd_prp_list_buf.raw.getIova() };
            fill_prp_list(*rd_prp_list, rd_prp1);
            // if 2 blocks, use prp2 for the address of block 2. these buffers are always page-aligned. prp list dma buffers are wasted

            // send write request
            auto wr_cqe_req_expected{ sq->submitIoCmdSync({ IoSqe::Opcode::Write, Sqe::Psdt::Prp, false, false, 1, 0, wr_prp1, wr_prp2,
                                                            1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                            0, // slba upper 32 bits
                                                            (num_blocks - 1) | 1u << 30, // nlb = num_blocks - 1, fua = 1, lr = 0
                                                            0, 0, 0 },
                                                          std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
            EXPECT_TRUE(wr_cqe_req_expected.has_value());
            const Cqe& wr_cqe{ *wr_cqe_req_expected };
            EXPECT_EQ(wr_cqe.getStatus().sc, Cqe::StatusCode::Success);

            // send read request
            auto rd_cqe_req_expected{ sq->submitIoCmdSync({ IoSqe::Opcode::Read, Sqe::Psdt::Prp, false, false, 1, 0, rd_prp1, rd_prp2,
                                                            1000, // slba lower 32 bits: "starting lba". arbitrary block number
                                                            0, // slba upper 32 bits
                                                            num_blocks - 1, // nlb = num_blocks - 1, fua = 0, lr = 0
                                                            0, 0, 0 },
                                                          std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
            EXPECT_TRUE(rd_cqe_req_expected.has_value());
            const Cqe& rd_cqe{ *rd_cqe_req_expected };
            EXPECT_EQ(rd_cqe.getStatus().sc, Cqe::StatusCode::Success);
            EXPECT_EQ(memcmp(wr_arr, rd_arr, arr_size_bytes), 0);
        }
        // // // NOW DO RUNTIME STUFF

        static constexpr Config config{ topology.config };
        Reactor<config> reactor{ driver, topology.cq_depth, topology.shared_sq_depth };

        static_assert(std::ranges::none_of(topology.thread_configs, [](const ThreadConfig& thread_config) {
            return (thread_config.completer_config.valid) && (thread_config.channel_config.completer == Agent::Reactor || thread_config.completer_config.unique_completer_idx == std::numeric_limits<size_t>::max());
        })); // condition 1: completer valid must imply having a client completer. condition 2: the tuple constructor needs this last index, so the index must be free

        static constexpr auto filter_completers_lambda{ [](const ThreadConfig& thread_config) {
            if (thread_config.completer_config.valid) {
                return thread_config.completer_config.unique_completer_idx;
            } else {
                return std::numeric_limits<size_t>::max();
            }
        } };
        auto unique_completers{ [&]<size_t... UniqueCompleterIdx>(std::index_sequence<UniqueCompleterIdx...>) {
            return std::tuple{
                [&] { // clang-format off
                    constexpr auto it{ std::ranges::find(
                        topology.thread_configs,
                        UniqueCompleterIdx,
                        filter_completers_lambda
                    ) };
                    static_assert(it != topology.thread_configs.end(), "No valid completer with this index!");
                    auto completer_optional{ reactor.template makeCompleter<it->channel_config>() };
                    EXPECT_TRUE(completer_optional.has_value());
                    return std::move(*completer_optional);
                }()... // clang-format on
            };
        }(std::make_index_sequence<topology.getNumCompleters()>{ }) };

        // reuse rd_arr from before & reset its values
        std::fill(std::execution::par_unseq, rd_arr, rd_arr + arr_size_elements, 0x05050505); // initialize read array with garbage to detect when something goes wrong

        std::atomic<size_t> num_ops_completed{ };

        // REACTOR THREAD. declare it first so it's destroyed last
        // don't need latches because cq reap only tries to call complete() on sqs in reaped cqes (it gets the sqid from the cqe). sq doesnt exist => cqe can't have been submitted => invalid access to that sq is not possible
        std::jthread reactor_thread{
            [&](std::stop_token stop_token) {
                reactor.run(stop_token);
            }
        };

        // CLIENT THREADS
        auto client_thread_lambda{
            [&]<size_t Tid>(std::stop_token stop_token) {
                const ThreadConfig& thread_config{ topology.thread_configs[Tid] };
                auto&& completer{ [&] -> decltype(auto) { // copy if using shared completers. reference if using private completers
                    // can't use conditionallyEval here because it doesn't conditionally compile => tuple get throws error
                    if constexpr (!thread_config.completer_config.valid) {
                        return Empty<>{ };
                    } else if constexpr (thread_config.channel_config.share_completer) {
                        return auto(std::get<thread_config.completer_config.unique_completer_idx>(unique_completers)); // cast away the reference
                    } else { // only one instance of this unique completer allowed
                        return std::get<thread_config.completer_config.unique_completer_idx>(unique_completers); // keep the reference (dont want to move because then the completer is inaccessible from unique_completers)
                    }
                }() };

                static constexpr SubmitterConfig submitter_config{ thread_config.submitter_config };
                std::optional<Submitter<thread_config.channel_config, topology.config>> submitter{ }; // keep it in scope throughout the lambda
                if constexpr (submitter_config.valid) {
                    // only need to condition on the completer because makeSubmitter's overloads handle the submitter side automatically
                    if constexpr (thread_config.channel_config.completer == Agent::Client) {
                        submitter = reactor.template makeSubmitter<thread_config.channel_config>(
                            submitter_config.sq_depth,
                            std::get<submitter_config.unique_completer_idx>(unique_completers)
                        );
                    } else {
                        submitter = reactor.template makeSubmitter<thread_config.channel_config>(
                            submitter_config.sq_depth
                        );
                    }

                    auto this_threads_workload{ workload_with_block_idx | std::views::filter([](OpWithBlockIdx op) { return op.tid == Tid; }) };
                    ConditionalVar<std::vector<Submission>, batch_submit> batched_submissions{ };
                    if constexpr (batch_submit) batched_submissions.reserve(std::ranges::distance(this_threads_workload));
                    for (OpWithBlockIdx op : this_threads_workload) {
                        Iova prp1{ rd_buf.raw.getIova() + op.block_idx * lba };
                        Iova prp2{ (prp1 / device_page_size + 1) * device_page_size }; // start of next page. if the buffer doesn't cross page boundaries, prp2 is ignored, so value doesnt matter
                        IoSqe cmd{
                            IoSqe::Opcode::Read,
                            Sqe::Psdt::Prp,
                            false,
                            false,
                            1,
                            0,
                            prp1,
                            prp2, // size_blocks always fits in 2 pages. asserted earlier. if payload is only 1 page, this field is ignored
                            1000 + op.block_idx, // slba lower 32 bits: "starting lba". arbitrary block number + block offset
                            0, // slba upper 32 bits
                            static_cast<uint32_t>(op.size_blocks - 1), // nlb = op.size_blocks - 1, fua = 0, lr = 0
                            0, 0, 0
                        };
                        static constexpr auto callback_lambda{
                            [](std::atomic<size_t>* num_ops_completed, const Request&) noexcept {
                                std::this_thread::sleep_for(std::chrono::milliseconds(5)); // wait a bit just to help the rings fill up
                                num_ops_completed->fetch_add(1, std::memory_order_release);
                            }
                        };
                        Callback callback{ Callback::make<callback_lambda, std::atomic<size_t>>(&num_ops_completed) };

                        if constexpr (batch_submit) {
                            batched_submissions.emplace_back(cmd, callback);
                        } else {
                            while (!submitter->submit(cmd, callback)) {
                                std::this_thread::yield();
                            } // retry until successful
                        }
                    }

                    if constexpr (batch_submit) {
                        std::span<const Submission> remaining{ batched_submissions };
                        while (!remaining.empty()) {
                            remaining = remaining.subspan(submitter->submit(remaining)); // remove successfully submitted submissions
                        }
                    }
                }

                static constexpr bool is_completer{ !std::is_empty_v<std::remove_cvref_t<decltype(completer)>> };
                while (!stop_token.stop_requested()) {
                    if constexpr (is_completer) {
                        completer.poll();
                    } else {
                        std::this_thread::yield(); // to keep the submitter in scope
                    }
                }
            }
        };

        // can't loop because get() needs compile-time template and different completer types are involved
        // put the threads in a variable to keep them in scope
        auto client_threads{ [&]<size_t... Tids>(std::index_sequence<Tids...>) {
            return std::array<std::jthread, sizeof...(Tids)>{
                std::jthread{ [&](std::stop_token stop_token) {
                    client_thread_lambda.template operator()<Tids>(stop_token);
                } }...
            };
        }(std::make_index_sequence<topology.num_threads>{ }) };

        bool status{ false };
        auto deadline{ std::chrono::steady_clock::now() + std::chrono::seconds(200000000000000) }; // 2s timeout should be enough?
        while (std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (num_ops_completed.load(std::memory_order_acquire) == workload_with_block_idx.size()) {
                return (memcmp(wr_arr, rd_arr, arr_size_bytes) == 0);
                // jthreads auto join here. presumably finished their work already
            }
        }

        return false;
    }

    template <bool batch_submit>
    static void testClientReactor() {
        static constexpr size_t num_threads{ 8 };
        static constexpr Topology<num_threads> topology{ // clang-format off
            .config = {
                .client_submitters = true,
                .reactor_submitters = false,
                .client_completers = false,
                .max_num_client_submitters = 8,
                .max_num_client_completers = 0,
                .submission_ring_capacity = 16, // slightly too small. test retrying
                .submission_ring_mpsc = true
            },
            .cq_depth = 8,
            .shared_sq_depth = 8,
            .thread_configs = [] {
                std::array<ThreadConfig, num_threads> result{};
                result.fill(
                    ThreadConfig{
                        .channel_config = {
                            .submitter = Agent::Client,
                            .completer = Agent::Reactor,
                            .completer_ring_capacity = 7,
                            .share_completer = false
                        },
                        .submitter_config = {
                            .sq_depth = 8,
                            .valid = true
                        },
                        .completer_config = {
                            .valid = false
                        }
                    }
                );
                return result;
            }()
        }; // clang_format on

        static constexpr std::array workload{
            Op{ 0, 6 },
            Op{ 1, 5 },
            Op{ 2, 4 },
            Op{ 3, 3 },
            Op{ 4, 2 },
            Op{ 5, 1 },
            Op{ 6, 5 },
            Op{ 7, 9 },
            Op{ 7, 8 },
            Op{ 6, 7 },
            Op{ 5, 6 },
            Op{ 4, 5 },
            Op{ 3, 4 },
            Op{ 2, 3 },
            Op{ 1, 2 },
            Op{ 0, 1 }
        };

        run<topology, workload, batch_submit>();
    }

    // TODO: define these out of line
    // try sharing the completer
    template <bool batch_submit>
    static void testReactorReactor() {
        static constexpr size_t num_threads{ 8 };
        static constexpr Topology<num_threads> topology{ // clang-format off
            .config = {
                .client_submitters = false,
                .reactor_submitters = true,
                .client_completers = false,
                .max_num_client_submitters = 8,
                .max_num_client_completers = 0,
                .submission_ring_capacity = 4 ,// very small. test retrying
                .submission_ring_mpsc = true
            },
            .cq_depth = 4, // very small. test retrying
            .shared_sq_depth = 4, // very small. test retrying
            .thread_configs = [] {
                std::array<ThreadConfig, num_threads> result{};
                result.fill(
                    ThreadConfig{
                        .channel_config = {
                            .submitter = Agent::Reactor,
                            .completer = Agent::Reactor,
                        },
                        .submitter_config = {
                            .valid = true
                        },
                        .completer_config = {
                            .valid = false
                        }
                    }
                );
                return result;
            }()
        }; // clang_format on

        static constexpr std::array workload{
            Op{ 0, 5 },
            Op{ 1, 3 },
            Op{ 2, 9 },
            Op{ 3, 5 },
            Op{ 4, 3 },
            Op{ 5, 9 },
            Op{ 6, 5 },
            Op{ 6, 3 },
            Op{ 5, 9 },
            Op{ 4, 5 },
            Op{ 3, 3 },
            Op{ 2, 9 },
            Op{ 1, 5 },
            Op{ 0, 3 },
            Op{ 0, 9 },
            Op{ 7, 5 },
            Op{ 7, 3 },
            Op{ 7, 9 },
            Op{ 7, 5 },
            Op{ 7, 3 }
        };

        run<topology, workload>();
    }
};

// btw, this tests the scenario where the same thread is the submitter and completer
TEST_F(RuntimeTest, Basic) {
    static constexpr size_t num_threads{ 1 };
    static constexpr Topology<num_threads> topology{ // clang-format off
        .config = {
            .client_submitters = true,
            .reactor_submitters = false,
            .client_completers = true,
            .max_num_client_submitters = 1,
            .max_num_client_completers = 1,
            .submission_ring_capacity = 8
,           .submission_ring_mpsc = true
        },
        .cq_depth = 8,
        .shared_sq_depth = 8,
        .thread_configs{
            ThreadConfig{
                .channel_config = {
                    .submitter = Agent::Client,
                    .completer = Agent::Client,
                    .completer_ring_capacity = 8,
                    .share_completer = false
                },
                .submitter_config = {
                    .unique_completer_idx = 0,
                    .sq_depth = 8,
                    .valid = true
                },
                .completer_config = {
                    .unique_completer_idx = 0,
                    .valid = true
                }
            }
        }
    }; // clang_format on

    static constexpr std::array workload{
        Op{ 0, 1 },
        Op{ 0, 2 },
        Op{ 0, 2 },
        Op{ 0, 1 }
    };

    run<topology, workload>();
}

TEST_F(RuntimeTest, ClientClient) {
    static constexpr size_t num_threads{ 8 };
    static constexpr Topology<num_threads> topology{ // clang-format off
        .config = {
            .client_submitters = true,
            .reactor_submitters = false,
            .client_completers = true,
            .max_num_client_submitters = 4,
            .max_num_client_completers = 4,
            .submission_ring_capacity = 16, // slightly too small. test retrying
            .submission_ring_mpsc = true
        },
        .cq_depth = 16,
        .shared_sq_depth = 16,
        .thread_configs = []<size_t... Idx>(std::index_sequence<Idx...>) {
            return std::array{
                ThreadConfig{
                    .channel_config = {
                        .submitter = Agent::Client,
                        .completer = Agent::Client,
                        .completer_ring_capacity = 8,
                        .share_completer = false
                    },
                    .submitter_config = {
                        .unique_completer_idx = Idx % 4,
                        .sq_depth = 8,
                        .valid = (Idx < 4)
                    },
                    .completer_config = {
                        .unique_completer_idx = Idx % 4,
                        .valid = (Idx >= 4)
                    }
                }...
            };
        }(std::make_index_sequence<8>{})
    }; // clang_format on

    static constexpr std::array workload{
        Op{ 0, 1 },
        Op{ 1, 2 },
        Op{ 2, 3 },
        Op{ 3, 4 },
        Op{ 0, 5 },
        Op{ 1, 6 },
        Op{ 2, 7 },
        Op{ 3, 8 },
        Op{ 3, 9 },
        Op{ 2, 9 },
        Op{ 1, 8 },
        Op{ 0, 7 },
        Op{ 3, 6 },
        Op{ 2, 5 },
        Op{ 1, 4 },
        Op{ 0, 3 }
    };

    run<topology, workload>();
}

// try sharing the completer
TEST_F(RuntimeTest, ReactorClient) {
    static constexpr size_t num_threads{ 8 };
    static constexpr Topology<num_threads> topology{ // clang-format off
        .config = {
            .client_submitters = false,
            .reactor_submitters = true,
            .client_completers = true,
            .max_num_client_submitters = 7,
            .max_num_client_completers = 1,
            .submission_ring_capacity = 4 ,// very small. test retrying
            .submission_ring_mpsc = true
        },
        .cq_depth = 16,
        .shared_sq_depth = 4, // very small. test retrying
        .thread_configs = []<size_t... Idx>(std::index_sequence<Idx...>) {
            return std::array{
                ThreadConfig{
                    .channel_config = {
                        .submitter = Agent::Reactor,
                        .completer = Agent::Client,
                        .completer_ring_capacity = 32,
                        .share_completer = true
                    },
                    .submitter_config = {
                        .unique_completer_idx = 0,
                        .sq_depth = 8,
                        .valid = (Idx < 7)
                    },
                    .completer_config = {
                        .unique_completer_idx = 0,
                        .valid = (Idx == 7)
                    }
                }...
            };
        }(std::make_index_sequence<8>{})
    }; // clang_format on

    static constexpr std::array workload{
        Op{ 0, 2 },
        Op{ 1, 6 },
        Op{ 2, 2 },
        Op{ 3, 6 },
        Op{ 4, 2 },
        Op{ 5, 6 },
        Op{ 6, 2 },
        Op{ 6, 6 },
        Op{ 5, 2 },
        Op{ 4, 6 },
        Op{ 3, 2 },
        Op{ 2, 6 },
        Op{ 1, 2 },
        Op{ 0, 6 },
        Op{ 0, 2 },
        Op{ 1, 6 },
        Op{ 2, 2 },
        Op{ 3, 6 },
        Op{ 4, 2 },
        Op{ 5, 6 }
    };

    run<topology, workload>();
}

TEST_F(RuntimeTest, ClientReactor) {
    testClientReactor<false>();
}

TEST_F(RuntimeTest, ReactorReactor) {
    testReactorReactor<false>();
}

TEST_F(RuntimeTest, ClientReactorBatched) {
    testClientReactor<true>();
}


TEST_F(RuntimeTest, ReactorReactorBatched) {
    testReactorReactor<true>();
}

using RuntimeDeathTest = RuntimeTest;
TEST_F(RuntimeDeathTest, CompleterQueueFull) {
    static constexpr size_t num_threads{ 2 };
    static constexpr Topology<num_threads> topology{ // clang-format off
        .config = {
            .client_submitters = true,
            .reactor_submitters = false,
            .client_completers = true,
            .max_num_client_submitters = 1,
            .max_num_client_completers = 1,
            .submission_ring_capacity = 8
,           .submission_ring_mpsc = true
        },
        .cq_depth = 8,
        .shared_sq_depth = 8,
        .thread_configs{
            ThreadConfig{
                .channel_config = {
                    .submitter = Agent::Client,
                    .completer = Agent::Client,
                    .completer_ring_capacity = 4,
                    .share_completer = false
                },
                .submitter_config = {
                    .unique_completer_idx = 0,
                    .sq_depth = 8,
                    .valid = true
                },
                .completer_config = {
                    .unique_completer_idx = 0,
                    .valid = false
                }
            },
            ThreadConfig{
                .channel_config = {
                    .submitter = Agent::Client,
                    .completer = Agent::Client,
                    .completer_ring_capacity = 4,
                    .share_completer = false
                },
                .submitter_config = {
                    .unique_completer_idx = 0,
                    .sq_depth = 8,
                    .valid = false
                },
                .completer_config = {
                    .unique_completer_idx = 0,
                    .valid = true
                }
            }
        }
    }; // clang_format on

    static constexpr std::array workload{
        Op{ 0, 6 },
        Op{ 0, 5 },
        Op{ 0, 4 },
        Op{ 0, 3 },
        Op{ 0, 2 },
        Op{ 0, 1 },
        Op{ 0, 8 },
        Op{ 0, 9 }
    };

    EXPECT_DEATH(
        (run<topology, workload>()),
        "Error! Condition failed at"
    );
}

} // namespace nvme_driver::testing::full_system