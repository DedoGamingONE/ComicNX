#pragma once

#include <pu/Plutonium>

namespace ui {

class CreditsLayout : public pu::ui::Layout {
public:
    CreditsLayout();
    PU_SMART_CTOR(CreditsLayout)
    void enter();
    void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);

private:
    void showArt();
    pu::ui::elm::Image::Ref splash;
    pu::ui::elm::Image::Ref watermark;
    pu::ui::elm::Image::Ref strip;
    pu::ui::elm::TextBlock::Ref fallbackTitle;
    bool explicitVariant = false;
    bool revealVariant = false;
};

} // namespace ui
