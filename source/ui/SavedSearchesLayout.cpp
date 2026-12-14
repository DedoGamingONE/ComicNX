// G2 (t_cc2c8dc8): the Saved searches view - see SavedSearchesLayout.hpp.
// Pure UI glue over the saved-search store's device half: no network I/O
// here; rows are the store's items parsed on demand, and the open action
// routes through the EXISTING search path (the pure stateFromEntry rebuild
// + MainLayout::openSearchState, which reloads the listing on the entry's
// site). Same shell family as HistoryLayout (G1).
#include "SavedSearchesLayout.hpp"
#include "MainApplication.hpp"
#include "HintBar.hpp"
#include "history.hpp"
#include "model.hpp"
#include "site.hpp"

#include <time.h>

extern model::theme theme;

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;

    // Bounded query truncation: menu rows are single-line and stored
    // queries are unbounded user data (the E2 lesson - never let unbounded
    // text run past the surface); cut at a word boundary + ellipsis.
    static std::string fitQuery(const std::string &query, size_t maxChars) {
        if(query.size() <= maxChars) return query;
        std::string cut = query.substr(0, maxChars - 1);
        size_t sp = cut.rfind(' ');
        if(sp != std::string::npos && sp > maxChars / 2) cut = cut.substr(0, sp);
        return cut + "...";
    }

    SavedSearchesLayout::SavedSearchesLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Match the 1280x720 renderer surface (see MainLayout.cpp)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.surfacePanel);
        this->topText = TextBlock::New(600, 30, "Saved searches");
        this->topText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->topText->SetColor(theme.textPrimary);
        this->topText->SetHorizontalAlign(HorizontalAlign::Center);
        // 12 rows of 44px (528px) fit the 120..676 band above the hint bar
        // (same geometry family as HistoryLayout / DetailLayout's tag menu)
        this->menu = Menu::New(40, 120, 1200, theme.fillRow, theme.fillRowSelected, 44, 12);
        this->menu->SetFocusRingColor(theme.focusRing);
        this->menu->SetScrollbarColor(theme.textSecondary);
        this->Add(this->topBarRect);
        this->Add(this->topText);
        this->Add(this->menu);
        AddHintBar(*this, designui::HintSurface::Library);
    }

    void SavedSearchesLayout::applyTheme() {
        this->SetBackgroundColor(theme.surfaceBg);
        this->topBarRect->SetColor(theme.surfacePanel);
        this->topText->SetColor(theme.textPrimary);
        this->menu->SetItemsColor(theme.fillRow);
        this->menu->SetItemsFocusColor(theme.fillRowSelected);
        this->menu->SetFocusRingColor(theme.focusRing);
        this->menu->SetScrollbarColor(theme.textSecondary);
        for(auto &item : this->menu->GetItems()) item->SetColor(theme.textPrimary);
        this->menu->ForceReloadItems();
    }

    void SavedSearchesLayout::loadItems() {
        this->rowMap.clear();
        int keep = (int)this->menu->GetSelectedIndex();
        this->menu->ClearItems();
        std::size_t total = searches::size();
        if(total == 0) {
            this->topText->SetText("Saved searches (empty)");
            MenuItem::Ref item = MenuItem::New("no saved searches yet - save one from the options dialog");
            item->SetColor(theme.textPrimary);
            this->menu->AddItem(item);
            this->menu->SetSelectedIndex(0);
            return;
        }
        this->topText->SetText("Saved searches (" + std::to_string(total) + ")");
        long long now = (long long)time(0);
        for(std::size_t i = 0; i < total; i++) {
            searches::entry e;
            // unusable stored records are skipped, never crash the view
            if(!searches::entryAt(i, e)) continue;
            std::string row = fitQuery(searches::displayQuery(e.query), 40)
                + " (" + e.site + ", " + e.mode + ", " + history::formatAge(e.ts, now) + ")";
            MenuItem::Ref mi = MenuItem::New(row);
            mi->SetColor(theme.textPrimary);
            mi->AddOnKey(std::bind(&SavedSearchesLayout::openSelected, this));
            this->menu->AddItem(mi);
            this->rowMap.push_back(i);
        }
        // keep the user's position across rebuilds (clamped)
        if(keep >= 0 && keep < (int)this->rowMap.size())
            this->menu->SetSelectedIndex(keep);
        else
            this->menu->SetSelectedIndex(0);
    }

    void SavedSearchesLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        // A is handled per-item (AddOnKey -> openSelected), like the tag
        // menu and the History view; B is layout-level here.
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->mainLayout);
        }
    }

    void SavedSearchesLayout::openSelected() {
        int idx = (int)this->menu->GetSelectedIndex();
        if(idx < 0 || idx >= (int)this->rowMap.size())
            return; // the empty-state row is not openable
        searches::entry e;
        if(!searches::entryAt(this->rowMap[idx], e))
            return;
        // open through the EXISTING search path (spec section 1.3): the
        // pure rebuild fills mode/searchString/searchTag exactly as the
        // interactive path does, so the listing request round-trips
        searches::searchState st;
        if(!searches::stateFromEntry(e, st))
            return;
        // the saved search runs on its OWN site (the record stores it):
        // an unknown site name (hand-edited file) keeps the active site
        site::SiteId siteId;
        if(history::siteIdFromName(e.site, siteId))
            site::setActive(siteId);
        PRINTF("INFO: opening saved search %s %s (%s)\n", e.site.c_str(), e.mode.c_str(),
               searches::displayQuery(e.query).c_str());
        mainApp->LoadLayout(mainApp->mainLayout);
        // the existing search path: fills the state, resets to page 1 and
        // reloads the listing on the netq worker
        mainApp->mainLayout->openSearchState(st);
    }
}