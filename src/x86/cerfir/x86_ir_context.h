#pragma once

#include <cstddef>
#include <cstdint>

#include <cerfengine/engine.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "../../cerfir/cerfir_builder.h"
#include "../x86_decoded_insn.h"

namespace cerfengine {

constexpr uint32_t X86StateDisp(size_t offset) { return static_cast<uint32_t>(offset); }
constexpr uint32_t X86LipDisp() { return X86StateDisp(offsetof(X86CpuState, lip)); }
constexpr uint32_t X86CodeModeDisp() { return X86StateDisp(offsetof(X86CpuState, code_mode)); }
constexpr uint32_t X86ChainExitDisp() { return X86StateDisp(offsetof(X86CpuState, chain_exit_request)); }
constexpr uint32_t X86EflagsDisp() { return X86StateDisp(offsetof(X86CpuState, eflags)); }
constexpr uint32_t X86CcOpDisp() { return X86StateDisp(offsetof(X86CpuState, cc_op)); }
constexpr uint32_t X86CcDstDisp() { return X86StateDisp(offsetof(X86CpuState, cc_dst)); }
constexpr uint32_t X86CcSrcDisp() { return X86StateDisp(offsetof(X86CpuState, cc_src)); }
constexpr uint32_t X86CcSrc2Disp() { return X86StateDisp(offsetof(X86CpuState, cc_src2)); }
constexpr uint32_t X86GprDisp(uint32_t reg) {
    return X86StateDisp(offsetof(X86CpuState, gpr)) + reg * static_cast<uint32_t>(sizeof(uint32_t));
}
constexpr uint32_t X86SegDisp(uint32_t seg, size_t field) {
    return X86StateDisp(offsetof(X86CpuState, seg)) + seg * static_cast<uint32_t>(sizeof(X86Segment)) +
           static_cast<uint32_t>(field);
}
constexpr uint32_t X86SegSelectorDisp(uint32_t seg) { return X86SegDisp(seg, offsetof(X86Segment, selector)); }
constexpr uint32_t X86SegBaseDisp(uint32_t seg) { return X86SegDisp(seg, offsetof(X86Segment, base)); }
constexpr uint32_t X86SegLimitDisp(uint32_t seg) { return X86SegDisp(seg, offsetof(X86Segment, limit)); }

class X86IrCodegen;

enum class X86Untranslated : uint32_t {
    kRedundantPrefix,
    kLock,
    kRepeat,
    kSegmentLimit,
    kDivideError,
    kPrivileged,
    kIoPrivilege,
    kSegmentProtection,
    kIoplViolation,
};

constexpr uint32_t kX86CcOpUnknown       = ~0u;

struct X86IrContext {
    cerfir::Builder*      b;
    const X86DecodedInsn* d;
    X86IrCodegen*         codegen;
    X86CpuState*          state;
    uint32_t              cs_base;
    uint32_t              code_mode;
    bool                  terminated;
    uint32_t              cc_op;
};

constexpr bool X86IrProtectedNotV86(const X86IrContext& c) {
    return (c.code_mode & (kX86CodeModeProtected | kX86CodeModeV86)) == kX86CodeModeProtected;
}

}
