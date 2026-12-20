#include "x86_ir_exit.h"

#include <cstddef>

#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

namespace {

bool Shadowed(const X86IrContext& c) { return (c.code_mode & kX86CodeModeInterruptShadow) != 0u; }

void EndInterruptShadow(X86IrContext& c) {
    cerfir::Builder& b = *c.b;
    b.SetSlotConst(X86StateDisp(offsetof(X86CpuState, interrupt_shadow)), 0u);
    b.SetSlot(X86CodeModeDisp(), b.Op2(cerfir::Op::kAnd, b.ReadSlot(X86CodeModeDisp()),
                                       b.Const32(~kX86CodeModeInterruptShadow)));
}

}

void X86IrExitDirect(X86IrContext& c, uint32_t target, uint16_t chain_slot) {
    if (!Shadowed(c)) {
        c.b->ExitDirect(target, chain_slot, true, true);
        return;
    }
    EndInterruptShadow(c);
    c.b->SetSlotConst(X86LipDisp(), target);
    c.b->ExitDispatcher();
}

void X86IrExitIndirect(X86IrContext& c) {
    if (!Shadowed(c)) {
        c.b->ExitIndirect();
        return;
    }
    EndInterruptShadow(c);
    c.b->ExitDispatcher();
}

void X86IrExitDispatcher(X86IrContext& c) {
    if (Shadowed(c)) EndInterruptShadow(c);
    c.b->ExitDispatcher();
}

void X86IrBeginInterruptShadow(X86IrContext& c) {
    cerfir::Builder& b = *c.b;
    b.SetSlotConst(X86StateDisp(offsetof(X86CpuState, interrupt_shadow)), 1u);
    b.SetSlot(X86CodeModeDisp(),
              b.Op2(cerfir::Op::kOr, b.ReadSlot(X86CodeModeDisp()), b.Const32(kX86CodeModeInterruptShadow)));
    b.SetSlotConst(X86LipDisp(), c.d->linear + c.d->length);
    X86IrExitDispatcher(c);
    c.terminated = true;
}

void X86IrExitIfDispatchNeeded(X86IrContext& c) {
    cerfir::Builder& b     = *c.b;
    const uint32_t   leave = b.NewLabel();
    const uint32_t   stay  = b.NewLabel();
    b.Branch(b.Compare(cerfir::Op::kCmpNe, b.ReadSlot(X86CodeModeDisp()), b.Const32(c.code_mode)), leave, true);
    b.Branch(b.Compare(cerfir::Op::kCmpEq, b.ReadSlot(X86ChainExitDisp()), b.Const32(0u)), stay, true);
    b.Label(leave);
    b.SetSlotConst(X86LipDisp(), c.d->linear + c.d->length);
    X86IrExitIndirect(c);
    b.Label(stay);
}

}
