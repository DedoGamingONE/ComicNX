#pragma once

#include <chrono>

namespace credits {

class ChordTracker {
public:
    using Clock = std::chrono::steady_clock;

    // Returns true once the user has held both stick clicks for at least
    // one second and released the chord. otherPressDown is the current
    // frame's DOWN edge for any input except the two stick-click buttons.
    bool update(Clock::time_point now, bool leftStickHeld,
                bool rightStickHeld, bool otherPressDown);

private:
    bool holding_ = false;
    bool qualified_ = false;
    bool latched_ = false;
    Clock::time_point started_{};
};

} // namespace credits
