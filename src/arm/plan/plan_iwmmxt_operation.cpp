#include <cerfengine/arm/block_context.h>

#include "../arm_emit_services.h"
#include "../arm_iwmmxt.h"
#include "../arm_iwmmxt_lanes.h"
#include "plan_fns.h"

namespace cerfengine {

namespace {

struct Fields {
    uint32_t op   = 0u;
    uint32_t wrd  = 0u;
    uint32_t wrn  = 0u;
    uint32_t wrm  = 0u;
    uint32_t size = 0u;
    uint32_t mode = 0u;
    uint32_t imm  = 0u;
};

constexpr uint32_t kShiftFromWcgr = 1u << 2;
constexpr uint32_t kWcgr0         = 8u;
constexpr uint32_t kWcgr3         = 11u;

Fields Triple(uint32_t insn, uint32_t op) {
    Fields f;
    f.op  = op;
    f.wrd = (insn >> 12) & 0xFu;
    f.wrn = (insn >> 16) & 0xFu;
    f.wrm = insn & 0xFu;
    return f;
}

bool MultiplyAccumulateCore(uint32_t insn, Fields& f) {
    const uint32_t sub = (insn >> 16) & 0xFu;
    f.op  = ArmIwmmxt::kMultiplyAccumulateCore;
    f.wrd = (insn >> 5) & 0xFu;
    f.wrn = (insn >> 12) & 0xFu;
    f.wrm = insn & 0xFu;
    if (f.wrn == 15u || f.wrm == 15u) return false;
    if (sub == 0u) return true;
    f.mode = sub == 8u ? 1u : 2u;
    f.imm  = sub & 3u;
    return sub == 8u || sub >= 0xCu;
}

bool LaneTransfer(uint32_t insn, uint32_t low, uint32_t high, Fields& f) {
    const uint32_t size = (insn >> 6) & 3u;
    if (size == 3u) return false;
    f.wrd  = (insn >> 16) & 0xFu;
    f.wrn  = (insn >> 12) & 0xFu;
    f.size = size;
    if (high == 4u) {
        f.op = ArmIwmmxt::kBroadcast;
        return true;
    }
    f.op  = ArmIwmmxt::kInsert;
    f.imm = insn & (7u >> size);
    return high == 6u && (low & 0x2u) == 0u;
}

bool Extract(uint32_t insn, uint32_t high, Fields& f) {
    f      = Triple(insn, ArmIwmmxt::kExtract);
    f.size = high >> 2;
    f.mode = (insn >> 3) & 1u;
    f.imm  = insn & (7u >> f.size);
    return (high & 3u) == 1u && f.size != 3u && f.wrd != 15u;
}

bool Shift(uint32_t insn, uint32_t low, uint32_t high, Fields& f) {
    static constexpr uint32_t kKinds[4] = {kIwmmxtShiftRightArithmetic, kIwmmxtShiftLeft, kIwmmxtShiftRightLogical,
                                           kIwmmxtRotateRight};
    f      = Triple(insn, ArmIwmmxt::kShift);
    f.size = high >> 2;
    f.mode = kKinds[high & 3u];
    if (low == 0x14u) {
        f.mode |= kShiftFromWcgr;
        if (f.wrm < kWcgr0 || f.wrm > kWcgr3) return false;
    }
    return f.size != 0u;
}

bool AddSub(uint32_t insn, uint32_t high, bool subtract, Fields& f) {
    f      = Triple(insn, ArmIwmmxt::kAddSub);
    f.size = high >> 2;
    f.mode = subtract ? 1u : 0u;
    f.imm  = high & 3u;
    return f.size != 3u && f.imm != 2u;
}

bool Decode(uint32_t insn, Fields& f) {
    const uint32_t low  = (insn >> 4) & 0xFFu;
    const uint32_t high = (insn >> 20) & 0xFu;
    const uint32_t size = high >> 2;
    if (high == 2u && (low & 1u) != 0u && low <= 0x1Fu) return MultiplyAccumulateCore(insn, f);
    switch (low) {
    case 0x00u:
        f = Triple(insn, high <= 3u ? ArmIwmmxt::kLogic : ArmIwmmxt::kAverage);
        if (high <= 3u) {
            f.mode = high;
            return true;
        }
        f.size = (high >> 2) & 1u;
        f.mode = high & 1u;
        return high == 8u || high == 9u || high == 0xCu || high == 0xDu;
    case 0x02u:
        f      = Triple(insn, ArmIwmmxt::kAlign);
        f.mode = high >= 8u ? 1u : 0u;
        f.imm  = high >= 8u ? (high & 3u) : (high & 7u);
        return high <= 0xBu;
    case 0x04u:
    case 0x14u: return Shift(insn, low, high, f);
    case 0x06u:
        f      = Triple(insn, ArmIwmmxt::kCompare);
        f.size = size;
        f.mode = (high & 1u) != 0u ? (1u | (((high >> 1) & 1u) << 1)) : 0u;
        return size != 3u && ((high & 1u) != 0u || (high & 3u) == 0u);
    case 0x08u:
        f      = Triple(insn, ArmIwmmxt::kPack);
        f.size = size;
        f.mode = (high >> 1) & 1u;
        return (high & 1u) != 0u && size != 0u;
    case 0x0Cu:
    case 0x0Eu: {
        const bool interleave = (high & 1u) != 0u;
        f      = Triple(insn, interleave ? ArmIwmmxt::kUnpackInterleave : ArmIwmmxt::kUnpackExtend);
        f.size = size;
        f.mode = (low == 0x0Cu ? 1u : 0u) | (interleave ? 0u : (((high >> 1) & 1u) << 1));
        return size != 3u && (!interleave || (high & 3u) == 1u);
    }
    case 0x10u:
        f = Triple(insn, high <= 3u ? ArmIwmmxt::kMultiply : high <= 7u ? ArmIwmmxt::kMultiplyAccumulate
                                                                        : ArmIwmmxt::kMultiplyAdd);
        f.mode = high <= 7u ? (((high >> 1) & 1u) | ((high & 1u) << 1)) : ((high >> 1) & 1u);
        return high <= 7u || high == 8u || high == 0xAu;
    case 0x12u:
        f      = Triple(insn, ArmIwmmxt::kSumAbsoluteDifferences);
        f.size = (high >> 2) & 1u;
        f.mode = high & 1u;
        return high == 0u || high == 1u || high == 4u || high == 5u;
    case 0x16u:
        f      = Triple(insn, ArmIwmmxt::kMinMax);
        f.size = size;
        f.mode = ((high & 1u) == 0u ? 1u : 0u) | (((high >> 1) & 1u) << 1);
        return size != 3u;
    case 0x18u: return AddSub(insn, high, false, f);
    case 0x1Au: return AddSub(insn, high, true, f);
    case 0x1Cu:
        f      = Triple(insn, ArmIwmmxt::kAccumulateLanes);
        f.size = size;
        return (high & 3u) == 0u && size != 3u;
    case 0x1Eu:
        f     = Triple(insn, ArmIwmmxt::kShuffle);
        f.imm = ((insn >> 16) & 0xF0u) | (insn & 0xFu);
        return true;
    case 0x01u:
    case 0x05u:
    case 0x09u:
    case 0x0Du: return (high == 4u || high == 6u) && LaneTransfer(insn, low, high, f);
    case 0x03u:
        f      = Triple(insn, ArmIwmmxt::kMoveMask);
        f.size = size;
        return (high & 3u) == 1u && size != 3u && (insn & 0xFu) == 0u && f.wrd != 15u;
    case 0x07u: return Extract(insn, high, f);
    default: return false;
    }
}

}

ArmCallPlan ArmPlanIwmmxtOperation(const DecodedInsn& d, const BlockContext& ctx) {
    Fields f;
    if (!Decode(d.raw, f)) return ArmUndefinedCallPlan();
    return ArmPlannedCall(reinterpret_cast<const void*>(&ArmIwmmxt::OperateHelper),
                          {ArmCallPlanPointer(ctx.emit->Iwmmxt()), f.op, f.wrd, f.wrn, f.wrm, f.size, f.mode, f.imm});
}

}
