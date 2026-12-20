#include <cerfengine/x86/x86_interrupt_channel.h>

#include "../guest_idle_wait.h"

#include <cerfengine/host_request_channel.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>

#include <atomic>

namespace cerfengine {

CERFENGINE_REGISTER(X86InterruptChannel);

void X86InterruptChannel::OnReady() {
    state_ = engine_.Get<X86Cpu>().State();
    exits_.Bind(engine_.Get<GuestIdleWait>(), engine_.Get<HostRequestChannel>(), state_->chain_exit_request,
                ChainExitBits{kX86ChainExitHost, kX86ChainExitHostRequest, kX86ChainExitReset});
}

void X86InterruptChannel::RaiseSmi() {
    std::atomic_ref<uint32_t>(state_->smi_latched).store(1u, std::memory_order_release);
    if (std::atomic_ref<uint32_t>(state_->smm).load(std::memory_order_acquire) == 0u) RequestSmiDispatch();
}

void X86InterruptChannel::RequestSmiDispatch() {
    std::atomic_ref<uint32_t>(state_->chain_exit_request).fetch_or(kX86ChainExitSmi, std::memory_order_acq_rel);
}

void X86InterruptChannel::ClearSmiDispatch() {
    std::atomic_ref<uint32_t>(state_->chain_exit_request).fetch_and(~kX86ChainExitSmi, std::memory_order_acq_rel);
}

void X86InterruptChannel::SetInterruptLevel(bool high) {
    const uint32_t level = high ? 1u : 0u;
    const uint32_t prev  = std::atomic_ref<uint32_t>(state_->intr_line).exchange(level, std::memory_order_acq_rel);
    if (level != 0u && prev == 0u) {
        std::atomic_ref<uint32_t>(state_->chain_exit_request)
            .fetch_or(kX86ChainExitInterrupt, std::memory_order_acq_rel);
    }
}

bool X86InterruptChannel::TakeInterrupt() {
    std::atomic_ref<uint32_t>(state_->chain_exit_request).fetch_and(~kX86ChainExitInterrupt, std::memory_order_acq_rel);
    if (std::atomic_ref<uint32_t>(state_->intr_line).load(std::memory_order_acquire) == 0u) return false;
    return (state_->eflags & kX86EflagsIf) != 0u && state_->interrupt_shadow == 0u;
}

}
