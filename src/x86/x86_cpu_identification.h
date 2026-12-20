#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>
#include <cerfengine/engine_setup.h>

namespace cerfengine {

struct X86CpuState;

class X86CpuIdentification : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Cpuid(X86CpuIdentification* self);

private:
    X86CpuState* state_ = nullptr;
    X86Features  features_{};
};

}
