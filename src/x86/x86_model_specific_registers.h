#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

namespace cerfengine {

class X86Cpu;

class X86ModelSpecificRegisters : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Read(X86ModelSpecificRegisters* self);
    static void CERFENGINE_CDECL Write(X86ModelSpecificRegisters* self);

private:
    void CheckNumber(const char* access, uint32_t msr) const;
    void WriteTr1(uint32_t value);
    void WriteTr12(uint32_t value);

    [[noreturn]] void Unmodeled(const char* access, uint32_t msr, const char* why) const;

    X86Cpu* cpu_ = nullptr;
};

}
