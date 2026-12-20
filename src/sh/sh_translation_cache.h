#pragma once

#include <cstdint>

#include "../dram_pa_translation_cache.h"

namespace cerfengine {

struct ShCpuState;

class ShTranslationCache : public DramPaTranslationCache {
public:
    using DramPaTranslationCache::DramPaTranslationCache;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kSh; }
    void OnReady() override;

private:
    bool ProbeExecutingFetch(ExecutingFetch* fetch) override;
    bool InsideBlockDeviceAccess() const override;

    ShCpuState* cpu_state_ = nullptr;
};

}
