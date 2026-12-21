#pragma once

#include "driver/dma/Buffer.h"
#include "memory_allocators/AllocationPolicy.h"

namespace nvme_driver::dma
{

template <RangeAllocationPolicy Policy>
class Allocator {
public:
    Allocator(size_t capacity);

    Policy policy_;
};

template <RangeAllocationPolicy Policy>
Allocator<Policy>::Allocator(size_t capacity) {
    // allocate memory
}

}
