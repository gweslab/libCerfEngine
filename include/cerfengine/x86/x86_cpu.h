#pragma once

#include "../cacheability.h"
#include "../calling_convention.h"
#include "../engine.h"
#include "../pending_reset_kind.h"
#include "x86_cpu_state.h"

namespace cerfengine {

class X86Cpu : public cerfengine::EngineService {
public:
    using cerfengine::EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == cerfengine::Isa::kX86; }

    X86CpuState* State() { return &state_; }

    void         ResetState(X86ResetKind kind);
    PendingResetKind<X86ResetKind>&       PendingReset() { return pending_reset_; }
    const PendingResetKind<X86ResetKind>& PendingReset() const { return pending_reset_; }
    void                                  SetA20Masked(bool masked);
    void                                  RefreshCodeMode();
    bool                                  LinearToPa(uint32_t linear, uint32_t* pa) const;
    uint32_t                              PhysicalOrHalt(uint32_t linear, const char* who) const;
    Cacheability                          AccessCacheability() const;
    uint32_t Eip() const { return state_.lip - state_.seg[kX86Cs].base; }
    uint32_t Cpl() const { return (state_.code_mode >> kX86CodeModeCplShift) & kCplMask; }
    bool     LineFillsEnabled() const {
        return (state_.cr0 & kX86Cr0Cd) == 0u && (state_.msr_tr12 & kX86Tr12CacheInhibit) == 0u;
    }
    void     SetEflags(uint32_t value);
    void     SetSmmActive(bool active);
    void     RecheckInterruptLine();
    uint64_t TimeStampCounter();
    void     SetTimeStampCounter(uint64_t value);

    static void CERFENGINE_CDECL ReadTimeStampCounter(X86Cpu* self);

private:
    static constexpr uint32_t kCplMask = 3u;

    X86CpuState                    state_{};
    PendingResetKind<X86ResetKind> pending_reset_{X86ResetKind::kReset};
};

}
