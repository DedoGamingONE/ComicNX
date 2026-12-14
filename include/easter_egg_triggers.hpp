#pragma once
#include <chrono>
#include <functional>
#include <string>

namespace easteregg {
enum class CreditsTrigger { None, Studio, PhotoWarning };
class CreditsChordTracker {
public:
    using Clock = std::chrono::steady_clock;
    CreditsTrigger update(Clock::time_point now, bool creditsOpen,
                          bool leftShoulder, bool rightShoulder,
                          bool leftStick, bool rightStick, bool otherDown);
    void reset();
private:
    enum class Kind { None, Studio, Photo };
    Kind kind_ = Kind::None;
    bool qualified_ = false;
    bool latched_ = false;
    Clock::time_point started_{};
};
bool exactPhotoSearch(const std::string &query);
bool routeExactPhotoSearch(const std::string &query,
                           const std::function<bool()> &warningGate,
                           const std::function<void()> &route);
enum class Reveal { None, Studio, Photo };
// Pure reveal-state mapping: each reveal resolves only its own slot.
// A photo state without a valid choice (1 or 2) resolves to no slot (degraded).
const char *revealSlot(Reveal state, int photoChoice);
const char *revealTitle(Reveal state);
const char *revealCaption(Reveal state);
bool bReturnsToCredits(Reveal state);
class OverscrollReveal {
public:
    bool update(bool touchActive, bool atEnd, int overscrollPixels);
    void cancel();
    bool visible() const { return visible_; }
private:
    bool visible_ = false;
};
}
