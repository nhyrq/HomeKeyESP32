#pragma once

#include <stdint.h>

namespace HomeKey {

// Prevents starting another HomeKey session while the previously detected
// contactless target is still in the reader field. A few consecutive empty
// polls are required before the reader is re-armed, avoiding false re-arming
// during short RF gaps.
class TagRemovalGuard {
public:
    static constexpr uint8_t kRequiredAbsentPolls = 3;

    void arm() {
        waiting_ = true;
        absentPolls_ = 0;
    }

    // Returns true exactly when the guard transitions back to the armed/ready
    // state after enough consecutive polls report no target.
    bool observe(bool targetPresent) {
        if (!waiting_) return false;

        if (targetPresent) {
            absentPolls_ = 0;
            return false;
        }

        if (++absentPolls_ >= kRequiredAbsentPolls) {
            waiting_ = false;
            absentPolls_ = 0;
            return true;
        }
        return false;
    }

    bool waitingForRemoval() const { return waiting_; }

private:
    bool waiting_ = false;
    uint8_t absentPolls_ = 0;
};

} // namespace HomeKey
