#pragma once

#include <cstdint>

namespace cerfengine {

class GuestIdleWait;
class HostRequestChannel;

struct ChainExitBits {
    uint32_t host;
    uint32_t host_request;
    uint32_t reset;
};

class ChainExitRequests {
public:
    void Bind(GuestIdleWait& idle, HostRequestChannel& host_requests, uint32_t& word, ChainExitBits bits);

    void SetHostExit(bool requested);
    bool HostExitRequested() const;
    void SetResetRequest(bool requested);
    bool ResetRequested() const;
    void RunHostRequests();

private:
    bool Has(uint32_t bit) const;

    GuestIdleWait*      idle_          = nullptr;
    HostRequestChannel* host_requests_ = nullptr;
    uint32_t*           word_          = nullptr;
    ChainExitBits       bits_{};
};

}
