#include <cstddef>

#include <cerfengine/x86/x86_cpu.h>
#include "../x86_control_registers.h"
#include "../x86_cpu_identification.h"
#include "../x86_model_specific_registers.h"
#include "../x86_port_io.h"
#include "../x86_system_management.h"
#include "x86_ir_codegen.h"
#include "x86_ir_exit.h"
#include "x86_ir_flags.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;

constexpr uint8_t  kOpCmc        = 0xF5u;
constexpr uint8_t  kOpClc        = 0xF8u;
constexpr uint8_t  kOpStc        = 0xF9u;
constexpr uint8_t  kOpCli        = 0xFAu;
constexpr uint8_t  kOpSti        = 0xFBu;
constexpr uint8_t  kOpStd        = 0xFDu;
constexpr uint8_t  kOpSahf       = 0x9Eu;
constexpr uint8_t  kOpLahf       = 0x9Fu;
constexpr uint8_t  kAhReg        = 4u;
constexpr uint32_t kPortImmMask  = 0xFFu;
constexpr uint32_t kLowFlagsMask = 0xFFu;
constexpr uint32_t kAhFlags      = kX86EflagsSf | kX86EflagsZf | kX86EflagsAf | kX86EflagsPf | kX86EflagsCf;
constexpr uint32_t kCplMask      = 3u;
constexpr uint8_t  kGroup7Lgdt   = 2u;
constexpr uint8_t  kOp2MovFromCr = 0x20u;
constexpr uint8_t  kTableBytes   = 6u;
constexpr uint8_t  kLimitBytes   = 2u;
constexpr uint32_t kBase24Mask   = 0x00FFFFFFu;
constexpr uint32_t kClkWbinvd    = 2000u;
constexpr uint32_t kClkRdtscOuterRing = 11u;
constexpr uint32_t kClkInReal    = 7u;
constexpr uint32_t kClkOutReal   = 12u;

bool Protected(const X86IrContext& c) { return (c.code_mode & kX86CodeModeProtected) != 0u; }

uint32_t Cpl(const X86IrContext& c) { return (c.code_mode >> kX86CodeModeCplShift) & kCplMask; }

bool OutsideRing0(const X86IrContext& c) {
    return (c.code_mode & kX86CodeModeV86) != 0u || (Protected(c) && Cpl(c) != 0u);
}

uint32_t ControlRegisterDisp(uint8_t cr) {
    switch (cr) {
    case 0: return X86StateDisp(offsetof(X86CpuState, cr0));
    case 2: return X86StateDisp(offsetof(X86CpuState, cr2));
    case 3: return X86StateDisp(offsetof(X86CpuState, cr3));
    default: return X86StateDisp(offsetof(X86CpuState, cr4));
    }
}

uint32_t TableRegisterDisp(uint8_t group7_reg, size_t field) {
    const size_t table = group7_reg == kGroup7Lgdt ? offsetof(X86CpuState, gdtr) : offsetof(X86CpuState, idtr);
    return X86StateDisp(table + field);
}

void SetEflagsBit(X86IrContext& c, Ref flags, uint32_t bit, bool set) {
    cerfir::Builder& b = *c.b;
    const Ref value    = set ? b.Op2(Op::kOr, flags, b.Const32(bit)) : b.Op2(Op::kAnd, flags, b.Const32(~bit));
    b.SetSlot(X86EflagsDisp(), value);
}

}

void X86IrTranslateFlagOp(X86IrContext& c) {
    cerfir::Builder& b  = *c.b;
    const uint8_t    op = c.d->sub_op;
    if (op == kOpLahf) {
        X86IrWriteReg(c, kAhReg, 1u, b.Op2(Op::kAnd, X86IrEflags(c), b.Const32(kLowFlagsMask)));
        return;
    }
    if (op == kOpSahf) {
        const Ref kept   = b.Op2(Op::kAnd, X86IrEflags(c), b.Const32(~kAhFlags));
        const Ref loaded = b.Op2(Op::kAnd, X86IrReadReg(c, kAhReg, 1u), b.Const32(kAhFlags));
        b.SetSlot(X86EflagsDisp(), b.Op2(Op::kOr, kept, loaded));
        return;
    }
    if (op == kOpCmc) {
        b.SetSlot(X86EflagsDisp(), b.Op2(Op::kXor, X86IrEflags(c), b.Const32(kX86EflagsCf)));
        return;
    }
    if (op == kOpClc || op == kOpStc) {
        SetEflagsBit(c, X86IrEflags(c), kX86EflagsCf, op == kOpStc);
        return;
    }
    const bool interrupt = op == kOpCli || op == kOpSti;
    if (interrupt) X86IrFaultIfCplAboveIopl(c, X86Untranslated::kIoplViolation);
    const uint32_t bit = interrupt ? kX86EflagsIf : kX86EflagsDf;
    SetEflagsBit(c, b.ReadSlot(X86EflagsDisp()), bit, op == kOpSti || op == kOpStd);
    if (op == kOpSti) X86IrBeginInterruptShadow(c);
}

void X86IrTranslatePortIo(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if ((c.code_mode & kX86CodeModeV86) != 0u) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kIoPrivilege);
        return;
    }
    X86IrFaultIfCplAboveIopl(c, X86Untranslated::kIoPrivilege);
    if (!Protected(c)) b.CycleAdd((d.sub_op != 0u ? kClkOutReal : kClkInReal) - d.cycles);
    const Ref port       = d.form == X86OperandForm::kPortImm ? b.Const32(d.imm & kPortImmMask)
                                                              : X86IrReadReg(c, kX86Edx, 2u);
    const Ref port_width = b.Op2(Op::kOr, port, b.Const32(uint32_t{d.width} << X86PortIo::kWidthShift));
    const Ref io         = b.ConstPtr(c.codegen->PortIo());
    if (d.sub_op == 0u) {
        const cerfir::CallSpec in{reinterpret_cast<const void*>(&X86PortIo::In), cerfir::CallConv::kCdecl, Type::kI32};
        X86IrWriteReg(c, kX86Eax, d.width, b.Call(in, io, port_width, kNoRef));
        return;
    }
    const Ref value = X86IrReadReg(c, kX86Eax, d.width);
    b.Call(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86PortIo::Out)), io, port_width, value);
    X86IrExitIfDispatchNeeded(c);
}

void X86IrTranslateDescriptorTableLoad(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (OutsideRing0(c)) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kPrivileged);
        return;
    }
    if (X86IrRejectsAccess(c, false)) return;
    const Ref linear = X86IrMemLinear(c, kTableBytes);
    b.Dup(linear);
    const Ref limit = X86IrLoad(c, linear, kLimitBytes);
    Ref       base  = X86IrLoad(c, b.Op2(Op::kAdd, linear, b.Const32(kLimitBytes)), 4u);
    if (d.operand_size == 2u) base = b.Op2(Op::kAnd, base, b.Const32(kBase24Mask));
    b.SetSlot(TableRegisterDisp(d.sub_op, offsetof(X86TableRegister, base)), base);
    b.SetSlot(TableRegisterDisp(d.sub_op, offsetof(X86TableRegister, limit)), limit);
}

void X86IrTranslateMovControl(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (OutsideRing0(c)) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kPrivileged);
        return;
    }
    if (d.sub_op == kOp2MovFromCr) {
        X86IrWriteReg(c, d.rm, 4u, b.ReadSlot(ControlRegisterDisp(d.reg)));
        return;
    }
    const cerfir::CallSpec write = cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86ControlRegisters::Write));
    b.Call(write, b.ConstPtr(c.codegen->ControlRegisters()), b.Const32(d.reg), X86IrReadReg(c, d.rm, 4u));
    if (d.reg != 0u) return;
    b.SetSlotConst(X86LipDisp(), d.linear + d.length);
    X86IrExitIndirect(c);
    c.terminated = true;
}

void X86IrTranslateWbinvd(X86IrContext& c) {
    if (OutsideRing0(c)) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kPrivileged);
        return;
    }
    cerfir::Builder& b        = *c.b;
    const Ref        cd       = b.Op2(Op::kAnd, b.ReadSlot(ControlRegisterDisp(0u)), b.Const32(kX86Cr0Cd));
    const Ref        ci       = b.Op2(Op::kAnd, b.ReadSlot(X86StateDisp(offsetof(X86CpuState, msr_tr12))),
                                      b.Const32(kX86Tr12CacheInhibit));
    const Ref        disabled = b.Op2(Op::kOr, cd, ci);
    const Ref        refills  = b.Convert(Op::kZeroExtend, Type::kI32, b.Compare(Op::kCmpEq, disabled, b.Const32(0u)));
    b.SetSlot(X86StateDisp(offsetof(X86CpuState, cache_may_hold_lines)), refills);
    b.CycleAdd(kClkWbinvd);
}

void X86IrTranslateCpuid(X86IrContext& c) {
    c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86CpuIdentification::Cpuid)), 1u,
                   cerfir::CallHostAddress(c.codegen->CpuIdentification()), 0u, 0u, 0u);
}

void X86IrTranslateMsr(X86IrContext& c) {
    if (OutsideRing0(c)) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kPrivileged);
        return;
    }
    const bool  write  = c.d->sub_op != 0u;
    const void* helper = write ? reinterpret_cast<const void*>(&X86ModelSpecificRegisters::Write)
                               : reinterpret_cast<const void*>(&X86ModelSpecificRegisters::Read);
    c.b->CallConst(cerfir::CdeclVoidCall(helper), 1u, cerfir::CallHostAddress(c.codegen->ModelSpecificRegisters()),
                   0u, 0u, 0u);
    if (!write) return;
    c.b->SetSlotConst(X86LipDisp(), c.d->linear + c.d->length);
    X86IrExitIndirect(c);
    c.terminated = true;
}

void X86IrTranslateRsm(X86IrContext& c) {
    c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86SystemManagement::Resume)), 1u,
                   cerfir::CallHostAddress(c.codegen->SystemManagement()), 0u, 0u, 0u);
    X86IrExitIndirect(c);
    c.terminated = true;
}

void X86IrTranslateRdtsc(X86IrContext& c) {
    if ((c.code_mode & kX86CodeModeV86) != 0u) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kPrivileged);
        return;
    }
    if (Cpl(c) != 0u) c.b->CycleAdd(kClkRdtscOuterRing - c.d->cycles);
    c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86Cpu::ReadTimeStampCounter)), 1u,
                   cerfir::CallHostAddress(c.codegen->Cpu()), 0u, 0u, 0u);
}

}
