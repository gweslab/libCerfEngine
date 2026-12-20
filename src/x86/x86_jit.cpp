#include <cerfengine/guest_engine.h>

#include "../cerfir/cerfir_host_lowering.h"
#include "../guarded_block_entry.h"
#include "../host_platform.h"
#include <cerfengine/physical_map.h>
#include <cerfengine/unwind_rollback.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include <cerfengine/x86/x86_interrupt_channel.h>
#include "x86_block_compiler.h"
#include "x86_flags.h"
#include "x86_memory_access.h"
#include "x86_real_mode_interrupts.h"
#include "x86_system_management.h"
#include "x86_translation_cache.h"

#include <atomic>
#include <cstdint>
#include <optional>

namespace cerfengine {

namespace {

class X86Jit : public GuestEngine {
public:
    using GuestEngine::GuestEngine;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }

    void OnReady() override {
        cpu_         = &engine_.Get<X86Cpu>();
        cpu_state_   = cpu_->State();
        cache_       = &engine_.Get<X86TranslationCache>();
        compiler_    = &engine_.Get<X86BlockCompiler>();
        map_         = &engine_.Get<PhysicalMap>();
        interrupts_  = &engine_.Get<X86InterruptChannel>();
        block_entry_ = &engine_.Get<GuardedBlockEntry>();
        system_management_ = &engine_.Get<X86SystemManagement>();
        real_mode_interrupts_ = &engine_.Get<X86RealModeInterrupts>();
        memory_               = &engine_.Get<X86MemoryAccess>();
    }

    RunStatus Run() override {
        const uint32_t stops =
            std::atomic_ref<uint32_t>(cpu_state_->chain_exit_request).load(std::memory_order_relaxed);
        if ((stops & kX86ChainExitReset) != 0u) {
            DeliverReset();
            return RunStatus::kRunning;
        }
        if ((stops & kX86ChainExitSmi) != 0u) {
            auto dispatch = [this] { system_management_->Dispatch(); };
            return platform::CallHaltGuarded(dispatch) ? RunStatus::kRunning : RunStatus::kHalted;
        }
        memory_->DeliverDueClockEvents();
        interrupts_->DeliverPending();
        if (interrupts_->TakeInterrupt()) {
            auto deliver = [this] { real_mode_interrupts_->DeliverExternal(); };
            if (!platform::CallHaltGuarded(deliver)) return RunStatus::kHalted;
        }
        const uint32_t lip    = cpu_state_->lip;
        void*          native = compiler_->FindBlockNativeStart(lip);
        if (native == nullptr) {
            compiler_->SetPredecessor(predecessor_lip_);
            auto compile = [this, lip, &native] { native = compiler_->Compile(lip); };
            if (!platform::CallHaltGuarded(compile)) return RunStatus::kHalted;
            if (native == nullptr) return RunStatus::kRunning;
        }
        predecessor_lip_ = lip;

#if CERFENGINE_BACKEND_X86_WIN32
        __try {
            cerfir::HostEnterBlock(native, cpu_state_);
        } __except (platform::FilterDispatchException(_exception_info())) {
            const platform::HostFault& fault = platform::LastDispatchFault();
            if (fault.code == platform::kHaltUnwindCode) return RunStatus::kHalted;
            block_entry_->ReportHostFault("X86Jit", fault, lip);
        }
        return RunStatus::kRunning;
#elif CERFENGINE_GUARDED_DISPATCH
        auto                enter = [&] { cerfir::HostEnterBlock(native, cpu_state_); };
        platform::HostFault fault{};
        switch (block_entry_->Enter(enter, lip, fault)) {
        case BlockExit::kReturned:
            return RunStatus::kRunning;
        case BlockExit::kHalted:
            return RunStatus::kHalted;
        case BlockExit::kGuestUnwind:
        case BlockExit::kHostFault:
            break;
        }
        block_entry_->ReportHostFault("X86Jit", fault, lip);
#else
        block_entry_->PanicWithoutBackend(lip);
#endif
    }

    void SetHostChainExit(bool requested) override { interrupts_->SetHostExit(requested); }

    bool     DeepSleep()    const override { return cpu_state_->deep_sleep != 0u; }
    bool     ResetPending() const override { return interrupts_->ResetRequested(); }
    uint32_t Pc()           const override { return cpu_state_->lip; }

    void PrintFatalDump() override {
        const X86CpuState& s  = *cpu_state_;
        const X86Segment&  cs = s.seg[kX86Cs];
        CERFENGINE_LOG(engine_, kCaution, "      guest CS:EIP=%04X:%08X  EFLAGS=0x%08X  CR0=0x%08X  CR3=0x%08X\n",
                       cs.selector, cpu_->Eip(), X86Flags::Current(s), s.cr0, s.cr3);
        CERFENGINE_LOG(engine_, kCaution, "      EAX=0x%08X  ECX=0x%08X  EDX=0x%08X  EBX=0x%08X\n", s.gpr[kX86Eax],
                       s.gpr[kX86Ecx], s.gpr[kX86Edx], s.gpr[kX86Ebx]);
        CERFENGINE_LOG(engine_, kCaution, "      ESP=0x%08X  EBP=0x%08X  ESI=0x%08X  EDI=0x%08X\n", s.gpr[kX86Esp],
                       s.gpr[kX86Ebp], s.gpr[kX86Esi], s.gpr[kX86Edi]);
        CERFENGINE_LOG(engine_, kCaution, "      ES=%04X  SS=%04X  DS=%04X  FS=%04X  GS=%04X  A20 mask=0x%08X\n",
                       s.seg[kX86Es].selector, s.seg[kX86Ss].selector, s.seg[kX86Ds].selector,
                       s.seg[kX86Fs].selector, s.seg[kX86Gs].selector, s.a20_mask);
    }

    std::optional<uint8_t*> PeekGuestVa(uint32_t va) override {
        uint32_t pa = 0u;
        if (!LinearToPa(va, &pa)) return std::nullopt;
        return map_->PeekHostRead(pa);
    }

    uint8_t* ResolveGuestVaToHost(uint32_t va) override {
        uint32_t pa = 0u;
        if (!LinearToPa(va, &pa)) return nullptr;
        return map_->PeekHost(pa);
    }

    bool ResolveGuestVaToPa(uint32_t va, uint32_t* pa) override { return LinearToPa(va, pa); }

    bool GuestIrqMasked() const override { engine_.Panic("X86Jit: the x86 interrupt mask query is not modeled"); }

    void FlushTranslationCache() override { cache_->Flush(); }
    void DropPhysicalRange(uint32_t pa, uint32_t bytes) override { map_->InvalidateRange(pa, bytes); }

    void RequestResetDelivery() override { interrupts_->RequestReset(); }

    void EnterDeepSleep() override { cpu_state_->deep_sleep = 1u; }
    void ExitDeepSleep() override { cpu_state_->deep_sleep = 0u; }

    void EnterIdleWait() override { engine_.Panic("X86Jit: an idle wait is not modeled"); }

    void SetCoreClockStopped(bool stopped) override {
        engine_.Panic("X86Jit: a core clock %s request is not modeled", stopped ? "stop" : "restart");
    }

    void SetDmaRegion(uint32_t pa, uint32_t size) override {
        engine_.Panic("X86Jit: DMA region pa=0x%08X size=0x%X is not modeled", pa, size);
    }

private:
    void DeliverReset() { DeliverPendingReset(*cpu_, *interrupts_); }

    bool LinearToPa(uint32_t linear, uint32_t* pa) {
        if (!cpu_->LinearToPa(linear, pa)) {
            engine_.Panic("X86Jit: host lookup of linear address 0x%08X with paging on is not modeled", linear);
        }
        return true;
    }

    X86Cpu*              cpu_         = nullptr;
    X86CpuState*         cpu_state_   = nullptr;
    X86TranslationCache* cache_       = nullptr;
    X86BlockCompiler*    compiler_    = nullptr;
    PhysicalMap*         map_         = nullptr;
    X86InterruptChannel* interrupts_  = nullptr;
    GuardedBlockEntry*   block_entry_ = nullptr;
    X86SystemManagement* system_management_ = nullptr;
    X86RealModeInterrupts* real_mode_interrupts_ = nullptr;
    X86MemoryAccess*       memory_               = nullptr;
    uint32_t             predecessor_lip_ = 0;
};

}

CERFENGINE_REGISTER_AS(X86Jit, GuestEngine);

}
