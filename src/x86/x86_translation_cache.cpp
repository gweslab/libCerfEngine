#include "x86_translation_cache.h"

#include <cerfengine/x86/x86_cpu.h>

namespace cerfengine {

CERFENGINE_REGISTER_AS(X86TranslationCache, DramPaTranslationCache);

void X86TranslationCache::OnReady() {
    DramPaTranslationCache::OnReady();
    cpu_ = &engine_.Get<X86Cpu>();
}

bool X86TranslationCache::ProbeExecutingFetch(ExecutingFetch* fetch) {
    fetch->pc = cpu_->State()->lip;
    return cpu_->LinearToPa(fetch->pc, &fetch->pa);
}

bool X86TranslationCache::InsideBlockDeviceAccess() const { return cpu_->State()->mmio_access != 0u; }

}
