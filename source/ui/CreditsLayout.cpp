#include "CreditsLayout.hpp"

#include "MainApplication.hpp"
#include "HintBar.hpp"
#include "assets_runtime.hpp"
#include "model.hpp"

#include <algorithm>

extern model::theme theme;

namespace ui {
extern MainApplication *mainApp;

namespace {
    pu::sdl2::Texture loadSlot(const char *slot) {
        return assets_runtime::image(slot);
    }

    void fitImage(pu::ui::elm::Image::Ref &image, pu::sdl2::Texture texture,
                  s32 x, s32 y, s32 maxWidth, s32 maxHeight) {
        if(texture == nullptr) {
            image->SetImage(nullptr);
            return;
        }
        image->SetImage(pu::sdl2::TextureHandle::New(texture));
        const s32 sourceWidth = pu::ui::render::GetTextureWidth(texture);
        const s32 sourceHeight = pu::ui::render::GetTextureHeight(texture);
        if(sourceWidth <= 0 || sourceHeight <= 0) return;
        const float scale = std::min(1.0f, std::min(
            (float)maxWidth / (float)sourceWidth,
            (float)maxHeight / (float)sourceHeight));
        const s32 width = (s32)(sourceWidth * scale);
        const s32 height = (s32)(sourceHeight * scale);
        image->SetWidth(width);
        image->SetHeight(height);
        image->SetX(x + (maxWidth - width) / 2);
        image->SetY(y + (maxHeight - height) / 2);
    }
}

CreditsLayout::CreditsLayout() : pu::ui::Layout() {
    this->SetBackgroundColor(theme.surfaceBg);
    this->SetWidth(pu::ui::render::BaseScreenWidth);
    this->SetHeight(pu::ui::render::BaseScreenHeight);

    this->panel = pu::ui::elm::Rectangle::New(24, 24, 1232, 628, theme.surfacePanel);
    this->Add(this->panel);
    this->title = pu::ui::elm::TextBlock::New(48, 52, "ComicNX credits");
    this->title->SetFont(pu::ui::MakeDefaultFontName(40));
    this->title->SetColor(theme.textPrimary);
    this->Add(this->title);

    this->creator = pu::ui::elm::TextBlock::New(48, 112, "Created by DedoGamingONE");
    this->creator->SetFont(pu::ui::MakeDefaultFontName(27));
    this->creator->SetColor(theme.textSecondary);
    this->Add(this->creator);

    this->prompt = pu::ui::elm::TextBlock::New(48, 200, "PromptFont by Yukari \"Shinmera\" Hafner");
    this->prompt->SetFont(pu::ui::MakeDefaultFontName(27));
    this->prompt->SetColor(theme.textPrimary);
    this->Add(this->prompt);
    this->promptUrl = pu::ui::elm::TextBlock::New(48, 236, "https://shinmera.com/promptfont");
    this->promptUrl->SetFont(pu::ui::MakeDefaultFontName(27));
    this->promptUrl->SetColor(theme.textSecondary);
    this->Add(this->promptUrl);
    this->awesome = pu::ui::elm::TextBlock::New(48, 300, "Font Awesome attribution:");
    this->awesome->SetFont(pu::ui::MakeDefaultFontName(27));
    this->awesome->SetColor(theme.textPrimary);
    this->Add(this->awesome);
    this->awesomeUrl = pu::ui::elm::TextBlock::New(48, 336, "https://fontawesome.com/license/free");
    this->awesomeUrl->SetFont(pu::ui::MakeDefaultFontName(27));
    this->awesomeUrl->SetColor(theme.textSecondary);
    this->Add(this->awesomeUrl);

    this->fallbackTitle = pu::ui::elm::TextBlock::New(500, 280, "ComicNX");
    this->fallbackTitle->SetFont(pu::ui::MakeDefaultFontName(40));
    this->fallbackTitle->SetColor(theme.textPrimary);
    this->fallbackTitle->SetHorizontalAlign(pu::ui::elm::HorizontalAlign::Center);
    this->Add(this->fallbackTitle);

    this->splash = pu::ui::elm::Image::New(500, 95, nullptr);
    this->Add(this->splash);
    this->watermark = pu::ui::elm::Image::New(0, 0, nullptr);
    this->Add(this->watermark);
    this->strip = pu::ui::elm::Image::New(40, 550, nullptr);
    this->Add(this->strip);
    AddHintBar(*this, designui::HintSurface::Credits);
}

void CreditsLayout::applyTheme() {
    this->SetBackgroundColor(theme.surfaceBg);
    this->panel->SetColor(theme.surfacePanel);
    this->title->SetColor(theme.textPrimary);
    this->creator->SetColor(theme.textSecondary);
    this->prompt->SetColor(theme.textPrimary);
    this->promptUrl->SetColor(theme.textSecondary);
    this->awesome->SetColor(theme.textPrimary);
    this->awesomeUrl->SetColor(theme.textSecondary);
    this->fallbackTitle->SetColor(theme.textPrimary);
}

void CreditsLayout::enter() {
    this->explicitVariant = false;
    this->revealVariant = false;
    this->showArt();
}

void CreditsLayout::showArt() {
    const char *slot = this->revealVariant ? "hidden_reveal" :
        (this->explicitVariant ? "credits_splash_explicit" : "credits_splash");
    pu::sdl2::Texture texture = loadSlot(slot);
    fitImage(this->splash, texture, 500, 95, 720, 430);
    this->fallbackTitle->SetText(texture == nullptr ? "ComicNX" : "");

    pu::sdl2::Texture stripTexture = loadSlot("credits_strip");
    fitImage(this->strip, stripTexture, 40, 548, 1200, 96);
    pu::sdl2::Texture watermarkTexture = nullptr;
    if(!this->explicitVariant && !this->revealVariant)
        watermarkTexture = loadSlot("credits_watermark");
    fitImage(this->watermark, watermarkTexture, 1060, 70, 160, 160);
}

void CreditsLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
    (void)Up;
    (void)Held;
    (void)Pos;
    if((Down & HidNpadButton_Plus) || (Down & HidNpadButton_Minus)) {
        mainApp->Close();
        return;
    }
    if(Down & HidNpadButton_B) {
        mainApp->LoadLayout(mainApp->mainLayout);
        return;
    }
    if(Down & HidNpadButton_Y) {
        const bool nextExplicit = !this->explicitVariant;
        const char *slot = nextExplicit ? "credits_splash_explicit" : "credits_splash";
        if(assets_runtime::image(slot) == nullptr) return;
        this->explicitVariant = nextExplicit;
        this->revealVariant = false;
        this->showArt();
        return;
    }
    if(Down & HidNpadButton_A) {
        if(assets_runtime::image("hidden_reveal") == nullptr) return;
        this->revealVariant = true;
        this->showArt();
    }
}

} // namespace ui
