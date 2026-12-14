#pragma once

#include <pu/Plutonium>
#include "comicnx.hpp"
#include "net_queue.hpp"
#include "download_manager.hpp"
#include "MainLayout.hpp"
#include "DetailLayout.hpp"
#include "ImageLayout.hpp"
#include "MyDownloadsLayout.hpp"
#include "HistoryLayout.hpp"
#include "SavedSearchesLayout.hpp"
#include "PCTLFailLayout.hpp"
#include "CreditsLayout.hpp"
#include "web.hpp"
#include "theme_palette.hpp"

namespace ui {
    class MainApplication : public pu::ui::Application {
        public:
            using Application::Application;
            PU_SMART_CTOR(MainApplication)

            void OnLoad() override;
            bool applyTheme(theming::Variant variant);
            s32 CreateShowDialog(const std::string &title, const std::string &content,
                const std::vector<std::string> &opts, const bool use_last_opt_as_cancel,
                pu::sdl2::TextureHandle::Ref icon = {},
                pu::ui::Application::DialogPrepareCallback prepare_cb = nullptr);

            void checkPermission();
            MainLayout::Ref mainLayout;
            DetailLayout::Ref detailLayout;
            ImageLayout::Ref imageLayout;
            MyDownloadsLayout::Ref myDownloadsLayout;
            HistoryLayout::Ref historyLayout;
            SavedSearchesLayout::Ref savedSearchesLayout;
            PCTLFailLayout::Ref pctlFailLayout;
            CreditsLayout::Ref creditsLayout;
        private:
            void allow();
            // D1: per-frame NON-BLOCKING netq completion pump (registered as
            // a Plutonium render callback). poll() never waits on the
            // network, so input/render/exit stay responsive while jobs run
            // on the worker thread; consumers seq-match, so no screen can
            // consume another's results.
            void pumpNet();
    };
}