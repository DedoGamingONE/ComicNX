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
    readerprefetch::Session session;
    const auto noneCached = [](int) { return false; };

    session.begin();
    CHECK(!session.ready(), "a new reader session is not armed before its first page loads");
    CHECK(session.pagesAhead(1, 100, noneCached).empty(),
          "no prefetch is planned while the initial page is loading");

    session.markFirstPageLoaded();
    CHECK(session.ready(), "a successful first page load enables prefetch");
    CHECK(session.pagesAhead(1, 100, noneCached) == std::vector<int>({2, 3, 4, 5, 6}),
          "first-page completion starts the five-page window");
    CHECK(session.pagesAhead(3, 100, noneCached) == std::vector<int>({4, 5, 6, 7, 8}),
          "page turns retarget the window from the new current page");

    session.begin();
    CHECK(!session.ready() && session.pagesAhead(1, 100, noneCached).empty(),
          "opening another gallery waits for that gallery's first successful page");

    std::printf("%s: %d checks, %d failures\n",
                failures == 0 ? "PASSED" : "FAILED", checks, failures);
    return failures == 0 ? 0 : 1;
}
