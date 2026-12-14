#include "image_decode.hpp"
#include "image_worker_pool.hpp"
#include <SDL2/SDL_image.h>
#include <switch.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <memory>

namespace imageworker {
namespace {
    std::mutex resultsMutex;
    std::deque<Decoded> results;
    std::unique_ptr<BoundedWorkerPool> pool;
    bool pinned = false;
    bool pinWorker() {
        // Preferred core 0, allowed mask 0b0111: no decode work can execute
        // on core 3. Leave Horizon/Plutonium thread priorities untouched.
        pinned = R_SUCCEEDED(svcSetThreadCoreMask(CUR_THREAD_HANDLE, 0, 0x7));
        return pinned;
    }
}
void init() {
    if(!pool) pool.reset(new BoundedWorkerPool(1, 2, pinWorker));
}
void shutdown() { pool.reset(); }
bool request(const std::string &path, int token) {
    if(!pool) return false;
    return pool->submit([path, token]() {
        SDL_Surface *surface = IMG_Load(path.c_str()); // CPU decode only
        std::lock_guard<std::mutex> lock(resultsMutex);
        if(results.size() >= 2) {
            if(surface) SDL_FreeSurface(surface);
            return;
        }
        results.push_back(Decoded{token, surface});
    });
}
bool poll(Decoded &out) {
    std::lock_guard<std::mutex> lock(resultsMutex);
    if(results.empty()) return false;
    out = results.front();
    results.pop_front();
    return true;
}
bool affinityEstablished() { return pinned; }
}
