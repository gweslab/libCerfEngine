#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

namespace cerfengine {

class X86Cpu;

class X86EflagsLoad : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Pop(X86EflagsLoad* self, uint32_t image, uint32_t width);

    uint32_t RealOrV86Return(uint32_t image, uint32_t width);
    uint32_t ProtectedReturn(uint32_t image, uint32_t width, uint32_t cpl);
    uint32_t V86Entry(uint32_t image);

private:
    uint32_t Checked(uint32_t image, uint32_t writable, const char* who);
    uint32_t PrivilegeWritable(uint32_t writable, uint32_t width, uint32_t cpl) const;

    X86Cpu* cpu_ = nullptr;
};

}
