#pragma once

#include <pu/Plutonium>
#include "model.hpp"
#include "browse_feed.hpp"
#include "net_queue.hpp"
#include "search_path.hpp"
#include "searches.hpp"
#include "credits_chord.hpp"
#include "v30_ui_contract.hpp"
#include "ui/plutonium/elm_DetailedMenu.hpp"
#include "OptionsLayout.hpp"

#include <vector>

using namespace pu::ui::elm;
namespace ui {
    class MainLayout : public pu::ui::Layout {
        public:
            MainLayout();
            PU_SMART_CTOR(MainLayout)
            void onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos);
            void applyTheme();
            // D1 (RC-1): the listing fetch is ENQUEUED on the netq worker —
            // this returns immediately and renders a LOADING state; the
            // result arrives via onNetResult() (never a blocked UI thread).
            void loadPage();
            void tagSearch();
            // G2 (t_cc2c8dc8): open a SAVED query through the existing
            // search path (spec section 1.3): fill mode/searchString/
            // searchTag exactly as the interactive path does, reset to
            // page 1 and reload the listing. The state comes from the
            // pure searches::stateFromEntry rebuild.
            void openSearchState(const searches::searchState &st);
            // D1: completion-pump entry (MainApplication::pumpNet calls this
            // once per frame). Seq-matched: superseded/stale results are
            // dropped here; IMG_* results fill the grid's RichMenu thumbs.
            void onNetResult(const netq::Result &res);
        private:
            // D1 (RC-2): explicit listing states — the grid can no longer
            // fail silently. EMPTY and ERROR each render their own message
            // instead of a page indistinguishable from "no results".
            enum class ListState { LOADING, RESULTS, EMPTY, ERROR };
            void next();
            void prev();
            void displayPage();
            void showStatusLine();
            // E2 (t_799bba28): every header/status line goes through here —
            // fitted to the logo-clear band (include/text_fit.hpp) before it
            // is rendered, so long strings can never clip mid-word at the
            // screen edges or run behind the logo.
            void setHeaderText(const std::string &line);
            void showOptions();
            void activateOption(designv22::Item item);
            void dispatchOption(int optionIndex);
            bool search();
            bool getInput(std::string &out);
            void onItemClick();
            void onItemSelection();
            void updateChipVisuals();
            browsefeed::Gate listingGate;
            browsefeed::Interaction feedInteraction;
            browsefeed::Request listingRequest;
            Rectangle::Ref topBarRect;
            Rectangle::Ref navRail;
            Rectangle::Ref chipStrip;
            std::vector<ProgressBar::Ref> chipPills;
            std::vector<TextBlock::Ref> chipLabels;
            Rectangle::Ref chipFocusMarker;
            designv30::ChipFocusState chipFocus;
            Rectangle::Ref bottomDock;
            Rectangle::Ref filterAction;
            TextBlock::Ref filterLabel;
            std::vector<TextBlock::Ref> dockLabels;
            Rectangle::Ref dockSelectionMarker;
            int selectedDock = 0;
            int chipScrollOffset = 0;
            Image::Ref logo;
            TextBlock::Ref logoFallback;
            std::vector<TextBlock::Ref> topSegments;
            OptionsLayout::Ref optionsLayout;
            RichMenu::Ref comicMenu;
            std::vector<model::comic> pendingComics;
            std::vector<model::comic> comics;
            std::string searchString;
            model::searchMode mode = model::searchMode::ALL;
            int page = 1, maxPage = 1;
            bool popular = false;
            // D1 async listing state
            ListState state = ListState::LOADING;
            int listingSeq = 0;                        // seq of the in-flight listing job
            model::fetchStatus lastStatus = model::fetchStatus::OK;
            long lastHttpStatus = 0;
            std::string lastStatusDetail;
            credits::ChordTracker creditsChord;
            int consecutiveTransportErrors = 0;
            std::string headerLine;
            bool feedTouchActive = false;
            int feedTouchStartX = -1, feedTouchStartY = -1;
            int feedTouchLastX = -1, feedTouchLastY = -1;
            bool feedTouchStartedOnCard = false;

    };
}