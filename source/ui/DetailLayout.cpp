#include "DetailLayout.hpp"
#include "MainApplication.hpp"
#include "utl.hpp"
#include "HintBar.hpp"

extern model::theme theme;

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;
    extern model::tag searchTag;
    extern model::comic comic;

    DetailLayout::DetailLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.background);
        // Match the 1280x720 renderer surface (see MainLayout.cpp for details)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.hoverColor);
        // 556px tall (not 620) so it ends at y=676, above the hint bar
        this->focusRect = Rectangle::New(40, 120, 1200, 556, theme.hoverColor, 20);
        this->cover = Image::New(200, 200, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
        this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/logo.png")));
        this->logo->SetWidth(111);
        this->logo->SetHeight(48);
        this->title = TextBlock::New(600, 30, "loading...");
        this->title->SetFont(pu::ui::MakeDefaultFontName(40));
        this->title->SetHorizontalAlign(HorizontalAlign::Center);
        this->title->SetVerticalAlign(VerticalAlign::Up);
        this->title->SetColor(theme.textColor);
        // The new Menu takes item + focus colors explicitly in its constructor; the old
        // code set the item color to theme.tagBg after construction and left Plutonium's
        // default focus color ({40, 40, 40, 255}) in place
        // items_height 44 (not 50) so 10 items end at y=570, leaving room for the
        // pages/uploadDate lines and the hint bar below them
        this->tagMenu = Menu::New(640, 130, 590, theme.tagBg, pu::ui::Color(40, 40, 40, 0xFF), 44, 10);
        this->pages = TextBlock::New(640, 578, "loading...");
        this->pages->SetColor(theme.textColor);
        this->uploadDate = TextBlock::New(640, 624, "loading...");
        this->uploadDate->SetColor(theme.textColor);
        this->Add(this->topBarRect);
        this->Add(this->focusRect);
        this->Add(this->cover);
        this->Add(this->logo);
        this->Add(this->title);
        this->Add(this->tagMenu);
        this->Add(this->pages);
        this->Add(this->uploadDate);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, "R/X: read  L: read from end  A: tag search  B: back");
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
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->mainLayout);
        }
    }
    void DetailLayout::showComicDetail() {
        this->tagMenu->SetCooldownEnabled(true);
        this->tagMenu->SetSelectedIndex(0);
        PRINTF("INFO: setting local comic...\n");
        // v2 list items carry no title.pretty/upload_date/tags/per-page
        // extensions - lazy-fetch the gallery detail on open (contract C11
        // change #4). Skipped when the comic is already enriched (mediaFType
        // is filled beyond the list mapper's size-1 thumbnail entry); a failed
        // fetch simply retries on the next open and the UI degrades gracefully.
        if(comic.mediaFType.size() <= 1)
            web::fetchComicDetail(comic);
        this->title->SetText(comic.name);
        // SetImage takes a texture handle now, not a path. The cover comes
        // from the v2 detail endpoint (thumb-CDN hosts); falls back to the
        // first page when no cover path is known.
        this->cover->SetImage(pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile(web::getCoverPath(comic))));
        this->tagMenu->ClearItems();
        for(auto tag: comic.tags) {
            MenuItem::Ref item = MenuItem::New(tag.name);
            item->SetColor(theme.textColor);
            if(searchTag==tag) item->SetColor(theme.background);
            item->AddOnKey(std::bind(&DetailLayout::onItemClick, this));
            this->tagMenu->AddItem(item);
        }
        this->pages->SetText(std::to_string(comic.pages) + " pages");
        // list items have no upload_date; tolerate the unknown case
        if(comic.timestamp != 0)
            this->uploadDate->SetText(utl::getRelativeTime(comic.timestamp));
        else
            this->uploadDate->SetText("upload date unknown");
        // TextBlock has no GetTextWidth anymore; measure via the render namespace with the block's font
        this->title->SetX(640-(pu::ui::render::GetTextWidth(pu::ui::MakeDefaultFontName(40), this->title->GetText())/2));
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
    void DetailLayout::onItemClick() {
        model::tag tag = comic.tags[this->tagMenu->GetSelectedIndex()];
        PRINTF("INFO: clicked on %s\n", tag.name.c_str());
        int opts = mainApp->CreateShowDialog("search Tag?" , "do you really want to search for: " + tag.name, {"OK", "Cancel"}, true);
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