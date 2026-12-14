#pragma once

#include <pu/Plutonium>
#include "searches.hpp"

#include <vector>

using namespace pu::ui::elm;
namespace ui {
    // G2 (t_cc2c8dc8): the Saved searches view (spec section 1.3): saved
    // searches newest-first (the store's ordering), the query in its
    // display form ('+' back to spaces) + site + mode + row age; A opens
    // the search through the EXISTING search path (searches::stateFromEntry
    // fills MainLayout's mode/searchString/searchTag exactly as the
    // interactive path does, the entry's site becomes active, and
    // MainLayout::openSearchState reloads the listing), B goes back. Same
    // shell family as HistoryLayout (G1): text rows, bounded truncation,
    // hint bar.
    class SavedSearchesLayout : public pu::ui::Layout {
        public:
            SavedSearchesLayout();
            PU_SMART_CTOR(SavedSearchesLayout)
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
            // menu row -> saved-search item index (unusable stored records
            // are skipped, so the mapping is not always the identity)
            std::vector<std::size_t> rowMap;
    };
}