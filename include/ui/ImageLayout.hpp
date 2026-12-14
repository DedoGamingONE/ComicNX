#pragma once

#include <pu/Plutonium>
#include "net_queue.hpp"
#include "reader_prefetch.hpp"

using namespace pu::ui::elm;
namespace ui {
    class ImageLayout : public pu::ui::Layout {
        public:
            ImageLayout();
            PU_SMART_CTOR(ImageLayout)
            void loadComic();
            void loadComicEnd();
            void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
            void next();
            void prev();
            // D1: netq completion entry (MainApplication::pumpNet calls this
            // once per frame). Seq-matched: stale page turns are dropped.
            void onNetResult(const netq::Result &res);
            void pumpDecoded();
            void applyTheme();
        private:
            const s32 wSpace = 1280;
            // 720 minus the 44px hint bar: an image scaled within this space and
            // centered in the layout keeps 44px margins top/bottom, so comics never
            // render underneath the hint bar
            const s32 hSpace = 632;
            s32 imgWidth;
            s32 imgHeight;
            int position;
            bool isFlipped = false;
            // D1 async page state
            int pageSeq = 0;
            int decodeToken = 0;
            bool pagePending = false;
            bool readerActive = false;
            readerprefetch::Session prefetchSession;
            void requestPage();
            void retargetPrefetch();
            void leaveReader();
            void setImage(std::string path);
            void fixLayout();
            // Card t_036c9bb4: blank the page slot when a new gallery's
            // first-page load starts (the pinned image_slot decision).
            void blankPageSlot();
            Image::Ref image;
            TextBlock::Ref pageInfo;
    };
}