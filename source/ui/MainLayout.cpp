#include "MainLayout.hpp"
#include "MainApplication.hpp"
#include "ui/theme.hpp"
#include "utl.hpp"
#include "HintBar.hpp"
#include "site.hpp"
#include "net_queue.hpp"
#include "text_fit.hpp"
#include "settings_store.hpp"
#include "image_slot.hpp"
#include "theme_palette.hpp"
#include "v22_ui_contract.hpp"
#include "v30_ui_contract.hpp"
#include "assets_runtime.hpp"

#include <time.h>

extern model::theme theme;

// E2 (t_799bba28): real-metric width callback for textfit::fitLineToWidth —
// the 40pt header font, measured with the same TTF routine the renderer uses
// to draw the texture, so the on-device fit is exact (never an estimate).
static int headerTextWidth27(const std::string &s) {
    return (int)pu::ui::render::GetTextWidth(pu::ui::MakeDefaultFontName(27), s);
}
namespace ui {
    extern MainApplication *mainApp;
    model::tag searchTag;
    model::comic comic;

    MainLayout::MainLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Plutonium's Layout container defaults to the 1920x1080 ScreenWidth/Height
        // constants, but the renderer draws at 1280x720 (see main.cpp): without this,
        // Center/Down-aligned elements are positioned against the wrong size
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.surfacePanel);
        // Browse branding uses the existing closed-allowlist watermark slot,
        // whose approved source is feature_02.png. Keep chrome usable when
        // optional SD/ROMFS artwork is missing or fails to decode.
        auto brandMark = assets_runtime::image("credits_watermark");
        if(brandMark != nullptr) {
            this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(brandMark));
            this->logo->SetWidth(111);
            this->logo->SetHeight(48);
            this->Add(this->logo);
        } else {
            this->logoFallback = TextBlock::New(14, 30, "ComicNX");
            this->logoFallback->SetFont(pu::ui::MakeDefaultFontName(27));
            this->logoFallback->SetColor(theme.textPrimary);
            this->Add(this->logoFallback);
        }

        // The status row uses independent text blocks so each semantic
        // segment keeps its palette role while sharing a centered baseline.
        for(int i = 0; i < 6; ++i) {
            auto segment = TextBlock::New(140, 30, "");
            segment->SetFont(pu::ui::MakeDefaultFontName(27));
            segment->SetColor(theme.textPrimary);
            segment->SetHorizontalAlign(HorizontalAlign::Left);
            this->topSegments.push_back(segment);
        }
        // Vertical cover feed: keep the list inside the v3 viewport so the
        // left rail, chip row, and bottom dock never overlap its touch region.
        const auto browseLayout = designv30::layoutFor(1280, 720, 0);
        this->comicMenu = RichMenu::New(browseLayout.viewport.x,
                                        browseLayout.viewport.y,
                                        browseLayout.viewport.width - 22,
                                        theme.fillRow, 220, browseLayout.columns);
        this->comicMenu->SetNumberOfColumns(browseLayout.columns);
        this->comicMenu->SetNumberOfItemsToShow(browseLayout.columns);
        this->comicMenu->SetOnFocusColor(theme.fillRowSelected);
        this->comicMenu->SetFocusRingColor(theme.focusRing);
        this->comicMenu->SetScrollbarColor(theme.textSecondary);
        this->comicMenu->SetCallback(std::bind(&MainLayout::onItemClick, this));
        this->comicMenu->SetOnSelectionChanged(std::bind(&MainLayout::onItemSelection, this));
        // v3 browse shell: fixed left rail and chip strip frame the existing
        // asynchronous card renderer. Keep RichMenu as the card/thumbnail
        // provider so G3 eligibility, cache and fetch behavior remain intact.
        this->navRail = Rectangle::New(0, 100, 72, 500, theme.surfacePanel);
        this->chipStrip = Rectangle::New(72, 100, 1208, 48, theme.surfaceBg);
        this->chipLabels.clear();
        const char *chips[] = {"All", "Tags", "Saved searches"};
        for(int i = 0; i < 3; ++i) {
            const auto bounds = designv30::chipBounds(i);
            auto pill = ProgressBar::New(bounds.x, bounds.y, bounds.width, bounds.height, 1.0);
            pill->SetRadius(20);
            pill->SetBackgroundColor(theme.surfacePanel);
            pill->SetProgressColor(theme.accent);
            pill->SetProgress(0.0);
            this->chipPills.push_back(pill);
            auto chip = TextBlock::New(bounds.x, bounds.y + 5, chips[i]);
            chip->SetFont(pu::ui::MakeDefaultFontName(27));
            chip->SetColor(theme.textPrimary);
            chip->SetHorizontalAlign(HorizontalAlign::Center);
            this->chipLabels.push_back(chip);
        }
        const auto firstChip = designv30::chipBounds(0);
        this->chipFocusMarker = Rectangle::New(
            firstChip.x, firstChip.y + firstChip.height, firstChip.width, 3, theme.surfaceBg);
        this->bottomDock = Rectangle::New(250, 600, 1010, 64, theme.surfacePanel);
        this->dockSelectionMarker = Rectangle::New(376, 655, 104, 4, theme.accent);
        const bool leftHanded = settingsstore::leftHanded();
        this->filterAction = Rectangle::New(leftHanded ? 250 : 1152, 600, 88, 64, theme.accent);
        this->filterLabel = TextBlock::New(leftHanded ? 294 : 1196, 617, "Filter");
        this->filterLabel->SetFont(pu::ui::MakeDefaultFontName(27));
        this->filterLabel->SetColor(theme.textPrimary);
        this->filterLabel->SetHorizontalAlign(HorizontalAlign::Center);
        const char *dockNames[] = {"Browse", "Saved", "Downloads", "History"};
        const int dockX[] = {376, 628, 880, 1030};
        for(int i = 0; i < 4; ++i) {
            const int visualIndex = leftHanded ? 3 - i : i;
            auto label = TextBlock::New(dockX[visualIndex], 617, dockNames[i]);
            label->SetFont(pu::ui::MakeDefaultFontName(27));
            label->SetColor(theme.textPrimary);
            label->SetHorizontalAlign(HorizontalAlign::Center);
            this->dockLabels.push_back(label);
        }
        this->Add(this->topBarRect);
        this->Add(this->navRail);
        this->Add(this->chipStrip);
        for(auto &pill : this->chipPills) this->Add(pill);
        this->Add(this->chipFocusMarker);
        for(auto &chip : this->chipLabels) this->Add(chip);
        this->Add(this->bottomDock);
        this->Add(this->dockSelectionMarker);
        this->Add(this->filterAction);
        this->Add(this->filterLabel);
        for(auto &label : this->dockLabels) this->Add(label);
        for(auto &segment : this->topSegments) this->Add(segment);
        this->Add(this->comicMenu);
        this->updateChipVisuals();
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, designui::HintSurface::Browse);
    }

    void MainLayout::applyTheme() {
        this->SetBackgroundColor(theme.surfaceBg);
        this->topBarRect->SetColor(theme.surfacePanel);
        this->bottomDock->SetColor(theme.surfacePanel);
        this->filterAction->SetColor(theme.accent);
        this->filterLabel->SetColor(theme.textPrimary);
        for(auto &label : this->dockLabels) label->SetColor(theme.textPrimary);
        this->comicMenu->SetColor(theme.fillRow);
        this->comicMenu->SetOnFocusColor(theme.fillRowSelected);
        this->comicMenu->SetFocusRingColor(theme.focusRing);
        this->comicMenu->SetScrollbarColor(theme.textSecondary);
        this->comicMenu->SetSelectedIndex(this->comicMenu->GetSelectedIndex());
        this->setHeaderText(this->headerLine);
        this->updateChipVisuals();
    }

    void MainLayout::updateChipVisuals() {
        for(std::size_t i = 0; i < this->chipPills.size(); ++i) {
            const auto bounds = designv30::chipBounds(static_cast<int>(i), this->chipScrollOffset);
            this->chipPills[i]->SetX(bounds.x);
            this->chipPills[i]->SetBackgroundColor(
                static_cast<int>(i) == this->chipFocus.selected ? theme.fillRowSelected : theme.surfacePanel);
            this->chipPills[i]->SetProgressColor(theme.accent);
            this->chipLabels[i]->SetX(bounds.x);
            this->chipLabels[i]->SetColor(theme.textPrimary);
        }
        this->chipFocusMarker->SetX(designv30::chipBounds(
            this->chipFocus.selected, this->chipScrollOffset).x);
        this->chipFocusMarker->SetColor(
            this->chipFocus.focused ? theme.focusRing : theme.surfaceBg);
    }

    void MainLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        auto routeChipAction = [this](designv30::ChipAction action) {
            switch(action) {
                case designv30::ChipAction::Browse:
                    mode = model::searchMode::ALL;
                    searchString.clear();
                    searchTag = model::tag();
                    page = 1;
                    loadPage();
                    break;
                case designv30::ChipAction::Tags:
                    dispatchOption(5);
                    break;
                case designv30::ChipAction::SavedSearches:
                    mainApp->savedSearchesLayout->loadItems();
                    mainApp->LoadLayout(mainApp->savedSearchesLayout);
                    break;
                case designv30::ChipAction::None:
                default:
                    break;
            }
        };
        if(Down & HidNpadButton_Up) {
            designv30::focusChipStrip(this->chipFocus);
            this->updateChipVisuals();
            return;
        }
        if(this->chipFocus.focused && (Down & HidNpadButton_Left)) {
            designv30::moveChipFocus(this->chipFocus, -1);
            this->updateChipVisuals();
            return;
        }
        if(this->chipFocus.focused && (Down & HidNpadButton_Right)) {
            designv30::moveChipFocus(this->chipFocus, 1);
            this->updateChipVisuals();
            return;
        }
        if(this->chipFocus.focused && (Down & HidNpadButton_A)) {
            routeChipAction(designv30::activateFocusedChip(this->chipFocus));
            return;
        }
        if((Down & HidNpadButton_Down) && this->chipFocus.focused)
            designv30::blurChipStrip(this->chipFocus);
        this->updateChipVisuals();
        // Horizontal page swipes are accepted only from the rail/header, never
        // from a card, chip strip, dock, or another layout's touch context.
        if(Pos.IsPressed()) {
            if(!this->feedTouchActive) {
                this->feedTouchActive = true;
                this->feedTouchStartX = Pos.x;
                this->feedTouchStartY = Pos.y;
                this->feedTouchStartedOnCard = Pos.x >= 88 && Pos.y >= 148 && Pos.y < 600;
            }
            this->feedTouchLastX = Pos.x;
            this->feedTouchLastY = Pos.y;
        } else if(this->feedTouchActive) {
            const int dx = this->feedTouchLastX - this->feedTouchStartX;
            const int dy = this->feedTouchLastY - this->feedTouchStartY;
            const bool beganInChips = this->feedTouchStartY >= 100 && this->feedTouchStartY < 148 && this->feedTouchStartX >= 72;
            if(beganInChips && std::abs(dx) >= 12) {
                this->chipScrollOffset = std::max(0, std::min(218,
                    this->chipScrollOffset - dx));
                this->updateChipVisuals();
            }
            const bool beganInFeedChrome = this->feedTouchStartX < 88 || this->feedTouchStartY < 100;
            if(beganInFeedChrome && designv30::classifyGesture(
                    this->feedTouchStartedOnCard ? designv30::Context::Card : designv30::Context::Feed,
                    dx, dy, this->feedTouchStartedOnCard) == designv30::Gesture::HorizontalPage) {
                if(dx < 0) this->next();
                else this->prev();
            }
            this->feedTouchActive = false;
            this->feedTouchStartX = this->feedTouchStartY = -1;
            this->feedTouchLastX = this->feedTouchLastY = -1;
            this->feedTouchStartedOnCard = false;
        }
        if((Down & pu::ui::TouchPseudoKey) && Pos.IsPressed()) {
            if(Pos.y >= 100 && Pos.y < 600 && Pos.x < 72) {
                const int railSlot = (Pos.y - 100) / 125;
                if(railSlot == 0) {
                    mainApp->LoadLayout(mainApp->mainLayout);
                } else if(railSlot == 1) {
                    mainApp->savedSearchesLayout->loadItems();
                    mainApp->LoadLayout(mainApp->savedSearchesLayout);
                } else if(railSlot == 2) {
                    mainApp->myDownloadsLayout->loadItems();
                    mainApp->LoadLayout(mainApp->myDownloadsLayout);
                } else {
                    mainApp->historyLayout->loadItems();
                    mainApp->LoadLayout(mainApp->historyLayout);
                }
                return;
            }
            // Put the existing tag-search flow in the right-hand lower thumb zone.
            // This action is explicit and does not change query state until input
            // is confirmed through the existing keyboard flow.
            const bool leftHanded = settingsstore::leftHanded();
            if(((leftHanded && Pos.x >= 250 && Pos.x < 338) || (!leftHanded && Pos.x >= 1152 && Pos.x < 1240)) && Pos.y >= 600 && Pos.y < 664) {
                dispatchOption(5);
                return;
            }
            const int slot = designv30::dockSlotAt(Pos.x, leftHanded);
            if(Pos.y >= 600 && Pos.y < 664 && slot >= 0) {
                if(slot >= 0 && slot < 4) {
                    this->selectedDock = slot;
                    this->dockSelectionMarker->SetX(324 + slot * 252);
                }
                if(slot == 0) mainApp->LoadLayout(mainApp->mainLayout);
                else if(slot == 1) {
                    mainApp->savedSearchesLayout->loadItems();
                    mainApp->LoadLayout(mainApp->savedSearchesLayout);
                } else if(slot == 2) {
                    mainApp->myDownloadsLayout->loadItems();
                    mainApp->LoadLayout(mainApp->myDownloadsLayout);
                } else if(slot == 3) {
                    mainApp->historyLayout->loadItems();
                    mainApp->LoadLayout(mainApp->historyLayout);
                }
                return;
            }
            // The chip strip is an action surface, not decorative chrome.
            // Saved-search activation reads the existing persisted collection.
            if(Pos.y >= 100 && Pos.y < 148 && Pos.x >= 72) {
                const int index = designv30::chipHitTest(Pos.x, this->chipScrollOffset);
                if(index >= 0) {
                    designv30::focusChipStrip(this->chipFocus);
                    this->chipFocus.selected = index;
                    this->updateChipVisuals();
                    routeChipAction(designv30::activateFocusedChip(this->chipFocus));
                }
                return;
            }
        }
        const u64 stickClicks = HidNpadButton_StickL | HidNpadButton_StickR;
        const bool creditsActivated = this->creditsChord.update(
            credits::ChordTracker::Clock::now(),
            (Held & HidNpadButton_StickL) != 0,
            (Held & HidNpadButton_StickR) != 0,
            (Down & ~stickClicks) != 0);
        if(creditsActivated) {
            mainApp->creditsLayout->enter();
            mainApp->LoadLayout(mainApp->creditsLayout);
            return;
        }
        if((Down & HidNpadButton_Plus) || (Down & HidNpadButton_Minus)){
            mainApp->Close();
        }
        if(Down & HidNpadButton_B) {
            // Dialog icons are texture handles now, not paths
            int opt = mainApp->CreateShowDialog("Exit?", "Do you really want to quit?", {"yes", "no"}, true, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")), ui::prepareThemedDialog);
            if(opt == 0){
                mainApp->Close();
            }
        }
        if(Down & HidNpadButton_X) {
            this->showOptions();
        }
        if((Down & HidNpadButton_R) && this->state == ListState::RESULTS && this->feedInteraction.canRetry()) {
            if(this->feedInteraction.retry()) {
                this->page = this->listingRequest.page;
                this->loadPage();
            }
            return;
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
        const int previousCount = (int)this->comics.size();
        const int previousSelection = this->comicMenu->GetSelectedIndex();
        const bool append = this->listingRequest.append;
        if(!append) {
            comicMenu->ClearItems();
        }
        for(const model::comic &comic: pendingComics) {
            PRINTF("INFO: adding comic %s", comic.id.c_str());
            this->comicMenu->AddItem(new model::comic(comic));
        }
        pendingComics.clear();
        if(!append)
            this->comicMenu->SetSelectedIndex(0);
        else if(previousCount > 0)
            this->comicMenu->SetSelectedIndex(browsefeed::selectionAfterAppend(previousSelection, previousCount));
        // D1: header via the pure, host-tested builder (searchpath::
        // listingHeader). The old inline loop iterated sizeof(std::string)
        // the STRUCT size over the query instead of its length (UB past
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
        }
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
        this->headerLine = line;
        designui::StatusInput input;
        input.context = line;
        input.queueCount = (int)netq::pendingCount();
        input.networkDown = this->consecutiveTransportErrors >= 3;
        input.verbose = settingsstore::verbosePhaseTiming();
        if(this->state == ListState::ERROR) {
            input.alert = "[" + searchpath::statusMessage(lastStatus, lastHttpStatus);
            if(!lastStatusDetail.empty()) {
                std::string detail = lastStatusDetail;
                if(detail.size() > 80) detail = detail.substr(0, 80) + "...";
                input.alert += ": " + detail;
            }
            input.alert += "]";
        }
        auto segments = designui::statusSegments(input);
        if(!segments.empty())
            segments.front().text = textfit::fitLineToWidth(segments.front().text,
                textfit::HEADER_BAND_WIDTH, &headerTextWidth27);
        const std::string font = pu::ui::MakeDefaultFontName(27);
        const int gap = (int)pu::ui::render::GetTextWidth(font, "  ");
        auto segmentText = [](const designui::StatusSegment &segment) {
            return segment.glyph == 0 ? segment.text :
                designui::utf8(segment.glyph) + " " + segment.text;
        };
        const auto fitted = designui::fitStatusSegments(segments,
            textfit::HEADER_BAND_WIDTH,
            [&](const designui::StatusSegment &segment) {
                return (int)pu::ui::render::GetTextWidth(font, segmentText(segment));
            }, gap);
        int totalWidth = fitted.empty() ? 0 : (int)(fitted.size() - 1) * gap;
        for(const auto &segment : fitted)
            totalWidth += (int)pu::ui::render::GetTextWidth(font, segmentText(segment));
        int x = (pu::ui::render::BaseScreenWidth - totalWidth) / 2;
        for(std::size_t i = 0; i < this->topSegments.size(); ++i) {
            auto &block = this->topSegments[i];
            if(i >= fitted.size()) {
                block->SetText("");
                continue;
            }
            const auto &segment = fitted[i];
            const std::string text = segmentText(segment);
            block->SetX(x);
            block->SetY(30);
            block->SetText(text);
            switch(segment.role) {
                case designui::StatusRole::Info: block->SetColor(theme.statusInfo); break;
                case designui::StatusRole::Warn: block->SetColor(theme.statusWarn); break;
                case designui::StatusRole::Error: block->SetColor(theme.statusError); break;
                case designui::StatusRole::Ok: block->SetColor(theme.statusOk); break;
                case designui::StatusRole::Primary:
                default: block->SetColor(theme.textPrimary); break;
            }
            x += (int)pu::ui::render::GetTextWidth(font, text) + gap;
        }
    }
    void MainLayout::loadPage() {
        // D1 (RC-1): the listing fetch is ENQUEUED on the netq worker - this
        // function returns immediately, renders the LOADING state and never
        // blocks input/exit. The request itself is built by the pure,
        // host-tested module (searchpath::listingRequestFor): TAG mode keeps
        // both the tag_id lookup (picked tags) and the manual "tag:<name>"
        // search syntax (issue #5). `popular` is an optional sort hint
        // adapters may ignore (blocked for the "all" browse in showOptions
        // via searchpath::sortToggleFor, card t_e6a4c12c).
        searchpath::listingRequest req = searchpath::listingRequestFor(mode, searchString, searchTag);
        req.pageNo = page;
        req.popular = popular;
        // G4 (t_509ca024): copy the persisted hide-AI setting onto the
        // request HERE, on the UI thread (the settings_store.hpp threading
        // invariant): the netq worker and the adapters only ever see the
        // flag on the job, never the store itself.
        req.aiExclude = settingsstore::hideAiGenerated();
        req.englishOnly = settingsstore::englishOnly();
        PRINTF("INFO: loading page %d from %s (async)...\n", this->page, site::siteName(site::activeId()));
        const int dispatchedPage = page;
        const bool append = dispatchedPage > 1;
        if(append) this->feedInteraction.beginAppend();
        this->state = ListState::LOADING;
        if(!append) {
            this->comics.clear();
            this->pendingComics.clear();
            if(imageslot::decide(imageslot::Screen::LISTING, imageslot::Event::LOAD_START_NEW) == imageslot::SlotOp::BLANK)
                this->comicMenu->ClearItems();
        }
        // maxPage <= 0 renders "(page: N)" without the total (loading state)
        this->setHeaderText(searchpath::listingHeader(mode, searchString, searchTag, popular, page, 0) + "  loading...");
        this->listingSeq = netq::enqueueListing(site::activeId(), req);
        this->listingRequest = this->listingGate.begin(dispatchedPage, this->listingSeq);
    }
    // D1: netq completion entry (called by MainApplication::pumpNet once per
    // frame). LISTING results are seq-matched against the in-flight job:
    // superseded searches are dropped instead of racing the newest intent.
    void MainLayout::onNetResult(const netq::Result &res) {
        if(res.kind == netq::JobKind::LISTING) {
            if(!this->listingGate.accepts(this->listingRequest.page, res.seq))
                return; // stale or not the dispatched page
            this->listingGate.finish();
            if(this->listingRequest.append) {
                this->feedInteraction.finishAppend();
                this->feedInteraction.completeAppend(res.page.status == model::fetchStatus::OK);
            }
            this->lastStatus = res.page.status;
            this->lastHttpStatus = res.page.httpStatus;
            this->lastStatusDetail = res.page.statusDetail;
            if(res.page.status == model::fetchStatus::TRANSPORT_ERROR)
                ++this->consecutiveTransportErrors;
            else if(res.page.status == model::fetchStatus::OK || res.page.status == model::fetchStatus::NO_RESULTS)
                this->consecutiveTransportErrors = 0;
            switch(res.page.status) {
                case model::fetchStatus::OK:
                    this->pendingComics = res.page.comics;
                    if(!this->listingRequest.append) this->comics.clear();
                    this->comics.insert(this->comics.end(), res.page.comics.begin(), res.page.comics.end());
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
                    // Failed append requests keep already rendered cards. The
                    // header exposes the retry binding on R; a fresh listing
                    // failure still replaces the empty result surface.
                    if(this->listingRequest.append) {
                        this->state = ListState::RESULTS;
                        this->setHeaderText(this->headerLine + "  [Append failed: press R to retry]");
                    } else {
                        this->comics.clear();
                        this->state = ListState::ERROR;
                        this->comicMenu->ClearItems();
                        this->showStatusLine();
                    }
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
        if(this->optionsLayout == nullptr)
            this->optionsLayout = OptionsLayout::New();
        this->optionsLayout->open();
        this->optionsLayout->setPopular(this->popular);
        this->optionsLayout->refreshTheme();
        this->optionsLayout->setOnSelect([this](designv22::Item item) {
            this->activateOption(item);
        });
        this->optionsLayout->setOnClose([this]() {
            mainApp->LoadLayout(mainApp->mainLayout);
        });
        mainApp->LoadLayout(this->optionsLayout);
    }

    void MainLayout::activateOption(const designv22::Item item) {
        int optionIndex = -1;
        switch(item) {
            case designv22::Item::All: optionIndex = 0; break;
            case designv22::Item::Search: optionIndex = 1; break;
            case designv22::Item::PopularToggle: optionIndex = 2; break;
            case designv22::Item::HideAiToggle: optionIndex = 3; break;
            case designv22::Item::EnglishToggle: optionIndex = 4; break;
            case designv22::Item::TagSearch: optionIndex = 5; break;
            case designv22::Item::Theme: optionIndex = 6; break;
            case designv22::Item::Site: optionIndex = 7; break;
            case designv22::Item::Downloads: optionIndex = 8; break;
            case designv22::Item::History: optionIndex = 9; break;
            case designv22::Item::SaveSearch: optionIndex = 10; break;
            case designv22::Item::SavedSearches: optionIndex = 11; break;
            case designv22::Item::LeftHandedToggle: optionIndex = 12; break;
        }
        if(optionIndex != 6)
            mainApp->LoadLayout(mainApp->mainLayout);
        this->dispatchOption(optionIndex);
    }

    void MainLayout::dispatchOption(const int optionIndex) {
        const int opts = optionIndex;
        if(opts == -1 || opts == -2) return;
        if(opts == 0) {
            mode = model::searchMode::ALL;
        } else if(opts == 1) {
            if(!search()) return;
            this->page = 1;
            this->mode = model::searchMode::SEARCH;
        } else if(opts == 2) {
            // v2.1.0 (t_e6a4c12c): the ALL-mode block is now a pure,
            // host-tested decision (searchpath::sortToggleFor). Live
            // re-probe 2026-12-13: neither site's empty-query browse
            // honors sort (nhentai /api/v2/galleries ignores sort values,
            // its OpenAPI spec lists only page/per_page, and /search
            // rejects an empty query; e-hentai lo-fi ignores orderby/sort),
            // so there is nothing to wire for the browse and no
            // client-side fake sort over paginated results: the toggle
            // stays blocked and the dialog now states the probed fact
            // plainly, per site. SEARCH/TAG pass through unchanged (nhentai
            // honors sort there: /search + /galleries/tagged, live-verified).
            searchpath::sortToggleDecision sd = searchpath::sortToggleFor(mode, site::activeId());
            if(sd.blocked) {
                mainApp->CreateShowDialog(sd.title, sd.body, {"OK"}, true, {}, ui::prepareThemedDialog);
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
                {"OK"}, true, {}, ui::prepareThemedDialog);
            page = 1;
        } else if(opts == 4) {
            // v2.1.0: persist the global language filter and report the
            // actual site mechanisms without claiming client filtering is
            // server-side on nhentai search or picked-tag results.
            bool next = !settingsstore::englishOnly();
            settingsstore::setEnglishOnly(next);
            mainApp->CreateShowDialog(
                "english-only-toggle",
                next
                    ? "English-only browsing is on.\ne-hentai: server-side language:english plus a tag backstop.\nnhentai: browse-all uses tag 12227; search/tag results are filtered client-side and pages may be shorter."
                    : "English-only browsing is off.",
                {"OK"}, true, {}, ui::prepareThemedDialog);
            page = 1;
        } else if(opts == 12) {
            const bool next = !settingsstore::leftHanded();
            settingsstore::setLeftHanded(next);
            this->applyTheme();
        } else if(opts == 5) {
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
        } else if(opts == 6) {
            int selected = mainApp->CreateShowDialog(
                "Theme",
                "Choose a theme. Theme changes apply immediately.",
                {"dark", "light", "accent", "cancel"}, true, {}, ui::prepareThemedDialog);
            if(selected >= 0 && selected <= 2) {
                const auto variant = selected == 0 ? theming::Variant::Dark :
                    (selected == 1 ? theming::Variant::Light : theming::Variant::Accent);
                if(mainApp->applyTheme(variant)) {
                    this->optionsLayout->refreshTheme();
                    mainApp->CreateShowDialog("Theme selected", designv22::themeDialogCopy(),
                        {"OK"}, true, {}, ui::prepareThemedDialog);
                } else {
                    mainApp->CreateShowDialog("Theme not saved",
                        "The current theme was not changed.", {"OK"}, true, {}, ui::prepareThemedDialog);
                }
            }
            return;
        } else if(opts == 7) {
            // site selection (C8 seam): the nested Site dialog's own cancel is
            // its last entry
            int st = mainApp->CreateShowDialog("Site", "which site should ComicNX browse?", {"e-hentai", "nhentai", "cancel"}, true, {}, ui::prepareThemedDialog);
            if(st == 0) {
                site::setActive(site::SITE_EHENTAI);
            } else if(st == 1) {
                site::setActive(site::SITE_NHENTAI);
            } else {
                return;
            }
            page = 1;
        } else if(opts == 8) {
            // G5 (t_41a1cfee): My Downloads offline view (spec section 4)
            mainApp->LoadLayout(mainApp->myDownloadsLayout);
            mainApp->myDownloadsLayout->loadItems();
            return; // not a browse category: no listing load here
        } else if(opts == 9) {
            // G1 (t_0e256f48): history view - rebuilds itself on entry and
            // opens galleries through the existing detail path; no listing
            // reload happens here, so return before loadPage()
            mainApp->historyLayout->loadItems();
            mainApp->LoadLayout(mainApp->historyLayout);
            return;
        } else if(opts == 10) {
            // G2 (t_cc2c8dc8): save the CURRENT search/tag query (spec
            // section 1.3). The pure builder derives the record from the
            // live state: SEARCH keeps the normalized wire query, TAG
            // keeps the normalized tag name + picked tag_id (or the
            // "tag:<name>" manual query); the ALL browse has nothing to
            // save. Re-saving an existing search moves it to the top
            // (the store's dedupe) instead of duplicating it. The write
            // is the commit point (explicit user action, UI thread).
            searches::entry se;
            if(!searches::entryFromState(site::siteName(site::activeId()), mode, searchString, searchTag, (long long)time(0), se)) {
                mainApp->CreateShowDialog("save-search", "nothing to save: the 'all' browse is not a query - run a search or tag search first", {"OK"}, true, {}, ui::prepareThemedDialog);
                return;
            }
            // G2 rework (t_fa86478c): recordSave's bool IS the commit
            // outcome - false means searches.json was NOT committed (SD
            // I/O failure) and the record stays in memory for this
            // session only, so the old unconditional "Search saved"
            // dialog claimed persistence that had not happened. The
            // dialog now follows the pure, host-tested decision
            // (searches::saveDialogFor, pinned by tests/searches_test.cpp):
            // success only after a successful commit, an honest
            // session-only message otherwise.
            bool committed = searches::recordSave(se);
            searches::saveDialog sd = searches::saveDialogFor(committed, se);
            mainApp->CreateShowDialog(sd.title, sd.body, {"OK"}, true, {}, ui::prepareThemedDialog);
            return;
        } else if(opts == 11) {
            // G2 (t_cc2c8dc8): saved-searches view - rebuilds itself on
            // entry and opens a saved query through the existing search
            // path; no listing reload happens here, so return before
            // loadPage()
            mainApp->savedSearchesLayout->loadItems();
            mainApp->LoadLayout(mainApp->savedSearchesLayout);
            return;
        }
        loadPage();
    }
    bool MainLayout::getInput(std::string &out) {
        if(!utl::canSwkbd()) {
            PRINTF("ERROR: Can't launch swkbd because applet mempool is depleted...\n");
            mainApp->CreateShowDialog("Not possible in this session","You can't access the softwarekeyboard because your CFW doesn't reserve enough memory for it.\n\nIf you use Atmosphère update to at least 0.9.3 or use titleoverride.\n\nIf you use any other CFW use titleoverride (hold down R while starting a game) or switch to Atmosphère.", {"OK"}, true, {}, ui::prepareThemedDialog);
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
    void MainLayout::onItemSelection() {
        if(this->state != ListState::RESULTS) return;
        const int selected = this->comicMenu->GetSelectedIndex();
        if(this->feedInteraction.nearEnd(selected, (int)this->comics.size(), this->page,
                                         this->maxPage, this->listingGate.busy())) {
            ++this->page;
            this->loadPage();
        }
    }
    void MainLayout::onItemClick() {
        const int selected = this->comicMenu->GetSelectedIndex();
        if(selected < 0 || selected >= (int)this->comics.size()) return;
        if(!this->feedInteraction.tapCard(selected, (int)this->comics.size())) return;
        comic = this->comics[selected];
        mainApp->LoadLayout(mainApp->detailLayout);
        mainApp->detailLayout->showComicDetail();
    }
    void MainLayout::tagSearch() {
        this->mode = model::searchMode::TAG;
        this->page = 1;
        loadPage();
    }
    // G2 (t_cc2c8dc8): open a saved query through the EXISTING search path
    // (spec section 1.3): fill mode/searchString/searchTag exactly as the
    // interactive path does, reset to page 1 and reload the listing on the
    // netq worker. The state comes from the pure searches::stateFromEntry
    // rebuild, whose listingRequestFor round-trip is host-proven
    // (tests/searches_test.cpp). popular is NOT reset: it is a sort hint
    // the interactive path keeps across searches too (the record shape
    // does not carry it - spec section 1.3).
    void MainLayout::openSearchState(const searches::searchState &st) {
        this->mode = st.mode;
        this->searchString = st.searchString;
        searchTag = st.searchTag; // the ui-namespace global the layouts read
        this->page = 1;
        loadPage();
    }
}