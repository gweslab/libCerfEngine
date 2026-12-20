#include "x86_memory_access.h"

#include <cerfengine/byte_order.h>
#include <cerfengine/cycle_deadline.h>
#include <cerfengine/physical_map.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "../mmio_bus.h"
#include "x86_translation_cache.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86MemoryAccess);

namespace {

constexpr uint32_t    kPageBytes = 0x1000u;
constexpr uint32_t    kByteBits  = 8u;
constexpr const char* kWho       = "X86MemoryAccess";

bool CrossesPage(uint32_t linear, uint32_t bytes) { return (linear & (kPageBytes - 1u)) + bytes > kPageBytes; }

}

const X86MemoryAccess::LoadFn X86MemoryAccess::kLoad[kWidthCount] = {
    &X86MemoryAccess::LoadHelper<1u, MmioWidth::kByte>,
    &X86MemoryAccess::LoadHelper<2u, MmioWidth::kHalf>,
    &X86MemoryAccess::LoadHelper<4u, MmioWidth::kWord>,
};

const X86MemoryAccess::StoreFn X86MemoryAccess::kStore[kWidthCount] = {
    &X86MemoryAccess::StoreHelper<1u, MmioWidth::kByte>,
    &X86MemoryAccess::StoreHelper<2u, MmioWidth::kHalf>,
    &X86MemoryAccess::StoreHelper<4u, MmioWidth::kWord>,
};

void X86MemoryAccess::OnReady() {
    cpu_       = &engine_.Get<X86Cpu>();
    cpu_state_ = cpu_->State();
    map_       = &engine_.Get<PhysicalMap>();
    bus_       = &engine_.Get<MmioBus>();
    cache_     = &engine_.Get<X86TranslationCache>();
    engine_.AttachClock(clock_);
}

void X86MemoryAccess::DeliverDueClockEvents() {
    if (CycleDeadlineReached(cpu_state_->guest_cycle_counter, cpu_state_->guest_cycle_deadline)) {
        host::ClockDispatch(clock_);
    }
}

const uint8_t* X86MemoryAccess::HostReadRun(uint32_t linear) {
    return map_->Read(cpu_->PhysicalOrHalt(linear, kWho), cpu_->AccessCacheability());
}

uint8_t* X86MemoryAccess::HostWriteRun(uint32_t linear, uint32_t bytes) {
    uint8_t* host = map_->Write(cpu_->PhysicalOrHalt(linear, kWho));
    if (host != nullptr) cache_->InvalidateOnRamWrite(host, bytes);
    return host;
}

const MmioRoute& X86MemoryAccess::EnterMmio(uint32_t linear, uint32_t pa, uint32_t bytes, const char* access) {
    DeliverDueClockEvents();
    const MmioRoute* route = bus_->Route(pa);
    if (route == nullptr) {
        engine_.Halt(HaltReason::kUnmappedPhysical, "%s: %u-byte %s at linear 0x%08X reaches PA 0x%08X, which no device decodes",
                     kWho, bytes, access, linear, pa);
    }
    cpu_state_->mmio_access = 1u;
    return *route;
}

template <uint32_t kBytes, MmioWidth kWidth>
uint32_t X86MemoryAccess::LoadPhysical(uint32_t linear, uint32_t pa) {
    if (const uint8_t* host = map_->Read(pa, cpu_->AccessCacheability())) {
        if constexpr (kBytes == 4u) return le::U32(host);
        if constexpr (kBytes == 2u) return le::U16(host);
        if constexpr (kBytes == 1u) return host[0];
    }
    const uint32_t loaded   = EnterMmio(linear, pa, kBytes, "load").Read(pa, kWidth);
    cpu_state_->mmio_access = 0u;
    return loaded;
}

template <uint32_t kBytes, MmioWidth kWidth>
void X86MemoryAccess::StorePhysical(uint32_t linear, uint32_t pa, uint32_t value) {
    if (uint8_t* host = map_->Write(pa)) {
        cache_->InvalidateOnRamWrite(host, kBytes);
        if constexpr (kBytes == 4u) le::Put32(host, value);
        if constexpr (kBytes == 2u) le::Put16(host, static_cast<uint16_t>(value));
        if constexpr (kBytes == 1u) host[0] = static_cast<uint8_t>(value);
        return;
    }
    EnterMmio(linear, pa, kBytes, "store").Write(pa, value, kWidth);
    cpu_state_->mmio_access = 0u;
}

uint32_t X86MemoryAccess::LoadPhysicalDword(uint32_t pa) { return LoadPhysical<4u, MmioWidth::kWord>(pa, pa); }

bool X86MemoryAccess::StoreDecodes(uint32_t pa) { return map_->Write(pa) != nullptr || bus_->Route(pa) != nullptr; }

bool X86MemoryAccess::LinearStoreDecodes(uint32_t linear, uint32_t bytes) {
    return StoreDecodes(cpu_->PhysicalOrHalt(linear, kWho)) &&
           StoreDecodes(cpu_->PhysicalOrHalt(linear + bytes - 1u, kWho));
}

void X86MemoryAccess::StorePhysicalDword(uint32_t pa, uint32_t value) {
    StorePhysical<4u, MmioWidth::kWord>(pa, pa, value);
}

uint32_t X86MemoryAccess::LoadSplit(uint32_t linear, uint32_t bytes) {
    uint32_t value = 0u;
    for (uint32_t i = 0; i < bytes; ++i) {
        const uint32_t at = linear + i;
        value |= LoadPhysical<1u, MmioWidth::kByte>(at, cpu_->PhysicalOrHalt(at, kWho)) << (i * kByteBits);
    }
    return value;
}

void X86MemoryAccess::StoreSplit(uint32_t linear, uint32_t value, uint32_t bytes) {
    uint32_t pa[sizeof(uint32_t)] = {};
    for (uint32_t i = 0; i < bytes; ++i) pa[i] = cpu_->PhysicalOrHalt(linear + i, kWho);
    for (uint32_t i = 0; i < bytes; ++i) {
        StorePhysical<1u, MmioWidth::kByte>(linear + i, pa[i], (value >> (i * kByteBits)) & 0xFFu);
    }
}

template <uint32_t kBytes, MmioWidth kWidth>
uint32_t CERFENGINE_FASTCALL X86MemoryAccess::LoadHelper(uint32_t linear, X86MemoryAccess* mem) {
    if constexpr (kBytes > 1u) {
        if (CrossesPage(linear, kBytes)) return mem->LoadSplit(linear, kBytes);
    }
    return mem->LoadPhysical<kBytes, kWidth>(linear, mem->cpu_->PhysicalOrHalt(linear, kWho));
}

template <uint32_t kBytes, MmioWidth kWidth>
void CERFENGINE_FASTCALL X86MemoryAccess::StoreHelper(uint32_t linear, uint32_t value, X86MemoryAccess* mem) {
    if constexpr (kBytes > 1u) {
        if (CrossesPage(linear, kBytes)) {
            mem->StoreSplit(linear, value, kBytes);
            return;
        }
    }
    mem->StorePhysical<kBytes, kWidth>(linear, mem->cpu_->PhysicalOrHalt(linear, kWho), value);
}

}
