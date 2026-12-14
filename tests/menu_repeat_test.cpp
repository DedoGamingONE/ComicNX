#include "menu_repeat.hpp"

#include <chrono>
#include <cstdio>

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

void testDownHoldRepeatsAfterInitialDelay() {
    menu_repeat::Gate gate;
    const auto start = Clock::time_point{};
    check(gate.update(true, true, start), "Down press scrolls once immediately");
    check(!gate.update(false, true, start + 299ms), "Down hold waits through the initial delay");
    check(gate.update(false, true, start + 300ms), "Down hold scrolls at the initial-delay boundary");
    check(!gate.update(false, true, start + 379ms), "Down hold waits between repeat ticks");
    check(gate.update(false, true, start + 380ms), "Down hold scrolls at the steady repeat interval");
    check(!gate.update(false, false, start + 381ms), "Down release stops scrolling");
}

void testUpHoldRepeatsAfterInitialDelay() {
    menu_repeat::Gate gate;
    const auto start = Clock::time_point{};
    check(gate.update(true, true, start), "Up press scrolls once immediately");
    check(!gate.update(false, true, start + 299ms), "Up hold waits through the initial delay");
    check(gate.update(false, true, start + 300ms), "Up hold scrolls at the initial-delay boundary");
    check(!gate.update(false, true, start + 379ms), "Up hold waits between repeat ticks");
    check(gate.update(false, true, start + 380ms), "Up hold scrolls at the steady repeat interval");
    check(!gate.update(false, false, start + 381ms), "Up release stops scrolling");
}

void testEachPressRestartsInitialDelay() {
    menu_repeat::Gate gate;
    const auto start = Clock::time_point{};
    check(gate.update(true, true, start), "first Down press scrolls immediately");
    check(!gate.update(false, false, start + 40ms), "release cancels the active hold");
    check(gate.update(true, true, start + 50ms), "second Down press also scrolls immediately");
    check(!gate.update(false, true, start + 349ms), "second hold waits its own initial delay");
    check(gate.update(false, true, start + 350ms), "second hold repeats at its own delay boundary");
}
}

int main() {
    testDownHoldRepeatsAfterInitialDelay();
    testUpHoldRepeatsAfterInitialDelay();
    testEachPressRestartsInitialDelay();
    if(failures) {
        std::fprintf(stderr, "FAIL: %d/%d menu repeat checks failed\n", failures, checks);
        return 1;
    }
    std::printf("PASS: %d menu repeat checks\n", checks);
    return 0;
}
