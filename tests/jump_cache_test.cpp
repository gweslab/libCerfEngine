#include "test_host.h"

#include <cerfengine/isa_block_space.h>

#include <memory>

namespace {

using cerfengine::IsaBlockSpace;
using cerfengine::kBlockPrivileged;
using cerfengine::kJumpCacheTouchedLimit;

constexpr uint32_t kBase = 0x80010000u;

uint32_t Va(uint32_t n) {
    return kBase + n * 4u;
}

void* Native(uint32_t n) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(0x1000u + n));
}

bool Hits(const IsaBlockSpace& space, uint32_t n) {
    return space.JumpCacheLookup(kBlockPrivileged, Va(n)) == Native(n);
}

uint32_t PagesInUse(const IsaBlockSpace& space) {
    uint32_t total = 0;
    for (uint16_t count : space.jump_cache_pages) total += count;
    return total;
}

void Insert(IsaBlockSpace& space, uint32_t first, uint32_t count) {
    for (uint32_t n = first; n < first + count; ++n) {
        space.JumpCacheInsert(kBlockPrivileged, Va(n), Native(n), nullptr);
    }
}

void FlushClearsTouchedEntries() {
    auto space = std::make_unique<IsaBlockSpace>();
    space->JumpCacheFlush();
    Insert(*space, 0u, 3u);
    TEST_CHECK(Hits(*space, 0u) && Hits(*space, 2u));
    space->JumpCacheFlush();
    for (uint32_t n = 0; n < 3u; ++n) TEST_CHECK(!Hits(*space, n));
    TEST_CHECK(PagesInUse(*space) == 0u);
    Insert(*space, 0u, 1u);
    TEST_CHECK(Hits(*space, 0u));
}

void FlushPastTheTouchedLimitClearsEverything() {
    auto space = std::make_unique<IsaBlockSpace>();
    space->JumpCacheFlush();
    Insert(*space, 0u, kJumpCacheTouchedLimit + 20u);
    TEST_CHECK(Hits(*space, kJumpCacheTouchedLimit + 19u));
    space->JumpCacheFlush();
    for (uint32_t n = 0; n < kJumpCacheTouchedLimit + 20u; ++n) TEST_CHECK(!Hits(*space, n));
    TEST_CHECK(PagesInUse(*space) == 0u);
    Insert(*space, 7u, 1u);
    space->JumpCacheFlush();
    TEST_CHECK(!Hits(*space, 7u));
}

void RetainKeepsOnlyChosenEntries() {
    auto space = std::make_unique<IsaBlockSpace>();
    space->JumpCacheFlush();
    Insert(*space, 0u, 4u);
    const bool listed = space->JumpCacheRetain([](uint32_t index) { return (index & 1u) == 0u; });
    TEST_CHECK(listed);
    TEST_CHECK(Hits(*space, 0u) && Hits(*space, 2u));
    TEST_CHECK(!Hits(*space, 1u) && !Hits(*space, 3u));
    TEST_CHECK(PagesInUse(*space) == 2u);
    space->JumpCacheFlush();
    TEST_CHECK(!Hits(*space, 0u) && !Hits(*space, 2u));
    TEST_CHECK(PagesInUse(*space) == 0u);
}

void RetainRefusesPastTheTouchedLimit() {
    auto space = std::make_unique<IsaBlockSpace>();
    space->JumpCacheFlush();
    Insert(*space, 0u, kJumpCacheTouchedLimit + 1u);
    uint32_t asked = 0;
    TEST_CHECK(!space->JumpCacheRetain([&](uint32_t) { return ++asked != 0u; }));
    TEST_CHECK(asked == 0u);
}

void InsertAdvancesTheStamp() {
    auto space = std::make_unique<IsaBlockSpace>();
    space->JumpCacheFlush();
    const uint32_t index  = IsaBlockSpace::JumpCacheIndex(Va(5u));
    const uint32_t before = space->jump_cache_stamp[index];
    Insert(*space, 5u, 1u);
    Insert(*space, 5u, 1u);
    TEST_CHECK(space->jump_cache_stamp[index] == before + 2u);
}

}

int main() {
    FlushClearsTouchedEntries();
    FlushPastTheTouchedLimitClearsEverything();
    RetainKeepsOnlyChosenEntries();
    RetainRefusesPastTheTouchedLimit();
    InsertAdvancesTheStamp();
    std::printf("jump_cache_test passed\n");
    return 0;
}
