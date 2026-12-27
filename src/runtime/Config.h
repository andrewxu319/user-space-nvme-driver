#pragma once

#include "driver/dma/Allocator.h"

#include <array>

namespace nvme_driver::runtime
{

template <RangeAllocationPolicy PolicyT>
struct Config {
    using Policy = PolicyT;
    std::array<size_t, PolicyT::num_size_classes> cache_capacities;

    /***
    the following configures which capabilities are enabled, but not how many threads use each
    ***/
    // how the client submits sqes
    bool ring_submission;
    bool direct_submission;

    // who runs the callback functions
    bool reactor_callback;
    bool client_callback;
    bool worker_callback; // a separate callback thread
};

}
