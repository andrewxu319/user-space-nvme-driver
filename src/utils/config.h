#pragma once

#include "memory_allocators/SegregatedPool.h"

#include <cstddef>
#include <tuple>

namespace nvme_driver::config
{

inline constexpr size_t max_num_queues{ 64 }; // of each type

}