#include "x86_ir_codegen.h"

#include <cstddef>
#include <iterator>
#include <string>

#include <cerfengine/engine_host.h>
#include <cerfengine/isa_block_space.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "../../cerfir/cerfir_builder.h"
#include "../../cerfir/cerfir_verify.h"
#include "../x86_control_registers.h"
#include "../x86_cpu_identification.h"
#include "../x86_eflags_load.h"
#include "../x86_far_return.h"
#include "../x86_far_transfer.h"
#include "../x86_memory_access.h"
#include "../x86_model_specific_registers.h"
#include "../x86_port_io.h"
#include "../x86_real_mode_interrupts.h"
#include "../x86_segment_loader.h"
#include "../x86_string_ops.h"
#include "../x86_system_management.h"
#include "x86_ir_exit.h"
#include "x86_ir_fns.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86IrCodegen);

namespace {

using Translator = void (*)(X86IrContext&);

constexpr Translator kTranslators[] = {
    &X86IrTranslateJmpFarPtr, &X86IrTranslateJmpRel,    &X86IrTranslateJcc,     &X86IrTranslateXchgAccum,
    &X86IrTranslateXchgRm,    &X86IrTranslateFlagOp,    &X86IrTranslateMovRegImm, &X86IrTranslateMovRm,
    &X86IrTranslateMovSreg,   &X86IrTranslateIncDec, &X86IrTranslateAlu,     &X86IrTranslateTest,
    &X86IrTranslatePortIo,    &X86IrTranslateShift,     &X86IrTranslateRet,     &X86IrTranslateDivide,
    &X86IrTranslateLea,       &X86IrTranslateDescriptorTableLoad,                &X86IrTranslateMovControl,
    &X86IrTranslateLoop,      &X86IrTranslateString,    &X86IrTranslateCallRel, &X86IrTranslateCallFarPtr,
    &X86IrTranslateWbinvd,    &X86IrTranslatePush,      &X86IrTranslatePop,     &X86IrTranslatePushAll,
    &X86IrTranslateMovzx,     &X86IrTranslateCallIndirect, &X86IrTranslateJmpIndirect, &X86IrTranslateNot,
    &X86IrTranslateCpuid,     &X86IrTranslateMsr,          &X86IrTranslateMultiply,   &X86IrTranslateFlagStack,
    &X86IrTranslateNeg,       &X86IrTranslateRsm,          &X86IrTranslateIret,       &X86IrTranslateRdtsc,
};

static_assert(std::size(kTranslators) ==
                  static_cast<size_t>(X86InsnKind::kCount) - static_cast<size_t>(kX86FirstTranslatedKind),
              "every translated x86 instruction kind has a translator");

constexpr uint32_t kRepeatPrefixShift = 8u;
constexpr uint32_t kOpcodeMask        = 0xFFu;
constexpr uint32_t kDetailWidthShift  = 8u;

}

void X86IrCodegen::OnReady() {
    host_                = &engine_.Host();
    cpu_                 = &engine_.Get<X86Cpu>();
    cpu_state_           = cpu_->State();
    real_mode_interrupts_ = &engine_.Get<X86RealModeInterrupts>();
    port_io_             = &engine_.Get<X86PortIo>();
    segment_loader_      = &engine_.Get<X86SegmentLoader>();
    control_registers_   = &engine_.Get<X86ControlRegisters>();
    string_ops_          = &engine_.Get<X86StringOps>();
    far_transfer_        = &engine_.Get<X86FarTransfer>();
    far_return_          = &engine_.Get<X86FarReturn>();
    cpu_identification_  = &engine_.Get<X86CpuIdentification>();
    model_specific_registers_ = &engine_.Get<X86ModelSpecificRegisters>();
    eflags_load_         = &engine_.Get<X86EflagsLoad>();
    system_management_   = &engine_.Get<X86SystemManagement>();
    verify_              = engine_.GetSetup().verify_ir;
    model_.cycle_slot    = static_cast<int32_t>(X86StateDisp(offsetof(X86CpuState, guest_cycle_counter)));
    cerfir::ExitModel& e = model_.exits;
    e.chain              = true;
    e.chain_exit_slot    = static_cast<int32_t>(X86StateDisp(offsetof(X86CpuState, chain_exit_request)));
    e.cycle_slot         = model_.cycle_slot;
    e.deadline_slot      = static_cast<int32_t>(X86StateDisp(offsetof(X86CpuState, guest_cycle_deadline)));
    model_.memory        = cerfir::MemoryModelKind::kHelper;
    cerfir::HelperMemoryModel& h = model_.helper;
    for (uint32_t w = 0; w < X86MemoryAccess::kWidthCount; ++w) {
        h.load[kBlockPrivileged][w]  = reinterpret_cast<const void*>(X86MemoryAccess::kLoad[w]);
        h.store[kBlockPrivileged][w] = reinterpret_cast<const void*>(X86MemoryAccess::kStore[w]);
    }
    h.context     = &engine_.Get<X86MemoryAccess>();
    h.store_pc    = true;
    target_.model = &model_;
    block_.SetPcSlot(static_cast<int32_t>(X86LipDisp()));
}

size_t X86IrCodegen::Generate(const X86DecodedInsn* insns, uint32_t count, const X86BlockContext& context,
                              const cerfir::BlockLink* link, uint8_t* code, uint8_t* code_end) {
    target_.link = link;
    block_.Reset();
    lowering_.Begin(block_, code, code_end, target_);
    TranslateBlock(insns, count, context);
    if (verify_) {
        std::string error;
        if (!cerfir::Verify(block_, &error)) {
            engine_.Panic("%s (block at linear 0x%08X)", error.c_str(), insns[0].linear);
        }
    }
    return lowering_.Finish();
}

void CERFENGINE_CDECL X86IrCodegen::TraceDispatchPcHelper(X86IrCodegen* codegen, uint32_t linear) {
    codegen->host_->OnX86PcTrace(linear, codegen->cpu_state_);
}

void X86IrCodegen::EmitContextGuard(cerfir::Builder& b, uint32_t disp, uint32_t expected) {
    const uint32_t    match = b.NewLabel();
    const cerfir::Ref same  = b.Compare(cerfir::Op::kCmpEq, b.ReadSlot(disp), b.Const32(expected));
    b.Branch(same, match, true);
    b.ExitDispatcher();
    b.Label(match);
}

bool X86IrCodegen::PrefixUntranslated(const X86DecodedInsn& d, X86Untranslated* reason) {
    if (d.redundant_prefix != 0u) {
        *reason = X86Untranslated::kRedundantPrefix;
        return true;
    }
    if (d.lock != 0u) {
        *reason = X86Untranslated::kLock;
        return true;
    }
    if (d.repeat != 0u && d.kind != X86InsnKind::kString) {
        *reason = X86Untranslated::kRepeat;
        return true;
    }
    return false;
}

void X86IrCodegen::EmitFault(X86IrContext& c, X86Untranslated reason, uint32_t detail) {
    c.b->CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86IrCodegen::UntranslatedHelper)), 4u,
                   cerfir::CallHostAddress(this), c.d->linear, static_cast<uint32_t>(reason), detail);
    c.b->ExitDispatcher();
}

void X86IrCodegen::EmitUntranslated(X86IrContext& c, X86Untranslated reason) {
    const X86DecodedInsn& d = *c.d;
    EmitFault(c, reason, uint32_t{d.opcode} | (uint32_t{d.repeat} << kRepeatPrefixShift));
    c.terminated = true;
}

void CERFENGINE_CDECL X86IrCodegen::UntranslatedHelper(X86IrCodegen* codegen, uint32_t linear, uint32_t reason,
                                                       uint32_t detail) {
    Engine&        engine = codegen->engine_;
    const uint32_t op     = detail & kOpcodeMask;
    switch (static_cast<X86Untranslated>(reason)) {
    case X86Untranslated::kRedundantPrefix:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: opcode 0x%02X at linear 0x%08X carries two prefixes of one group", op, linear);
    case X86Untranslated::kLock:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: LOCK on opcode 0x%02X at linear 0x%08X raises #UD, which is not modeled", op,
                    linear);
    case X86Untranslated::kRepeat:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: repeat prefix 0x%02X on opcode 0x%02X at linear 0x%08X is not modeled",
                    detail >> kRepeatPrefixShift, op, linear);
    case X86Untranslated::kSegmentLimit:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: %u-byte operand of the instruction at linear 0x%08X lies outside the limit of "
                    "segment %u (#GP/#SS delivery is not modeled)",
                    detail >> kDetailWidthShift, linear, op);
    case X86Untranslated::kPrivileged:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: opcode 0x%02X at linear 0x%08X is privileged at this CPL and raises #GP, whose "
                    "delivery is not modeled",
                    op, linear);
    case X86Untranslated::kIoPrivilege:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: opcode 0x%02X at linear 0x%08X needs the I/O permission bitmap check, which is not "
                    "modeled",
                    op, linear);
    case X86Untranslated::kIoplViolation:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: opcode 0x%02X at linear 0x%08X runs with CPL above IOPL and raises #GP, whose "
                    "delivery is not modeled",
                    op, linear);
    case X86Untranslated::kSegmentProtection:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: opcode 0x%02X at linear 0x%08X accesses a segment whose type forbids the access "
                    "and raises #GP, whose delivery is not modeled",
                    op, linear);
    case X86Untranslated::kDivideError:
        engine.Halt(HaltReason::kUnimplemented,
                    "X86IrCodegen: divide (opcode 0x%02X) at linear 0x%08X raises #DE, whose delivery is not modeled",
                    op, linear);
    }
}

void X86IrCodegen::TranslateBlock(const X86DecodedInsn* insns, uint32_t count, const X86BlockContext& context) {
    cerfir::Builder       b(block_, lowering_, verify_);
    X86IrContext          c{&b, nullptr, this, cpu_state_, context.cs_base, context.code_mode, false, kX86CcOpUnknown};
    const X86DecodedInsn& last   = insns[count - 1u];
    const bool            traced = host_->HasPcTraceIn(insns[0].linear, last.linear);
    EmitContextGuard(b, X86SegBaseDisp(kX86Cs), context.cs_base);
    EmitContextGuard(b, X86CodeModeDisp(), context.code_mode);
    for (uint32_t i = 0; i < count; ++i) {
        const X86DecodedInsn& d = insns[i];
        c.d                     = &d;
        b.SetCallPc(d.linear);
        if (traced && host_->HasPcTrace(d.linear)) {
            b.CallConst(cerfir::CdeclVoidCall(reinterpret_cast<const void*>(&X86IrCodegen::TraceDispatchPcHelper)),
                        2u, cerfir::CallHostAddress(this), d.linear, 0u, 0u);
        }
        b.CycleAdd(d.cycles);
        X86Untranslated reason{};
        if (PrefixUntranslated(d, &reason)) {
            EmitUntranslated(c, reason);
            return;
        }
        kTranslators[static_cast<size_t>(d.kind) - static_cast<size_t>(kX86FirstTranslatedKind)](c);
        if (c.terminated) return;
        if (d.ends_block != 0u) {
            X86IrExitDirect(c, d.linear + d.length, 0u);
            return;
        }
    }
    X86IrExitDirect(c, last.linear + last.length, 0u);
}

}
