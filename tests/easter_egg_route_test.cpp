#include "easter_egg_triggers.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main() {
    int warnings = 0;
    int routes = 0;
    std::vector<std::string> order;
    auto gate = [&]() { ++warnings; order.push_back("warning"); return true; };
    auto route = [&]() { ++routes; order.push_back("route"); };
    if(!easteregg::routeExactPhotoSearch("ANAL+MILF+TRIBADISM", gate, route) ||
       warnings != 1 || routes != 1 || order != std::vector<std::string>{"warning", "route"}) return EXIT_FAILURE;
    warnings = routes = 0;
    auto reject = [&]() { ++warnings; return false; };
    if(!easteregg::routeExactPhotoSearch("anal milf tribadism", reject, route) ||
       warnings != 1 || routes != 0) return EXIT_FAILURE;
    if(easteregg::routeExactPhotoSearch("tag:anal milf tribadism", gate, route) ||
       warnings != 1 || routes != 0) return EXIT_FAILURE;
    std::puts("exact-match warning route: PASS");
    return EXIT_SUCCESS;
}
