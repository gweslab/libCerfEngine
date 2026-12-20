#pragma once

#include <cstdint>

#include <cerfengine/cacheability.h>
#include <cerfengine/engine.h>

#include "../cerfir/cerfir_guest_model.h"
#include "cerfir/x86_ir_codegen.h"
#include "x86_decoded_insn.h"

namespace cerfengine {

class JitBlockEmitter;
class PhysicalMap;
class X86Cpu;
class X86Decoder;
class X86TranslationCache;
struct JitBlock;
struct X86CpuState;

class X86BlockCompiler : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    void* FindBlockNativeStart(uint32_t lip);
    void* Compile(uint32_t lip);
    void  SetPredecessor(uint32_t lip) { predecessor_lip_ = lip; }

private:
    static constexpr uint32_t kMaxBlockInsns = 64;
    static constexpr uint32_t kPageBytes     = 0x1000;
    static constexpr const char* kWho        = "X86BlockCompiler";

    X86BlockContext Context() const;
    uint32_t        FetchPa(uint32_t linear) const;
    bool            Matches(const JitBlock* blk, uint32_t phys_start) const;
    X86InsnBytes    FetchInsnBytes(uint32_t linear) const;
    [[noreturn]] void HaltOnFetch(uint32_t linear, const X86InsnBytes& bytes) const;
    uint32_t        DecodeBlock(uint32_t lip);

    X86DecodedInsn       insns_[kMaxBlockInsns]{};
    cerfir::BlockLink    link_{};
    uint32_t             predecessor_lip_ = 0;
    uint32_t             tail_split_      = 0;
    uint32_t             tail_page_pa_    = 0;
    bool                 report_compiles_ = false;
    Cacheability         cacheability_    = Cacheability::kUnmodeled;
    const X86Cpu*        cpu_             = nullptr;
    const X86CpuState*   cpu_state_       = nullptr;
    PhysicalMap*         map_             = nullptr;
    X86TranslationCache* cache_           = nullptr;
    X86IrCodegen*        codegen_         = nullptr;
    X86Decoder*          decoder_         = nullptr;
    JitBlockEmitter*     emitter_         = nullptr;
};

}
