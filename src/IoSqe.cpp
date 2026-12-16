#include "IoSqe.h"

namespace nvme_driver
{

IoSqe::Opcode IoSqe::getOpcode() const {
    return static_cast<Opcode>(sqe_.opcode);
}

void IoSqe::setOpcode(Opcode opcode) {
    sqe_.opcode = static_cast<uint8_t>(opcode);
}

Fuse IoSqe::getFuse() const {
    return { ((sqe_.flags & 0b01) != 0), ((sqe_.flags & 0b10) != 0) };
}

void IoSqe::setFuse(bool compare, bool write) {
    sqe_.flags &= 0b1111'1100;
    sqe_.flags |= compare;
    sqe_.flags |= (write << 1);
}

uint32_t IoSqe::getNsid() const {
    return sqe_.nsid;
}

void IoSqe::setNsid(uint32_t nsid) {
    sqe_.nsid = nsid;
}

uint64_t IoSqe::getMptr() const {
    return sqe_.mptr;
}

void IoSqe::setMptr(uint64_t mptr) {
    sqe_.mptr = mptr;
}

SglDescr IoSqe::getDptrSgl() const {
    return { sqe_.dptr.sgl.addr, sqe_.dptr.sgl.len, sqe_.dptr.sgl.type };
}

void IoSqe::setDptrSgl(Iova addr, uint32_t len, uint8_t type) {
    sqe_.dptr.sgl.addr = addr;
    sqe_.dptr.sgl.len = len;
    sqe_.dptr.sgl.type = type;
}

}