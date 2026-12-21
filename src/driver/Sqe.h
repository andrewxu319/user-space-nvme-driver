#pragma once

#include "utils/types.h"

#include <vfn/nvme.h>

#include <concepts>
#include <utility>

namespace nvme_driver
{

consteval bool isValidDwordIdx(size_t idx) {
    return idx >= 10 && idx <= 15;
}

class Sqe {
public:
    struct Fuse {
        bool compare;
        bool write;
    };

    struct SglDescr {
        Iova addr;
        uint32_t len;
        // reserved / padding
        uint8_t : 8;
        uint8_t : 8;
        uint8_t : 8;
        uint8_t type;
    };

    enum class Psdt : uint8_t {
        Prp             = 0b00,
        Sgl             = 0b01,
        SglWithMetadata = 0b10
    };

    struct Prps {
        Iova prp1;
        Iova prp2;
    };

    // uint16_t getCid() const;
    void setCid(uint16_t cid);
    uint32_t getNsid() const;
    void setNsid(uint32_t nsid);
    Prps getDptrPrp() const; // prp1 (ptr to 1st page) and prp2 (if 1 page, 0. if 2 pages, ptr to 2nd page. if >2 pages, ptr to list of page ptrs)
    void setDptrPrp(Iova prp1, Iova prp2);
    template <size_t DwordIdx>
    requires (isValidDwordIdx(DwordIdx))
    uint32_t getDword() const;
    template <size_t DwordIdx>
    requires (isValidDwordIdx(DwordIdx))
    void setDword(uint32_t dword);

    nvme_cmd raw;

protected: // prevent explicit instantiation of the base class
    Sqe() = default; // do this to keep it trivially constructible
};

template <size_t DwordIdx>
requires (isValidDwordIdx(DwordIdx))
uint32_t Sqe::getDword() const {
    // must use std::byte* instead of uint32_t bc of strict aliasing rule. std::byte is always allowed
    // use memcpy instead of dereferencing to read out 4 bytes instead of 1
    uint32_t result;
    memcpy(&result, reinterpret_cast<const std::byte*>(&raw) + DwordIdx * sizeof(uint32_t), sizeof(uint32_t));
    return result;
}

template <size_t DwordIdx>
requires (isValidDwordIdx(DwordIdx))
void Sqe::setDword(uint32_t dword) {
    memcpy(reinterpret_cast<std::byte*>(&raw) + DwordIdx * sizeof(uint32_t), &dword, sizeof(uint32_t));
}

}