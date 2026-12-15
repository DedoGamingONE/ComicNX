#include "OptionsLayout.hpp"

#include "model.hpp"
#include "settings_store.hpp"

#include <algorithm>

extern model::theme theme;

namespace ui {
namespace {
constexpr int kPanelX = 64;
constexpr int kPanelY = 104;
constexpr int kPanelWidth = 1152;
constexpr int kPanelHeight = 552;
constexpr int kTabX = 88;
constexpr int kTabY = 176;
constexpr int kTabWidth = 360;
constexpr int kTabHeight = 52;
constexpr int kTabGap = 12;
constexpr int kListX = 88;
constexpr int kListY = 248;
constexpr int kListWidth = 1104;
constexpr int kRowHeight = 56;
constexpr int kRowGap = 8;
constexpr int kVisibleRows = 5;
constexpr int kRowPitch = kRowHeight + kRowGap;
constexpr int kFocusInset = 4;
constexpr int kFocusStroke = 3;

pu::ui::Color rowFill(const bool focused) {
    return focused ? theme.fillRowSelected : theme.fillRow;
}

std::size_t tabIndex(const designv22::Tab tab) {
    switch(tab) {
        case designv22::Tab::Preferences: return 1;
        case designv22::Tab::Library: return 2;
        case designv22::Tab::Browse:
        default: return 0;
    }
}

}

FocusRing::FocusRing(const s32 x, const s32 y, const s32 width, const s32 height,
                     const pu::ui::Color color)
    : x_(x), y_(y), width_(width), height_(height), color_(color) {}

s32 FocusRing::GetX() { return x_; }
s32 FocusRing::GetY() { return y_; }
s32 FocusRing::GetWidth() { return width_; }
s32 FocusRing::GetHeight() { return height_; }

void FocusRing::SetBounds(const s32 x, const s32 y, const s32 width, const s32 height) {
    x_ = x;
    y_ = y;
    width_ = width;
    height_ = height;
}

void FocusRing::SetColor(const pu::ui::Color color) {
    color_ = color;
}

void FocusRing::OnRender(pu::ui::render::Renderer::Ref &drawer, const s32 x, const s32 y) {
    for(s32 stroke = 0; stroke < kFocusStroke; ++stroke) {
        const s32 inset = kFocusInset + stroke;
        const s32 width = width_ - inset * 2;
        const s32 height = height_ - inset * 2;
        if(width <= 0 || height <= 0) return;
        drawer->RenderRoundedRectangle(color_, x + inset, y + inset, width, height,
                                       10 - stroke);
    }
}

void FocusRing::OnInput(u64 keysDown, u64 keysUp, u64 keysHeld,
                        pu::ui::TouchPoint touchPos) {
    (void)keysDown;
    (void)keysUp;
    (void)keysHeld;
    (void)touchPos;
}

OptionsLayout::OptionsLayout() : pu::ui::Layout() {
    this->SetWidth(pu::ui::render::BaseScreenWidth);
    this->SetHeight(pu::ui::render::BaseScreenHeight);
    this->SetOnInput(std::bind(&OptionsLayout::onInput, this, std::placeholders::_1,
        std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
    this->SetBackgroundColor(theme.surfaceBg);

    this->panel_ = Rectangle::New(kPanelX, kPanelY, kPanelWidth, kPanelHeight,
                                  theme.surfacePanel, 20);
    this->Add(this->panel_);

    this->title_ = TextBlock::New(88, 120, "Options");
    this->title_->SetFont(pu::ui::MakeDefaultFontName(40));
    this->title_->SetColor(theme.textPrimary);
    this->Add(this->title_);

    const char *tabNames[] = {"Browse", "Preferences", "Library"};
    for(std::size_t i = 0; i < 3; ++i) {
        const int x = kTabX + static_cast<int>(i) * (kTabWidth + kTabGap);
        auto tab = TextBlock::New(x, kTabY + 8, tabNames[i]);
        tab->SetFont(pu::ui::MakeDefaultFontName(27));
        tab->SetColor(theme.textSecondary);
        const int textWidth = static_cast<int>(pu::ui::render::GetTextWidth(
            pu::ui::MakeDefaultFontName(27), tabNames[i]));
        tab->SetX(x + (kTabWidth - textWidth) / 2);
        this->tabLabels_.push_back(tab);
        this->Add(tab);

        auto underline = Rectangle::New(x, kTabY + kTabHeight - 4,
                                        kTabWidth, 4, theme.accent);
        underline->SetVisible(false);
        this->tabUnderlines_.push_back(underline);
        this->Add(underline);

        auto ring = FocusRing::New(x, kTabY, kTabWidth, kTabHeight, theme.focusRing);
        ring->SetVisible(false);
        this->tabRings_.push_back(ring);
        this->Add(ring);
    }

    for(int row = 0; row < kVisibleRows; ++row) {
        const int y = kListY + row * kRowPitch;
        auto fill = Rectangle::New(kListX, y, kListWidth, kRowHeight, theme.fillRow, 12);
        auto label = TextBlock::New(kListX + 24, y + 12, "");
        label->SetFont(pu::ui::MakeDefaultFontName(27));
        label->SetColor(theme.textPrimary);
        auto value = TextBlock::New(kListX + 24, y + 12, "");
        value->SetFont(pu::ui::MakeDefaultFontName(27));
        value->SetColor(theme.textSecondary);
        auto ring = FocusRing::New(kListX, y, kListWidth, kRowHeight, theme.focusRing);
        ring->SetVisible(false);
        rowFills_.push_back(fill);
        rowLabels_.push_back(label);
        rowValues_.push_back(value);
        rowRings_.push_back(ring);
        this->Add(fill);
        this->Add(label);
        this->Add(value);
        this->Add(ring);
    }

    const int hintY = static_cast<int>(pu::ui::render::BaseScreenHeight) - 44;
    this->hintBar_ = Rectangle::New(0, hintY, pu::ui::render::BaseScreenWidth, 44,
                                    theme.surfacePanel);
    this->Add(this->hintBar_);
    const std::string hint = "Up/Down: option, Left/Right: category, A: select, B: close";
    this->hintText_ = TextBlock::New(0, hintY + 9, hint);
    this->hintText_->SetFont(pu::ui::MakeDefaultFontName(20));
    this->hintText_->SetColor(theme.textSecondary);
    const int hintWidth = static_cast<int>(pu::ui::render::GetTextWidth(
        pu::ui::MakeDefaultFontName(20), hint));
    this->hintText_->SetX((static_cast<int>(pu::ui::render::BaseScreenWidth) - hintWidth) / 2);
    this->Add(this->hintText_);

    this->open();
}

void OptionsLayout::open() {
    cursor_ = designv22::initialCursor();
    scrollOffset_ = 0;
    touchActive_ = false;
    touchDragged_ = false;
    updateTabs();
    updateRows();
}

void OptionsLayout::refreshTheme() {
    this->SetBackgroundColor(theme.surfaceBg);
    panel_->SetColor(theme.surfacePanel);
    title_->SetColor(theme.textPrimary);
    hintBar_->SetColor(theme.surfacePanel);
    hintText_->SetColor(theme.textSecondary);
    for(auto &tab : tabLabels_)
        tab->SetColor(theme.textSecondary);
    for(auto &underline : tabUnderlines_)
        underline->SetColor(theme.accent);
    for(auto &ring : tabRings_)
        ring->SetColor(theme.focusRing);
    for(auto &fill : rowFills_)
        fill->SetColor(theme.fillRow);
    for(auto &label : rowLabels_)
        label->SetColor(theme.textPrimary);
    for(auto &value : rowValues_)
        value->SetColor(theme.textSecondary);
    for(auto &ring : rowRings_)
        ring->SetColor(theme.focusRing);
    updateTabs();
    updateRows();
}

void OptionsLayout::setOnSelect(std::function<void(designv22::Item)> callback) {
    onSelect_ = callback;
}

void OptionsLayout::setPopular(const bool popular) {
    popular_ = popular;
    updateRows();
}

void OptionsLayout::setOnClose(std::function<void()> callback) {
    onClose_ = callback;
}

void OptionsLayout::onInput(const u64 Down, const u64 Up, const u64 Held,
                            const pu::ui::TouchPoint Pos) {
    (void)Up;
    (void)Held;
    if(Down & HidNpadButton_B) {
        if(onClose_) onClose_();
        return;
    }
    if(Down & HidNpadButton_Up) move(designv22::Direction::Up);
    else if(Down & HidNpadButton_Down) move(designv22::Direction::Down);
    else if(Down & HidNpadButton_Left) move(designv22::Direction::Left);
    else if(Down & HidNpadButton_Right) move(designv22::Direction::Right);
    else if(Down & HidNpadButton_A) activate();
    handleTouch(Pos);
}

designv22::Cursor OptionsLayout::cursor() const {
    return cursor_;
}

void OptionsLayout::updateTabs() {
    const std::size_t active = tabIndex(cursor_.tab);
    for(std::size_t i = 0; i < tabLabels_.size(); ++i) {
        const bool selected = i == active;
        tabLabels_[i]->SetColor(selected ? theme.textPrimary : theme.textSecondary);
        tabUnderlines_[i]->SetVisible(selected);
        tabRings_[i]->SetColor(theme.focusRing);
        tabRings_[i]->SetVisible(selected);
    }
}

void OptionsLayout::updateRows() {
    const auto &tabItems = designv22::items(cursor_.tab);
    const std::size_t maximumOffset = tabItems.size() > kVisibleRows
        ? tabItems.size() - kVisibleRows : 0;
    scrollOffset_ = std::min(scrollOffset_, maximumOffset);
    if(cursor_.row < scrollOffset_)
        scrollOffset_ = cursor_.row;
    if(cursor_.row >= scrollOffset_ + kVisibleRows)
        scrollOffset_ = cursor_.row - (kVisibleRows - 1);
    scrollOffset_ = std::min(scrollOffset_, maximumOffset);

    const std::string themeName = settingsstore::themeName();
    for(std::size_t slot = 0; slot < rowFills_.size(); ++slot) {
        const std::size_t itemIndex = scrollOffset_ + slot;
        const bool visible = itemIndex < tabItems.size();
        const bool focused = visible && itemIndex == cursor_.row;
        rowFills_[slot]->SetVisible(visible);
        rowLabels_[slot]->SetVisible(visible);
        rowValues_[slot]->SetVisible(visible);
        rowRings_[slot]->SetVisible(focused);
        if(!visible) continue;

        const int y = kListY + static_cast<int>(slot) * kRowPitch;
        rowFills_[slot]->SetY(y);
        rowFills_[slot]->SetColor(rowFill(focused));
        rowLabels_[slot]->SetY(y + 12);
        rowLabels_[slot]->SetText(designv22::itemLabel(tabItems[itemIndex]));
        rowValues_[slot]->SetY(y + 12);
        std::string value = designv22::itemValue(tabItems[itemIndex], popular_,
            settingsstore::hideAiGenerated(), settingsstore::englishOnly(), themeName);
        if(tabItems[itemIndex] == designv22::Item::LeftHandedToggle)
            value = settingsstore::leftHanded() ? "On" : "Off";
        rowValues_[slot]->SetText(value);
        if(value.empty()) {
            rowValues_[slot]->SetVisible(false);
        } else {
            rowValues_[slot]->SetVisible(true);
            const int textWidth = static_cast<int>(pu::ui::render::GetTextWidth(
                pu::ui::MakeDefaultFontName(27), value));
            rowValues_[slot]->SetX(kListX + kListWidth - 24 - textWidth);
        }
        rowRings_[slot]->SetBounds(kListX, y, kListWidth, kRowHeight);
        rowRings_[slot]->SetColor(theme.focusRing);
    }
}

void OptionsLayout::move(const designv22::Direction direction) {
    cursor_ = designv22::moveCursor(cursor_, direction);
    updateTabs();
    updateRows();
}

void OptionsLayout::activate() {
    if(onSelect_)
        onSelect_(designv22::itemAt(cursor_));
}

std::vector<designv22::Rect> OptionsLayout::touchTargets() const {
    std::vector<designv22::Rect> targets;
    targets.reserve(3 + kVisibleRows);
    for(int tab = 0; tab < 3; ++tab)
        targets.push_back({kTabX + tab * (kTabWidth + kTabGap), kTabY,
                           kTabWidth, kTabHeight});
    const auto &tabItems = designv22::items(cursor_.tab);
    for(int slot = 0; slot < kVisibleRows; ++slot) {
        const std::size_t itemIndex = scrollOffset_ + static_cast<std::size_t>(slot);
        if(itemIndex < tabItems.size())
            targets.push_back({kListX, kListY + slot * kRowPitch, kListWidth, kRowHeight});
    }
    return targets;
}

void OptionsLayout::handleTouch(const pu::ui::TouchPoint &point) {
    if(point.IsEmpty()) {
        finishTouch();
        return;
    }
    if(!touchActive_) {
        touchActive_ = true;
        touchDragged_ = false;
        touchStart_ = point;
        touchLast_ = point;
        dragRemainder_ = 0;
        return;
    }

    const int deltaX = point.x - touchStart_.x;
    const int deltaY = point.y - touchStart_.y;
    if(designv22::classifyTouchMovement(deltaX, deltaY) == designv22::TouchGesture::Scroll)
        touchDragged_ = true;

    if(touchDragged_ && touchStart_.x >= kListX && touchStart_.x < kListX + kListWidth &&
       touchStart_.y >= kListY &&
       touchStart_.y < kListY + kVisibleRows * kRowHeight + (kVisibleRows - 1) * kRowGap &&
       point.x >= kListX && point.x < kListX + kListWidth &&
       point.y >= kListY && point.y < kListY + kVisibleRows * kRowHeight + (kVisibleRows - 1) * kRowGap) {
        const auto &tabItems = designv22::items(cursor_.tab);
        const std::size_t maxOffset = tabItems.size() > kVisibleRows
            ? tabItems.size() - kVisibleRows : 0;
        const std::size_t minOffsetForFocus = cursor_.row >= kVisibleRows
            ? cursor_.row - (kVisibleRows - 1) : 0;
        const int lastDelta = point.y - touchLast_.y;
        dragRemainder_ += lastDelta;
        while(dragRemainder_ >= kRowPitch) {
            if(scrollOffset_ > minOffsetForFocus) --scrollOffset_;
            dragRemainder_ -= kRowPitch;
        }
        while(dragRemainder_ <= -kRowPitch) {
            if(scrollOffset_ < std::min(maxOffset, cursor_.row)) ++scrollOffset_;
            dragRemainder_ += kRowPitch;
        }
        updateRows();
    }
    touchLast_ = point;
}

void OptionsLayout::finishTouch() {
    if(!touchActive_) return;
    const bool tapped = !touchDragged_;
    const pu::ui::TouchPoint start = touchStart_;
    touchActive_ = false;
    touchDragged_ = false;
    dragRemainder_ = 0;
    if(!tapped) return;

    const auto targets = touchTargets();
    const int hit = designv22::hitTest(targets, start.x, start.y);
    if(hit == designv22::kNoTarget) return;
    if(hit < 3) {
        const std::size_t targetTab = static_cast<std::size_t>(hit);
        while(tabIndex(cursor_.tab) > targetTab)
            move(designv22::Direction::Left);
        while(tabIndex(cursor_.tab) < targetTab)
            move(designv22::Direction::Right);
        return;
    }
    const std::size_t rowSlot = static_cast<std::size_t>(hit - 3);
    const std::size_t rowIndex = scrollOffset_ + rowSlot;
    const auto &tabItems = designv22::items(cursor_.tab);
    if(rowIndex >= tabItems.size()) return;
    cursor_.row = rowIndex;
    updateRows();
    activate();
}

} // namespace ui
