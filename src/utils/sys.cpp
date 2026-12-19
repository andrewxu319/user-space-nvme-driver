#include "sys.h"

#include <unistd.h>

namespace nvme_driver::sys
{

// no error handling
size_t getPageSize() {
    static const size_t page_size{ static_cast<size_t>(sysconf(_SC_PAGE_SIZE)) };
    return page_size;
}
    
}