#include "MainApplication.hpp"
#include "model.hpp"
#include "pctl.hpp"
#include "net_queue.hpp"
#include "settings_store.hpp"
#include "theme_runtime.hpp"
#include "HintBar.hpp"
#include "image_decode.hpp"

extern model::theme theme;
namespace ui {
    MainApplication *mainApp;

    s32 MainApplication::CreateShowDialog(const std::string &title,
        const std::string &content, const std::vector<std::string> &opts,
        const bool use_last_opt_as_cancel, pu::sdl2::TextureHandle::Ref icon,
        pu::ui::Application::DialogPrepareCallback prepare_cb) {
        auto themedPrepare = [prepare_cb](pu::ui::Dialog::Ref &dialog) {
            dialog->SetDialogColor(theme.surfacePanel);
            dialog->SetOverColor(theme.fillRowSelected);
            dialog->SetTitleColor(theme.textPrimary);
            dialog->SetContentColor(theme.textSecondary);
            dialog->SetOptionColor(theme.textPrimary);
            dialog->SetFocusRingColor(theme.focusRing);
            if(prepare_cb) prepare_cb(dialog);
        };
        return pu::ui::Application::CreateShowDialog(title, content, opts,
            use_last_opt_as_cancel, icon, themedPrepare);
    }

    bool MainApplication::applyTheme(theming::Variant variant) {
        if(!settingsstore::setTheme(theming::variantName(variant)))
            return false;
        theming::applyUiPalette(variant);
        if(mainLayout) mainLayout->applyTheme();
        if(detailLayout) detailLayout->applyTheme();
        if(imageLayout) imageLayout->applyTheme();
        if(historyLayout) historyLayout->applyTheme();
        if(savedSearchesLayout) savedSearchesLayout->applyTheme();
        if(myDownloadsLayout) myDownloadsLayout->applyTheme();
        if(pctlFailLayout) pctlFailLayout->applyTheme();
        if(creditsLayout) creditsLayout->applyTheme();
        ApplyHintBarTheme();
        return true;
    }

    void MainApplication::OnLoad() {
        mainApp = this;

        this->mainLayout = MainLayout::New();
        this->mainLayout->SetOnInput(std::bind(&MainLayout::onInput, this->mainLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->detailLayout = DetailLayout::New();
        this->detailLayout->SetOnInput(std::bind(&DetailLayout::onInput, this->detailLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->imageLayout = ImageLayout::New();
        this->imageLayout->SetOnInput(std::bind(&ImageLayout::onInput, this->imageLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->historyLayout = HistoryLayout::New();
        this->historyLayout->SetOnInput(std::bind(&HistoryLayout::onInput, this->historyLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->savedSearchesLayout = SavedSearchesLayout::New();
        this->savedSearchesLayout->SetOnInput(std::bind(&SavedSearchesLayout::onInput, this->savedSearchesLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->pctlFailLayout = PCTLFailLayout::New();
        this->pctlFailLayout->SetOnInput(std::bind(&PCTLFailLayout::onInput, this->pctlFailLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->creditsLayout = CreditsLayout::New();
        this->creditsLayout->SetOnInput(std::bind(&CreditsLayout::onInput, this->creditsLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->myDownloadsLayout = MyDownloadsLayout::New();
        this->myDownloadsLayout->SetOnInput(std::bind(&MyDownloadsLayout::onInput, this->myDownloadsLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));

        // G5 (t_41a1cfee): the download manifest loads once here (resume =
        // desired-state replay; the per-frame pump below drives it). The
        // load is a small local FS read - the only startup FS cost of G5.
        dlmgr::init();

        // D1 (RC-1): the completion pump runs once per Plutonium render frame
        // (render callbacks fire before element rendering, UI thread). It
        // only ENQUEUES nothing and POLLS non-blocking - all network I/O
        // happens on the netq worker thread.
        imageworker::init();
        this->AddRenderCallback(std::bind(&MainApplication::pumpNet, this));

        checkPermission();
    }
    
    void MainApplication::checkPermission() {
        // Parental-controls gate (issue #10, card C10). The old inline check
        // treated every pctlauthShow() error - including applet launch
        // failures and the "no PIN registered" applet crash - as a user
        // rejection and showed the false "not permitted" screen. The gate in
        // source/pctl.cpp is fail-open, stage-separated and fully logged
        // (stderr + sdmc:/switch/ComicNX/pctl_debug.log); it blocks only on a
        // genuine failed PIN challenge.
        if(pctl::runGate() == pctl::GateVerdict::Block) {
            this->LoadLayout(this->pctlFailLayout);
        } else {
            allow();
        }
    }

    void MainApplication::allow() {
        PRINTF("INFO: loading layout: mainLayout\n");
        this->LoadLayout(this->mainLayout);
        PRINTF("INFO: loading page\n");
        this->mainLayout->loadPage();
    }

    // D1: route completed netq jobs to the layouts that own them. Every
    // consumer seq-matches (and pointer-validates), so routing a result to
    // more layouts than enqueued it is safe - non-owners drop it.
    void MainApplication::pumpNet() {
        // CPU image decode is worker-side; the result pump below performs
        // texture upload on the Plutonium render thread.
        this->imageLayout->pumpDecoded();
        // G5 (t_41a1cfee): the download manager is the SOLE consumer of
        // DL_PAGE results - it applies outcomes, reconciles vanished jobs
        // and plans + enqueues the next page jobs itself (non-blocking,
        // like everything below).
        dlmgr::pump();
        // Drain the mailbox on the render/UI thread; this is bounded by the
        // queue capacity and never waits on the producer. The downloads view
        // only updates its in-memory snapshot, leaving input handlers intact.
        this->myDownloadsLayout->updateProgress();
        this->mainLayout->updateDownloadProgress();
        netq::Result res;
        while (netq::poll(netq::JobKind::LISTING, res))
            this->mainLayout->onNetResult(res);
        while (netq::poll(netq::JobKind::DETAIL, res))
            this->detailLayout->onNetResult(res);
        while (netq::poll(netq::JobKind::IMG_DOWNLOAD, res)) {
            this->mainLayout->onNetResult(res);   // grid thumbnail fills
            this->detailLayout->onNetResult(res); // cover fills
        }
        while (netq::poll(netq::JobKind::IMG_RESOLVE, res)) {
            this->mainLayout->onNetResult(res);   // grid thumbnail resolution
            this->detailLayout->onNetResult(res); // first-page cover fallback
            this->imageLayout->onNetResult(res);  // reader pages
        }
    }
}