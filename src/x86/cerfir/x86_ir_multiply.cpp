#include "../x86_multiply.h"
#include "x86_ir_codegen.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

void X86IrTranslateMultiply(X86IrContext& c) {
    if (X86IrRejectsAccess(c, false)) return;
    cerfir::Builder&  b      = *c.b;
    cerfir::Ref       linear = cerfir::kNoRef;
    const cerfir::Ref value  = X86IrReadRm(c, &linear, false);
    b.Call(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86Multiply::Unsigned)), b.ConstPtr(c.state), value,
           b.Const32(c.d->width));
    c.cc_op = kX86CcOpEflags;
}

}
