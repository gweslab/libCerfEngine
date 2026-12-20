#pragma once

#include <cstdint>

#include <cerfengine/engine.h>
#include <cerfengine/x86/x86_cpu_state.h>

#include "x86_segment_loader.h"

namespace cerfengine {

class X86Cpu;
class X86MemoryAccess;

class X86TaskState : public EngineService {
public:
    enum class Source : uint32_t { kJump, kCall, kIret };

    struct InnerStack {
        uint32_t ss;
        uint32_t esp;
    };

    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static bool IsTss(uint32_t high);

    uint32_t   Switch(Source source, uint32_t selector, const X86SegmentLoader::Descriptor& tss, uint32_t return_eip);
    uint32_t   Return(uint32_t return_eip);
    InnerStack StackFor(uint32_t cpl) const;

private:
    struct Image {
        bool     tss32;
        bool     trap;
        uint32_t cr3;
        uint32_t eip;
        uint32_t eflags;
        uint32_t gpr[kX86NumGpr];
        uint32_t sel[kX86NumSeg];
        uint32_t ldt;
    };

    struct Loaded {
        X86Segment                   seg[kX86NumSeg];
        X86SegmentLoader::Descriptor desc[kX86NumSeg];
        bool                         described[kX86NumSeg];
        X86Segment                   ldtr;
    };

    Image    ReadImage(uint32_t base, bool tss32) const;
    uint32_t NewEflags(const Image& image, Source source) const;
    Loaded   Qualify(const Image& image, uint32_t eflags) const;
    void     QualifyLdt(uint32_t ldt, X86Segment* out) const;
    void     QualifyCode(const Image& image, const X86Segment& ldtr, uint32_t cpl, Loaded* out) const;
    void     QualifyData(uint32_t seg, uint32_t selector, const X86Segment& ldtr, uint32_t cpl, Loaded* out) const;
    void     SaveCurrent(Source source, uint32_t return_eip) const;
    void     SetBusy(uint32_t selector, bool busy) const;
    void     Commit(const Image& image, const Loaded& loaded, uint32_t eflags, uint32_t selector,
                    const X86Segment& tss);

    [[noreturn]] void Fault(const char* exception, uint32_t selector, const char* why) const;

    X86Cpu*           cpu_    = nullptr;
    X86MemoryAccess*  mem_    = nullptr;
    X86SegmentLoader* loader_ = nullptr;
};

}
