#pragma once
#include <atomic>
#include <cstdint>

namespace cap {
// One main-thread writer. Odd epochs are active. Suspension invalidates
// queued operations even if the application resumes before they run.
class Foreground {
    std::atomic<uint64_t> epoch{0};
public:
    uint64_t snapshot() const { return epoch.load(); }
    void transition(bool active) {
        if(bool(snapshot() & 1) != active) ++epoch;
    }
    bool permits(uint64_t started) const {
        return (started & 1) && started==snapshot();
    }
};
}
