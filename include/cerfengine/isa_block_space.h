#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "jit_block_index.h"

namespace cerfengine {

constexpr uint32_t kJumpCacheSize = 4096;

constexpr uint32_t kBlockUnindexed = 0xFFFFFFFFu;

constexpr uint32_t kBlockPrivileged     = 0;
constexpr uint32_t kBlockUser           = 1;
constexpr uint32_t kBlockSupervisor     = 2;
constexpr uint32_t kBlockPrivilegeCount = 3;

constexpr uint32_t kJumpCacheNoKey = 0xFFFFFFFFu;

constexpr uint32_t kJumpCachePageBuckets = 1024;

constexpr uint32_t kJumpCacheTouchedLimit = kJumpCacheSize / 8u;
constexpr uint32_t kJumpCacheAllTouched   = kJumpCacheTouchedLimit + 1u;

struct JumpCacheEntry {
    uint32_t key[kBlockPrivilegeCount];
    void*    native;
#if UINTPTR_MAX > 0xFFFFFFFFu
    uint64_t pad;
#endif
};

static_assert((sizeof(JumpCacheEntry) & (sizeof(JumpCacheEntry) - 1u)) == 0u,
              "a jump-cache entry has a power-of-two size");

constexpr int32_t JumpCacheKeyDisp(uint32_t privilege) {
    return static_cast<int32_t>(offsetof(JumpCacheEntry, key) + privilege * sizeof(uint32_t));
}

struct BlockIndexSet {
    JitBlockIndex global;
    JitBlockIndex per_asid[256];
    uint32_t      asid_populated[8] = {};

    JitBlockIndex& Index(bool global_page, uint8_t asid) {
        return global_page ? global : per_asid[asid];
    }

    void MarkPopulated(uint8_t asid) {
        asid_populated[asid >> 5] |= (1u << (asid & 31u));
    }

    void Initialize(cerfengine::Engine& engine) {
        global.Initialize(engine);
        for (auto& t : per_asid) t.Initialize(engine);
    }

    void Flush() {
        global.Flush();
        for (uint32_t w = 0; w < 8u; ++w) {
            uint32_t bits = asid_populated[w];
            if (!bits) continue;
            for (uint32_t b = 0; b < 32u; ++b) {
                if (bits & (1u << b)) per_asid[(w << 5) + b].Flush();
            }
            asid_populated[w] = 0;
        }
    }
};

struct IsaBlockSpace {
    BlockIndexSet  indices[kBlockPrivilegeCount];
    JumpCacheEntry jump_cache[kJumpCacheSize];
    JitBlock*      jump_cache_blk[kJumpCacheSize];
    uint16_t       jump_cache_pages[kJumpCachePageBuckets];
    uint16_t       jump_cache_touched[kJumpCacheTouchedLimit];
    uint32_t       jump_cache_listed[kJumpCacheSize / 32u];
    uint32_t       jump_cache_touched_count = kJumpCacheAllTouched;
    uint32_t       jump_cache_stamp[kJumpCacheSize]{};

    std::vector<JitBlock*> page_heads;
    uint32_t               page_base  = 0;
    uint32_t               page_count = 0;

    static uint32_t JumpCacheIndex(uint32_t folded_va) {
        return (folded_va >> 2) & (kJumpCacheSize - 1u);
    }

    static uint32_t JumpCacheLiveKey(const JumpCacheEntry& e) {
        for (uint32_t key : e.key) {
            if (key != kJumpCacheNoKey) return key;
        }
        return kJumpCacheNoKey;
    }

    static uint32_t JumpCachePageBucket(uint32_t key) {
        return (key >> 12) & (kJumpCachePageBuckets - 1u);
    }

    static bool JumpCacheInserted(const JumpCacheEntry& e) {
        for (uint32_t key : e.key) {
            if (key == kJumpCacheNoKey) return true;
        }
        return false;
    }

    void JumpCacheClearEntry(uint32_t index) {
        JumpCacheEntry& e = jump_cache[index];
        if (JumpCacheInserted(e)) --jump_cache_pages[JumpCachePageBucket(JumpCacheLiveKey(e))];
        for (uint32_t& key : e.key) key = 0;
        e.native              = nullptr;
        jump_cache_blk[index] = nullptr;
    }

    void JumpCacheNoteTouched(uint32_t index) {
        uint32_t&      word = jump_cache_listed[index >> 5];
        const uint32_t bit  = 1u << (index & 31u);
        if ((word & bit) != 0u) return;
        word |= bit;
        if (jump_cache_touched_count < kJumpCacheTouchedLimit) {
            jump_cache_touched[jump_cache_touched_count] = static_cast<uint16_t>(index);
        }
        if (jump_cache_touched_count < kJumpCacheAllTouched) ++jump_cache_touched_count;
    }

    void JumpCacheFlush() {
        if (jump_cache_touched_count >= kJumpCacheAllTouched) {
            std::memset(jump_cache, 0, sizeof(jump_cache));
            std::memset(jump_cache_blk, 0, sizeof(jump_cache_blk));
            std::memset(jump_cache_pages, 0, sizeof(jump_cache_pages));
            std::memset(jump_cache_listed, 0, sizeof(jump_cache_listed));
        } else {
            for (uint32_t i = 0; i < jump_cache_touched_count; ++i) {
                const uint32_t index = jump_cache_touched[i];
                JumpCacheClearEntry(index);
                jump_cache_listed[index >> 5] &= ~(1u << (index & 31u));
            }
        }
        jump_cache_touched_count = 0;
    }

    template <typename Keep>
    bool JumpCacheRetain(Keep keep) {
        if (jump_cache_touched_count >= kJumpCacheAllTouched) return false;
        for (uint32_t i = 0; i < jump_cache_touched_count; ++i) {
            const uint32_t index = jump_cache_touched[i];
            if (JumpCacheInserted(jump_cache[index]) && !keep(index)) JumpCacheClearEntry(index);
        }
        return true;
    }

    void JumpCacheClearPage(uint32_t page_va) {
        const uint32_t base = page_va & 0xFFFFF000u;
        if (jump_cache_pages[JumpCachePageBucket(base)] == 0u) return;
        const uint32_t first = JumpCacheIndex(base);
        for (uint32_t index = first; index < first + 0x400u; ++index) {
            if ((JumpCacheLiveKey(jump_cache[index]) & 0xFFFFF000u) == base) {
                JumpCacheClearEntry(index);
            }
        }
    }

    void JumpCacheClearRange(uint32_t base_va, uint32_t span_bytes);

    void* JumpCacheLookup(uint32_t privilege, uint32_t folded_va) const {
        const JumpCacheEntry& e = jump_cache[JumpCacheIndex(folded_va)];
        return e.key[privilege] == folded_va ? e.native : nullptr;
    }

    const JumpCacheEntry* JumpCacheProbe(uint32_t privilege, uint32_t folded_va) const {
        const JumpCacheEntry& e = jump_cache[JumpCacheIndex(folded_va)];
        return e.key[privilege] == folded_va ? &e : nullptr;
    }

    JitBlock* JumpCacheBlock(const JumpCacheEntry* e) const {
        return jump_cache_blk[e - jump_cache];
    }

    void JumpCacheInsert(uint32_t privilege, uint32_t folded_va, void* native, JitBlock* blk) {
        const uint32_t  index = JumpCacheIndex(folded_va);
        static_assert(kBlockPrivilegeCount == 3u);
        JumpCacheEntry& e     = jump_cache[index];
        if (JumpCacheInserted(e)) --jump_cache_pages[JumpCachePageBucket(JumpCacheLiveKey(e))];
        ++jump_cache_pages[JumpCachePageBucket(folded_va)];
        e.key[0]              = kJumpCacheNoKey;
        e.key[1]              = kJumpCacheNoKey;
        e.key[2]              = kJumpCacheNoKey;
        e.key[privilege]      = folded_va;
        e.native              = native;
        jump_cache_blk[index] = blk;
        ++jump_cache_stamp[index];
        JumpCacheNoteTouched(index);
    }

    void Initialize(cerfengine::Engine& engine, uint32_t dram_page_base,
                    uint32_t dram_page_count) {
        for (BlockIndexSet& set : indices) set.Initialize(engine);
        JumpCacheFlush();
        page_base  = dram_page_base;
        page_count = dram_page_count;
        page_heads.assign(dram_page_count, nullptr);
    }
    static void ClearJcSlot(uint32_t folded_va, void* ctx) {
        auto* const    sp    = static_cast<IsaBlockSpace*>(ctx);
        const uint32_t index = JumpCacheIndex(folded_va);
        if (JumpCacheLiveKey(sp->jump_cache[index]) == folded_va) sp->JumpCacheClearEntry(index);
    }

    void IndexInsert(JitBlock* outer, JitBlockIndex* owner, uint32_t index_start,
                     uint32_t index_split = 0,
                     uint32_t index_start2 = kBlockUnindexed) {
        outer->owner        = owner;
        outer->page_next[0] = nullptr;
        outer->page_next[1] = nullptr;
        outer->index_start  = index_start;
        outer->index_split  = index_split;
        outer->index_start2 = index_start2;
        LinkIntoPage(outer, 0, index_start >> 12);
        if (index_split != 0 && (index_start2 >> 12) != (index_start >> 12)) {
            LinkIntoPage(outer, 1, index_start2 >> 12);
        }
    }

    void LinkIntoPage(JitBlock* outer, int slot, uint32_t pg) {
        if (pg >= page_base && pg < page_base + page_count) {
            JitBlock*& head = page_heads[pg - page_base];
            outer->page_next[slot] = head;
            head = outer;
        }
    }

    static int LinkSlot(const JitBlock* blk, uint32_t pg) {
        return (blk->index_start >> 12) == pg ? 0 : 1;
    }

    static bool RangesOverlap(uint32_t a_lo, uint32_t a_hi, uint32_t b_lo,
                              uint32_t b_hi) {
        return a_hi >= b_lo && a_lo <= b_hi;
    }

    static bool IntersectsBlock(const JitBlock* blk, uint32_t lo, uint32_t hi) {
        const uint32_t span = blk->guest_end - blk->guest_start;
        if (blk->index_split == 0) {
            return RangesOverlap(blk->index_start, blk->index_start + span, lo, hi);
        }
        return RangesOverlap(blk->index_start,
                             blk->index_start + blk->index_split - 1u, lo, hi) ||
               RangesOverlap(blk->index_start2,
                             blk->index_start2 + (span - blk->index_split), lo, hi);
    }

    bool PageHasBlocks(uint32_t index_addr) const {
        const uint32_t pg = index_addr >> 12;
        if (pg < page_base || pg >= page_base + page_count) return false;
        return page_heads[pg - page_base] != nullptr;
    }

    bool RangeHitsBlock(uint32_t lo, uint32_t hi, uint32_t at_lo, uint32_t at_hi) const {
        for (uint32_t pg = lo >> 12; pg <= (hi >> 12); ++pg) {
            if (pg < page_base || pg >= page_base + page_count) continue;
            for (const JitBlock* blk = page_heads[pg - page_base]; blk != nullptr;
                 blk = blk->page_next[LinkSlot(blk, pg)]) {
                if (IntersectsBlock(blk, lo, hi) && IntersectsBlock(blk, at_lo, at_hi)) return true;
            }
        }
        return false;
    }

    void UnlinkFromPage(JitBlock* outer, int slot) {
        if (slot == 1 &&
            (outer->index_split == 0 ||
             (outer->index_start2 >> 12) == (outer->index_start >> 12))) {
            return;
        }
        const uint32_t pg =
            (slot == 0 ? outer->index_start : outer->index_start2) >> 12;
        if (pg < page_base || pg >= page_base + page_count) return;
        JitBlock** pp = &page_heads[pg - page_base];
        while (JitBlock* b = *pp) {
            if (b == outer) { *pp = b->page_next[slot]; return; }
            pp = &b->page_next[LinkSlot(b, pg)];
        }
    }
    void UnlinkPage(JitBlock* outer) {
        UnlinkFromPage(outer, 0);
        UnlinkFromPage(outer, 1);
    }
    uint32_t RemoveRange(uint32_t lo, uint32_t hi) {
        uint32_t removed = 0;
        const uint32_t pg_lo = lo >> 12;
        const uint32_t pg_hi = hi >> 12;
        for (uint32_t pg = pg_lo; pg <= pg_hi; ++pg) {
            if (pg < page_base || pg >= page_base + page_count) continue;
            JitBlock** pp = &page_heads[pg - page_base];
            while (JitBlock* blk = *pp) {
                const int n = LinkSlot(blk, pg);
                if (!IntersectsBlock(blk, lo, hi)) {
                    pp = &blk->page_next[n];
                } else {
                    *pp = blk->page_next[n];
                    UnlinkFromPage(blk, 1 - n);
                    blk->owner->RemoveNode(blk, &ClearJcSlot, this);
                    ++removed;
                }
            }
        }
        return removed;
    }

    void RemoveBlock(JitBlock* outer) {
        UnlinkPage(outer);
        outer->owner->RemoveNode(outer, &ClearJcSlot, this);
    }
    void FlushAll() {
        for (BlockIndexSet& set : indices) set.Flush();
        JumpCacheFlush();
        for (auto& h : page_heads) h = nullptr;
    }
};

}
