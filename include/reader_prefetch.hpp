#pragma once

#include <vector>

namespace readerprefetch {

// Five pages is the low end of the requested 5-10 range. The queue retains at
// most five small page descriptors, and its single worker keeps only one
// response body live; page images are cached on disk, not held as textures.
// This bounds speculative work on a memory-constrained device.
constexpr int LOOKAHEAD_PAGES = 5;

// Plan only uncached pages in the fixed forward window. Unknown gallery
// lengths do not provide a safe end boundary, so they are not speculated.
template <typename IsCached>
std::vector<int> pagesAhead(int currentPage, int totalPages, IsCached isCached) {
    std::vector<int> pages;
    if (currentPage < 1 || totalPages <= currentPage)
        return pages;

    for (int offset = 1; offset <= LOOKAHEAD_PAGES; ++offset) {
        const long long candidate = static_cast<long long>(currentPage) + offset;
        if (candidate > totalPages)
            break;
        const int page = static_cast<int>(candidate);
        if (!isCached(page))
            pages.push_back(page);
    }
    return pages;
}

// UI-owned lifecycle state. A session is armed only after its first
// successful page result; subsequent turns can retarget the same bounded
// planner. begin() is called for each newly opened gallery.
class Session {
public:
    void begin() { ready_ = false; }
    void markFirstPageLoaded() { ready_ = true; }
    bool ready() const { return ready_; }

    template <typename IsCached>
    std::vector<int> pagesAhead(int currentPage, int totalPages, IsCached isCached) const {
        if (!ready_)
            return {};
        return readerprefetch::pagesAhead(currentPage, totalPages, isCached);
    }

private:
    bool ready_ = false;
};

} // namespace readerprefetch
