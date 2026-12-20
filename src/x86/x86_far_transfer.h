#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

#include "x86_segment_loader.h"

namespace cerfengine {

class X86Cpu;
class X86MemoryAccess;
class X86TaskState;

class X86FarTransfer : public EngineService {
public:
    static constexpr uint32_t kCall         = 1u << 0;
    static constexpr uint32_t kOperand32    = 1u << 1;
    static constexpr uint32_t kLengthShift  = 4u;
    static constexpr uint32_t kChargedShift = 8u;

    static constexpr uint32_t Flags(bool call, uint32_t operand_size, uint32_t length, uint32_t charged) {
        return (call ? kCall : 0u) | (operand_size == 4u ? kOperand32 : 0u) | (length << kLengthShift) |
               (charged << kChargedShift);
    }

    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static void CERFENGINE_CDECL Pointer(X86FarTransfer* self, uint32_t flags, uint32_t selector, uint32_t offset);
    static void CERFENGINE_CDECL Indirect(X86FarTransfer* self, uint32_t flags, uint32_t linear);

private:
    using Descriptor = X86SegmentLoader::Descriptor;

    struct Request {
        bool     call;
        uint32_t size;
        uint32_t return_eip;
        uint32_t charged;
    };

    Request    Decode(uint32_t flags) const;
    void       Transfer(const Request& r, uint32_t selector, uint32_t offset);
    void       ToCode(const Request& r, uint32_t selector, const Descriptor& code, uint32_t offset);
    void       ThroughGate(const Request& r, uint32_t selector, const Descriptor& gate);
    void       MorePrivilege(const Request& r, const Descriptor& gate, uint32_t code_selector,
                             const Descriptor& code, uint32_t eip);
    void       ToTask(const Request& r, uint32_t selector, const Descriptor& d);
    void       CheckCode(uint32_t selector, const Descriptor& code, bool via_gate, bool call) const;
    uint32_t   CheckedEip(const Descriptor& code, uint32_t eip) const;
    uint32_t   PushReturn(uint32_t size, uint32_t return_eip) const;
    void       LoadCode(uint32_t selector, const Descriptor& code, uint32_t eip, uint32_t cpl);
    void       Charge(const Request& r, uint32_t total) const;

    [[noreturn]] void Fault(const char* exception, uint32_t selector, const char* why) const;

    X86Cpu*           cpu_    = nullptr;
    X86MemoryAccess*  mem_    = nullptr;
    X86SegmentLoader* loader_ = nullptr;
    X86TaskState*     tasks_  = nullptr;
};

}
