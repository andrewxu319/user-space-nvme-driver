#pragma once

#include "driver/Sqe.h"

namespace nvme_driver
{

class IoSqe : public Sqe {
public:
    enum class Opcode : uint8_t;

    IoSqe() = default;
    IoSqe(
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
    );
    IoSqe(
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
    );
    Opcode getOpcode() const;
    void setOpcode(Opcode opcode);
    Fuse getFuse() const;
    void setFuse(bool compare, bool write);
    Psdt getPsdt() const;
    void setPsdt(Psdt psdt);
    uint64_t getMptr() const;
    void setMptr(uint64_t mptr);
    SglDescr getDptrSgl() const;
    void setDptrSgl(Iova addr, uint32_t len, uint8_t type);
};

/**
 * MODIFIED FROM https://github.com/linux-nvme/libnvme/blob/master/src/nvme/types.h
 * @Flush:		Flush
 * @Write:		Write
 * @Read:		Read
 * @WriteUncor:	Write Uncorrectable
 * @Compare:		Compare
 * @WriteZeroes:	write Zeros
 * @Dsm:		Dataset Management
 * @Verify:		Verify
 * @ResvRegister:	Reservation Register
 * @ResvReport:	Reservation Report
 * @ResvAcquire:	Reservation Acquire
 * @IoMgmtRecv:	I/O Management Receive
 * @ResvRelease:	Reservation Release
 * @Cancel:		Cancel
 * @Copy:		Copy
 * @IoMgmtSend:	I/O Management Send
 * @ZnsCmdMgmtSend:	Zone Management Send
 * @ZnsCmdMgmtRecv:	Zone Management Receive
 * @ZnsCmdAppend:	Zone Append
 * @Fabric:		Fabric Commands
 */
enum class IoSqe::Opcode : uint8_t {
    Flush         = 0x00,
    Write         = 0x01,
    Read          = 0x02,
    WriteUncor    = 0x04,
    Compare       = 0x05,
    WriteZeroes   = 0x08,
    Dsm           = 0x09,
    Verify        = 0x0c,
    ResvRegister  = 0x0d,
    ResvReport    = 0x0e,
    ResvAcquire   = 0x11,
    IoMgmtRecv    = 0x12,
    ResvRelease   = 0x15,
    Cancel        = 0x18,
    Copy          = 0x19,
    IoMgmtSend    = 0x1d,
    ZonedMgmtSend = 0x79,
    ZonedMgmtRecv = 0x7a,
    ZonedAppend   = 0x7d,
    Fabric        = 0x7f,
};

}