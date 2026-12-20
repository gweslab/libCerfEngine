#pragma once

#include "../dram_pa_translation_cache.h"

namespace cerfengine {

class X86Cpu;

class X86TranslationCache : public DramPaTranslationCache {
public:
    using DramPaTranslationCache::DramPaTranslationCache;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

private:
    bool ProbeExecutingFetch(ExecutingFetch* fetch) override;
    bool InsideBlockDeviceAccess() const override;

    X86Cpu* cpu_ = nullptr;
};

}
