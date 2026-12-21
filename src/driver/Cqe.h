#pragma once

#include <vfn/nvme.h>

#include <type_traits>

namespace nvme_driver
{

class Cqe {
public:
    enum class StatusCode : uint16_t;
    struct Status {
        uint16_t phase : 1; // NOT ACTUALLY PART OF STATUS
        StatusCode sc : 11; // status code + status code type
        uint16_t reserved : 2; // DONT USE
        uint16_t more : 1;
        uint16_t dnt : 1; // do not retry
    };

    Status getStatus() const;

    nvme_cqe raw;
};

static_assert(sizeof(Cqe::Status) == sizeof(uint16_t));
static_assert(std::is_trivially_copyable_v<Cqe::Status>);

// modified from https://github.com/torvalds/linux/blob/master/include/linux/nvme.h, starting at line 2093
enum class Cqe::StatusCode : uint16_t {
    /*
     * Generic Command Status:
     */
    Success                   = 0x0,
    InvalidOpcode             = 0x1,
    InvalidField              = 0x2,
    CmdidConflict             = 0x3,
    DataXferError             = 0x4,
    PowerLoss                 = 0x5,
    Internal                  = 0x6,
    AbortReq                  = 0x7,
    AbortQueue                = 0x8,
    FusedFail                 = 0x9,
    FusedMissing              = 0xa,
    InvalidNs                 = 0xb,
    CmdSeqError               = 0xc,
    SglInvalidLast            = 0xd,
    SglInvalidCount           = 0xe,
    SglInvalidData            = 0xf,
    SglInvalidMetadata        = 0x10,
    SglInvalidType            = 0x11,
    CmbInvalidUse             = 0x12,
    PrpInvalidOffset          = 0x13,
    AtomicWuExceeded          = 0x14,
    OpDenied                  = 0x15,
    SglInvalidOffset          = 0x16,
    Reserved                  = 0x17,
    HostIdInconsist           = 0x18,
    KaTimeoutExpired          = 0x19,
    KaTimeoutInvalid          = 0x1A,
    AbortedPreemptAbort       = 0x1B,
    SanitizeFailed            = 0x1C,
    SanitizeInProgress        = 0x1D,
    SglInvalidGranularity     = 0x1E,
    CmdNotSupCmbQueue         = 0x1F,
    NsWriteProtected          = 0x20,
    CmdInterrupted            = 0x21,
    TransientTrErr            = 0x22,
    AdminCommandMediaNotReady = 0x24,
    InvalidIoCmdSet           = 0x2C,

    LbaRange            = 0x80,
    CapExceeded         = 0x81,
    NsNotReady          = 0x82,
    ReservationConflict = 0x83,
    FormatInProgress    = 0x84,

    /*
     * Command Specific Status:
     */
    CqInvalid            = 0x100,
    QidInvalid           = 0x101,
    QueueSize            = 0x102,
    AbortLimit           = 0x103,
    AbortMissing         = 0x104,
    AsyncLimit           = 0x105,
    FirmwareSlot         = 0x106,
    FirmwareImage        = 0x107,
    InvalidVector        = 0x108,
    InvalidLogPage       = 0x109,
    InvalidFormat        = 0x10a,
    FwNeedsConvReset     = 0x10b,
    InvalidQueue         = 0x10c,
    FeatureNotSaveable   = 0x10d,
    FeatureNotChangeable = 0x10e,
    FeatureNotPerNs      = 0x10f,
    FwNeedsSubsysReset   = 0x110,
    FwNeedsReset         = 0x111,
    FwNeedsMaxTime       = 0x112,
    FwActivateProhibited = 0x113,
    OverlappingRange     = 0x114,
    NsInsufficientCap    = 0x115,
    NsIdUnavailable      = 0x116,
    NsAlreadyAttached    = 0x118,
    NsIsPrivate          = 0x119,
    NsNotAttached        = 0x11a,
    ThinProvNotSupp      = 0x11b,
    CtrlListInvalid      = 0x11c,
    SelfTestInProgress   = 0x11d,
    BpWriteProhibited    = 0x11e,
    CtrlIdInvalid        = 0x11f,
    SecCtrlStateInvalid  = 0x120,
    CtrlResNumInvalid    = 0x121,
    ResIdInvalid         = 0x122,
    PmrSanProhibited     = 0x123,
    AnaGroupIdInvalid    = 0x124,
    AnaAttachFailed      = 0x125,

    /*
     * I/O Command Set Specific - NVM commands:
     */
    BadAttributes      = 0x180,
    InvalidPi          = 0x181,
    ReadOnly           = 0x182,
    CmdSizeLimExceeded = 0x183,

    /*
     * I/O Command Set Specific - Fabrics commands:
     */
    ConnectFormat       = 0x180,
    ConnectCtrlBusy     = 0x181,
    ConnectInvalidParam = 0x182,
    ConnectRestartDisc  = 0x183,
    ConnectInvalidHost  = 0x184,

    DiscoveryRestart = 0x190,
    AuthRequired     = 0x191,

    /*
     * I/O Command Set Specific - Zoned commands:
     */
    ZoneBoundaryError     = 0x1b8,
    ZoneFull              = 0x1b9,
    ZoneReadOnly          = 0x1ba,
    ZoneOffline           = 0x1bb,
    ZoneInvalidWrite      = 0x1bc,
    ZoneTooManyActive     = 0x1bd,
    ZoneTooManyOpen       = 0x1be,
    ZoneInvalidTransition = 0x1bf,

    /*
     * Media and Data Integrity Errors:
     */
    WriteFault     = 0x280,
    ReadError      = 0x281,
    GuardCheck     = 0x282,
    ApptagCheck    = 0x283,
    ReftagCheck    = 0x284,
    CompareFailed  = 0x285,
    AccessDenied   = 0x286,
    UnwrittenBlock = 0x287,

    /*
     * Path-related Errors:
     */
    InternalPathError = 0x300,
    AnaPersistentLoss = 0x301,
    AnaInaccessible   = 0x302,
    AnaTransition     = 0x303,
    CtrlPathError     = 0x360,
    HostPathError     = 0x370,
    HostAbortedCmd    = 0x371
};

}