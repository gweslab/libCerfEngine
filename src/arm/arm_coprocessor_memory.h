#pragma once

#include "arm_cpu_state_service.h"

#include <cstdint>

namespace cerfengine {

class ArmInterruptChannel;
class ArmMmu;
class ArmRoutedAccess;

class ArmCoprocessorMemory : public ArmCpuStateService {
public:
    using ArmCpuStateService::ArmCpuStateService;

    enum class Result : uint32_t { kMemory, kRouted, kExit };

    void OnReady() override;

    Result Access(uint32_t pc, uint32_t address, uint8_t* buffer, uint32_t bytes, bool is_load, bool may_back_out);
    bool   LeaveAfterRouted(uint32_t pc);

private:
    ArmMmu*              mmu_     = nullptr;
    ArmInterruptChannel* channel_ = nullptr;
    ArmRoutedAccess*     routed_  = nullptr;
};

}
