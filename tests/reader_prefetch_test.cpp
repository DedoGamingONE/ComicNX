#include <cstdio>
#include <vector>

#include "reader_prefetch.hpp"

static int checks = 0;
static int failures = 0;

#define CHECK(condition, ...) do { \
    ++checks; \
    if (!(condition)) { \
        ++failures; \
        std::printf("FAIL (%s:%d): ", __FILE__, __LINE__); \
        std::printf(__VA_ARGS__); \
        std::printf("\n"); \
    } \
} while (0)

int main() {
    const auto noneCached = [](int) { return false; };
    const std::vector<int> start = readerprefetch::pagesAhead(1, 100, noneCached);
    CHECK(readerprefetch::LOOKAHEAD_PAGES == 5, "fixed look-ahead is five pages");
    CHECK(start == std::vector<int>({2, 3, 4, 5, 6}),
          "page 1 starts a bounded pages 2-6 window");

    const std::vector<int> nearEnd = readerprefetch::pagesAhead(98, 100, noneCached);
    CHECK(nearEnd == std::vector<int>({99, 100}), "window stops at the known gallery end");

    const auto someCached = [](int page) { return page == 2 || page == 4; };
    const std::vector<int> cacheMisses = readerprefetch::pagesAhead(1, 100, someCached);
    CHECK(cacheMisses == std::vector<int>({3, 5, 6}),
          "cached pages inside the window are not scheduled again");

    const std::vector<int> longGallery = readerprefetch::pagesAhead(500, 100000, noneCached);
    CHECK(longGallery.size() == 5 && longGallery.front() == 501 && longGallery.back() == 505,
          "a very long gallery still produces only five forward pages");

    CHECK(readerprefetch::pagesAhead(0, 100, noneCached).empty(), "page zero has no prefetch window");
    CHECK(readerprefetch::pagesAhead(100, 100, noneCached).empty(), "last page has no forward window");
    CHECK(readerprefetch::pagesAhead(2, 0, noneCached).empty(), "unknown gallery length is not speculated");

    std::printf("%s: %d checks, %d failures\n",
                failures == 0 ? "PASSED" : "FAILED", checks, failures);
    return failures == 0 ? 0 : 1;
}
