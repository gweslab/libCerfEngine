#pragma once

#include <cstdint>

#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

constexpr uint32_t kX86Offset16Mask = 0xFFFFu;

struct X86SegmentRules {
    static constexpr bool Forbidden(uint32_t code_mode, uint32_t seg, bool write) {
        const uint32_t shift = write ? kX86CodeModeNoWriteShift : kX86CodeModeNoReadShift;
        return (code_mode & (1u << (shift + seg))) != 0u;
    }

    static constexpr bool ExpandDown(uint32_t code_mode, uint32_t seg) {
        return (code_mode & (1u << (kX86CodeModeExpandDownShift + seg))) != 0u;
    }

    static constexpr uint32_t ExpandDownTop(uint32_t code_mode, uint32_t seg) {
        return (code_mode & (1u << (kX86CodeModeExpandBigShift + seg))) != 0u ? ~0u : kX86Offset16Mask;
    }

    static constexpr bool OutsideRange(bool expand_down, uint32_t top, uint32_t limit, uint32_t first,
                                       uint32_t bytes) {
        const uint32_t last = first + bytes - 1u;
        if (last < first) return true;
        if (!expand_down) return last > limit;
        return first <= limit || last > top;
    }

    static constexpr bool Outside(uint32_t code_mode, uint32_t seg, uint32_t limit, uint32_t first, uint32_t bytes) {
        return OutsideRange(ExpandDown(code_mode, seg), ExpandDownTop(code_mode, seg), limit, first, bytes);
    }

    static constexpr bool OutsideSegment(const X86Segment& s, uint32_t first, uint32_t bytes) {
        const bool expand_down = (s.attributes & (kX86SegCode | kX86SegExpandDown)) == kX86SegExpandDown;
        const bool big         = (s.attributes & kX86SegDefaultBig) != 0u;
        return OutsideRange(expand_down, big ? ~0u : kX86Offset16Mask, s.limit, first, bytes);
    }
};

}
