#pragma once

#include <pu/Plutonium>
#include <map>
#include "download_manager.hpp"

using namespace pu::ui::elm;
namespace ui {
    // G5 (t_41a1cfee): the My Downloads offline view (spec section 4):
    // manifest items newest-first with title, site, done/total (cache
    // probes) and state marker; entry actions open (replay-field reopen
    // through the existing detail/reader path, cache-first so completed
    // galleries need zero network), resume/pause and remove (manifest
    // only; cached files are left alone).
    class MyDownloadsLayout : public pu::ui::Layout {
        public:
            MyDownloadsLayout();
            PU_SMART_CTOR(MyDownloadsLayout)
            void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
            // (re)build the list from the manifest (call on entry + after
            // every action; keeps the selection index across rebuilds)
            void loadItems();
            void applyTheme();
            void updateProgress();
            const std::map<std::pair<std::string, std::string>, dlmgr::ProgressEvent> &getProgress() const { return progress; }
        private:
            void openSelected();
            void toggleSelected();
            void removeSelected();
            Rectangle::Ref topBarRect;
            TextBlock::Ref topText;
            Menu::Ref menu;
            std::map<std::pair<std::string, std::string>, dlmgr::ProgressEvent> progress;
    };
}