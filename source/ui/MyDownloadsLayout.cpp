// G5 (t_41a1cfee): the My Downloads offline view - see MyDownloadsLayout.hpp.
// Pure UI glue over the device-half manager (dlmgr): no network I/O here;
// done/total are local cache probes, and the open action routes through the
// existing detail open path with the manifest replay fields.
#include "MyDownloadsLayout.hpp"
#include "MainApplication.hpp"
#include "ui/theme.hpp"
#include "HintBar.hpp"
#include "DetailLayout.hpp"
#include "model.hpp"

extern model::theme theme;

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;
    extern model::comic comic;

    // Bounded title truncation: menu rows are single-line and manifest
    // titles are unbounded user data (the E2 lesson - never let unbounded
    // text run past the surface); cut at a word boundary + ellipsis.
    static std::string fitTitle(const std::string &title, size_t maxChars) {
        if(title.size() <= maxChars) return title;
        std::string cut = title.substr(0, maxChars - 1);
        size_t sp = cut.rfind(' ');
        if(sp != std::string::npos && sp > maxChars / 2) cut = cut.substr(0, sp);
        return cut + "...";
    }

    MyDownloadsLayout::MyDownloadsLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Match the 1280x720 renderer surface (see MainLayout.cpp)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.surfacePanel);
        this->topText = TextBlock::New(600, 30, "My Downloads");
        this->topText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->topText->SetColor(theme.textPrimary);
        this->topText->SetHorizontalAlign(HorizontalAlign::Center);
        // 12 rows of 44px (528px) fit the 120..676 band above the hint bar
        // (same geometry family as DetailLayout's tag menu)
        this->menu = Menu::New(40, 120, 1200, theme.fillRow, theme.fillRowSelected, 44, 12);
        this->menu->SetFocusRingColor(theme.focusRing);
        this->menu->SetScrollbarColor(theme.textSecondary);
        this->Add(this->topBarRect);
        this->Add(this->topText);
        this->Add(this->menu);
        AddHintBar(*this, designui::HintSurface::Downloads);
    }

    void MyDownloadsLayout::applyTheme() {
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

    void MyDownloadsLayout::updateProgress() {
        dlmgr::ProgressEvent event;
        bool changed = false;
        while(dlmgr::pollProgress(event)) {
            // The producer can emit single-file updates too; this view's
            // progress contract is gallery-only and requires an identity.
            if(event.id.empty() || event.imagesTotal <= 0) continue;
            const std::pair<std::string, std::string> key(event.site, event.id);
            this->progress[key] = event;
            changed = true;
        }
        // Rebuild only when the bounded mailbox delivered an update. This
        // keeps idle frames and input handling cheap while making visible
        // rows reflect the newest snapshot on the next render pump.
        if(changed) this->loadItems();
    }

    void MyDownloadsLayout::loadItems() {
        const std::vector<downloads::Item> &items = dlmgr::items();
        int keep = (int)this->menu->GetSelectedIndex();
        this->menu->ClearItems();
        if(items.empty()) {
            this->topText->SetText("My Downloads (empty)");
            MenuItem::Ref item = MenuItem::New("no downloads yet - press Y on a comic");
            item->SetColor(theme.textPrimary);
            this->menu->AddItem(item);
            this->menu->SetSelectedIndex(0);
            return;
        }
        this->topText->SetText("My Downloads (" + std::to_string(items.size()) + ")");
        for(const downloads::Item &item : items) {
            int done = dlmgr::donePages(item);
            // total: the known count, else the session-learned lower bound
            // ("+" marker: learned high-water mark, not proven final -
            // rework card t_5641a061 gap 1), else unknown
            std::string total;
            if(item.pages > 0) {
                total = std::to_string(item.pages);
            } else {
                int lb = dlmgr::lowerBound(item.site, item.id);
                total = lb > 0 ? (std::to_string(lb) + "+") : std::string("?");
            }
            std::string row = fitTitle(item.title, 48)
                + " (" + item.site + " " + std::to_string(done) + "/" + total + ")"
                + (item.state == "paused" ? " [paused]" : " [active]");
            const auto live = this->progress.find(std::make_pair(item.site, item.id));
            if(live != this->progress.end()) {
                row += "  " + std::to_string(live->second.imagesDone) + "/"
                    + std::to_string(live->second.imagesTotal) + " images";
                if(live->second.queuePosition > 0)
                    row += "  queue #" + std::to_string(live->second.queuePosition);
            }
            if(!item.note.empty()) {
                std::string note = item.note;
                if(note.size() > 40) note = note.substr(0, 40) + "...";
                row += "  - " + note;
            }
            MenuItem::Ref mi = MenuItem::New(row);
            mi->SetColor(theme.textPrimary);
            mi->AddOnKey(std::bind(&MyDownloadsLayout::openSelected, this));
            this->menu->AddItem(mi);
        }
        // keep the user's position across rebuilds (clamped)
        if(keep >= 0 && keep < (int)items.size())
            this->menu->SetSelectedIndex(keep);
        else
            this->menu->SetSelectedIndex(0);
    }

    void MyDownloadsLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        // A is handled per-item (AddOnKey -> openSelected), like the tag
        // menu; X/Y/B are layout-level here.
        if(Down & HidNpadButton_X) {
            this->toggleSelected();
        }
        if(Down & HidNpadButton_Y) {
            this->removeSelected();
        }
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->mainLayout);
        }
    }

    void MyDownloadsLayout::openSelected() {
        const std::vector<downloads::Item> &items = dlmgr::items();
        int idx = (int)this->menu->GetSelectedIndex();
        if(items.empty() || idx < 0 || idx >= (int)items.size())
            return; // the empty-state row is not openable
        const downloads::Item &item = items[idx];
        // replay-field reopen (spec section 4): rebuild the comic the
        // existing open path expects. Rework card t_5641a061 gap 2: a
        // COMPLETED gallery (known total, every page on disk) must open
        // with ZERO network requests - the cache-only open path skips the
        // detail/cover enqueues (the reader's page path is already
        // cache-probe-first). Incomplete items keep the network open path.
        model::comic c;
        c.site = downloads::siteIdForName(item.site);
        c.id = item.id;
        c.token = item.token;
        c.mediaId = item.mediaId;
        c.name = item.title;
        c.pages = item.pages;
        comic = c; // the global the detail/reader layouts read
        bool complete = dlmgr::openMode(item) == downloads::OpenMode::kCacheOnly;
        PRINTF("INFO: opening download item %s %s (%s)\n", item.site.c_str(), item.id.c_str(),
               complete ? "cache-only" : "network");
        mainApp->LoadLayout(mainApp->detailLayout);
        if(complete)
            mainApp->detailLayout->showCachedComicDetail();
        else
            mainApp->detailLayout->showComicDetail();
    }

    void MyDownloadsLayout::toggleSelected() {
        const std::vector<downloads::Item> &items = dlmgr::items();
        int idx = (int)this->menu->GetSelectedIndex();
        if(items.empty() || idx < 0 || idx >= (int)items.size())
            return;
        const downloads::Item &item = items[idx];
        if(item.state == "paused")
            dlmgr::resumeItem(item.site, item.id);
        else
            dlmgr::pauseItem(item.site, item.id);
        this->loadItems(); // refresh the state marker (selection kept)
    }

    void MyDownloadsLayout::removeSelected() {
        const std::vector<downloads::Item> &items = dlmgr::items();
        int idx = (int)this->menu->GetSelectedIndex();
        if(items.empty() || idx < 0 || idx >= (int)items.size())
            return;
        const downloads::Item &item = items[idx];
        int opts = mainApp->CreateShowDialog("remove download?",
            "remove \"" + fitTitle(item.title, 60) + "\" from My Downloads? cached image files are kept.",
            {"remove", "cancel"}, true, {}, ui::prepareThemedDialog);
        if(opts == 0) {
            dlmgr::removeItem(item.site, item.id);
            this->loadItems();
        }
    }
}