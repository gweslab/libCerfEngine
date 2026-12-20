#include <cerfengine/sh/sh_interrupt_channel.h>

#include "../guest_idle_wait.h"

#include <cerfengine/host_request_channel.h>
#include <cerfengine/sh/sh_cpu.h>
#include <cerfengine/sh/sh_cpu_state.h>
#include <cerfengine/sh/sh_interrupt_host.h>
#include <cerfengine/sh/sh_sleep_host.h>

namespace cerfengine {

CERFENGINE_REGISTER(ShInterruptChannel);

void ShInterruptChannel::OnReady() {
    cpu_           = &engine_.Get<ShCpu>();
    cpu_state_     = cpu_->State();
    idle_          = &engine_.Get<GuestIdleWait>();
    exits_.Bind(*idle_, engine_.Get<HostRequestChannel>(), cpu_state_->chain_exit_request,
                ChainExitBits{kShChainExitHost, kShChainExitHostRequest, kShChainExitReset});
}

void ShInterruptChannel::SetHost(ShInterruptHost* host) {
    host_ = host;
}

void ShInterruptChannel::SetSleepHost(ShSleepHost* host) {
    sleep_host_ = host;
}

void ShInterruptChannel::PublishLevel(uint32_t level, bool ignores_block) {
    const uint32_t request = level | (ignores_block ? kShSrBl : 0u);
    const uint32_t prev    = request_.exchange(request, std::memory_order_acq_rel);
    if (prev == request) return;
    std::atomic_ref<uint32_t>(cpu_state_->chain_exit_request)
        .fetch_or(kShChainExitInterrupt, std::memory_order_acq_rel);
    if (level > (prev & ~kShSrBl)) idle_->Signal();
}

void ShInterruptChannel::SetHostExit(bool requested) { exits_.SetHostExit(requested); }

bool ShInterruptChannel::HostExitRequested() const { return exits_.HostExitRequested(); }

void ShInterruptChannel::RequestReset() { exits_.SetResetRequest(true); }

bool ShInterruptChannel::ResetRequested() const { return exits_.ResetRequested(); }

void ShInterruptChannel::ClearResetRequest() { exits_.SetResetRequest(false); }

void ShInterruptChannel::OnCpuStateRestored(bool reset_pending) {
    idle_->SetExitBit(cpu_state_->chain_exit_request, kShChainExitSleep, cpu_state_->sleeping != kShSleepNone);
    exits_.SetResetRequest(reset_pending);
}

bool ShInterruptChannel::AcceptInterrupt(uint32_t sr) {
    const uint32_t request = request_.load(std::memory_order_acquire);
    if (!ShSrAcceptsInterrupt(sr & ~(request & kShSrBl), request & ~kShSrBl)) return false;
    const uint32_t intevt = host_->AcceptInterrupt(sr);
    if (intevt == 0u) return false;
    cpu_->EnterInterrupt(intevt);
    return true;
}

void ShInterruptChannel::DeliverPending() {
    std::atomic_ref<uint32_t> chain_exit(cpu_state_->chain_exit_request);
    const uint32_t            pending = chain_exit.load(std::memory_order_acquire);
    if ((pending & kShChainExitInterrupt) != 0u) chain_exit.fetch_and(~kShChainExitInterrupt, std::memory_order_acq_rel);
    if ((pending & kShChainExitHostRequest) != 0u) exits_.RunHostRequests();
    AcceptInterrupt(cpu_state_->sr);
}

void ShInterruptChannel::TakeHostRequest() { exits_.RunHostRequests(); }

bool ShInterruptChannel::LevelEndsSleep(uint32_t level) const {
    return ShSrAcceptsInterrupt(cpu_state_->sr & ~kShSrBl, level);
}

bool ShInterruptChannel::StandbyWakePending() const {
    return LevelEndsSleep(host_->StandbyWakeLevel());
}

bool ShInterruptChannel::WakeOnInterrupt() {
    if (!AcceptInterrupt(cpu_state_->sr & ~kShSrBl)) return false;
    cpu_state_->sleeping = kShSleepNone;
    std::atomic_ref<uint32_t>(cpu_state_->chain_exit_request)
        .fetch_and(~kShChainExitSleep, std::memory_order_acq_rel);
    return true;
}

bool ShInterruptChannel::StayInStandby() {
    if (sleep_host_->StandbyExited()) {
        cpu_state_->sleeping = kShSleepMode;
        return false;
    }
    if (!HostExitRequested()) sleep_host_->EnterStandby();
    return true;
}

bool ShInterruptChannel::Sleep() {
    if (cpu_state_->sleeping == kShSleepRequested) {
        if (sleep_host_->StandbySelected()) {
            cpu_state_->sleeping = kShSleepStandby;
            sleep_host_->EnterStandby();
            return false;
        }
        cpu_state_->sleeping = kShSleepMode;
        idle_->NoteEntry();
    }
    if (cpu_state_->sleeping == kShSleepStandby && StayInStandby()) return false;
    return idle_->Wait([this] {
        TakeHostRequest();
        if (ResetRequested()) return GuestIdleWait::Poll::kExit;
        if (WakeOnInterrupt()) return GuestIdleWait::Poll::kWoken;
        return HostExitRequested() ? GuestIdleWait::Poll::kExit : GuestIdleWait::Poll::kWait;
    });
}

}
