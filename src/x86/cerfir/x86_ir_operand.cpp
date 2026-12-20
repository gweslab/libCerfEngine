#include "x86_ir_operand.h"

#include "../x86_flags.h"
#include "../x86_segment_loader.h"
#include "../x86_segment_rules.h"
#include "x86_ir_codegen.h"
#include "x86_ir_exit.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;

constexpr uint8_t  kFirstHighByteReg = 4u;
constexpr uint32_t kHighByteShift    = 8u;
constexpr uint32_t kFaultWidthShift  = 8u;

Ref Above(cerfir::Builder& b, Ref limit, Ref offset) {
    return b.Convert(Op::kZeroExtend, Type::kI32, b.Compare(Op::kCmpLtU, limit, offset));
}

Ref StackOffset(X86IrContext& c, uint32_t below) {
    Ref sp = c.b->ReadSlot(X86GprDisp(kX86Esp));
    if (below != 0u) sp = c.b->Op2(Op::kSub, sp, c.b->Const32(below));
    if ((c.code_mode & kX86CodeModeStack32) != 0u) return sp;
    return c.b->Op2(Op::kAnd, sp, c.b->Const32(kX86Offset16Mask));
}

Ref ExpandDownViolation(X86IrContext& c, Ref ea, uint8_t segment, uint8_t width) {
    cerfir::Builder& b     = *c.b;
    const Ref        upper = b.Const32(X86SegmentRules::ExpandDownTop(c.code_mode, segment));
    b.Share(ea, width > 1u ? 3u : 2u);
    Ref bad = b.Op2(Op::kXor, Above(b, b.ReadSlot(X86SegLimitDisp(segment)), ea), b.Const32(1u));
    if (width == 1u) return b.Op2(Op::kOr, bad, Above(b, upper, ea));
    const Ref last = b.Op2(Op::kAdd, ea, b.Const32(width - 1u));
    b.Dup(last);
    bad = b.Op2(Op::kOr, bad, Above(b, upper, last));
    return b.Op2(Op::kOr, bad, Above(b, last, ea));
}

void CheckLimit(X86IrContext& c, Ref ea, uint8_t segment, uint8_t width) {
    cerfir::Builder& b   = *c.b;
    Ref              bad = kNoRef;
    if (X86SegmentRules::ExpandDown(c.code_mode, segment)) {
        bad = ExpandDownViolation(c, ea, segment, width);
    } else {
        const Ref limit = b.ReadSlot(X86SegLimitDisp(segment));
        if (width > 1u) b.Share(ea, 3u);
        bad = Above(b, limit, ea);
        if (width > 1u) {
            const Ref last = b.Op2(Op::kAdd, ea, b.Const32(width - 1u));
            b.Dup(last);
            bad = b.Op2(Op::kOr, bad, Above(b, limit, last));
            bad = b.Op2(Op::kOr, bad, Above(b, last, ea));
        }
    }
    const uint32_t ok = b.NewLabel();
    b.Branch(b.Compare(Op::kCmpEq, bad, b.Const32(0u)), ok, true);
    c.codegen->EmitFault(c, X86Untranslated::kSegmentLimit, segment | (uint32_t{width} << kFaultWidthShift));
    b.Label(ok);
}

template <typename Offset>
Ref CheckedLinear(X86IrContext& c, uint8_t segment, uint8_t width, Offset&& offset) {
    CheckLimit(c, offset(), segment, width);
    return c.b->Op2(Op::kAdd, c.b->ReadSlot(X86SegBaseDisp(segment)), offset());
}

Ref StackPointerAfterPop(X86IrContext& c, uint32_t popped) {
    cerfir::Builder& b      = *c.b;
    const Ref        raised = b.Op2(Op::kAdd, b.ReadSlot(X86GprDisp(kX86Esp)), b.Const32(popped));
    if ((c.code_mode & kX86CodeModeStack32) != 0u) return raised;
    const Ref high = b.Op2(Op::kAnd, b.ReadSlot(X86GprDisp(kX86Esp)), b.Const32(~kX86Offset16Mask));
    return b.Op2(Op::kOr, high, b.Op2(Op::kAnd, raised, b.Const32(kX86Offset16Mask)));
}

Ref AddressRegister(X86IrContext& c, uint8_t reg, uint32_t popped) {
    if (reg == kX86Esp && popped != 0u) return StackPointerAfterPop(c, popped);
    return c.b->ReadSlot(X86GprDisp(reg));
}

Ref EffectiveAddress(X86IrContext& c, uint32_t popped) {
    cerfir::Builder&     b  = *c.b;
    const X86MemOperand& m  = c.d->mem;
    Ref                  ea = b.Const32(static_cast<uint32_t>(m.disp));
    if (m.base != kX86NoReg) ea = b.Op2(Op::kAdd, AddressRegister(c, m.base, popped), ea);
    if (m.index != kX86NoReg) {
        Ref index = AddressRegister(c, m.index, popped);
        if (m.scale != 0u) index = b.Op2(Op::kShl, index, b.Const32(m.scale));
        ea = b.Op2(Op::kAdd, ea, index);
    }
    if (c.d->address_size == 2u) ea = b.Op2(Op::kAnd, ea, b.Const32(kX86Offset16Mask));
    return ea;
}

uint32_t MemoryAttribute(X86IrContext& c, uint8_t width) {
    uint32_t         index = 0;
    cerfir::MemAttr& m     = c.b->NewMemAttr(&index);
    m.width_bytes          = width;
    m.sign                 = false;
    m.guest_pc             = c.d->linear;
    return index;
}

}

bool X86IrRejectsAccess(X86IrContext& c, bool write) {
    const X86DecodedInsn& d = *c.d;
    if (d.rm_mem == 0u || !X86SegmentRules::Forbidden(c.code_mode, d.mem.segment, write)) return false;
    c.codegen->EmitUntranslated(c, X86Untranslated::kSegmentProtection);
    return true;
}

Ref X86IrEffectiveAddress(X86IrContext& c) { return EffectiveAddress(c, 0u); }

Ref X86IrMask(X86IrContext& c, Ref value, uint8_t width) {
    if (width == 4u) return value;
    return c.b->Op2(Op::kAnd, value, c.b->Const32(X86SizeMask(width)));
}

Ref X86IrReadReg(X86IrContext& c, uint8_t reg, uint8_t width) {
    cerfir::Builder& b = *c.b;
    if (width == 1u && reg >= kFirstHighByteReg) {
        const Ref word = b.ReadSlot(X86GprDisp(reg - kFirstHighByteReg));
        return X86IrMask(c, b.Op2(Op::kLsr, word, b.Const32(kHighByteShift)), 1u);
    }
    return X86IrMask(c, b.ReadSlot(X86GprDisp(reg)), width);
}

void X86IrWriteReg(X86IrContext& c, uint8_t reg, uint8_t width, Ref value) {
    cerfir::Builder& b = *c.b;
    if (width == 4u) {
        b.SetSlot(X86GprDisp(reg), value);
        return;
    }
    const bool     high  = width == 1u && reg >= kFirstHighByteReg;
    const uint32_t slot  = X86GprDisp(high ? reg - kFirstHighByteReg : reg);
    const uint32_t shift = high ? kHighByteShift : 0u;
    const uint32_t field = X86SizeMask(width) << shift;
    const Ref      kept  = b.Op2(Op::kAnd, b.ReadSlot(slot), b.Const32(~field));
    Ref            put   = X86IrMask(c, value, width);
    if (shift != 0u) put = b.Op2(Op::kShl, put, b.Const32(shift));
    b.SetSlot(slot, b.Op2(Op::kOr, kept, put));
}

Ref X86IrMemLinear(X86IrContext& c, uint8_t width) {
    return CheckedLinear(c, c.d->mem.segment, width, [&c] { return X86IrEffectiveAddress(c); });
}

void X86IrCheckMemAfterPop(X86IrContext& c, uint8_t width, uint32_t popped) {
    CheckLimit(c, EffectiveAddress(c, popped), c.d->mem.segment, width);
}

Ref X86IrMemLinearAfterPop(X86IrContext& c, uint32_t popped) {
    return c.b->Op2(Op::kAdd, c.b->ReadSlot(X86SegBaseDisp(c.d->mem.segment)), EffectiveAddress(c, popped));
}

Ref X86IrStackLinear(X86IrContext& c, uint8_t width) {
    return CheckedLinear(c, kX86Ss, width, [&c] { return StackOffset(c, 0u); });
}

void X86IrCheckStackSlot(X86IrContext& c, uint8_t width, uint32_t below) {
    CheckLimit(c, StackOffset(c, below), kX86Ss, width);
}

Ref X86IrStackSlotLinear(X86IrContext& c, uint32_t below) {
    return c.b->Op2(Op::kAdd, c.b->ReadSlot(X86SegBaseDisp(kX86Ss)), StackOffset(c, below));
}

void X86IrCommitPush(X86IrContext& c, uint32_t bytes) {
    const uint8_t stack = X86IrStackWidth(c);
    X86IrWriteReg(c, kX86Esp, stack, c.b->Op2(Op::kSub, X86IrReadReg(c, kX86Esp, stack), c.b->Const32(bytes)));
}

void X86IrCommitPop(X86IrContext& c, uint32_t bytes) {
    const uint8_t stack = X86IrStackWidth(c);
    X86IrWriteReg(c, kX86Esp, stack, c.b->Op2(Op::kAdd, X86IrReadReg(c, kX86Esp, stack), c.b->Const32(bytes)));
}

uint8_t X86IrStackWidth(const X86IrContext& c) { return (c.code_mode & kX86CodeModeStack32) != 0u ? 4u : 2u; }

void X86IrWriteSegment(X86IrContext& c, uint8_t segment, Ref selector) {
    cerfir::Builder& b = *c.b;
    if (X86IrProtectedNotV86(c)) {
        const cerfir::CallSpec load =
            cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86SegmentLoader::LoadProtected));
        b.Call(load, b.ConstPtr(c.codegen->SegmentLoader()), b.Const32(segment), selector);
        return;
    }
    b.Dup(selector);
    b.SetSlot(X86SegSelectorDisp(segment), selector);
    b.SetSlot(X86SegBaseDisp(segment), b.Op2(Op::kShl, selector, b.Const32(kX86RealModeBaseShift)));
}

void X86IrEndAfterSegmentWrite(X86IrContext& c, uint8_t segment) {
    if (segment == kX86Ss) {
        X86IrBeginInterruptShadow(c);
        return;
    }
    if (!X86IrProtectedNotV86(c)) return;
    c.b->SetSlotConst(X86LipDisp(), c.d->linear + c.d->length);
    X86IrExitIndirect(c);
    c.terminated = true;
}

Ref X86IrLoad(X86IrContext& c, Ref linear, uint8_t width) {
    const uint32_t index = MemoryAttribute(c, width);
    return c.b->Load(Type::kI32, linear, kNoRef, index);
}

void X86IrStore(X86IrContext& c, Ref linear, Ref value, uint8_t width) {
    const uint32_t index = MemoryAttribute(c, width);
    c.b->Store(linear, value, kNoRef, index);
}

Ref X86IrReadRm(X86IrContext& c, Ref* linear, bool keep_linear) {
    const X86DecodedInsn& d = *c.d;
    if (d.rm_mem == 0u) {
        *linear = kNoRef;
        return X86IrReadReg(c, d.rm, d.width);
    }
    *linear = X86IrMemLinear(c, d.width);
    if (keep_linear) c.b->Dup(*linear);
    return X86IrLoad(c, *linear, d.width);
}

void X86IrWriteRm(X86IrContext& c, Ref linear, Ref value) {
    const X86DecodedInsn& d = *c.d;
    if (d.rm_mem == 0u) {
        X86IrWriteReg(c, d.rm, d.width, value);
        return;
    }
    X86IrStore(c, linear, value, d.width);
}

}
