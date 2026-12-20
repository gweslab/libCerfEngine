#pragma once

namespace cerfengine {

using X86SmmActiveFn = void (*)(void* context, bool active);

struct X86SmmHooks {
    void*          context = nullptr;
    X86SmmActiveFn active  = nullptr;
};

}
