#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main() {
    std::ifstream input("source/ui/MyDownloadsLayout.cpp");
    if(!input) {
        std::cerr << "FAIL: cannot read MyDownloadsLayout.cpp\n";
        return EXIT_FAILURE;
    }
    const std::string source((std::istreambuf_iterator<char>(input)), {});
    const auto function = [&](const std::string &signature, const std::string &next) {
        const auto start = source.find(signature);
        if(start == std::string::npos) return std::string();
        const auto end = source.find(next, start + signature.size());
        return source.substr(start, end == std::string::npos ? end : end - start);
    };
    int failures = 0;
    const auto expect = [&](bool ok, const char *message) {
        if(!ok) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
    };
    const std::string update = function("void MyDownloadsLayout::updateProgress()", "void MyDownloadsLayout::loadItems()");
    const std::string load = function("void MyDownloadsLayout::loadItems()", "void MyDownloadsLayout::onInput(");
    const std::string inputHandler = function("void MyDownloadsLayout::onInput(", "void MyDownloadsLayout::openSelected()");
    expect(!update.empty() && update.find("while(dlmgr::pollProgress(event))") != std::string::npos,
        "render update drains all available progress events");
    expect(update.find("event.id.empty() || event.imagesTotal <= 0") != std::string::npos &&
           update.find("std::pair<std::string, std::string> key(event.site, event.id)") != std::string::npos &&
           update.find("this->progress[key] = event") != std::string::npos,
        "updates normalize galleries by (site,id) and reject non-gallery events");
    expect(update.find("if(changed) this->loadItems()") != std::string::npos,
        "rows rebuild asynchronously only after a progress event arrives");
    expect(load.find("live->second.imagesDone") != std::string::npos &&
           load.find("live->second.imagesTotal") != std::string::npos &&
           load.find("live->second.queuePosition") != std::string::npos &&
           load.find("queue #") != std::string::npos,
        "download rows render per-gallery image counts and queue position");
    expect(!inputHandler.empty() && inputHandler.find("updateProgress") == std::string::npos &&
           update.find("onInput") == std::string::npos,
        "progress processing is separate from the input callback and cannot block input handling");
    if(failures) return EXIT_FAILURE;
    std::cout << "PASS: live downloads view update contracts\n";
    return EXIT_SUCCESS;
}
