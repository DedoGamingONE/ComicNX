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
#include <switch.h>

#include "SessionManager.hpp"
#include "WebResponse.hpp"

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
    long SessionManager::connectTimeoutSeconds = 10;
    long SessionManager::totalTimeoutSeconds = 90;
    long SessionManager::lowSpeedLimitBytes = 1024;
    long SessionManager::lowSpeedSeconds = 20;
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
            onError(request, "Unable to initialize CURL.");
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

        CURLcode res = curl_easy_perform(curl);
        if (res != CURLE_OK) {
            // D1 (RC-2): explicit transport failure - statusCode stays 0
            // ("no HTTP response") instead of being left uninitialized (the
            // old error path never assigned it: callers read garbage), and
            // the curl error text is preserved for the UI/log.
            request->response.statusCode = 0;
            request->response.transportError = string(curl_easy_strerror(res));
            onError(request, request->response.transportError);

            curl_easy_cleanup(curl);
            curl_slist_free_all(headers);
            return;
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &request->response.statusCode);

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

    size_t SessionManager::_writeHeader(const char * in, size_t size, size_t num, WebRequest * request) {
        const size_t totalBytes(size * num);
        request->response.rawResponseHeader.append(in, totalBytes);
        return totalBytes;
    }

    size_t SessionManager::_write(const char * in, size_t size, size_t num, WebRequest * request) {
        const size_t totalBytes(size * num);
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
