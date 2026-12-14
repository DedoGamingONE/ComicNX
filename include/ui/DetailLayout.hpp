#pragma once

#include <pu/Plutonium>
#include "net_queue.hpp"

using namespace pu::ui::elm;
namespace ui {
    class DetailLayout : public pu::ui::Layout {
        public:
            DetailLayout();
            PU_SMART_CTOR(DetailLayout)
            void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
            void showComicDetail();
            // Rework card t_5641a061 gap 2 (spec section 4): the CACHE-ONLY
            // open path for a COMPLETED download - zero network requests
            // (no detail fetch, no cover download; cached-cover probes
            // only). My Downloads routes completed items here.
            void showCachedComicDetail();
            // D1: netq completion entry (MainApplication::pumpNet calls this
            // once per frame). Seq-matched: stale results are dropped here.
            void onNetResult(const netq::Result &res);
            void applyTheme();
        private:
            void onItemClick();
            // D1 async helpers
            void refreshTexts();
            void rebuildTagMenu();
            void enqueueCover();
            void setCoverImage(const std::string &path);
            // Card t_036c9bb4: blank the cover slot when a detail open
            // starts (the pinned image_slot decision).
            void blankCoverSlot();
            Rectangle::Ref topBarRect;
            Rectangle::Ref focusRect;
            Image::Ref cover;
            Image::Ref logo;
            TextBlock::Ref title;
            TextBlock::Ref pages;
            TextBlock::Ref uploadDate;
            Menu::Ref tagMenu;
            // D1 async state (per open)
            int detailSeq = 0;
            int coverSeq = 0;
            bool detailPending = false;
            bool coverPending = false;
    };
}