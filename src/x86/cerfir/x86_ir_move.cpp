#include "x86_ir_codegen.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;

constexpr uint8_t kSegmentWidth      = 2u;
constexpr uint8_t kClkMovSsProtected = 7u;

}

void X86IrTranslateMovRegImm(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    X86IrWriteReg(c, d.reg, d.width, c.b->Const32(d.imm));
}

void X86IrTranslateMovRm(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (X86IrRejectsAccess(c, d.form != X86OperandForm::kRegRm)) return;
    if (d.form == X86OperandForm::kRegRm) {
        Ref       linear = kNoRef;
        const Ref value  = X86IrReadRm(c, &linear, false);
        X86IrWriteReg(c, d.reg, d.width, value);
        return;
    }
    const Ref linear = d.rm_mem != 0u ? X86IrMemLinear(c, d.width) : kNoRef;
    const Ref value  = d.form == X86OperandForm::kRmImm ? c.b->Const32(d.imm) : X86IrReadReg(c, d.reg, d.width);
    X86IrWriteRm(c, linear, value);
}

void X86IrTranslateMovSreg(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    cerfir::Builder&      b = *c.b;
    if (X86IrRejectsAccess(c, d.form != X86OperandForm::kRegRm)) return;
    if (d.form != X86OperandForm::kRegRm) {
        const Ref linear = d.rm_mem != 0u ? X86IrMemLinear(c, kSegmentWidth) : kNoRef;
        X86IrWriteRm(c, linear, b.ReadSlot(X86SegSelectorDisp(d.reg)));
        return;
    }
    Ref       linear   = kNoRef;
    const Ref selector = X86IrReadRm(c, &linear, false);
    X86IrWriteSegment(c, d.reg, selector);
    if (X86IrProtectedNotV86(c) && d.reg == kX86Ss) b.CycleAdd(kClkMovSsProtected - d.cycles);
    X86IrEndAfterSegmentWrite(c, d.reg);
}

void X86IrTranslateMovzx(X86IrContext& c) {
    if (X86IrRejectsAccess(c, false)) return;
    const X86DecodedInsn& d      = *c.d;
    Ref                   linear = kNoRef;
    X86IrWriteReg(c, d.reg, d.operand_size, X86IrReadRm(c, &linear, false));
}

void X86IrTranslateLea(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    X86IrWriteReg(c, d.reg, d.operand_size, X86IrEffectiveAddress(c));
}

void X86IrTranslateXchgAccum(X86IrContext& c) {
    const X86DecodedInsn& d = *c.d;
    if (d.reg == kX86Eax) return;
    const Ref acc   = c.b->Snapshot(X86IrReadReg(c, kX86Eax, d.width));
    const Ref other = c.b->Snapshot(X86IrReadReg(c, d.reg, d.width));
    X86IrWriteReg(c, kX86Eax, d.width, other);
    X86IrWriteReg(c, d.reg, d.width, acc);
}

void X86IrTranslateXchgRm(X86IrContext& c) {
    if (X86IrRejectsAccess(c, true)) return;
    const X86DecodedInsn& d      = *c.d;
    Ref                   linear = kNoRef;
    const Ref             rm     = c.b->Snapshot(X86IrReadRm(c, &linear, true));
    const Ref             reg    = c.b->Snapshot(X86IrReadReg(c, d.reg, d.width));
    X86IrWriteRm(c, linear, reg);
    X86IrWriteReg(c, d.reg, d.width, rm);
}

}
