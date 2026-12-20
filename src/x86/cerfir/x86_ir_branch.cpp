#include "../x86_far_return.h"
#include "../x86_far_transfer.h"
#include "../x86_loop_op.h"
#include "../x86_real_mode_interrupts.h"
#include "x86_ir_codegen.h"
#include "x86_ir_exit.h"
#include "x86_ir_flags.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::Op;
using cerfir::Ref;

constexpr uint32_t kIp16Mask      = 0x0000FFFFu;
constexpr uint32_t kClkSlowerPath = 1u;

uint32_t NearTarget(const X86IrContext& c) {
    const X86DecodedInsn& d   = *c.d;
    uint32_t              eip = d.linear + d.length - c.cs_base + d.imm;
    if (d.operand_size == 2u) eip &= kIp16Mask;
    return c.cs_base + eip;
}

uint32_t ReturnIp(const X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    return (d.linear + d.length - c.cs_base) & (d.operand_size == 2u ? kIp16Mask : ~0u);
}

struct IndirectTarget {
    Ref offset   = cerfir::kNoRef;
    Ref selector = cerfir::kNoRef;
};

void JumpNear(X86IrContext& c, Ref offset) {
    cerfir::Builder& b = *c.b;
    b.SetSlot(X86LipDisp(), b.Op2(Op::kAdd, b.Const32(c.cs_base), offset));
    X86IrExitIndirect(c);
    c.terminated = true;
}

void JumpFarReal(X86IrContext& c, Ref selector, Ref offset) {
    cerfir::Builder& b = *c.b;
    b.Dup(selector);
    b.SetSlot(X86SegSelectorDisp(kX86Cs), selector);
    const Ref base = b.Op2(Op::kShl, selector, b.Const32(kX86RealModeBaseShift));
    b.Dup(base);
    b.SetSlot(X86SegBaseDisp(kX86Cs), base);
    b.SetSlot(X86LipDisp(), b.Op2(Op::kAdd, base, offset));
    X86IrExitIndirect(c);
    c.terminated = true;
}

void JumpFarPointer(X86IrContext& c) {
    const X86DecodedInsn& d   = *c.d;
    const uint32_t        eip = d.operand_size == 2u ? (d.imm & kIp16Mask) : d.imm;
    JumpFarReal(c, c.b->Const32(d.selector), c.b->Const32(eip));
}

uint8_t IndirectOperandBytes(const X86DecodedInsn& d) {
    return static_cast<uint8_t>(d.sub_op != 0u ? d.width + 2u : d.width);
}

IndirectTarget ReadIndirectTarget(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (d.rm_mem == 0u) return {b.Snapshot(X86IrReadReg(c, d.rm, d.width)), cerfir::kNoRef};
    const Ref linear = X86IrMemLinearAfterPop(c, 0u);
    if (d.sub_op == 0u) return {X86IrLoad(c, linear, d.width), cerfir::kNoRef};
    b.Dup(linear);
    IndirectTarget t;
    t.offset   = X86IrLoad(c, linear, d.width);
    t.selector = X86IrLoad(c, b.Op2(Op::kAdd, linear, b.Const32(d.width)), 2u);
    return t;
}

uint32_t ProtectedFlags(const X86IrContext& c, bool call) {
    const X86DecodedInsn& d = *c.d;
    return X86FarTransfer::Flags(call, d.operand_size, d.length, d.cycles);
}

void ProtectedFarPointer(X86IrContext& c, bool call) {
    const X86DecodedInsn& d      = *c.d;
    const uint32_t        offset = d.operand_size == 2u ? (d.imm & kIp16Mask) : d.imm;
    c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86FarTransfer::Pointer)), 4u,
                   cerfir::CallHostAddress(c.codegen->FarTransfer()), ProtectedFlags(c, call), uint32_t{d.selector},
                   offset);
    X86IrExitIndirect(c);
    c.terminated = true;
}

void ProtectedFarIndirect(X86IrContext& c, bool call) {
    cerfir::Builder& b = *c.b;
    X86IrCheckMemAfterPop(c, IndirectOperandBytes(*c.d), 0u);
    const Ref linear = X86IrMemLinearAfterPop(c, 0u);
    b.Call(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86FarTransfer::Indirect)),
           b.ConstPtr(c.codegen->FarTransfer()), b.Const32(ProtectedFlags(c, call)), linear);
    X86IrExitIndirect(c);
    c.terminated = true;
}

}

void X86IrTranslateJmpFarPtr(X86IrContext& c) {
    if (X86IrProtectedNotV86(c)) {
        ProtectedFarPointer(c, false);
        return;
    }
    JumpFarPointer(c);
}

void X86IrTranslateCallRel(X86IrContext& c) {
    cerfir::Builder& b    = *c.b;
    const uint8_t    size = c.d->operand_size;
    X86IrCheckStackSlot(c, size, size);
    X86IrStore(c, X86IrStackSlotLinear(c, size), b.Const32(ReturnIp(c)), size);
    X86IrCommitPush(c, size);
    X86IrExitDirect(c, NearTarget(c), 0u);
    c.terminated = true;
}

void X86IrTranslateCallFarPtr(X86IrContext& c) {
    if (X86IrProtectedNotV86(c)) {
        ProtectedFarPointer(c, true);
        return;
    }
    cerfir::Builder& b    = *c.b;
    const uint8_t    size = c.d->operand_size;
    X86IrCheckStackSlot(c, size, size);
    X86IrCheckStackSlot(c, size, size * 2u);
    X86IrStore(c, X86IrStackSlotLinear(c, size), b.ReadSlot(X86SegSelectorDisp(kX86Cs)), size);
    X86IrStore(c, X86IrStackSlotLinear(c, size * 2u), b.Const32(ReturnIp(c)), size);
    X86IrCommitPush(c, size * 2u);
    JumpFarPointer(c);
}

void X86IrTranslateCallIndirect(X86IrContext& c) {
    const X86DecodedInsn& d   = *c.d;
    const bool            far = d.sub_op != 0u;
    if (X86IrRejectsAccess(c, false)) return;
    if (far && X86IrProtectedNotV86(c)) {
        ProtectedFarIndirect(c, true);
        return;
    }
    cerfir::Builder& b    = *c.b;
    const uint8_t    size = d.operand_size;
    if (d.rm_mem != 0u) X86IrCheckMemAfterPop(c, IndirectOperandBytes(d), 0u);
    X86IrCheckStackSlot(c, size, size);
    if (far) X86IrCheckStackSlot(c, size, size * 2u);
    const IndirectTarget target = ReadIndirectTarget(c);
    if (!far) {
        X86IrStore(c, X86IrStackSlotLinear(c, size), b.Const32(ReturnIp(c)), size);
        X86IrCommitPush(c, size);
        JumpNear(c, target.offset);
        return;
    }
    X86IrStore(c, X86IrStackSlotLinear(c, size), b.ReadSlot(X86SegSelectorDisp(kX86Cs)), size);
    X86IrStore(c, X86IrStackSlotLinear(c, size * 2u), b.Const32(ReturnIp(c)), size);
    X86IrCommitPush(c, size * 2u);
    JumpFarReal(c, target.selector, target.offset);
}

void X86IrTranslateJmpIndirect(X86IrContext& c) {
    const X86DecodedInsn& d   = *c.d;
    const bool            far = d.sub_op != 0u;
    if (X86IrRejectsAccess(c, false)) return;
    if (far && X86IrProtectedNotV86(c)) {
        ProtectedFarIndirect(c, false);
        return;
    }
    if (d.rm_mem != 0u) X86IrCheckMemAfterPop(c, IndirectOperandBytes(d), 0u);
    const IndirectTarget target = ReadIndirectTarget(c);
    if (!far) {
        JumpNear(c, target.offset);
        return;
    }
    JumpFarReal(c, target.selector, target.offset);
}

void X86IrTranslateRet(X86IrContext& c) {
    const X86DecodedInsn& d   = *c.d;
    cerfir::Builder&      b   = *c.b;
    const bool            far = d.sub_op != 0u;
    if (far && X86IrProtectedNotV86(c)) {
        const uint32_t flags = X86FarReturn::Flags(d.operand_size, d.length, d.imm & kIp16Mask, d.cycles);
        b.CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86FarReturn::Return)), 2u,
                    cerfir::CallHostAddress(c.codegen->FarReturn()), flags, 0u, 0u);
        X86IrExitIndirect(c);
        c.terminated = true;
        return;
    }
    const uint8_t size   = d.operand_size;
    const uint8_t total  = static_cast<uint8_t>(far ? size * 2u : size);
    const Ref     linear = X86IrStackLinear(c, total);
    if (far) b.Dup(linear);
    const Ref ip = X86IrLoad(c, linear, size);
    const Ref cs = far ? X86IrLoad(c, b.Op2(Op::kAdd, linear, b.Const32(size)), 2u) : cerfir::kNoRef;
    X86IrCommitPop(c, total + (d.imm & kIp16Mask));
    if (far) {
        JumpFarReal(c, cs, ip);
        return;
    }
    JumpNear(c, ip);
}

void X86IrTranslateIret(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (X86IrProtectedNotV86(c)) {
        c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86FarReturn::InterruptReturn)), 2u,
                       cerfir::CallHostAddress(c.codegen->FarReturn()),
                       X86FarReturn::Flags(d.operand_size, d.length, 0u, d.cycles), 0u, 0u);
    } else {
        c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86RealModeInterrupts::Return)), 2u,
                       cerfir::CallHostAddress(c.codegen->RealModeInterrupts()), uint32_t{d.operand_size}, 0u, 0u);
    }
    X86IrExitIndirect(c);
    c.terminated = true;
}

void X86IrTranslateJmpRel(X86IrContext& c) {
    X86IrExitDirect(c, NearTarget(c), 0u);
    c.terminated = true;
}

void X86IrTranslateJcc(X86IrContext& c) {
    const X86DecodedInsn& d      = *c.d;
    cerfir::Builder&      b      = *c.b;
    const uint32_t        next   = d.linear + d.length;
    const uint32_t        target = NearTarget(c);
    const X86IrCond       cond   = X86IrCondition(c, d.sub_op);
    c.terminated                 = true;
    if (cond.kind != X86IrCond::Kind::kRef) {
        X86IrExitDirect(c, cond.kind == X86IrCond::Kind::kTrue ? target : next, 0u);
        return;
    }
    const uint32_t taken = b.NewLabel();
    b.Branch(cond.ref, taken, !cond.inverted);
    X86IrExitDirect(c, next, 1u);
    b.Label(taken);
    X86IrExitDirect(c, target, 0u);
}

void X86IrTranslateLoop(X86IrContext& c) {
    const X86DecodedInsn& d       = *c.d;
    cerfir::Builder&      b       = *c.b;
    const bool            jcxz    = d.sub_op == kX86Jcxz;
    const uint32_t        next    = d.linear + d.length;
    const uint32_t        target  = NearTarget(c);
    const uint32_t        no_jump = b.NewLabel();
    c.terminated                  = true;
    Ref count                     = X86IrReadReg(c, kX86Ecx, d.address_size);
    if (!jcxz) {
        count = b.Op2(Op::kSub, count, b.Const32(1u));
        b.Dup(count);
        X86IrWriteReg(c, kX86Ecx, d.address_size, count);
    }
    b.Branch(b.Compare(Op::kCmpEq, count, b.Const32(0u)), no_jump, !jcxz);
    bool jump_reachable = true;
    if (d.sub_op == kX86LoopE || d.sub_op == kX86LoopNe) {
        const uint8_t   cc   = d.sub_op == kX86LoopE ? kX86CondZero : kX86CondZero | kX86CondNegateBit;
        const X86IrCond cond = X86IrCondition(c, cc);
        if (cond.kind == X86IrCond::Kind::kRef) b.Branch(cond.ref, no_jump, cond.inverted);
        jump_reachable = cond.kind != X86IrCond::Kind::kFalse;
    }
    if (jump_reachable) {
        if (jcxz) b.CycleAdd(kClkSlowerPath);
        X86IrExitDirect(c, target, 0u);
    }
    b.Label(no_jump);
    if (!jcxz) b.CycleAdd(kClkSlowerPath);
    X86IrExitDirect(c, next, 1u);
}

}
