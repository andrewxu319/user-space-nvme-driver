#include "full_system_tests.hpp"

#include "driver/NvmeDriver.h"
#include "driver/dma/Allocator.h"
#include "memory_allocators/SegregatedPool.h"
#include "runtime/Reactor.h"

#include <thread>
#include <utility>

using namespace nvme_driver::runtime;

namespace nvme_driver::testing::full_system
{

// sketching out desired interface for reactors & dma
bool testReactorsAndDma(const std::string& bdf) {
    NvmeDriver driver{ bdf };

    auto dma_allocator{ driver.makeDmaAllocator<SegregatedPool<512>>(16) };

    Reactor::Config reactor_config{ };
    Reactor reactor{ driver, reactor_config }; // set up sqs & cq in here

    // make these two inherit from a common base?
    SqChannel sq_channel{ reactor.makeSqChannel() }; // give the worker its own sq
    RingChannel ring_channel{ reactor.makeRingChannel() }; // give the worker a channel into the reactor's ring buffer
    reactor.start();

    std::jthread workerf_0{
        [channel = std::move(sq_channel)] {
            DmaCache dma_cache{ dma_allocator.makeCache() };
            channel.submit(/* ... */);
            channel.poll(/* ... */);
        }
    };

    std::jthread worker_1{
        [channel = std::move(ring_channel)] {
            DmaCache dma_cache{ dma_allocator.makeCache() };
            channel.submit(/* ... */);
            channel.poll(/* ... */);
        }
    };

}

}