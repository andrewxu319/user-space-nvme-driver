#include "sys.h"

#include <unistd.h>

namespace nvme_driver::sys
{

// returns bytes
// no error handling
size_t getHostPageSize() {
    static const size_t page_size{ static_cast<size_t>(sysconf(_SC_PAGE_SIZE)) };
    return page_size;
}

// THIS IS A PLACEHOLDER. FILL IN LATER. TODO
// returns bytes
// no error handling
size_t getHostHugePageSize() {
    static const size_t huge_page_size{ 1 << 21 }; // 2 MiB
    return huge_page_size;
}

}