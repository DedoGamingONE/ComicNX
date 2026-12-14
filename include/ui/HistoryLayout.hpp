#pragma once

#include <pu/Plutonium>
#include "history.hpp"

#include <vector>

using namespace pu::ui::elm;
namespace ui {
    // G1 (t_0e256f48): the History view (spec section 1.3): read-history
    // entries newest-first (the store's ordering), title + site + row age;
    // A opens the gallery through the EXISTING detail open path with the
    // replay-field rebuild (history::comicFromEntry), so re-opening moves
    // the entry to the top (the store's dedupe) instead of duplicating it.
    // B goes back. Same shell family as MyDownloadsLayout (G5): text rows,
    // bounded title truncation, hint bar.
    class HistoryLayout : public pu::ui::Layout {
        public:
            HistoryLayout();
            PU_SMART_CTOR(HistoryLayout)
            void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
            // (re)build the list from the store (call on entry; keeps the
            // selection index across rebuilds)
            void loadItems();
            void applyTheme();
        private:
            void openSelected();
            Rectangle::Ref topBarRect;
            TextBlock::Ref topText;
            Menu::Ref menu;
            // menu row -> history item index (unusable stored records are
            // skipped, so the mapping is not always the identity)
            std::vector<std::size_t> rowMap;
    };
}