#pragma once

#include "../calling_convention.h"
#include <atomic>
#include <cstdint>
#include <functional>

#include "../engine.h"
#include "mips_cpu_state.h"
#include "../callback_list.h"

namespace cerfengine {

class GuestIdleWait;
class HostRequestChannel;

class MipsInterruptChannel : public cerfengine::EngineService {
public:
    using cerfengine::EngineService::EngineService;

    void OnReady() override;
    bool ShouldRegister() override {
        return engine_.GetSetup().isa == cerfengine::Isa::kMips;
    }

    static constexpr uint32_t kDispatchReset     = 1u << 0;
    static constexpr uint32_t kDispatchHostClock = 1u << 1;

    void SetExternalInterruptLevel(uint32_t ip_mask);
    void SignalIdleWake();

    void     RequestDispatch(uint32_t bits);
    void     SetResetRequest(bool pending);
    void     SetHostExit(bool requested);
    uint32_t TakeDispatchRequests();
    bool     TakeHostRequest();
    uint32_t DispatchRequests() const {
        return dispatch_request_.load(std::memory_order_acquire);
    }
    bool ResetRequested() const { return (DispatchRequests() & kDispatchReset) != 0u; }

    void RequestChainExit() {
        std::atomic_ref<uint32_t>(cpu_state_->chain_exit_request)
            .fetch_or(MipsChainExit::kKick, std::memory_order_acq_rel);
    }

    /* QEMU cpu_handle_interrupt (cpu-exec.c): "Clear the interrupt
       flag now since we're processing cpu->interrupt_request and
       cpu->exit_request." */
    void ConsumeChainExit() {
        std::atomic_ref<uint32_t> word(cpu_state_->chain_exit_request);
        if ((word.load(std::memory_order_acquire) & MipsChainExit::kKick) != 0u) {
            word.fetch_and(~MipsChainExit::kKick, std::memory_order_acq_rel);
        }
    }

    uint32_t Level() const {
        return external_ip_.load(std::memory_order_acquire);
    }
    uint32_t DeviceIpMask() const { return device_ip_mask_; }

    bool     Suspended() const { return suspended_; }
    uint64_t CyclesOutsideSuspend();
    void     RegisterSuspendListener(std::function<void()> fn);

    void OnCpuStateRestored();
    void OnCpuReset();
    bool ResumeIdle();
    void StopCpuAfterAccess();
    void HaltCore();

    static void CERFENGINE_FASTCALL StandbyInsnHelper(MipsInterruptChannel* channel, uint32_t next_pc);
    static void CERFENGINE_FASTCALL SuspendInsnHelper(MipsInterruptChannel* channel, uint32_t next_pc);

private:
    void RunSuspendListeners();

    bool WaitForInterrupt(uint32_t idle);
    bool InterruptPending(uint32_t idle) const;
    void EnterIdle(uint32_t next_pc);
    void EnterPowerMode(uint32_t next_pc);
    void IdleAfterInsn(uint32_t kind);
    void OpenSuspendSpan();
    void CloseSuspendSpan();

    uint32_t core_ip_lines_      = 0;
    bool     power_mode_sets_ie_ = false;

    bool                               suspended_           = false;
    uint64_t                           suspend_start_cycle_ = 0;
    uint64_t                           suspended_cycles_    = 0;
    CallbackList<>                     suspend_listeners_;

    std::atomic<uint32_t> external_ip_{0};
    std::atomic<uint32_t> dispatch_request_{0};
    std::atomic<bool>     host_exit_{false};
    uint32_t              device_ip_mask_ = 0;

    MipsCpuState*       cpu_state_     = nullptr;
    HostRequestChannel* host_requests_ = nullptr;
    GuestIdleWait*      idle_          = nullptr;
    ClockHost*          clock_         = nullptr;
};

}
