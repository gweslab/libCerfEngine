#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

class X86Cpu;
class X86MemoryAccess;

class X86SegmentLoader : public EngineService {
public:
    struct Descriptor {
        uint32_t low;
        uint32_t high;
        uint32_t linear;
    };

    struct Refusal {
        const char* why;
        bool        not_present;
    };

    static constexpr uint32_t kSelectorMask  = 0xFFFFu;
    static constexpr uint32_t kSelectorRpl   = 3u;
    static constexpr uint32_t kSelectorTable = 1u << 2;
    static constexpr uint32_t kSelectorIndex = 0xFFFCu;
    static constexpr uint32_t kSelectorOffset = 0xFFF8u;
    static constexpr uint32_t kHighWriteRead = 1u << 9;
    static constexpr uint32_t kHighConform   = 1u << 10;
    static constexpr uint32_t kHighCode      = 1u << 11;
    static constexpr uint32_t kHighNotSystem = 1u << 12;
    static constexpr uint32_t kHighPresent   = 1u << 15;
    static constexpr uint32_t kHighCodeKind  = kHighNotSystem | kHighCode;
    static constexpr uint32_t kHighTypeShift = 8u;
    static constexpr uint32_t kSystemType    = 0xFu;

    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL LoadProtected(X86SegmentLoader* self, uint32_t seg, uint32_t selector);

    bool              Read(uint32_t selector, const X86Segment& ldt, Descriptor* d) const;
    void              MarkAccessed(const Descriptor& d) const;
    static Refusal     DataRefusal(uint32_t seg, uint32_t selector, uint32_t high, uint32_t cpl);
    static const char* NotPresentException(uint32_t seg);
    static X86Segment Cache(uint32_t selector, const Descriptor& d);
    static uint32_t   Dpl(uint32_t high);

private:
    [[noreturn]] void Fault(const char* exception, uint32_t seg, uint32_t selector, const char* why) const;

    X86Cpu*          cpu_ = nullptr;
    X86MemoryAccess* mem_ = nullptr;
};

}
