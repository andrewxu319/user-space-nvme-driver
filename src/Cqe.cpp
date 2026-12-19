#include "Cqe.h"

#include <bit>

namespace nvme_driver
{

Cqe::Status Cqe::getStatus() const {
    return std::bit_cast<Status>(cqe_.sfp);
}

}