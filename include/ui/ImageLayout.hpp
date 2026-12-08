#pragma once

#include <pu/Plutonium>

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
            void setImage(std::string path);
            void fixLayout();
            Image::Ref image;
            TextBlock::Ref pageInfo;
    };
}