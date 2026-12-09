#include "MainApplication.hpp"
#include "model.hpp"
#include "pctl.hpp"

extern model::theme theme;
namespace ui {
    MainApplication *mainApp;

    void MainApplication::OnLoad() {
        mainApp = this;

        this->mainLayout = MainLayout::New();
        this->mainLayout->SetOnInput(std::bind(&MainLayout::onInput, this->mainLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->detailLayout = DetailLayout::New();
        this->detailLayout->SetOnInput(std::bind(&DetailLayout::onInput, this->detailLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->imageLayout = ImageLayout::New();
        this->imageLayout->SetOnInput(std::bind(&ImageLayout::onInput, this->imageLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));
        this->pctlFailLayout = PCTLFailLayout::New();
        this->pctlFailLayout->SetOnInput(std::bind(&PCTLFailLayout::onInput, this->pctlFailLayout, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4));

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
}