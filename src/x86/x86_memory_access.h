#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/clock_host.h>
#include <cerfengine/engine.h>
#include <cerfengine/mmio_bus_host.h>

namespace cerfengine {

class MmioBus;
class PhysicalMap;
class X86Cpu;
class X86TranslationCache;
struct MmioRoute;
struct X86CpuState;

class X86MemoryAccess : public EngineService {
public:
    using EngineService::EngineService;

    using LoadFn  = uint32_t(CERFENGINE_FASTCALL*)(uint32_t linear, X86MemoryAccess* mem);
    using StoreFn = void(CERFENGINE_FASTCALL*)(uint32_t linear, uint32_t value, X86MemoryAccess* mem);

    static constexpr uint32_t kWidthCount = 3;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static const LoadFn  kLoad[kWidthCount];
    static const StoreFn kStore[kWidthCount];

    void DeliverDueClockEvents();

    const uint8_t* HostReadRun(uint32_t linear);
    uint8_t*       HostWriteRun(uint32_t linear, uint32_t bytes);

    uint32_t LoadPhysicalDword(uint32_t pa);
    void     StorePhysicalDword(uint32_t pa, uint32_t value);
    bool     StoreDecodes(uint32_t pa);
    bool     LinearStoreDecodes(uint32_t linear, uint32_t bytes);

private:
    template <uint32_t kBytes, MmioWidth kWidth>
    static uint32_t CERFENGINE_FASTCALL LoadHelper(uint32_t linear, X86MemoryAccess* mem);
    template <uint32_t kBytes, MmioWidth kWidth>
    static void CERFENGINE_FASTCALL StoreHelper(uint32_t linear, uint32_t value, X86MemoryAccess* mem);

    template <uint32_t kBytes, MmioWidth kWidth>
    uint32_t LoadPhysical(uint32_t linear, uint32_t pa);
    template <uint32_t kBytes, MmioWidth kWidth>
    void StorePhysical(uint32_t linear, uint32_t pa, uint32_t value);

    uint32_t         LoadSplit(uint32_t linear, uint32_t bytes);
    void             StoreSplit(uint32_t linear, uint32_t value, uint32_t bytes);
    const MmioRoute& EnterMmio(uint32_t linear, uint32_t pa, uint32_t bytes, const char* access);

    X86Cpu*              cpu_       = nullptr;
    X86CpuState*         cpu_state_ = nullptr;
    PhysicalMap*         map_       = nullptr;
    MmioBus*             bus_       = nullptr;
    X86TranslationCache* cache_     = nullptr;
    ClockHost*           clock_     = nullptr;
};

}
