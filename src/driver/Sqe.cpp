#include "Sqe.h"

namespace nvme_driver
{

// uint16_t Sqe::getCid() const {
//     return raw.cid;
// }

void Sqe::setCid(uint16_t cid) {
    raw.cid = cid;
}

uint32_t Sqe::getNsid() const {
    return raw.nsid;
}

void Sqe::setNsid(uint32_t nsid) {
    raw.nsid = nsid;
}

Sqe::Prps Sqe::getDptrPrp() const {
    return { raw.dptr.prp1, raw.dptr.prp2 };
}

void Sqe::setDptrPrp(Iova prp1, Iova prp2) {
    raw.dptr.prp1 = prp1;
    raw.dptr.prp2 = prp2;
}

}