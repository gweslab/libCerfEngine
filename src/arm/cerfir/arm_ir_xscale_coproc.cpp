#include <cstddef>

#include <cerfengine/arm/cpu_state.h>
#include <cerfengine/engine_setup.h>

#include "../arm_call_plan.h"
#include "../arm_emit_services.h"
#include "../arm_iwmmxt.h"
#include "../arm_unimplemented_halt.h"
#include "../plan/plan_fns.h"
#include "arm_ir_fns.h"

namespace cerfengine {

namespace {

using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;

constexpr uint32_t kWcid  = 0u;
constexpr uint32_t kWcon  = 1u;
constexpr uint32_t kWcasf = 3u;

constexpr uint32_t kWconMup = 1u << 1;

constexpr uint32_t kAccumulatorHighMask = 0xFFu;

constexpr uint32_t kMia   = 0x0u;
constexpr uint32_t kMiaph = 0x8u;
constexpr uint32_t kMiaxy = 0xCu;

uint32_t Cp0Disp(uint32_t index, bool high) {
    return static_cast<uint32_t>(offsetof(ArmCpuState, xscale_cp0) + index * 8u + (high ? 4u : 0u));
}

uint32_t Cp1Disp(uint32_t index) {
    return static_cast<uint32_t>(offsetof(ArmCpuState, xscale_cp1) + index * 4u);
}

Ref Word(ArmIrContext& c, uint32_t disp) { return c.b->GetSlot(Type::kI32, disp); }

void SetWord(ArmIrContext& c, uint32_t disp, Ref value) { c.b->SetSlot(disp, value); }

void OrWcon(ArmIrContext& c, uint32_t bits) {
    SetWord(c, Cp1Disp(kWcon), c.b->Op2(Op::kOr, Word(c, Cp1Disp(kWcon)), c.b->Const32(bits)));
}

void Halt(ArmIrContext& c) {
    ArmIrUnimplementedHalt(c, reinterpret_cast<const void*>(&ArmUnimplementedHalt::InstructionHelper),
                           c.d->raw);
}

bool Gate(ArmIrContext& c) {
    if (ArmIrCoprocessorPermissionCheck(c, true)) return true;
    ArmIrCoprocGate(c, 1u << c.d->cp_num);
    return false;
}

uint32_t DoubleOpcode(const DecodedInsn& d) { return (static_cast<uint32_t>(d.offset) >> 4) & 0xFu; }

uint32_t DoubleCrm(const DecodedInsn& d) { return static_cast<uint32_t>(d.offset) & 0xFu; }

bool UsesPc(const DecodedInsn& d) { return d.crd == ArmGpr::kR15 || d.rn == ArmGpr::kR15; }

void IwmmxtControlWrite(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (!ArmIwmmxt::ControlRegisterExists(d.crn)) {
        ArmIrUndefined(c);
        return;
    }
    ArmIrCallPlan(c, ArmPlannedCall(reinterpret_cast<const void*>(&ArmIwmmxt::ControlWriteHelper),
                                    {ArmCallPlanPointer(c.block->emit->Iwmmxt()), d.crn, d.rd,
                                     ArmPcReadValue(&d, c.block)}));
}

bool IwmmxtControlTransfer(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (d.cp_num != 1u || d.cp_opc != 0u || d.cp != 0u) return false;
    if (d.l != 0u && d.rd == ArmGpr::kR15) return false;
    if (Gate(c)) return true;
    if (d.crm != 0u) {
        ArmIrUndefined(c);
        return true;
    }
    if (d.l == 0u) {
        IwmmxtControlWrite(c);
        return true;
    }
    const Ref value = d.crn == kWcid ? c.b->Const32(c.block->emit->ProcessorConfig()->wcid)
                                     : Word(c, Cp1Disp(d.crn));
    ArmIrWriteGpr(c, d.rd, value);
    return true;
}

constexpr uint32_t kFlagExtract = 3u;
constexpr uint32_t kFlagAnd     = 1u;
constexpr uint32_t kFlagOr      = 2u;

uint32_t FlagNibble(uint32_t index, uint32_t size) { return (index + 1u) * (8u << size) / 2u - 4u; }

bool IwmmxtFlagTransfer(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (d.cp_num != 1u || d.l == 0u || d.rd != ArmGpr::kR15 || d.crn != kWcasf || (d.cp_opc & 1u) != 0u) return false;
    if (d.cp != kFlagExtract && d.cp != kFlagAnd && d.cp != kFlagOr) return false;
    if (Gate(c)) return true;
    const uint32_t size = d.cp_opc >> 1;
    if (size == 3u || (d.cp == kFlagExtract ? (d.crm & 8u) != 0u : d.crm != 0u)) {
        ArmIrUndefined(c);
        return true;
    }
    cerfir::Builder& b    = *c.b;
    const Ref        casf = Word(c, Cp1Disp(kWcasf));
    if (d.cp == kFlagExtract) {
        const Ref nibble = b.Op2(Op::kLsr, casf, b.Const32(FlagNibble(d.crm & (7u >> size), size)));
        ArmIrSetNzcvFromWord(c, b.Op2(Op::kShl, nibble, b.Const32(28u)));
        return true;
    }
    const uint32_t lanes = 8u >> size;
    b.Share(casf, lanes);
    Ref combined = b.Op2(Op::kAnd, b.Op2(Op::kLsr, casf, b.Const32(FlagNibble(0u, size))), b.Const32(0xFu));
    for (uint32_t i = 1; i < lanes; ++i) {
        const Ref nibble = b.Op2(Op::kAnd, b.Op2(Op::kLsr, casf, b.Const32(FlagNibble(i, size))), b.Const32(0xFu));
        combined = b.Op2(d.cp == kFlagAnd ? Op::kAnd : Op::kOr, combined, nibble);
    }
    ArmIrSetNzcvFromWord(c, b.Op2(Op::kShl, combined, b.Const32(28u)));
    return true;
}

bool IwmmxtRegisterOperation(ArmIrContext& c) {
    if (c.d->cp_num > 1u) return false;
    if (Gate(c)) return true;
    ArmIrCallPlan(c, ArmPlanIwmmxtOperation(*c.d, *c.block));
    return true;
}

void Accumulate40(ArmIrContext& c, Ref product) {
    cerfir::Builder& b   = *c.b;
    const Ref        acc = b.Op2(Op::kPair, Word(c, Cp0Disp(0u, false)), Word(c, Cp0Disp(0u, true)));
    const Ref        sum = b.Op2(Op::kAdd, acc, product);
    SetWord(c, Cp0Disp(0u, false), b.Op1(Op::kLo32, sum));
    SetWord(c, Cp0Disp(0u, true), b.Op2(Op::kAnd, b.Op1(Op::kHi32, sum), b.Const32(kAccumulatorHighMask)));
}

Ref HalfProduct(ArmIrContext& c, bool rm_top, bool rs_top) {
    const DecodedInsn& d = *c.d;
    return c.b->Op2(Op::kMulS64, ArmIrSignedHalf(c, ArmIrReadGpr(c, d.crm), rm_top),
                    ArmIrSignedHalf(c, ArmIrReadGpr(c, d.rd), rs_top));
}

bool DspMultiplyAccumulate(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (d.cp_num != 0u || d.l != 0u || d.cp_opc != 1u) return false;
    if (Gate(c)) return true;
    const uint32_t op    = d.crn;
    const bool     known = op == kMia || op == kMiaph || op >= kMiaxy;
    if (!known || d.cp != 0u || d.rd == ArmGpr::kR15 || d.crm == ArmGpr::kR15) {
        Halt(c);
        return true;
    }
    cerfir::Builder& b = *c.b;
    Ref product = cerfir::kNoRef;
    if (op == kMia) {
        product = b.Op2(Op::kMulS64, ArmIrReadGpr(c, d.crm), ArmIrReadGpr(c, d.rd));
    } else if (op == kMiaph) {
        product = b.Op2(Op::kAdd, HalfProduct(c, true, true), HalfProduct(c, false, false));
    } else {
        product = HalfProduct(c, (op & 2u) != 0u, (op & 1u) != 0u);
    }
    Accumulate40(c, product);
    return true;
}

bool IwmmxtRegisterPair(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (d.cp_num > 1u) return false;
    if (Gate(c)) return true;
    if (d.cp_num != 0u || DoubleOpcode(d) != 0u || UsesPc(d)) {
        Halt(c);
        return true;
    }
    const uint32_t wr = DoubleCrm(d);
    if (d.l != 0u) {
        ArmIrWriteGpr(c, d.crd, Word(c, Cp0Disp(wr, false)));
        ArmIrWriteGpr(c, d.rn, Word(c, Cp0Disp(wr, true)));
        return true;
    }
    SetWord(c, Cp0Disp(wr, false), ArmIrReadGpr(c, d.crd));
    SetWord(c, Cp0Disp(wr, true), ArmIrReadGpr(c, d.rn));
    OrWcon(c, kWconMup);
    return true;
}

bool DspAccumulatorAccess(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (d.cp_num != 0u) return false;
    if (Gate(c)) return true;
    if (DoubleOpcode(d) != 0u || DoubleCrm(d) != 0u || UsesPc(d)) {
        Halt(c);
        return true;
    }
    cerfir::Builder& b = *c.b;
    if (d.l != 0u) {
        ArmIrWriteGpr(c, d.crd, Word(c, Cp0Disp(0u, false)));
        const Ref high = b.Convert(Op::kTruncate, Type::kI8, Word(c, Cp0Disp(0u, true)));
        ArmIrWriteGpr(c, d.rn, b.Convert(Op::kSignExtend, Type::kI32, high));
        return true;
    }
    SetWord(c, Cp0Disp(0u, false), ArmIrReadGpr(c, d.crd));
    SetWord(c, Cp0Disp(0u, true), b.Op2(Op::kAnd, ArmIrReadGpr(c, d.rn), b.Const32(kAccumulatorHighMask)));
    return true;
}

}

bool ArmIrIwmmxtCoprocessorData(ArmIrContext& c) {
    const DecodedInsn& d = *c.d;
    if (!c.block->emit->ProcessorConfig()->iwmmxt || d.cp_num > 1u) return false;
    if (Gate(c)) return true;
    ArmIrCallPlan(c, d.kind == ArmInsnKind::kCoprocDataTransfer ? ArmPlanIwmmxtTransfer(d, *c.block)
                                                                : ArmPlanIwmmxtOperation(d, *c.block));
    return true;
}

bool ArmIrXscaleRegisterTransfer(ArmIrContext& c) {
    const ArmFeatures& f = *c.block->emit->ProcessorConfig();
    if (f.iwmmxt) return IwmmxtControlTransfer(c) || IwmmxtFlagTransfer(c) || IwmmxtRegisterOperation(c);
    if (f.xscale_accumulator) return DspMultiplyAccumulate(c);
    return false;
}

bool ArmIrXscaleRegisterTransferDouble(ArmIrContext& c) {
    const ArmFeatures& f = *c.block->emit->ProcessorConfig();
    if (f.iwmmxt) return IwmmxtRegisterPair(c);
    if (f.xscale_accumulator) return DspAccumulatorAccess(c);
    return false;
}

}
