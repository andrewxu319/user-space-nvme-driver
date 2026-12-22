#pragma once

#include <cstddef>

namespace nvme_driver::sys
{

size_t getHostPageSize();
size_t getHostHugePageSize();

}