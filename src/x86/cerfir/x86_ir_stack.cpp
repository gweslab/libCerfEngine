#include <cstddef>

#include "../x86_eflags_load.h"
#include "../x86_stack_decoder.h"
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

constexpr uint32_t kSelectorMask       = 0xFFFFu;
constexpr uint32_t kNarrowStackBits    = 0x0000FFFFu;
constexpr uint32_t kWideStackBits      = 0xFFFF0000u;
constexpr uint32_t kGeneralRegisters   = 8u;
constexpr uint8_t  kPushAllOrder[]     = {kX86Eax, kX86Ecx, kX86Edx, kX86Ebx, kX86Esp, kX86Ebp, kX86Esi, kX86Edi};
constexpr uint32_t kPushAllStackSlot   = 4u;
constexpr uint32_t kFlagsWordImage     = 0x0000FFFFu;
constexpr uint32_t kFlagsDwordImage    = 0x00FCFFFFu;
constexpr uint32_t kClkPushFlagsReal   = 4u;
constexpr uint32_t kClkPopFlagsReal    = 6u;

Ref PushSource(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    switch (d.sub_op) {
    case kX86StackRegister:
        return X86IrReadReg(c, d.reg, d.width);
    case kX86StackSegment:
        return c.b->ReadSlot(X86SegSelectorDisp(d.reg));
    case kX86StackImmediate:
        return c.b->Const32(d.imm);
    default: {
        Ref linear = kNoRef;
        return X86IrReadRm(c, &linear, false);
    }
    }
}

void PopMemory(X86IrContext& c) {
    if (X86IrRejectsAccess(c, true)) return;
    const uint8_t size = c.d->width;
    X86IrCheckStackSlot(c, size, 0u);
    X86IrCheckMemAfterPop(c, size, size);
    const Ref value = X86IrLoad(c, X86IrStackSlotLinear(c, 0u), size);
    X86IrStore(c, X86IrMemLinearAfterPop(c, size), value, size);
    X86IrCommitPop(c, size);
}

void CommitPopToLoadedStack(X86IrContext& c, uint8_t size) {
    cerfir::Builder& b    = *c.b;
    const Ref        big  = b.Op2(Op::kAnd, b.ReadSlot(X86SegDisp(kX86Ss, offsetof(X86Segment, attributes))),
                                  b.Const32(kX86SegDefaultBig));
    const Ref        wide = b.Op2(Op::kSub, b.Const32(0u),
                                  b.Convert(Op::kZeroExtend, Type::kI32, b.Compare(Op::kCmpNe, big, b.Const32(0u))));
    const Ref        mask = b.Op2(Op::kOr, b.Op2(Op::kAnd, wide, b.Const32(kWideStackBits)), b.Const32(kNarrowStackBits));
    b.Dup(mask);
    const Ref kept   = b.Op2(Op::kAnd, b.ReadSlot(X86GprDisp(kX86Esp)), b.Op2(Op::kXor, mask, b.Const32(~0u)));
    const Ref raised = b.Op2(Op::kAnd, b.Op2(Op::kAdd, b.ReadSlot(X86GprDisp(kX86Esp)), b.Const32(size)), mask);
    b.SetSlot(X86GprDisp(kX86Esp), b.Op2(Op::kOr, kept, raised));
}

void PopSegment(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    const Ref selector = b.Op2(Op::kAnd, X86IrLoad(c, X86IrStackLinear(c, d.width), d.width), b.Const32(kSelectorMask));
    X86IrWriteSegment(c, d.reg, selector);
    const bool leaves_wide_stack = X86IrProtectedNotV86(c) && d.reg == kX86Ss &&
                                   (c.code_mode & kX86CodeModeStack32) != 0u;
    if (leaves_wide_stack) {
        CommitPopToLoadedStack(c, d.width);
    } else {
        X86IrCommitPop(c, d.width);
    }
    X86IrEndAfterSegmentWrite(c, d.reg);
}

void PushAll(X86IrContext& c, uint8_t size) {
    for (uint32_t i = 0; i < kGeneralRegisters; ++i) X86IrCheckStackSlot(c, size, size * (i + 1u));
    for (uint32_t i = 0; i < kGeneralRegisters; ++i) {
        const Ref value = X86IrReadReg(c, kPushAllOrder[i], size);
        X86IrStore(c, X86IrStackSlotLinear(c, size * (i + 1u)), value, size);
    }
    X86IrCommitPush(c, size * kGeneralRegisters);
}

void PopAll(X86IrContext& c, uint8_t size) {
    for (uint32_t i = 0; i < kGeneralRegisters; ++i) X86IrCheckStackSlot(c, size, 0u - size * i);
    Ref values[kGeneralRegisters];
    for (uint32_t i = 0; i < kGeneralRegisters; ++i) {
        const uint32_t slot = kGeneralRegisters - 1u - i;
        values[i]           = slot == kPushAllStackSlot ? kNoRef : X86IrLoad(c, X86IrStackSlotLinear(c, 0u - size * i), size);
    }
    X86IrCommitPop(c, size * kGeneralRegisters);
    for (uint32_t i = 0; i < kGeneralRegisters; ++i) {
        const uint32_t slot = kGeneralRegisters - 1u - i;
        if (slot != kPushAllStackSlot) X86IrWriteReg(c, kPushAllOrder[slot], size, values[i]);
    }
}

}

void X86IrTranslatePush(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (d.sub_op == kX86StackRm && X86IrRejectsAccess(c, false)) return;
    X86IrCheckStackSlot(c, d.width, d.width);
    const Ref value = PushSource(c);
    X86IrStore(c, X86IrStackSlotLinear(c, d.width), value, d.width);
    X86IrCommitPush(c, d.width);
}

void X86IrTranslatePop(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (d.sub_op == kX86StackSegment) {
        PopSegment(c);
        return;
    }
    if (d.sub_op == kX86StackRm && d.rm_mem != 0u) {
        PopMemory(c);
        return;
    }
    const uint8_t reg   = d.sub_op == kX86StackRm ? d.rm : d.reg;
    const Ref     value = X86IrLoad(c, X86IrStackLinear(c, d.width), d.width);
    X86IrCommitPop(c, d.width);
    X86IrWriteReg(c, reg, d.width, value);
}

void X86IrTranslateFlagStack(X86IrContext& c) {
    const X86DecodedInsn& d    = *c.d;
    cerfir::Builder&      b    = *c.b;
    const uint8_t         size = d.width;
    const bool            push = d.sub_op == kX86PushFlags;
    if ((c.code_mode & kX86CodeModeV86) != 0u) X86IrFaultIfCplAboveIopl(c, X86Untranslated::kIoplViolation);
    if (!X86IrProtectedNotV86(c)) b.CycleAdd((push ? kClkPushFlagsReal : kClkPopFlagsReal) - d.cycles);
    if (push) {
        X86IrCheckStackSlot(c, size, size);
        const Ref image = b.Op2(Op::kAnd, X86IrEflags(c), b.Const32(size == 4u ? kFlagsDwordImage : kFlagsWordImage));
        X86IrStore(c, X86IrStackSlotLinear(c, size), image, size);
        X86IrCommitPush(c, size);
        return;
    }
    const Ref image = X86IrLoad(c, X86IrStackLinear(c, size), size);
    b.Call(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86EflagsLoad::Pop)),
           b.ConstPtr(c.codegen->EflagsLoad()), image, b.Const32(size));
    X86IrCommitPop(c, size);
    c.cc_op = kX86CcOpEflags;
    X86IrExitIfDispatchNeeded(c);
}

void X86IrTranslatePushAll(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (d.sub_op == kX86PushAll) {
        PushAll(c, d.operand_size);
    } else {
        PopAll(c, d.operand_size);
    }
}

}
