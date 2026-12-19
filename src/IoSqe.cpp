#include "IoSqe.h"

namespace nvme_driver
{

IoSqe::IoSqe(
    Opcode opcode,
    Psdt psdt,
    bool fuse_compare,
    bool fuse_write,
    uint32_t nsid,
    uint64_t mptr,
    Iova dptr_prp1,
    Iova dptr_prp2,
    uint64_t dword_10,
    uint64_t dword_11,
    uint64_t dword_12,
    uint64_t dword_13,
    uint64_t dword_14,
    uint64_t dword_15
) {
    assert(nsid > 0);

    setOpcode(opcode);
    setPsdt(psdt);
    setFuse(fuse_compare, fuse_write);
    setNsid(nsid);
    setMptr(mptr);
    setDptrPrp(dptr_prp1, dptr_prp2);
    setDword<10>(dword_10);
    setDword<11>(dword_11);
    setDword<12>(dword_12);
    setDword<13>(dword_13);
    setDword<14>(dword_14);
    setDword<15>(dword_15);
}

IoSqe::IoSqe(
    Opcode opcode,
    Psdt psdt,
    bool fuse_compare,
    bool fuse_write,
    uint32_t nsid,
    uint64_t mptr,
    Iova dptr_addr,
    uint32_t dptr_len,
    uint8_t dptr_type,
    uint64_t dword_10,
    uint64_t dword_11,
    uint64_t dword_12,
    uint64_t dword_13,
    uint64_t dword_14,
    uint64_t dword_15
) {
    setOpcode(opcode);
    setPsdt(psdt);
    setFuse(fuse_compare, fuse_write);
    setNsid(nsid);
    setMptr(mptr);
    setDptrSgl(dptr_addr, dptr_len, dptr_type);
    setDword<10>(dword_10);
    setDword<11>(dword_11);
    setDword<12>(dword_12);
    setDword<13>(dword_13);
    setDword<14>(dword_14);
    setDword<15>(dword_15);
}

IoSqe::Opcode IoSqe::getOpcode() const {
    return static_cast<Opcode>(sqe_.opcode);
}

void IoSqe::setOpcode(Opcode opcode) {
    sqe_.opcode = static_cast<uint8_t>(opcode);
}

Sqe::Fuse IoSqe::getFuse() const {
    return { ((sqe_.flags & 0b01) != 0), ((sqe_.flags & 0b10) != 0) };
}

void IoSqe::setFuse(bool compare, bool write) {
    sqe_.flags &= 0b1111'1100;
    sqe_.flags |= compare;
    sqe_.flags |= (write << 1);
}

Sqe::Psdt IoSqe::getPsdt() const {
    return static_cast<Psdt>((sqe_.flags >> 6) & 0b0000'0011);
}

void IoSqe::setPsdt(Psdt psdt) {
    sqe_.flags &= 0b0011'1111;
    sqe_.flags |= (static_cast<uint8_t>(psdt) << 6);
}

uint64_t IoSqe::getMptr() const {
    return sqe_.mptr;
}

void IoSqe::setMptr(uint64_t mptr) {
    sqe_.mptr = mptr;
}

Sqe::SglDescr IoSqe::getDptrSgl() const {
    return { sqe_.dptr.sgl.addr, sqe_.dptr.sgl.len, sqe_.dptr.sgl.type };
}

void IoSqe::setDptrSgl(Iova addr, uint32_t len, uint8_t type) {
    sqe_.dptr.sgl.addr = addr;
    sqe_.dptr.sgl.len = len;
    sqe_.dptr.sgl.type = type;
}

}