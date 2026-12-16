#pragma once

#include "types.h"

#include <vfn/nvme.h>

#include <concepts>
#include <utility>

namespace nvme_driver
{

struct Prps {
    Iova prp1;
    Iova prp2;
};

consteval bool isValidDwordIdx(size_t idx) {
    return idx >= 10 && idx <= 15;
}

class Sqe {
public:
    uint16_t getCid() const;
    void setCid(uint16_t cid);
    uint32_t getNsid() const;
    void setNsid(uint16_t nsid);
    Prps getDptrPrp() const; // prp1 (ptr to 1st page) and prp2 (if 1 page, 0. if 2 pages, ptr to 2nd page. if >2 pages, ptr to list of page ptrs)
    void setDptrPrp(Iova prp1, Iova prp2);
    template <size_t DwordIdx> requires (isValidDwordIdx(DwordIdx))
    uint32_t getDword() const;
    template <size_t DwordIdx> requires (isValidDwordIdx(DwordIdx))
    void setDword(uint32_t dword);

    nvme_cmd sqe_;
};

}