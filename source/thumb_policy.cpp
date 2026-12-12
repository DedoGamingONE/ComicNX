// G3 (t_50b5ae3b): pure listing-thumbnail policy implementation.
// See include/thumb_policy.hpp for the contract (docs/feature_design_v2.md
// section 2); host-tested by tests/thumb_policy_test.cpp. Pure std C++ plus
// the pure site_eh helpers (extFromUrl); no device dependencies.
#include "thumb_policy.hpp"
#include "site_eh.hpp"

namespace thumbpolicy {

std::string cacheSlotBase(int page, bool thumb) {
    if (page < 1) page = 1; // mirror web::getPath's 1-based contract defensively
    std::string base = std::to_string(page);
    if (thumb) base += "t";
    return base;
}

const char* siteCacheDirName(int site) {
    // keep in lockstep with the historical site::siteDir mapping (only
    // SITE_EHENTAI gets its own dir; everything else shares "nhentai")
    return site == (int)site::SITE_EHENTAI ? "ehentai" : "nhentai";
}

std::string comicCacheDir(const model::comic& comic) {
    return std::string("sdmc:/switch/ComicNX/comics/") +
           siteCacheDirName(comic.site) + "/" + comic.id + "/";
}

std::string listingThumbCachePath(const model::comic& comic, const std::string& thumbUrl) {
    return comicCacheDir(comic) + LISTING_THUMB_BASE + site::eh::extFromUrl(thumbUrl);
}

namespace {
// Mirrors site.cpp's parseGid: non-empty, all digits, value > 0. Kept pure
// here so the eligibility decision is host-testable without the device
// translation unit; the two must agree because eligibility decides whether
// the e-hentai page-1 chain is even attempted.
bool positiveIntegerId(const std::string& s) {
    if (s.empty()) return false;
    bool anyNonZero = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c < '0' || c > '9') return false;
        if (c != '0') anyNonZero = true;
    }
    return anyNonZero;
}
}

bool resolveListThumbEligibility(const model::comic& comic) {
    if (comic.site == (int)site::SITE_EHENTAI) {
        // the listing cover URL from the parse (zero requests), else the
        // page-1 chain (EhAdapter::thumbnailUrl's fallback: numeric gid + token)
        return !comic.thumb.empty() ||
               (positiveIntegerId(comic.id) && !comic.token.empty());
    }
    // nhentai (and every non-e-hentai value, matching the model default):
    // the v2 CDN path, else the legacy per-page thumbnail scheme
    if (!comic.thumbnailPath.empty()) return true;
    return !comic.mediaId.empty() &&
           comic.mediaFType.size() >= 3 &&
           comic.mediaFType[2] != (int)model::FType::UNSUPPORTED;
}

ListThumbDecision listThumbDecision(const model::comic& comic, bool cacheHit) {
    // eligibility is the master gate (a stale cache file for an ineligible
    // row would never be drawn); among eligible rows the cache wins
    if (!resolveListThumbEligibility(comic)) return ListThumbDecision::TEXT_ONLY;
    return cacheHit ? ListThumbDecision::SHOW_CACHED : ListThumbDecision::FETCH;
}

} // namespace thumbpolicy