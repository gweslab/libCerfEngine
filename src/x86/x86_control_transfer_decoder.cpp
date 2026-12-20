#include "x86_control_transfer_decoder.h"

#include "x86_operand_decoder.h"

namespace cerfengine {

namespace {

constexpr uint8_t kOpRetNearImm = 0xC2u;
constexpr uint8_t kOpRetNear    = 0xC3u;
constexpr uint8_t kOpRetFarImm  = 0xCAu;
constexpr uint8_t kOpRetFar     = 0xCBu;

constexpr uint8_t kGroup5CallNear = 2u;
constexpr uint8_t kGroup5CallFar  = 3u;
constexpr uint8_t kGroup5JmpFar   = 5u;

constexpr uint8_t kClkRelative     = 1u;
constexpr uint8_t kClkJmpFar       = 3u;
constexpr uint8_t kClkCallFar      = 4u;
constexpr uint8_t kClkRetNear      = 2u;
constexpr uint8_t kClkRetNearImm   = 3u;
constexpr uint8_t kClkRetFar       = 4u;
constexpr uint8_t kClkNearIndirect = 2u;
constexpr uint8_t kClkCallFarMem   = 5u;
constexpr uint8_t kClkJmpFarMem    = 4u;
constexpr uint8_t kClkIretReal     = 7u;

}

bool X86ControlTransferDecoder::Relative(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, uint32_t size,
                                         X86DecodedInsn& d) {
    d.kind       = kind;
    d.ends_block = 1u;
    d.cycles     = kClkRelative;
    if (size == 1u) return X86OperandDecoder::ImmSext8(bytes, at, &d.imm);
    uint32_t rel = 0;
    if (!X86OperandDecoder::Imm(bytes, at, size, &rel)) return false;
    d.imm = size == 2u ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(rel))) : rel;
    return true;
}

bool X86ControlTransferDecoder::FarPointer(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind,
                                           X86DecodedInsn& d) {
    uint32_t selector = 0;
    if (!X86OperandDecoder::Imm(bytes, at, d.operand_size, &d.imm)) return false;
    if (!X86OperandDecoder::Imm(bytes, at, 2u, &selector)) return false;
    d.selector   = static_cast<uint16_t>(selector);
    d.kind       = kind;
    d.cycles     = kind == X86InsnKind::kJmpFarPtr ? kClkJmpFar : kClkCallFar;
    d.ends_block = 1u;
    return true;
}

bool X86ControlTransferDecoder::Return(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    const bool far = op == kOpRetFar || op == kOpRetFarImm;
    d.kind         = X86InsnKind::kRet;
    d.sub_op       = far ? 1u : 0u;
    d.ends_block   = 1u;
    d.cycles       = far ? kClkRetFar : (op == kOpRetNearImm ? kClkRetNearImm : kClkRetNear);
    if (op == kOpRetNear || op == kOpRetFar) return true;
    return X86OperandDecoder::Imm(bytes, at, 2u, &d.imm);
}

bool X86ControlTransferDecoder::Indirect(X86DecodedInsn& d) {
    if (d.reg < kGroup5CallNear || d.reg > kGroup5JmpFar) return false;
    const bool far  = d.reg == kGroup5CallFar || d.reg == kGroup5JmpFar;
    const bool call = d.reg == kGroup5CallNear || d.reg == kGroup5CallFar;
    if (far && d.rm_mem == 0u) return false;
    d.kind       = call ? X86InsnKind::kCallIndirect : X86InsnKind::kJmpIndirect;
    d.sub_op     = far ? 1u : 0u;
    d.width      = d.operand_size;
    d.ends_block = 1u;
    d.cycles     = !far ? kClkNearIndirect : (call ? kClkCallFarMem : kClkJmpFarMem);
    return true;
}

void X86ControlTransferDecoder::InterruptReturn(X86DecodedInsn& d) {
    d.kind       = X86InsnKind::kIret;
    d.width      = d.operand_size;
    d.ends_block = 1u;
    d.cycles     = kClkIretReal;
}

}
