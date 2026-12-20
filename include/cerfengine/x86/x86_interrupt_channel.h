#pragma once

#include <cstdint>

#include "../chain_exit_requests.h"
#include "../engine.h"

namespace cerfengine {

struct X86CpuState;

class X86InterruptChannel : public cerfengine::EngineService {
public:
    using cerfengine::EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == cerfengine::Isa::kX86; }
    void OnReady() override;

    void SetHostExit(bool requested) { exits_.SetHostExit(requested); }
    void RequestReset() { exits_.SetResetRequest(true); }
    bool ResetRequested() const { return exits_.ResetRequested(); }
    void ClearResetRequest() { exits_.SetResetRequest(false); }
    void OnCpuStateRestored(bool reset_pending) { exits_.SetResetRequest(reset_pending); }
    void DeliverPending() { exits_.RunHostRequests(); }
    void RaiseSmi();
    void RequestSmiDispatch();
    void ClearSmiDispatch();
    void SetInterruptLevel(bool high);
    bool TakeInterrupt();

private:
    ChainExitRequests exits_;
    X86CpuState*      state_ = nullptr;
};

}
