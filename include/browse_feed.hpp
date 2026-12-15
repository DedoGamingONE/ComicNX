#pragma once

namespace browsefeed {
struct Request {
    int page = 1;
    int seq = 0;
    bool append = false;
};

class Gate {
public:
    Request begin(int page, int seq) {
        outstanding = {page, seq, page > 1};
        active = true;
        return outstanding;
    }
    bool accepts(int page, int seq) const {
        return active && outstanding.page == page && outstanding.seq == seq;
    }
    void finish() { active = false; }
    bool busy() const { return active; }
private:
    Request outstanding;
    bool active = false;
};

inline int selectionAfterAppend(int priorIndex, int priorCount) {
    return priorCount > 0 ? priorIndex : 0;
}

enum class AppendResult { APPEND_OK, APPEND_FAILED, RETRY_REQUESTED };

// Shared production routing state for append completion and user intent.
// MainLayout calls these methods directly; host tests exercise the same unit.
class Interaction {
public:
    // Entry used by RichMenu's production selection callback. A true result
    // means exactly one append dispatch should occur for this selection.
    bool nearEnd(int selectedIndex, int loadedCount, int page, int maxPage, bool requestBusy) {
        if(requestBusy || page >= maxPage || selectedIndex < 0 || loadedCount <= 0 ||
           selectedIndex < loadedCount - 5 || appendDispatched) return false;
        appendDispatched = true;
        return true;
    }
    void resetAppendDispatch() { appendDispatched = false; }
    AppendResult completeAppend(bool ok) {
        retryAvailable = !ok;
        return ok ? AppendResult::APPEND_OK : AppendResult::APPEND_FAILED;
    }
    bool retry() {
        if(!retryAvailable || retryInFlight) return false;
        retryAvailable = false;
        retryInFlight = true;
        return true;
    }
    void beginAppend() { retryInFlight = true; }
    void finishAppend() { retryInFlight = false; appendDispatched = false; }
    bool canRetry() const { return retryAvailable && !retryInFlight; }

    // A card tap changes selection only. Opening is a separate explicit action.
    int select(int tappedIndex, int count) {
        if(tappedIndex >= 0 && tappedIndex < count) selectedIndex = tappedIndex;
        return selectedIndex;
    }
    // Returns true only when the tapped card was already selected, making
    // that second activation an explicit open rather than auto-opening.
    bool tapCard(int tappedIndex, int count) {
        if(tappedIndex < 0 || tappedIndex >= count) return false;
        if(selectedIndex == tappedIndex) return true;
        selectedIndex = tappedIndex;
        return false;
    }
    bool explicitOpen() const { return selectedIndex >= 0; }
    int selected() const { return selectedIndex; }
private:
    bool appendDispatched = false;
    bool retryAvailable = false;
    bool retryInFlight = false;
    int selectedIndex = -1;
};
}
