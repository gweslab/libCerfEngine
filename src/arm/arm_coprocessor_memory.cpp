#include "arm_coprocessor_memory.h"

#include <cerfengine/arm/arm_cpu.h>
#include <cerfengine/arm/arm_interrupt_channel.h>
#include <cerfengine/arm/arm_mmu.h>
#include <cerfengine/engine.h>
#include "arm_routed_access.h"

namespace cerfengine {

CERFENGINE_REGISTER(ArmCoprocessorMemory);

void ArmCoprocessorMemory::OnReady() {
    ArmCpuStateService::OnReady();
    mmu_     = &engine_.Get<ArmMmu>();
    channel_ = &engine_.Get<ArmInterruptChannel>();
    routed_  = &engine_.Get<ArmRoutedAccess>();
}

ArmCoprocessorMemory::Result ArmCoprocessorMemory::Access(uint32_t pc, uint32_t address, uint8_t* buffer,
                                                          uint32_t bytes, bool is_load, bool may_back_out) {
    uint32_t done = 0;
    if (mmu_->AccessPaged(address, buffer, bytes, is_load, false, &done)) return Result::kMemory;
    if (mmu_->io_pending() && may_back_out && done == 0u && channel_->BackOutForIrq(pc)) {
        mmu_->ClearIoPending();
        return Result::kExit;
    }
    if (!mmu_->io_pending() || !routed_->WideAccess(pc, address + done, bytes - done, buffer + done, is_load)) {
        cpu_->RaiseAbortDataException(pc);
        return Result::kExit;
    }
    return Result::kRouted;
}

bool ArmCoprocessorMemory::LeaveAfterRouted(uint32_t pc) { return channel_->LeaveAfterAccess(pc + 4u); }

}
