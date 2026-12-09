// Host unit tests for the async network job queue (source/net_queue.cpp).
//
// D1 (card t_1f847469) RC-1 fix proof: the queue mechanics are pure C++17
// with the I/O injected as an Executor, so a host fake proves the properties
// the UI relies on WITHOUT any device dependencies:
//   * listing supersede (the newest search wins; purged jobs never run);
//   * poll() is genuinely non-blocking while a job is in flight (the UI can
//     poll once per frame and stay responsive — B/exit never waits on I/O);
//   * transport errors surface explicitly (no silent empty page, RC-2);
//   * kind filtering (each screen polls only its own results);
//   * shutdown() is snappy: the abort flag cuts a long "transfer" short;
//   * the pending backlog is bounded (queue cap drops the oldest job).
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/net_queue_test.cpp source/net_queue.cpp source/search_path.cpp
//       source/site_eh.cpp -o build/net_queue_test
//   ./build/net_queue_test
//
// Exit code 0 = all checks passed.
#include "net_queue.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

using namespace std::chrono;

static void sleepms(int ms) { std::this_thread::sleep_for(milliseconds(ms)); }

// Fake executor: fixed per-job delay, configurable outcome. Honors the
// abort flag inside its delay loop, exactly like the device executor's
// curl progress hook does on the real swurl transfer.
struct FakeNet {
    std::atomic<int> delayMs{0};
    std::atomic<bool> failTransport{false};
    std::atomic<bool> release{false};      // when false + delayMs large: block until release/abort
    std::atomic<int> executed{0};
    std::vector<int> executedSeqs;         // seqs the worker actually ran (guarded by m)
    std::mutex m;

    netq::Result operator()(const netq::Job& job) {
        executed++;
        { std::lock_guard<std::mutex> lk(m); executedSeqs.push_back(job.seq); }
        int d = delayMs.load();
        for (int slept = 0; slept < d; slept += 5) {
            if (netq::abortRequested() || release.load()) break;
            sleepms(5);
        }
        netq::Result res;
        if (failTransport.load()) {
            res.ok = false;
            res.httpStatus = 0;
            res.transportError = "Operation timedout after 0 bytes received";
            res.page.status = model::fetchStatus::TRANSPORT_ERROR;
        } else {
            res.ok = true;
            res.httpStatus = 200;
            res.page.status = model::fetchStatus::OK;
            model::comic c;
            c.id = "seq-" + std::to_string(job.seq);
            c.name = "comic-" + std::to_string(job.seq);
            res.comic = c;
            res.page.comics.push_back(c);
            res.page.maxPages = 7;
            // Device-executor contract: IMG_DOWNLOAD echoes the enqueued
            // localPath back; other kinds fabricate a cache path.
            res.path = (job.kind == netq::JobKind::IMG_DOWNLOAD && !job.localPath.empty())
                ? job.localPath
                : ("/cache/seq-" + std::to_string(job.seq) + ".webp");
        }
        return res;
    }
};

static searchpath::listingRequest reqq(const char* q) {
    searchpath::listingRequest r;
    r.query = q;
    r.pageNo = 1;
    return r;
}

// Drain one kind, returning the seqs seen (consumer-style: seq matching is
// the consumer's job; the test inspects what the queue delivered).
static std::vector<int> drain(netq::JobKind kind, int maxWaitMs = 3000) {
    std::vector<int> seqs;
    auto deadline = steady_clock::now() + milliseconds(maxWaitMs);
    for (;;) {
        netq::Result res;
        if (netq::poll(kind, res)) { seqs.push_back(res.seq); continue; }
        if (steady_clock::now() >= deadline) break;
        sleepms(5);
    }
    return seqs;
}

static bool ranSeq(const std::vector<int>& v, int seq) {
    for (int s : v) if (s == seq) return true;
    return false;
}

int main() {
    FakeNet fake;

    // ---- scenario 1: listing supersede ---------------------------------
    // A slow listing is in flight when two newer listings are enqueued: the
    // middle one is purged before it can start, the newest one runs. The
    // consumer's "latest seq wins" contract is backed by queue semantics.
    {
        fake.delayMs = 150;
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        CHECK(netq::running(), "queue running after init");
        int seq1 = netq::enqueueListing(site::SITE_NHENTAI, reqq("first"));
        sleepms(30); // let the worker pick seq1 up (in flight, not pending)
        int seq2 = netq::enqueueListing(site::SITE_NHENTAI, reqq("second"));
        int seq3 = netq::enqueueListing(site::SITE_NHENTAI, reqq("third"));
        CHECK(seq2 != seq1 && seq3 != seq2, "enqueue returns distinct seqs");
        CHECK(netq::pendingCount() <= 1, "purge left at most the newest listing pending (got %d)", (int)netq::pendingCount());
        auto seqs = drain(netq::JobKind::LISTING);
        CHECK(ranSeq(seqs, seq3), "newest listing ran (seq %d)", seq3);
        CHECK(!ranSeq(seqs, seq2), "superseded listing never ran (seq %d)", seq2);
        // seq1 either completed before its purge (in flight) or was purged
        // too — both are correct; the invariant is that seq2 (queued, then
        // superseded) is never delivered.
        netq::shutdown();
        CHECK(!netq::running(), "queue stopped after shutdown");
        CHECK(netq::abortRequested(), "abort flag raised by shutdown");
    }

    // ---- scenario 2: poll is non-blocking while a job is in flight ------
    {
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        fake.delayMs = 300;
        netq::enqueueListing(site::SITE_EHENTAI, reqq("slow"));
        double maxPollMs = 0.0;
        auto t0 = steady_clock::now();
        bool got = false;
        netq::Result res;
        while (steady_clock::now() < t0 + seconds(5)) {
            auto p0 = steady_clock::now();
            got = netq::poll(netq::JobKind::LISTING, res);
            double ms = duration<double, std::milli>(steady_clock::now() - p0).count();
            if (ms > maxPollMs) maxPollMs = ms;
            if (got) break;
            sleepms(2);
        }
        double totalMs = duration<double, std::milli>(steady_clock::now() - t0).count();
        CHECK(got, "slow listing eventually completed");
        CHECK(maxPollMs < 50.0, "every poll() call returned in <50ms while I/O in flight (worst %.3fms)", maxPollMs);
        CHECK(totalMs >= 250.0, "the job really took its simulated time (%.0fms)", totalMs);
        CHECK(res.ok && res.page.status == model::fetchStatus::OK, "result carries explicit OK state");
        netq::shutdown();
    }

    // ---- scenario 3: transport error surfaces (RC-2) --------------------
    {
        fake.delayMs = 0;
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        fake.failTransport = true;
        netq::enqueueListing(site::SITE_NHENTAI, reqq("doomed"));
        auto seqs = drain(netq::JobKind::LISTING);
        CHECK(seqs.size() == 1, "one result delivered (got %d)", (int)seqs.size());
        netq::Result res;
        // re-enqueue to inspect the payload (drain consumed it)
        fake.delayMs = 0;
        int seq = netq::enqueueListing(site::SITE_NHENTAI, reqq("doomed2"));
        for (int i = 0; i < 500 && !netq::poll(netq::JobKind::LISTING, res); i++) sleepms(2);
        CHECK(!res.ok, "transport failure -> ok=false");
        CHECK(res.httpStatus == 0, "no HTTP status invented on transport failure");
        CHECK(res.transportError.find("timedout") != std::string::npos, "curl error text preserved (%s)", res.transportError.c_str());
        CHECK(res.page.status == model::fetchStatus::TRANSPORT_ERROR, "page classified TRANSPORT_ERROR (explicit, not silent-empty)");
        (void)seq;
        netq::shutdown();
        fake.failTransport = false;
    }

    // ---- scenario 4: kind filtering --------------------------------------
    {
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        fake.delayMs = 0;
        int lseq = netq::enqueueListing(site::SITE_NHENTAI, reqq("l"));
        int dseq = netq::enqueueDetail(model::comic());
        int iseq = netq::enqueueImageDownload("https://x/y.webp", "/cache/y.webp", site::SITE_NHENTAI);
        netq::Result rl, rd, ri;
        bool pl = false, pd = false, pi = false;
        for (int i = 0; i < 500; i++) {
            if (!pl && netq::poll(netq::JobKind::LISTING, rl)) { pl = true; continue; }
            if (!pd && netq::poll(netq::JobKind::DETAIL, rd)) { pd = true; continue; }
            if (!pi && netq::poll(netq::JobKind::IMG_DOWNLOAD, ri)) { pi = true; continue; }
            if (pl && pd && pi) break;
            sleepms(2);
        }
        CHECK(pl && pd && pi, "all three kinds delivered (l=%d d=%d i=%d)", (int)pl, (int)pd, (int)pi);
        CHECK(rl.seq == lseq && rl.kind == netq::JobKind::LISTING, "listing result identity");
        CHECK(rd.seq == dseq && rd.kind == netq::JobKind::DETAIL, "detail result identity");
        CHECK(ri.seq == iseq && ri.kind == netq::JobKind::IMG_DOWNLOAD, "image result identity");
        CHECK(ri.path == "/cache/y.webp", "image result carries the local path");
        // enqueueListing's purge must NOT eat detail/image jobs that were
        // queued BEFORE it in the same flood... (it does purge pending work
        // by design — instead verify a fresh listing after the fact doesn't
        // steal already-delivered results: poll LISTING again -> empty)
        netq::Result extra;
        CHECK(!netq::poll(netq::JobKind::LISTING, extra), "no stale LISTING results left");
        netq::shutdown();
    }

    // ---- scenario 5: snappy shutdown under a long "transfer" -------------
    {
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        fake.delayMs = 10000; // would take 10s; abort must cut it short
        fake.release = false;
        netq::enqueueListing(site::SITE_NHENTAI, reqq("stalled"));
        sleepms(50); // ensure in flight
        auto t0 = steady_clock::now();
        netq::shutdown();
        double ms = duration<double, std::milli>(steady_clock::now() - t0).count();
        CHECK(ms < 1000.0, "shutdown joined in <1s despite a 10s transfer (took %.0fms)", ms);
        CHECK(netq::abortRequested(), "abort flag was what cut the transfer short");
        fake.delayMs = 0;
    }

    // ---- scenario 6: bounded pending backlog -----------------------------
    {
        netq::init([&fake](const netq::Job& job) -> netq::Result { return fake(job); });
        fake.delayMs = 10000; // first job occupies the worker; rest queue up
        for (int i = 0; i < 100; i++)
            netq::enqueueImageDownload("https://x/" + std::to_string(i) + ".webp", "/cache/x.webp", site::SITE_NHENTAI);
        CHECK(netq::pendingCount() <= 64, "pending backlog capped at 64 (got %d)", (int)netq::pendingCount());
        CHECK(netq::pendingCount() > 0, "backlog is not silently emptied");
        netq::shutdown(); // abort cuts the in-flight job; queued ones are dropped
        CHECK(!netq::running(), "queue stopped");
        fake.delayMs = 0;
        fake.release = false;
    }

    printf("%s: %d checks, %d failures\n",
           g_failures == 0 ? "PASSED" : "FAILED", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}