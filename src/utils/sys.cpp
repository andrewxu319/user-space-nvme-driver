#include "sys.h"

#include <unistd.h>

namespace nvme_driver::sys
{

long get_page_size() {
    static const long page_size{ sysconf(_SC_PAGE_SIZE) };
    return page_size;
}
    
}