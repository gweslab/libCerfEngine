#pragma once

#include <cstdint>
#include <optional>

#include "../cacheability.h"
#include "../engine.h"
#include "../physical_memory_host.h"
#include "arm_mmu_state.h"
#include "arm_system_host.h"
#include "cpu_state.h"

namespace cerfengine {

class ArmIdleSkip;
class ArmMmu;
class PhysicalMap;

class ArmTranslator : public cerfengine::EngineService {
public:
    using cerfengine::EngineService::EngineService;

    void OnReady() override;
    bool ShouldRegister() override {
        return engine_.GetSetup().isa == cerfengine::Isa::kArm;
    }

    uint8_t* TranslateRead     (uint32_t va);
    uint8_t* TranslateWrite    (uint32_t va);
    uint8_t* TranslateReadWrite(uint32_t va);
    uint8_t* TranslateExecute  (uint32_t va);

    uint8_t* TranslateUserRead (uint32_t va);
    uint8_t* TranslateUserWrite(uint32_t va);

    uint8_t* TranslateWriteSpan    (uint32_t va, uint32_t bytes);
    uint8_t* TranslateUserWriteSpan(uint32_t va, uint32_t bytes);

    uint32_t LastExecPa() const { return last_exec_pa_; }
    bool     LastExecTracked() const { return last_exec_tracked_; }
    bool     LastExecGlobal() const { return last_exec_global_; }
    bool     LastExecWalked() const { return last_exec_walked_; }

    std::optional<uint8_t*> PeekDataTlb(uint32_t va) const;
    uint8_t* PeekVaToHost(uint32_t va);
    bool     PeekVaToPa(uint32_t va, uint32_t* pa);

private:
    template <ArmMmuAccess kAccess, bool kForceUser = false, bool kSpan = false>
    uint8_t* MapGuestVirtualToHost(uint32_t p, uint32_t span_bytes = 0u);

    template <ArmMmuAccess kAccess>
    uint8_t* ReadAs(uint32_t pa, Cacheability cacheability);

    template <ArmMmuAccess kAccess, bool kSpan>
    void NoteCodeAccess(ArmMmuState& st, uint32_t pa, uint32_t span_bytes);
    template <bool kSpan>
    void NoteStore(uint8_t* host, uint32_t va, uint32_t span_bytes);

    void FillSubpage(ArmTlbUnit* unit, uint32_t p, uint32_t pa, uint8_t asid,
                     const ArmTranslation& walk);

    const ArmTlbEntry* MatchDataTlb(uint32_t va, uint32_t* folded) const;

    ArmMmu*             mmu_       = nullptr;
    ArmMmuState*        state_     = nullptr;
    ArmCpuState*        cpu_state_ = nullptr;
    PhysicalMap*        map_       = nullptr;
    void*               memory_    = nullptr;
    void*               walker_    = nullptr;
    ArmIdleSkip*        idle_skip_ = nullptr;

    uint32_t last_exec_pa_      = 0;
    bool     last_exec_tracked_ = false;
    bool     last_exec_global_  = false;
    bool     last_exec_walked_  = false;
};

}
