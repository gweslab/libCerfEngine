#include "x86_decoder.h"

#include <cerfengine/byte_order.h>
#include <cerfengine/x86/x86_cpu_state.h>

#include "x86_alu_op.h"
#include "x86_control_transfer_decoder.h"
#include "x86_group3_decoder.h"
#include "x86_operand_decoder.h"
#include "x86_prefix_decoder.h"
#include "x86_stack_decoder.h"
#include "x86_system_decoder.h"
#include "x86_string_ops.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86Decoder);

namespace {

constexpr uint8_t kOpEscape      = 0x0Fu;
constexpr uint8_t kOpAluLast     = 0x3Fu;
constexpr uint8_t kOpIncFirst    = 0x40u;
constexpr uint8_t kOpDecLast     = 0x4Fu;
constexpr uint8_t kOpJccFirst    = 0x70u;
constexpr uint8_t kOpJccLast     = 0x7Fu;
constexpr uint8_t kOpGroup1First = 0x80u;
constexpr uint8_t kOpGroup1Last  = 0x83u;
constexpr uint8_t kOpGroup1Iv    = 0x81u;
constexpr uint8_t kOpGroup1Ib    = 0x83u;
constexpr uint8_t kOpTestRm      = 0x84u;
constexpr uint8_t kOpXchgRm      = 0x86u;
constexpr uint8_t kOpMovRmFirst  = 0x88u;
constexpr uint8_t kOpMovRmLast   = 0x8Bu;
constexpr uint8_t kOpMovFromSreg = 0x8Cu;
constexpr uint8_t kOpLea         = 0x8Du;
constexpr uint8_t kOpMovToSreg   = 0x8Eu;
constexpr uint8_t kOpNop         = 0x90u;
constexpr uint8_t kOpXchgLast    = 0x97u;
constexpr uint8_t kOpSahf        = 0x9Eu;
constexpr uint8_t kOpLahf        = 0x9Fu;
constexpr uint8_t kOpTestAcc     = 0xA8u;
constexpr uint8_t kOpMovs        = 0xA4u;
constexpr uint8_t kOpCmps        = 0xA6u;
constexpr uint8_t kOpStos        = 0xAAu;
constexpr uint8_t kOpLods        = 0xACu;
constexpr uint8_t kOpScas        = 0xAEu;
constexpr uint8_t kOpCallFarPtr  = 0x9Au;
constexpr uint8_t kOpCallRel     = 0xE8u;
constexpr uint8_t kStringOpMask  = 0xFEu;
constexpr uint8_t kOpMovImmFirst = 0xB0u;
constexpr uint8_t kOpMovImm8Last = 0xB7u;
constexpr uint8_t kOpMovImmLast  = 0xBFu;
constexpr uint8_t kOpInImm       = 0xE4u;
constexpr uint8_t kOpOutImmLast  = 0xE7u;
constexpr uint8_t kOpJmpRelV     = 0xE9u;
constexpr uint8_t kOpJmpFarPtr   = 0xEAu;
constexpr uint8_t kOpJmpRel8     = 0xEBu;
constexpr uint8_t kOpInDx        = 0xECu;
constexpr uint8_t kOpOutDxLast   = 0xEFu;
constexpr uint8_t kOpCmc         = 0xF5u;
constexpr uint8_t kOpGroup3Byte  = 0xF6u;
constexpr uint8_t kOpGroup3V     = 0xF7u;
constexpr uint8_t kOpGroup4      = 0xFEu;
constexpr uint8_t kOpGroup5      = 0xFFu;
constexpr uint8_t kOpMovMoffs    = 0xA0u;
constexpr uint8_t kMoffsToMemory = 0x02u;
constexpr uint8_t kOpClc         = 0xF8u;
constexpr uint8_t kOpCli         = 0xFAu;
constexpr uint8_t kOpSti         = 0xFBu;
constexpr uint8_t kOpStd         = 0xFDu;
constexpr uint8_t kOpShiftImm    = 0xC0u;
constexpr uint8_t kOpShiftImmV   = 0xC1u;
constexpr uint8_t kOpShiftOne    = 0xD0u;
constexpr uint8_t kOpShiftCl     = 0xD2u;
constexpr uint8_t kOpShiftClV    = 0xD3u;
constexpr uint8_t kOpRetNearImm  = 0xC2u;
constexpr uint8_t kOpRetNear     = 0xC3u;
constexpr uint8_t kOpRetFarImm   = 0xCAu;
constexpr uint8_t kOpRetFar      = 0xCBu;
constexpr uint8_t kOpIret        = 0xCFu;
constexpr uint8_t kOpMovRmImm8   = 0xC6u;
constexpr uint8_t kOpMovRmImmV   = 0xC7u;
constexpr uint8_t kGroup11Mov    = 0u;
constexpr uint8_t kOpLoopFirst   = 0xE0u;
constexpr uint8_t kOpJcxz        = 0xE3u;
constexpr uint8_t kLoopFormMask  = 0x03u;
constexpr uint8_t kClkLoop[]     = {7u, 7u, 5u, 5u};
constexpr uint8_t kOp2JccFirst   = 0x80u;
constexpr uint8_t kOp2JccLast    = 0x8Fu;
constexpr uint8_t kOp2Group7     = 0x01u;
constexpr uint8_t kOp2MovFromCr  = 0x20u;
constexpr uint8_t kOp2MovToCr    = 0x22u;
constexpr uint8_t kOp2MovzxByte  = 0xB6u;
constexpr uint8_t kOp2MovzxWord  = 0xB7u;
constexpr uint8_t kClkMovzx      = 3u;
constexpr uint8_t kGroup5Push    = 6u;

constexpr uint8_t kGroup7Lgdt    = 2u;
constexpr uint8_t kGroup7Lidt    = 3u;
constexpr uint8_t kModrmRegShift = 3u;

constexpr uint8_t kClkLea         = 1u;
constexpr uint8_t kClkTableLoad   = 6u;
constexpr uint8_t kClkMovFromCr   = 4u;
constexpr uint8_t kClkMovToCr[]   = {22u, 0u, 12u, 21u, 14u};
constexpr uint8_t kControlRegLast = 4u;

constexpr uint8_t kAluFormMask   = 0x07u;
constexpr uint8_t kAluFormAccImm = 0x04u;
constexpr uint8_t kAluFormImmEnd = 0x06u;
constexpr uint8_t kOutDirection  = 0x02u;
constexpr uint8_t kRegFieldMask  = 0x07u;
constexpr uint8_t kCcMask        = 0x0Fu;
constexpr uint8_t kSregLast      = kX86Gs;

constexpr uint8_t kClk1        = 1u;
constexpr uint8_t kClkXchg     = 2u;
constexpr uint8_t kClkXchgRm   = 3u;
constexpr uint8_t kClkFlag     = 2u;
constexpr uint8_t kClkCliSti   = 7u;
constexpr uint8_t kClkMovSreg  = 2u;
constexpr uint8_t kClkMovSregM = 3u;
constexpr uint8_t kClkIn       = 4u;
constexpr uint8_t kClkOut      = 9u;
constexpr uint8_t kClkShiftCl  = 4u;
constexpr uint8_t kClkRcCl     = 7u;
constexpr uint8_t kClkRcClMem  = 9u;
constexpr uint8_t kClkRcImm    = 8u;
constexpr uint8_t kClkRcImmMem = 10u;

constexpr uint8_t kGroup4Dec     = 1u;

constexpr uint8_t kShiftRcl      = 2u;
constexpr uint8_t kShiftRcr      = 3u;
constexpr uint8_t kShiftReserved = 6u;

enum class Parse : uint8_t { kDone, kTruncated, kUndecoded };

Parse Done(bool ok) { return ok ? Parse::kDone : Parse::kTruncated; }

Parse Checked(bool ok, const X86DecodedInsn& d) {
    if (!ok) return Parse::kTruncated;
    return d.kind == X86InsnKind::kUndecoded ? Parse::kUndecoded : Parse::kDone;
}


Parse Relative(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, uint32_t size, X86DecodedInsn& d) {
    return Done(X86ControlTransferDecoder::Relative(bytes, at, kind, size, d));
}

Parse Alu(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    const uint8_t form = op & kAluFormMask;
    d.kind             = X86InsnKind::kAlu;
    d.sub_op           = static_cast<uint8_t>(op >> 3);
    d.width            = X86OperandDecoder::Width(op, d);
    if (form >= kAluFormAccImm) {
        d.form   = X86OperandForm::kAccImm;
        d.cycles = kClk1;
        return Done(X86OperandDecoder::Imm(bytes, at, d.width, &d.imm));
    }
    if (!X86OperandDecoder::Modrm(bytes, at, d)) return Parse::kTruncated;
    const bool to_rm = form < 2u;
    d.form           = to_rm ? X86OperandForm::kRmReg : X86OperandForm::kRegRm;
    d.cycles         = X86OperandDecoder::RmCycles(d, to_rm && d.sub_op != kX86AluCmp);
    return Parse::kDone;
}

Parse Group1(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    d.kind  = X86InsnKind::kAlu;
    d.form  = X86OperandForm::kRmImm;
    d.width = op == kOpGroup1Iv || op == kOpGroup1Ib ? d.operand_size : 1u;
    if (!X86OperandDecoder::Modrm(bytes, at, d)) return Parse::kTruncated;
    d.sub_op = d.reg;
    d.cycles = X86OperandDecoder::RmCycles(d, d.sub_op != kX86AluCmp);
    if (op == kOpGroup1Ib) return Done(X86OperandDecoder::ImmSext8(bytes, at, &d.imm));
    return Done(X86OperandDecoder::Imm(bytes, at, op == kOpGroup1Iv ? d.width : 1u, &d.imm));
}

Parse ModrmOnly(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, uint8_t width, X86DecodedInsn& d) {
    d.kind  = kind;
    d.width = width;
    return Done(X86OperandDecoder::Modrm(bytes, at, d));
}

Parse ModrmSized(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, uint8_t op, X86DecodedInsn& d) {
    return ModrmOnly(bytes, at, kind, X86OperandDecoder::Width(op, d), d);
}

Parse MovSreg(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    const bool to_sreg = op == kOpMovToSreg;
    if (ModrmOnly(bytes, at, X86InsnKind::kMovSreg, 2u, d) != Parse::kDone) return Parse::kTruncated;
    if (d.reg > kSregLast || (to_sreg && d.reg == kX86Cs)) return Parse::kUndecoded;
    d.form   = to_sreg ? X86OperandForm::kRegRm : X86OperandForm::kRmReg;
    d.cycles = to_sreg ? (d.rm_mem != 0u ? kClkMovSregM : kClkMovSreg) : kClk1;
    if (!to_sreg && d.rm_mem == 0u) d.width = d.operand_size;
    return Parse::kDone;
}

Parse MovMoffs(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    if (!X86OperandDecoder::Offset(bytes, at, d)) return Parse::kTruncated;
    d.kind   = X86InsnKind::kMovRm;
    d.width  = X86OperandDecoder::Width(op, d);
    d.reg    = kX86Eax;
    d.form   = (op & kMoffsToMemory) != 0u ? X86OperandForm::kRmReg : X86OperandForm::kRegRm;
    d.cycles = kClk1;
    return Parse::kDone;
}

Parse PortIo(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    d.kind       = X86InsnKind::kPortIo;
    d.width      = X86OperandDecoder::Width(op, d);
    d.sub_op     = (op & kOutDirection) != 0u ? 1u : 0u;
    d.cycles     = d.sub_op != 0u ? kClkOut : kClkIn;
    d.ends_block = 1u;
    if (op >= kOpInDx) {
        d.form = X86OperandForm::kPortDx;
        return Parse::kDone;
    }
    d.form = X86OperandForm::kPortImm;
    return Done(X86OperandDecoder::Imm(bytes, at, 1u, &d.imm));
}

Parse Shift(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    if (ModrmSized(bytes, at, X86InsnKind::kShift, op, d) != Parse::kDone) return Parse::kTruncated;
    if (d.reg == kShiftReserved) return Parse::kUndecoded;
    d.sub_op                = d.reg;
    const bool through_cf   = d.reg == kShiftRcl || d.reg == kShiftRcr;
    const bool memory       = d.rm_mem != 0u;
    if (op == kOpShiftCl || op == kOpShiftClV) {
        d.form   = X86OperandForm::kRmCl;
        d.cycles = through_cf ? (memory ? kClkRcClMem : kClkRcCl) : kClkShiftCl;
        return Parse::kDone;
    }
    d.form = X86OperandForm::kRmImm;
    if (op > kOpShiftImmV) {
        d.imm    = 1u;
        d.cycles = X86OperandDecoder::RmCycles(d, true);
        return Parse::kDone;
    }
    d.cycles = through_cf ? (memory ? kClkRcImmMem : kClkRcImm) : X86OperandDecoder::RmCycles(d, true);
    return Done(X86OperandDecoder::Imm(bytes, at, 1u, &d.imm));
}

Parse String(uint8_t op, X86DecodedInsn& d) {
    X86StringOps::Operation operation = X86StringOps::Operation::kScan;
    switch (op & kStringOpMask) {
    case kOpMovs: operation = X86StringOps::Operation::kMove; break;
    case kOpCmps: operation = X86StringOps::Operation::kCompare; break;
    case kOpStos: operation = X86StringOps::Operation::kStore; break;
    case kOpLods: operation = X86StringOps::Operation::kLoad; break;
    default: break;
    }
    d.kind   = X86InsnKind::kString;
    d.sub_op = static_cast<uint8_t>(operation);
    d.width  = X86OperandDecoder::Width(op, d);
    d.cycles = X86StringOps::BaseCycles(operation, d.repeat != 0u);
    return Parse::kDone;
}

Parse DescriptorTableLoad(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d) {
    if (ModrmOnly(bytes, at, X86InsnKind::kDescriptorTableLoad, 0u, d) != Parse::kDone) return Parse::kTruncated;
    if ((d.reg != kGroup7Lgdt && d.reg != kGroup7Lidt) || d.rm_mem == 0u) return Parse::kUndecoded;
    d.sub_op = d.reg;
    d.cycles = kClkTableLoad;
    return Parse::kDone;
}

Parse MovControl(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    if (at >= bytes.count) return Parse::kTruncated;
    const uint8_t modrm = bytes.b[at++];
    d.kind              = X86InsnKind::kMovControl;
    d.sub_op            = op;
    d.reg               = static_cast<uint8_t>((modrm >> kModrmRegShift) & kRegFieldMask);
    d.rm                = static_cast<uint8_t>(modrm & kRegFieldMask);
    d.width             = 4u;
    if (d.reg == 1u || d.reg > kControlRegLast) return Parse::kUndecoded;
    d.cycles = op == kOp2MovFromCr ? kClkMovFromCr : kClkMovToCr[d.reg];
    return Parse::kDone;
}

Parse TwoByte(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d) {
    if (at >= bytes.count) return Parse::kTruncated;
    const uint8_t op = bytes.b[at++];
    d.two_byte       = 1u;
    d.opcode         = op;
    if (op == kOp2Group7) return DescriptorTableLoad(bytes, at, d);
    if (op == kOp2MovFromCr || op == kOp2MovToCr) return MovControl(bytes, at, op, d);
    if (X86SystemDecoder::HandlesTwoByte(op)) {
        X86SystemDecoder::TwoByte(op, d);
        return Parse::kDone;
    }
    if (X86StackDecoder::HandlesTwoByte(op)) {
        X86StackDecoder::TwoByte(op, d);
        return Parse::kDone;
    }
    if (op == kOp2MovzxByte || op == kOp2MovzxWord) {
        d.form   = X86OperandForm::kRegRm;
        d.cycles = kClkMovzx;
        return ModrmOnly(bytes, at, X86InsnKind::kMovzx, op == kOp2MovzxByte ? 1u : 2u, d);
    }
    if (op < kOp2JccFirst || op > kOp2JccLast) return Parse::kUndecoded;
    d.sub_op = op & kCcMask;
    return Relative(bytes, at, X86InsnKind::kJcc, d.operand_size, d);
}

Parse OneByte(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    if (op <= kOpAluLast && (op & kAluFormMask) < kAluFormImmEnd) return Alu(bytes, at, op, d);
    if (X86StackDecoder::Handles(op)) return Checked(X86StackDecoder::OneByte(bytes, at, op, d), d);
    if (op >= kOpIncFirst && op <= kOpDecLast) {
        d.kind   = X86InsnKind::kIncDec;
        d.sub_op = (op >> 3) & 1u;
        d.rm     = op & kRegFieldMask;
        d.width  = d.operand_size;
        d.cycles = kClk1;
        return Parse::kDone;
    }
    if (op >= kOpJccFirst && op <= kOpJccLast) {
        d.sub_op = op & kCcMask;
        return Relative(bytes, at, X86InsnKind::kJcc, 1u, d);
    }
    if (op >= kOpGroup1First && op <= kOpGroup1Last) return Group1(bytes, at, op, d);
    if (op >= kOpLoopFirst && op <= kOpJcxz) {
        d.sub_op           = op & kLoopFormMask;
        const Parse parsed = Relative(bytes, at, X86InsnKind::kLoop, 1u, d);
        d.cycles           = kClkLoop[d.sub_op];
        return parsed;
    }
    if (op >= kOpMovRmFirst && op <= kOpMovRmLast) {
        if (ModrmSized(bytes, at, X86InsnKind::kMovRm, op, d) != Parse::kDone) return Parse::kTruncated;
        d.form   = (op & 2u) != 0u ? X86OperandForm::kRegRm : X86OperandForm::kRmReg;
        d.cycles = kClk1;
        return Parse::kDone;
    }
    if (op >= kOpNop && op <= kOpXchgLast) {
        d.kind   = X86InsnKind::kXchgAccum;
        d.reg    = op & kRegFieldMask;
        d.width  = d.operand_size;
        d.cycles = op == kOpNop ? kClk1 : kClkXchg;
        return Parse::kDone;
    }
    if (op >= kOpMovImmFirst && op <= kOpMovImmLast) {
        d.kind   = X86InsnKind::kMovRegImm;
        d.reg    = op & kRegFieldMask;
        d.width  = op <= kOpMovImm8Last ? 1u : d.operand_size;
        d.cycles = kClk1;
        return Done(X86OperandDecoder::Imm(bytes, at, d.width, &d.imm));
    }
    if ((op >= kOpInImm && op <= kOpOutImmLast) || (op >= kOpInDx && op <= kOpOutDxLast)) {
        return PortIo(bytes, at, op, d);
    }
    if (op == kOpCmc || (op >= kOpClc && op <= kOpStd) || op == kOpSahf || op == kOpLahf) {
        d.kind   = X86InsnKind::kFlagOp;
        d.sub_op = op;
        d.cycles = op == kOpCli || op == kOpSti ? kClkCliSti : kClkFlag;
        return Parse::kDone;
    }
    if (op == kOpShiftImm || op == kOpShiftImmV || (op >= kOpShiftOne && op <= kOpShiftClV)) {
        return Shift(bytes, at, op, d);
    }
    switch (op) {
    case kOpEscape:
        return TwoByte(bytes, at, d);
    case kOpTestRm:
    case kOpTestRm + 1u:
        if (ModrmSized(bytes, at, X86InsnKind::kTest, op, d) != Parse::kDone) return Parse::kTruncated;
        d.form   = X86OperandForm::kRmReg;
        d.cycles = X86OperandDecoder::RmCycles(d, false);
        return Parse::kDone;
    case kOpXchgRm:
    case kOpXchgRm + 1u:
        if (ModrmSized(bytes, at, X86InsnKind::kXchgRm, op, d) != Parse::kDone) return Parse::kTruncated;
        d.cycles = kClkXchgRm;
        return Parse::kDone;
    case kOpMovFromSreg:
    case kOpMovToSreg:
        return MovSreg(bytes, at, op, d);
    case kOpLea:
        if (ModrmOnly(bytes, at, X86InsnKind::kLea, d.operand_size, d) != Parse::kDone) return Parse::kTruncated;
        d.cycles = kClkLea;
        return d.rm_mem != 0u ? Parse::kDone : Parse::kUndecoded;
    case kOpTestAcc:
    case kOpTestAcc + 1u:
        d.kind   = X86InsnKind::kTest;
        d.form   = X86OperandForm::kAccImm;
        d.width  = X86OperandDecoder::Width(op, d);
        d.cycles = kClk1;
        return Done(X86OperandDecoder::Imm(bytes, at, d.width, &d.imm));
    case kOpMovs:
    case kOpMovs + 1u:
    case kOpCmps:
    case kOpCmps + 1u:
    case kOpStos:
    case kOpStos + 1u:
    case kOpLods:
    case kOpLods + 1u:
    case kOpScas:
    case kOpScas + 1u:
        return String(op, d);
    case kOpCallRel:
        return Relative(bytes, at, X86InsnKind::kCallRel, d.operand_size, d);
    case kOpJmpRelV:
        return Relative(bytes, at, X86InsnKind::kJmpRel, d.operand_size, d);
    case kOpJmpRel8:
        return Relative(bytes, at, X86InsnKind::kJmpRel, 1u, d);
    case kOpJmpFarPtr:
        return Done(X86ControlTransferDecoder::FarPointer(bytes, at, X86InsnKind::kJmpFarPtr, d));
    case kOpCallFarPtr:
        return Done(X86ControlTransferDecoder::FarPointer(bytes, at, X86InsnKind::kCallFarPtr, d));
    case kOpGroup3Byte:
    case kOpGroup3V:
        return Checked(X86Group3Decoder::Decode(bytes, at, op, d), d);
    case kOpMovRmImm8:
    case kOpMovRmImmV:
        if (ModrmSized(bytes, at, X86InsnKind::kMovRm, op, d) != Parse::kDone) return Parse::kTruncated;
        if (d.reg != kGroup11Mov) return Parse::kUndecoded;
        d.form   = X86OperandForm::kRmImm;
        d.cycles = kClk1;
        return Done(X86OperandDecoder::Imm(bytes, at, d.width, &d.imm));
    case kOpMovMoffs:
    case kOpMovMoffs + 1u:
    case kOpMovMoffs + 2u:
    case kOpMovMoffs + 3u:
        return MovMoffs(bytes, at, op, d);
    case kOpGroup4:
    case kOpGroup5:
        if (ModrmSized(bytes, at, X86InsnKind::kIncDec, op, d) != Parse::kDone) return Parse::kTruncated;
        if (d.reg <= kGroup4Dec) {
            d.sub_op = d.reg;
            d.cycles = X86OperandDecoder::RmCycles(d, true);
            return Parse::kDone;
        }
        if (op != kOpGroup5) return Parse::kUndecoded;
        if (d.reg == kGroup5Push) {
            X86StackDecoder::PushRm(d);
            return Parse::kDone;
        }
        return X86ControlTransferDecoder::Indirect(d) ? Parse::kDone : Parse::kUndecoded;
    case kOpRetNear:
    case kOpRetNearImm:
    case kOpRetFar:
    case kOpRetFarImm:
        return Done(X86ControlTransferDecoder::Return(bytes, at, op, d));
    case kOpIret:
        X86ControlTransferDecoder::InterruptReturn(d);
        return Parse::kDone;
    default:
        return Parse::kUndecoded;
    }
}

}

X86DecodedInsn X86Decoder::Decode(const X86InsnBytes& bytes, uint32_t linear, bool code32) const {
    X86DecodedInsn d;
    d.linear       = linear;
    d.operand_size = code32 ? 4u : 2u;
    d.address_size = code32 ? 4u : 2u;
    X86PrefixDecoder prefixes;
    uint32_t         at = 0;
    for (;;) {
        if (at >= bytes.count) {
            d.kind = X86InsnKind::kTruncated;
            return d;
        }
        if (!prefixes.Take(bytes.b[at], d)) break;
        ++at;
    }
    const uint8_t op = bytes.b[at++];
    d.opcode         = op;
    switch (OneByte(bytes, at, op, d)) {
    case Parse::kDone:
        d.length = static_cast<uint8_t>(at);
        return d;
    case Parse::kTruncated:
        d.kind = X86InsnKind::kTruncated;
        return d;
    case Parse::kUndecoded:
        break;
    }
    d.kind   = X86InsnKind::kUndecoded;
    d.length = static_cast<uint8_t>(at);
    return d;
}

}
