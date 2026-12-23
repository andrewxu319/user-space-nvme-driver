// reactor = i/o thread. owns one or more queue groups

#include "driver/dma/Allocator.h"
#include "memory_allocators/SegregatedPool.h"

namespace nvme_driver::runtime
{

class Reactor {
public:
    void run(); // continuously poll
};

}
