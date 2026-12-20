#include "x86_rig.h"

#include <cstdio>

namespace {

using cerfengine::X86CpuState;
using cerfengine::X86Segment;

constexpr uint32_t kGdt      = 0x1000u;
constexpr uint32_t kGdtLimit = 0x4Fu;
constexpr uint32_t kTssA     = 0x3000u;
constexpr uint32_t kTssB     = 0x3100u;
constexpr uint32_t kTssV86   = 0x3200u;

constexpr uint32_t kSelCode0    = 0x08u;
constexpr uint32_t kSelData0    = 0x10u;
constexpr uint32_t kSelCode3    = 0x18u;
constexpr uint32_t kSelData3    = 0x20u;
constexpr uint32_t kSelCallGate = 0x28u;
constexpr uint32_t kSelTssA     = 0x30u;
constexpr uint32_t kSelTssB     = 0x38u;
constexpr uint32_t kSelTaskGate = 0x40u;
constexpr uint32_t kSelTssV86   = 0x48u;
constexpr uint32_t kRpl3        = 3u;

constexpr uint32_t kFlatLimit   = 0xFFFFFu;
constexpr uint32_t kFlat32      = 0xCu;
constexpr uint32_t kAccCode0    = 0x9Au;
constexpr uint32_t kAccData0    = 0x92u;
constexpr uint32_t kAccCode3    = 0xFAu;
constexpr uint32_t kAccData3    = 0xF2u;
constexpr uint32_t kAccCallGate = 0xECu;
constexpr uint32_t kAccTss      = 0x89u;
constexpr uint32_t kAccTssBusy  = 0x8Bu;
constexpr uint32_t kAccTaskGate = 0x85u;
constexpr uint32_t kTssLimit    = 0x67u;

constexpr uint32_t kGateTarget = 0x2400u;
constexpr uint32_t kGateParams = 2u;
constexpr uint32_t kStack0Top  = 0x9000u;
constexpr uint32_t kStack3     = 0x6FF8u;
constexpr uint32_t kParam0     = 0x11111111u;
constexpr uint32_t kParam1     = 0x22222222u;

constexpr uint8_t kHlt = 0xF4u;

constexpr X86RigDescriptor kCode0 = X86RigSegment(0u, kFlatLimit, kAccCode0, kFlat32);
constexpr X86RigDescriptor kData0 = X86RigSegment(0u, kFlatLimit, kAccData0, kFlat32);
constexpr X86RigDescriptor kCode3 = X86RigSegment(0u, kFlatLimit, kAccCode3, kFlat32);
constexpr X86RigDescriptor kData3 = X86RigSegment(0u, kFlatLimit, kAccData3, kFlat32);

std::vector<uint8_t> FarPointer(uint8_t opcode, uint32_t offset, uint32_t selector) {
    return {opcode,
            static_cast<uint8_t>(offset),
            static_cast<uint8_t>(offset >> 8),
            static_cast<uint8_t>(offset >> 16),
            static_cast<uint8_t>(offset >> 24),
            static_cast<uint8_t>(selector),
            static_cast<uint8_t>(selector >> 8)};
}

uint32_t AccessByte(const X86Rig& rig, uint32_t selector) { return (rig.ReadDword(kGdt + selector + 4u) >> 8) & 0xFFu; }

uint32_t Cpl(const X86CpuState& s) { return (s.code_mode >> cerfengine::kX86CodeModeCplShift) & 3u; }

void BuildGdt(X86Rig& rig) {
    rig.LoadDescriptor(kGdt, X86RigDescriptor{0u, 0u});
    rig.LoadDescriptor(kGdt + kSelCode0, kCode0);
    rig.LoadDescriptor(kGdt + kSelData0, kData0);
    rig.LoadDescriptor(kGdt + kSelCode3, kCode3);
    rig.LoadDescriptor(kGdt + kSelData3, kData3);
    rig.LoadDescriptor(kGdt + kSelCallGate, X86RigGate(kSelCode0, kGateTarget, kAccCallGate, kGateParams));
    rig.LoadDescriptor(kGdt + kSelTssA, X86RigSegment(kTssA, kTssLimit, kAccTssBusy, 0u));
    rig.LoadDescriptor(kGdt + kSelTssB, X86RigSegment(kTssB, kTssLimit, kAccTss, 0u));
    rig.LoadDescriptor(kGdt + kSelTaskGate, X86RigGate(kSelTssA, 0u, kAccTaskGate, 0u));
    rig.LoadDescriptor(kGdt + kSelTssV86, X86RigSegment(kTssV86, kTssLimit, kAccTss, 0u));
    rig.LoadDword(kTssA + 0x04u, kStack0Top);
    rig.LoadDword(kTssA + 0x08u, kSelData0);
}

X86CpuState& EnterProtected(X86Rig& rig) {
    BuildGdt(rig);
    X86CpuState& s = rig.Reset();
    s.cr0 |= cerfengine::kX86Cr0Pe;
    s.gdtr = cerfengine::X86TableRegister{kGdt, kGdtLimit};
    s.seg[cerfengine::kX86Cs] = X86RigCache(kSelCode0, kCode0);
    for (const uint32_t seg : {cerfengine::kX86Ss, cerfengine::kX86Ds, cerfengine::kX86Es, cerfengine::kX86Fs,
                               cerfengine::kX86Gs}) {
        s.seg[seg] = X86RigCache(kSelData0, kData0);
    }
    s.tr                           = X86RigCache(kSelTssA, X86RigSegment(kTssA, kTssLimit, kAccTssBusy, 0u));
    s.gpr[cerfengine::kX86Esp]     = 0x8000u;
    return s;
}

void DirectJump() {
    const char* what = "far JMP to a code segment";
    X86Rig      rig(true);
    EnterProtected(rig);
    rig.LoadBytes(0x2000u, FarPointer(0xEAu, 0x2100u, kSelCode0));
    rig.LoadBytes(0x2100u, {kHlt});
    rig.Enter(0x2000u);
    rig.RunUntil(0x2100u, what);
    const X86CpuState& s = rig.State();
    X86RigExpect(what, "CS", s.seg[cerfengine::kX86Cs].selector, kSelCode0);
    X86RigExpect(what, "CPL", Cpl(s), 0u);
    X86RigExpect(what, "32-bit code", s.code_mode & cerfengine::kX86CodeMode32, cerfengine::kX86CodeMode32);
    X86RigExpect(what, "accessed code descriptor", AccessByte(rig, kSelCode0), kAccCode0 | 1u);
    X86RigExpect(what, "cycles", s.guest_cycle_counter, 3u);
}

void DirectCallAndReturn() {
    const char* what = "far CALL and RET at one privilege level";
    X86Rig      rig(true);
    EnterProtected(rig);
    rig.LoadBytes(0x2000u, FarPointer(0x9Au, 0x2200u, kSelCode0));
    rig.LoadBytes(0x2007u, {kHlt});
    rig.LoadBytes(0x2200u, {0xCBu});
    rig.Enter(0x2000u);
    rig.RunUntil(0x2200u, what);
    X86RigExpect(what, "ESP after the call", rig.State().gpr[cerfengine::kX86Esp], 0x7FF8u);
    X86RigExpect(what, "pushed CS", rig.ReadDword(0x7FFCu), kSelCode0);
    X86RigExpect(what, "pushed EIP", rig.ReadDword(0x7FF8u), 0x2007u);
    X86RigExpect(what, "call cycles", rig.State().guest_cycle_counter, 4u);
    rig.RunUntil(0x2007u, what);
    X86RigExpect(what, "ESP after the return", rig.State().gpr[cerfengine::kX86Esp], 0x8000u);
    X86RigExpect(what, "cycles", rig.State().guest_cycle_counter, 8u);
}

void CallGateRoundTrip() {
    const char*  what = "CALL through a call gate into ring 0 and RETF to ring 3";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    s.seg[cerfengine::kX86Cs]  = X86RigCache(kSelCode3 | kRpl3, kCode3);
    s.seg[cerfengine::kX86Ss]  = X86RigCache(kSelData3 | kRpl3, kData3);
    s.seg[cerfengine::kX86Ds]  = X86RigCache(kSelData3 | kRpl3, kData3);
    s.seg[cerfengine::kX86Fs]  = X86Segment{0u, 0u, 0u, 0u};
    s.seg[cerfengine::kX86Gs]  = X86Segment{0u, 0u, 0u, 0u};
    s.gpr[cerfengine::kX86Esp] = kStack3;
    rig.LoadDword(kStack3, kParam0);
    rig.LoadDword(kStack3 + 4u, kParam1);
    rig.LoadBytes(0x2300u, FarPointer(0x9Au, 0u, kSelCallGate | kRpl3));
    rig.LoadBytes(0x2307u, {kHlt});
    rig.LoadBytes(kGateTarget, {0xCAu, 0x08u, 0x00u});
    rig.Enter(0x2300u);
    X86RigExpect(what, "starting CPL", Cpl(rig.State()), 3u);
    rig.RunUntil(kGateTarget, what);
    X86RigExpect(what, "inner CS", rig.State().seg[cerfengine::kX86Cs].selector, kSelCode0);
    X86RigExpect(what, "inner CPL", Cpl(rig.State()), 0u);
    X86RigExpect(what, "inner SS", rig.State().seg[cerfengine::kX86Ss].selector, kSelData0);
    X86RigExpect(what, "inner ESP", rig.State().gpr[cerfengine::kX86Esp], kStack0Top - 24u);
    X86RigExpect(what, "pushed SS", rig.ReadDword(kStack0Top - 4u), kSelData3 | kRpl3);
    X86RigExpect(what, "pushed ESP", rig.ReadDword(kStack0Top - 8u), kStack3);
    X86RigExpect(what, "copied parameter 1", rig.ReadDword(kStack0Top - 12u), kParam1);
    X86RigExpect(what, "copied parameter 0", rig.ReadDword(kStack0Top - 16u), kParam0);
    X86RigExpect(what, "pushed CS", rig.ReadDword(kStack0Top - 20u), kSelCode3 | kRpl3);
    X86RigExpect(what, "pushed EIP", rig.ReadDword(kStack0Top - 24u), 0x2307u);
    X86RigExpect(what, "call cycles", rig.State().guest_cycle_counter, 49u);
    rig.RunUntil(0x2307u, what);
    const X86CpuState& r = rig.State();
    X86RigExpect(what, "outer CS", r.seg[cerfengine::kX86Cs].selector, kSelCode3 | kRpl3);
    X86RigExpect(what, "outer CPL", Cpl(r), 3u);
    X86RigExpect(what, "outer SS", r.seg[cerfengine::kX86Ss].selector, kSelData3 | kRpl3);
    X86RigExpect(what, "outer ESP", r.gpr[cerfengine::kX86Esp], kStack3 + 8u);
    X86RigExpect(what, "ES dropped", r.seg[cerfengine::kX86Es].selector, 0u);
    X86RigExpect(what, "ES unusable", r.seg[cerfengine::kX86Es].attributes, 0u);
    X86RigExpect(what, "DS kept", r.seg[cerfengine::kX86Ds].selector, kSelData3 | kRpl3);
    X86RigExpect(what, "cycles", r.guest_cycle_counter, 72u);
}

void LoadTssB(X86Rig& rig) {
    rig.LoadDword(kTssB + 0x1Cu, 0x12345000u);
    rig.LoadDword(kTssB + 0x20u, 0x2500u);
    rig.LoadDword(kTssB + 0x24u, 0x00000202u);
    for (uint32_t i = 0; i < cerfengine::kX86NumGpr; ++i) rig.LoadDword(kTssB + 0x28u + i * 4u, 0xB0u + i);
    const uint32_t sel[cerfengine::kX86NumSeg] = {kSelData0, kSelCode0, kSelData0, kSelData0, 0u, 0u};
    for (uint32_t i = 0; i < cerfengine::kX86NumSeg; ++i) rig.LoadDword(kTssB + 0x48u + i * 4u, sel[i]);
    rig.LoadDword(kTssB + 0x60u, 0u);
    rig.LoadDword(kTssB + 0x64u, 0u);
}

void TaskSwitches() {
    const char*  what = "JMP to a TSS and CALL through a task gate";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    for (uint32_t i = 0; i < cerfengine::kX86NumGpr; ++i) s.gpr[i] = 0xA0u + i;
    s.dr7 = 0xFFu;
    LoadTssB(rig);
    rig.LoadBytes(0x2600u, FarPointer(0xEAu, 0u, kSelTssB));
    rig.LoadBytes(0x2500u, FarPointer(0x9Au, 0u, kSelTaskGate));
    rig.LoadBytes(0x2607u, {kHlt});
    rig.Enter(0x2600u);
    rig.RunUntil(0x2500u, what);
    const X86CpuState& b = rig.State();
    X86RigExpect(what, "TR", b.tr.selector, kSelTssB);
    X86RigExpect(what, "TR type busy", b.tr.attributes & 0xFu, 0xBu);
    X86RigExpect(what, "old TSS busy cleared", AccessByte(rig, kSelTssA), kAccTss);
    X86RigExpect(what, "new TSS busy set", AccessByte(rig, kSelTssB), kAccTssBusy);
    X86RigExpect(what, "saved EIP", rig.ReadDword(kTssA + 0x20u), 0x2607u);
    X86RigExpect(what, "saved EAX", rig.ReadDword(kTssA + 0x28u), 0xA0u);
    X86RigExpect(what, "saved CS", rig.ReadDword(kTssA + 0x4Cu), kSelCode0);
    X86RigExpect(what, "CR0.TS", b.cr0 & cerfengine::kX86Cr0Ts, cerfengine::kX86Cr0Ts);
    X86RigExpect(what, "CR3", b.cr3, 0x12345000u);
    X86RigExpect(what, "loaded EDI", b.gpr[cerfengine::kX86Edi], 0xB7u);
    X86RigExpect(what, "loaded EFLAGS", b.eflags, 0x202u);
    X86RigExpect(what, "DR7 local enables", b.dr7, 0xAAu);
    X86RigExpect(what, "JMP cycles", b.guest_cycle_counter, 19u + 85u);
    rig.RunUntil(0x2607u, what);
    const X86CpuState& a = rig.State();
    X86RigExpect(what, "TR after the call", a.tr.selector, kSelTssA);
    X86RigExpect(what, "link", rig.ReadDword(kTssA) & 0xFFFFu, kSelTssB);
    X86RigExpect(what, "NT", a.eflags & cerfengine::kX86EflagsNt, cerfengine::kX86EflagsNt);
    X86RigExpect(what, "caller TSS stays busy", AccessByte(rig, kSelTssB), kAccTssBusy);
    X86RigExpect(what, "called TSS busy", AccessByte(rig, kSelTssA), kAccTssBusy);
    X86RigExpect(what, "caller saved EIP", rig.ReadDword(kTssB + 0x20u), 0x2507u);
    X86RigExpect(what, "restored EAX", a.gpr[cerfengine::kX86Eax], 0xA0u);
    X86RigExpect(what, "cycles", a.guest_cycle_counter, 19u + 85u + 21u + 85u);
}

void V86Task() {
    const char* what = "JMP to a TSS whose EFLAGS set VM";
    X86Rig      rig(true);
    EnterProtected(rig);
    rig.LoadDword(kTssV86 + 0x20u, 0x0010u);
    rig.LoadDword(kTssV86 + 0x24u, cerfengine::kX86EflagsVm | cerfengine::kX86EflagsReserved1);
    const uint32_t sel[cerfengine::kX86NumSeg] = {0x4000u, 0x1000u, 0x2000u, 0x3000u, 0x5000u, 0x6000u};
    for (uint32_t i = 0; i < cerfengine::kX86NumSeg; ++i) rig.LoadDword(kTssV86 + 0x48u + i * 4u, sel[i]);
    rig.LoadBytes(0x2700u, FarPointer(0xEAu, 0u, kSelTssV86));
    rig.LoadBytes(0x10010u, {kHlt});
    rig.Enter(0x2700u);
    rig.RunUntil(0x10010u, what);
    const X86CpuState& s = rig.State();
    X86RigExpect(what, "V86", s.code_mode & cerfengine::kX86CodeModeV86, cerfengine::kX86CodeModeV86);
    X86RigExpect(what, "CPL", Cpl(s), 3u);
    X86RigExpect(what, "SS base", s.seg[cerfengine::kX86Ss].base, 0x20000u);
    X86RigExpect(what, "SS limit", s.seg[cerfengine::kX86Ss].limit, 0xFFFFu);
    X86RigExpect(what, "SS attributes", s.seg[cerfengine::kX86Ss].attributes, cerfengine::kX86SegV86);
    X86RigExpect(what, "16-bit stack", s.code_mode & cerfengine::kX86CodeModeStack32, 0u);
    X86RigExpect(what, "cycles", s.guest_cycle_counter, 19u + 71u);
}

void InterruptReturnSameLevel() {
    const char*  what = "IRETD at one privilege level";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    s.gpr[cerfengine::kX86Esp] = 0x8000u - 12u;
    rig.LoadDword(0x8000u - 12u, 0x2910u);
    rig.LoadDword(0x8000u - 8u, kSelCode0);
    rig.LoadDword(0x8000u - 4u, 0x3202u);
    rig.LoadBytes(0x2900u, {0xCFu});
    rig.LoadBytes(0x2910u, {kHlt});
    rig.Enter(0x2900u);
    rig.RunUntil(0x2910u, what);
    const X86CpuState& r = rig.State();
    X86RigExpect(what, "ESP", r.gpr[cerfengine::kX86Esp], 0x8000u);
    X86RigExpect(what, "EFLAGS", r.eflags, 0x3202u);
    X86RigExpect(what, "cycles", r.guest_cycle_counter, 10u);
}

void InterruptReturnOuterLevel() {
    const char*  what = "IRETD from ring 0 to ring 3";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    s.gpr[cerfengine::kX86Esp] = 0x8000u - 20u;
    rig.LoadDword(0x8000u - 20u, 0x2A10u);
    rig.LoadDword(0x8000u - 16u, kSelCode3 | kRpl3);
    rig.LoadDword(0x8000u - 12u, 0x0202u);
    rig.LoadDword(0x8000u - 8u, kStack3);
    rig.LoadDword(0x8000u - 4u, kSelData3 | kRpl3);
    rig.LoadBytes(0x2A00u, {0xCFu});
    rig.LoadBytes(0x2A10u, {kHlt});
    rig.Enter(0x2A00u);
    rig.RunUntil(0x2A10u, what);
    const X86CpuState& r = rig.State();
    X86RigExpect(what, "CPL", Cpl(r), 3u);
    X86RigExpect(what, "SS", r.seg[cerfengine::kX86Ss].selector, kSelData3 | kRpl3);
    X86RigExpect(what, "ESP", r.gpr[cerfengine::kX86Esp], kStack3);
    X86RigExpect(what, "ES dropped", r.seg[cerfengine::kX86Es].attributes, 0u);
    X86RigExpect(what, "IF", r.eflags & cerfengine::kX86EflagsIf, cerfengine::kX86EflagsIf);
    X86RigExpect(what, "cycles", r.guest_cycle_counter, 27u);
}

void InterruptReturnToV86() {
    const char*    what   = "IRETD into virtual-8086 mode, then IRET inside it";
    const uint32_t frame  = 0x8000u - 36u;
    const uint32_t vflags = cerfengine::kX86EflagsVm | cerfengine::kX86EflagsIopl | cerfengine::kX86EflagsReserved1;
    X86Rig         rig(true);
    X86CpuState&   s = EnterProtected(rig);
    s.gpr[cerfengine::kX86Esp] = frame;
    const uint32_t image[] = {0x0010u, 0x1000u, vflags, 0x0100u, 0x2000u, 0x3000u, 0x4000u, 0x5000u, 0x6000u};
    for (uint32_t i = 0; i < 9u; ++i) rig.LoadDword(frame + i * 4u, image[i]);
    rig.LoadBytes(0x2B00u, {0xCFu});
    rig.LoadBytes(0x10010u, {0xCFu});
    rig.LoadBytes(0x10020u, {kHlt});
    rig.LoadDword(0x20100u, 0x10000020u);
    rig.LoadDword(0x20104u, 0x00000202u);
    rig.Enter(0x2B00u);
    rig.RunUntil(0x10010u, what);
    const X86CpuState& v = rig.State();
    X86RigExpect(what, "V86", v.code_mode & cerfengine::kX86CodeModeV86, cerfengine::kX86CodeModeV86);
    X86RigExpect(what, "CS base", v.seg[cerfengine::kX86Cs].base, 0x10000u);
    X86RigExpect(what, "SS base", v.seg[cerfengine::kX86Ss].base, 0x20000u);
    X86RigExpect(what, "DS base", v.seg[cerfengine::kX86Ds].base, 0x40000u);
    X86RigExpect(what, "GS selector", v.seg[cerfengine::kX86Gs].selector, 0x6000u);
    X86RigExpect(what, "ESP", v.gpr[cerfengine::kX86Esp], 0x0100u);
    X86RigExpect(what, "cycles", v.guest_cycle_counter, 27u);
    rig.RunUntil(0x10020u, what);
    const X86CpuState& r = rig.State();
    X86RigExpect(what, "VM kept", r.eflags & cerfengine::kX86EflagsVm, cerfengine::kX86EflagsVm);
    X86RigExpect(what, "IOPL kept", r.eflags & cerfengine::kX86EflagsIopl, cerfengine::kX86EflagsIopl);
    X86RigExpect(what, "IF loaded", r.eflags & cerfengine::kX86EflagsIf, cerfengine::kX86EflagsIf);
    X86RigExpect(what, "SP", r.gpr[cerfengine::kX86Esp], 0x0106u);
    X86RigExpect(what, "cycles after the V86 IRET", r.guest_cycle_counter, 27u + 7u);
}

void TaskReturn() {
    const char*  what = "IRET with NT set returns to the calling task";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    for (uint32_t i = 0; i < cerfengine::kX86NumGpr; ++i) s.gpr[i] = 0xA0u + i;
    LoadTssB(rig);
    rig.LoadBytes(0x2600u, FarPointer(0xEAu, 0u, kSelTssB));
    rig.LoadBytes(0x2500u, FarPointer(0x9Au, 0u, kSelTaskGate));
    rig.LoadBytes(0x2507u, {kHlt});
    rig.LoadBytes(0x2607u, {0xCFu});
    rig.Enter(0x2600u);
    rig.RunUntil(0x2607u, what);
    rig.RunUntil(0x2507u, what);
    const X86CpuState& b = rig.State();
    X86RigExpect(what, "TR", b.tr.selector, kSelTssB);
    X86RigExpect(what, "returning TSS not busy", AccessByte(rig, kSelTssA), kAccTss);
    X86RigExpect(what, "calling TSS stays busy", AccessByte(rig, kSelTssB), kAccTssBusy);
    X86RigExpect(what, "saved EIP", rig.ReadDword(kTssA + 0x20u), 0x2608u);
    X86RigExpect(what, "saved NT", rig.ReadDword(kTssA + 0x24u) & cerfengine::kX86EflagsNt, 0u);
    X86RigExpect(what, "link unchanged", rig.ReadDword(kTssA) & 0xFFFFu, kSelTssB);
    X86RigExpect(what, "EFLAGS", b.eflags, 0x202u);
    X86RigExpect(what, "restored EAX", b.gpr[cerfengine::kX86Eax], 0xB0u);
    X86RigExpect(what, "cycles", b.guest_cycle_counter, 19u + 85u + 21u + 85u + 10u + 85u);
}

void TaskReturnBelowRing0KeepsVm() {
    const char*  what = "IRET with NT set at CPL 3 into a TSS whose EFLAGS set VM";
    X86Rig       rig(true);
    X86CpuState& s = EnterProtected(rig);
    s.seg[cerfengine::kX86Cs] = X86RigCache(kSelCode3 | kRpl3, kCode3);
    for (const uint32_t seg : {cerfengine::kX86Ss, cerfengine::kX86Ds, cerfengine::kX86Es, cerfengine::kX86Fs,
                               cerfengine::kX86Gs}) {
        s.seg[seg] = X86RigCache(kSelData3 | kRpl3, kData3);
    }
    s.gpr[cerfengine::kX86Esp] = kStack3;
    s.eflags |= cerfengine::kX86EflagsNt;
    rig.LoadDescriptor(kGdt + kSelTssV86, X86RigSegment(kTssV86, kTssLimit, kAccTssBusy, 0u));
    rig.LoadDword(kTssA, kSelTssV86);
    rig.LoadDword(kTssV86 + 0x20u, 0x2C10u);
    rig.LoadDword(kTssV86 + 0x24u, cerfengine::kX86EflagsVm | cerfengine::kX86EflagsReserved1);
    const uint32_t sel[cerfengine::kX86NumSeg] = {kSelData3 | kRpl3, kSelCode3 | kRpl3, kSelData3 | kRpl3,
                                                  kSelData3 | kRpl3, kSelData3 | kRpl3, kSelData3 | kRpl3};
    for (uint32_t i = 0; i < cerfengine::kX86NumSeg; ++i) rig.LoadDword(kTssV86 + 0x48u + i * 4u, sel[i]);
    rig.LoadBytes(0x2C00u, {0xCFu});
    rig.LoadBytes(0x2C10u, {kHlt});
    rig.Enter(0x2C00u);
    rig.RunUntil(0x2C10u, what);
    const X86CpuState& r = rig.State();
    X86RigExpect(what, "TR", r.tr.selector, kSelTssV86);
    X86RigExpect(what, "VM", r.eflags & cerfengine::kX86EflagsVm, 0u);
    X86RigExpect(what, "not V86", r.code_mode & cerfengine::kX86CodeModeV86, 0u);
    X86RigExpect(what, "CPL", Cpl(r), 3u);
    X86RigExpect(what, "CS", r.seg[cerfengine::kX86Cs].selector, kSelCode3 | kRpl3);
}

void NullSelectorHalts() {
    const char* what = "far JMP to a null selector";
    X86Rig      rig(true);
    EnterProtected(rig);
    rig.LoadBytes(0x2800u, FarPointer(0xEAu, 0u, 0u));
    rig.Enter(0x2800u);
    const std::string detail = rig.RunToHalt(what);
    if (detail.find("null selector") == std::string::npos) TestFail("%s: halt \"%s\"", what, detail.c_str());
    X86RigExpect(what, "restart point", rig.State().lip, 0x2800u);
}

}

int main() {
    DirectJump();
    DirectCallAndReturn();
    CallGateRoundTrip();
    TaskSwitches();
    V86Task();
    InterruptReturnSameLevel();
    InterruptReturnOuterLevel();
    InterruptReturnToV86();
    TaskReturn();
    TaskReturnBelowRing0KeepsVm();
    NullSelectorHalts();
    std::printf("x86 far transfer passed\n");
    return 0;
}
