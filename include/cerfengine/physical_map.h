#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "cacheability.h"
#include "engine.h"
#include "physical_memory_host.h"

namespace cerfengine {

class PhysicalMap : public EngineService {
public:
    using EngineService::EngineService;

    void OnReady() override;

    uint8_t* Read(uint32_t pa, Cacheability cacheability) { return Load<false>(pa, cacheability); }
    uint8_t* Fetch(uint32_t pa, Cacheability cacheability) { return Load<true>(pa, cacheability); }

    uint8_t* Write(uint32_t pa) {
        if (const PhysicalPage* table = tables_[pa >> kTableShift].get()) {
            const PhysicalPage& page = table[(pa >> kPageShift) & kPageIndexMask];
            if (page.read != nullptr) {
                return page.write != nullptr ? page.write + (pa & kPageOffsetMask) : nullptr;
            }
        }
        return WriteMiss(pa);
    }

    uint8_t* PeekRead(uint32_t pa, Cacheability cacheability) const { return Peek<false>(pa, cacheability); }
    uint8_t* PeekFetch(uint32_t pa, Cacheability cacheability) const { return Peek<true>(pa, cacheability); }
    uint8_t* PeekWrite(uint32_t pa) const;

    uint8_t* PeekHost(uint32_t pa) const {
        uint8_t* w = PeekWrite(pa);
        return w ? w : PeekRead(pa, Cacheability::kCached);
    }

    std::optional<uint8_t*> PeekHostRead(uint32_t pa) const {
        uint8_t* host = PeekRead(pa, Cacheability::kCached);
        if (!host) return std::nullopt;
        return host;
    }

    void Invalidate();
    void InvalidateRange(uint32_t pa, uint32_t bytes);

private:
    static constexpr uint32_t kPageShift      = 12u;
    static constexpr uint32_t kTableShift     = 22u;
    static constexpr uint32_t kTableCount     = 1u << (32u - kTableShift);
    static constexpr uint32_t kPagesPerTable  = 1u << (kTableShift - kPageShift);
    static constexpr uint32_t kPageIndexMask  = kPagesPerTable - 1u;
    static constexpr uint32_t kPageOffsetMask = (1u << kPageShift) - 1u;

    template <bool kFetch>
    static bool Routes(const PhysicalPage& page, Cacheability cacheability) {
        return page.bus_routed && !(kFetch && page.fetch_backing) && cacheability != Cacheability::kCached;
    }

    template <bool kFetch>
    uint8_t* Load(uint32_t pa, Cacheability cacheability) {
        if (const PhysicalPage* table = tables_[pa >> kTableShift].get()) {
            const PhysicalPage& page = table[(pa >> kPageShift) & kPageIndexMask];
            if (page.read != nullptr) {
                if (Routes<kFetch>(page, cacheability)) return RoutedRead(pa, cacheability);
                return page.read + (pa & kPageOffsetMask);
            }
        }
        return LoadMiss<kFetch>(pa, cacheability);
    }

    template <bool kFetch>
    uint8_t* LoadMiss(uint32_t pa, Cacheability cacheability);
    template <bool kFetch>
    uint8_t* Peek(uint32_t pa, Cacheability cacheability) const;

    uint8_t* RoutedRead(uint32_t pa, Cacheability cacheability) const;
    uint8_t* WriteMiss(uint32_t pa);
    uint8_t* Fill(uint32_t pa, bool write, PhysicalPage& page);

    void*                           host_ = nullptr;
    std::unique_ptr<PhysicalPage[]> tables_[kTableCount];
};

}
