#include "browse_feed.hpp"
#include <cassert>

int main() {
    browsefeed::Gate gate;
    auto first = gate.begin(1, 10);
    assert(!first.append && gate.accepts(1, 10));
    gate.finish();

    auto next = gate.begin(2, 11);
    assert(next.append && gate.busy());
    assert(!gate.accepts(1, 11));
    assert(!gate.accepts(2, 10));
    assert(gate.accepts(2, 11));
    assert(browsefeed::selectionAfterAppend(7, 12) == 7);
    assert(browsefeed::selectionAfterAppend(0, 0) == 0);
    gate.finish();
    assert(!gate.busy());

    // A reset starts a new first-page request; older completions cannot win.
    gate.begin(1, 12);
    assert(gate.accepts(1, 12));
    assert(!gate.accepts(2, 11));

    browsefeed::Interaction interaction;
    assert(interaction.nearEnd(6, 10, 1, 3, false));
    assert(!interaction.nearEnd(7, 10, 1, 3, false)); // one dispatch per page
    assert(!interaction.nearEnd(9, 10, 1, 3, true));
    interaction.beginAppend();
    assert(interaction.completeAppend(false) == browsefeed::AppendResult::APPEND_FAILED);
    interaction.finishAppend();
    assert(interaction.canRetry());
    assert(interaction.retry());
    assert(!interaction.canRetry());
    assert(!interaction.retry()); // one retry request only
    interaction.beginAppend();
    interaction.completeAppend(false);
    interaction.finishAppend();
    assert(interaction.canRetry()); // failed retry offers retry again
    assert(interaction.selected() == -1);
    assert(!interaction.tapCard(2, 4)); // tap selects without opening
    assert(interaction.selected() == 2);
    assert(interaction.tapCard(2, 4)); // second explicit activation opens

    browsefeed::Interaction intent;
    assert(!intent.explicitOpen());
    assert(intent.select(2, 3) == 2);
    assert(intent.explicitOpen()); // open is only possible after selection
    assert(intent.select(9, 3) == 2); // invalid tap preserves current selection
    assert(intent.selected() == 2);
    browsefeed::Interaction tap;
    assert(!tap.tapCard(1, 3));
    assert(tap.selected() == 1);
    assert(tap.tapCard(1, 3));
    assert(!tap.tapCard(2, 3));
    assert(tap.selected() == 2);
    return 0;
}
