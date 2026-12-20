#include "x86_operand_decoder.h"

#include <cerfengine/byte_order.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

namespace {

constexpr uint8_t kModRegister = 3u;
constexpr uint8_t kModDisp8    = 1u;
constexpr uint8_t kModDisp     = 2u;
constexpr uint8_t kRm16Disp16  = 6u;
constexpr uint8_t kRm32Sib     = 4u;
constexpr uint8_t kRm32Disp32  = 5u;
constexpr uint8_t kSibNoIndex  = 4u;
constexpr uint8_t kSibNoBase   = 5u;
constexpr uint8_t kClkRegister = 1u;
constexpr uint8_t kClkSrcMem   = 2u;
constexpr uint8_t kClkDestMem  = 3u;

struct Form16 {
    uint8_t base;
    uint8_t index;
    bool    stack;
};

constexpr Form16 kForms16[8] = {
    {kX86Ebx, kX86Esi, false}, {kX86Ebx, kX86Edi, false}, {kX86Ebp, kX86Esi, true}, {kX86Ebp, kX86Edi, true},
    {kX86Esi, kX86NoReg, false}, {kX86Edi, kX86NoReg, false}, {kX86Ebp, kX86NoReg, true}, {kX86Ebx, kX86NoReg, false},
};

bool Byte(const X86InsnBytes& bytes, uint32_t& at, uint8_t* out) {
    if (at >= bytes.count) return false;
    *out = bytes.b[at++];
    return true;
}

bool Disp(const X86InsnBytes& bytes, uint32_t& at, uint8_t mod, uint32_t wide, int32_t* out) {
    if (mod == kModDisp8) {
        uint8_t v = 0;
        if (!Byte(bytes, at, &v)) return false;
        *out = static_cast<int8_t>(v);
        return true;
    }
    uint32_t v = 0;
    if (!X86OperandDecoder::Imm(bytes, at, wide, &v)) return false;
    *out = wide == 2u ? static_cast<int16_t>(v) : static_cast<int32_t>(v);
    return true;
}

bool Memory16(const X86InsnBytes& bytes, uint32_t& at, uint8_t mod, uint8_t rm, X86MemOperand& m) {
    if (mod == 0u && rm == kRm16Disp16) {
        m.segment = kX86Ds;
        return Disp(bytes, at, kModDisp, 2u, &m.disp);
    }
    const Form16& f = kForms16[rm];
    m.base          = f.base;
    m.index         = f.index;
    m.segment       = static_cast<uint8_t>(f.stack ? kX86Ss : kX86Ds);
    return mod == 0u || Disp(bytes, at, mod, 2u, &m.disp);
}

bool Memory32(const X86InsnBytes& bytes, uint32_t& at, uint8_t mod, uint8_t rm, X86MemOperand& m) {
    m.segment = kX86Ds;
    if (mod == 0u && rm == kRm32Disp32) return Disp(bytes, at, kModDisp, 4u, &m.disp);
    uint8_t base = rm;
    if (rm == kRm32Sib) {
        uint8_t sib = 0;
        if (!Byte(bytes, at, &sib)) return false;
        const uint8_t index = (sib >> 3) & 7u;
        base                = sib & 7u;
        if (index != kSibNoIndex) {
            m.index = index;
            m.scale = static_cast<uint8_t>(sib >> 6);
        }
        if (mod == 0u && base == kSibNoBase) return Disp(bytes, at, kModDisp, 4u, &m.disp);
    }
    m.base = base;
    if (base == kX86Esp || base == kX86Ebp) m.segment = kX86Ss;
    return mod == 0u || Disp(bytes, at, mod, 4u, &m.disp);
}

bool Memory(const X86InsnBytes& bytes, uint32_t& at, uint8_t mod, uint8_t rm, X86DecodedInsn& d) {
    d.rm_mem      = 1u;
    d.mem         = X86MemOperand{};
    const bool ok = d.address_size == 2u ? Memory16(bytes, at, mod, rm, d.mem) : Memory32(bytes, at, mod, rm, d.mem);
    if (ok && d.segment != kX86NoSegmentOverride) d.mem.segment = d.segment;
    return ok;
}

}

bool X86OperandDecoder::Modrm(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d) {
    uint8_t modrm = 0;
    if (!Byte(bytes, at, &modrm)) return false;
    const uint8_t mod = static_cast<uint8_t>(modrm >> 6);
    const uint8_t rm  = modrm & 7u;
    d.reg             = (modrm >> 3) & 7u;
    if (mod == kModRegister) {
        d.rm     = rm;
        d.rm_mem = 0u;
        return true;
    }
    return Memory(bytes, at, mod, rm, d);
}

bool X86OperandDecoder::Offset(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d) {
    return Memory(bytes, at, 0u, d.address_size == 2u ? kRm16Disp16 : kRm32Disp32, d);
}

bool X86OperandDecoder::Imm(const X86InsnBytes& bytes, uint32_t& at, uint32_t size, uint32_t* out) {
    if (at + size > bytes.count) return false;
    const uint8_t* p = &bytes.b[at];
    *out             = size == 1u ? p[0] : size == 2u ? le::U16(p) : le::U32(p);
    at += size;
    return true;
}

bool X86OperandDecoder::ImmSext8(const X86InsnBytes& bytes, uint32_t& at, uint32_t* out) {
    uint8_t v = 0;
    if (!Byte(bytes, at, &v)) return false;
    *out = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v)));
    return true;
}

uint8_t X86OperandDecoder::Width(uint8_t op, const X86DecodedInsn& d) {
    return (op & 1u) == 0u ? 1u : d.operand_size;
}

uint8_t X86OperandDecoder::RmCycles(const X86DecodedInsn& d, bool writes_rm) {
    return d.rm_mem == 0u ? kClkRegister : writes_rm ? kClkDestMem : kClkSrcMem;
}

}
