#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

#include "x86_segment_loader.h"

namespace cerfengine {

class X86Cpu;
class X86EflagsLoad;
class X86MemoryAccess;
class X86StackFrame;
class X86TaskState;

class X86FarReturn : public EngineService {
public:
    static constexpr uint32_t kOperand32    = 1u << 0;
    static constexpr uint32_t kLengthShift  = 4u;
    static constexpr uint32_t kChargedShift = 8u;
    static constexpr uint32_t kReleaseShift = 16u;

    static constexpr uint32_t Flags(uint32_t operand_size, uint32_t length, uint32_t release, uint32_t charged) {
        return (operand_size == 4u ? kOperand32 : 0u) | (length << kLengthShift) | (charged << kChargedShift) |
               (release << kReleaseShift);
    }

    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Return(X86FarReturn* self, uint32_t flags);
    static void CERFENGINE_CDECL InterruptReturn(X86FarReturn* self, uint32_t flags);

private:
    using Descriptor = X86SegmentLoader::Descriptor;

    struct Request {
        uint32_t size;
        uint32_t next_eip;
        uint32_t release;
        uint32_t charged;
    };

    Request    Decode(uint32_t flags) const;
    Descriptor CheckedCode(uint32_t selector) const;
    Descriptor CheckedReturn(const X86StackFrame& stack, uint32_t outer_at, uint32_t size, uint32_t cpl,
                             uint32_t cs_selector, uint32_t eip) const;
    void       ToSameLevel(X86StackFrame& stack, uint32_t bytes, uint32_t cs_selector, const Descriptor& code,
                           uint32_t eip);
    void       ToOuterLevel(X86StackFrame& stack, uint32_t size, uint32_t outer_at, uint32_t release,
                            uint32_t cs_selector, const Descriptor& code, uint32_t eip);
    void       ToV86(const X86StackFrame& stack, uint32_t image, uint32_t cs_selector, uint32_t eip);
    void       DropInaccessibleData(uint32_t cpl);
    void       Charge(const Request& r, uint32_t total) const;

    [[noreturn]] void Fault(const char* exception, uint32_t selector, const char* why) const;

    X86Cpu*           cpu_         = nullptr;
    X86MemoryAccess*  mem_         = nullptr;
    X86SegmentLoader* loader_      = nullptr;
    X86EflagsLoad*    eflags_load_ = nullptr;
    X86TaskState*     tasks_       = nullptr;
};

}
