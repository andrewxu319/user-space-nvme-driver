#pragma once

#include "driver/dma/Buffer.h"
#include "memory_allocators/AllocationPolicy.h"
#include "utils/logging.h"
#include "utils/sys.h"
#include "utils/types.h"

#include <sys/mman.h>
#include <stdexcept>

// random dma comments
// TODO: assert that it's page-aligned
// make sure size >= num_blocks * lba. this prevents out of bounds writes. basically round up to the nearest lba from actual data size

namespace nvme_driver::dma
{

template <RangeAllocationPolicy Policy>
class Allocator {
public:
    template <typename... Args>
    requires std::constructible_from<Policy, Args...>
    Allocator(iommu_ctx* iommu_context, Args&&... args);
    Allocator(const Allocator& other)     = delete;
    Allocator(Allocator&& other) noexcept = delete; // might implement later idk
    ~Allocator();
    Allocator& operator=(const Allocator& other)     = delete;
    Allocator& operator=(Allocator&& other) noexcept = delete;

    template <uint32_t Size>
    Buffer allocate() noexcept;
    [[gnu::always_inline]] Buffer allocate(uint32_t size) noexcept; // add always_inline to try to make the compiler reuse the result of Policy::getSizeClassIdx() in Cache.h

    template <uint32_t Size>
    void deallocate(Buffer&& buffer) noexcept;
    void deallocate(Buffer&& buffer) noexcept;

    Policy policy;

private:
    size_t huge_page_size_; // multiple values supported by os. TODO: let caller choose
    size_t alloc_size_;
    std::byte* base_vaddr_;
    Iova base_iova_;
    iommu_ctx* iommu_context_;

    static_assert(!requires { Policy::size_classses; } || Policy::size_classes.back() >= 512, "DMA allocator size classes must be at least the NVMe block size, which is at least 512!");
};

template <RangeAllocationPolicy Policy>
template <typename... Args>
requires std::constructible_from<Policy, Args...>
Allocator<Policy>::Allocator(iommu_ctx* iommu_context, Args&&... args)
    : policy{ args... },
      huge_page_size_{ sys::getHostHugePageSize() },
      alloc_size_{ ((policy.capacity - 1) / huge_page_size_ + 1) * huge_page_size_ }, // round up to nearest huge page
      iommu_context_{ iommu_context } {
    try {
        // TODO: support forking (make the memory not private and remove the madvise)
        void* mmap_output{ mmap(nullptr, alloc_size_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0) };
        if (mmap_output == MAP_FAILED) {
            throw;
        }
        base_vaddr_ = static_cast<std::byte*>(mmap_output);
        logging::checkStatus(madvise(base_vaddr_, alloc_size_, MADV_DONTFORK)); // don't fork because can't share private memory between processes
        logging::checkStatus(iommu_map_vaddr(iommu_context, base_vaddr_, alloc_size_, &base_iova_, 0x0));
    } catch (...) {
        munmap(base_vaddr_, alloc_size_);
        throw std::runtime_error("DMA Allocator initialization failed!");
    }
}

template <RangeAllocationPolicy Policy>
Allocator<Policy>::~Allocator() {
    logging::checkStatus(iommu_unmap_vaddr(iommu_context_, base_vaddr_, &base_iova_)); // exceptions in destructor?
    munmap(base_vaddr_, alloc_size_);
}

template <RangeAllocationPolicy Policy>
template <uint32_t Size>
Buffer Allocator<Policy>::allocate() noexcept {
    constexpr uint8_t size_class_idx{ Policy::getSizeClassIdx(Size) }; // get this at compile time instead of loading it in from buffer
    constexpr uint32_t size_class{ Policy::size_classes[size_class_idx] }; // reduce template bloat by rounding up to nearest size for allocate() template
    MemoryRange memory_range{ policy.template allocate<size_class>() };
    return { base_iova_ + memory_range.offset, base_vaddr_ + memory_range.offset, memory_range.size, memory_range.size_class_idx };
}

template <RangeAllocationPolicy Policy>
Buffer Allocator<Policy>::allocate(uint32_t size) noexcept {
    MemoryRange memory_range{ policy.allocate(size) };
    return { base_iova_ + memory_range.offset, base_vaddr_ + memory_range.offset, memory_range.size, memory_range.size_class_idx };
}

// we can really make this just take vaddr. that would go well with letting Cache and Allocator use the raw fields in Buffer without moving Buffer unnecessarily. it saves a instructions, but i'm not doing that here (yet?) for simplicity. see commehnt in Buffer.h. current code also makes things easier for ScopeBuffer since there's a unified interface with Cache
template <RangeAllocationPolicy Policy>
template <uint32_t Size>
void Allocator<Policy>::deallocate(Buffer&& buffer) noexcept {
    constexpr uint8_t size_class_idx{ Policy::getSizeClassIdx(Size) }; // get this at compile time instead of loading it in from buffer
    constexpr uint32_t size_class{ Policy::size_classes[size_class_idx] }; // reduce template bloat by rounding up to nearest size for deallocate() template
    policy.template deallocate<size_class>(static_cast<size_t>(buffer.vaddr_ - base_vaddr_));
}

template <RangeAllocationPolicy Policy>
void Allocator<Policy>::deallocate(Buffer&& buffer) noexcept {
    policy.deallocate({ static_cast<size_t>(buffer.vaddr_ - base_vaddr_), buffer.size_, buffer.size_class_idx_ });
}
}
