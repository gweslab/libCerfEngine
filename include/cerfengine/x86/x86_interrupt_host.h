#pragma once

#include <cstdint>

namespace cerfengine {

using X86InterruptAcknowledgeFn = uint8_t (*)(void* context);

struct X86InterruptAckHooks {
    void*                     context     = nullptr;
    X86InterruptAcknowledgeFn acknowledge = nullptr;
};

}
