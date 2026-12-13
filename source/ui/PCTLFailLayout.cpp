#include "PCTLFailLayout.hpp"
#include "MainApplication.hpp"
#include "HintBar.hpp"

extern model::theme theme;

using namespace pu::ui::elm;
namespace ui {
    extern MainApplication *mainApp;

    PCTLFailLayout::PCTLFailLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.background);
        // Match the 1280x720 renderer surface (see MainLayout.cpp for details)
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.hoverColor);
        // 556px tall (not 620) so it ends at y=676, above the hint bar
        this->focusRect = Rectangle::New(40, 120, 1200, 556, theme.hoverColor, 20);
        this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/logo.png")));
        this->logo->SetWidth(111);
        this->logo->SetHeight(48);
        this->title = TextBlock::New(600, 30, "Not permitted");
        this->title->SetFont(pu::ui::MakeDefaultFontName(40));
        this->title->SetColor(theme.textColor);
        this->title->SetX(640-(this->title->GetWidth()/2));
        this->errorText = TextBlock::New(600, 625, "Sorry, but you are not permitted to view this content.\nPress B/+ to exit or X to try again!\nSee sdmc:/switch/ComicNX/pctl_debug.log for details.");
        this->errorText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->errorText->SetColor(theme.textColor);
        this->errorText->SetX(640-(this->errorText->GetWidth()/2));
        this->errorText->SetY(360-(this->errorText->GetHeight()/2));
        this->Add(this->topBarRect);
        this->Add(this->focusRect);
        this->Add(this->logo);
        this->Add(this->title);
        this->Add(this->errorText);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, designui::HintSurface::Recovery);
    }
    
    void PCTLFailLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if((Down & HidNpadButton_B) || (Down & HidNpadButton_Plus)) {
            mainApp->Close();
        }
        if(Down & HidNpadButton_X) {
            mainApp->checkPermission();
        }
    }
}