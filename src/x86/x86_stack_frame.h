#pragma once

#include <cstdint>

#include <cerfengine/x86/x86_cpu_state.h>

#include "x86_memory_access.h"
#include "x86_segment_rules.h"

namespace cerfengine {

class X86StackFrame {
public:
    X86StackFrame(const X86Segment& ss, uint32_t esp_register, X86MemoryAccess* mem)
        : ss_(ss), esp_(esp_register), mem_(mem) {}

    bool PushesFit(uint32_t count, uint32_t size) const {
        for (uint32_t i = 1; i <= count; ++i) {
            if (X86SegmentRules::OutsideSegment(ss_, Below(i * size), size)) return false;
        }
        return true;
    }

    bool PushesDecode(uint32_t count, uint32_t size) const {
        for (uint32_t i = 1; i <= count; ++i) {
            if (!mem_->LinearStoreDecodes(ss_.base + Below(i * size), size)) return false;
        }
        return true;
    }

    bool PopsFit(uint32_t skip, uint32_t count, uint32_t size) const {
        for (uint32_t i = 0; i < count; ++i) {
            if (X86SegmentRules::OutsideSegment(ss_, Above(skip + i * size), size)) return false;
        }
        return true;
    }

    uint32_t Peek(uint32_t skip, uint32_t size) const {
        return X86MemoryAccess::kLoad[WidthIndex(size)](ss_.base + Above(skip), mem_);
    }

    void Push(uint32_t value, uint32_t size) {
        esp_ = (esp_ & ~Mask()) | Below(size);
        X86MemoryAccess::kStore[WidthIndex(size)](ss_.base + (esp_ & Mask()), value, mem_);
    }

    void Release(uint32_t bytes) { esp_ = (esp_ & ~Mask()) | Above(bytes); }

    uint32_t EspRegister() const { return esp_; }

private:
    static constexpr uint32_t WidthIndex(uint32_t size) { return size == 4u ? 2u : 1u; }

    uint32_t Mask() const { return (ss_.attributes & kX86SegDefaultBig) != 0u ? ~0u : kX86Offset16Mask; }
    uint32_t Below(uint32_t bytes) const { return (esp_ - bytes) & Mask(); }
    uint32_t Above(uint32_t bytes) const { return (esp_ + bytes) & Mask(); }

    X86Segment       ss_;
    uint32_t         esp_;
    X86MemoryAccess* mem_;
};

}
