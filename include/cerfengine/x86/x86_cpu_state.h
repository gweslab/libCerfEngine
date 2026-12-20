#pragma once

#include <cstdint>

namespace cerfengine {

constexpr uint32_t kX86NumGpr = 8;

enum X86Gpr : uint32_t { kX86Eax, kX86Ecx, kX86Edx, kX86Ebx, kX86Esp, kX86Ebp, kX86Esi, kX86Edi };

enum X86SegReg : uint32_t { kX86Es, kX86Cs, kX86Ss, kX86Ds, kX86Fs, kX86Gs, kX86NumSeg };

constexpr uint32_t kX86ChainExitHost        = 1u << 0;
constexpr uint32_t kX86ChainExitInterrupt   = 1u << 1;
constexpr uint32_t kX86ChainExitHostRequest = 1u << 2;
constexpr uint32_t kX86ChainExitReset       = 1u << 3;
constexpr uint32_t kX86ChainExitSmi         = 1u << 4;

constexpr uint32_t kX86SmbaseReset = 0x00030000u;

enum class X86ResetKind : uint32_t { kReset, kInit };

constexpr uint32_t kX86Cr0Pe = 1u << 0;
constexpr uint32_t kX86Cr0Ts = 1u << 3;
constexpr uint32_t kX86Cr0Et = 1u << 4;
constexpr uint32_t kX86Cr0Am = 1u << 18;

constexpr uint32_t kX86Tr12CacheInhibit = 1u << 3;
constexpr uint32_t kX86Cr0Nw = 1u << 29;
constexpr uint32_t kX86Cr0Cd = 1u << 30;
constexpr uint32_t kX86Cr0Pg = 1u << 31;

constexpr uint32_t kX86EflagsCf        = 1u << 0;
constexpr uint32_t kX86EflagsReserved1 = 1u << 1;
constexpr uint32_t kX86EflagsPf        = 1u << 2;
constexpr uint32_t kX86EflagsAf        = 1u << 4;
constexpr uint32_t kX86EflagsZf        = 1u << 6;
constexpr uint32_t kX86EflagsSf        = 1u << 7;
constexpr uint32_t kX86EflagsTf        = 1u << 8;
constexpr uint32_t kX86EflagsIf        = 1u << 9;
constexpr uint32_t kX86EflagsDf        = 1u << 10;
constexpr uint32_t kX86EflagsOf        = 1u << 11;
constexpr uint32_t kX86EflagsIoplShift = 12u;
constexpr uint32_t kX86EflagsIopl      = 3u << kX86EflagsIoplShift;
constexpr uint32_t kX86EflagsNt        = 1u << 14;
constexpr uint32_t kX86EflagsRf        = 1u << 16;
constexpr uint32_t kX86EflagsVm        = 1u << 17;
constexpr uint32_t kX86EflagsAc        = 1u << 18;
constexpr uint32_t kX86EflagsVif       = 1u << 19;
constexpr uint32_t kX86EflagsVip       = 1u << 20;
constexpr uint32_t kX86EflagsDefined   = 0x003F7FD5u;
constexpr uint32_t kX86EflagsArith =
    kX86EflagsCf | kX86EflagsPf | kX86EflagsAf | kX86EflagsZf | kX86EflagsSf | kX86EflagsOf;

constexpr uint32_t kX86CcOpEflags = 0u;

constexpr uint32_t kX86CodeMode32        = 1u << 0;
constexpr uint32_t kX86CodeModeProtected = 1u << 1;
constexpr uint32_t kX86CodeModeV86       = 1u << 2;
constexpr uint32_t kX86CodeModeCplShift  = 3u;
constexpr uint32_t kX86CodeModeA20Masked = 1u << 5;
constexpr uint32_t kX86CodeModeStack32   = 1u << 6;
constexpr uint32_t kX86CodeModeNoWriteShift = 7u;
constexpr uint32_t kX86CodeModeNoReadShift  = 13u;
constexpr uint32_t kX86CodeModeExpandDownShift = 19u;
constexpr uint32_t kX86CodeModeExpandBigShift  = 25u;
constexpr uint32_t kX86CodeModeInterruptShadow = 1u << 31;

constexpr uint32_t kX86RealModeBaseShift = 4u;

constexpr uint32_t X86RealModeBase(uint32_t selector) { return selector << kX86RealModeBaseShift; }

constexpr uint32_t kX86SegAccessed   = 1u << 0;
constexpr uint32_t kX86SegReadWrite  = 1u << 1;
constexpr uint32_t kX86SegExpandDown = 1u << 2;
constexpr uint32_t kX86SegCode       = 1u << 3;
constexpr uint32_t kX86SegNotSystem  = 1u << 4;
constexpr uint32_t kX86SegDplShift   = 5u;
constexpr uint32_t kX86SegPresent    = 1u << 7;
constexpr uint32_t kX86SegDefaultBig = 1u << 14;
constexpr uint32_t kX86SegV86 =
    kX86SegPresent | kX86SegNotSystem | kX86SegReadWrite | kX86SegAccessed | (3u << kX86SegDplShift);

constexpr uint32_t kX86V86Limit = 0xFFFFu;

struct X86Segment {
    uint32_t selector;
    uint32_t base;
    uint32_t limit;
    uint32_t attributes;
};

constexpr X86Segment X86V86Segment(uint32_t selector) {
    return X86Segment{selector, X86RealModeBase(selector), kX86V86Limit, kX86SegV86};
}

struct X86TableRegister {
    uint32_t base;
    uint32_t limit;
};

struct X86CpuState {
    uint32_t         gpr[kX86NumGpr];
    uint32_t         lip;
    uint32_t         code_mode;
    uint32_t         eflags;
    uint32_t         cc_op;
    uint32_t         cc_dst;
    uint32_t         cc_src;
    uint32_t         cc_src2;
    X86Segment       seg[kX86NumSeg];
    X86Segment       ldtr;
    X86Segment       tr;
    X86TableRegister gdtr;
    X86TableRegister idtr;
    uint32_t         cr0;
    uint32_t         cr2;
    uint32_t         cr3;
    uint32_t         cr4;
    uint32_t         dr[4];
    uint32_t         dr6;
    uint32_t         dr7;
    uint32_t         a20_mask;
    uint32_t         guest_cycle_counter;
    uint32_t         guest_cycle_deadline;
    uint32_t         guest_cycle_hi;
    uint32_t         guest_cycle_folded;
    uint32_t         chain_exit_request;
    uint32_t         deep_sleep;
    uint32_t         mmio_access;
    uint32_t         string_resume;
    uint32_t         string_resume_lip;
    uint32_t         cache_may_hold_lines;
    uint32_t         msr_tr1;
    uint32_t         msr_tr12;
    uint32_t         smbase;
    uint32_t         smm;
    uint32_t         smi_latched;
    uint32_t         interrupt_shadow;
    uint32_t         intr_line;
    uint32_t         tsc_base_low;
    uint32_t         tsc_base_high;
};

}
