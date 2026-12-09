#include "MainLayout.hpp"
#include "MainApplication.hpp"
#include "utl.hpp"
#include "HintBar.hpp"

extern model::theme theme;
namespace ui {
    extern MainApplication *mainApp;
    model::tag searchTag;
    model::comic comic;

    MainLayout::MainLayout() : pu::ui::Layout() {
        this->SetBackgroundColor(theme.background);
        // Plutonium's Layout container defaults to the 1920x1080 ScreenWidth/Height
        // constants, but the renderer draws at 1280x720 (see main.cpp): without this,
        // Center/Down-aligned elements are positioned against the wrong size
        this->SetWidth(pu::ui::render::BaseScreenWidth);
        this->SetHeight(pu::ui::render::BaseScreenHeight);
        this->topBarRect = Rectangle::New(0, 0, 1280, 100, theme.hoverColor);
        // Current Plutonium's Image takes a texture handle, loaded via SDL2_image
        this->logo = Image::New(14, 26, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/logo.png")));
        this->logo->SetWidth(111);
        this->logo->SetHeight(48);
        // TextBlock no longer takes a font size in its constructor; set the font by name instead
        this->topText = TextBlock::New(600, 30, "loading...");
        this->topText->SetFont(pu::ui::MakeDefaultFontName(40));
        this->topText->SetColor(theme.textColor);
        this->topText->SetHorizontalAlign(HorizontalAlign::Center);
        // ItemSize 111 (not 120) so 5 items (555px, ending at y=675) fit above the
        // 44px hint bar, and the menu's derived font sizes stay registered defaults:
        // RichMenu uses ItemSize/3 = 37 (MediumLarge) and ItemSize/4 = 27 (Small)
        this->comicMenu = RichMenu::New(40, 120, 1200, theme.hoverColor, 111, 5);
        this->comicMenu->SetCallback(std::bind(&MainLayout::onItemClick, this));
        this->Add(this->topBarRect);    
        this->Add(this->logo);
        this->Add(this->topText);
        this->Add(this->comicMenu);
        // issue #6: show the navigation buttons for easier navigation
        AddHintBar(*this, "L/R: page  X: options  A: open  B: exit  +/-: quit");
    }

    void MainLayout::onInput(u64 Down, u64 Up, u64 Held, pu::ui::TouchPoint Pos) {
        if((Down & HidNpadButton_Plus) || (Down & HidNpadButton_Minus)){
            mainApp->Close();
        }
        if(Down & HidNpadButton_B) {
            // Dialog icons are texture handles now, not paths
            int opt = mainApp->CreateShowDialog("Exit?", "Do you really want to quit?", {"yes", "no"}, true, pu::sdl2::TextureHandle::New(pu::ui::render::LoadImageFromFile("romfs:/shrek.png")));
            if(opt == 0){
                mainApp->Close();
            }
        }
        if(Down & HidNpadButton_X) {
            this->showOptions();
        }
        if((Down & HidNpadButton_Right) || (Down & HidNpadButton_ZR) || (Down & HidNpadButton_R)) {
            this->next();
        }
        if((Down & HidNpadButton_Left) || (Down & HidNpadButton_ZL) || (Down & HidNpadButton_L)) {
            this->prev();
        }
    }
    void MainLayout::next() {
        if (this->page < this->maxPage) {
            this->page++;
            PRINTF("INFO: loading page %d...\n", this->page);
            loadPage();
        } else {
            PRINTF("INFO: already at the end");
            return;
        }
    }
    void MainLayout::prev() {
        if(this->page > 1) {
            PRINTF("INFO: loading page %d...\n", this->page);
            this->page--;
            loadPage();
        } else {
            PRINTF("INFO: already at the start");
            return;
        }
    }
    void MainLayout::displayPage() {
        PRINTF("DEBUG: %d/%d\n", page, maxPage);
        comicMenu->ClearItems();
        for(model::comic comic: comics) {
            PRINTF("INFO: adding comic %s\n", comic.id.c_str());;
            this->comicMenu->AddItem(new model::comic(comic));
        }
        this->comicMenu->SetSelectedIndex(0);
        std::string topStr, tmpString;
        tmpString = searchString;
        switch(mode) {
            case model::searchMode::ALL:    topStr+="all";          break;
            case model::searchMode::SEARCH:{
                for(long unsigned int i = 0; i < sizeof(tmpString); i++) {
                    if(tmpString[i] == '+')
                        tmpString[i] = ' ';
                }
                topStr+=tmpString;
                break;
            }
            case model::searchMode::TAG:{
                topStr+=searchTag.name;
                break;
            }
        }
        topStr+=" sort by: ";
        if(mode!=model::searchMode::ALL && popular) topStr+="popular";
        else topStr+="date";
        topStr+=" (page: ";
        topStr+=std::to_string(page);
        topStr+="/";
        topStr+=std::to_string(maxPage);
        topStr+=")";
        this->topText->SetText(topStr);
    }
    void MainLayout::loadPage() {
        // nhentai v2 API endpoints (contract C11 change #1): the legacy
        // /api/galleries/* paths return HTTP 403 "Use new API". per_page=25
        // matches the grid page size and is passed explicitly for the two
        // /galleries endpoints (it also sidesteps the tagged per_page quirk;
        // tag pagination is server-capped anyway - a degenerate tag reports
        // num_pages=1, verified live 2026-12-08, so next()/prev() boundaries
        // keep the UI off the byte-identical pages).
        std::string url;
        switch(mode) {
            case model::searchMode::ALL:
                url = web::FORMAT_GALLERIES;
                url += "?page=";
                url += std::to_string(page);
                url += "&per_page=25";
                break;
            case model::searchMode::SEARCH:
            {
                url = web::FORMAT_SEARCH;
                url += "?query=";
                url += searchString;
                url += "&page=";
                url += std::to_string(page);
                break;
            }
            case model::searchMode::TAG:{
                if(searchTag.id >= 0){
                    url = web::FORMAT_TAGGED;
                    url += "?tag_id=";
                    url += std::to_string(searchTag.id);
                    url += "&page=";
                    url += std::to_string(page);
                    url += "&per_page=25";
                } else {
                    // Manual tag search (issue #5): typed tag names have no tag_id,
                    // so express them with the search query syntax "tag:<name>"
                    // (spaces are already encoded as '+' by getInput). Verified
                    // working on the v2 API 2026-12-08: query=tag:neko returns
                    // tag-filtered results (total 10) distinct from the plain
                    // full-text search (total 8786).
                    url = web::FORMAT_SEARCH;
                    url += "?query=tag:";
                    url += searchTag.name;
                    url += "&page=";
                    url += std::to_string(page);
                }
                break;
            }
        }
        if(popular && mode != model::searchMode::ALL){
            // v2 sort enum: date|popular|popular-today|popular-week|popular-month
            // (/galleries has no sort parameter; the ALL-mode toggle is blocked
            // in showOptions, so this only ever fires for search/tagged)
            url += "&sort=popular";
        }
        model::page page = web::getComics(url);

        this->maxPage = page.maxPages;
        this->comics = page.comics;
        displayPage();
    }
    void MainLayout::showOptions() {
        int opts = mainApp->CreateShowDialog("Category", "what category do you want to see?", {"all", "search", "popular-toggle", "tag-search"}, true);
        if(opts == -1 || opts == -2) return;
        if(opts == 0) {
            mode = model::searchMode::ALL;
        } else if(opts == 1) {
            if(!search()) return;
            this->page = 1;
            this->mode = model::searchMode::SEARCH;
        } else if(opts == 2) {
            if(mode == 0){
                mainApp->CreateShowDialog("not possible for all :/", "sadly the nhentai api doesn't allow this...", {"OK"}, true);
                return;
            }
            popular = !popular;
            page = 1;
        } else if(opts == 3) {
            // Manual tag search (issue #5): the user types a tag name instead of
            // picking one from a comic's tag list; there is no tag_id for it
            std::string tagName;
            if(!getInput(tagName)) return;
            searchTag.name = tagName;
            searchTag.type = "manual";
            searchTag.id = -1;
            searchTag.count = 0;
            this->page = 1;
            this->mode = model::searchMode::TAG;
        }
        loadPage();
    }
    bool MainLayout::getInput(std::string &out) {
        if(!utl::canSwkbd()) {
            PRINTF("ERROR: Can't launch swkbd because applet mempool is depleted...\n");
            mainApp->CreateShowDialog("Not possible in this session","You can't access the softwarekeyboard because your CFW doesn't reserve enough memory for it.\n\nIf you use Atmosphère update to at least 0.9.3 or use titleoverride.\n\nIf you use any other CFW use titleoverride (hold down R while starting a game) or switch to Atmosphère.", {"OK"}, true);
            return false;
        }
        Result rc = 0;
        SwkbdConfig swkbd;
        char tmpstring[256];
        if(R_FAILED(rc = swkbdCreate(&swkbd, 0))){
            swkbdClose(&swkbd);
            return false;
        }
        swkbdConfigMakePresetDefault(&swkbd);
        if (R_FAILED(rc = swkbdShow(&swkbd, tmpstring, sizeof(tmpstring)))) {
            swkbdClose(&swkbd);
            return false;
        }
        swkbdClose(&swkbd);
        PRINTF("INFO: swkbd-output: %s\n", tmpstring);
        for(long unsigned int i = 0; i < sizeof(tmpstring); i++)
            if(tmpstring[i] == ' ')
                tmpstring[i] = '+';
        out = tmpstring;
        return tmpstring[0] != '\0';
    }
    bool MainLayout::search() {
        return getInput(searchString);
    }
    void MainLayout::onItemClick() {
        comic = this->comics[this->comicMenu->GetSelectedIndex()];
        mainApp->LoadLayout(mainApp->detailLayout);
        mainApp->detailLayout->showComicDetail();
    }
    void MainLayout::tagSearch() {
        this->mode = model::searchMode::TAG;
        this->page = 1;
        loadPage();
    }
}