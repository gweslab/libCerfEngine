#include <cerfengine/mips/mips_jit.h>

#include <cerfengine/engine.h>
#include "../cerfir/cerfir_host_lowering.h"
#include "../guarded_block_entry.h"
#include "../host_platform.h"
#include <cerfengine/host_request_channel.h>
#include "mips_block_compiler.h"
#include <cerfengine/mips/mips_cpu.h>
#include <cerfengine/mips/mips_exception_delivery.h>
#include <cerfengine/mips/mips_interrupt_channel.h>
#include "mips_memory_access.h"
#include <cerfengine/mips/mips_mmu.h>
#include <cerfengine/physical_map.h>
#include <cerfengine/unwind_rollback.h>
#include "mips_translation_cache.h"

namespace cerfengine {

CERFENGINE_REGISTER_AS(MipsJit, GuestEngine);

void MipsJit::OnReady() {
    cpu_           = &engine_.Get<MipsCpu>();
    cpu_state_     = cpu_->State();
    mmu_           = &engine_.Get<MipsMmu>();
    cache_         = &engine_.Get<MipsTranslationCache>();
    compiler_      = &engine_.Get<MipsBlockCompiler>();
    channel_       = &engine_.Get<MipsInterruptChannel>();
    mem_access_    = &engine_.Get<MipsMemoryAccess>();
    exceptions_    = &engine_.Get<MipsExceptionDelivery>();
    host_requests_ = &engine_.Get<HostRequestChannel>();
    map_           = &engine_.Get<PhysicalMap>();
    host_          = &engine_.Host();
    block_entry_   = &engine_.Get<GuardedBlockEntry>();
}

bool MipsJit::GuestIrqMasked() const {
    return !exceptions_->InterruptsEnabled();
}

void MipsJit::PrintFatalDump() {
    const auto& g = cpu_state_->gpr;
    CERFENGINE_LOG(engine_, kCaution, "      guest PC=0x%08X  hi=0x%016llX  lo=0x%016llX\n",
                   cpu_state_->pc,
                   static_cast<unsigned long long>(cpu_state_->hi),
                   static_cast<unsigned long long>(cpu_state_->lo));
    for (uint32_t i = 0; i < kMipsNumGpr; i += 4) {
        CERFENGINE_LOG(engine_, kCaution, "      r%-2u=0x%016llX  r%-2u=0x%016llX  "
                       "r%-2u=0x%016llX  r%-2u=0x%016llX\n",
                       i,     static_cast<unsigned long long>(g[i]),
                       i + 1, static_cast<unsigned long long>(g[i + 1]),
                       i + 2, static_cast<unsigned long long>(g[i + 2]),
                       i + 3, static_cast<unsigned long long>(g[i + 3]));
    }
}

bool MipsJit::ResetPending() const { return channel_->ResetRequested(); }

void MipsJit::SetHostChainExit(bool requested) { channel_->SetHostExit(requested); }

GuestEngine::RunStatus MipsJit::Run() {
    channel_->ConsumeChainExit();
    if (channel_->DispatchRequests() != 0u) {
        const uint32_t req   = channel_->TakeDispatchRequests();
        const bool     reset = (req & MipsInterruptChannel::kDispatchReset) != 0u;
        if (reset) DeliverReset();
        if (req & MipsInterruptChannel::kDispatchHostClock) host_requests_->RunListeners();
        if (reset) return RunStatus::kRunning;
    }

    if (cpu_state_->idle_wait != MipsIdle::kNone && !channel_->ResumeIdle()) {
        return RunStatus::kRunning;
    }

    mem_access_->DeliverDueClockEvents();

    const uint32_t device_mask = channel_->DeviceIpMask();
    cpu_state_->cp0_cause = (cpu_state_->cp0_cause & ~device_mask) |
                            (channel_->Level() & device_mask);

    uint32_t pc        = 0;
    uint32_t privilege = 0;
    void*    native    = nullptr;
    if (cpu_state_->branch_state != MipsBranch::kNone) {
        pc            = cpu_state_->pc;
        privilege     = cpu_->Privilege();
        auto compile = [this, pc, privilege, &native] {
            native = compiler_->CompilePendingEntry(pc, privilege);
        };
        if (!platform::CallHaltGuarded(compile)) return RunStatus::kHalted;
        if (!native) return RunStatus::kRunning;
        goto dispatch;
    } else if (exceptions_->InterruptReady()) {
        exceptions_->DeliverInterrupt();
    }

    pc        = cpu_state_->pc;
    privilege = cpu_->Privilege();
    native    = compiler_->FindBlockNativeStart(pc, privilege);
    if (!native) {
        compiler_->SetPredecessor(predecessor_va_);
        void* compiled = nullptr;
        auto  compile  = [this, pc, privilege, &compiled] {
            compiled = compiler_->Compile(pc, privilege);
        };
        if (!platform::CallHaltGuarded(compile)) return RunStatus::kHalted;
        native = compiled;
        if (!native) return RunStatus::kRunning;
    }
    predecessor_va_ = pc;

dispatch:
#if CERFENGINE_BACKEND_X86_WIN32
    {
        platform::GuestUnwindTarget unwind_target;
#pragma warning(suppress : 4611)
        if (setjmp(unwind_target.env) != 0) {
            platform::SetGuestUnwindTarget(nullptr);
            return RunStatus::kRunning;
        }
        platform::SetGuestUnwindTarget(&unwind_target);
        __try {
            cerfir::HostEnterBlock(native, cpu_state_);
            platform::SetGuestUnwindTarget(nullptr);
        } __except (platform::FilterDispatchException(_exception_info())) {
            const platform::HostFault& fault = platform::LastDispatchFault();
            if (fault.code == platform::kHaltUnwindCode) return RunStatus::kHalted;
            if (fault.code != platform::kGuestUnwindCode) {
                block_entry_->ReportHostFault("MipsJit", fault, pc);
            }
        }
    }
    return RunStatus::kRunning;
#elif CERFENGINE_GUARDED_DISPATCH
    auto                enter = [&] { cerfir::HostEnterBlock(native, cpu_state_); };
    platform::HostFault fault{};
    switch (block_entry_->Enter(enter, pc, fault)) {
    case BlockExit::kReturned:
    case BlockExit::kGuestUnwind:
        return RunStatus::kRunning;
    case BlockExit::kHalted:
        return RunStatus::kHalted;
    case BlockExit::kHostFault:
        break;
    }
    block_entry_->ReportHostFault("MipsJit", fault, pc);
#else
    block_entry_->PanicWithoutBackend(pc);
#endif
}

void MipsJit::DeliverReset() {
    UnwindRollback still_pending([this] { channel_->SetResetRequest(true); });
    host_->OnResetDelivered();
    channel_->OnCpuReset();
    cpu_->ResetState();
    cache_->ContextSwitchFlush();
    mmu_->ArmErlMap();
    still_pending.Commit();
}

void MipsJit::SetExternalInterruptLevel(uint32_t ip_mask) {
    channel_->SetExternalInterruptLevel(ip_mask);
}

void MipsJit::SetFixedWindow(uint32_t va, uint32_t pa, uint32_t size) {
    mmu_->SetFixedWindow(va, pa, size);
    cache_->SetFixedWindowHost(pa, size);
}

void MipsJit::PrepareStateSave() {
    cpu_state_->reset_pending = channel_->ResetRequested() ? 1u : 0u;
}

void MipsJit::OnStateRestored() {
    channel_->SetResetRequest(cpu_state_->reset_pending != 0u);
    channel_->OnCpuStateRestored();
    mmu_->ArmErlMap();
}

void MipsJit::SetResetPending(bool is_resume) {
    host_->OnResetRequested(is_resume);
    if (!is_resume) host_->OnRebootRequested();
    channel_->RequestDispatch(MipsInterruptChannel::kDispatchReset);
}

void MipsJit::EnterDeepSleep() {
    cpu_state_->deep_sleep = 1;
    channel_->RequestChainExit();
}

void MipsJit::ExitDeepSleep() {
    cpu_state_->deep_sleep = 0;
    channel_->SignalIdleWake();
}

void MipsJit::EnterIdleWait() { channel_->StopCpuAfterAccess(); }

void MipsJit::SetCoreClockStopped(bool stopped) {
    engine_.Panic("MipsJit: a core clock %s request is not modeled", stopped ? "stop" : "restart");
}

void MipsJit::FlushTranslationCache() { cache_->Flush(); }

void MipsJit::DropPhysicalRange(uint32_t pa, uint32_t bytes) { map_->InvalidateRange(pa, bytes); }

void MipsJit::InvalidateOnRamWrite(uint8_t* host, uint32_t size) { cache_->InvalidateOnRamWrite(host, size); }

void MipsJit::SetDmaRegion(uint32_t pa, uint32_t size) {
    cache_->AddDmaRegion(pa, size);
}

std::optional<uint8_t*> MipsJit::PeekGuestVa(uint32_t va) {
    uint32_t     pa           = 0;
    Cacheability cacheability = Cacheability::kUnmodeled;
    if (mmu_->Translate<kBlockPrivileged>(cpu_state_, va, MipsAccess::kRead, &pa, &cacheability) !=
        MipsTlbResult::kMatch) {
        return std::nullopt;
    }
    uint8_t* host = map_->PeekRead(pa, Cacheability::kCached);
    if (!host) return std::nullopt;
    return host;
}

uint8_t* MipsJit::ResolveGuestVaToHost(uint32_t va) {
    uint32_t     pa           = 0;
    Cacheability cacheability = Cacheability::kUnmodeled;
    if (mmu_->Translate<kBlockPrivileged>(cpu_state_, va, MipsAccess::kRead, &pa, &cacheability) !=
        MipsTlbResult::kMatch) {
        return nullptr;
    }
    uint8_t* w = map_->PeekWrite(pa);
    return w ? w : map_->PeekRead(pa, Cacheability::kCached);
}

bool MipsJit::ResolveGuestVaToPa(uint32_t va, uint32_t* pa) {
    Cacheability cacheability = Cacheability::kUnmodeled;
    return mmu_->Translate<kBlockPrivileged>(cpu_state_, va, MipsAccess::kRead, pa, &cacheability) ==
           MipsTlbResult::kMatch;
}

}
