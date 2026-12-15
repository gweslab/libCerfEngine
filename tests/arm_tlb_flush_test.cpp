#include "test_host.h"

#include "arm/arm_tlb_ops.h"

#include <memory>

namespace {

using cerfengine::ArmTlbUnit;

void Fill(ArmTlbUnit& unit, uint32_t va, uint32_t pa) {
    uint8_t* const host = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(0x40000000u));
    cerfengine::FillFastTlb(&unit, va, host, pa, 0u, true, true, 0x1000u);
}

bool Hits(const ArmTlbUnit& unit, uint32_t va) {
    return cerfengine::ArmTlbMatchWay(&unit, cerfengine::ArmTlbSetBase(va), va & cerfengine::kArmTlbPageMask,
                                      0u, false) >= 0;
}

bool AllInvalid(const ArmTlbUnit& unit) {
    for (const cerfengine::ArmTlbEntry& entry : unit.entries) {
        if (entry.tag != cerfengine::kArmTlbInvalidTag) return false;
    }
    return true;
}

bool NoFilledSet(const ArmTlbUnit& unit) {
    for (uint32_t word : unit.filled_sets) {
        if (word != 0u) return false;
    }
    return true;
}

void FlushClearsEveryFilledSet() {
    auto unit = std::make_unique<ArmTlbUnit>();
    cerfengine::ArmTlbFlushAll(unit.get());
    TEST_CHECK(AllInvalid(*unit));
    const uint32_t same_set[] = {0x00010000u, 0x00410000u, 0x00810000u, 0x00C10000u, 0x01010000u};
    for (uint32_t va : same_set) Fill(*unit, va, va + 0x10000000u);
    Fill(*unit, 0x00011000u, 0x10011000u);
    Fill(*unit, 0x80FF0000u, 0x00FF0000u);
    TEST_CHECK(!Hits(*unit, 0x00010000u));
    TEST_CHECK(Hits(*unit, 0x01010000u) && Hits(*unit, 0x00011000u) && Hits(*unit, 0x80FF0000u));
    cerfengine::ArmTlbFlushAll(unit.get());
    TEST_CHECK(AllInvalid(*unit));
    TEST_CHECK(NoFilledSet(*unit));
    cerfengine::ArmTlbFlushAll(unit.get());
    TEST_CHECK(AllInvalid(*unit));
}

void InvalidateByPaFindsFilledEntries() {
    auto unit = std::make_unique<ArmTlbUnit>();
    cerfengine::ArmTlbFlushAll(unit.get());
    cerfengine::ArmTlbInvalidateByPa(unit.get(), 0x10000000u, 0x1000u);
    TEST_CHECK(AllInvalid(*unit));
    Fill(*unit, 0x00020000u, 0x10020000u);
    Fill(*unit, 0x00021000u, 0x10021000u);
    cerfengine::ArmTlbInvalidateByPa(unit.get(), 0x10020000u, 0x1000u);
    TEST_CHECK(!Hits(*unit, 0x00020000u));
    TEST_CHECK(Hits(*unit, 0x00021000u));
    cerfengine::ArmTlbFlushAll(unit.get());
    TEST_CHECK(AllInvalid(*unit));
}

}

int main() {
    FlushClearsEveryFilledSet();
    InvalidateByPaFindsFilledEntries();
    std::printf("arm_tlb_flush_test passed\n");
    return 0;
}
