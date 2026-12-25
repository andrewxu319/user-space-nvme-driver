#include "dma_tests.h"

#include "driver/NvmeDriver.h"
#include "driver/dma/Allocator.h"
#include "driver/dma/Cache.h"
#include "utils/logging.h"

#include <ranges>
#include <thread>
#include <utility>

using namespace nvme_driver::dma;

namespace nvme_driver::testing::dma
{

struct Op {
    enum class Opcode {
        Allocate,
        Deallocate
    };

    static constexpr size_t invalid{ 0 }; // random value for dealloc_slot. definitely not the safest thing to do, but i dont want to overcomplicate it

    Opcode opcode;
    uint32_t size;
    uint8_t size_class_idx;
    size_t dealloc_slot; // slot to deallocate from
    bool use_templated_functions;
    size_t allocator_free_exp; // expected # of free chunks in allocator
    size_t cache_free_exp; // expected # of free chunks in allocator
};

template <Op op>
bool testOp(auto& allocator, auto& cache, std::optional<Buffer>& alloc_slot, std::optional<Buffer>& dealloc_slot) {
    if (op.opcode == Op::Opcode::Allocate) {
        if constexpr (op.use_templated_functions) {
            alloc_slot = std::move(cache.template allocate<op.size>());
        } else {
            alloc_slot = std::move(cache.allocate(op.size));
        }

        // iova and vaddr must be chunk aligned
        logging::checkCondition(alloc_slot->getIova() % alloc_slot->getSize() == 0);
        logging::checkCondition(reinterpret_cast<std::uintptr_t>(alloc_slot->getVaddr()) % alloc_slot->getSize() == 0);
    } else {
        if constexpr (op.use_templated_functions) {
            cache.template deallocate<op.size>(std::move(*dealloc_slot));
        } else {
            cache.deallocate(std::move(*dealloc_slot));
        }
    }

    size_t allocator_free_actual{ allocator.policy.getNumFree(op.size_class_idx) };
    size_t cache_free_actual{ cache.getNumFree(op.size_class_idx) };

    logging::debugLog("DMA op: allocator free actual {} (expected {}), cache free actual {} (expected {}).", allocator_free_actual, op.allocator_free_exp, cache_free_actual, op.cache_free_exp);

    return (allocator_free_actual == op.allocator_free_exp) && (cache_free_actual == op.cache_free_exp);
}

template <std::array ops>
bool testOps(auto& allocator, auto& cache) {
    std::array<std::optional<Buffer>, ops.size()> buffers_in_use{ };

    // compiler deduces <size_t... idx> from the runtime arguments, which in turn come from std::make_index_sequence
    // common pattern---use immediately invoked lambda expression to initialize an object as a function of template parameters
    // loop doesnt work because ops[idx] is used as a template argument
    std::array<bool, ops.size()> results{ [&]<size_t... idx>(std::index_sequence<idx...>) {
        return std::array<bool, ops.size()>{
            testOp<ops[idx]>(allocator, cache, buffers_in_use[idx], buffers_in_use[ops[idx].dealloc_slot])...
        };
    }(std::make_index_sequence<ops.size()>{ }) };
    for (size_t i{ }; i < results.size(); i++) {
        logging::checkCondition(results[i] == true); // for easy inspection of the index
        if (!results[i]) {
            return false;
        }
    }
    return true;
}

// sketching out desired interface for reactors & dma
bool testCacheBasic(const std::string& bdf) {
    NvmeDriver driver{ bdf };

    constexpr uint8_t num_size_classes{ 2 };
    constexpr std::array<uint32_t, num_size_classes> size_classes{ 4096u, 512u };
    constexpr std::array<size_t, num_size_classes> allocator_capacities{ 16uz, 16uz };
    constexpr std::array<size_t, num_size_classes> cache_capacities{ 8uz, 8uz };
    using Policy = SegregatedPool<size_classes>;

    Allocator allocator{ driver.makeDmaAllocator<Policy>(allocator_capacities) };
    Cache<Policy, cache_capacities> cache{ allocator };

    static constexpr std::array ops{
        Op{ Op::Opcode::Allocate, 2000, 0, Op::invalid, false, 12, 3 },
        Op{ Op::Opcode::Allocate, 20, 1, Op::invalid, true, 12, 3 },
        Op{ Op::Opcode::Deallocate, 2000, 0, 0, true, 12, 4 },
        Op{ Op::Opcode::Deallocate, 20, 1, 1, false, 12, 4 }
    };

    return testOps<ops>(allocator, cache);
}

}