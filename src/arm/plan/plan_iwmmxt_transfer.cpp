#include <cerfengine/arm/block_context.h>

#include "../arm_emit_services.h"
#include "../arm_iwmmxt.h"
#include "plan_fns.h"

namespace cerfengine {

ArmCallPlan ArmPlanIwmmxtTransfer(const DecodedInsn& d, const BlockContext& ctx) {
    const uint32_t insn      = d.raw;
    const bool     control   = (insn >> 28) == 0xFu;
    const bool     word_unit = (insn & (1u << 8)) != 0u;
    const bool     wide      = (insn & (1u << 22)) != 0u;
    const bool     pre       = (insn & (1u << 24)) != 0u;
    const bool     up        = (insn & (1u << 23)) != 0u;
    const bool     writeback = (insn & (1u << 21)) != 0u;
    if (!pre && !writeback && !up) return ArmUndefinedCallPlan();
    if (control && !ArmIwmmxt::ControlRegisterExists(d.crd)) return ArmUndefinedCallPlan();

    const uint32_t size   = control ? 2u : word_unit ? (wide ? 3u : 2u) : (wide ? 1u : 0u);
    const uint32_t imm    = (insn & 0xFFu) << (word_unit ? 2u : 0u);
    const int32_t  offset = up ? static_cast<int32_t>(imm) : -static_cast<int32_t>(imm);
    uint32_t       flags  = size << ArmIwmmxt::kTransferSizeShift;
    if (d.l != 0u) flags |= ArmIwmmxt::kTransferLoad;
    if (control)   flags |= ArmIwmmxt::kTransferControl;
    if (pre)       flags |= ArmIwmmxt::kTransferPre;
    if (writeback) flags |= ArmIwmmxt::kTransferWriteback;
    return ArmPlannedCall(reinterpret_cast<const void*>(&ArmIwmmxt::TransferHelper),
                          {ArmCallPlanPointer(ctx.emit->Iwmmxt()), d.guest_address, ArmPcReadValue(&d, &ctx), d.rn,
                           d.crd, static_cast<uint32_t>(offset), flags},
                          true);
}

}
