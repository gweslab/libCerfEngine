#include "mips_ir_fns.h"

#include <cerfengine/mips/mips_cpu.h>
#include <cerfengine/mips/mips_exception_delivery.h>
#include <cerfengine/mips/mips_interrupt_channel.h>
#include <cerfengine/mips/mips_mmu.h>

#include "../mips_block_compiler.h"
#include "../mips_emit_services.h"
#include "../mips_opcode.h"

namespace cerfengine {

namespace {

using cerfir::kNoRef;
using cerfir::Op;
using cerfir::Ref;
using cerfir::Type;

void MmuOp(MipsIrContext& c, void (CERFENGINE_FASTCALL* helper)(MipsMmu*)) {
    MipsIrFastcallConst(c, reinterpret_cast<const void*>(helper), 1u,
                        cerfir::CallHostAddress(c.block->emit->Mmu()), 0u);
}

void StateHook(MipsIrContext& c, MipsStateHook hook) {
    const MipsExceptionHooks& hooks = c.block->emit->Owner().GetSetup().mips_exception;
    MipsIrFastcallConst(c, reinterpret_cast<const void*>(hook), 2u,
                        cerfir::CallHostAddress(hooks.context),
                        cerfir::CallHostAddress(c.block->emit->CpuState()));
}

void Exception(MipsIrContext& c, void (CERFENGINE_FASTCALL* helper)(MipsExceptionDelivery*)) {
    MipsIrFastcallConst(c, reinterpret_cast<const void*>(helper), 1u,
                        cerfir::CallHostAddress(c.block->emit->Exceptions()), 0u);
}

bool KnownCompare(Op op, uint64_t a, uint64_t b) {
    if (op == Op::kCmpEq) return a == b;
    if (op == Op::kCmpLtS) return static_cast<int64_t>(a) < static_cast<int64_t>(b);
    return a < b;
}

void TrapIf(MipsIrContext& c, Op op, bool trap_when, Ref rhs) {
    cerfir::Builder& b    = *c.b;
    const uint32_t   skip = b.NewLabel();
    b.Branch(b.Compare(op, MipsIrReadFull(c, c.d->rs), rhs), skip, !trap_when);
    Exception(c, &MipsExceptionDelivery::TrapHelper);
    b.Label(skip);
}

void TrapRegister(MipsIrContext& c, Op op, bool trap_when) {
    const MipsDecodedInsn& d = *c.d;
    if (d.rs != d.rt) {
        TrapIf(c, op, trap_when, MipsIrReadFull(c, d.rt));
        return;
    }
    if (KnownCompare(op, 0u, 0u) == trap_when) Exception(c, &MipsExceptionDelivery::TrapHelper);
}

void TrapImmediate(MipsIrContext& c, Op op, bool trap_when) {
    const MipsDecodedInsn& d   = *c.d;
    const uint64_t         imm = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d.imm)));
    if (d.rs != 0u) {
        TrapIf(c, op, trap_when, MipsIrFullConst(c, imm));
        return;
    }
    if (KnownCompare(op, 0u, imm) == trap_when) Exception(c, &MipsExceptionDelivery::TrapHelper);
}

}

void MipsIrUndefined(MipsIrContext& c) {
    MipsIrCdeclConst(c, reinterpret_cast<const void*>(&MipsBlockCompiler::UnimplementedHelper), 3u,
                     cerfir::CallHostAddress(c.block->compiler), c.d->guest_address, c.d->raw);
    if (c.d->ends_block != 0u) c.b->ExitDispatcher();
}

void MipsIrTlbwi(MipsIrContext& c) { MmuOp(c, &MipsMmu::TlbWriteIndexedHelper); }
void MipsIrTlbwr(MipsIrContext& c) { MmuOp(c, &MipsMmu::TlbWriteRandomHelper); }
void MipsIrTlbp(MipsIrContext& c) { MmuOp(c, &MipsMmu::TlbProbeHelper); }
void MipsIrTlbr(MipsIrContext& c) { MmuOp(c, &MipsMmu::TlbReadHelper); }

void MipsIrRfe(MipsIrContext& c) {
    StateHook(c, c.block->emit->Owner().GetSetup().mips_exception.rfe);
}

void MipsIrEret(MipsIrContext& c) {
    StateHook(c, c.block->emit->Owner().GetSetup().mips_exception.eret);
    c.b->ExitDispatcher();
}

void MipsIrHibernate(MipsIrContext& c) {
    MipsIrFastcallConst(c, reinterpret_cast<const void*>(&MipsCpu::HibernateHelper), 2u,
                        c.d->guest_address + 4u, cerfir::CallHostAddress(c.block->emit->Cpu()));
    c.b->ExitDispatcher();
}

void MipsIrWait(MipsIrContext& c) {
    const MipsDecodedInsn& d = *c.d;
    const void* helper = d.funct == MipsCop0Funct::kSUSPEND
                             ? reinterpret_cast<const void*>(&MipsInterruptChannel::SuspendInsnHelper)
                             : reinterpret_cast<const void*>(&MipsInterruptChannel::StandbyInsnHelper);
    MipsIrFastcallConst(c, helper, 2u, cerfir::CallHostAddress(c.block->emit->InterruptChannel()),
                        d.guest_address + d.length);
    c.b->ExitDispatcher();
}

void MipsIrCopUnusable(MipsIrContext& c) {
    MipsIrFastcallConst(c, reinterpret_cast<const void*>(&MipsExceptionDelivery::CopUnusableHelper),
                        2u, cerfir::CallHostAddress(c.block->emit->Exceptions()), c.d->op & 3u);
}

void MipsIrBreak(MipsIrContext& c) { Exception(c, &MipsExceptionDelivery::BreakHelper); }
void MipsIrSyscall(MipsIrContext& c) { Exception(c, &MipsExceptionDelivery::SyscallHelper); }

void MipsIrReservedInstruction(MipsIrContext& c) {
    Exception(c, &MipsExceptionDelivery::ReservedInstructionHelper);
}

void MipsIrTge(MipsIrContext& c) { TrapRegister(c, Op::kCmpLtS, false); }
void MipsIrTgeu(MipsIrContext& c) { TrapRegister(c, Op::kCmpLtU, false); }
void MipsIrTlt(MipsIrContext& c) { TrapRegister(c, Op::kCmpLtS, true); }
void MipsIrTltu(MipsIrContext& c) { TrapRegister(c, Op::kCmpLtU, true); }
void MipsIrTeq(MipsIrContext& c) { TrapRegister(c, Op::kCmpEq, true); }
void MipsIrTne(MipsIrContext& c) { TrapRegister(c, Op::kCmpEq, false); }
void MipsIrTgei(MipsIrContext& c) { TrapImmediate(c, Op::kCmpLtS, false); }
void MipsIrTgeiu(MipsIrContext& c) { TrapImmediate(c, Op::kCmpLtU, false); }
void MipsIrTlti(MipsIrContext& c) { TrapImmediate(c, Op::kCmpLtS, true); }
void MipsIrTltiu(MipsIrContext& c) { TrapImmediate(c, Op::kCmpLtU, true); }
void MipsIrTeqi(MipsIrContext& c) { TrapImmediate(c, Op::kCmpEq, true); }
void MipsIrTnei(MipsIrContext& c) { TrapImmediate(c, Op::kCmpEq, false); }

}
