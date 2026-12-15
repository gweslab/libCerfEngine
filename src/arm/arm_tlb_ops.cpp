#include "arm_tlb_ops.h"

#include <bit>
#include <cstring>

namespace cerfengine {

namespace {

bool AnyFilledSet(const ArmTlbUnit* unit) {
    for (uint32_t word : unit->filled_sets) {
        if (word != 0u) return true;
    }
    return false;
}

void ClearFilledSets(ArmTlbUnit* unit) {
    for (uint32_t w = 0; w < kArmTlbSetWords; ++w) {
        uint32_t bits = unit->filled_sets[w];
        unit->filled_sets[w] = 0u;
        while (bits != 0u) {
            const uint32_t set = (w << 5) + static_cast<uint32_t>(std::countr_zero(bits));
            std::memset(&unit->entries[set * kArmTlbWays], 0xFF, kArmTlbWays * sizeof(ArmTlbEntry));
            bits &= bits - 1u;
        }
    }
}

}

void ArmTlbFlushAll(ArmTlbUnit* unit) {
    if (unit->whole_unit_live != 0u) {
        unit->whole_unit_live = 0u;
        std::memset(unit->entries, 0xFF, sizeof(unit->entries));
        std::memset(unit->filled_sets, 0, sizeof(unit->filled_sets));
    } else {
        if (!AnyFilledSet(unit)) return;
        ClearFilledSets(unit);
    }
    ArmTlbSpanTracker* tracker = unit->span_tracker;
    if (!tracker) return;
    for (uint16_t region : tracker->active_regions) {
        tracker->region_refs[region] = 0u;
        tracker->active_region_bits[region >> 5] &= ~(1u << (region & 31u));
    }
    tracker->active_regions.clear();
    std::memset(tracker->entry_bits, 0, sizeof(tracker->entry_bits));
}

namespace {

void SetLargeSpanSlot(ArmTlbUnit* unit, uint32_t slot, bool large) {
    ArmTlbSpanTracker* tracker = unit->span_tracker;
    if (!tracker) return;
    const uint32_t mask = 1u << (slot & 31u);
    uint32_t& bits = tracker->entry_bits[slot >> 5];
    if (large)
        bits |= mask;
    else
        bits &= ~mask;
}

void TrackLargeSpan(ArmTlbUnit* unit, uint32_t slot, bool add) {
    const ArmTlbEntry& entry = unit->entries[slot];
    if (!ArmTlbEntryIsWideSpan(entry)) {
        SetLargeSpanSlot(unit, slot, false);
        return;
    }
    ArmTlbSpanTracker* tracker = unit->span_tracker;
    if (!tracker) return;
    const uint32_t span_bytes = 1u << entry.span_shift;
    const uint32_t page = ArmTlbEntryPage(entry);
    const uint32_t first = (page & ~(span_bytes - 1u)) >> kArmSectionShift;
    const uint32_t last = ((page & ~(span_bytes - 1u)) + span_bytes - 1u) >>
                          kArmSectionShift;
    const uint32_t count = last - first + 1u;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t region = first + i;
        uint16_t& refs = tracker->region_refs[region];
        if (add) {
            if (refs == 0u) {
                const uint32_t mask = 1u << (region & 31u);
                uint32_t& active = tracker->active_region_bits[region >> 5];
                if ((active & mask) == 0u) {
                    active |= mask;
                    tracker->active_regions.push_back(static_cast<uint16_t>(region));
                }
            }
            ++refs;
        } else {
            --refs;
        }
    }
    SetLargeSpanSlot(unit, slot, add);
}

ArmTlbEntry& PrepareInsert(ArmTlbUnit* unit, uint32_t base) {
    TrackLargeSpan(unit, base + kArmTlbWays - 1u, false);
    ArmTlbEntry& entry = ArmTlbInsertSlot(unit, base);
    if (ArmTlbSpanTracker* tracker = unit->span_tracker) {
        uint32_t& bits = tracker->entry_bits[base >> 5];
        const uint32_t field = ArmTlbSpanBitField(base);
        bits = (bits & ~field) | ((((bits & field) << 1)) & field);
    }
    return entry;
}

void FillTagged(ArmTlbUnit* unit, uint32_t folded_va, uint32_t tag, uintptr_t va_addend,
                uint32_t pa, uint8_t asid, bool global, bool writable, uint32_t span_bytes) {
    const uint32_t base = ArmTlbSetBase(folded_va);
    ArmTlbNoteFilledSet(unit, base);
    ArmTlbEntry* e = nullptr;
    for (uint32_t w = 0; w < kArmTlbWays; ++w) {
        ArmTlbEntry& c = unit->entries[base + w];
        if (c.tag == tag && c.asid == asid &&
            c.global == (global ? 1u : 0u)) {
            TrackLargeSpan(unit, base + w, false);
            ArmTlbPromote(unit, base, static_cast<int>(w));
            e = &unit->entries[base];
            break;
        }
    }
    if (!e) e = &PrepareInsert(unit, base);
    e->tag       = tag;
    e->va_addend = va_addend;
    e->pa_page   = pa & kArmTlbPageMask;
    e->asid      = asid;
    e->global    = global ? 1u : 0u;
    e->writable  = writable ? 1u : 0u;
    e->span_shift = static_cast<uint8_t>(std::countr_zero(span_bytes));
    TrackLargeSpan(unit, base, true);
}

}

ArmTlbInvalidation ArmTlbInvalidateByVa(ArmTlbUnit* unit,
                                        uint32_t process_id, uint32_t va) {
    va = ArmFcseFold(va, process_id);
    const uint32_t page = va & 0xFFFFF000u;
    const uint32_t base = ArmTlbSetBase(va);
    uint32_t span_shift = 12u;

    /* ARM DDI 0406C.d B3.10.1. */
    ArmTlbSpanTracker* tracker = unit->span_tracker;
    if (!tracker || tracker->region_refs[page >> kArmSectionShift] == 0u) {
        for (uint32_t w = 0; w < kArmTlbWays; ++w) {
            ArmTlbEntry& entry = unit->entries[base + w];
            if (entry.tag != kArmTlbInvalidTag && ArmTlbEntryPage(entry) == page) {
                entry.tag = kArmTlbInvalidTag;
            }
        }
    } else {
        for (uint32_t word = 0; word < kArmTlbSpanBitWords; ++word) {
            uint32_t bits = tracker->entry_bits[word];
            while (bits != 0u) {
                const uint32_t bit = std::countr_zero(bits);
                const uint32_t slot = (word << 5) + bit;
                ArmTlbEntry& entry = unit->entries[slot];
                const uint32_t entry_page = ArmTlbEntryPage(entry);
                const uint32_t entry_span = 1u << entry.span_shift;
                const uint32_t entry_mask = ~(entry_span - 1u);
                if ((entry_page & entry_mask) == (page & entry_mask)) {
                    if (entry.span_shift > span_shift) span_shift = entry.span_shift;
                    TrackLargeSpan(unit, slot, false);
                    entry.tag = kArmTlbInvalidTag;
                }
                bits &= bits - 1u;
            }
        }
        for (uint32_t w = 0; w < kArmTlbWays; ++w) {
            ArmTlbEntry& entry = unit->entries[base + w];
            if (!ArmTlbEntryIsWideSpan(entry) && entry.tag != kArmTlbInvalidTag &&
                ArmTlbEntryPage(entry) == page) {
                entry.tag = kArmTlbInvalidTag;
            }
        }
    }
    const uint32_t span_bytes = 1u << span_shift;
    const uint32_t span_mask = ~(span_bytes - 1u);
    return {page & span_mask, span_bytes};
}

void ArmTlbInvalidateByPa(ArmTlbUnit* unit, uint32_t pa, uint32_t bytes) {
    if (bytes == 0u || (unit->whole_unit_live == 0u && !AnyFilledSet(unit))) return;
    const uint64_t end = uint64_t(pa) + bytes;
    for (uint32_t slot = 0; slot < kArmTlbSets * kArmTlbWays; ++slot) {
        ArmTlbEntry& entry = unit->entries[slot];
        if (entry.tag == kArmTlbInvalidTag || (entry.tag & kArmTlbIoTagBit) != 0u) continue;
        const uint64_t span  = uint64_t{1} << entry.span_shift;
        const uint64_t first = entry.pa_page - (ArmTlbEntryPage(entry) & (span - 1u));
        if (first >= end || first + span <= pa) continue;
        TrackLargeSpan(unit, slot, false);
        entry.tag = kArmTlbInvalidTag;
    }
}

void FillFastTlb(ArmTlbUnit* unit, uint32_t folded_va, uint8_t* host,
                 uint32_t pa, uint8_t asid, bool global, bool writable,
                 uint32_t span_bytes) {
    FillTagged(unit, folded_va, folded_va & kArmTlbPageMask,
               reinterpret_cast<uintptr_t>(host) - folded_va, pa, asid, global, writable, span_bytes);
}

void FillFastTlbIo(ArmTlbUnit* unit, uint32_t folded_va, uint32_t pa,
                   uint8_t asid, bool global, bool writable,
                   uint32_t span_bytes) {
    FillTagged(unit, folded_va, (folded_va & kArmTlbPageMask) | kArmTlbIoTagBit, 0, pa, asid,
               global, writable, span_bytes);
}

void FillFastTlbSubpage(ArmTlbUnit* unit, uint32_t folded_va, uint8_t* host,
                        uint32_t pa, uint8_t asid, bool global, uint32_t access,
                        uint32_t span_bytes) {
    const uint32_t page = folded_va & kArmTlbPageMask;
    const uint32_t base = ArmTlbSetBase(folded_va);
    for (uint32_t w = 0; w < kArmTlbWays; ++w) {
        ArmTlbEntry& c = unit->entries[base + w];
        const bool same_page =
            c.tag == page || (c.tag & kArmTlbSubpageKindMask) == (page | kArmTlbSubpageTagBit);
        if (same_page && c.asid == asid && c.global == (global ? 1u : 0u)) {
            TrackLargeSpan(unit, base + w, false);
            c.tag = kArmTlbInvalidTag;
        }
    }
    const uint32_t tag = page | kArmTlbSubpageTagBit | ((access & 0xFFu) << kArmTlbSubpageAccessShift);
    FillTagged(unit, folded_va, tag, reinterpret_cast<uintptr_t>(host) - folded_va, pa, asid,
               global, false, span_bytes);
}

}
