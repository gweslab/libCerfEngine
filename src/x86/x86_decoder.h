#pragma once

#include <cstdint>

#include <cerfengine/engine.h>

#include "x86_decoded_insn.h"

namespace cerfengine {

class X86Decoder : public EngineService {
public:
    using EngineService::EngineService;

    bool ShouldRegister() override { return engine_.GetSetup().isa == Isa::kX86; }

    X86DecodedInsn Decode(const X86InsnBytes& bytes, uint32_t linear, bool code32) const;
};

}
