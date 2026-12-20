#pragma once

#include "test_host.h"

#include <cerfengine/guest_engine.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include <cerfengine/x86/x86_interrupt_channel.h>

#include <memory>
#include <string>
#include <vector>

constexpr uint32_t kX86RigRamPa   = 0x00000000u;
constexpr uint32_t kX86RigRamSize = 0x00100000u;
constexpr uint32_t kX86RigMmioPa  = 0x10000000u;
constexpr uint32_t kX86RigSteps   = 16u;

struct X86RigDescriptor {
    uint32_t low;
    uint32_t high;
};

constexpr X86RigDescriptor X86RigSegment(uint32_t base, uint32_t limit, uint32_t access, uint32_t flags) {
    return X86RigDescriptor{((base & 0xFFFFu) << 16) | (limit & 0xFFFFu),
                            ((base >> 16) & 0xFFu) | (access << 8) | (limit & 0xF0000u) | (flags << 20) |
                                (base & 0xFF000000u)};
}

constexpr X86RigDescriptor X86RigGate(uint32_t selector, uint32_t offset, uint32_t access, uint32_t params) {
    return X86RigDescriptor{(selector << 16) | (offset & 0xFFFFu), (offset & 0xFFFF0000u) | (access << 8) | params};
}

constexpr cerfengine::X86Segment X86RigCache(uint32_t selector, X86RigDescriptor d) {
    const uint32_t base       = (d.low >> 16) | ((d.high & 0xFFu) << 16) | (d.high & 0xFF000000u);
    uint32_t       limit      = (d.low & 0xFFFFu) | (d.high & 0xF0000u);
    if ((d.high & (1u << 23)) != 0u) limit = (limit << 12) | 0xFFFu;
    const uint32_t accessed   = (d.high & (1u << 12)) != 0u ? 1u << 8 : 0u;
    return cerfengine::X86Segment{selector, base, limit, ((d.high | accessed) >> 8) & 0xF0FFu};
}

inline void X86RigExpect(const char* what, const char* field, uint32_t got, uint32_t want) {
    if (got != want) TestFail("%s: %s = 0x%08X, want 0x%08X", what, field, got, want);
}

class X86Rig {
public:
    explicit X86Rig(bool verify, const cerfengine::X86Features& x86 = {})
        : host_(kX86RigRamPa, kX86RigRamSize, kX86RigMmioPa) {
        setup_.isa       = cerfengine::Isa::kX86;
        setup_.verify_ir = verify;
        setup_.x86       = x86;
        setup_.x86_smm   = cerfengine::X86SmmHooks{this, &SmmActiveHook};
        setup_.x86_interrupt_ack = cerfengine::X86InterruptAckHooks{this, &AcknowledgeHook};
        host_.Attach(setup_);
        engine_ = std::make_unique<cerfengine::Engine>(setup_);
        std::string error;
        if (!engine_->Start(error)) TestFail("Start: %s", error.c_str());
        engine_->BindClock(host_);
        cpu_ = &engine_->Get<cerfengine::X86Cpu>();
        host_.ObserveCycles(&cpu_->State()->guest_cycle_counter);
        guest_ = &engine_->Get<cerfengine::GuestEngine>();
        guest_->SetHostChainExit(true);
    }

    void LoadBytes(uint32_t pa, const std::vector<uint8_t>& bytes) { host_.LoadBytes(pa, bytes.data(), bytes.size()); }
    void LoadDword(uint32_t pa, uint32_t value) { host_.LoadWords(pa, &value, 1u); }
    void LoadDescriptor(uint32_t pa, X86RigDescriptor d) {
        LoadDword(pa, d.low);
        LoadDword(pa + 4u, d.high);
    }
    uint32_t ReadDword(uint32_t pa) const { return host_.ReadWord32(pa); }

    cerfengine::X86CpuState& Reset() {
        cpu_->ResetState(cerfengine::X86ResetKind::kReset);
        cpu_->SetA20Masked(false);
        return *cpu_->State();
    }

    void Enter(uint32_t lip) {
        cerfengine::X86CpuState& s = *cpu_->State();
        s.lip                      = lip;
        s.guest_cycle_counter      = 0u;
        cpu_->RefreshCodeMode();
    }

    void RunUntil(uint32_t lip, const char* what) {
        for (uint32_t step = 0; step < kX86RigSteps; ++step) {
            if (cpu_->State()->lip == lip) return;
            if (guest_->Run() == cerfengine::GuestEngine::RunStatus::kHalted) {
                TestFail("%s: halted: %s", what, engine_->LastHalt().detail);
            }
        }
        if (cpu_->State()->lip != lip) TestFail("%s: did not reach 0x%08X, at 0x%08X", what, lip, cpu_->State()->lip);
    }

    std::string RunToHalt(const char* what) {
        for (uint32_t step = 0; step < kX86RigSteps; ++step) {
            if (guest_->Run() == cerfengine::GuestEngine::RunStatus::kHalted) return engine_->LastHalt().detail;
        }
        TestFail("%s: no halt, at 0x%08X", what, cpu_->State()->lip);
    }

    cerfengine::X86Cpu&            Cpu() { return *cpu_; }
    const cerfengine::X86CpuState& State() const { return *cpu_->State(); }

    void     RaiseSmi() { engine_->Get<cerfengine::X86InterruptChannel>().RaiseSmi(); }
    bool     SmiActive() const { return smiact_; }
    uint32_t SmiActiveChanges() const { return smiact_changes_; }

    void RaiseInterrupt(uint8_t vector) {
        vector_ = vector;
        engine_->Get<cerfengine::X86InterruptChannel>().SetInterruptLevel(true);
    }
    uint32_t Acknowledges() const { return acknowledges_; }

private:
    static void SmmActiveHook(void* context, bool active) {
        X86Rig& rig = *static_cast<X86Rig*>(context);
        rig.smiact_ = active;
        ++rig.smiact_changes_;
    }

    static uint8_t AcknowledgeHook(void* context) {
        X86Rig& rig = *static_cast<X86Rig*>(context);
        ++rig.acknowledges_;
        rig.engine_->Get<cerfengine::X86InterruptChannel>().SetInterruptLevel(false);
        return rig.vector_;
    }

    bool     smiact_         = false;
    uint32_t smiact_changes_ = 0u;
    uint8_t  vector_         = 0u;
    uint32_t acknowledges_   = 0u;
    cerfengine::Setup                   setup_;
    TestHost                            host_;
    std::unique_ptr<cerfengine::Engine> engine_;
    cerfengine::X86Cpu*                 cpu_   = nullptr;
    cerfengine::GuestEngine*            guest_ = nullptr;
};
