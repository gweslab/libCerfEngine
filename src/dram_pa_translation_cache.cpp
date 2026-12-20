#include "dram_pa_translation_cache.h"

#include <cerfengine/physical_map.h>

#include "host_platform.h"

namespace cerfengine {

void DramPaTranslationCache::OnReady() {
    map_                           = &engine_.Get<PhysicalMap>();
    const DramHostRegions& regions = engine_.Get<DramHostRegions>();
    dram_                          = regions.Table();
    arena_.Initialize(engine_);
    const DramSpan span = regions.PaSpan();
    blocks_.Initialize(engine_, span.low >> 12, (span.high - span.low) >> 12);
}

void DramPaTranslationCache::Flush() {
    arena_.Flush();
    blocks_.FlushAll();
}

bool DramPaTranslationCache::TryBlockIndexKey(uint32_t pa, uint32_t* key) {
    const uint8_t* fetched   = map_->Fetch(pa, Cacheability::kCached);
    const uint32_t canonical = dram_.CanonicalPa(fetched);
    if (canonical != DramHostTable::kNotDram) {
        *key = canonical;
        return true;
    }
    if (map_->Write(pa) == fetched) return false;
    *key = kBlockUnindexed;
    return true;
}

void DramPaTranslationCache::RemoveWritten(const uint8_t* host, uint32_t bytes, bool block_executing) {
    const uint32_t lo = dram_.CanonicalPa(host);
    if (lo == DramHostTable::kNotDram || !blocks_.PageHasBlocks(lo)) return;
    const uint32_t hi = lo + bytes - 1u;
    if (!blocks_.RangeHitsBlock(lo, hi, lo, hi)) return;
    ExecutingFetch writer{};
    uint32_t       writer_key = 0u;
    const bool     own_block  = block_executing && ProbeExecutingFetch(&writer) &&
                           TryBlockIndexKey(writer.pa, &writer_key) && writer_key != kBlockUnindexed &&
                           blocks_.RangeHitsBlock(lo, hi, writer_key, writer_key + 1u);
    if (own_block) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "DramPaTranslationCache: %u-byte write at PC 0x%08X rewrites the translated block that holds it",
                     bytes, writer.pc);
    }
    const platform::CodeWriteScope write;
    blocks_.RemoveRange(lo, hi);
}

uint32_t DramPaTranslationCache::BlockIndexKey(uint32_t phys_start, uint32_t guest_pc) {
    uint32_t key = 0u;
    if (TryBlockIndexKey(phys_start, &key)) return key;
    engine_.Halt(HaltReason::kUnimplemented,
                 "DramPaTranslationCache: block at PA 0x%08X PC 0x%08X lies in writable memory outside DRAM",
                 phys_start, guest_pc);
}

}
