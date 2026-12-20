#pragma once

#include <cstdint>

#include <cerfengine/engine.h>
#include <cerfengine/isa_block_space.h>

#include "dram_host_regions.h"
#include "jit_code_arena.h"

namespace cerfengine {

class PhysicalMap;

class DramPaTranslationCache : public EngineService {
public:
    using EngineService::EngineService;

    void OnReady() override;

    JitCodeArena&  Arena() { return arena_; }
    IsaBlockSpace& Space() { return blocks_; }

    void Flush();

    uint32_t BlockIndexKey(uint32_t phys_start, uint32_t guest_pc);

    void InvalidateOnRamWrite(const uint8_t* host, uint32_t bytes) { RemoveWritten(host, bytes, true); }
    void InvalidateBusMasterWrite(const uint8_t* host, uint32_t bytes) {
        RemoveWritten(host, bytes, InsideBlockDeviceAccess());
    }

protected:
    struct ExecutingFetch {
        uint32_t pc;
        uint32_t pa;
    };

    bool TryBlockIndexKey(uint32_t pa, uint32_t* key);

    virtual bool ProbeExecutingFetch(ExecutingFetch* fetch) = 0;
    virtual bool InsideBlockDeviceAccess() const               = 0;

    JitCodeArena  arena_;
    IsaBlockSpace blocks_;
    DramHostTable dram_;
    PhysicalMap*  map_ = nullptr;

private:
    void RemoveWritten(const uint8_t* host, uint32_t bytes, bool block_executing);
};

}
