#include "x86_stack_decoder.h"

#include <cerfengine/x86/x86_cpu_state.h>

#include "x86_operand_decoder.h"

namespace cerfengine {

namespace {

constexpr uint8_t kOpSegmentLast   = 0x1Fu;
constexpr uint8_t kOpEscape        = 0x0Fu;
constexpr uint8_t kSegmentOpMask   = 0x06u;
constexpr uint8_t kSegmentShift    = 3u;
constexpr uint8_t kSegmentMask     = 0x03u;
constexpr uint8_t kPopBit          = 0x01u;
constexpr uint8_t kOpPushRegFirst  = 0x50u;
constexpr uint8_t kOpPopRegFirst   = 0x58u;
constexpr uint8_t kOpPopRegLast    = 0x5Fu;
constexpr uint8_t kOpPusha         = 0x60u;
constexpr uint8_t kOpPopa          = 0x61u;
constexpr uint8_t kOpPushImmV      = 0x68u;
constexpr uint8_t kOpPushImm8      = 0x6Au;
constexpr uint8_t kOpPopRm         = 0x8Fu;
constexpr uint8_t kOpPushf         = 0x9Cu;
constexpr uint8_t kOpPopf          = 0x9Du;
constexpr uint8_t kOp2PushFs       = 0xA0u;
constexpr uint8_t kOp2PopFs        = 0xA1u;
constexpr uint8_t kOp2PushGs       = 0xA8u;
constexpr uint8_t kOp2PopGs        = 0xA9u;
constexpr uint8_t kOp2GsBit        = 0x08u;
constexpr uint8_t kRegFieldMask    = 0x07u;
constexpr uint8_t kGroup1aPop      = 0u;

constexpr uint8_t kClkPushReg      = 1u;
constexpr uint8_t kClkPushMem      = 2u;
constexpr uint8_t kClkPushImm      = 1u;
constexpr uint8_t kClkPushSegment  = 1u;
constexpr uint8_t kClkPopReg       = 1u;
constexpr uint8_t kClkPopMem       = 3u;
constexpr uint8_t kClkPopSegment   = 3u;
constexpr uint8_t kClkAll          = 5u;
constexpr uint8_t kClkPushFlags    = 3u;
constexpr uint8_t kClkPopFlags     = 4u;

void Segment(bool pop, uint8_t segment, X86DecodedInsn& d) {
    d.kind   = pop ? X86InsnKind::kPop : X86InsnKind::kPush;
    d.sub_op = kX86StackSegment;
    d.reg    = segment;
    d.width  = d.operand_size;
    d.cycles = pop ? kClkPopSegment : kClkPushSegment;
}

}

bool X86StackDecoder::Handles(uint8_t op) {
    if (op <= kOpSegmentLast) return op != kOpEscape && (op & kSegmentOpMask) == kSegmentOpMask;
    return (op >= kOpPushRegFirst && op <= kOpPopRegLast) || op == kOpPusha || op == kOpPopa || op == kOpPushImmV ||
           op == kOpPushImm8 || op == kOpPopRm || op == kOpPushf || op == kOpPopf;
}

bool X86StackDecoder::HandlesTwoByte(uint8_t op) {
    return op == kOp2PushFs || op == kOp2PopFs || op == kOp2PushGs || op == kOp2PopGs;
}

bool X86StackDecoder::OneByte(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    d.width = d.operand_size;
    if (op <= kOpSegmentLast) {
        Segment((op & kPopBit) != 0u, (op >> kSegmentShift) & kSegmentMask, d);
        return true;
    }
    if (op >= kOpPushRegFirst && op <= kOpPopRegLast) {
        const bool pop = op >= kOpPopRegFirst;
        d.kind         = pop ? X86InsnKind::kPop : X86InsnKind::kPush;
        d.sub_op       = kX86StackRegister;
        d.reg          = op & kRegFieldMask;
        d.cycles       = pop ? kClkPopReg : kClkPushReg;
        return true;
    }
    if (op == kOpPusha || op == kOpPopa) {
        d.kind   = X86InsnKind::kPushAll;
        d.sub_op = op == kOpPusha ? kX86PushAll : kX86PopAll;
        d.cycles = kClkAll;
        return true;
    }
    if (op == kOpPushf || op == kOpPopf) {
        d.kind   = X86InsnKind::kFlagStack;
        d.sub_op = op == kOpPushf ? kX86PushFlags : kX86PopFlags;
        d.cycles = op == kOpPushf ? kClkPushFlags : kClkPopFlags;
        return true;
    }
    if (op == kOpPushImmV || op == kOpPushImm8) {
        d.kind   = X86InsnKind::kPush;
        d.sub_op = kX86StackImmediate;
        d.cycles = kClkPushImm;
        if (op == kOpPushImm8) return X86OperandDecoder::ImmSext8(bytes, at, &d.imm);
        return X86OperandDecoder::Imm(bytes, at, d.operand_size, &d.imm);
    }
    if (!X86OperandDecoder::Modrm(bytes, at, d)) return false;
    d.width  = d.operand_size;
    d.kind   = d.reg == kGroup1aPop ? X86InsnKind::kPop : X86InsnKind::kUndecoded;
    d.sub_op = kX86StackRm;
    d.cycles = d.rm_mem != 0u ? kClkPopMem : kClkPopReg;
    return true;
}

void X86StackDecoder::TwoByte(uint8_t op, X86DecodedInsn& d) {
    const uint8_t segment = static_cast<uint8_t>((op & kOp2GsBit) != 0u ? kX86Gs : kX86Fs);
    Segment(op == kOp2PopFs || op == kOp2PopGs, segment, d);
}

void X86StackDecoder::PushRm(X86DecodedInsn& d) {
    d.kind   = X86InsnKind::kPush;
    d.sub_op = kX86StackRm;
    d.width  = d.operand_size;
    d.cycles = d.rm_mem != 0u ? kClkPushMem : kClkPushReg;
}

}
