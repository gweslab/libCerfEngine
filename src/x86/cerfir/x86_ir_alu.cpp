#include "../x86_alu_op.h"
#include "x86_ir_flags.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;

struct Operands {
    Ref     dst;
    Ref     src;
    Ref     linear;
    bool    to_reg;
    uint8_t reg;
};

Operands Fetch(X86IrContext& c, bool writes_rm) {
    const X86DecodedInsn& d   = *c.d;
    cerfir::Builder&      b   = *c.b;
    Operands              o{kNoRef, kNoRef, kNoRef, false, 0u};
    const Ref             imm = b.Const32(d.imm & X86SizeMask(d.width));
    switch (d.form) {
    case X86OperandForm::kRmReg:
        o.dst = X86IrReadRm(c, &o.linear, writes_rm);
        o.src = X86IrReadReg(c, d.reg, d.width);
        break;
    case X86OperandForm::kRegRm:
        o.src    = X86IrReadRm(c, &o.linear, false);
        o.dst    = X86IrReadReg(c, d.reg, d.width);
        o.to_reg = true;
        o.reg    = d.reg;
        break;
    case X86OperandForm::kAccImm:
        o.dst    = X86IrReadReg(c, kX86Eax, d.width);
        o.src    = imm;
        o.to_reg = true;
        o.reg    = kX86Eax;
        break;
    default:
        o.dst = X86IrReadRm(c, &o.linear, writes_rm);
        o.src = imm;
        break;
    }
    return o;
}

X86CcKind KindOf(uint8_t op) {
    switch (op) {
    case kX86AluAdd:
        return X86CcKind::kAdd;
    case kX86AluAdc:
        return X86CcKind::kAdc;
    case kX86AluSbb:
        return X86CcKind::kSbb;
    case kX86AluSub:
    case kX86AluCmp:
        return X86CcKind::kSub;
    default:
        return X86CcKind::kLogic;
    }
}

Ref Compute(cerfir::Builder& b, uint8_t op, Ref dst, Ref src, Ref carry) {
    switch (op) {
    case kX86AluAdd:
        return b.Op2(Op::kAdd, dst, src);
    case kX86AluOr:
        return b.Op2(Op::kOr, dst, src);
    case kX86AluAdc:
        return b.Op2(Op::kAdd, b.Op2(Op::kAdd, dst, src), carry);
    case kX86AluSbb:
        return b.Op2(Op::kSub, b.Op2(Op::kSub, dst, src), carry);
    case kX86AluAnd:
        return b.Op2(Op::kAnd, dst, src);
    case kX86AluXor:
        return b.Op2(Op::kXor, dst, src);
    default:
        return b.Op2(Op::kSub, dst, src);
    }
}

}

void X86IrTranslateAlu(X86IrContext& c) {
    const X86DecodedInsn& d     = *c.d;
    const uint8_t         op    = d.sub_op;
    cerfir::Builder&      b     = *c.b;
    const bool            write = op != kX86AluCmp;
    if (X86IrRejectsAccess(c, write && d.form != X86OperandForm::kRegRm)) return;
    const Operands        o     = Fetch(c, write);
    const X86CcKind       kind  = KindOf(op);
    const bool            carry = kind == X86CcKind::kAdc || kind == X86CcKind::kSbb;
    const Ref             cin   = carry ? X86IrCarry(c) : kNoRef;
    if (kind != X86CcKind::kLogic) b.Dup(o.src);
    if (carry) b.Dup(cin);
    const Ref res = X86IrMask(c, Compute(b, op, o.dst, o.src, cin), d.width);
    if (write) {
        b.Dup(res);
        if (o.to_reg) {
            X86IrWriteReg(c, o.reg, d.width, res);
        } else {
            X86IrWriteRm(c, o.linear, res);
        }
    }
    X86IrSetFlags(c, kind, d.width, res, kind == X86CcKind::kLogic ? kNoRef : o.src, cin);
}

void X86IrTranslateTest(X86IrContext& c) {
    if (X86IrRejectsAccess(c, false)) return;
    const Operands o = Fetch(c, false);
    X86IrSetFlags(c, X86CcKind::kLogic, c.d->width, c.b->Op2(Op::kAnd, o.dst, o.src), kNoRef, kNoRef);
}

void X86IrTranslateNeg(X86IrContext& c) {
    if (X86IrRejectsAccess(c, true)) return;
    cerfir::Builder& b      = *c.b;
    Ref              linear = kNoRef;
    const Ref        value  = X86IrReadRm(c, &linear, true);
    b.Dup(value);
    const Ref res = X86IrMask(c, b.Op2(Op::kSub, b.Const32(0u), value), c.d->width);
    b.Dup(res);
    X86IrWriteRm(c, linear, res);
    X86IrSetFlags(c, X86CcKind::kSub, c.d->width, res, value, kNoRef);
}

void X86IrTranslateIncDec(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (X86IrRejectsAccess(c, true)) return;
    const bool inc    = d.sub_op == 0u;
    Ref        linear = kNoRef;
    const Ref  value  = X86IrReadRm(c, &linear, true);
    const Ref  carry  = X86IrCarry(c);
    const Ref  res    = X86IrMask(c, b.Op2(inc ? Op::kAdd : Op::kSub, value, b.Const32(1u)), d.width);
    b.Dup(res);
    X86IrWriteRm(c, linear, res);
    X86IrSetFlags(c, inc ? X86CcKind::kInc : X86CcKind::kDec, d.width, res, kNoRef, carry);
}

void X86IrTranslateNot(X86IrContext& c) {
    if (X86IrRejectsAccess(c, true)) return;
    cerfir::Builder& b      = *c.b;
    Ref              linear = kNoRef;
    const Ref        value  = X86IrReadRm(c, &linear, true);
    X86IrWriteRm(c, linear, b.Op2(Op::kXor, value, b.Const32(~0u)));
}

}
