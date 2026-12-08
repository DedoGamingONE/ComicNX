#include "ImageLayout.hpp"
#include "MainApplication.hpp"
#include "HintBar.hpp"

extern model::theme theme;
namespace ui {
    extern model::comic comic;
    extern MainApplication *mainApp;

    ImageLayout::ImageLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.background);
        // Match the 1280x720 renderer surface (see MainLayout.cpp for details)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->image = Image::New(0,0, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
        this->image->SetHorizontalAlign(HorizontalAlign::Center);
        this->image->SetVerticalAlign(VerticalAlign::Center);
        this->pageInfo = TextBlock::New(5, 690, "?/?");
        this->pageInfo->SetHorizontalAlign(HorizontalAlign::Left);
        this->pageInfo->SetVerticalAlign(VerticalAlign::Down);
        this->pageInfo->SetColor(theme.textColor);
        // Small font so the counter fits inside the 44px hint bar; Down-aligned it is
        // drawn at the bottom of the layout, on top of the bar (added after it)
        this->pageInfo->SetFont(pu::ui::GetDefaultFont(pu::ui::DefaultFontSize::Small));
        this->Add(this->image);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, "Up/Down/L/R: page  X: rotate  B: back");
        this->Add(pageInfo);
        this->position = 1;
    }
    void ImageLayout::loadComic() {
        this->position = 1;
        setImage(web::getPath(comic, this->position, false));
    }
    void ImageLayout::loadComicEnd() {
        this->position = comic.pages;
        setImage(web::getPath(comic, this->position, false));
    }
    void ImageLayout::setImage(std::string path) {
        // SetImage takes a texture handle now, not a path (it resets w/h to the texture's natural size)
        this->image->SetImage(pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile(path)));
        this->imgHeight = this->image->GetHeight();
        this->imgWidth = this->image->GetWidth();
        fixLayout();
        this->pageInfo->SetText(std::to_string(position) + "/" + std::to_string(comic.pages));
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
    void ImageLayout::next(){
        if(this->position < comic.pages){
            this->position++;
            setImage(web::getPath(comic, this->position, false));
        } else {
            mainApp->LoadLayout(mainApp->detailLayout);
        }
    }
    void ImageLayout::prev(){
        if(this->position > 1){
            this->position--;
            setImage(web::getPath(comic, this->position, false));
        } else {
            mainApp->LoadLayout(mainApp->detailLayout);
        }
    }
    void ImageLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if(Down & HidNpadButton_B) {
            mainApp->LoadLayout(mainApp->detailLayout);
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
    }
}