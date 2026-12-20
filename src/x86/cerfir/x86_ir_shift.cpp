#include "../x86_rotate.h"
#include "x86_ir_flags.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;

constexpr uint8_t  kGroupShl  = 4u;
constexpr uint8_t  kGroupShr  = 5u;
constexpr uint8_t  kGroupSar  = 7u;
constexpr uint8_t  kGroupRcr  = 3u;
constexpr uint32_t kCountMask = 0x1Fu;
constexpr uint32_t kWordBits  = 32u;

Ref Count(X86IrContext& c) {
    cerfir::Builder& b = *c.b;
    if (c.d->form == X86OperandForm::kRmCl) {
        return b.Op2(Op::kAnd, X86IrReadReg(c, kX86Ecx, 1u), b.Const32(kCountMask));
    }
    return b.Const32(c.d->imm & kCountMask);
}

void Rotate(X86IrContext& c, Ref value, Ref linear) {
    const X86DecodedInsn&  d      = *c.d;
    cerfir::Builder&       b      = *c.b;
    const uint32_t         op_tag = (uint32_t{d.sub_op} << X86Rotate::kOpShift) | (uint32_t{d.width} << X86Rotate::kWidthShift);
    const Ref              packed = b.Op2(Op::kOr, Count(c), b.Const32(op_tag));
    const cerfir::CallSpec spec{reinterpret_cast<const void*>(&X86Rotate::Value), cerfir::CallConv::kCdecl, Type::kI32};
    b.Dup(value);
    b.Dup(packed);
    const Ref res = b.Call(spec, b.ConstPtr(c.state), value, packed);
    X86IrWriteRm(c, linear, res);
    b.Call(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86Rotate::CommitFlags)), b.ConstPtr(c.state), value,
           packed);
    c.cc_op = kX86CcOpEflags;
}

X86CcKind ShiftKind(uint8_t op) {
    if (op == kGroupShl) return X86CcKind::kShl;
    return op == kGroupShr ? X86CcKind::kShr : X86CcKind::kSar;
}

void Shift(X86IrContext& c, Ref value, Ref linear) {
    const X86DecodedInsn& d     = *c.d;
    cerfir::Builder&      b     = *c.b;
    const uint32_t        bits  = uint32_t{d.width} * 8u;
    const Ref             count = Count(c);
    b.Dup(count);
    const Ref less = b.Op2(Op::kSub, count, b.Const32(1u));
    Ref       base = value;
    if (d.sub_op == kGroupSar && bits < kWordBits) {
        const Ref aligned = b.Op2(Op::kShl, value, b.Const32(kWordBits - bits));
        base              = b.Op2(Op::kAsr, aligned, b.Const32(kWordBits - bits));
    }
    b.Dup(base);
    const Op  op  = d.sub_op == kGroupShl ? Op::kShl : d.sub_op == kGroupShr ? Op::kLsr : Op::kAsr;
    const Ref res = X86IrMask(c, b.Op2(op, base, count), d.width);
    const Ref src = X86IrMask(c, b.Op2(op, base, less), d.width);
    b.Dup(res);
    X86IrWriteRm(c, linear, res);
    X86IrSetFlags(c, ShiftKind(d.sub_op), d.width, res, src, kNoRef);
}

void Operate(X86IrContext& c) {
    Ref       linear = kNoRef;
    const Ref value  = X86IrReadRm(c, &linear, true);
    if (c.d->sub_op <= kGroupRcr) {
        Rotate(c, value, linear);
    } else {
        Shift(c, value, linear);
    }
}

}

void X86IrTranslateShift(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (X86IrRejectsAccess(c, true)) return;
    if (d.form == X86OperandForm::kRmCl) {
        const uint32_t skip  = b.NewLabel();
        const Ref      count = b.Op2(Op::kAnd, X86IrReadReg(c, kX86Ecx, 1u), b.Const32(kCountMask));
        b.Branch(b.Compare(Op::kCmpEq, count, b.Const32(0u)), skip, true);
        Operate(c);
        b.Label(skip);
        c.cc_op = kX86CcOpUnknown;
        return;
    }
    if ((d.imm & kCountMask) == 0u) {
        Ref linear = kNoRef;
        b.Drop(X86IrReadRm(c, &linear, false));
        return;
    }
    Operate(c);
}

}
