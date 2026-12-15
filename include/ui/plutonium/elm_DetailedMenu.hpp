
/*

    Plutonium library

    @file Menu.hpp
    @brief A Menu is a very useful Element for option browsing or selecting.
    @author XorTroll

    @copyright Plutonium project - an easy-to-use UI framework for Nintendo Switch homebrew

*/

#pragma once
#include <pu/ui/elm/elm_Element.hpp>
#include <pu/ui/ui_TouchInput.hpp>
#include <vector>
#include <chrono>
#include <functional>
#include <map>
#include "menu_repeat.hpp"
#include "web.hpp"
#include "net_queue.hpp"

namespace pu::ui::elm
{
    class RichMenu : public Element
    {
        public:
            RichMenu(s32 X, s32 Y, s32 Width, Color OptionColor, s32 ItemSize, s32 ItemsToShow);
            PU_SMART_CTOR(RichMenu)

            s32 GetX();
            void SetX(s32 X);
            s32 GetY();
            void SetY(s32 Y);
            s32 GetWidth();
            void SetWidth(s32 Width);
            s32 GetHeight();
            s32 GetItemSize();
            void SetItemSize(s32 ItemSize);
            s32 GetNumberOfItemsToShow();
            void SetNumberOfItemsToShow(s32 ItemsToShow);
            void SetNumberOfColumns(s32 Columns);
            Color GetColor();
            void SetColor(Color Color);
            Color GetOnFocusColor();
            void SetOnFocusColor(Color Color);
            void SetFocusRingColor(Color Color);
            Color GetScrollbarColor();
            void SetScrollbarColor(Color Color);
            void SetCallback(std::function<void()> Callback);
            void SetOnSelectionChanged(std::function<void()> Callback);
            void SetCrossSiteRows(bool enabled);
            void AddItem(model::comic *);
            void ClearItems();
            void SetCooldownEnabled(bool Cooldown);
            model::comic * GetSelectedItem();
            s32 GetSelectedIndex();
            void SetSelectedIndex(s32 Index);
            void OnRender(render::Renderer::Ref &Drawer, const s32 X, const s32 Y);
            void OnInput(const u64 Down, const u64 Up, const u64 Held, const pu::ui::TouchPoint Pos);
            // D1 (t_1f847469): apply one async image result (grid thumbnail
            // fill). Called by MainLayout::onNetResult via the app's pump.
            void ApplyImageResult(const netq::Result &res);
        private:
            void ReloadItemRenders();
            // D1 async thumbnail bookkeeping: pendingThumbs maps netq job
            // seqs to the item they were enqueued for; results are validated
            // by seq AND comic-pointer identity, so a page change can never
            // mis-assign an icon to a different comic.
            struct PendingThumb { s32 itemIndex; model::comic *comic; };
            void enqueueThumb(s32 itemIndex);
            std::map<int, PendingThumb> pendingThumbs;

            touch::VerticalDrag touchDrag;
            s32 touchPressedItem;
            s32 touchLastItem;
            s32 x;
            s32 y;
            s32 w;
            s32 isize;
            // Keep viewport item and row counts separate for grid layout.
            s32 itemWindowSize;
            s32 rowWindowSize;
            s32 columns;
            s32 visibleItemCount() const { return this->itemWindowSize; }
            s32 visibleRowCount() const { return this->rowWindowSize; }
            s32 previsel;
            s32 fisel;
            s32 isel;
            s32 pselfact;
            s32 selfact;
            Color scb;
            Color clr;
            Color fcs;
            Color focusRingColor;
            bool icdown;
            bool crossSiteRows;
            int basestatus;
            std::chrono::time_point<std::chrono::steady_clock> basetime;
            menu_repeat::Gate dpadDownRepeat;
            menu_repeat::Gate dpadUpRepeat;
            std::function<void()> onclick;
            std::function<void()> onselch;
            std::vector<model::comic *> itms;
            // Current Plutonium identifies fonts by name and textures by raw SDL2 handle
            std::string basefont;
            std::string richfont;
            std::vector<sdl2::Texture> loadednames;
            std::vector<sdl2::Texture> loadedicons;
            std::vector<sdl2::Texture> loadedrichnames;
            std::vector<sdl2::Texture> loadedrichicons;
            std::vector<std::vector<sdl2::Texture>> loadedbadges;
    };
}