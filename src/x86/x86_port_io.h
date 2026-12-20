#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>
#include <cerfengine/x86/x86_port_host.h>

namespace cerfengine {

class X86MemoryAccess;
struct X86CpuState;

class X86PortIo : public EngineService {
public:
    using EngineService::EngineService;

    static constexpr uint32_t kPortMask   = 0xFFFFu;
    static constexpr uint32_t kWidthShift = 16u;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static uint32_t CERFENGINE_CDECL In(X86PortIo* io, uint32_t port_width);
    static void CERFENGINE_CDECL     Out(X86PortIo* io, uint32_t port_width, uint32_t value);

private:
    X86PortHooks     ports_;
    X86MemoryAccess* memory_    = nullptr;
    X86CpuState*     cpu_state_ = nullptr;
};

}
