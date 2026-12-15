#include <cerfengine/physical_map.h>

#include <algorithm>

namespace cerfengine {

CERFENGINE_REGISTER(PhysicalMap);

void PhysicalMap::OnReady() {
    host_ = engine_.GetSetup().memory;
}

uint8_t* PhysicalMap::RoutedRead(uint32_t pa, Cacheability cacheability) const {
    if (cacheability == Cacheability::kUnmodeled) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "PhysicalMap: read of routed PA 0x%08X through a mapping whose cacheability is not modeled", pa);
    }
    return nullptr;
}

template <bool kFetch>
uint8_t* PhysicalMap::LoadMiss(uint32_t pa, Cacheability cacheability) {
    PhysicalPage   page;
    uint8_t* const byte = Fill(pa, false, page);
    if (byte != nullptr && Routes<kFetch>(page, cacheability)) return RoutedRead(pa, cacheability);
    return byte;
}

template uint8_t* PhysicalMap::LoadMiss<false>(uint32_t pa, Cacheability cacheability);
template uint8_t* PhysicalMap::LoadMiss<true>(uint32_t pa, Cacheability cacheability);

uint8_t* PhysicalMap::WriteMiss(uint32_t pa) {
    PhysicalPage page;
    return Fill(pa, true, page);
}

uint8_t* PhysicalMap::Fill(uint32_t pa, bool write, PhysicalPage& page) {
    uint8_t* const byte = host::PhysicalTranslate(host_, pa, write, page);
    if (page.read == nullptr) return byte;

    uint8_t* const expected = write ? page.write : page.read;
    if (byte != (expected != nullptr ? expected + (pa & kPageOffsetMask) : nullptr)) {
        engine_.Panic("PhysicalMap: the host maps PA 0x%08X to %p, but its page to %p",
                      pa, static_cast<void*>(byte), static_cast<void*>(expected));
    }
    std::unique_ptr<PhysicalPage[]>& table = tables_[pa >> kTableShift];
    if (!table) table = std::make_unique<PhysicalPage[]>(kPagesPerTable);
    table[(pa >> kPageShift) & kPageIndexMask] = page;
    return byte;
}

template <bool kFetch>
uint8_t* PhysicalMap::Peek(uint32_t pa, Cacheability cacheability) const {
    PhysicalPage   page;
    uint8_t* const byte = host::PhysicalTranslate(host_, pa, false, page);
    if (byte != nullptr && Routes<kFetch>(page, cacheability)) return RoutedRead(pa, cacheability);
    return byte;
}

template uint8_t* PhysicalMap::Peek<false>(uint32_t pa, Cacheability cacheability) const;
template uint8_t* PhysicalMap::Peek<true>(uint32_t pa, Cacheability cacheability) const;

uint8_t* PhysicalMap::PeekWrite(uint32_t pa) const {
    PhysicalPage page;
    return host::PhysicalTranslate(host_, pa, true, page);
}

void PhysicalMap::InvalidateRange(uint32_t pa, uint32_t bytes) {
    if (bytes == 0u) return;
    const uint32_t first = pa >> kPageShift;
    const uint32_t last  = static_cast<uint32_t>((uint64_t(pa) + bytes - 1u) >> kPageShift);
    for (uint32_t page = first; page <= last; ++page) {
        if (PhysicalPage* table = tables_[page >> (kTableShift - kPageShift)].get())
            table[page & kPageIndexMask] = PhysicalPage{};
    }
}

void PhysicalMap::Invalidate() {
    for (std::unique_ptr<PhysicalPage[]>& table : tables_) {
        if (table) std::fill_n(table.get(), kPagesPerTable, PhysicalPage{});
    }
}

}
