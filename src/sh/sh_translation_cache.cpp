#include "sh_translation_cache.h"

#include <cerfengine/sh/sh_cpu.h>
#include <cerfengine/sh/sh_cpu_state.h>
#include <cerfengine/sh/sh_mmu.h>

namespace cerfengine {

CERFENGINE_REGISTER_AS(ShTranslationCache, DramPaTranslationCache);

void ShTranslationCache::OnReady() {
    DramPaTranslationCache::OnReady();
    cpu_state_ = engine_.Get<ShCpu>().State();
}

bool ShTranslationCache::ProbeExecutingFetch(ExecutingFetch* fetch) {
    ShTranslation t{};
    if (!engine_.Get<ShMmu>().ProbeFetch(cpu_state_->pc, &t)) return false;
    fetch->pc = cpu_state_->pc;
    fetch->pa = t.pa;
    return true;
}

bool ShTranslationCache::InsideBlockDeviceAccess() const { return cpu_state_->mmio_access != 0u; }

}
