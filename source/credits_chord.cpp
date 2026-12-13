#include "credits_chord.hpp"

namespace credits {

bool ChordTracker::update(Clock::time_point now, bool leftStickHeld,
                          bool rightStickHeld, bool otherPressDown) {
    if(latched_) {
        if(!leftStickHeld && !rightStickHeld)
            latched_ = false;
        return false;
    }

    if(otherPressDown && holding_) {
        holding_ = false;
        qualified_ = false;
        return false;
    }

    if(leftStickHeld && rightStickHeld) {
        if(!holding_) {
            holding_ = true;
            qualified_ = false;
            started_ = now;
        }
        if(now - started_ >= std::chrono::seconds(1))
            qualified_ = true;
        return false;
    }

    if(holding_) {
        if(now - started_ >= std::chrono::seconds(1))
            qualified_ = true;
        holding_ = false;
    }

    if(!leftStickHeld && !rightStickHeld && qualified_) {
        qualified_ = false;
        latched_ = true;
        return true;
    }
    return false;
}

} // namespace credits
