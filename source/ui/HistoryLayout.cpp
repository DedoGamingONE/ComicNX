// G1 (t_0e256f48): the History view - see HistoryLayout.hpp. Pure UI glue
// over the history store's device half: no network I/O here; rows are the
// store's items parsed on demand, and the open action routes through the
// existing detail open path with the replay fields.
#include "HistoryLayout.hpp"
#include "MainApplication.hpp"
#include "HintBar.hpp"
#include "DetailLayout.hpp"
#include "model.hpp"

#include <time.h>

extern model::theme theme;

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;
    extern model::comic comic;

    // Bounded title truncation: menu rows are single-line and history
    // titles are unbounded user data (the E2 lesson - never let unbounded
    // text run past the surface); cut at a word boundary + ellipsis.
    static std::string fitTitle(const std::string &title, size_t maxChars) {
        if(title.size() <= maxChars) return title;
        std::string cut = title.substr(0, maxChars - 1);
        size_t sp = cut.rfind(' ');
        if(sp != std::string::npos && sp > maxChars / 2) cut = cut.substr(0, sp);
        return cut + "...";
    }

    HistoryLayout::HistoryLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Match the 1280x720 renderer surface (see MainLayout.cpp)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.surfacePanel);
        this->topText = TextBlock::New(600, 30, "History");
        this->topText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->topText->SetColor(theme.textPrimary);
        this->topText->SetHorizontalAlign(HorizontalAlign::Center);
        // 12 rows of 44px (528px) fit the 120..676 band above the hint bar
        // (same geometry family as DetailLayout's tag menu / G5's view)
        this->menu = Menu::New(40, 120, 1200, theme.fillRow, theme.fillRowSelected, 44, 12);
        this->menu->SetFocusRingColor(theme.focusRing);
        this->menu->SetScrollbarColor(theme.textSecondary);
        this->Add(this->topBarRect);
        this->Add(this->topText);
        this->Add(this->menu);
        AddHintBar(*this, designui::HintSurface::Library);
    }

    void HistoryLayout::applyTheme() {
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

    void HistoryLayout::loadItems() {
        this->rowMap.clear();
        int keep = (int)this->menu->GetSelectedIndex();
        this->menu->ClearItems();
        std::size_t total = history::size();
        if(total == 0) {
            this->topText->SetText("History (empty)");
            MenuItem::Ref item = MenuItem::New("no history yet - open a gallery");
            item->SetColor(theme.textPrimary);
            this->menu->AddItem(item);
            this->menu->SetSelectedIndex(0);
            return;
        }
        this->topText->SetText("History (" + std::to_string(total) + ")");
        long long now = (long long)time(0);
        for(std::size_t i = 0; i < total; i++) {
            history::entry e;
            // unusable stored records are skipped, never crash the view
            if(!history::entryAt(i, e)) continue;
            std::string row = fitTitle(e.title, 40)
                + " (" + e.site + ", " + history::formatAge(e.ts, now) + ")";
            MenuItem::Ref mi = MenuItem::New(row);
            mi->SetColor(theme.textPrimary);
            mi->AddOnKey(std::bind(&HistoryLayout::openSelected, this));
            this->menu->AddItem(mi);
            this->rowMap.push_back(i);
        }
        // keep the user's position across rebuilds (clamped)
        if(keep >= 0 && keep < (int)this->rowMap.size())
            this->menu->SetSelectedIndex(keep);
        else
            this->menu->SetSelectedIndex(0);
    }

    void HistoryLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        // A is handled per-item (AddOnKey -> openSelected), like the tag
        // menu; B is layout-level here.
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->mainLayout);
        }
    }

    void HistoryLayout::openSelected() {
        int idx = (int)this->menu->GetSelectedIndex();
        if(idx < 0 || idx >= (int)this->rowMap.size())
            return; // the empty-state row is not openable
        history::entry e;
        if(!history::entryAt(this->rowMap[idx], e))
            return;
        // replay-field reopen (spec section 1.3): rebuild the comic the
        // existing open path expects (no listing state); pages/timestamp
        // stay 0 - the detail path enriches nhentai, the token chain
        // resolves e-hentai
        model::comic c;
        if(!history::comicFromEntry(e, c))
            return;
        comic = c; // the global the detail/reader layouts read
        PRINTF("INFO: opening history item %s %s\n", e.site.c_str(), e.id.c_str());
        mainApp->LoadLayout(mainApp->detailLayout);
        // showComicDetail records the open (the commit point): the re-open
        // moves this entry to the top of the history instead of duplicating
        mainApp->detailLayout->showComicDetail();
    }
}