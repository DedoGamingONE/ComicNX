// Host-side unit tests for the pure temporary-unlock decision logic in
// include/pctl_gate.hpp (card t_5faf9b8f, C10 fix). No libnx/switch.h needed:
// the gate's Block-eligibility rule is decided by this pure function, and
// source/pctl.cpp calls exactly this function, so these tests verify the
// production decision path.
//
// Build & run:  bash tests/run_host_tests.sh
// or manually:  g++ -std=c++17 -Iinclude tests/test_pctl_gate.cpp -o test_pctl_gate && ./test_pctl_gate
#include "pctl_gate.hpp"

#include <cstdio>

static int g_failures = 0;

#define CHECK(expr, expected)                                               \
    do {                                                                    \
        pctl::TempUnlockDecision got_ = (expr);                             \
        if (got_ != (expected)) {                                           \
            std::printf("FAIL %s:%d: %s -> got %d, want %d\n", __FILE__,    \
                        __LINE__, #expr, (int)got_, (int)(expected));       \
            ++g_failures;                                                   \
        } else {                                                            \
            std::printf("ok   %s\n", #expr);                                \
        }                                                                   \
    } while (0)

int main() {
    using pctl::TempUnlockDecision;

    // --- The regression this fix addresses (review finding on 47543e9) -----
    // A FAILED query must fail open no matter what the out-param holds;
    // "not temporarily unlocked" is unproven, so no Block is eligible.
    CHECK(pctl::decideTempUnlock(false, false), TempUnlockDecision::QueryFailedAllow);
    CHECK(pctl::decideTempUnlock(false, true),  TempUnlockDecision::QueryFailedAllow);

    // --- Succeeded and reported true: restrictions temporarily unlocked ----
    // Allow is preserved (unchanged behavior).
    CHECK(pctl::decideTempUnlock(true, true), TempUnlockDecision::UnlockedAllow);

    // --- Succeeded and reported false: proven not temporarily unlocked -----
    // This is the ONLY outcome that may proceed to the PIN challenge (and the
    // only path in runGate() that can ever return GateVerdict::Block).
    CHECK(pctl::decideTempUnlock(true, false), TempUnlockDecision::ProvenLockedProceed);

    if (g_failures == 0) {
        std::printf("pctl_gate tests: ALL PASS\n");
        return 0;
    }
    std::printf("pctl_gate tests: %d FAILURE(S)\n", g_failures);
    return 1;
}