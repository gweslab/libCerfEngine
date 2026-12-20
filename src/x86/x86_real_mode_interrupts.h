#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>
#include <cerfengine/engine_setup.h>

namespace cerfengine {

class X86Cpu;
class X86EflagsLoad;
class X86MemoryAccess;
struct X86CpuState;

class X86RealModeInterrupts : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    void DeliverExternal();

    static void CERFENGINE_CDECL Return(X86RealModeInterrupts* self, uint32_t operand_size);

private:
    void LoadCodeSegment(uint32_t selector, uint32_t offset);

    [[noreturn]] void Refuse(const char* what, uint32_t value);

    X86Cpu*              cpu_         = nullptr;
    X86CpuState*         state_       = nullptr;
    X86MemoryAccess*     memory_      = nullptr;
    X86EflagsLoad*       eflags_load_ = nullptr;
    X86InterruptAckHooks ack_;
};

}
