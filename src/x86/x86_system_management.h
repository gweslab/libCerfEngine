#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>
#include <cerfengine/engine_setup.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

class X86Cpu;
class X86InterruptChannel;
class X86MemoryAccess;

class X86SystemManagement : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    void Dispatch();

    static void CERFENGINE_CDECL Resume(X86SystemManagement* self);

private:
    struct SavedState {
        uint32_t         gpr[kX86NumGpr];
        X86Segment       seg[kX86NumSeg];
        X86Segment       ldtr;
        X86Segment       tr;
        X86TableRegister idtr;
        X86TableRegister gdtr;
        uint32_t         cr0;
        uint32_t         cr3;
        uint32_t         cr4;
        uint32_t         dr6;
        uint32_t         dr7;
        uint32_t         eflags;
        uint32_t         eip;
        uint32_t         smbase;
        uint32_t         string_resume;
        uint32_t         string_resume_lip;
    };

    template <class Visit>
    void VisitSaveArea(uint32_t eflags, uint32_t eip, Visit&& visit) const;

    void       Enter();
    void       UndoEntry();
    void       Leave();
    SavedState ReadSaveArea();
    void       Restore(const SavedState& saved);
    uint32_t   Address(uint32_t offset) const;
    void       Save(uint32_t offset, uint32_t value);
    uint32_t   Load(uint32_t offset);
    void       LoadCache(uint32_t offset, uint32_t selector, X86Segment& seg);

    [[noreturn]] void Refuse(const char* what, uint32_t value);

    X86Cpu*              cpu_        = nullptr;
    X86CpuState*         state_      = nullptr;
    X86MemoryAccess*     memory_     = nullptr;
    X86InterruptChannel* interrupts_ = nullptr;
};

}
