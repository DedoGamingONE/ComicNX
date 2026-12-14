#include <string>
#include <switch.h>
#include <stdio.h>
#include <Swurl.hpp>
#include "MainApplication.hpp"
#include <thread>
#include "comicnx.hpp"
#include "web.hpp"
#include "net_queue.hpp"
#include "netq_device.hpp"
#include "settings_store.hpp"
#include "history.hpp"
#include "searches.hpp"
#include "theme_palette.hpp"
#include "ui/theme.hpp"

using namespace swurl;
model::theme theme;

static pu::ui::Color themeColor(theming::Rgb rgb) {
    return pu::ui::Color(rgb.r, rgb.g, rgb.b, 255);
}

static void setThemePalette(theming::Variant variant) {
    const theming::Palette &p = theming::palette(variant);
    theme.surfaceBg = themeColor(p.surfaceBg);
    theme.surfacePanel = themeColor(p.surfacePanel);
    theme.surfacePanelDim = themeColor(p.surfacePanelDim);
    theme.fillRow = themeColor(p.fillRow);
    theme.fillRowSelected = themeColor(p.fillRowSelected);
    theme.textPrimary = themeColor(p.textPrimary);
    theme.textSecondary = themeColor(p.textSecondary);
    theme.accent = themeColor(p.accent);
    theme.focusRing = themeColor(p.focusRing);
    theme.statusOk = themeColor(p.statusOk);
    theme.statusWarn = themeColor(p.statusWarn);
    theme.statusInfo = themeColor(p.statusInfo);
    theme.statusError = themeColor(p.statusError);
    theme.accentVariant = variant == theming::Variant::Accent;
    theme.background = theme.surfaceBg;
    theme.textColor = theme.textPrimary;
    theme.hoverColor = theme.surfacePanel;
    theme.tagBg = theme.surfacePanelDim;
}

namespace ui {
void applyThemePalette(const theming::Variant variant) {
    setThemePalette(variant);
}

void prepareThemedDialog(pu::ui::Dialog::Ref &dialog) {
    dialog->SetDialogColor(theme.surfacePanel);
    dialog->SetOverColor(theme.fillRowSelected);
    dialog->SetTitleColor(theme.textPrimary);
    dialog->SetContentColor(theme.textSecondary);
    dialog->SetOptionColor(theme.textPrimary);
}
}

void init(){
    // G1 (t_0e256f48): load read history once at startup (UI thread, before
    // any layout runs); a missing or corrupt history.json loads EMPTY per
    // the shared corruption policy (the .bad backup happens at the next
    // commit)
    history::load();
    // G2 (t_cc2c8dc8): load saved searches once at startup (same policy and
    // ordering as history: the searches.json store rides the shared layer)
    searches::load();
    #ifdef DEBUG
        socketInitializeDefault();
        nxlinkStdio();
    #endif

    // G4 (t_509ca024): load the persisted settings (settings.json) FIRST -
    // before the netq worker starts below and before any listing request is
    // built (the settings_store.hpp threading invariant: UI-thread only).
    settingsstore::load();

    PRINTF("INFO: setting theme\n");
    theming::Variant selectedTheme = theming::Variant::Dark;
    if(!theming::parseVariant(settingsstore::themeName(), selectedTheme))
        selectedTheme = theming::Variant::Dark;
    ui::applyThemePalette(selectedTheme);

    PRINTF("INFO: preparing swurl\n");
    SessionManager::initialize();
    // The nhentai v2 API explicitly requests a descriptive User-Agent
    // (contract C11 change #5); "gui-test/0.9.0" was a leftover.
    // E2 (t_799bba28): the version comes from the Makefile APP_VERSION via
    // the injected APP_VERSION_STR macro - the single source of truth shared
    // with the .nacp metadata and the gate log line (no manual mirrors).
    SessionManager::userAgent = "ComicNX/" APP_VERSION_STR " (https://github.com/DedoGamingONE/ComicNX)";
    SessionManager::requestHeaders.insert(
        std::pair<std::string, std::string>(
            "Cache-Control",
            "no-cache"
        )
    );
    SessionManager::onProgressChanged = web::onProgressChanged;
    SessionManager::onCompleted = web::onCompleted;
    SessionManager::onError = web::onError;
    // D1 (t_1f847469, RC-1): start the async network queue AFTER swurl is
    // initialized (the worker thread issues swurl transfers) and wire the
    // abort hook. From here on NO network I/O runs on the UI thread.
    netq_device::init();
}
int main(int argc, char **argv) {
    init();

    PRINTF("INFO: starting application...\n");
    // RendererInitOptions: SDL2 flags + renderer flags, then explicit 1280x720
    // (the app layout is designed for 720p; current Plutonium defaults to 1080p)
    pu::ui::render::RendererInitOptions renderer_opts(SDL_INIT_EVERYTHING, pu::ui::render::RendererHardwareFlags, pu::ui::render::BaseScreenWidth, pu::ui::render::BaseScreenHeight);
    renderer_opts.UseImage(pu::ui::render::ImgAllFlags);
    renderer_opts.UseRomfs();
    renderer_opts.SetPlServiceType(PlServiceType_User);
    renderer_opts.AddDefaultAllSharedFonts();
    renderer_opts.AddDefaultFontPath("romfs:/ComicNX-Button-Font.ttf");
    renderer_opts.AddDefaultFontPath("romfs:/ComicNX-UI-Icons.otf");
    // ComicNX renders its titles and the rich menu with 40pt text, which is not one of the default Plutonium font sizes
    renderer_opts.AddExtraDefaultFontSize(40);
    renderer_opts.SetInputPlayerCount(1);
    renderer_opts.AddInputNpadStyleTag(HidNpadStyleSet_NpadStandard);
    renderer_opts.AddInputNpadIdType(HidNpadIdType_Handheld);
    renderer_opts.AddInputNpadIdType(HidNpadIdType_No1);
    auto renderer = pu::ui::render::Renderer::New(renderer_opts);
    auto amain = ui::MainApplication::New(renderer);
    const auto load_rc = amain->Load();
    if(R_FAILED(load_rc)) {
        diagAbortWithResult(load_rc);
    }
    amain->Show();
    PRINTF("INFO: cleaning up...\n");

    // D1: stop the network queue first — shutdown() raises the abort flag
    // (swurl's progress hook cuts in-flight transfers short) and joins the
    // worker, so nothing is still using swurl/curl at dealloc() time.
    netq::shutdown();

    SessionManager::dealloc();
    return 0;
}