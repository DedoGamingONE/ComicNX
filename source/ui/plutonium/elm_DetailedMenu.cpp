#include "ui/plutonium/elm_DetailedMenu.hpp"
#include "fs.hpp"
#include "thumb_policy.hpp"

extern model::theme theme;
namespace pu::ui::elm
{
    RichMenu::RichMenu(s32 X, s32 Y, s32 Width, Color OptionColor, s32 ItemSize, s32 ItemsToShow) : Element::Element()
    {
        this->x = X;
        this->y = Y;
        this->w = Width;
        this->clr = OptionColor;
        this->scb = { 110, 110, 110, 255 };
        this->isize = ItemSize;
        this->ishow = ItemsToShow;
        this->previsel = 0;
        this->isel = 0;
        this->fisel = 0;
        this->selfact = 255;
        this->pselfact = 0;
        this->onselch = [&](){};
        this->icdown = false;
        this->dtouch = false;
        this->fcs = { 40, 40, 40, 255 };
        this->basestatus = 0;
        // Current Plutonium identifies fonts by name. The derived sizes must be
        // registered default fonts: with ComicNX's ItemSize=111 these are 111/3=37
        // (DefaultFontSize::MediumLarge) and 111/4=27 (DefaultFontSize::Small),
        // both part of Plutonium's default font sizes (see main.cpp for the extra 40)
        this->basefont = pu::ui::MakeDefaultFontName((ItemSize/3));
        this->richfont = pu::ui::MakeDefaultFontName(ItemSize/4);
    }

    s32 RichMenu::GetX()
    {
        return this->x;
    }

    void RichMenu::SetX(s32 X)
    {
        this->x = X;
    }

    s32 RichMenu::GetY()
    {
        return this->y;
    }

    void RichMenu::SetY(s32 Y)
    {
        this->y = Y;
    }

    s32 RichMenu::GetWidth()
    {
        return this->w;
    }

    void RichMenu::SetWidth(s32 Width)
    {
        this->w = Width;
    }

    s32 RichMenu::GetHeight()
    {
        return (this->isize * this->ishow);
    }

    s32 RichMenu::GetItemSize()
    {
        return this->isize;
    }

    void RichMenu::SetItemSize(s32 ItemSize)
    {
        this->isize = ItemSize;
    }

    s32 RichMenu::GetNumberOfItemsToShow()
    {
        return this->ishow;
    }

    void RichMenu::SetNumberOfItemsToShow(s32 ItemsToShow)
    {
        this->ishow = ItemsToShow;
    }

    Color RichMenu::GetColor()
    {
        return this->clr;
    }

    void RichMenu::SetColor(Color Color)
    {
        this->clr = Color;
    }
    
    Color RichMenu::GetOnFocusColor()
    {
        return this->fcs;
    }

    void RichMenu::SetOnFocusColor(Color Color)
    {
        this->fcs = Color;
    }

    Color RichMenu::GetScrollbarColor()
    {
        return this->scb;
    }

    void RichMenu::SetScrollbarColor(Color Color)
    {
        this->scb = Color;
    }

    void RichMenu::SetCallback(std::function<void()> Callback)
    {
        this->onclick = Callback;
    }

    void RichMenu::SetOnSelectionChanged(std::function<void()> Callback)
    {
        this->onselch = Callback;
    }

    void RichMenu::AddItem(model::comic * comic)
    {
        this->itms.push_back(comic);
    }

    void RichMenu::ClearItems()
    {
        this->itms.clear();
        this->loadednames.clear();
        this->loadedicons.clear();
        this->loadedrichnames.clear();
        this->loadedrichicons.clear();
        // D1: items are gone -> their in-flight thumbnail jobs are stale
        this->pendingThumbs.clear();
    }

    void RichMenu::SetCooldownEnabled(bool Cooldown)
    {
        this->icdown = Cooldown;
    }

    model::comic * RichMenu::GetSelectedItem()
    {
        return this->itms[this->isel];
    }

    s32 RichMenu::GetSelectedIndex()
    {
        return this->isel;
    }

    void RichMenu::SetSelectedIndex(s32 Index)
    {
        if(this->itms.size() > Index)
        {
            this->isel = Index;
            this->fisel = 0;
            if(this->isel > 0)
            {
                u32 div = (this->itms.size() + this->ishow - 1) / this->ishow;
                for(u32 i = 0; i < div; i++)
                {
                    if((this->ishow * i) > this->isel)
                    {
                        this->fisel = this->ishow * (i - 1);
                        break;
                    }
                }
            }
            ReloadItemRenders();
            this->selfact = 255;
            this->pselfact = 0;
        }
    }

    void RichMenu::OnRender(render::Renderer::Ref &Drawer, const s32 X, const s32 Y)
    {
        if(!this->itms.empty())
        {
            s32 cx = X;
            s32 cy = Y;
            s32 cw = this->w;
            s32 ch = this->isize;
            s32 its = this->ishow;
            if(its > this->itms.size()) its = this->itms.size();
            if((its + this->fisel) > this->itms.size()) its = this->itms.size() - this->fisel;
            if(this->loadednames.empty()) ReloadItemRenders();
            for(s32 i = this->fisel; i < (its + this->fisel); i++)
            {
                s32 clrr = this->clr.r;
                s32 clrg = this->clr.g;
                s32 clrb = this->clr.b;
                s32 nr = clrr - 70;
                if(nr < 0) nr = 0;
                s32 ng = clrg - 70;
                if(ng < 0) ng = 0;
                s32 nb = clrb - 70;
                if(nb < 0) nb = 0;
                Color nclr(nr, ng, nb, this->clr.a);
                auto loadedidx = i - this->fisel;
                auto curname = this->loadednames[loadedidx];
                auto curicon = this->loadedicons[loadedidx];
                auto currichname = this->loadedrichnames[loadedidx];
                auto currichicon = this->loadedrichicons[loadedidx];
                if(this->isel == i)
                {
                    Drawer->RenderRectangleFill(this->clr, cx, cy, cw, ch);
                    if(this->selfact < 255)
                    {
                        Drawer->RenderRectangleFill(Color(this->fcs.r, this->fcs.g, this->fcs.b, this->selfact), cx, cy, cw, ch);
                        this->selfact += 48;
                    }
                    else Drawer->RenderRectangleFill(this->fcs, cx, cy, cw, ch);
                }
                else if(this->previsel == i)
                {
                    Drawer->RenderRectangleFill(this->clr, cx, cy, cw, ch);
                    if(this->pselfact > 0)
                    {
                        Drawer->RenderRectangleFill(Color(this->fcs.r, this->fcs.g, this->fcs.b, this->pselfact), cx, cy, cw, ch);
                        this->pselfact -= 48;
                    }
                    else Drawer->RenderRectangleFill(this->clr, cx, cy, cw, ch);
                }
                else Drawer->RenderRectangleFill(this->clr, cx, cy, cw, ch);
                model::comic * itm = this->itms[i];
                s32 xh = render::GetTextureHeight(curname);
                s32 tx = (cx + 25);
                s32 ty;
                if(itm->id.empty()) ty = ((ch - xh) / 2) + cy;
                else ty = (ch/3) - (xh/2) + cy;
                // D1: null-icon guard — the icon slot is null while the async
                // thumbnail is in flight (or failed); render the row without
                // an icon instead of touching a null texture.
                // G3 (t_50b5ae3b): the gate is the pure eligibility decision
                // (thumbpolicy), not "mediaId non-empty": e-hentai rows carry
                // no mediaId but resolve their listing thumb from comic.thumb
                // with zero resolve requests, so any non-null texture for an
                // eligible item draws (the null-icon guard stays).
                if(thumbpolicy::resolveListThumbEligibility(*itm) && curicon != nullptr)
                {
                    float factor = (float)render::GetTextureHeight(curicon)/(float)render::GetTextureWidth(curicon);
                    s32 icw = (this->isize - 10);
                    s32 ich = icw;
                    s32 icx = (cx + 25);
                    s32 icy = (cy + 5);
                    tx = (icx + icw + 25);
                    if(factor < 1)
                    {
                        ich = ich*factor;
                        icy = icy+((this->isize-ich)/2);
                    } else
                    {
                        icw = icw/factor;
                        icx = icx+((this->isize-icw)/2);
                    }
                    Drawer->RenderTexture(curicon, icx, icy, render::TextureRenderOptions(std::nullopt, icw, ich, std::nullopt, std::nullopt, std::nullopt));
                }
                if(!itm->id.empty())
                {
                    s32 rxh = render::GetTextureHeight(currichname);
                    s32 rtx = tx;
                    s32 rty = cy + (ch/3)*2 + ((ch/3) - rxh)/2;
                    if(itm->language != model::CLang::UNKNOWN)
                    {
                        float rfactor = (float)render::GetTextureHeight(currichicon)/(float)render::GetTextureWidth(currichicon);
                        s32 ricw = (ch/3);
                        s32 rich = ricw;
                        s32 ricx = rtx;
                        s32 ricy = (cy + (ch/3)*2);
                        if(rfactor < 1)
                        {
                            rich = rich*rfactor;
                            ricy = ricy+((ricw-rich)/2);
                        }
                        else
                        {
                            ricw = ricw/rfactor;
                            ricx = ricx+((rich-ricw)/2);
                        }
                        rtx = ricx + ricw + 10;
                        Drawer->RenderTexture(currichicon, ricx, ricy, render::TextureRenderOptions(std::nullopt, ricw, rich, std::nullopt, std::nullopt, std::nullopt));
                    }
                    Drawer->RenderTexture(currichname, rtx, rty);
                }
                Drawer->RenderTexture(curname, tx, ty);
                cy += ch;
            }
            if(this->ishow < this->itms.size())
            {
                s32 sccr = this->scb.r;
                s32 sccg = this->scb.g;
                s32 sccb = this->scb.b;
                s32 snr = sccr - 30;
                if(snr < 0) snr = 0;
                s32 sng = sccg - 30;
                if(sng < 0) sng = 0;
                s32 snb = sccb - 30;
                if(snb < 0) snb = 0;
                Color sclr(snr, sng, snb, this->scb.a);
                s32 scx = this->x + (this->w - 20);
                s32 scy = this->y;
                s32 scw = 20;
                s32 sch = (this->ishow * this->isize);
                Drawer->RenderRectangleFill(this->scb, scx, scy, scw, sch);
                s32 fch = ((this->ishow * sch) / this->itms.size());
                s32 fcy = scy + (this->fisel * (sch / this->itms.size()));
                Drawer->RenderRectangleFill(sclr, scx, fcy, scw, fch);
            }
            Drawer->RenderShadowSimple(cx, cy, cw, 5, 160);
        }
    }

    void RichMenu::OnInput(const u64 Down, const u64 Up, const u64 Held, const pu::ui::TouchPoint Pos)
    {
        if(!this->itms.empty())
        {
            if(basestatus == 1)
            {
                auto curtime = std::chrono::steady_clock::now();
                auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(curtime - basetime).count();
                if(diff >= 150)
                {
                    basestatus = 2;
                }
            }
            if(!Pos.IsEmpty())
            {
                s32 cx = this->x;
                s32 cy = this->y;
                s32 cw = this->w;
                s32 ch = this->isize;
                s32 its = this->ishow;
                if(its > this->itms.size()) its = this->itms.size();
                if((its + this->fisel) > this->itms.size()) its = this->itms.size() - this->fisel;
                for(s32 i = this->fisel; i < (this->fisel + its); i++)
                {
                    if(((cx + cw) > Pos.x) && (Pos.x > cx) && ((cy + ch) > Pos.y) && (Pos.y > cy))
                    {
                        this->dtouch = true;
                        this->previsel = this->isel;
                        this->isel = i;
                        (this->onselch)();
                        if(i == this->isel) this->selfact = 255;
                        else if(i == this->previsel) this->pselfact = 0;
                        break;
                    }
                    cy += this->isize;
                }
            }
            else if(this->dtouch)
            {
                if((this->selfact >= 255) && (this->pselfact <= 0))
                {
                    if(this->icdown) this->icdown = false;
                    else (this->onclick)();
                    this->dtouch = false;
                }
            }
            else
            {
                if((Down & HidNpadButton_Down) || (Down & HidNpadButton_StickLDown) || (Held & HidNpadButton_StickRDown))
                {
                    bool move = true;
                    if(Held & HidNpadButton_StickRDown)
                    {
                        move = false;
                        if(basestatus == 0)
                        {
                            basetime = std::chrono::steady_clock::now();
                            basestatus = 1;
                        }
                        else if(basestatus == 2)
                        {
                            basestatus = 0;
                            move = true;
                        }
                    }
                    if(move)
                    {
                        if(this->isel < (this->itms.size() - 1))
                        {
                            if((this->isel - this->fisel) == (this->ishow - 1))
                            {
                                this->fisel++;
                                this->isel++;
                                (this->onselch)();
                                ReloadItemRenders();
                            }
                            else
                            {
                                this->previsel = this->isel;
                                this->isel++;
                                (this->onselch)();
                                if(!this->itms.empty()) for(s32 i = 0; i < this->itms.size(); i++)
                                {
                                    if(i == this->isel) this->selfact = 0;
                                    else if(i == this->previsel) this->pselfact = 255;
                                }
                                ReloadItemRenders();
                            }
                        }
                        else
                        {
                            this->isel = 0;
                            this->fisel = 0;
                            ReloadItemRenders();
                        }
                    }
                }
                else if((Down & HidNpadButton_Up) || (Down & HidNpadButton_StickLUp) || (Held & HidNpadButton_StickRUp))
                {
                    bool move = true;
                    if(Held & HidNpadButton_StickRUp)
                    {
                        move = false;
                        if(basestatus == 0)
                        {
                            basetime = std::chrono::steady_clock::now();
                            basestatus = 1;
                        }
                        else if(basestatus == 2)
                        {
                            basestatus = 0;
                            move = true;
                        }
                    }
                    if(move)
                    {
                        if(this->isel > 0)
                        {
                            if(this->isel == this->fisel)
                            {
                                this->fisel--;
                                this->isel--;
                                (this->onselch)();
                                ReloadItemRenders();
                            }
                            else
                            {
                                this->previsel = this->isel;
                                this->isel--;
                                (this->onselch)();
                                if(!this->itms.empty()) for(s32 i = 0; i < this->itms.size(); i++)
                                {
                                    if(i == this->isel) this->selfact = 0;
                                    else if(i == this->previsel) this->pselfact = 255;
                                }
                                ReloadItemRenders();
                            }
                        }
                        else
                        {
                            this->isel = this->itms.size() - 1;
                            this->fisel = 0;
                            if(this->itms.size() >= this->ishow) this->fisel = this->itms.size() - this->ishow;
                            ReloadItemRenders();
                        }
                    }
                }
                else
                {
                        if(Down & HidNpadButton_A)
                        {
                            if(this->icdown) this->icdown = false;
                            else (this->onclick)();
                        }
                }
            }
        }
    }
    
    void RichMenu::ReloadItemRenders()
    {
        for(u32 i = 0; i < this->loadednames.size(); i++) render::DeleteTexture(this->loadednames[i]);
        for(u32 i = 0; i < this->loadedicons.size(); i++) render::DeleteTexture(this->loadedicons[i]);
        for(u32 i = 0; i < this->loadedrichnames.size(); i++) render::DeleteTexture(this->loadedrichnames[i]);
        // D1 bug fix: this loop deleted loadedrichNAME textures (wrong
        // vector) while leaking every loadedrichICON texture
        for(u32 i = 0; i < this->loadedrichicons.size(); i++) render::DeleteTexture(this->loadedrichicons[i]);
        this->loadednames.clear();
        this->loadedicons.clear();
        this->loadedrichnames.clear();
        this->loadedrichicons.clear();
        // D1: the OLD visible window is being rebuilt below; its in-flight
        // thumbnail jobs are stale (everything visible is re-probed from
        // cache or re-enqueued, so nothing is lost)
        this->pendingThumbs.clear();
        s32 its = this->ishow;
        if(its > this->itms.size()) its = this->itms.size();
        if((its + this->fisel) > this->itms.size()) its = this->itms.size() - this->fisel;
        for(s32 i = this->fisel; i < (its + this->fisel); i++)
        {
            /* name */
            auto strname = this->itms[i]->name;
            auto tex = render::RenderText(this->basefont, strname, theme.textColor);
            this->loadednames.push_back(tex);
            /* icon (D1: async). The old code ran a BLOCKING web::getPath()
               resolve+download per visible item ON the render/input thread
               (up to 5 paced e-hentai GETs per grid movement - minutes of
               freeze on a slow network). Now: a pure cache probe (local FS,
               no network); a miss enqueues a netq IMG_RESOLVE job and the
               slot stays null until ApplyImageResult fills it.
               G3 (t_50b5ae3b): the gate is the pure, host-tested eligibility
               decision (thumbpolicy::listThumbDecision) instead of "mediaId
               non-empty": e-hentai rows resolve their listing thumb from
               comic.thumb with zero resolve requests, so they join the same
               async fill path. Ineligible rows skip the fetch entirely and
               render text-only (the graceful fallback). */
            sdl2::Texture icontex = nullptr;
            std::string cached = web::findCachedThumb(*itms[i]);
            switch(thumbpolicy::listThumbDecision(*itms[i], !cached.empty())) {
                case thumbpolicy::ListThumbDecision::SHOW_CACHED:
                    icontex = render::LoadImageFromFile(cached);
                    break;
                case thumbpolicy::ListThumbDecision::FETCH:
                    this->enqueueThumb(i);
                    break;
                case thumbpolicy::ListThumbDecision::TEXT_ONLY:
                default:
                    break;
            }
            this->loadedicons.push_back(icontex);
            /* rich name */
            auto rstrname = this->itms[i]->id;
            auto rtex = render::RenderText(this->richfont, rstrname, theme.textColor);
            this->loadedrichnames.push_back(rtex);
            /* rich icon */
            auto rstricon = fs::getFlagPath(itms[i]->language);
            auto ricontex = render::LoadImageFromFile(rstricon);
            this->loadedrichicons.push_back(ricontex);
        }
    }

    // ---- D1 (t_1f847469): async listing thumbnails ------------------------

    void RichMenu::enqueueThumb(s32 itemIndex)
    {
        // The netq worker resolves (+ downloads, cache-first) the listing
        // thumbnail; the completion arrives at ApplyImageResult. Enqueueing
        // is a mutex-guarded deque push - never blocks the UI thread.
        int seq = netq::enqueueImageResolve(*this->itms[itemIndex], 1, true);
        this->pendingThumbs[seq] = PendingThumb{itemIndex, this->itms[itemIndex]};
    }

    void RichMenu::ApplyImageResult(const netq::Result &res)
    {
        if(res.kind != netq::JobKind::IMG_DOWNLOAD && res.kind != netq::JobKind::IMG_RESOLVE)
            return;
        auto it = this->pendingThumbs.find(res.seq);
        if(it == this->pendingThumbs.end())
            return; // not ours (stale job or another screen's)
        PendingThumb pt = it->second;
        this->pendingThumbs.erase(it);
        if(!thumbpolicy::shouldApplyImageResult(true, true, res.ok,
                                                !res.path.empty() && fs::imageCacheFilePresent(res.path)))
            return; // failed: the slot stays null until the next reload
        // The item must STILL be the same comic (pointer identity: a page
        // change replaces every itms entry) and inside the visible window.
        if(pt.itemIndex < 0 || pt.itemIndex >= (s32)this->itms.size())
            return;
        if(this->itms[pt.itemIndex] != pt.comic)
            return;
        s32 its = this->ishow;
        if(its > (s32)this->itms.size()) its = (s32)this->itms.size();
        if(pt.itemIndex < this->fisel || pt.itemIndex >= this->fisel + its)
            return; // scrolled away; the next reload re-probes the cache
        s32 slot = pt.itemIndex - this->fisel;
        if(slot < 0 || slot >= (s32)this->loadedicons.size())
            return;
        if(this->loadedicons[slot] != nullptr)
            return; // already filled
        sdl2::Texture tex = render::LoadImageFromFile(res.path);
        if(tex == nullptr)
            return;
        this->loadedicons[slot] = tex;
    }
}