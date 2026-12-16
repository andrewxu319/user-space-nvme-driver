#include "Sqe.h"

namespace nvme_driver
{

uint16_t Sqe::getCid() const {
    return sqe_.cid;
}

void Sqe::setCid(uint16_t cid) {
    sqe_.cid = cid;
}

uint32_t Sqe::getNsid() const {
    return sqe_.nsid;
}

void Sqe::setNsid(uint16_t nsid) {
    sqe_.nsid = nsid;
}

Prps Sqe::getDptrPrp() const {
    return { sqe_.dptr.prp1, sqe_.dptr.prp2 };
}

void Sqe::setDptrPrp(Iova prp1, Iova prp2) {
    sqe_.dptr.prp1 = prp1;
    sqe_.dptr.prp2 = prp2;
}

template <size_t DwordIdx> requires (isValidDwordIdx(DwordIdx))
uint32_t Sqe::getDword() const {
    // must use std::byte* instead of uint32_t bc of strict aliasing rule. std::byte is always allowed
    // use memcpy instead of dereferencing to read out 4 bytes instead of 1
    uint32_t result;
    memcpy(&result, reinterpret_cast<const std::byte*>(&sqe_) + DwordIdx * sizeof(uint32_t), sizeof(uint32_t);
    return result;
}

template <size_t DwordIdx> requires (isValidDwordIdx(DwordIdx))
void Sqe::setDword(uint32_t dword) {
    memcpy(reinterpret_cast<const std::byte*>(&sqe_) + DwordIdx * sizeof(uint32_t), sizeof(uint32_t), &dword, sizeof(uint32_t))
}

}