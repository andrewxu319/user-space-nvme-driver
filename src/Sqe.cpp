#include "Sqe.h"

namespace nvme_driver
{

// uint16_t Sqe::getCid() const {
//     return sqe_.cid;
// }

void Sqe::setCid(uint16_t cid) {
    sqe_.cid = cid;
}

uint32_t Sqe::getNsid() const {
    return sqe_.nsid;
}

void Sqe::setNsid(uint32_t nsid) {
    sqe_.nsid = nsid;
}

Sqe::Prps Sqe::getDptrPrp() const {
    return { sqe_.dptr.prp1, sqe_.dptr.prp2 };
}

void Sqe::setDptrPrp(Iova prp1, Iova prp2) {
    sqe_.dptr.prp1 = prp1;
    sqe_.dptr.prp2 = prp2;
}

}