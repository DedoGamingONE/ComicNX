#pragma once

#include <chrono>

namespace menu_repeat {
using Clock = std::chrono::steady_clock;

class Gate {
public:
    static constexpr std::chrono::milliseconds InitialDelay{300};
    static constexpr std::chrono::milliseconds RepeatInterval{80};

    bool update(bool pressed, bool held, Clock::time_point now) {
        if(pressed) {
            active_ = true;
            nextRepeat_ = now + InitialDelay;
            return true;
        }
        if(!held) {
            active_ = false;
            return false;
        }
        if(!active_) {
            active_ = true;
            nextRepeat_ = now + InitialDelay;
            return false;
        }
        if(now < nextRepeat_)
            return false;
        nextRepeat_ = now + RepeatInterval;
        return true;
    }

private:
    bool active_ = false;
    Clock::time_point nextRepeat_{};
};
}
