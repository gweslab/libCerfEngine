#pragma once

#include <cstdint>

#include "x86_insn_kind.h"

namespace cerfengine {

constexpr uint32_t kX86MaxInsnBytes      = 15;
constexpr uint8_t  kX86NoSegmentOverride = 0xFFu;
constexpr uint8_t  kX86NoReg             = 0xFFu;

struct X86InsnBytes {
    uint8_t  b[kX86MaxInsnBytes] = {};
    uint32_t count               = 0;
};

struct X86MemOperand {
    uint8_t base    = kX86NoReg;
    uint8_t index   = kX86NoReg;
    uint8_t scale   = 0;
    uint8_t segment = 0;
    int32_t disp    = 0;
};

enum class X86OperandForm : uint8_t { kRmReg, kRegRm, kAccImm, kRmImm, kRmCl, kPortImm, kPortDx };

struct X86DecodedInsn {
    uint32_t       linear           = 0;
    uint8_t        length           = 0;
    X86InsnKind    kind             = X86InsnKind::kUndecoded;
    uint8_t        opcode           = 0;
    uint8_t        two_byte         = 0;
    uint8_t        operand_size     = 2;
    uint8_t        address_size     = 2;
    uint8_t        segment          = kX86NoSegmentOverride;
    uint8_t        repeat           = 0;
    uint8_t        lock             = 0;
    uint8_t        redundant_prefix = 0;
    uint8_t        cycles           = 0;
    uint8_t        ends_block       = 0;
    uint8_t        width            = 0;
    uint8_t        sub_op           = 0;
    uint8_t        reg              = 0;
    uint8_t        rm               = 0;
    uint8_t        rm_mem           = 0;
    X86OperandForm form             = X86OperandForm::kRmReg;
    uint16_t       selector         = 0;
    X86MemOperand  mem;
    uint32_t       imm              = 0;
};

}
