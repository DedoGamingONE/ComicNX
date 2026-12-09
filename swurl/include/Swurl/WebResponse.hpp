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

#pragma once

#include <string>
#include <map>

namespace swurl {
    class WebResponse {
        public:
            std::map<std::string, std::string> headers;
            std::string rawResponseHeader;
            std::string rawResponseBody;
            // D1 (t_1f847469, RC-2): DEFINITELY initialized now - 0 means "no
            // HTTP response was received" (a curl-level transport failure).
            // Before this fix the field was left UNINITIALIZED on the error
            // path and callers read garbage as an HTTP status (UB + silent
            // empty pages).
            long statusCode = 0;
            // D1 (RC-2): curl-level failure text (e.g. "Operation timedout
            // after 0 bytes received"); empty when the transport succeeded.
            std::string transportError;
    };
}
