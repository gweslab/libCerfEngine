#pragma once

#include <cstdint>

#include "calling_convention.h"

namespace cerfengine {

struct PhysicalPage {
    uint8_t* read          = nullptr;
    uint8_t* write         = nullptr;
    bool     bus_routed    = false;
    bool     fetch_backing = false;
};

namespace host {

uint8_t* CERFENGINE_FASTCALL PhysicalTranslate(void* context, uint32_t pa, bool write,
                                               PhysicalPage& page);

const uint8_t* CERFENGINE_FASTCALL PhysicalStorage(void* context, uint32_t pa);

}

}
