#pragma once
#include <switch.h>

/*
 * Parental-controls gate for ComicNX (issue #10 / card C10).
 *
 * The original implementation (HookedBehemoth, 2019) showed the "Sorry, but you
 * are not permitted to view this content." screen whenever the pc service
 * reported restrictions enabled AND pctlauthShow(true) returned any error.
 * pctlauthShow() flattens several very different outcomes into one Result:
 *   - the auth applet (title 0100000000001001) failed to launch (CFW content
 *     overrides on its contents folder, unusual launch contexts, FW quirks),
 *   - the applet launched but exited abnormally (canceled, or the fatal error
 *     it throws when restrictions are enabled but no PIN is registered),
 *   - the applet completed and stored its own verdict (user failed the PIN).
 * Any of these used to produce the same false "not permitted" screen, which is
 * what issue #10 reported (fires even with parental controls off; the check was
 * never tested below FW 8.0.0).
 *
 * The rewritten gate is fail-open and stage-separated: it drives the same
 * LibraryAppletAuth challenge through the public libnx applet APIs so each
 * stage's outcome stays distinct, and it returns GateVerdict::Block only when
 * restrictions are provably enabled AND the applet completed normally AND the
 * applet's own stored verdict is an error. Every step is logged to stderr and
 * to sdmc:/switch/ComicNX/pctl_debug.log for on-device diagnosis.
 */
namespace pctl {
    enum class GateVerdict {
        Allow,   // open the main UI
        Block,   // show PCTLFailLayout (genuine failed PIN challenge)
    };

    // Runs the full parental-controls check and logs every decision step.
    // Never fails: any service/applet ambiguity resolves to Allow.
    GateVerdict runGate();
}