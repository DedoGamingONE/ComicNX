#pragma once

#include <pu/Plutonium>
#include "v22_ui_contract.hpp"

#include <functional>
#include <vector>

using namespace pu::ui::elm;

namespace ui {

class FocusRing final : public Element {
public:
    FocusRing(s32 x, s32 y, s32 width, s32 height, pu::ui::Color color);
    PU_SMART_CTOR(FocusRing)

    s32 GetX() override;
    s32 GetY() override;
    s32 GetWidth() override;
    s32 GetHeight() override;
    void SetBounds(s32 x, s32 y, s32 width, s32 height);
    void SetColor(pu::ui::Color color);
    void OnRender(pu::ui::render::Renderer::Ref &drawer, s32 x, s32 y) override;
    void OnInput(u64 keysDown, u64 keysUp, u64 keysHeld,
                 pu::ui::TouchPoint touchPos) override;

private:
    s32 x_;
    s32 y_;
    s32 width_;
    s32 height_;
    pu::ui::Color color_;
};

class OptionsLayout final : public pu::ui::Layout {
public:
    OptionsLayout();
    PU_SMART_CTOR(OptionsLayout)

    void open();
    void refreshTheme();
    void setPopular(bool popular);
    void setOnSelect(std::function<void(designv22::Item)> callback);
    void setOnClose(std::function<void()> callback);
    void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
    designv22::Cursor cursor() const;

private:
    void updateRows();
    void updateTabs();
    void move(designv22::Direction direction);
    void activate();
    void handleTouch(const pu::ui::TouchPoint &point);
    void finishTouch();
    std::vector<designv22::Rect> touchTargets() const;

    designv22::Cursor cursor_;
    std::size_t scrollOffset_ = 0;
    bool popular_ = false;
    std::vector<Rectangle::Ref> rowFills_;
    std::vector<TextBlock::Ref> rowLabels_;
    std::vector<TextBlock::Ref> rowValues_;
    std::vector<FocusRing::Ref> rowRings_;
    std::vector<TextBlock::Ref> tabLabels_;
    std::vector<FocusRing::Ref> tabRings_;
    std::vector<Rectangle::Ref> tabUnderlines_;
    Rectangle::Ref panel_;
    Rectangle::Ref hintBar_;
    TextBlock::Ref title_;
    TextBlock::Ref hintText_;
    std::function<void(designv22::Item)> onSelect_;
    std::function<void()> onClose_;
    bool touchActive_ = false;
    bool touchDragged_ = false;
    pu::ui::TouchPoint touchStart_;
    pu::ui::TouchPoint touchLast_;
    int dragRemainder_ = 0;
};

} // namespace ui
