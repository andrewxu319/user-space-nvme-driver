// raii wrapper for iommu_dmabuf to handle deallocation when constructor errors

#pragma once

#include "driver/dma/Allocator.h"
#include "utils/types.h"

#include <bit>
#include <cstddef>

namespace nvme_driver::dma
{

struct BufferView {
    Iova iova;
    std::byte* vaddr;
    uint32_t size; // size of single nvme transfer always fits in uint32_t

private:
    template <RangeAllocationPolicy Policy>
    friend class Allocator;
    uint8_t size_class_idx;

    BufferView(Iova iova, std::byte* vaddr, uint32_t size, uint8_t size_class_idx)
        : iova{ iova },
          vaddr{ vaddr },
          size{ size },
          size_class_idx{ size_class_idx } {
    }
};

}