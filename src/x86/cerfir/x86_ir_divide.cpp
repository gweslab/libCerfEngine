#include "../x86_divide.h"
#include "x86_ir_codegen.h"
#include "x86_ir_fns.h"
#include "x86_ir_operand.h"

namespace cerfengine {

void X86IrTranslateDivide(X86IrContext& c) {
    if (X86IrRejectsAccess(c, false)) return;
    const X86DecodedInsn&  d      = *c.d;
    cerfir::Builder&       b      = *c.b;
    cerfir::Ref            linear = cerfir::kNoRef;
    const cerfir::Ref      value  = X86IrReadRm(c, &linear, false);
    const cerfir::CallSpec spec{reinterpret_cast<const void*>(&X86Divide::Unsigned), cerfir::CallConv::kCdecl,
                                cerfir::Type::kI32};
    const cerfir::Ref      status = b.Call(spec, b.ConstPtr(c.state), value, b.Const32(d.width));
    const uint32_t         done   = b.NewLabel();
    b.Branch(b.Compare(cerfir::Op::kCmpEq, status, b.Const32(X86Divide::kDone)), done, true);
    c.codegen->EmitFault(c, X86Untranslated::kDivideError, d.opcode);
    b.Label(done);
    c.cc_op = kX86CcOpEflags;
}

}
