#include <cerfengine/chain_exit_requests.h>

#include "guest_idle_wait.h"

#include <cerfengine/host_request_channel.h>

#include <atomic>

namespace cerfengine {

void ChainExitRequests::Bind(GuestIdleWait& idle, HostRequestChannel& host_requests, uint32_t& word,
                             ChainExitBits bits) {
    idle_          = &idle;
    host_requests_ = &host_requests;
    word_          = &word;
    bits_          = bits;
    host_requests_->SetKick([this] { idle_->SetExitBit(*word_, bits_.host_request, true); });
}

bool ChainExitRequests::Has(uint32_t bit) const {
    return (std::atomic_ref<uint32_t>(*word_).load(std::memory_order_acquire) & bit) != 0u;
}

void ChainExitRequests::SetHostExit(bool requested) { idle_->SetExitBit(*word_, bits_.host, requested); }

bool ChainExitRequests::HostExitRequested() const { return Has(bits_.host); }

void ChainExitRequests::SetResetRequest(bool requested) { idle_->SetExitBit(*word_, bits_.reset, requested); }

bool ChainExitRequests::ResetRequested() const { return Has(bits_.reset); }

void ChainExitRequests::RunHostRequests() {
    if (!Has(bits_.host_request)) return;
    std::atomic_ref<uint32_t> word(*word_);
    if ((word.fetch_and(~bits_.host_request, std::memory_order_acq_rel) & bits_.host_request) != 0u) {
        host_requests_->RunListeners();
    }
}

}
