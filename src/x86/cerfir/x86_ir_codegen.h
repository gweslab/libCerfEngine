#pragma once

#include <cstddef>
#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/engine.h>

#include "../../cerfir/cerfir_block.h"
#include "../../cerfir/cerfir_guest_model.h"
#include "../../cerfir/cerfir_host_lowering.h"
#include "../x86_decoded_insn.h"
#include "x86_ir_context.h"

namespace cerfengine {

class EngineHost;
class X86ControlRegisters;
class X86Cpu;
class X86RealModeInterrupts;
class X86CpuIdentification;
class X86EflagsLoad;
class X86FarReturn;
class X86FarTransfer;
class X86ModelSpecificRegisters;
class X86SystemManagement;
class X86PortIo;
class X86SegmentLoader;
class X86StringOps;
struct X86CpuState;

namespace cerfir {
class Builder;
}

struct X86BlockContext {
    uint32_t cs_base;
    uint32_t code_mode;
};

class X86IrCodegen : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }
    void OnReady() override;

    size_t Generate(const X86DecodedInsn* insns, uint32_t count, const X86BlockContext& context,
                    const cerfir::BlockLink* link, uint8_t* code, uint8_t* code_end);

    void       EmitFault(X86IrContext& c, X86Untranslated reason, uint32_t detail);
    void       EmitUntranslated(X86IrContext& c, X86Untranslated reason);
    X86PortIo*           PortIo() const { return port_io_; }
    X86SegmentLoader*    SegmentLoader() const { return segment_loader_; }
    X86ControlRegisters* ControlRegisters() const { return control_registers_; }
    X86StringOps*        StringOps() const { return string_ops_; }
    X86FarTransfer*      FarTransfer() const { return far_transfer_; }
    X86FarReturn*        FarReturn() const { return far_return_; }
    X86CpuIdentification* CpuIdentification() const { return cpu_identification_; }
    X86ModelSpecificRegisters* ModelSpecificRegisters() const { return model_specific_registers_; }
    X86EflagsLoad*        EflagsLoad() const { return eflags_load_; }
    X86SystemManagement*  SystemManagement() const { return system_management_; }
    X86Cpu*               Cpu() const { return cpu_; }
    X86RealModeInterrupts* RealModeInterrupts() const { return real_mode_interrupts_; }

private:
    void        TranslateBlock(const X86DecodedInsn* insns, uint32_t count, const X86BlockContext& context);
    void        EmitContextGuard(cerfir::Builder& b, uint32_t disp, uint32_t expected);
    static bool PrefixUntranslated(const X86DecodedInsn& d, X86Untranslated* reason);

    static void CERFENGINE_CDECL TraceDispatchPcHelper(X86IrCodegen* codegen, uint32_t linear);
    static void CERFENGINE_CDECL UntranslatedHelper(X86IrCodegen* codegen, uint32_t linear, uint32_t reason,
                                                    uint32_t detail);

    EngineHost*             host_      = nullptr;
    X86CpuState*            cpu_state_ = nullptr;
    X86PortIo*              port_io_   = nullptr;
    X86SegmentLoader*       segment_loader_    = nullptr;
    X86ControlRegisters*    control_registers_ = nullptr;
    X86StringOps*           string_ops_        = nullptr;
    X86FarTransfer*         far_transfer_      = nullptr;
    X86FarReturn*           far_return_        = nullptr;
    X86CpuIdentification*   cpu_identification_ = nullptr;
    X86ModelSpecificRegisters* model_specific_registers_ = nullptr;
    X86EflagsLoad*          eflags_load_       = nullptr;
    X86SystemManagement*    system_management_ = nullptr;
    X86Cpu*                 cpu_               = nullptr;
    X86RealModeInterrupts*  real_mode_interrupts_ = nullptr;
    cerfir::Block           block_;
    cerfir::HostLowering    lowering_;
    cerfir::GuestModel      model_;
    cerfir::HostGuestTarget target_;
    bool                    verify_ = false;
};

}
