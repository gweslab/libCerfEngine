#include "x86_port_io.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "x86_memory_access.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86PortIo);

void X86PortIo::OnReady() {
    ports_     = engine_.GetSetup().x86_ports;
    memory_    = &engine_.Get<X86MemoryAccess>();
    cpu_state_ = engine_.Get<X86Cpu>().State();
}

uint32_t CERFENGINE_CDECL X86PortIo::In(X86PortIo* io, uint32_t port_width) {
    io->memory_->DeliverDueClockEvents();
    io->cpu_state_->mmio_access = 1u;
    const uint32_t value = io->ports_.read(io->ports_.context, port_width & kPortMask, port_width >> kWidthShift);
    io->cpu_state_->mmio_access = 0u;
    return value;
}

void CERFENGINE_CDECL X86PortIo::Out(X86PortIo* io, uint32_t port_width, uint32_t value) {
    io->memory_->DeliverDueClockEvents();
    io->cpu_state_->mmio_access = 1u;
    io->ports_.write(io->ports_.context, port_width & kPortMask, value, port_width >> kWidthShift);
    io->cpu_state_->mmio_access = 0u;
}

}
