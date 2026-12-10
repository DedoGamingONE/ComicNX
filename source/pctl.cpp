#include "pctl.hpp"
#include "pctl_gate.hpp"
#include "fs.hpp"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/*
 * Implementation notes (issue #10 / card C10):
 *
 * - Fail-open policy: the gate may only Block when ALL of the following hold:
 *     1. the pc service initialized,
 *     2. pctlIsRestrictionEnabled() succeeded and reported enabled=1,
 *     3. restrictions are not temporarily unlocked,
 *     4. the LibraryAppletAuth applet launched, ran to a Normal exit, and
 *        returned a 4-byte verdict storage,
 *     5. that stored verdict is an error (the user actually failed the PIN).
 *   Anything else allows and logs why. A comic viewer on the owner's own SD
 *   card must never be trapped behind a check it cannot evaluate reliably.
 *
 * - The applet challenge mirrors libnx's private _pctlauthShow()
 *   (nx/source/applets/pctlauth.c + nx/source/applets/libapplet.c) stage by
 *   stage using only public APIs, so "the applet never launched" (launch
 *   failure), "the applet exited abnormally" (e.g. canceled, or the fatalerr
 *   the auth applet throws when no PIN is registered - see switchbrew wiki
 *   Auth_Applet) and "the applet's own verdict" can no longer be confused
 *   with each other. That conflation was the false-positive path of issue #10.
 *
 * - pctlExit() runs right after the pc-service queries (before the applet
 *   challenge), matching the direction of the author's own rewrite branch.
 *
 * - C10 fix (card t_5faf9b8f): a FAILED pctlIsRestrictionTemporaryUnlocked()
 *   query is treated as "state unproven" (fail open with a distinct log
 *   reason), NOT as a successful false - otherwise a later error verdict
 *   could Block although condition 3 above was never proven. The decision
 *   lives in the pure pctl_gate.hpp helper (host-tested in
 *   tests/test_pctl_gate.cpp) and runGate() calls exactly that helper.
 */

namespace pctl {

static const char *kLogPath = "sdmc:/switch/ComicNX/pctl_debug.log";
static bool g_log_dir_ready = false;

// Decode a Result for logs: raw hex plus module/description per libnx macros.
static const char *fmtResult(char *buf, size_t buf_size, Result rc) {
    snprintf(buf, buf_size, "0x%08x (module=0x%x desc=0x%x)",
             (unsigned)rc, (unsigned)R_MODULE(rc), (unsigned)R_DESCRIPTION(rc));
    return buf;
}

static const char *exitReasonName(LibAppletExitReason reason) {
    switch (reason) {
        case LibAppletExitReason_Normal:     return "Normal";
        case LibAppletExitReason_Canceled:   return "Canceled";
        case LibAppletExitReason_Abnormal:   return "Abnormal";
        case LibAppletExitReason_Unexpected: return "Unexpected";
        default:                             return "Unknown";
    }
}

// Log one line to stderr and append it to the SD-card debug log. File writes
// are best-effort: if the SD card is unavailable the line still goes to stderr
// (nxlink console in DEBUG builds).
static void logLine(const char *fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    fprintf(stderr, "[ComicNX][pctl] %s\n", line);

    if (!g_log_dir_ready) {
        // Ensure the app's data directory exists (idempotent; ignores failure).
        fs::mkpath("sdmc:/switch/ComicNX");
        g_log_dir_ready = true;
    }
    FILE *file = fopen(kLogPath, "ab");
    if (file) {
        fprintf(file, "[ComicNX][pctl] %s\n", line);
        fflush(file);
        fclose(file);
    }
}

GateVerdict runGate() {
    u64 tick = armGetSystemTick();
    u64 uptime_s = armGetSystemTickFreq() ? (tick / armGetSystemTickFreq()) : 0;

    // E2 (t_799bba28): version comes from the Makefile APP_VERSION via the
    // injected APP_VERSION_STR macro (single source of truth with the .nacp).
    logLine("==== gate run: app version " APP_VERSION_STR ", uptime %us ====", (unsigned long)uptime_s);
    {
        u32 hos = hosversionGet();
        logLine("HOS %u.%u.%u (0x%08x) atmosphere=%s",
                (unsigned)HOSVER_MAJOR(hos), (unsigned)HOSVER_MINOR(hos),
                (unsigned)HOSVER_MICRO(hos), (unsigned)hos,
                hosversionIsAtmosphere() ? "yes" : "no");
    }

    // --- Stage 0: pc service availability ---------------------------------
    Result rc = pctlInitialize();
    char rc_buf[64];
    if (R_FAILED(rc)) {
        logLine("pctlInitialize FAILED %s -> VERDICT=ALLOW reason=pctl-service-unavailable",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        return GateVerdict::Allow;
    }
    logLine("pctlInitialize ok");

    // --- Stage 1: are restrictions enabled at all? ------------------------
    bool pc_active = false;
    rc = pctlIsRestrictionEnabled(&pc_active);
    if (R_FAILED(rc)) {
        logLine("IsRestrictionEnabled FAILED %s -> VERDICT=ALLOW reason=pc-query-failed",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        pctlExit();
        return GateVerdict::Allow;
    }
    logLine("IsRestrictionEnabled ok enabled=%d", pc_active ? 1 : 0);

    if (!pc_active) {
        // The issue #10 case: parental controls off means the app simply opens.
        logLine("VERDICT=ALLOW reason=parental-controls-disabled");
        pctlExit();
        return GateVerdict::Allow;
    }

    // Best-effort diagnostics for the owner's re-test (individual failures OK).
    u32 safety_level = 0;
    rc = pctlGetSafetyLevel(&safety_level);
    logLine("GetSafetyLevel %s level=%u",
            fmtResult(rc_buf, sizeof(rc_buf), rc), (unsigned)safety_level);

    PctlRestrictionSettings settings;
    memset(&settings, 0, sizeof(settings));
    rc = pctlGetCurrentSettings(&settings);
    logLine("GetCurrentSettings %s rating_age=%u sns_post_restriction=%d free_communication_restriction=%d",
            fmtResult(rc_buf, sizeof(rc_buf), rc),
            (unsigned)settings.rating_age,
            settings.sns_post_restriction ? 1 : 0,
            settings.free_communication_restriction ? 1 : 0);

    bool temp_unlocked = false;
    rc = pctlIsRestrictionTemporaryUnlocked(&temp_unlocked);
    // C10 fix (t_5faf9b8f): a FAILED query must not fall through as if it
    // had reported false - "not temporarily unlocked" would then be
    // unproven and a later error verdict could Block. Decide via the pure
    // helper (host-tested in tests/test_pctl_gate.cpp); the out-param is
    // ignored on failure, so a stale value cannot influence the verdict.
    TempUnlockDecision unlock_decision = decideTempUnlock(R_SUCCEEDED(rc), temp_unlocked);
    if (unlock_decision == TempUnlockDecision::QueryFailedAllow) {
        logLine("IsRestrictionTemporaryUnlocked FAILED %s -> VERDICT=ALLOW reason=temp-unlock-query-failed (fail-open; not-unlocked state unproven)",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        // The pc session is not needed by the applet challenge; close it now.
        pctlExit();
        return GateVerdict::Allow;
    }
    logLine("IsRestrictionTemporaryUnlocked ok unlocked=%d", temp_unlocked ? 1 : 0);
    if (unlock_decision == TempUnlockDecision::UnlockedAllow) {
        logLine("VERDICT=ALLOW reason=restrictions-temporarily-unlocked");
        pctlExit();
        return GateVerdict::Allow;
    }
    // ProvenLockedProceed: the query succeeded and reported false, so the
    // "not temporarily unlocked" condition is proven and the PIN challenge
    // below is the only remaining path to a Block.

    // The pc session is not needed by the applet challenge; close it now
    // (this also matches the author's rewrite branch).
    pctlExit();

    // --- Stage 2: the PIN challenge, stage-separated -----------------------
    // Same applet and arguments as libnx's pctlauthShow(true):
    // LibraryAppletAuth (title 0100000000001001), PctlAuthType_Show, arg0=1
    // ("validate the input PIN"), LaVersion 2 on FW 4.0.0+.
    logLine("restrictions enabled -> launching auth applet 0100000000001001 (AppletId 0x%x) PIN challenge",
            (unsigned)AppletId_LibraryAppletAuth);

    AppletHolder holder;
    memset(&holder, 0, sizeof(holder));
    rc = appletCreateLibraryApplet(&holder, AppletId_LibraryAppletAuth, LibAppletMode_AllForeground);
    if (R_FAILED(rc)) {
        logLine("applet create FAILED %s -> VERDICT=ALLOW reason=applet-launch-failed (applet never ran; fail-open)",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        return GateVerdict::Allow;
    }
    logLine("applet create ok");

    LibAppletArgs common_args;
    libappletArgsCreate(&common_args, hosversionAtLeast(4, 0, 0) ? 2 : 1);
    PctlAuthArg auth_arg;
    memset(&auth_arg, 0, sizeof(auth_arg));
    auth_arg.type = PctlAuthType_Show;
    auth_arg.arg0 = 1; // true = validate the input PIN

    rc = libappletArgsPush(&common_args, &holder);
    if (R_SUCCEEDED(rc)) rc = libappletPushInData(&holder, &auth_arg, sizeof(auth_arg));
    if (R_FAILED(rc)) {
        logLine("applet arg push FAILED %s -> VERDICT=ALLOW reason=applet-protocol-failed (fail-open)",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        appletHolderClose(&holder);
        return GateVerdict::Allow;
    }
    logLine("applet args pushed");

    rc = appletHolderStart(&holder);
    if (R_SUCCEEDED(rc)) appletHolderJoin(&holder);
    if (R_FAILED(rc)) {
        logLine("applet start/join FAILED %s -> VERDICT=ALLOW reason=applet-launch-failed (fail-open)",
                fmtResult(rc_buf, sizeof(rc_buf), rc));
        appletHolderClose(&holder);
        return GateVerdict::Allow;
    }

    LibAppletExitReason exit_reason = appletHolderGetExitReason(&holder);
    if (exit_reason != LibAppletExitReason_Normal) {
        // Canceled: the user backed out of the challenge. Abnormal: the applet
        // died - this is where the "no PIN registered" fatalerr lands (see
        // switchbrew wiki Auth_Applet). Unexpected: anything else. None of
        // these prove the user failed a PIN, so fail open and let the log tell.
        logLine("applet exited abnormally reason=%d (%s) -> VERDICT=ALLOW reason=applet-exit-abnormal (fail-open; no PIN registered? user canceled?)",
                (int)exit_reason, exitReasonName(exit_reason));
        appletHolderClose(&holder);
        return GateVerdict::Allow;
    }
    logLine("applet exited normally");

    // --- Stage 3: the applet's own verdict ---------------------------------
    Result verdict = 0;
    size_t out_size = 0;
    rc = libappletPopOutData(&holder, &verdict, sizeof(verdict), &out_size);
    appletHolderClose(&holder);
    if (R_FAILED(rc) || out_size != sizeof(verdict)) {
        logLine("applet verdict missing %s out_size=%u -> VERDICT=ALLOW reason=no-verdict (fail-open)",
                fmtResult(rc_buf, sizeof(rc_buf), rc), (unsigned)out_size);
        return GateVerdict::Allow;
    }
    logLine("applet verdict %s", fmtResult(rc_buf, sizeof(rc_buf), verdict));

    if (R_SUCCEEDED(verdict)) {
        logLine("VERDICT=ALLOW reason=pin-challenge-passed");
        return GateVerdict::Allow;
    }

    // The only Block path: applet ran to a Normal exit and stored an error
    // verdict of its own - the user failed the PIN challenge.
    logLine("VERDICT=BLOCK reason=pin-challenge-failed verdict=%s",
            fmtResult(rc_buf, sizeof(rc_buf), verdict));
    return GateVerdict::Block;
}

} // namespace pctl