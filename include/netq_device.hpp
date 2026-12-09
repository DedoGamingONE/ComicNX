#pragma once

// Device wiring for the async network queue (D1, card t_1f847469 — RC-1).
//
// netq (include/net_queue.hpp) is the pure queue mechanics; this module is
// the device edge: it injects the swurl-backed Executor (real I/O: site
// adapters + paced downloads + the lazy detail fetch) and connects
// netq::shutdown()'s abort flag to swurl's curl progress hook so exit cuts
// in-flight transfers short instead of waiting out the bounded timeouts.
//
// Threading: the Executor runs ONLY on the netq worker thread. The UI
// thread enqueues jobs and polls completions (MainApplication::pumpNet,
// once per Plutonium render frame — non-blocking).
#include "net_queue.hpp"

namespace netq_device {
    // Starts the queue with the device executor and wires the swurl abort
    // hook. Call once after SessionManager::initialize(), before any UI
    // loads a layout.
    void init();
    // The Executor: performs the real I/O for one job. Worker-thread only.
    netq::Result executor(const netq::Job& job);
}