#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

namespace cerfengine {

class X86MemoryAccess;
struct X86CpuState;

class X86StringOps : public EngineService {
public:
    using EngineService::EngineService;

    enum class Operation : uint32_t { kStore, kScan, kLoad, kMove, kCompare };
    enum class Repeat : uint32_t { kNone, kCount, kWhileEqual, kWhileNotEqual };

    static constexpr uint32_t kDone  = 0u;
    static constexpr uint32_t kYield = 1u;

    static constexpr uint32_t Form(Operation op, Repeat repeat, uint32_t width, uint32_t address_size,
                                   uint32_t source) {
        return static_cast<uint32_t>(op) | (static_cast<uint32_t>(repeat) << kRepeatShift) | (width << kWidthShift) |
               (address_size == 4u ? kAddress32 : 0u) | (source << kSourceShift);
    }

    static constexpr uint8_t BaseCycles(Operation op, bool repeated) {
        switch (op) {
        case Operation::kStore: return repeated ? kClkRepStosNone : kClkStos;
        case Operation::kScan: return repeated ? kClkRepScasNone : kClkScas;
        case Operation::kLoad: return repeated ? kClkRepLodsNone : kClkLods;
        case Operation::kCompare: return repeated ? kClkRepCmpsNone : kClkCmps;
        default: return repeated ? kClkRepMovsNone : kClkMovs;
        }
    }

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    static uint32_t CERFENGINE_CDECL Run(X86StringOps* ops, uint32_t form);

private:
    static constexpr uint32_t kOperationMask = 7u;
    static constexpr uint32_t kRepeatShift   = 3u;
    static constexpr uint32_t kRepeatMask    = 3u;
    static constexpr uint32_t kWidthShift    = 5u;
    static constexpr uint32_t kWidthMask     = 7u;
    static constexpr uint32_t kAddress32     = 1u << 8;
    static constexpr uint32_t kSourceShift   = 9u;
    static constexpr uint32_t kSourceMask    = 7u;

    static constexpr uint8_t kClkStos        = 3u;
    static constexpr uint8_t kClkRepStosNone = 6u;
    static constexpr uint8_t kClkScas        = 4u;
    static constexpr uint8_t kClkRepScasNone = 7u;
    static constexpr uint8_t kClkLods        = 2u;
    static constexpr uint8_t kClkRepLodsNone = 7u;
    static constexpr uint8_t kClkMovs        = 4u;
    static constexpr uint8_t kClkRepMovsNone = 6u;
    static constexpr uint8_t kClkCmps        = 5u;
    static constexpr uint8_t kClkRepCmpsNone = 7u;

    struct Shape {
        Operation op;
        Repeat    repeat;
        uint32_t  width;
        uint32_t  index_mask;
        uint32_t  source;
        uint32_t  element_cycles;
    };

    static Shape Decode(uint32_t form);
    static bool  UsesSource(const Shape& f) {
        return f.op == Operation::kLoad || f.op == Operation::kMove || f.op == Operation::kCompare;
    }
    static bool  UsesDestination(const Shape& f) { return f.op != Operation::kLoad; }
    static bool  WritesDestination(const Shape& f) { return f.op == Operation::kStore || f.op == Operation::kMove; }

    uint32_t Execute(Shape f);
    void     ChargeSetup(Shape& f, bool resumed, uint32_t count);
    bool     Step(const Shape& f, uint32_t wanted);
    uint32_t RunLength(const Shape& f, uint32_t si, uint32_t di, uint32_t wanted) const;
    uint32_t SideRoom(const Shape& f, uint32_t seg, uint32_t off) const;
    uint32_t HostRun(const Shape& f, uint32_t si, uint32_t di, uint32_t run, uint32_t acc, bool* holds);
    bool     Element(const Shape& f, uint32_t si, uint32_t di, uint32_t acc);
    bool     Compared(const Shape& f, uint32_t left, uint32_t right);
    void     WriteAccumulator(const Shape& f, uint32_t value);
    void     CheckTypes(const Shape& f) const;
    void     CheckLimit(const Shape& f, uint32_t seg, uint32_t off, uint32_t bytes) const;
    void     Advance(const Shape& f, uint32_t elements);
    uint32_t Budget(const Shape& f) const;
    uint32_t Low(const Shape& f, uint32_t off, uint32_t run) const;
    bool     Down() const;

    X86MemoryAccess* memory_    = nullptr;
    X86CpuState*     cpu_state_ = nullptr;
};

}
