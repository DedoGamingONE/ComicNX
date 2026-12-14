#include "HintBar.hpp"
#include "model.hpp"
#include "v21_ui.hpp"

#include <memory>
#include <vector>

extern model::theme theme;

using namespace pu::ui::elm;

namespace ui {
    namespace {
        std::vector<std::weak_ptr<Rectangle>> hintBars;
        std::vector<std::weak_ptr<TextBlock>> hintTexts;
    }

    void ApplyHintBarTheme() {
        for(auto it = hintBars.begin(); it != hintBars.end();) {
            if(auto bar = it->lock()) {
                bar->SetColor(theme.surfacePanel);
                ++it;
            } else {
                it = hintBars.erase(it);
            }
        }
        for(auto it = hintTexts.begin(); it != hintTexts.end();) {
            if(auto text = it->lock()) {
                text->SetColor(theme.textSecondary);
                ++it;
            } else {
                it = hintTexts.erase(it);
            }
        }
    }

    void AddHintBar(pu::ui::Layout &layout, designui::HintSurface surface) {
        // The renderer draws at 1280x720 (see main.cpp), so the bar is anchored
        // to the base screen size, not to Plutonium's 1920x1080 constants
        const s32 barY = (s32)pu::ui::render::BaseScreenHeight - HINT_BAR_HEIGHT;

        auto bar = Rectangle::New(0, barY, (s32)pu::ui::render::BaseScreenWidth, HINT_BAR_HEIGHT, theme.surfacePanel);
        hintBars.emplace_back(bar);
        layout.Add(bar);

        const std::string font = pu::ui::MakeDefaultFontName(27);
        const auto actions = designui::hintActions(surface);
        auto glyphText = [](const designui::HintAction &action) {
            std::string result;
            for(size_t i = 0; i < action.glyphs.size(); ++i) {
                if(i != 0) result += "/";
                result += designui::utf8(action.glyphs[i]);
            }
            return result;
        };
        auto glyphWidth = [&](const designui::HintAction &action) {
            return (int)pu::ui::render::GetTextWidth(font, glyphText(action));
        };
        auto actionWidth = [&](const designui::HintAction &action) {
            const int keys = glyphWidth(action);
            const int label = (int)pu::ui::render::GetTextWidth(font, action.label);
            return keys + (keys > 0 && label > 0 ? 8 : 0) + label;
        };
        const int available = (int)pu::ui::render::BaseScreenWidth - 32;
        const auto fitted = designui::fitHintActions(actions, available, actionWidth, 16);
        int total = fitted.empty() ? 0 : (int)(fitted.size() - 1) * 16;
        for(const auto &action : fitted) total += actionWidth(action);
        int x = ((int)pu::ui::render::BaseScreenWidth - total) / 2;
        for(const auto &action : fitted) {
            const std::string keys = glyphText(action);
            const int keysWidth = glyphWidth(action);
            if(!keys.empty()) {
                auto glyph = TextBlock::New(x, barY, keys);
                glyph->SetFont(font);
                glyph->SetColor(theme.textSecondary);
                glyph->SetY(barY + (HINT_BAR_HEIGHT - glyph->GetHeight()) / 2);
                hintTexts.emplace_back(glyph);
                layout.Add(glyph);
                x += keysWidth + (action.label.empty() ? 0 : 8);
            }
            if(!action.label.empty()) {
                auto label = TextBlock::New(x, barY, action.label);
                label->SetFont(font);
                label->SetColor(theme.textSecondary);
                label->SetY(barY + (HINT_BAR_HEIGHT - label->GetHeight()) / 2);
                const int labelWidth = (int)pu::ui::render::GetTextWidth(font, action.label);
                hintTexts.emplace_back(label);
                layout.Add(label);
                x += labelWidth + 16;
            } else {
                x += 16;
            }
        }
    }
}