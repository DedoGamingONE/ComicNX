/*
 * Swurl
 * Copyright (c) 2019 Nichole Mattera
 * 
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above 
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * F1 (t_8ab9a1fa): the low-speed guard boundary, as a pure host-testable
 * single source of truth. Plain C++17 std only - compiled into libSwurl on
 * device AND included by tests/net_queue_test.cpp on the host.
 *
 * Semantics (verified against the curl project; devkitPro ships curl
 * 7.69.1): libcurl aborts a transfer when the momentary transfer speed -
 * a moving average over the last ~5 s (curl >= 7.53; the pre-7.53 rule was
 * even stricter, an average since transfer start) - stays BELOW
 * CURLOPT_LOW_SPEED_LIMIT for CURLOPT_LOW_SPEED_TIME seconds straight.
 * A second above the limit resets the run.
 *
 * Why the boundary moved from 256 B/s to 32 B/s (window 60 s unchanged):
 * the device-completing profile (v1.3.0, unbounded) needed MINUTES for the
 * small payloads here (few-KB lo-fi HTML / JSON) - i.e. an AVERAGE in the
 * tens of B/s. Any such steady-but-slow transfer sits under 256 B/s for
 * whole 60-second windows, so the old limit did not just signal stalls -
 * it aborted transfers that were going to complete. The boundary moved to
 * 32 B/s so the completing profile sits ABOVE it: 6144 B over 180 s =
 * 34.1 B/s steady - a DEFINED test scenario (pinned in
 * tests/net_queue_test.cpp), derived from the device observation "few-KB
 * payload completes in a couple of minutes" (tens of B/s average), NOT a
 * directly measured on-device rate. Sustained sub-32 B/s moving average
 * for a full 60 s window aborts - INCLUDING progressing transfers; the
 * threshold triggers on the speedometer alone, with no progress exemption.
 * Genuine zero-progress stalls still abort at ~60 s. Connect (30 s) and
 * total (300 s) budgets are untouched: they bound dead hosts, not
 * slow-but-progressing transfers.
 */

#pragma once

#include <string>

namespace swurl {
    constexpr long LOW_SPEED_LIMIT_BYTES = 32;    // -> CURLOPT_LOW_SPEED_LIMIT
    constexpr long LOW_SPEED_WINDOW_SECONDS = 60; // -> CURLOPT_LOW_SPEED_TIME

    /*
     * F1-rework (t_356250aa, review finding 3): the curl_easy_init failure
     * has no easy handle, so curl_easy_getinfo timings are physically
     * impossible - but the contract says EVERY classified-failure detail
     * carries a protected diagnostic token. This is that token: an explicit,
     * space-less (atomic for the header fit) marker that timings are
     * unavailable because the handle could not be created. curl_easy_init()
     * returns NULL (no CURLcode of its own); '#2' is CURLE_FAILED_INIT -
     * the documented CURLcode for initialization failure in the shipped
     * curl 7.69.1 headers (curl/curl.h, "Failed initialization" per
     * curl_easy_strerror). Tests mirror the exact composed detail
     * ("Unable to initialize CURL [t/n,#2]") and prove it survives the fit.
     */
    inline std::string initFailureProtectedToken() {
        return "[t/n,#2]"; // t/n = timings unavailable, no handle
    }

    // The shipped decision (curl's rule, evaluated on its speedometer):
    // abort when the momentary (5 s moving-average) transfer speed is
    // strictly below the limit AND that run has reached the window.
    inline bool lowSpeedAbort(double movingAvgBytesPerSec, double secondsBelowLimit) {
        return (movingAvgBytesPerSec < static_cast<double>(LOW_SPEED_LIMIT_BYTES)) &&
               (secondsBelowLimit >= static_cast<double>(LOW_SPEED_WINDOW_SECONDS));
    }
} // namespace swurl
