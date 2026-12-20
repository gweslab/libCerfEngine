#include "x86_system_decoder.h"

#include "x86_insn_kind.h"

namespace cerfengine {

namespace {

constexpr uint8_t kOp2Wbinvd = 0x09u;
constexpr uint8_t kOp2Wrmsr  = 0x30u;
constexpr uint8_t kOp2Rdtsc  = 0x31u;
constexpr uint8_t kOp2Rdmsr  = 0x32u;
constexpr uint8_t kOp2Cpuid  = 0xA2u;
constexpr uint8_t kOp2Rsm    = 0xAAu;
constexpr uint8_t kClkCpuid  = 14u;
constexpr uint8_t kClkWrmsr  = 30u;
constexpr uint8_t kClkRdmsr  = 22u;
constexpr uint8_t kClkRsm    = 83u;
constexpr uint8_t kClkRdtsc  = 6u;

}

bool X86SystemDecoder::HandlesTwoByte(uint8_t op) {
    return op == kOp2Wbinvd || op == kOp2Wrmsr || op == kOp2Rdtsc || op == kOp2Rdmsr || op == kOp2Cpuid ||
           op == kOp2Rsm;
}

void X86SystemDecoder::TwoByte(uint8_t op, X86DecodedInsn& d) {
    switch (op) {
    case kOp2Wbinvd:
        d.kind = X86InsnKind::kWbinvd;
        return;
    case kOp2Cpuid:
        d.kind   = X86InsnKind::kCpuid;
        d.cycles = kClkCpuid;
        return;
    case kOp2Rsm:
        d.kind   = X86InsnKind::kRsm;
        d.cycles = kClkRsm;
        return;
    case kOp2Rdtsc:
        d.kind   = X86InsnKind::kRdtsc;
        d.cycles = kClkRdtsc;
        return;
    default:
        d.kind   = X86InsnKind::kMsr;
        d.sub_op = op == kOp2Wrmsr ? 1u : 0u;
        d.cycles = op == kOp2Wrmsr ? kClkWrmsr : kClkRdmsr;
        return;
    }
}

}
