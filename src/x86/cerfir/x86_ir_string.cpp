#include "../x86_prefix_decoder.h"
#include "../x86_string_ops.h"
#include "x86_ir_codegen.h"
#include "x86_ir_exit.h"
#include "x86_ir_fns.h"

namespace cerfengine {

namespace {

bool Compares(X86StringOps::Operation op) {
    return op == X86StringOps::Operation::kScan || op == X86StringOps::Operation::kCompare;
}

X86StringOps::Repeat RepeatOf(const X86DecodedInsn& d, X86StringOps::Operation op) {
    if (d.repeat == 0u) return X86StringOps::Repeat::kNone;
    if (!Compares(op)) return X86StringOps::Repeat::kCount;
    return d.repeat == X86PrefixDecoder::kRep ? X86StringOps::Repeat::kWhileEqual
                                              : X86StringOps::Repeat::kWhileNotEqual;
}

}

void X86IrTranslateString(X86IrContext& c) {
    const X86DecodedInsn& d  = *c.d;
    const auto            op = static_cast<X86StringOps::Operation>(d.sub_op);
    if (!Compares(op) && d.repeat == X86PrefixDecoder::kRepne) {
        c.codegen->EmitUntranslated(c, X86Untranslated::kRepeat);
        return;
    }
    const uint32_t         source = d.segment == kX86NoSegmentOverride ? static_cast<uint32_t>(kX86Ds) : d.segment;
    cerfir::Builder&       b      = *c.b;
    const uint32_t         form   = X86StringOps::Form(op, RepeatOf(d, op), d.width, d.address_size, source);
    const cerfir::CallSpec spec{reinterpret_cast<const void*>(&X86StringOps::Run), cerfir::CallConv::kCdecl,
                                cerfir::Type::kI32};
    const cerfir::Ref      status = b.Call(spec, b.ConstPtr(c.codegen->StringOps()), b.Const32(form), cerfir::kNoRef);
    if (Compares(op)) c.cc_op = kX86CcOpUnknown;
    const uint32_t done = b.NewLabel();
    b.Branch(b.Compare(cerfir::Op::kCmpEq, status, b.Const32(X86StringOps::kDone)), done, true);
    X86IrExitDispatcher(c);
    b.Label(done);
}

}
