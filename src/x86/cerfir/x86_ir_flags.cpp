#include "x86_ir_flags.h"

#include "x86_ir_codegen.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;
using Kind = X86IrCond::Kind;

constexpr uint32_t kOverflowToSignShift = 4u;
constexpr uint32_t kWordBits            = 32u;
constexpr uint32_t kCplMask             = 3u;

X86IrCond Value(Ref r) { return X86IrCond{Kind::kRef, r, false}; }
X86IrCond Inverted(Ref r) { return X86IrCond{Kind::kRef, r, true}; }
X86IrCond Constant(bool v) { return X86IrCond{v ? Kind::kTrue : Kind::kFalse, kNoRef, false}; }

Ref NonZero(cerfir::Builder& b, Ref v) { return b.Compare(Op::kCmpNe, v, b.Const32(0u)); }

Ref FlagSet(cerfir::Builder& b, Ref f, uint32_t mask) { return NonZero(b, b.Op2(Op::kAnd, f, b.Const32(mask))); }

Ref SignAligned(cerfir::Builder& b, Ref v, uint32_t bits) {
    return bits == kWordBits ? v : b.Op2(Op::kShl, v, b.Const32(kWordBits - bits));
}

bool Lazy(uint32_t cc_op) { return cc_op != kX86CcOpUnknown && cc_op != kX86CcOpEflags; }

bool LazyCovers(X86CcKind kind, uint8_t base) {
    if (base == kX86CondZero || base == kX86CondSign) return true;
    if (kind == X86CcKind::kLogic) return base != kX86CondParity;
    if (kind == X86CcKind::kSub) {
        return base == kX86CondBelow || base == kX86CondBelowEq || base == kX86CondLess || base == kX86CondLessEq;
    }
    return false;
}

X86IrCond FromEflags(X86IrContext& c, uint8_t base) {
    cerfir::Builder& b = *c.b;
    const Ref        f = X86IrEflags(c);
    switch (base) {
    case kX86CondOverflow:
        return Value(FlagSet(b, f, kX86EflagsOf));
    case kX86CondBelow:
        return Value(FlagSet(b, f, kX86EflagsCf));
    case kX86CondZero:
        return Value(FlagSet(b, f, kX86EflagsZf));
    case kX86CondBelowEq:
        return Value(FlagSet(b, f, kX86EflagsCf | kX86EflagsZf));
    case kX86CondSign:
        return Value(FlagSet(b, f, kX86EflagsSf));
    case kX86CondParity:
        return Value(FlagSet(b, f, kX86EflagsPf));
    default:
        break;
    }
    b.Share(f, base == kX86CondLess ? 2u : 3u);
    const Ref sign_ne_over = b.Op2(Op::kXor, b.Op2(Op::kLsr, f, b.Const32(kOverflowToSignShift)), f);
    if (base == kX86CondLess) return Value(FlagSet(b, sign_ne_over, kX86EflagsSf));
    const Ref less = b.Op2(Op::kAnd, sign_ne_over, b.Const32(kX86EflagsSf));
    return Value(NonZero(b, b.Op2(Op::kOr, less, b.Op2(Op::kAnd, f, b.Const32(kX86EflagsZf)))));
}

X86IrCond FromLazy(X86IrContext& c, uint8_t base) {
    cerfir::Builder& b    = *c.b;
    const X86CcKind  kind = X86CcKindOf(c.cc_op);
    const uint32_t   bits = X86CcBits(c.cc_op);
    const uint8_t    size = static_cast<uint8_t>(bits / 8u);
    if (kind == X86CcKind::kLogic && (base == kX86CondOverflow || base == kX86CondBelow)) return Constant(false);
    const Ref        res  = b.ReadSlot(X86CcDstDisp());
    if (base == kX86CondZero) return Value(b.Compare(Op::kCmpEq, res, b.Const32(0u)));
    if (base == kX86CondSign) return Value(FlagSet(b, res, X86SizeSign(size)));
    if (kind == X86CcKind::kLogic) {
        switch (base) {
        case kX86CondBelowEq:
            return Value(b.Compare(Op::kCmpEq, res, b.Const32(0u)));
        case kX86CondLess:
            return Value(FlagSet(b, res, X86SizeSign(size)));
        default:
            return Value(b.Compare(Op::kCmpLeS, SignAligned(b, res, bits), b.Const32(0u)));
        }
    }
    const Ref src = b.Snapshot(b.ReadSlot(X86CcSrcDisp()));
    b.Dup(src);
    const Ref a = X86IrMask(c, b.Op2(Op::kAdd, res, src), size);
    switch (base) {
    case kX86CondBelow:
        return Value(b.Compare(Op::kCmpLtU, a, src));
    case kX86CondBelowEq:
        return Inverted(b.Compare(Op::kCmpLtU, src, a));
    case kX86CondLess:
        return Value(b.Compare(Op::kCmpLtS, SignAligned(b, a, bits), SignAligned(b, src, bits)));
    default:
        return Value(b.Compare(Op::kCmpLeS, SignAligned(b, a, bits), SignAligned(b, src, bits)));
    }
}

}

void X86IrSetFlags(X86IrContext& c, X86CcKind kind, uint8_t width, Ref res, Ref src, Ref src2) {
    cerfir::Builder& b = *c.b;
    b.SetSlot(X86CcDstDisp(), res);
    if (src != kNoRef) b.SetSlot(X86CcSrcDisp(), src);
    if (src2 != kNoRef) b.SetSlot(X86CcSrc2Disp(), src2);
    const uint32_t op = X86CcOp(kind, width);
    if (c.cc_op == op) return;
    b.SetSlotConst(X86CcOpDisp(), op);
    c.cc_op = op;
}

void X86IrFaultIfCplAboveIopl(X86IrContext& c, X86Untranslated reason) {
    const uint32_t cpl = (c.code_mode >> kX86CodeModeCplShift) & kCplMask;
    if (cpl == 0u) return;
    cerfir::Builder& b    = *c.b;
    const uint32_t   pass = b.NewLabel();
    const Ref        iopl = b.Op2(Op::kAnd, b.ReadSlot(X86EflagsDisp()), b.Const32(kX86EflagsIopl));
    b.Branch(b.Compare(Op::kCmpLtU, iopl, b.Const32(cpl << kX86EflagsIoplShift)), pass, false);
    c.codegen->EmitFault(c, reason, c.d->opcode);
    b.Label(pass);
}

Ref X86IrEflags(X86IrContext& c) {
    cerfir::Builder& b = *c.b;
    if (c.cc_op == kX86CcOpEflags) return b.ReadSlot(X86EflagsDisp());
    const cerfir::CallSpec spec{reinterpret_cast<const void*>(&X86Flags::Materialize), cerfir::CallConv::kCdecl,
                                Type::kI32};
    const Ref f = b.Call(spec, b.ConstPtr(c.state), kNoRef, kNoRef);
    c.cc_op     = kX86CcOpEflags;
    return f;
}

Ref X86IrCarry(X86IrContext& c) {
    cerfir::Builder& b = *c.b;
    if (Lazy(c.cc_op)) {
        const uint8_t size = static_cast<uint8_t>(X86CcBits(c.cc_op) / 8u);
        switch (X86CcKindOf(c.cc_op)) {
        case X86CcKind::kLogic:
            return b.Const32(0u);
        case X86CcKind::kInc:
        case X86CcKind::kDec:
            return b.Op2(Op::kAnd, b.ReadSlot(X86CcSrc2Disp()), b.Const32(kX86EflagsCf));
        case X86CcKind::kAdd:
            return b.Convert(Op::kZeroExtend, Type::kI32,
                             b.Compare(Op::kCmpLtU, b.ReadSlot(X86CcDstDisp()), b.ReadSlot(X86CcSrcDisp())));
        case X86CcKind::kSub: {
            const Ref src = b.Snapshot(b.ReadSlot(X86CcSrcDisp()));
            b.Dup(src);
            const Ref a = X86IrMask(c, b.Op2(Op::kAdd, b.ReadSlot(X86CcDstDisp()), src), size);
            return b.Convert(Op::kZeroExtend, Type::kI32, b.Compare(Op::kCmpLtU, a, src));
        }
        default:
            break;
        }
    }
    return b.Op2(Op::kAnd, X86IrEflags(c), b.Const32(kX86EflagsCf));
}

X86IrCond X86IrCondition(X86IrContext& c, uint8_t cc) {
    const uint8_t base = cc & static_cast<uint8_t>(~kX86CondNegateBit);
    X86IrCond     cond = Lazy(c.cc_op) && LazyCovers(X86CcKindOf(c.cc_op), base) ? FromLazy(c, base) : FromEflags(c, base);
    if ((cc & kX86CondNegateBit) == 0u) return cond;
    if (cond.kind == Kind::kRef) {
        cond.inverted = !cond.inverted;
    } else {
        cond.kind = cond.kind == Kind::kTrue ? Kind::kFalse : Kind::kTrue;
    }
    return cond;
}

}
