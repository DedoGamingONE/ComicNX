// E-Hentai lo-fi HTML parsing — see include/site_eh.hpp.
//
// Pure std C++ only (no libnx/swurl/rapidjson), so this module compiles and
// runs on a host for unit tests against captured probe HTML.
//
// Live-verified HTML contract (probed 2026-12-08, anonymous, see C8-design
// card t_82f50250 comment #5 and this branch's commit message):
//
//  search row (x25 per page, inside <div id="ig">):
//    <div><div><a href="https://e-hentai.org/lofi/s/{showtok}/{gid}-1">
//      <img src="https://ehgt.org/w/.../*.webp" alt="Cover Image" /></a></div>
//      <div><h2><a href="https://e-hentai.org/lofi/g/{gid}/{token}/">{title}</a></h2>
//      <p>{YYYY-MM-DD HH:MM} &nbsp; &nbsp; {category} &nbsp; &nbsp;  {N}p &nbsp; &nbsp; {uploader}</p>
//      <table class="tl"><tr><td>{namespace}:</td><td>{value, value, ...}</td></tr>...</table></div></div>
//
//  gallery grid (/lofi/g/{gid}/{token}/[k], 20 links per grid page, clamps at end):
//    <a href="https://e-hentai.org/lofi/s/{pageToken}/{gid}-{N}"><div title="Page N" ...>
//
//  show page (/lofi/s/{pageToken}/{gid}-{N}):
//    <img id="sm" src="{signed short-TTL url}" ... />   (error body: "Invalid page.")
#include "site_eh.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>

namespace site {
namespace eh {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && isspace((unsigned char)s[b])) b++;
    while (e > b && isspace((unsigned char)s[e - 1])) e--;
    return s.substr(b, e - b);
}

// minimal entity decoding for titles / tag values (lo-fi escapes these)
std::string decodeEntities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ) {
        if (s[i] != '&') { out += s[i++]; continue; }
        size_t semi = s.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 12) { out += s[i++]; continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        size_t next = semi + 1;
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos" || ent == "#39" || ent == "#039") out += '\'';
        else if (ent == "nbsp") out += ' ';
        else if (!ent.empty() && ent[0] == '#') {
            // numeric character reference (decimal or hex) -> UTF-8
            const char* numStart = ent.c_str() + 1;
            int base = 10;
            if (*numStart == 'x' || *numStart == 'X') { base = 16; numStart++; }
            long code = strtol(numStart, nullptr, base);
            if (code > 0 && code < 0x110000) {
                if (code < 0x80) out += (char)code;
                else if (code < 0x800) {
                    out += (char)(0xC0 | (code >> 6));
                    out += (char)(0x80 | (code & 0x3F));
                } else if (code < 0x10000) {
                    out += (char)(0xE0 | (code >> 12));
                    out += (char)(0x80 | ((code >> 6) & 0x3F));
                    out += (char)(0x80 | (code & 0x3F));
                } else {
                    out += (char)(0xF0 | (code >> 18));
                    out += (char)(0x80 | ((code >> 12) & 0x3F));
                    out += (char)(0x80 | ((code >> 6) & 0x3F));
                    out += (char)(0x80 | (code & 0x3F));
                }
            } else {
                out += s[i++];
                continue;
            }
        } else {
            out += s[i++];
            continue;
        }
        i = next;
    }
    return out;
}

// percent-encode a lo-fi f_search value. Keeps the '+' separators MainLayout
// already produces (form-decodes to space) and the RFC 3986 unreserved set.
std::string encodeQuery(const std::string& q) {
    static const char HEX[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(q.size() * 3);
    for (size_t i = 0; i < q.size(); i++) {
        unsigned char c = (unsigned char)q[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+' || c == '~') out += (char)c;
        else { out += '%'; out += HEX[c >> 4]; out += HEX[c & 0x0F]; }
    }
    return out;
}

// days since 1970-01-01 for a civil date (Howard Hinnant's algorithm;
// note the -719468 shift from the proleptic-Gregorian year-0 epoch)
static long long daysFromCivil(long long y, int m, int d) {
    y -= (m <= 2);
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;                                        // [0, 399]
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;      // [0, 365]
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;                // [0, 146096]
    return era * 146097 + doe - 719468;
}

uint64_t parsePostedDate(const std::string& s) {
    // lo-fi posted dates look like "2026-12-08 21:15" (UTC)
    int y = 0, mo = 0, d = 0, hh = 0, mi = 0;
    if (sscanf(s.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &hh, &mi) != 5) return 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || hh > 23 || mi > 59) return 0;
    return (uint64_t)(daysFromCivil(y, mo, d) * 86400LL + (long long)hh * 3600LL + (long long)mi * 60LL);
}

std::string extFromUrl(const std::string& url) {
    std::string u = url;
    size_t q = u.find('?');
    if (q != std::string::npos) u = u.substr(0, q);
    size_t slash = u.find_last_of('/');
    std::string last = (slash == std::string::npos) ? u : u.substr(slash + 1);
    size_t dot = last.find_last_of('.');
    if (dot != std::string::npos && dot + 1 < last.size()) {
        std::string ext = last.substr(dot);
        for (size_t i = 0; i < ext.size(); i++) ext[i] = (char)tolower((unsigned char)ext[i]);
        if (ext == ".jpg" || ext == ".jpeg") return ".jpg";
        if (ext == ".png" || ext == ".gif" || ext == ".webp") return ext;
    }
    return ".webp"; // lo-fi full pages are webp by default
}

bool hasNextPage(const std::string& html) {
    // key off the footer "Next Page >" anchor, NOT bare "next=" — the <head>
    // canonical link also carries a next= parameter with different semantics
    return html.find("Next Page") != std::string::npos;
}

bool nextPageCursor(const std::string& html, std::string& cursorOut) {
    // the cursor lives in the href of the anchor whose text is "Next Page >":
    //   <a href="https://e-hentai.org/lofi/?f_search=X&amp;next={cursor}">Next Page &gt;</a>
    // (the & inside the href is entity-escaped, so the value runs up to '"' or '&')
    size_t npPos = html.find("Next Page");
    if (npPos == std::string::npos) return false;
    // explicit scan of the 500 chars preceding the anchor text (the href with
    // the cursor sits just before it); keep the LAST "next=" in the window so
    // a hypothetical earlier parameter can't win
    size_t windowStart = (npPos > 500) ? npPos - 500 : 0;
    size_t found = std::string::npos;
    for (size_t scan = windowStart; ; ) {
        scan = html.find("next=", scan);
        if (scan == std::string::npos || scan >= npPos) break;
        found = scan;
        scan += 5;
    }
    if (found == std::string::npos) return false;
    size_t pos = found + 5;
    size_t end = html.find('&', pos);
    size_t quote = html.find('"', pos);
    if (quote != std::string::npos && (end == std::string::npos || quote < end)) end = quote;
    if (end == std::string::npos) end = html.size();
    cursorOut = html.substr(pos, end - pos);
    return !cursorOut.empty();
}

static bool allDigits(const std::string& s) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); i++)
        if (!isdigit((unsigned char)s[i])) return false;
    return true;
}

// stable, positive id for EH tags (EH has no server-side tag ids like nhentai);
// FNV-1a over "namespace:name" so DetailLayout's tag-equality checks stay sane
static int tagIdHash(const std::string& s) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < s.size(); i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return (int)(h & 0x7FFFFFFFu);
}

static model::CLang languageFor(const std::string& tagName) {
    if (tagName == "japanese") return model::CLang::JP;
    if (tagName == "chinese") return model::CLang::CN;
    if (tagName == "english") return model::CLang::UK;
    return model::CLang::UNKNOWN;
}

static std::vector<std::string> splitTrim(const std::string& s, char sep) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        size_t next = s.find(sep, start);
        if (next == std::string::npos) { parts.push_back(trim(s.substr(start))); break; }
        parts.push_back(trim(s.substr(start, next - start)));
        start = next + 1;
    }
    // drop empties produced by "&nbsp; &nbsp;" runs
    for (size_t i = parts.size(); i-- > 0; )
        if (parts[i].empty()) parts.erase(parts.begin() + i);
    return parts;
}

int parseSearchPage(const std::string& html, std::vector<model::comic>& out) {
    const std::string ROW = "<div><div><a href=\"";
    size_t pos = 0;
    int rows = 0;
    while ((pos = html.find(ROW, pos)) != std::string::npos) {
        size_t segStart = pos + ROW.size();
        size_t segEnd = html.find(ROW, segStart);
        std::string seg = html.substr(segStart, segEnd == std::string::npos ? segEnd : segEnd - segStart);
        pos = segStart;

        model::comic c;

        // cover image -> thumbnail URL (ehgt.org, directly usable)
        size_t imgPos = seg.find("<img src=\"");
        if (imgPos == std::string::npos) continue;
        size_t imgStart = imgPos + 10;
        size_t imgEnd = seg.find('"', imgStart);
        if (imgEnd == std::string::npos) continue;
        c.thumb = seg.substr(imgStart, imgEnd - imgStart);
        if (c.thumb.find("http") != 0) continue;

        // gallery link -> gid + token
        size_t gPos = seg.find("/lofi/g/");
        if (gPos == std::string::npos) continue;
        size_t p = gPos + 8; // skip "/lofi/g/"
        size_t s1 = seg.find('/', p);
        if (s1 == std::string::npos) continue;
        std::string gidStr = seg.substr(p, s1 - p);
        size_t s2 = seg.find('/', s1 + 1);
        if (s2 == std::string::npos) continue;
        std::string tokenStr = seg.substr(s1 + 1, s2 - s1 - 1);
        if (!allDigits(gidStr) || tokenStr.empty()) continue;
        c.id = gidStr;
        c.token = tokenStr;

        // title: text between the gallery link's `">` and `</a>`
        size_t titleStart = seg.find("\">", s2);
        if (titleStart == std::string::npos) continue;
        titleStart += 2;
        size_t titleEnd = seg.find("</a>", titleStart);
        if (titleEnd == std::string::npos) continue;
        c.name = decodeEntities(trim(seg.substr(titleStart, titleEnd - titleStart)));
        if (c.name.empty()) continue;

        // info line: "<p>{date} &nbsp; &nbsp; {category} &nbsp; &nbsp;  {N}p &nbsp; &nbsp; {uploader}</p>"
        size_t pStart = seg.find("<p>");
        size_t pEnd = seg.find("</p>");
        if (pStart != std::string::npos && pEnd != std::string::npos && pEnd > pStart) {
            std::vector<std::string> parts = splitTrim(seg.substr(pStart + 3, pEnd - pStart - 3), ';');
            // splitTrim on ';' keeps whole segments; the fields are &nbsp;-separated,
            // so re-split each segment on "&nbsp;" below
            std::vector<std::string> fields;
            for (size_t i = 0; i < parts.size(); i++) {
                std::vector<std::string> sub = splitTrim(parts[i], '&');
                for (size_t k = 0; k < sub.size(); k++) {
                    std::string f = sub[k];
                    if (f.rfind("nbsp", 0) == 0) continue; // leftover from &nbsp; splits
                    if (!f.empty() && (f[0] == ';' || f.find("nbsp") != std::string::npos)) {
                        // strip leading ';' glue and any embedded nbsp remnants
                        size_t sc = f.find(';');
                        if (sc != std::string::npos) f = f.substr(sc + 1);
                    }
                    f = trim(f);
                    if (!f.empty()) fields.push_back(f);
                }
            }
            // fields is now e.g. [date, category, "40p", uploader]
            if (!fields.empty()) c.timestamp = parsePostedDate(fields[0]);
            for (size_t i = 0; i < fields.size(); i++) {
                const std::string& f = fields[i];
                if (f.size() > 1 && f.back() == 'p' && allDigits(f.substr(0, f.size() - 1))) {
                    c.pages = atoi(f.substr(0, f.size() - 1).c_str());
                    break;
                }
            }
        }

        // tag table: <table class="tl"><tr><td>{ns}:</td><td>{v, v, ...}</td></tr>...</table>
        size_t tStart = seg.find("<table");
        size_t tEnd = seg.find("</table>");
        if (tStart != std::string::npos && tEnd != std::string::npos && tEnd > tStart) {
            std::string tbl = seg.substr(tStart, tEnd - tStart);
            size_t rPos = 0;
            while ((rPos = tbl.find("<tr>", rPos)) != std::string::npos) {
                size_t rEnd = tbl.find("</tr>", rPos);
                if (rEnd == std::string::npos) break;
                std::string rowHtml = tbl.substr(rPos, rEnd - rPos);
                rPos = rEnd;
                size_t td1 = rowHtml.find("<td>");
                size_t td1e = (td1 == std::string::npos) ? std::string::npos : rowHtml.find("</td>", td1);
                size_t td2 = (td1e == std::string::npos) ? std::string::npos : rowHtml.find("<td>", td1e);
                size_t td2e = (td2 == std::string::npos) ? std::string::npos : rowHtml.find("</td>", td2);
                if (td1 == std::string::npos || td1e == std::string::npos ||
                    td2 == std::string::npos || td2e == std::string::npos) continue;
                std::string nsCell = rowHtml.substr(td1 + 4, td1e - td1 - 4);
                std::string valCell = rowHtml.substr(td2 + 4, td2e - td2 - 4);
                size_t colon = nsCell.find(':');
                if (colon == std::string::npos) continue;
                std::string ns = trim(nsCell.substr(0, colon));
                if (ns.empty()) continue;
                std::vector<std::string> vals = splitTrim(valCell, ',');
                for (size_t v = 0; v < vals.size(); v++) {
                    model::tag t;
                    t.name = decodeEntities(vals[v]);
                    t.type = ns;
                    t.id = tagIdHash(ns + ":" + t.name);
                    t.count = 0;
                    if (ns == "language") {
                        model::CLang lang = languageFor(t.name);
                        if (lang != model::CLang::UNKNOWN) c.language = lang;
                    }
                    c.tags.push_back(t);
                }
            }
        }

        out.push_back(c);
        rows++;
    }
    return rows;
}

void parseGalleryPageTokens(const std::string& html, long long gid,
                            std::vector<std::string>& tokensOut, int* maxPageSeenOut) {
    const std::string MARK = "lofi/s/";
    std::vector<std::pair<int, std::string>> pairs; // (page, token)
    size_t pos = 0;
    while ((pos = html.find(MARK, pos)) != std::string::npos) {
        pos += MARK.size();
        size_t slash = html.find('/', pos);
        if (slash == std::string::npos) break;
        std::string tok = html.substr(pos, slash - pos);
        size_t dash = html.find('-', slash);
        if (dash == std::string::npos) { pos = slash; continue; }
        std::string gidPart = html.substr(slash + 1, dash - slash - 1);
        size_t numStart = dash + 1;
        size_t numEnd = numStart;
        while (numEnd < html.size() && isdigit((unsigned char)html[numEnd])) numEnd++;
        if (numEnd == numStart) { pos = slash; continue; }
        int pageNo = atoi(html.substr(numStart, numEnd - numStart).c_str());
        pos = numEnd;
        // validate token charset + gallery id, dedupe by page (first wins)
        if (tok.empty() || pageNo <= 0) continue;
        bool okTok = !gidPart.empty();
        for (size_t i = 0; i < tok.size() && okTok; i++) {
            char ch = tok[i];
            okTok = isdigit((unsigned char)ch) || (ch >= 'a' && ch <= 'f');
        }
        if (!okTok) continue;
        if (gidPart != std::to_string(gid)) continue;
        bool dup = false;
        for (size_t i = 0; i < pairs.size(); i++)
            if (pairs[i].first == pageNo) { dup = true; break; }
        if (dup) continue;
        pairs.push_back(std::make_pair(pageNo, tok));
    }
    std::sort(pairs.begin(), pairs.end(),
              [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) {
                  return a.first < b.first;
              });
    int maxSeen = 0;
    for (size_t i = 0; i < pairs.size(); i++) {
        tokensOut.push_back(pairs[i].second);
        if (pairs[i].first > maxSeen) maxSeen = pairs[i].first;
    }
    if (maxPageSeenOut) *maxPageSeenOut = maxSeen;
}

bool parseShowPageImage(const std::string& html, std::string& urlOut) {
    size_t idPos = html.find("id=\"sm\"");
    char openQ = '"';
    if (idPos == std::string::npos) {
        idPos = html.find("id='sm'");
        openQ = '\'';
    }
    if (idPos == std::string::npos) return false;
    std::string srcAttr = openQ == '"' ? "src=\"" : "src='";
    size_t srcPos = html.find(srcAttr, idPos);
    if (srcPos == std::string::npos || srcPos - idPos > 300) return false; // same tag only
    size_t start = srcPos + srcAttr.size();
    size_t end = html.find(openQ, start);
    if (end == std::string::npos) return false;
    urlOut = html.substr(start, end - start);
    return urlOut.find("http") == 0;
}

// ---- C8-fix (t_c1af1465): pure pacing + cache-lookup helpers -------------
// (declarations + rationale in include/site_eh.hpp; unit-tested on the host
// by tests/site_eh_test.cpp — this module is the host-compilable one)

long long throttleSleepMicroseconds(double elapsedSeconds,
                                    double minIntervalSeconds) {
    if (minIntervalSeconds <= 0.0) return 0;          // adapter unthrottled
    if (elapsedSeconds >= minIntervalSeconds) return 0; // interval already elapsed
    // exact replica of the original HttpAdapterBase::throttle() formula:
    // truncating cast + 1000us slack, so on-device sleep behavior is unchanged
    return (long long)((minIntervalSeconds - elapsedSeconds) * 1000000.0) + 1000;
}

const std::vector<std::string>& cacheExtensions() {
    // deterministic probe order; must stay a subset of the image formats the
    // app can render (model::FType: JPG/PNG/GIF/WEBP) plus the .jpeg alias
    static const std::vector<std::string> EXT = {".jpg", ".jpeg", ".png", ".gif", ".webp"};
    return EXT;
}

std::vector<std::string> cacheCandidates(const std::string& dir,
                                         const std::string& base) {
    std::string d = dir;
    if (!d.empty() && d[d.size() - 1] != '/') d += '/';
    std::vector<std::string> out;
    const std::vector<std::string>& exts = cacheExtensions();
    out.reserve(exts.size());
    for (size_t i = 0; i < exts.size(); i++)
        out.push_back(d + base + exts[i]);
    return out;
}
}}