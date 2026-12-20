#include "x86_block_compiler.h"

#include <cerfengine/isa_block_space.h>
#include <cerfengine/jit_block.h>
#include <cerfengine/physical_map.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "../host_platform.h"
#include "../jit_block_emitter.h"
#include "../steady_clock_ns.h"
#include "x86_decoder.h"
#include "x86_translation_cache.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86BlockCompiler);

void X86BlockCompiler::OnReady() {
    X86Cpu& cpu      = engine_.Get<X86Cpu>();
    cpu_             = &cpu;
    cpu_state_       = cpu.State();
    map_             = &engine_.Get<PhysicalMap>();
    cache_           = &engine_.Get<X86TranslationCache>();
    codegen_         = &engine_.Get<X86IrCodegen>();
    decoder_         = &engine_.Get<X86Decoder>();
    emitter_         = &engine_.Get<JitBlockEmitter>();
    report_compiles_ = engine_.GetSetup().report_block_compiles;
}

X86BlockContext X86BlockCompiler::Context() const {
    return X86BlockContext{cpu_state_->seg[kX86Cs].base, cpu_state_->code_mode};
}

uint32_t X86BlockCompiler::FetchPa(uint32_t linear) const { return cpu_->PhysicalOrHalt(linear, kWho); }

bool X86BlockCompiler::Matches(const JitBlock* blk, uint32_t phys_start) const {
    const X86BlockContext context = Context();
    if (blk->context[0] != context.cs_base || blk->context[1] != context.code_mode) return false;
    if (blk->phys_start != phys_start) return false;
    if (blk->index_split == 0u) return true;
    uint32_t tail = 0u;
    return cpu_->LinearToPa(blk->guest_start + blk->index_split, &tail) && tail == blk->phys_split;
}

X86InsnBytes X86BlockCompiler::FetchInsnBytes(uint32_t linear) const {
    X86InsnBytes      bytes;
    const X86Segment& cs  = cpu_state_->seg[kX86Cs];
    const uint32_t    eip = linear - cs.base;
    if (eip > cs.limit) return bytes;
    const uint32_t beyond = cs.limit - eip;
    const uint32_t window = beyond >= kX86MaxInsnBytes - 1u ? kX86MaxInsnBytes : beyond + 1u;
    for (uint32_t i = 0; i < window; ++i) {
        uint32_t pa = 0u;
        if (!cpu_->LinearToPa(linear + i, &pa)) break;
        const uint8_t* host = map_->PeekFetch(pa, cacheability_);
        if (host == nullptr) break;
        bytes.b[i]  = *host;
        bytes.count = i + 1u;
    }
    return bytes;
}

void X86BlockCompiler::HaltOnFetch(uint32_t linear, const X86InsnBytes& bytes) const {
    const X86Segment& cs  = cpu_state_->seg[kX86Cs];
    const uint32_t    eip = linear - cs.base;
    if (bytes.count == kX86MaxInsnBytes) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86BlockCompiler: instruction at CS:EIP %04X:%08X is longer than 15 bytes (#GP is not modeled)",
                     cs.selector, eip);
    }
    if (eip + bytes.count > cs.limit || eip + bytes.count < eip) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86BlockCompiler: instruction fetch at CS:EIP %04X:%08X runs beyond the CS limit 0x%08X",
                     cs.selector, eip, cs.limit);
    }
    engine_.Halt(HaltReason::kUnmappedPhysical,
                 "X86BlockCompiler: instruction fetch at CS:EIP %04X:%08X reads PA 0x%08X, which no memory backs",
                 cs.selector, eip, FetchPa(linear + bytes.count));
}

uint32_t X86BlockCompiler::DecodeBlock(uint32_t lip) {
    const X86Segment& cs       = cpu_state_->seg[kX86Cs];
    const bool        code32   = (cpu_state_->code_mode & kX86CodeMode32) != 0u;
    const uint64_t    page_end = (uint64_t{lip} | (kPageBytes - 1u)) + 1u;
    tail_split_                = 0u;
    tail_page_pa_              = 0u;
    uint32_t count             = 0;
    uint32_t linear            = lip;
    const uint32_t limit = (cpu_state_->code_mode & kX86CodeModeInterruptShadow) != 0u ? 1u : kMaxBlockInsns;
    while (count < limit) {
        const X86InsnBytes   bytes = FetchInsnBytes(linear);
        const X86DecodedInsn d     = decoder_->Decode(bytes, linear, code32);
        if (d.kind == X86InsnKind::kUndecoded || d.kind == X86InsnKind::kTruncated) {
            if (count != 0u) break;
            if (d.kind == X86InsnKind::kTruncated) HaltOnFetch(linear, bytes);
            engine_.Halt(HaltReason::kUnimplemented,
                         "X86BlockCompiler: opcode %s0x%02X at CS:EIP %04X:%08X is not decoded",
                         d.two_byte != 0u ? "0x0F " : "", d.opcode, cs.selector, linear - cs.base);
        }
        const uint64_t end = uint64_t{linear} + d.length;
        if (end > page_end) {
            if (count != 0u) break;
            tail_split_   = static_cast<uint32_t>(page_end - lip);
            tail_page_pa_ = FetchPa(static_cast<uint32_t>(page_end));
            insns_[count++] = d;
            break;
        }
        insns_[count++] = d;
        if (d.ends_block != 0u || end == page_end) break;
        linear = static_cast<uint32_t>(end);
    }
    return count;
}

void* X86BlockCompiler::FindBlockNativeStart(uint32_t lip) {
    const IsaBlockSpace&  space = cache_->Space();
    const JumpCacheEntry* e     = space.JumpCacheProbe(kBlockPrivileged, lip);
    if (e == nullptr) return nullptr;
    uint32_t pa = 0u;
    if (!cpu_->LinearToPa(lip, &pa)) return nullptr;
    const JitBlock* blk = space.JumpCacheBlock(e);
    if (!Matches(blk, pa)) return nullptr;
    return blk->native_start;
}

void* X86BlockCompiler::Compile(uint32_t lip) {
    const X86Segment& cs = cpu_state_->seg[kX86Cs];
    if (lip - cs.base > cs.limit) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86BlockCompiler: instruction fetch at CS:EIP %04X:%08X beyond the CS limit 0x%08X", cs.selector,
                     lip - cs.base, cs.limit);
    }
    const uint32_t phys_start = FetchPa(lip);
    cacheability_             = cpu_->AccessCacheability();
    IsaBlockSpace& space      = cache_->Space();
    BlockIndexSet& set        = space.indices[kBlockPrivileged];
    JitBlockIndex& idx        = set.Index(true, 0u);

    const JitBlock* reused = JitBlockEmitter::ReuseIndexed(
        space, idx, kBlockPrivileged, lip, false, [&](const JitBlock& blk) { return Matches(&blk, phys_start); });
    if (reused != nullptr) return reused->native_start;

    const uint64_t        start_ns = report_compiles_ ? SteadyClockNs() : 0u;
    const uint32_t        count    = DecodeBlock(lip);
    const X86DecodedInsn& last     = insns_[count - 1u];
    const uint32_t        split_key =
        tail_split_ != 0u ? cache_->BlockIndexKey(tail_page_pa_, lip + tail_split_) : kBlockUnindexed;
    const BlockEmitIndex emit_index{&space,        &set,        &idx,          true, 0u,
                                    cache_->BlockIndexKey(phys_start, lip), tail_split_, split_key,
                                    tail_page_pa_, predecessor_lip_, false};

    struct Target final : BlockEmitTarget {
        X86BlockCompiler* self;
        IsaBlockSpace*    space;
        JitBlockIndex*    idx;
        uint32_t          lip;
        uint32_t          phys_start;
        uint32_t          count;
        X86BlockContext   context;

        size_t Generate(JitBlock* stored, uint8_t* code, uint8_t* code_end) override {
            stored->context[0]    = context.cs_base;
            stored->context[1]    = context.code_mode;
            cerfir::BlockLink& l = self->link_;
            l.Bind(idx, stored, lip, phys_start, space->jump_cache, JumpCacheKeyDisp(kBlockPrivileged), 0u);
            l.native_start  = code;
            l.granule_bytes = kPageBytes;
            return self->codegen_->Generate(self->insns_, count, context, &l, code, code_end);
        }
        void FlushCache() override { self->cache_->Flush(); }
    } target;
    target.self       = this;
    target.space      = &space;
    target.idx        = &idx;
    target.lip        = lip;
    target.phys_start = phys_start;
    target.count      = count;
    target.context    = Context();

    return emitter_->Emit(BlockEmitRequest{&cache_->Arena(), &emit_index, lip, lip,
                                           last.linear + last.length - 1u, phys_start, kBlockPrivileged, count,
                                           start_ns},
                          target);
}

}
