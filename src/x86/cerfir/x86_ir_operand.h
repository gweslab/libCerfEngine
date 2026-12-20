#pragma once

#include <cstdint>

#include "x86_ir_context.h"

namespace cerfengine {

bool        X86IrRejectsAccess(X86IrContext& c, bool write);
cerfir::Ref X86IrEffectiveAddress(X86IrContext& c);
cerfir::Ref X86IrMask(X86IrContext& c, cerfir::Ref value, uint8_t width);
cerfir::Ref X86IrReadReg(X86IrContext& c, uint8_t reg, uint8_t width);
void        X86IrWriteReg(X86IrContext& c, uint8_t reg, uint8_t width, cerfir::Ref value);
cerfir::Ref X86IrMemLinear(X86IrContext& c, uint8_t width);
void        X86IrCheckMemAfterPop(X86IrContext& c, uint8_t width, uint32_t popped);
cerfir::Ref X86IrMemLinearAfterPop(X86IrContext& c, uint32_t popped);
cerfir::Ref X86IrStackLinear(X86IrContext& c, uint8_t width);
void        X86IrCheckStackSlot(X86IrContext& c, uint8_t width, uint32_t below);
cerfir::Ref X86IrStackSlotLinear(X86IrContext& c, uint32_t below);
void        X86IrCommitPush(X86IrContext& c, uint32_t bytes);
void        X86IrCommitPop(X86IrContext& c, uint32_t bytes);
uint8_t     X86IrStackWidth(const X86IrContext& c);
void        X86IrWriteSegment(X86IrContext& c, uint8_t segment, cerfir::Ref selector);
void        X86IrEndAfterSegmentWrite(X86IrContext& c, uint8_t segment);
cerfir::Ref X86IrLoad(X86IrContext& c, cerfir::Ref linear, uint8_t width);
void        X86IrStore(X86IrContext& c, cerfir::Ref linear, cerfir::Ref value, uint8_t width);
cerfir::Ref X86IrReadRm(X86IrContext& c, cerfir::Ref* linear, bool keep_linear);
void        X86IrWriteRm(X86IrContext& c, cerfir::Ref linear, cerfir::Ref value);

}
