#include "easter_egg_triggers.hpp"
#include <algorithm>
#include <cctype>
#include <string>

namespace easteregg {
CreditsTrigger CreditsChordTracker::update(Clock::time_point now, bool creditsOpen,
                                            bool leftShoulder, bool rightShoulder,
                                            bool leftStick, bool rightStick, bool otherDown) {
    if(!creditsOpen) { reset(); return CreditsTrigger::None; }
    if(latched_) {
        if(!leftShoulder && !rightShoulder && !leftStick && !rightStick) latched_ = false;
        return CreditsTrigger::None;
    }
    const bool studio = leftShoulder && rightShoulder && !leftStick && !rightStick;
    const bool photo = leftStick && rightStick && !leftShoulder && !rightShoulder;
    const Kind requested = studio ? Kind::Studio : (photo ? Kind::Photo : Kind::None);
    if(otherDown && kind_ != Kind::None) { kind_ = Kind::None; qualified_ = false; latched_ = true; return CreditsTrigger::None; }
    if(requested != Kind::None) {
        if(kind_ != requested) { kind_ = requested; qualified_ = false; started_ = now; }
        if(now - started_ >= std::chrono::seconds(1)) qualified_ = true;
        return CreditsTrigger::None;
    }
    const Kind completed = kind_;
    if(kind_ != Kind::None && now - started_ >= std::chrono::seconds(1)) qualified_ = true;
    kind_ = Kind::None;
    if(qualified_) {
        qualified_ = false; latched_ = true;
        return completed == Kind::Studio ? CreditsTrigger::Studio : CreditsTrigger::PhotoWarning;
    }
    return CreditsTrigger::None;
}
void CreditsChordTracker::reset() { kind_ = Kind::None; qualified_ = false; latched_ = false; started_ = Clock::time_point{}; }
bool exactPhotoSearch(const std::string &query) {
    std::string folded(query);
    std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char c) {
        return c == '+' ? ' ' : (char)std::tolower(c);
    });
    return folded == "anal milf tribadism";
}
bool routeExactPhotoSearch(const std::string &query,
                           const std::function<bool()> &warningGate,
                           const std::function<void()> &route) {
    if(!exactPhotoSearch(query)) return false;
    if(warningGate && warningGate() && route) route();
    return true;
}
const char *revealSlot(Reveal state, int photoChoice) {
    switch(state) {
        case Reveal::Studio: return "easter_studio_shigeki";
        case Reveal::Photo:
            if(photoChoice == 1) return "easter_photo_1";
            if(photoChoice == 2) return "easter_photo_2";
            return nullptr;
        default: return nullptr;
    }
}
const char *revealTitle(Reveal state) {
    switch(state) {
        case Reveal::Studio: return "Studio Shigeki";
        case Reveal::Photo: return "Hidden photo";
        default: return "";
    }
}
const char *revealCaption(Reveal state) {
    switch(state) {
        case Reveal::Studio: return "SHIGEKI";
        default: return "";
    }
}
bool bReturnsToCredits(Reveal state) { return state != Reveal::None; }
bool OverscrollReveal::update(bool touchActive, bool atEnd, int overscrollPixels) {
    visible_ = touchActive && atEnd && overscrollPixels > 0;
    return visible_;
}
void OverscrollReveal::cancel() { visible_ = false; }
}
