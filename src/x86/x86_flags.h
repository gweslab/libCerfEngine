#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

enum class X86CcKind : uint32_t { kEflags, kAdd, kAdc, kSub, kSbb, kLogic, kInc, kDec, kShl, kShr, kSar };

constexpr uint32_t kX86CcSizeMask = 3u;
constexpr uint32_t kX86CcKindShift = 2u;

constexpr uint32_t X86CcSizeIndex(uint32_t size_bytes) { return size_bytes == 1u ? 0u : size_bytes == 2u ? 1u : 2u; }
constexpr uint32_t X86CcOp(X86CcKind kind, uint32_t size_bytes) {
    return (static_cast<uint32_t>(kind) << kX86CcKindShift) | X86CcSizeIndex(size_bytes);
}
constexpr X86CcKind X86CcKindOf(uint32_t cc_op) { return static_cast<X86CcKind>(cc_op >> kX86CcKindShift); }
constexpr uint32_t  X86CcBits(uint32_t cc_op) { return 8u << (cc_op & kX86CcSizeMask); }
constexpr uint32_t  X86SizeMask(uint32_t size_bytes) { return size_bytes == 4u ? ~0u : (1u << (size_bytes * 8u)) - 1u; }
constexpr uint32_t  X86SizeSign(uint32_t size_bytes) { return 1u << (size_bytes * 8u - 1u); }

static_assert(X86CcOp(X86CcKind::kEflags, 1u) == kX86CcOpEflags, "cc_op 0 means EFLAGS holds the flags");

struct X86Flags {
    static uint32_t                  Arith(const X86CpuState& s);
    static uint32_t                  Current(const X86CpuState& s) { return (s.eflags & ~kX86EflagsArith) | Arith(s); }
    static uint32_t CERFENGINE_CDECL Materialize(X86CpuState* s);
};

}
