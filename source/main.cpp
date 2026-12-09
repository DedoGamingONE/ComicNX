#include <string>
#include <switch.h>
#include <stdio.h>
#include <Swurl.hpp>
#include "MainApplication.hpp"
#include <thread>
#include "comicnx.hpp"
#include "web.hpp"

using namespace swurl;
model::theme theme;

void init(){
    #ifdef DEBUG
        socketInitializeDefault();
        nxlinkStdio();
    #endif

    PRINTF("INFO: setting theme\n");
    theme = *new model::theme;
    theme.background = pu::ui::Color::FromHex("#0d0d0dff");
    theme.hoverColor = pu::ui::Color::FromHex("#1f1f1fff");
    theme.tagBg = pu::ui::Color::FromHex("#666666ff");
    theme.textColor = pu::ui::Color::FromHex("#d9d9d9ff");

    PRINTF("INFO: preparing swurl\n");
    SessionManager::initialize();
    // The nhentai v2 API explicitly requests a descriptive User-Agent
    // (contract C11 change #5); "gui-test/0.9.0" was a leftover.
    // D2 (t_b474c6f7): version mirrors the Makefile APP_VERSION (v1.3.1).
    SessionManager::userAgent = "ComicNX/1.3.1 (https://github.com/DedoGamingONE/ComicNX)";
    SessionManager::requestHeaders.insert(
        std::pair<std::string, std::string>(
            "Cache-Control",
            "no-cache"
        )
    );
    SessionManager::onProgressChanged = web::onProgressChanged;
    SessionManager::onCompleted = web::onCompleted;
    SessionManager::onError = web::onError;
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

    SessionManager::dealloc();
    return 0;
}