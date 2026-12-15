#include "arm_iwmmxt.h"

#include <cerfengine/arm/arm_cpu.h>
#include <cerfengine/arm/arm_mmu.h>
#include <cerfengine/arm/cpu_state.h>
#include <cerfengine/engine.h>
#include "arm_coprocessor_memory.h"
#include "arm_iwmmxt_lanes.h"

#include <cstring>

namespace cerfengine {

CERFENGINE_REGISTER(ArmIwmmxt);

namespace {

constexpr uint32_t kWcid  = 0u;
constexpr uint32_t kWcon  = 1u;
constexpr uint32_t kWcssf = 2u;
constexpr uint32_t kWcasf = 3u;
constexpr uint32_t kWcgr0 = 8u;

constexpr uint32_t kWconCup = 1u << 0;
constexpr uint32_t kWconMup = 1u << 1;

constexpr uint32_t kShiftCountMask = 0xFFu;
constexpr uint32_t kShiftKindMask  = 0x3u;
constexpr uint32_t kShiftFromWcgr  = 1u << 2;

uint32_t LaneBits(uint32_t size) { return 8u << size; }

}

void ArmIwmmxt::OnReady() {
    ArmCpuStateService::OnReady();
    mmu_    = &engine_.Get<ArmMmu>();
    memory_ = &engine_.Get<ArmCoprocessorMemory>();
    wcid_   = engine_.GetSetup().arm.wcid;
}

bool ArmIwmmxt::ControlRegisterExists(uint32_t index) {
    return index <= kWcasf || (index >= kWcgr0 && index < kWcgr0 + 4u);
}

void ArmIwmmxt::WriteControl(uint32_t index, uint32_t value) {
    switch (index) {
    case kWcid:
    case kWcasf: return;
    case kWcon: state_->xscale_cp1[kWcon] = (state_->xscale_cp1[kWcon] | kWconCup) & ~value; return;
    case kWcssf: state_->xscale_cp1[kWcssf] &= ~value; return;
    default:
        state_->xscale_cp1[kWcon] |= kWconCup;
        state_->xscale_cp1[index] = value;
        return;
    }
}

void CERFENGINE_CDECL ArmIwmmxt::ControlWriteHelper(ArmIwmmxt* self, uint32_t index, uint32_t rd, uint32_t pc_read) {
    self->WriteControl(index, rd == 15u ? pc_read : self->state_->gprs[rd]);
}

void ArmIwmmxt::SetData(uint32_t index, uint64_t value) {
    state_->xscale_cp0[index] = value;
    state_->xscale_cp1[kWcon] |= kWconMup;
}

void ArmIwmmxt::SetArithmeticFlags(uint32_t flags) {
    state_->xscale_cp1[kWcasf] = flags;
    state_->xscale_cp1[kWcon] |= kWconCup;
}

void ArmIwmmxt::AddSaturation(uint32_t bits) {
    state_->xscale_cp1[kWcssf] |= bits;
    state_->xscale_cp1[kWcon] |= kWconCup;
}

uint32_t ArmIwmmxt::ShiftCount(uint32_t wrm, uint32_t mode, uint32_t lane_bits) const {
    const uint32_t raw = (mode & kShiftFromWcgr) != 0u ? state_->xscale_cp1[wrm]
                                                       : static_cast<uint32_t>(state_->xscale_cp0[wrm]);
    const uint32_t kind = mode & kShiftKindMask;
    return raw & (kind == kIwmmxtRotateRight ? lane_bits - 1u : kShiftCountMask);
}

void ArmIwmmxt::MultiplyAccumulateCore(uint32_t wrd, uint32_t rm, uint32_t rs, uint32_t mode, uint32_t imm) {
    const uint32_t a   = state_->gprs[rm];
    const uint32_t b   = state_->gprs[rs];
    const auto     low = [](uint32_t v) { return static_cast<int64_t>(static_cast<int16_t>(v & 0xFFFFu)); };
    const auto     top = [](uint32_t v) { return static_cast<int64_t>(static_cast<int16_t>(v >> 16)); };
    int64_t        add = 0;
    if (mode == 0u) {
        add = static_cast<int64_t>(static_cast<int32_t>(a)) * static_cast<int64_t>(static_cast<int32_t>(b));
    } else if (mode == 1u) {
        add = low(a) * low(b) + top(a) * top(b);
    } else {
        add = ((imm & 1u) != 0u ? top(a) : low(a)) * ((imm & 2u) != 0u ? top(b) : low(b));
    }
    SetData(wrd, state_->xscale_cp0[wrd] + static_cast<uint64_t>(add));
}

void ArmIwmmxt::Operate(uint32_t op, uint32_t wrd, uint32_t wrn, uint32_t wrm, uint32_t size, uint32_t mode,
                        uint32_t imm) {
    const uint64_t a    = state_->xscale_cp0[wrn & 0xFu];
    const uint64_t b    = state_->xscale_cp0[wrm & 0xFu];
    const uint32_t bits = LaneBits(size);
    switch (op) {
    case kLogic: {
        const uint64_t r = mode == 0u ? (a | b) : mode == 1u ? (a ^ b) : mode == 2u ? (a & b) : (a & ~b);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, 64u));
        return;
    }
    case kMultiplyAdd: SetData(wrd, IwmmxtMultiplyAdd(a, b, mode != 0u)); return;
    case kUnpackInterleave: {
        const uint64_t r = IwmmxtUnpackInterleave(a, b, bits, mode != 0u);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, bits));
        return;
    }
    case kSumAbsoluteDifferences: {
        const uint64_t base = (mode & 1u) != 0u ? 0u : (state_->xscale_cp0[wrd] & 0xFFFFFFFFull);
        SetData(wrd, IwmmxtSumAbsoluteDifferences(a, b, bits) + base);
        return;
    }
    case kMultiply: SetData(wrd, IwmmxtMultiply(a, b, (mode & 1u) != 0u, (mode & 2u) != 0u)); return;
    case kMultiplyAccumulate: {
        const uint64_t base = (mode & 2u) != 0u ? 0u : state_->xscale_cp0[wrd];
        SetData(wrd, base + IwmmxtMultiplyAccumulate(a, b, (mode & 1u) != 0u));
        return;
    }
    case kCompare: {
        const uint64_t r = IwmmxtCompare(a, b, bits, (mode & 1u) != 0u, (mode & 2u) != 0u);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, bits));
        return;
    }
    case kAverage: {
        const uint64_t r = IwmmxtAverage(a, b, bits, mode != 0u);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtZeroFlags(r, bits));
        return;
    }
    case kAlign: {
        const uint32_t bytes = mode == 0u ? imm : state_->xscale_cp1[kWcgr0 + imm] & 7u;
        SetData(wrd, IwmmxtAlign(a, b, bytes));
        return;
    }
    case kInsert: SetData(wrd, IwmmxtInsert(state_->xscale_cp0[wrd], state_->gprs[wrn], bits, imm)); return;
    case kExtract: state_->gprs[wrd] = IwmmxtExtract(a, bits, imm, mode != 0u); return;
    case kBroadcast: SetData(wrd, IwmmxtBroadcast(state_->gprs[wrn], bits)); return;
    case kAccumulateLanes: SetData(wrd, IwmmxtAccumulateLanes(a, bits)); return;
    case kMoveMask: state_->gprs[wrd] = IwmmxtMostSignificantBits(a, bits); return;
    case kUnpackExtend: {
        const uint64_t r = IwmmxtUnpackExtend(a, bits, (mode & 1u) != 0u, (mode & 2u) != 0u);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, 2u * bits));
        return;
    }
    case kShift: {
        const uint64_t r = IwmmxtShift(a, ShiftCount(wrm, mode, bits), bits, mode & kShiftKindMask);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, bits));
        return;
    }
    case kMinMax: {
        const uint64_t r = IwmmxtMinMax(a, b, bits, (mode & 1u) != 0u, (mode & 2u) != 0u);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, bits));
        return;
    }
    case kAddSub: {
        const IwmmxtResult r = IwmmxtAddSub(a, b, bits, static_cast<IwmmxtSaturation>(imm), mode != 0u);
        SetData(wrd, r.value);
        SetArithmeticFlags(r.flags);
        if (r.saturation != 0u) AddSaturation(r.saturation);
        return;
    }
    case kShuffle: {
        const uint64_t r = IwmmxtShuffleHalfwords(a, imm);
        SetData(wrd, r);
        SetArithmeticFlags(IwmmxtLaneFlags(r, 16u));
        return;
    }
    case kPack: {
        const IwmmxtResult r = IwmmxtPack(a, b, bits, mode != 0u);
        SetData(wrd, r.value);
        SetArithmeticFlags(r.flags);
        if (r.saturation != 0u) AddSaturation(r.saturation);
        return;
    }
    default: MultiplyAccumulateCore(wrd, wrn, wrm, mode, imm); return;
    }
}

void CERFENGINE_CDECL ArmIwmmxt::OperateHelper(ArmIwmmxt* self, uint32_t op, uint32_t wrd, uint32_t wrn,
                                               uint32_t wrm, uint32_t size, uint32_t mode, uint32_t imm) {
    self->Operate(op, wrd, wrn, wrm, size, mode, imm);
}

bool ArmIwmmxt::AlignAddress(uint32_t& address, uint32_t bytes, bool is_write) {
    if (bytes == 1u) return false;
    if (bytes >= 4u) return mmu_->AlignMultiWordOrFault(address, is_write);
    if ((address & 1u) == 0u) return false;
    uint32_t probe = address;
    if (mmu_->AlignMultiWordOrFault(probe, is_write)) return true;
    address &= ~1u;
    return false;
}

uint32_t ArmIwmmxt::Transfer(uint32_t pc, uint32_t pc_read, uint32_t rn, uint32_t reg, int32_t offset,
                             uint32_t flags) {
    const bool     is_load = (flags & kTransferLoad) != 0u;
    const bool     control = (flags & kTransferControl) != 0u;
    const uint32_t bytes   = 1u << (flags >> kTransferSizeShift);
    const uint32_t base    = rn == 15u ? (pc_read & ~3u) : state_->gprs[rn];
    const uint32_t moved   = base + static_cast<uint32_t>(offset);
    uint32_t       address = (flags & kTransferPre) != 0u ? moved : base;
    if (AlignAddress(address, bytes, !is_load)) {
        cpu_->RaiseAbortDataException(pc);
        return 1u;
    }
    uint8_t buffer[8] = {};
    if (!is_load) {
        const uint64_t value = !control ? state_->xscale_cp0[reg] : reg == kWcid ? wcid_ : state_->xscale_cp1[reg];
        std::memcpy(buffer, &value, bytes);
    }
    const ArmCoprocessorMemory::Result r = memory_->Access(pc, address, buffer, bytes, is_load, true);
    if (r == ArmCoprocessorMemory::Result::kExit) return 1u;
    if (is_load) {
        uint64_t value = 0u;
        std::memcpy(&value, buffer, bytes);
        if (control)
            WriteControl(reg, static_cast<uint32_t>(value));
        else
            SetData(reg, value);
    }
    if ((flags & kTransferWriteback) != 0u) state_->gprs[rn] = moved;
    return (r == ArmCoprocessorMemory::Result::kRouted && memory_->LeaveAfterRouted(pc)) ? 1u : 0u;
}

uint32_t CERFENGINE_CDECL ArmIwmmxt::TransferHelper(ArmIwmmxt* self, uint32_t pc, uint32_t pc_read, uint32_t rn,
                                                    uint32_t reg, int32_t offset, uint32_t flags) {
    return self->Transfer(pc, pc_read, rn, reg, offset, flags);
}

}
