#include "download_progress.hpp"
#include "v21_ui.hpp"

#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

int main() {
    dlmgr::ProgressMailbox mailbox;
    dlmgr::ProgressEvent event;
    event.site = "nhentai";
    event.id = "123";
    event.title = "Gallery";
    event.imagesDone = 4;
    event.imagesTotal = 12;
    event.queuePosition = 2;
    if(!mailbox.publish(event)) return 1;

    // Exercise the render/status consumer path: consume the event, retain its
    // gallery identity and render the same text used by MainLayout's status row.
    dlmgr::ProgressEvent received;
    if(!mailbox.poll(received) || received.site != "nhentai" ||
       received.id != "123" || received.title != "Gallery" ||
       received.imagesDone != 4 || received.imagesTotal != 12 ||
       received.queuePosition != 2) return 2;
    std::map<std::pair<std::string, std::string>, dlmgr::ProgressEvent> galleries;
    galleries[{received.site, received.id}] = received;
    dlmgr::ProgressEvent second = received;
    second.site = "ehentai";
    second.id = "456";
    second.imagesDone = 2;
    second.imagesTotal = 5;
    second.queuePosition = 1;
    if(!mailbox.publish(second)) return 3;
    if(!mailbox.poll(received)) return 4;
    galleries[{received.site, received.id}] = received;
    if(galleries.size() != 2 || galleries.at({"nhentai", "123"}).imagesDone != 4 ||
       galleries.at({"nhentai", "123"}).imagesTotal != 12 ||
       galleries.at({"nhentai", "123"}).queuePosition != 2 ||
       galleries.at({"ehentai", "456"}).imagesDone != 2 ||
       galleries.at({"ehentai", "456"}).imagesTotal != 5 ||
       galleries.at({"ehentai", "456"}).queuePosition != 1) return 5;
    if(designui::galleryProgressText(4, 12, 2) != "gallery 4/12 (#2)") return 6;
    // Single-file snapshots are consumed but intentionally produce no status text.
    if(designui::galleryProgressText(1, 1, 1) != "") return 7;

    for(std::size_t i = 0; i < dlmgr::ProgressMailbox::Capacity - 1; ++i)
        if(!mailbox.publish(event)) return 8;
    if(mailbox.publish(event)) return 9;

    dlmgr::ProgressMailbox concurrentMailbox;
    std::atomic<bool> workerFinished(false);
    std::atomic<unsigned> inputTicks(0);
    std::thread worker([&]() {
        for(int i = 0; i < 100000; ++i) {
            event.imagesDone = i % 12;
            event.queuePosition = (i % 3) + 1;
            concurrentMailbox.publish(event);
        }
        workerFinished.store(true, std::memory_order_release);
    });
    bool snapshotsValid = true;
    while(!workerFinished.load(std::memory_order_acquire)) {
        dlmgr::ProgressEvent update;
        if(concurrentMailbox.poll(update) &&
           (update.imagesDone < 0 || update.imagesDone >= update.imagesTotal ||
            update.queuePosition < 1)) snapshotsValid = false;
        inputTicks.fetch_add(1, std::memory_order_relaxed);
    }
    worker.join();
    if(!snapshotsValid || inputTicks.load(std::memory_order_relaxed) == 0) return 10;
    std::puts("download_progress_test: event accounting, gallery identity, queue position, status silence, mailbox passed");
    return 0;
}
