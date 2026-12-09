#pragma once
/*
 * Pure decision logic for the temporary-unlock step of the parental-controls
 * gate (card t_5faf9b8f, C10 fix).
 *
 * The gate may only Block when restrictions are PROVABLY enabled AND
 * provably not temporarily unlocked (fail-open policy; see the notes at the
 * top of source/pctl.cpp). pctlIsRestrictionTemporaryUnlocked() FAILING does
 * not prove the "not unlocked" state: before this fix a failed query fell
 * through with temp_unlocked=false and the applet challenge could still end
 * in a Block on a later error verdict, contrary to the documented rule.
 *
 * The decision is extracted here as a pure function so all three outcomes are
 * unit-testable on the host (tests/test_pctl_gate.cpp) without libnx:
 *
 *   query failed             -> QueryFailedAllow    (fail open, log the reason)
 *   succeeded, reported true -> UnlockedAllow       (restrictions temporarily unlocked)
 *   succeeded, reported false-> ProvenLockedProceed (ONLY path that may reach
 *                                                    the PIN challenge)
 *
 * This header must stay free of libnx/switch.h dependencies so host tests can
 * compile it standalone.
 */
namespace pctl {

enum class TempUnlockDecision {
    QueryFailedAllow,    // pctlIsRestrictionTemporaryUnlocked() failed -> fail open
    UnlockedAllow,       // succeeded and reported true -> allow
    ProvenLockedProceed, // succeeded and reported false -> proven; challenge may proceed
};

// query_succeeded = R_SUCCEEDED(rc) from pctlIsRestrictionTemporaryUnlocked().
// temp_unlocked is only meaningful when query_succeeded is true; on failure the
// out-param value (possibly stale/garbage) must not influence the decision.
inline TempUnlockDecision decideTempUnlock(bool query_succeeded, bool temp_unlocked) {
    if (!query_succeeded) {
        return TempUnlockDecision::QueryFailedAllow;
    }
    return temp_unlocked ? TempUnlockDecision::UnlockedAllow
                         : TempUnlockDecision::ProvenLockedProceed;
}

} // namespace pctl