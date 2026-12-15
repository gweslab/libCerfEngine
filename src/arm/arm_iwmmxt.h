#pragma once

#include "arm_cpu_state_service.h"

#include <cerfengine/calling_convention.h>
#include <cstdint>

namespace cerfengine {

class ArmCoprocessorMemory;
class ArmMmu;

class ArmIwmmxt : public ArmCpuStateService {
public:
    using ArmCpuStateService::ArmCpuStateService;

    void OnReady() override;

    enum Op : uint32_t {
        kLogic,
        kMultiplyAdd,
        kUnpackInterleave,
        kSumAbsoluteDifferences,
        kMultiply,
        kMultiplyAccumulate,
        kCompare,
        kAverage,
        kAlign,
        kInsert,
        kExtract,
        kBroadcast,
        kAccumulateLanes,
        kMoveMask,
        kUnpackExtend,
        kShift,
        kMinMax,
        kAddSub,
        kShuffle,
        kPack,
        kMultiplyAccumulateCore
    };

    static constexpr uint32_t kTransferLoad      = 1u << 0;
    static constexpr uint32_t kTransferControl   = 1u << 1;
    static constexpr uint32_t kTransferPre       = 1u << 2;
    static constexpr uint32_t kTransferWriteback = 1u << 3;
    static constexpr uint32_t kTransferSizeShift = 4u;

    static bool ControlRegisterExists(uint32_t index);

    uint32_t Transfer(uint32_t pc, uint32_t pc_read, uint32_t rn, uint32_t reg, int32_t offset, uint32_t flags);
    void     Operate(uint32_t op, uint32_t wrd, uint32_t wrn, uint32_t wrm, uint32_t size, uint32_t mode, uint32_t imm);
    void     WriteControl(uint32_t index, uint32_t value);

    static void CERFENGINE_CDECL ControlWriteHelper(ArmIwmmxt* self, uint32_t index, uint32_t rd, uint32_t pc_read);

    static uint32_t CERFENGINE_CDECL TransferHelper(ArmIwmmxt* self, uint32_t pc, uint32_t pc_read, uint32_t rn,
                                                    uint32_t reg, int32_t offset, uint32_t flags);
    static void CERFENGINE_CDECL     OperateHelper(ArmIwmmxt* self, uint32_t op, uint32_t wrd, uint32_t wrn,
                                                   uint32_t wrm, uint32_t size, uint32_t mode, uint32_t imm);

private:
    void     SetData(uint32_t index, uint64_t value);
    void     SetArithmeticFlags(uint32_t flags);
    void     AddSaturation(uint32_t bits);
    uint32_t ShiftCount(uint32_t wrm, uint32_t mode, uint32_t lane_bits) const;
    void     MultiplyAccumulateCore(uint32_t wrd, uint32_t rm, uint32_t rs, uint32_t mode, uint32_t imm);
    bool     AlignAddress(uint32_t& address, uint32_t bytes, bool is_write);

    ArmMmu*               mmu_    = nullptr;
    ArmCoprocessorMemory* memory_ = nullptr;
    uint32_t              wcid_   = 0u;
};

}
