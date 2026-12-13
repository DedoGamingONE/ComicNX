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

#include <sstream>
#include <stdio.h> // E1 (t_3f580aa2): fprintf stderr diagnostics
#include <switch.h>

#include "SessionManager.hpp"
#include "WebResponse.hpp"
#include "StallGuard.hpp" // F1 (t_8ab9a1fa): pure guard-boundary constants + predicate

using namespace std;

namespace swurl {
    std::string SessionManager::proxyUrl = "";
    std::string SessionManager::proxyUsername = "";
    std::string SessionManager::proxyPassword = "";
    std::string SessionManager::userAgent = "";
    std::map<std::string, std::string> SessionManager::requestHeaders;

    std::function<void(WebRequest *, double)> SessionManager::onProgressChanged;
    std::function<void(WebRequest *)> SessionManager::onCompleted;
    std::function<void(WebRequest *, std::string)> SessionManager::onError;

    // D1 (t_1f847469, RC-1): bounded-transfer defaults. The old code set no
    // timeout at all (curl default = unlimited); these bound every transfer
    // so a stalled connection can never freeze the app for minutes.
    // E1 (t_3f580aa2): retuned to real Switch conditions. The D1 bounds
    // (10s connect / 90s total / 1KB/s@20s) were host-sane but device-
    // unsane: on hardware, every fetch died CURLE_OPERATION_TIMEDOUT
    // while v1.3.0's unbounded path completed the SAME requests in
    // minutes (slow sfdnsres lookups, lossy Wi-Fi, bursty CDN
    // throughput). The new budgets still bound every transfer - a dead
    // host fails within them and netq::shutdown() cuts in-flight work
    // short via shouldAbort - they just no longer kill slow-but-working
    // device transfers.
    long SessionManager::connectTimeoutSeconds = 30;
    long SessionManager::totalTimeoutSeconds = 300;
    // F1 (t_8ab9a1fa): low-speed boundary moved 256 -> 32 B/s (mechanism +
    // proof: swurl/include/Swurl/StallGuard.hpp, tests/net_queue_test.cpp).
    // At 256 the guard aborted slow-BUT-COMPLETING transfers: the device
    // profile that v1.3.0 completed unbounded in minutes runs the small
    // payloads here at tens of B/s average, under 256 for whole 60-s
    // windows. Sustained sub-32 B/s moving average for a full 60-s window
    // aborts, INCLUDING progressing transfers (threshold-triggered, no
    // progress exemption); the defined completing profile (6144 B / 180 s =
    // 34.1 B/s steady - a pinned test scenario derived from the device
    // observation, not directly measured) sits above the boundary and
    // survives. Genuine zero-progress stalls still abort at ~60 s. Window
    // unchanged; connect/total budgets kept.
    long SessionManager::lowSpeedLimitBytes = LOW_SPEED_LIMIT_BYTES;
    long SessionManager::lowSpeedSeconds = LOW_SPEED_WINDOW_SECONDS;
    std::function<bool()> SessionManager::shouldAbort;

    void SessionManager::initialize() {
        socketInitializeDefault();
        curl_global_init(CURL_GLOBAL_ALL);
    }

    void SessionManager::dealloc() {
        curl_global_cleanup();
        socketExit();
    }

    void SessionManager::makeRequest(WebRequest * request) {
        CURL * curl = curl_easy_init();
        if (!curl) {
            // F1 audit: record the failure on the response too - callers
            // classify transportOk from transportError.empty(), so without
            // this a curl-init failure was misclassified as HTTP_ERROR(0)
            // with no bracket at all. F1-rework (t_356250aa): the detail now
            // carries the explicit protected diagnostic token (StallGuard
            // hpp) - no getinfo timings are possible without a handle, and
            // the token says exactly that (t/n) plus CURLE_FAILED_INIT (#2,
            // the documented init-failure CURLcode in the shipped curl
            // 7.69.1 headers), so EVERY classified-failure path ends
            // token-bracketed.
            request->response.transportError =
                std::string("Unable to initialize CURL ") + swurl::initFailureProtectedToken();
            onError(request, request->response.transportError);
            return;
        }

        struct curl_slist * headers = _generateHeaders(request);
        if (headers != NULL) {
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        }

        if (userAgent.size() > 0) {
            curl_easy_setopt(curl, CURLOPT_USERAGENT, userAgent.c_str());
        }

        if (proxyUrl.size() > 0) {
            curl_easy_setopt(curl, CURLOPT_PROXY, proxyUrl.c_str());

            if (proxyUsername.size() > 0) {
                curl_easy_setopt(curl, CURLOPT_PROXYUSERNAME, proxyUsername.c_str());

                if (proxyPassword.size() > 0)
                    curl_easy_setopt(curl, CURLOPT_PROXYPASSWORD, proxyPassword.c_str());
            }
        }

        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, _getMethod(request).c_str());
        curl_easy_setopt(curl, CURLOPT_URL, request->url.c_str());
        // TODO: For this to work you have to pass CURL a CA bundle.
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        if (!request->sslVerifyHost) {
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        }
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, _writeHeader);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, (void *) request);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, _write);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *) request);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, _progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, (void *) request);
        // D1 (t_1f847469, RC-1): bounded transfer + thread safety. The old
        // code set NO timeout (curl default = unlimited), so a stalled
        // connection blocked the calling thread for minutes. NOSIGNAL keeps
        // curl safe on the netq worker thread (no per-request SIGALRM).
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connectTimeoutSeconds);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, totalTimeoutSeconds);
        if(lowSpeedLimitBytes > 0) {
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, lowSpeedLimitBytes);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, lowSpeedSeconds);
        }

        // G5 (t_41a1cfee): streaming file sink - open the output file BEFORE
        // the transfer so the write callback can append each chunk straight
        // to it (bounded chunk buffer only) instead of accumulating the body
        // in memory. An open failure is a transport-classified error like
        // any other (statusCode 0 + transportError), and the partial/
        // cleanup policy stays app-side (web::downloadPage).
        if (!request->outputFile.empty()) {
            request->sink = fopen(request->outputFile.c_str(), "wb");
            if (request->sink == NULL) {
                request->response.statusCode = 0;
                request->response.transportError =
                    std::string("Cannot open output file ") + request->outputFile;
                fprintf(stderr, "ERROR: swurl: cannot open output file %s\n",
                        request->outputFile.c_str());
                onError(request, request->response.transportError);
                curl_easy_cleanup(curl);
                curl_slist_free_all(headers);
                return;
            }
        }

        CURLcode res = curl_easy_perform(curl);
        // G5 rework (t_5641a061 gap 4): close the streaming sink before
        // classifying the outcome - the file keeps whatever bytes were
        // written; a transport failure leaves the partial file for the app
        // side to delete, success leaves a complete file for the app side
        // to rename onto its cache slot. The close is NOT cosmetic: a
        // buffered flush can fail (full disk, I/O error) even when curl
        // reported HTTP 200, and that failure must surface as a
        // transport-classified error here - otherwise web::downloadPage
        // would rename an incomplete .part onto its cache slot and accept
        // it as a complete page.
        bool sinkFlushFailed = false;
        if (request->sink != NULL) {
            if (fflush(request->sink) != 0 || ferror(request->sink) != 0)
                sinkFlushFailed = true;
            // fclose flushes the buffers too; its failure IS a flush failure
            if (fclose(request->sink) != 0)
                sinkFlushFailed = true;
            request->sink = NULL;
            if (sinkFlushFailed) {
                request->response.statusCode = 0; // "no response": incomplete page
                request->response.transportError =
                    std::string("Output file flush failed: ") + request->outputFile;
                fprintf(stderr, "ERROR: swurl: sink flush/close failed for %s\n",
                        request->outputFile.c_str());
            }
        }
        // E1 (t_3f580aa2): per-request transport diagnostics. curl keeps
        // the phase timings on the easy handle only until cleanup, so
        // collect them here for EVERY request and log one line (host +
        // curl code + DNS/TCP/TLS/TTFB/total). This is the device
        // diagnostic channel: it shows which phase is slow or stalled on
        // real hardware, and it works for successful requests too (the
        // v1.3.0 'minutes slow' reports need the same numbers).
        double tNamelookup = 0.0, tConnect = 0.0, tAppconnect = 0.0, tStarttransfer = 0.0, tTotal = 0.0;
        curl_easy_getinfo(curl, CURLINFO_NAMELOOKUP_TIME, &tNamelookup);
        curl_easy_getinfo(curl, CURLINFO_CONNECT_TIME, &tConnect);
        curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME, &tAppconnect);
        curl_easy_getinfo(curl, CURLINFO_STARTTRANSFER_TIME, &tStarttransfer);
        curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &tTotal);
        std::string host = _hostOf(request->url);
        if (res != CURLE_OK || sinkFlushFailed) {
            // D1 (RC-2): explicit transport failure - statusCode stays 0
            // ("no HTTP response") instead of being left uninitialized (the
            // old error path never assigned it: callers read garbage), and
            // the curl error text is preserved for the UI/log. E1 appends a
            // compact phase summary, F1 (t_8ab9a1fa): a SINGLE TOKEN (no
            // internal spaces - comma-separated, whole seconds) so the
            // header fit treats it atomically and textfit::fitLineWith-
            // Protected can provably guarantee it survives on-device:
            // [d<dns>,c<tcp>,t<tls>,f<first-byte>,T<total>,#<curl code>]
            // from transfer start, 0 = phase never ran. Worst realistic
            // bracket (full budgets, [d30,c30,t30,f300,T300,#28]) is 27
            // chars - inside the band by itself at real TTF metrics, so the
            // fit's survival branch is provably non-vacuous. The log line
            // below keeps the float-seconds form for full resolution.
            // t_5641a061 gap 4: a sink flush failure takes this branch too
            // (statusCode forced to 0 above; its transportError + ERROR log
            // were set at close time - no curl phase bracket applies).
            request->response.statusCode = 0;
            if (res != CURLE_OK) {
                request->response.transportError =
                    string(curl_easy_strerror(res)) +
                    " [d" + std::to_string((long)tNamelookup) +
                    ",c" + std::to_string((long)tConnect) +
                    ",t" + std::to_string((long)tAppconnect) +
                    ",f" + std::to_string((long)tStarttransfer) +
                    ",T" + std::to_string((long)tTotal) +
                    ",#" + std::to_string((int)res) + "]";
                fprintf(stderr, "WARN: swurl %s FAIL curl=%d (%s) dns=%.3fs tcp=%.3fs tls=%.3fs ttfb=%.3fs total=%.3fs\n",
                       host.c_str(), (int)res, curl_easy_strerror(res),
                       tNamelookup, tConnect, tAppconnect, tStarttransfer, tTotal);
            }
            onError(request, request->response.transportError);

            curl_easy_cleanup(curl);
            curl_slist_free_all(headers);
            return;
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &request->response.statusCode);
        fprintf(stderr, "INFO: swurl %s ok http=%ld dns=%.3fs tcp=%.3fs tls=%.3fs ttfb=%.3fs total=%.3fs\n",
               host.c_str(), request->response.statusCode,
               tNamelookup, tConnect, tAppconnect, tStarttransfer, tTotal);

        curl_easy_cleanup(curl);
        curl_slist_free_all(headers);

        _parseResponseHeader(request);
        onCompleted(request);
    }


    curl_slist * SessionManager::_generateHeaders(WebRequest * request) {
        struct curl_slist * result = NULL;

        // Add the global headers.
        map<string, string>::iterator glIt;
        for (glIt = requestHeaders.begin(); glIt != requestHeaders.end(); glIt++) {
            // Skip global headers that have been overwritten in the request.
            auto findReqIt = request->headers.find(glIt->first);
            if (findReqIt == request->headers.end()) {
                result = curl_slist_append(result, (glIt->first + ": " + glIt->second).c_str());
            }
        }

        // Add the request headers.
        map<string, string>::iterator reqIt;
        for (reqIt = request->headers.begin(); reqIt != request->headers.end(); reqIt++) {
            result = curl_slist_append(result, (reqIt->first + ": " + reqIt->second).c_str());
        }

        return result;
    }

    string SessionManager::_getMethod(WebRequest * request) {
        switch (request->method) {
            case GET:
                return "GET";

            case POST:
                return "POST";

            case PUT:
                return "PUT";

            case DELETE:
                return "DELETE";
        }

        return NULL;
    }

    // E1 (t_3f580aa2): host portion of a URL for the diagnostic log
    // lines - full URLs carry long query strings; the host is what
    // identifies the endpoint on a slow device network.
    string SessionManager::_hostOf(const string & url) {
        size_t start = url.find("://");
        start = (start == string::npos) ? 0 : start + 3;
        size_t end = url.find('/', start);
        if (end == string::npos) {
            end = url.size();
        }
        return url.substr(start, end - start);
    }

    size_t SessionManager::_writeHeader(const char * in, size_t size, size_t num, WebRequest * request) {
        const size_t totalBytes(size * num);
        request->response.rawResponseHeader.append(in, totalBytes);
        return totalBytes;
    }

    size_t SessionManager::_write(const char * in, size_t size, size_t num, WebRequest * request) {
        const size_t totalBytes(size * num);
        if (request->sink != NULL) {
            // G5 (t_41a1cfee): streaming sink path - append the chunk to the
            // open file and return; the body is NEVER accumulated in memory
            // (bounded chunk buffer only), which is what keeps full-gallery
            // downloads inside the Switch memory envelope. A short write
            // (full disk etc.) returns the short count, so curl aborts the
            // transfer with CURLE_WRITE_ERROR and the app side deletes the
            // partial file on any non-OK outcome.
            size_t wrote = fwrite(in, 1, totalBytes, request->sink);
            if (wrote != totalBytes) {
                fprintf(stderr, "ERROR: swurl: short write to %s (%d of %d bytes)\n",
                        request->outputFile.c_str(), (int)wrote, (int)totalBytes);
            }
            return wrote;
        }
        request->response.rawResponseBody.append(in, totalBytes);
        return totalBytes;
    }

    size_t SessionManager::_progress(WebRequest * request, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
        // D1 (RC-1): abort hook - netq::shutdown() sets shouldAbort so an
        // in-flight transfer is cut short on exit instead of waiting out the
        // bounded (but potentially long) transfer timeouts. Returning
        // non-zero aborts the transfer (CURLE_ABORTED_BY_FUNC).
        if (shouldAbort && shouldAbort()) {
            return 1;
        }
        auto progress = (double) dlnow / (double) dltotal;
        if (onProgressChanged) {
            onProgressChanged(request, progress);
        }

        return 0;
    }

    void SessionManager::_parseResponseHeader(WebRequest * request) {
        if (request->response.rawResponseHeader.size() != 0) {
            istringstream ss(request->response.rawResponseHeader);
            string header;
            while(getline(ss, header)) {
                if (header.size() == 0)
                    continue;
                
                auto colonPos = header.find(":");
                if (colonPos != string::npos) {
                    request->response.headers.insert(
                        pair<string, string>(
                            header.substr(0, colonPos),
                            header.substr(colonPos + 2, header.size() - (colonPos + 2))
                        )
                    );
                }
            }
        }
    }
}
