#pragma once

#include <cstdint>

#include "x86_ir_context.h"

namespace cerfengine {

void X86IrExitDirect(X86IrContext& c, uint32_t target, uint16_t chain_slot);
void X86IrExitIndirect(X86IrContext& c);
void X86IrExitDispatcher(X86IrContext& c);
void X86IrBeginInterruptShadow(X86IrContext& c);
void X86IrExitIfDispatchNeeded(X86IrContext& c);

}
