// reactor = i/o thread. owns one or more queue groups

#include "driver/dma/Allocator.h"
#include "memory_allocators/SegregatedObjectPool.h"

namespace nvme_driver::runtime
{

class Reactor {
    dma::Allocator<SegregatedObjectPool<16, 8, 4>> dma_allocator_;
};

}
