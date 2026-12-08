#include "HintBar.hpp"
#include "model.hpp"

extern model::theme theme;

using namespace pu::ui::elm;

namespace ui {
    void AddHintBar(pu::ui::Layout &layout, const std::string &hints) {
        // The renderer draws at 1280x720 (see main.cpp), so the bar is anchored
        // to the base screen size, not to Plutonium's 1920x1080 constants
        const s32 barY = (s32)pu::ui::render::BaseScreenHeight - HINT_BAR_HEIGHT;

        auto bar = Rectangle::New(0, barY, (s32)pu::ui::render::BaseScreenWidth, HINT_BAR_HEIGHT, theme.hoverColor);
        auto text = TextBlock::New(0, barY, hints);
        text->SetFont(pu::ui::GetDefaultFont(pu::ui::DefaultFontSize::Small));
        text->SetColor(theme.textColor);
        // HorizontalAlign::Center positions the text in the middle of the layout
        text->SetHorizontalAlign(HorizontalAlign::Center);
        // Vertically center the text inside the bar (the texture height is known
        // now because SetFont re-rendered it)
        text->SetY(barY + (HINT_BAR_HEIGHT - text->GetHeight()) / 2);

        layout.Add(bar);
        layout.Add(text);
    }
}