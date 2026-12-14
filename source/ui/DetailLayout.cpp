#include "DetailLayout.hpp"
#include "MainApplication.hpp"
#include "ui/theme.hpp"
#include "utl.hpp"
#include "HintBar.hpp"
#include "download_manager.hpp"
#include "site.hpp"
#include "search_path.hpp"
#include "web.hpp"
#include "fs.hpp"
#include "net_queue.hpp"
#include "text_fit.hpp"
#include "history.hpp"
#include "image_slot.hpp"
#include "thumb_policy.hpp"

extern model::theme theme;

// E2 (t_799bba28): real-metric width callback for textfit::fitLineToWidth —
// the 40pt title font, measured with the same TTF routine the renderer uses
// to draw the texture, so the on-device fit is exact (never an estimate).
static int headerTextWidth40(const std::string &s) {
    return (int)pu::ui::render::GetTextWidth(pu::ui::MakeDefaultFontName(40), s);
}

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;
    extern model::tag searchTag;
    extern model::comic comic;

    DetailLayout::DetailLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Match the 1280x720 renderer surface (see MainLayout.cpp for details)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.surfacePanel);
        this->focusRect = Rectangle::New(630, 120, 610, 456, theme.surfacePanelDim, 20);
        this->cover = Image::New(200, 200, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
        this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/logo.png")));
        this->logo->SetWidth(111);
        this->logo->SetHeight(48);
        this->title = TextBlock::New(600, 30, "loading...");
        this->title->SetFont(pu::ui::MakeDefaultFontName(40));
        this->title->SetHorizontalAlign(HorizontalAlign::Center);
        this->title->SetVerticalAlign(VerticalAlign::Up);
        this->title->SetColor(theme.textPrimary);
        // items_height 44 (not 50) so 10 items end at y=570, leaving room for the
        // pages/uploadDate lines and the hint bar below them
        this->tagMenu = Menu::New(640, 130, 590, theme.fillRow, theme.fillRowSelected, 44, 10);
        this->tagMenu->SetFocusRingColor(theme.focusRing);
        this->tagMenu->SetScrollbarColor(theme.textSecondary);
        this->pages = TextBlock::New(640, 578, "loading...");
        this->pages->SetColor(theme.textSecondary);
        this->uploadDate = TextBlock::New(640, 624, "loading...");
        this->uploadDate->SetColor(theme.textSecondary);
        this->Add(this->topBarRect);
        this->Add(this->focusRect);
        this->Add(this->cover);
        this->Add(this->logo);
        this->Add(this->title);
        this->Add(this->tagMenu);
        this->Add(this->pages);
        this->Add(this->uploadDate);
        // issue #6: show the navigation buttons for easier navigation
        // G5 (t_41a1cfee): Y starts the full-gallery download (spec section
        // 4); progress + the failure note show in My Downloads.
        AddHintBar(*this, designui::HintSurface::Detail);
    }

    void DetailLayout::applyTheme() {
        this->SetBackgroundColor(theme.surfaceBg);
        this->topBarRect->SetColor(theme.surfacePanel);
        this->focusRect->SetColor(theme.surfacePanelDim);
        this->title->SetColor(theme.textPrimary);
        this->pages->SetColor(theme.textSecondary);
        this->uploadDate->SetColor(theme.textSecondary);
        this->tagMenu->SetItemsColor(theme.fillRow);
        this->tagMenu->SetItemsFocusColor(theme.fillRowSelected);
        this->tagMenu->SetFocusRingColor(theme.focusRing);
        this->tagMenu->SetScrollbarColor(theme.textSecondary);
        for(auto &item : this->tagMenu->GetItems()) item->SetColor(theme.textPrimary);
        this->tagMenu->ForceReloadItems();
    }
    
    void DetailLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if((Down & HidNpadButton_X) || (Down & HidNpadButton_Right) || (Down & HidNpadButton_ZR) || (Down & HidNpadButton_R)) {
            mainApp->LoadLayout(mainApp->imageLayout);
            mainApp->imageLayout->loadComic();
        }
        if((Down & HidNpadButton_Left) || (Down & HidNpadButton_ZL) || (Down & HidNpadButton_L)) {
            mainApp->LoadLayout(mainApp->imageLayout);
            mainApp->imageLayout->loadComicEnd();
        }
        if(Down & HidNpadButton_Y) {
            // G0 contract (spec section 4, rework card t_5641a061 gap 3):
            // the Y action CONFIRMS before the manifest item is added -
            // accepting inserts the active item through the shared storage
            // layer and starts the scheduler; cancel adds nothing.
            std::string name = comic.name.empty() ? std::string(comic.id) : comic.name;
            if(name.size() > 60) name = name.substr(0, 57) + "...";
            std::string pageText = comic.pages > 0 ? (std::to_string(comic.pages) + " pages")
                                                   : std::string("pages unknown");
            int opts = mainApp->CreateShowDialog("download gallery?",
                "download \"" + name + "\" (" + pageText + ") in full? resumes across launches.",
                {"download", "cancel"}, true, {}, ui::prepareThemedDialog);
            if(opts == 0) {
                // Desired-state insert: the manager replays it across
                // launches and plans the page jobs under the queue-depth
                // cap; an existing item is replaced with fresh retry budgets.
                if(dlmgr::addComic(comic))
                    PRINTF("INFO: download added: %s %s\n", site::siteName((site::SiteId)comic.site), comic.id.c_str());
                else
                    PRINTF("WARN: download not added for comic %s\n", comic.id.c_str());
            }
        }
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->mainLayout);
        }
        // D1 note: B/back stays responsive while the detail fetch or cover
        // download is in flight — both are netq jobs now (RC-1).
    }
    void DetailLayout::showComicDetail() {
        // G1 (t_0e256f48): recording a gallery open is a commit point -
        // write-through to history.json (UI thread, explicit user action;
        // the (site, id) dedupe moves re-opens to the top instead of
        // duplicating; an empty comic id records nothing)
        history::recordOpen(comic);
        this->tagMenu->SetCooldownEnabled(true);
        this->tagMenu->SetSelectedIndex(0);
        PRINTF("INFO: setting local comic...\n");
        // D1 (RC-1): the detail fetch and the cover download are netq jobs
        // now — this renders the list-derived data IMMEDIATELY and enriches
        // when the worker delivers. A failed fetch degrades to the list data
        // (the old behavior) instead of blocking the UI thread for minutes.
        this->detailPending = false;
        this->coverPending = false;
        this->refreshTexts();
        // Card t_036c9bb4: a detail open starts a new-target load, so the
        // cover slot is BLANKed first (the pinned image_slot decision): the
        // previously viewed cover is never visible while the new one loads.
        // The placeholder stays until the async cover lands (cache hit loads
        // synchronously in enqueueCover - a local FS probe, no network).
        this->blankCoverSlot();
        this->rebuildTagMenu();
        // v2 list items carry no title.pretty/upload_date/tags/per-page
        // extensions - lazy-fetch the gallery detail on open (contract C11
        // change #4). Skipped when the comic is already enriched (mediaFType
        // is filled beyond the list mapper's size-1 thumbnail entry);
        // e-hentai comics carry everything the lo-fi listing gave them and
        // have no detail endpoint, so no job is enqueued for them.
        if(comic.mediaFType.size() <= 1 && comic.site == (int)site::SITE_NHENTAI && !comic.id.empty()) {
            this->detailPending = true;
            this->detailSeq = netq::enqueueDetail(comic);
        }
        // cover: cache hit -> load now; otherwise enqueue (when the cover
        // path only becomes known after the detail fetch, the DETAIL branch
        // re-invokes this)
        this->enqueueCover();
    }
    // Rework card t_5641a061 gap 2 (spec section 4: "a completed download
    // opens fully offline"): the CACHE-ONLY open path for a completed
    // gallery. Same UI state as showComicDetail, but NOTHING is enqueued:
    // no detail fetch, no cover download - the manifest rebuild carries no
    // coverPath/thumb, so no network cover source exists anyway, and the
    // lazy nhentai enrichment is skipped. The reader's page path is
    // cache-probe-first by construction, so a completed gallery opens
    // end-to-end with zero network requests.
    void DetailLayout::showCachedComicDetail() {
        // history recording is a local commit point, not network (G1)
        history::recordOpen(comic);
        this->tagMenu->SetCooldownEnabled(true);
        this->tagMenu->SetSelectedIndex(0);
        PRINTF("INFO: setting cached comic (zero network)...\n");
        this->detailPending = false;
        this->coverPending = false; // no job will ever arrive for this open
        this->refreshTexts();
        // Card t_036c9bb4: the cached open is also a new-target load start -
        // blank the cover slot through the same pinned decision.
        this->blankCoverSlot();
        this->rebuildTagMenu();
        // cached-cover probes ONLY (local FS, zero network): the cover slot
        // (from an earlier online visit), then the page-1 thumb slot, then
        // the page-1 slot itself (a completed download always has page 1 -
        // mirrors the legacy first-page-as-cover fallback)
        std::string dir = std::string("sdmc:/switch/ComicNX/comics/") +
                          site::siteDir((site::SiteId)comic.site) + "/" + comic.id + "/";
        std::string cached = site::eh::findCachedPath(dir, "cover", fs::imageCacheFilePresent);
        if(cached.empty())
            cached = site::eh::findCachedPath(dir, "1t", fs::imageCacheFilePresent);
        if(cached.empty())
            cached = site::eh::findCachedPath(dir, "1", fs::imageCacheFilePresent);
        if(!cached.empty())
            this->setCoverImage(cached);
    }
    // D1: text fields from whatever is known RIGHT NOW (list data or a
    // previous enrichment) - never blocks, never waits for the network.
    void DetailLayout::refreshTexts() {
        // E2 (t_799bba28): comic names are unbounded user data — the same
        // mid-word clipping the listing header had (device report v1.3.1).
        // Fit to the logo-clear band before rendering; the SetX below
        // re-centers on the FITTED text (a no-op under HorizontalAlign::
        // Center, kept as the no-parent-container fallback).
        const std::string raw_title = comic.name.empty() ? std::string("loading...") : comic.name;
        // F1 (t_8ab9a1fa): protected-fit (identical to the E2 fit unless the
        // line carries an atomic bracket token - then the token survives).
        this->title->SetText(textfit::fitLineWithProtected(raw_title, textfit::HEADER_BAND_WIDTH, &headerTextWidth40));
        // TextBlock has no GetTextWidth anymore; measure via the render namespace with the block's font
        this->title->SetX(640-(pu::ui::render::GetTextWidth(pu::ui::MakeDefaultFontName(40), this->title->GetText())/2));
        this->pages->SetText(comic.pages > 0 ? (std::to_string(comic.pages) + " pages") : std::string("pages unknown"));
        // list items have no upload_date; tolerate the unknown case
        if(comic.timestamp != 0)
            this->uploadDate->SetText(utl::getRelativeTime(comic.timestamp));
        else
            this->uploadDate->SetText("upload date unknown");
    }
    void DetailLayout::rebuildTagMenu() {
        this->tagMenu->ClearItems();
        for(auto tag: comic.tags) {
            MenuItem::Ref item = MenuItem::New(tag.name);
            item->SetColor(theme.textPrimary);
            item->AddOnKey(std::bind(&DetailLayout::onItemClick, this));
            this->tagMenu->AddItem(item);
        }
    }
    // D1: cover resolution WITHOUT blocking I/O: cache hits load directly
    // (local FS probe), misses become netq image jobs. Cover sources, in
    // order: v2 detail coverPath (THUMB CDN hosts), the e-hentai listing
    // cover URL (ehgt.org, no resolution needed), then the legacy
    // first-page-as-cover fallback (needs the detail-filled mediaFType).
    void DetailLayout::enqueueCover() {
        if(this->coverPending)
            return; // one cover job per open
        std::string dir = std::string("sdmc:/switch/ComicNX/comics/") +
                          site::siteDir((site::SiteId)comic.site) + "/" + comic.id + "/";
        if(!comic.coverPath.empty()) {
            std::string cached = web::findCachedCover(comic);
            if(!cached.empty()) {
                this->setCoverImage(cached);
                return;
            }
            fs::mkpath(dir);
            std::string local = dir + "cover" + fs::getSuffix((int)searchpath::getFtype(comic.coverPath));
            this->coverPending = true;
            this->coverSeq = netq::enqueueImageDownload(searchpath::nhentaiThumbUrl(comic.coverPath), local, (site::SiteId)comic.site);
            return;
        }
        if(!comic.thumb.empty()) {
            std::string local = dir + "cover" + site::eh::extFromUrl(comic.thumb);
            if(fs::imageCacheFilePresent(local)) {
                this->setCoverImage(local);
                return;
            }
            fs::mkpath(dir);
            this->coverPending = true;
            this->coverSeq = netq::enqueueImageDownload(comic.thumb, local, (site::SiteId)comic.site);
            return;
        }
        if(!comic.mediaId.empty() && comic.mediaFType.size() > 1) {
            // legacy fallback: first page as cover (resolution chain)
            this->coverPending = true;
            this->coverSeq = netq::enqueueImageResolve(comic, 1, false);
            return;
        }
        // no cover source yet (e.g. nhentai list item before its detail
        // lands): the placeholder stays; the DETAIL branch re-invokes this
    }
    void DetailLayout::setCoverImage(const std::string &path) {
        this->cover->SetImage(pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile(path)));
        // Cap the cover to the area above the hint bar (y 120..676) and center it there
        if(this->cover->GetWidth() > 556) {
            this->cover->SetHeight((cover->GetHeight()*556)/this->cover->GetWidth());
            this->cover->SetWidth(556);
        }
        if(this->cover->GetHeight() > 556) {
            this->cover->SetWidth((this->cover->GetWidth()*556)/this->cover->GetHeight());
            this->cover->SetHeight(556);
        }
        this->cover->SetX(340-(cover->GetWidth()/2));
        this->cover->SetY(398-(cover->GetHeight()/2));
    }
    // Card t_036c9bb4: the stale-frame guard. Opening a detail (online or
    // cached) starts a new-target load: the pinned image_slot decision
    // BLANKs the cover slot with the fixed romfs placeholder, so the
    // previously viewed cover is never visible while the new one loads.
    // The placeholder IS the blank (a constant image, never a stale
    // frame); the real cover is applied only on a successful load
    // (onNetResult's success path). SetImage takes a texture handle now,
    // not a path.
    void DetailLayout::blankCoverSlot() {
        if(imageslot::decide(imageslot::Screen::DETAIL, imageslot::Event::LOAD_START_NEW) == imageslot::SlotOp::BLANK)
            this->cover->SetImage(pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
    }
    // D1: netq completion entry (MainApplication::pumpNet, once per frame).
    void DetailLayout::onNetResult(const netq::Result &res) {
        if(res.kind == netq::JobKind::DETAIL) {
            if(!this->detailPending || res.seq != this->detailSeq)
                return; // stale or not ours
            this->detailPending = false;
            if(res.ok) {
                // merge the worker-side enrichment into the global comic
                // (detail wins where present; list data stays as fallback)
                searchpath::mergeComicDetail(comic, res.comic);
                this->refreshTexts();
                this->rebuildTagMenu();
            } else {
                // degrade: keep the list-derived data (old failure behavior)
                PRINTF("INFO: detail fetch degraded for %s (keeping list data)\n", comic.id.c_str());
            }
            // the cover path may have just become known
            this->enqueueCover();
            return;
        }
        if((res.kind == netq::JobKind::IMG_DOWNLOAD || res.kind == netq::JobKind::IMG_RESOLVE) &&
           this->coverPending) {
            bool sequenceMatches = res.seq == this->coverSeq;
            bool imageFileValid = !res.path.empty() && fs::imageCacheFilePresent(res.path);
            bool apply = thumbpolicy::shouldApplyImageResult(this->coverPending,
                                                              sequenceMatches,
                                                              res.ok,
                                                              imageFileValid);
            if(sequenceMatches)
                this->coverPending = false;
            if(apply)
                this->setCoverImage(res.path);
            return;
        }
    }
    void DetailLayout::onItemClick() {
        model::tag tag = comic.tags[this->tagMenu->GetSelectedIndex()];
        PRINTF("INFO: clicked on %s\n", tag.name.c_str());
        int opts = mainApp->CreateShowDialog("search Tag?" , "do you really want to search for: " + tag.name, {"OK", "Cancel"}, true, {}, ui::prepareThemedDialog);
        if(opts == 0) {
            PRINTF("INFO: searching for tag: %s: %d\n", tag.name.c_str(), tag.id);
            mainApp->LoadLayout(mainApp->mainLayout);
            if(!(searchTag==tag)) {
                searchTag = tag;
                mainApp->mainLayout->tagSearch();
            }
        }
    }
}