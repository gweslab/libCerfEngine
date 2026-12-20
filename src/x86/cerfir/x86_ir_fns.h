#pragma once

#include "x86_ir_context.h"

namespace cerfengine {

void X86IrTranslateJmpFarPtr(X86IrContext& c);
void X86IrTranslateJmpRel(X86IrContext& c);
void X86IrTranslateJcc(X86IrContext& c);
void X86IrTranslateXchgAccum(X86IrContext& c);
void X86IrTranslateXchgRm(X86IrContext& c);
void X86IrTranslateFlagOp(X86IrContext& c);
void X86IrTranslateMovRegImm(X86IrContext& c);
void X86IrTranslateMovRm(X86IrContext& c);
void X86IrTranslateMovSreg(X86IrContext& c);
void X86IrTranslateIncDec(X86IrContext& c);
void X86IrTranslateAlu(X86IrContext& c);
void X86IrTranslateTest(X86IrContext& c);
void X86IrTranslatePortIo(X86IrContext& c);
void X86IrTranslateShift(X86IrContext& c);
void X86IrTranslateRet(X86IrContext& c);
void X86IrTranslateDivide(X86IrContext& c);
void X86IrTranslateLea(X86IrContext& c);
void X86IrTranslateDescriptorTableLoad(X86IrContext& c);
void X86IrTranslateMovControl(X86IrContext& c);
void X86IrTranslateLoop(X86IrContext& c);
void X86IrTranslateString(X86IrContext& c);
void X86IrTranslateCallRel(X86IrContext& c);
void X86IrTranslateCallFarPtr(X86IrContext& c);
void X86IrTranslateCallIndirect(X86IrContext& c);
void X86IrTranslateNot(X86IrContext& c);
void X86IrTranslateJmpIndirect(X86IrContext& c);
void X86IrTranslateWbinvd(X86IrContext& c);
void X86IrTranslateCpuid(X86IrContext& c);
void X86IrTranslateMsr(X86IrContext& c);
void X86IrTranslateRsm(X86IrContext& c);
void X86IrTranslateIret(X86IrContext& c);
void X86IrTranslateRdtsc(X86IrContext& c);
void X86IrTranslateMultiply(X86IrContext& c);
void X86IrTranslateFlagStack(X86IrContext& c);
void X86IrTranslateNeg(X86IrContext& c);
void X86IrTranslatePush(X86IrContext& c);
void X86IrTranslatePop(X86IrContext& c);
void X86IrTranslatePushAll(X86IrContext& c);
void X86IrTranslateMovzx(X86IrContext& c);

}
