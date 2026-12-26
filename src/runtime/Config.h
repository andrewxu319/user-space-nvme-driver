#pragma once

#include "driver/dma/Allocator.h"

#include <array>

namespace nvme_driver::runtime
{

template <RangeAllocationPolicy PolicyT>
struct Config {
    using Policy = PolicyT;
    std::array<size_t, PolicyT::num_size_classes> cache_capacities;

    size_t num_sq_channels;
    size_t num_ring_channels;
};

}
