#include "ImageLayout.hpp"
#include "MainApplication.hpp"
#include "HintBar.hpp"
#include "net_queue.hpp"
#include "reader_prefetch.hpp"
#include "web.hpp"
#include "image_slot.hpp"
#include "image_decode.hpp"
#include <pu/ui/render/render_SDL2.hpp>
#include <SDL2/SDL.h>

extern model::theme theme;
namespace ui {
    extern model::comic comic;
    extern MainApplication *mainApp;

    ImageLayout::ImageLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.surfaceBg);
        // Match the 1280x720 renderer surface (see MainLayout.cpp for details)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->image = Image::New(0,0, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
        this->image->SetHorizontalAlign(HorizontalAlign::Center);
        this->image->SetVerticalAlign(VerticalAlign::Center);
        this->pageInfo = TextBlock::New(5, 690, "?/?");
        this->pageInfo->SetHorizontalAlign(HorizontalAlign::Left);
        this->pageInfo->SetVerticalAlign(VerticalAlign::Down);
        this->pageInfo->SetColor(theme.textSecondary);
        // Small font so the counter fits inside the 44px hint bar; Down-aligned it is
        // drawn at the bottom of the layout, on top of the bar (added after it)
        this->pageInfo->SetFont(pu::ui::GetDefaultFont(pu::ui::DefaultFontSize::Small));
        this->Add(this->image);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, designui::HintSurface::Reader);
        this->Add(pageInfo);
        this->position = 1;
    }
    void ImageLayout::applyTheme() {
        this->SetBackgroundColor(theme.surfaceBg);
        this->pageInfo->SetColor(theme.textSecondary);
    }
    // D1 (RC-1): page resolve+download is a netq job now. E-hentai page URLs
    // need a token-resolution chain (gallery-grid + show-page GETs, paced
    // ~1 s apart - up to ~66 requests for a long gallery), which used to
    // block the input/render thread for MINUTES on a slow network. The job
    // is cache-first: a previously cached page comes back with zero network.
    void ImageLayout::requestPage() {
        ++this->decodeToken; // invalidate any prior page's pending decode
        this->pagePending = true;
        this->pageInfo->SetText(std::to_string(this->position) + "/" + std::to_string(comic.pages) + "  loading...");
        const std::vector<int> prefetchPages = this->prefetchSession.pagesAhead(
            this->position, comic.pages,
            [](int page) { return !web::findCachedPage(comic, page).empty(); });
        this->pageSeq = netq::enqueueReaderPage(comic, this->position, prefetchPages);
    }
    void ImageLayout::retargetPrefetch() {
        if(!this->readerActive || !this->prefetchSession.ready())
            return;
        const std::vector<int> pages = this->prefetchSession.pagesAhead(
            this->position, comic.pages,
            [](int page) { return !web::findCachedPage(comic, page).empty(); });
        netq::retargetReaderPrefetch(comic, pages);
    }
    void ImageLayout::leaveReader() {
        ++this->decodeToken;
        this->readerActive = false;
        this->pagePending = false;
        this->prefetchSession.begin();
        netq::cancelReaderPrefetch();
    }
    void ImageLayout::loadComic() {
        this->readerActive = true;
        this->prefetchSession.begin();
        netq::cancelReaderPrefetch();
        this->position = 1;
        this->blankPageSlot();
        this->requestPage();
    }
    void ImageLayout::loadComicEnd() {
        this->readerActive = true;
        this->prefetchSession.begin();
        netq::cancelReaderPrefetch();
        this->position = comic.pages;
        this->blankPageSlot();
        this->requestPage();
    }
    // D1: netq completion entry (MainApplication::pumpNet, once per frame).
    // Card t_036c9bb4: the pinned image_slot decision applies the image
    // ONLY on a successful, seq-matched result (APPLY); a failure
    // HOLD_BLANKs the slot and the RC-2 retry hint below covers it. The
    // "previously displayed page stays up" window now only exists for page
    // turns inside the SAME gallery: a new comic open blanks the slot up
    // front (blankPageSlot), so a stale frame from a previously viewed
    // gallery is never visible.
    void ImageLayout::onNetResult(const netq::Result &res) {
        if(res.kind != netq::JobKind::IMG_RESOLVE)
            return;
        if(!this->readerActive || !this->pagePending || res.seq != this->pageSeq)
            return; // stale page turn (user already moved on)
        this->pagePending = false;
        if(res.ok && !res.path.empty()) {
            this->setImage(res.path);
            if(!this->prefetchSession.ready()) {
                this->prefetchSession.markFirstPageLoaded();
                this->retargetPrefetch();
            }
        } else {
            // explicit failure (RC-2): visible retry hint, never a silent stall
            this->pageInfo->SetText(std::to_string(this->position) + "/" + std::to_string(comic.pages) + "  failed - page again to retry");
        }
    }
    void ImageLayout::setImage(std::string path) {
        // Decode on the bounded worker; texture creation remains on the
        // render thread. A newer page turn invalidates older completions.
        ++this->decodeToken;
        if(!imageworker::request(path, this->decodeToken))
            this->pageInfo->SetText(std::to_string(position) + "/" + std::to_string(comic.pages) + "  decode queue full");
    }
    void ImageLayout::pumpDecoded() {
        imageworker::Decoded decoded;
        while(imageworker::poll(decoded)) {
            if(decoded.token != this->decodeToken || !this->readerActive) {
                if(decoded.surface) SDL_FreeSurface(decoded.surface);
                continue;
            }
            // ConvertToTexture consumes/frees the SDL_Surface and invokes
            // SDL_CreateTextureFromSurface only on this render-thread pump.
            pu::sdl2::Texture texture = pu::ui::render::ConvertToTexture(decoded.surface);
            if(texture == nullptr) continue;
            this->image->SetImage(pu::sdl2::TextureHandle::New(texture));
            this->imgHeight = this->image->GetHeight();
            this->imgWidth = this->image->GetWidth();
            fixLayout();
            this->pageInfo->SetText(std::to_string(position) + "/" + std::to_string(comic.pages));
        }
    }
    void ImageLayout::fixLayout() {
        this->image->SetWidth(imgWidth);
        this->image->SetHeight(imgHeight);
        s32 aWSpace = this->wSpace;
        s32 aHSpace = this->hSpace;
        if(isFlipped) {
            aWSpace = this->hSpace;
            aHSpace = this->wSpace;
        }
        if(this->image->GetWidth() > aWSpace) {
            this->image->SetHeight((image->GetHeight()*aWSpace)/this->image->GetWidth());
            this->image->SetWidth(aWSpace);
        }
        if(this->image->GetHeight() > aHSpace) {
            this->image->SetWidth((this->image->GetWidth()*aHSpace)/this->image->GetHeight());
            this->image->SetHeight(aHSpace);
        }

    }
    // Card t_036c9bb4: the stale-frame guard. Opening the reader for a
    // (possibly different) gallery starts a new-target load: the pinned
    // decision (image_slot) BLANKs the page slot BEFORE the page job is
    // enqueued, so the previously viewed image is never visible while the
    // new page resolves. The blank is a null texture handle - Image's own
    // null guard draws nothing (the same null-slot pattern the D1
    // null-icon guard uses for listing rows). Page turns are untouched:
    // the pinned decision KEEPs the current page for sequential loads
    // inside the same gallery.
    void ImageLayout::blankPageSlot() {
        if(imageslot::decide(imageslot::Screen::READER, imageslot::Event::LOAD_START_NEW) == imageslot::SlotOp::BLANK)
            this->image->SetImage(nullptr);
    }
    void ImageLayout::next(){
        if(!this->readerActive)
            return;
        if(this->position < comic.pages){
            this->position++;
            this->requestPage();
        } else {
            this->leaveReader();
            mainApp->LoadLayout(mainApp->detailLayout);
        }
    }
    void ImageLayout::prev(){
        if(!this->readerActive)
            return;
        if(this->position > 1){
            this->position--;
            this->requestPage();
        } else {
            this->leaveReader();
            mainApp->LoadLayout(mainApp->detailLayout);
        }
    }
    void ImageLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if(Down & HidNpadButton_B) {
            this->leaveReader();
            mainApp->LoadLayout(mainApp->detailLayout);
            return;
        }
        if(Down & HidNpadButton_X) {
            if(isFlipped) {
                this->image->SetRotationAngle(0);
                isFlipped = false;
            } else {
                this->image->SetRotationAngle(90);
                isFlipped = true;
            }
            fixLayout();
        }
        if((Down & HidNpadButton_Right) || (Down & HidNpadButton_ZR) || (Down & HidNpadButton_R) || (Down & HidNpadButton_Down)) {
            this->next();
        }
        if((Down & HidNpadButton_Left) || (Down & HidNpadButton_ZL) || (Down & HidNpadButton_L) || (Down & HidNpadButton_Up)) {
            this->prev();
        }
        // D1 note: B/back and every page key stay responsive while a page
        // resolves on the worker (RC-1) — input never waits on the network.
    }
}