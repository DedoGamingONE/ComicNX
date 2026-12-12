#include "MainLayout.hpp"
#include "MainApplication.hpp"
#include "utl.hpp"
#include "HintBar.hpp"
#include "site.hpp"
#include "net_queue.hpp"
#include "text_fit.hpp"
#include "settings_store.hpp"

extern model::theme theme;

// E2 (t_799bba28): real-metric width callback for textfit::fitLineToWidth —
// the 40pt header font, measured with the same TTF routine the renderer uses
// to draw the texture, so the on-device fit is exact (never an estimate).
static int headerTextWidth40(const std::string &s) {
    return (int)pu::ui::render::GetTextWidth(pu::ui::MakeDefaultFontName(40), s);
}
namespace ui {
    extern MainApplication *mainApp;
    model::tag searchTag;
    model::comic comic;

    MainLayout::MainLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.background);
        // Plutonium's Layout container defaults to the 1920x1080 ScreenWidth/Height
        // constants, but the renderer draws at 1280x720 (see main.cpp): without this,
        // Center/Down-aligned elements are positioned against the wrong size
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.hoverColor);
        // Current Plutonium's Image takes a texture handle, loaded via SDL2_image
        this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/logo.png")));
        this->logo->SetWidth(111);
        this->logo->SetHeight(48);
        // TextBlock no longer takes a font size in its constructor; set the font by name instead
        this->topText = TextBlock::New(600, 30, "loading...");
        this->topText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->topText->SetColor(theme.textColor);
        this->topText->SetHorizontalAlign(HorizontalAlign::Center);
        // ItemSize 111 (not 120) so 5 items (555px, ending at y=675) fit above the
        // 44px hint bar, and the menu's derived font sizes stay registered defaults:
        // RichMenu uses ItemSize/3 = 37 (MediumLarge) and ItemSize/4 = 27 (Small)
        this->comicMenu = RichMenu::New(40, 120, 1200, theme.hoverColor, 111, 5);
        this->comicMenu->SetCallback(std::bind(&MainLayout::onItemClick, this));
        this->Add(this->topBarRect);    
        this->Add(this->logo);
        this->Add(this->topText);
        this->Add(this->comicMenu);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, "L/R: page  X: options  A: open  B: exit  +/-: quit");
    }

    void MainLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if((Down & HidNpadButton_Plus) || (Down & HidNpadButton_Minus)){
            mainApp->Close();
        }
        if(Down & HidNpadButton_B) {
            // Dialog icons are texture handles now, not paths
            int opt = mainApp->CreateShowDialog("Exit?", "Do you really want to quit?", {"yes", "no"}, true, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
            if(opt == 0){
                mainApp->Close();
            }
        }
        if(Down & HidNpadButton_X) {
            this->showOptions();
        }
        if((Down & HidNpadButton_Right) || (Down & HidNpadButton_ZR) || (Down & HidNpadButton_R)) {
            this->next();
        }
        if((Down & HidNpadButton_Left) || (Down & HidNpadButton_ZL) || (Down & HidNpadButton_L)) {
            this->prev();
        }
        // D1 note: B/exit (and every other key) stays responsive during a
        // listing fetch because loadPage() only ENQUEUES a netq job - no
        // network I/O ever runs on this thread (RC-1).
    }
    void MainLayout::next() {
        if (this->page < this->maxPage) {
            this->page++;
            PRINTF("INFO: loading page %d...\n", this->page);
            loadPage();
        } else {
            PRINTF("INFO: already at the end");
            return;
        }
    }
    void MainLayout::prev() {
        if(this->page > 1) {
            PRINTF("INFO: loading page %d...\n", this->page);
            this->page--;
            loadPage();
        } else {
            PRINTF("INFO: already at the start");
            return;
        }
    }
    void MainLayout::displayPage() {
        PRINTF("DEBUG: %d/%d\n", page, maxPage);
        comicMenu->ClearItems();
        for(model::comic comic: comics) {
            PRINTF("INFO: adding comic %s\n", comic.id.c_str());;
            this->comicMenu->AddItem(new model::comic(comic));
        }
        this->comicMenu->SetSelectedIndex(0);
        // D1: header via the pure, host-tested builder (searchpath::
        // listingHeader). The old inline loop iterated sizeof(std::string)
        // — the STRUCT size — over the query instead of its length (UB past
        // the NUL); the tested builder is size()-bounded.
        // E2: rendered through setHeaderText (band-fitted, never mid-word).
        this->setHeaderText(searchpath::listingHeader(mode, searchString, searchTag, popular, page, maxPage));
    }
    // D1 (RC-2): the explicit EMPTY/ERROR line — a failed or empty search is
    // now VISIBLY different from a successful one (was: silent empty grid).
    void MainLayout::showStatusLine() {
        std::string line = searchpath::listingHeader(mode, searchString, searchTag, popular, page, maxPage);
        if(this->state == ListState::EMPTY) {
            line += "  [no results]";
        } else if(this->state == ListState::ERROR) {
            line += "  [" + searchpath::statusMessage(lastStatus, lastHttpStatus);
            if(!lastStatusDetail.empty()) {
                std::string d = lastStatusDetail;
                if(d.size() > 80) d = d.substr(0, 80) + "..."; // bounded: curl texts can be long
                line += ": " + d;
            }
            line += "]";
        }
        line += "  X: options  L/R: page  B: exit";
        this->setHeaderText(line);
    }
    // E2 (t_799bba28): the old code centered an UNBOUNDED texture: the error
    // status line (message + 80-char detail + hints suffix) and long
    // queries/tags were clipped mid-word at both screen edges and ran behind
    // the logo (device report v1.3.1, screenshots zfCB/bN9E/JrSG). Fit to
    // the logo-clear band with the pure, host-tested textfit::fitLineToWidth
    // (tests/text_fit_test.cpp); the width callback measures the REAL 40pt
    // font, so the fit is exact on-device.
    void MainLayout::setHeaderText(const std::string &line) {
        // F1 (t_8ab9a1fa): fitLineWithProtected == the E2 fit for lines with
        // no atomic bracket token, and guarantees the phase-timing bracket
        // SURVIVES the fit (placed first, decoration truncated instead).
        this->topText->SetText(textfit::fitLineWithProtected(line, textfit::HEADER_BAND_WIDTH, &headerTextWidth40));
    }
    void MainLayout::loadPage() {
        // D1 (RC-1): the listing fetch is ENQUEUED on the netq worker - this
        // function returns immediately, renders the LOADING state and never
        // blocks input/exit. The request itself is built by the pure,
        // host-tested module (searchpath::listingRequestFor): TAG mode keeps
        // both the tag_id lookup (picked tags) and the manual "tag:<name>"
        // search syntax (issue #5). `popular` is an optional sort hint
        // adapters may ignore (blocked for the "all" browse in showOptions).
        searchpath::listingRequest req = searchpath::listingRequestFor(mode, searchString, searchTag);
        req.pageNo = page;
        req.popular = popular;
        // G4 (t_509ca024): copy the persisted hide-AI setting onto the
        // request HERE, on the UI thread (the settings_store.hpp threading
        // invariant): the netq worker and the adapters only ever see the
        // flag on the job, never the store itself.
        req.aiExclude = settingsstore::hideAiGenerated();
        PRINTF("INFO: loading page %d from %s (async)...\n", this->page, site::siteName(site::activeId()));
        this->state = ListState::LOADING;
        this->comics.clear();
        this->comicMenu->ClearItems();
        // maxPage <= 0 renders "(page: N)" without the total (loading state)
        this->setHeaderText(searchpath::listingHeader(mode, searchString, searchTag, popular, page, 0) + "  loading...");
        this->listingSeq = netq::enqueueListing(site::activeId(), req);
    }
    // D1: netq completion entry (called by MainApplication::pumpNet once per
    // frame). LISTING results are seq-matched against the in-flight job:
    // superseded searches are dropped instead of racing the newest intent.
    void MainLayout::onNetResult(const netq::Result &res) {
        if(res.kind == netq::JobKind::LISTING) {
            if(res.seq != this->listingSeq)
                return; // stale (superseded by a newer page/search)
            this->lastStatus = res.page.status;
            this->lastHttpStatus = res.page.httpStatus;
            this->lastStatusDetail = res.page.statusDetail;
            switch(res.page.status) {
                case model::fetchStatus::OK:
                    this->comics = res.page.comics;
                    this->maxPage = res.page.maxPages;
                    this->state = ListState::RESULTS;
                    this->displayPage();
                    break;
                case model::fetchStatus::NO_RESULTS:
                    // explicit empty state (RC-2): distinct message, not a
                    // silent empty grid
                    this->comics.clear();
                    this->maxPage = 1;
                    this->state = ListState::EMPTY;
                    this->comicMenu->ClearItems();
                    this->showStatusLine();
                    break;
                default:
                    // RATE_LIMITED / HTTP_ERROR / TRANSPORT_ERROR / PARSE_ERROR:
                    // explicit error state with the bounded status message
                    this->comics.clear();
                    this->state = ListState::ERROR;
                    this->comicMenu->ClearItems();
                    this->showStatusLine();
                    PRINTF("WARN: listing failed: %s\n", searchpath::statusMessage(lastStatus, lastHttpStatus).c_str());
                    break;
            }
            return;
        }
        // IMG_* results fill the grid's async thumbnails (RichMenu validates
        // seq + item identity + visible window internally)
        this->comicMenu->ApplyImageResult(res);
    }
    void MainLayout::showOptions() {
        // G4 (t_509ca024): the hide-ai-toggle entry is the options-dialog
        // surface for the persisted hide_ai_generated setting (G0 section 3).
        // G1 (t_0e256f48): the history entry opens the read-history view.
        int opts = mainApp->CreateShowDialog("Category", "what category do you want to see?", {"all", "search", "popular-toggle", "hide-ai-toggle", "tag-search", "site", "history"}, true);
        if(opts == -1 || opts == -2) return;
        if(opts == 0) {
            mode = model::searchMode::ALL;
        } else if(opts == 1) {
            if(!search()) return;
            this->page = 1;
            this->mode = model::searchMode::SEARCH;
        } else if(opts == 2) {
            if(mode == 0){
                mainApp->CreateShowDialog("not possible for all", "the active site doesn't allow sorting the 'all' view...", {"OK"}, true);
                return;
            }
            popular = !popular;
            page = 1;
        } else if(opts == 3) {
            // G4 (t_509ca024): hide-AI-generated toggle. Default off; the
            // value persists through settings.json via the settings store
            // (write-through commit on change). Both sites honor it per the
            // G0 section 3 mechanisms: e-hentai server-side (-ai_generated
            // appended to f_search, appendix B probes) plus the pure name
            // backstop; nhentai client-side on the pinned tag id 145703 at
            // the adapter seam (appendix C: its negative-only query is not
            // honored server-side). Toggling re-runs loadPage() (same
            // pattern as popular-toggle); on nhentai short pages are
            // expected because server page counts may include filtered rows
            // - that is documented behavior, not an error state.
            bool next = !settingsstore::hideAiGenerated();
            settingsstore::setHideAiGenerated(next);
            PRINTF("INFO: hide-ai-generated: %s\n", next ? "on" : "off");
            // G4 rework (card t_cee55378): user-visible, truthful feedback -
            // the toggle used to only log its state. The message names both
            // mechanisms without claiming nhentai is server-filtered, and
            // warns that nhentai pages can be shorter after the client-side
            // filtering (documented behavior, not an error state).
            mainApp->CreateShowDialog(
                "hide-ai-toggle",
                next
                    ? "AI-generated comics are hidden.\ne-hentai: filtered server-side (-ai_generated).\nnhentai: filtered client-side (tag 145703); its pages can be shorter after filtering."
                    : "AI-generated comics are shown again.",
                {"OK"}, true);
            page = 1;
        } else if(opts == 4) {
            // Manual tag search (issue #5): the user types a tag name instead of
            // picking one from a comic's tag list; there is no tag_id for it
            std::string tagName;
            if(!getInput(tagName)) return;
            searchTag.name = tagName;
            searchTag.type = "manual";
            searchTag.id = -1;
            searchTag.count = 0;
            this->page = 1;
            this->mode = model::searchMode::TAG;
        } else if(opts == 5) {
            // site selection (C8 seam): the nested Site dialog's own cancel is
            // its last entry
            int st = mainApp->CreateShowDialog("Site", "which site should ComicNX browse?", {"e-hentai", "nhentai", "cancel"}, true);
            if(st == 0) {
                site::setActive(site::SITE_EHENTAI);
            } else if(st == 1) {
                site::setActive(site::SITE_NHENTAI);
            } else {
                return;
            }
            page = 1;
        } else if(opts == 6) {
            // G1 (t_0e256f48): history view - rebuilds itself on entry and
            // opens galleries through the existing detail path; no listing
            // reload happens here, so return before loadPage()
            mainApp->historyLayout->loadItems();
            mainApp->LoadLayout(mainApp->historyLayout);
            return;
        }
        loadPage();
    }
    bool MainLayout::getInput(std::string &out) {
        if(!utl::canSwkbd()) {
            PRINTF("ERROR: Can't launch swkbd because applet mempool is depleted...\n");
            mainApp->CreateShowDialog("Not possible in this session","You can't access the softwarekeyboard because your CFW doesn't reserve enough memory for it.\n\nIf you use Atmosphère update to at least 0.9.3 or use titleoverride.\n\nIf you use any other CFW use titleoverride (hold down R while starting a game) or switch to Atmosphère.", {"OK"}, true);
            return false;
        }
        Result rc = 0;
        SwkbdConfig swkbd;
        char tmpstring[256];
        if(R_FAILED(rc = swkbdCreate(&swkbd, 0))){
            swkbdClose(&swkbd);
            return false;
        }
        swkbdConfigMakePresetDefault(&swkbd);
        if (R_FAILED(rc = swkbdShow(&swkbd, tmpstring, sizeof(tmpstring)))) {
            swkbdClose(&swkbd);
            return false;
        }
        swkbdClose(&swkbd);
        PRINTF("INFO: swkbd-output: %s\n", tmpstring);
        // D1: the pure, host-tested normalization (trim + '+' wire encoding +
        // empty rejection) replaces the old loop that scanned sizeof(tmpstring)
        // bytes (past the NUL) converting spaces.
        return searchpath::normalizeInput(tmpstring, out);
    }
    bool MainLayout::search() {
        return getInput(searchString);
    }
    void MainLayout::onItemClick() {
        comic = this->comics[this->comicMenu->GetSelectedIndex()];
        mainApp->LoadLayout(mainApp->detailLayout);
        mainApp->detailLayout->showComicDetail();
    }
    void MainLayout::tagSearch() {
        this->mode = model::searchMode::TAG;
        this->page = 1;
        loadPage();
    }
}