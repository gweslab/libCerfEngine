#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>

namespace cerfengine {

using X86PortReadFn  = uint32_t(CERFENGINE_FASTCALL*)(void* context, uint32_t port, uint32_t width_bytes);
using X86PortWriteFn = void(CERFENGINE_FASTCALL*)(void* context, uint32_t port, uint32_t value, uint32_t width_bytes);

struct X86PortHooks {
    void*          context = nullptr;
    X86PortReadFn  read    = nullptr;
    X86PortWriteFn write   = nullptr;
};

}
