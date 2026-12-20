#include <cerfengine/bus_master_coherence.h>

#include <cerfengine/physical_map.h>

#include "dram_pa_translation_cache.h"

namespace cerfengine {

CERFENGINE_REGISTER(BusMasterCoherence);

bool BusMasterCoherence::ShouldRegister() {
    const Isa isa = engine_.GetSetup().isa;
    return isa == Isa::kSh || isa == Isa::kX86;
}

void BusMasterCoherence::OnReady() {
    translations_ = &engine_.Get<DramPaTranslationCache>();
    map_          = &engine_.Get<PhysicalMap>();
}

void BusMasterCoherence::AfterWrite(uint32_t pa, uint32_t bytes) {
    if (const uint8_t* host = map_->Write(pa)) translations_->InvalidateBusMasterWrite(host, bytes);
}

}
