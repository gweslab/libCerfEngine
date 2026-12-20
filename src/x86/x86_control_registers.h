#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

namespace cerfengine {

class X86Cpu;

class X86ControlRegisters : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Write(X86ControlRegisters* self, uint32_t cr, uint32_t value);

private:
    void WriteCr0(uint32_t value);
    void WriteCr4(uint32_t value);

    X86Cpu* cpu_ = nullptr;
};

}
