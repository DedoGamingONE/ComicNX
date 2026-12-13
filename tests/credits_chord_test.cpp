#include "credits_chord.hpp"

#include <cstdio>
#include <chrono>

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const char *message) {
    ++checks;
    if(!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void testSingleStickDoesNotArm() {
    credits::ChordTracker tracker;
    const auto start = Clock::time_point{};
    check(!tracker.update(start, true, false, false), "left stick alone does nothing");
    check(!tracker.update(start + 2s, true, false, false), "long single stick hold does nothing");
    check(!tracker.update(start + 3s, false, false, false), "single stick release does nothing");
}

void testRequiresFullSimultaneousSecondAndRelease() {
    credits::ChordTracker tracker;
    const auto start = Clock::time_point{};
    check(!tracker.update(start, true, true, false), "simultaneous chord starts silently");
    check(!tracker.update(start + 999ms, true, true, false), "999 ms is below threshold");
    check(!tracker.update(start + 1000ms, true, true, false), "threshold while held remains silent");
    check(!tracker.update(start + 1100ms, true, false, false), "first stick release does not activate");
    check(tracker.update(start + 1200ms, false, false, false), "release of both after qualified hold activates");
    check(!tracker.update(start + 1300ms, false, false, false), "one chord activates only once");
    check(!tracker.update(start + 1400ms, true, true, false), "new chord may arm after both were released");
}

void testOtherButtonResetsElapsedTime() {
    credits::ChordTracker tracker;
    const auto start = Clock::time_point{};
    check(!tracker.update(start, true, true, false), "chord starts timer");
    check(!tracker.update(start + 800ms, true, true, true), "other press-down resets the timer");
    check(!tracker.update(start + 801ms, true, true, false), "new uninterrupted interval starts after the other press");
    check(!tracker.update(start + 1700ms, true, true, false), "pre-reset elapsed time is not counted");
    check(!tracker.update(start + 1800ms, true, true, false), "fresh 999 ms remains below threshold");
    check(!tracker.update(start + 1801ms, true, true, false), "fresh threshold does not activate before release");
    check(tracker.update(start + 1900ms, false, false, false), "fresh hold activates on release");
}

void testShortChordAndInterruptedChordDoNotFire() {
    credits::ChordTracker tracker;
    const auto start = Clock::time_point{};
    check(!tracker.update(start, true, true, false), "short chord begins");
    check(!tracker.update(start + 500ms, false, false, false), "short chord release does not fire");
    check(!tracker.update(start + 600ms, true, true, false), "second short chord begins");
    check(!tracker.update(start + 1700ms, true, true, true), "other button interrupts the second chord");
    check(!tracker.update(start + 1800ms, false, false, false), "interrupted chord release does not fire");
}
}

int main() {
    testSingleStickDoesNotArm();
    testRequiresFullSimultaneousSecondAndRelease();
    testOtherButtonResetsElapsedTime();
    testShortChordAndInterruptedChordDoNotFire();
    if(failures) {
        std::fprintf(stderr, "FAIL: %d/%d credits chord checks failed\n", failures, checks);
        return 1;
    }
    std::printf("PASS: %d credits chord checks\n", checks);
    return 0;
}
