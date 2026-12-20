#pragma once

#include <cstdint>

#include "engine.h"

namespace cerfengine {

class DramPaTranslationCache;
class PhysicalMap;

class BusMasterCoherence : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override;
    void OnReady() override;

    void AfterWrite(uint32_t pa, uint32_t bytes);

private:
    DramPaTranslationCache* translations_ = nullptr;
    PhysicalMap*            map_          = nullptr;
};

}
