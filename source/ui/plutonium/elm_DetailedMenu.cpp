#include "ui/plutonium/elm_DetailedMenu.hpp"
#include "fs.hpp"
#include "thumb_policy.hpp"
#include "search_path.hpp"
#include "text_fit.hpp"
#include "v21_ui.hpp"
#include "browse_grid.hpp"

#include <algorithm>
#include <pu/ui/ui_TouchInput.hpp>
#include <utility>

extern model::theme theme;
namespace pu::ui::elm
{
    namespace {
        s32 squareFitWidth(sdl2::Texture texture, s32 side) {
            if(texture == nullptr) return 0;
            const s32 width = render::GetTextureWidth(texture);
            const s32 height = render::GetTextureHeight(texture);
            if(width <= 0 || height <= 0) return 0;
            const float scale = std::min(1.0f, std::min((float)side / width, (float)side / height));
            return (s32)(width * scale);
        }

        Color badgeColor(designui::BadgeRole role) {
            switch(role) {
                case designui::BadgeRole::Accent: return theme.accent;
                case designui::BadgeRole::StatusOk: return theme.statusOk;
                case designui::BadgeRole::StatusWarn: return theme.statusWarn;
                case designui::BadgeRole::TextSecondary:
                default: return theme.textSecondary;
            }
        }

        designui::Variant activeVariant() {
            if(theme.accentVariant) return designui::Variant::Accent;
            if(theme.lightVariant) return designui::Variant::Light;
            return designui::Variant::Dark;
        }
    }

    RichMenu::RichMenu(s32 X, s32 Y, s32 Width, Color OptionColor, s32 ItemSize, s32 ItemsToShow) : Element::Element()
    {
        this->x = X;
        this->y = Y;
        this->w = Width;
        this->clr = OptionColor;
        this->scb = { 110, 110, 110, 255 };
        this->isize = ItemSize;
        this->itemWindowSize = ItemsToShow;
        this->rowWindowSize = ItemsToShow;
        this->columns = 1;
        this->previsel = 0;
        this->isel = 0;
        this->fisel = 0;
        this->selfact = 255;
        this->pselfact = 0;
        this->onselch = [&](){};
        this->icdown = false;
        this->touchPressedItem = -1;
        this->touchLastItem = -1;
        this->crossSiteRows = false;
        this->fcs = { 40, 40, 40, 255 };
        this->focusRingColor = { 0, 0, 0, 0 };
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
        return (this->isize * this->rowWindowSize);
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
        return this->itemWindowSize;
    }

    void RichMenu::SetNumberOfItemsToShow(s32 ItemsToShow)
    {
        this->itemWindowSize = std::max(0, ItemsToShow);
        this->rowWindowSize = (this->itemWindowSize + this->columns - 1) / this->columns;
        this->itemWindowSize = browsegrid::visibleItemCount(this->rowWindowSize, this->columns);
    }

    void RichMenu::SetNumberOfColumns(s32 Columns)
    {
        this->columns = browsegrid::columnCount(Columns);
        this->itemWindowSize = browsegrid::visibleItemCount(this->rowWindowSize, this->columns);
        this->fisel = (this->fisel / this->columns) * this->columns;
        if(!this->itms.empty())
            this->fisel = browsegrid::firstItemForSelection(
                this->isel, this->itms.size(), this->rowWindowSize, this->columns);
        ReloadItemRenders();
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

    void RichMenu::SetFocusRingColor(Color Color)
    {
        this->focusRingColor = Color;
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

    void RichMenu::SetCrossSiteRows(bool enabled)
    {
        this->crossSiteRows = enabled;
        ReloadItemRenders();
    }

    void RichMenu::AddItem(model::comic * comic)
    {
        this->itms.push_back(comic);
    }

    void RichMenu::ClearItems()
    {
        for(auto texture : this->loadednames) render::DeleteTexture(texture);
        for(auto texture : this->loadedicons) render::DeleteTexture(texture);
        for(auto texture : this->loadedrichnames) render::DeleteTexture(texture);
        for(auto texture : this->loadedrichicons) render::DeleteTexture(texture);
        for(const auto &row : this->loadedbadges)
            for(auto texture : row) render::DeleteTexture(texture);
        this->itms.clear();
        this->touchDrag.End();
        this->touchPressedItem = -1;
        this->touchLastItem = -1;
        this->loadednames.clear();
        this->loadedicons.clear();
        this->loadedrichnames.clear();
        this->loadedrichicons.clear();
        this->loadedbadges.clear();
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
            if(this->columns > 1)
            {
                this->fisel = browsegrid::firstItemForSelection(
                    this->isel, this->itms.size(), this->rowWindowSize, this->columns);
            }
            else if(this->isel > 0)
            {
                u32 div = (this->itms.size() + this->itemWindowSize - 1) / this->itemWindowSize;
                for(u32 i = 0; i < div; i++)
                {
                    if((this->itemWindowSize * i) > this->isel)
                    {
                        this->fisel = this->itemWindowSize * (i - 1);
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
            const s32 cols = browsegrid::columnCount(this->columns);
            const s32 cellWidth = cols > 1 ? std::max(1, (this->w - 20) / cols) : this->w;
            const s32 firstItem = (this->fisel / cols) * cols;
            const s32 totalRows = browsegrid::rowCount(this->itms.size(), cols);
            const s32 firstRow = firstItem / cols;
            const s32 visibleRows = std::max(0, std::min(this->rowWindowSize, totalRows - firstRow));
            const s32 ch = this->isize;
            s32 its = this->itemWindowSize;
            if(its > (s32)this->itms.size() - firstItem) its = (s32)this->itms.size() - firstItem;

            if(this->loadednames.empty()) ReloadItemRenders();
            for(s32 slot = 0; slot < its; slot++)
            {
                const s32 i = firstItem + slot;
                const s32 cx = X + (slot % cols) * cellWidth;
                const s32 cy = Y + (slot / cols) * ch;
                const s32 cw = cols > 1 ? cellWidth : this->w;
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
                auto loadedidx = slot;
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
                    for(s32 ring = 0; ring < 3; ring++)
                    {
                        Drawer->RenderRoundedRectangle(this->focusRingColor,
                            cx + 4 + ring, cy + 4 + ring,
                            cw - 8 - (ring * 2), ch - 8 - (ring * 2),
                            std::max(0, 12 - ring));
                    }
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
                    const s32 bandHeight = ch / 3;
                    const s32 bandY = cy + (ch / 3) * 2;
                    s32 rtx = tx;
                    if(currichicon != nullptr)
                    {
                        const s32 sourceWidth = render::GetTextureWidth(currichicon);
                        const s32 sourceHeight = render::GetTextureHeight(currichicon);
                        if(sourceWidth > 0 && sourceHeight > 0)
                        {
                            const float scale = std::min(1.0f, std::min(
                                (float)bandHeight / sourceWidth,
                                (float)bandHeight / sourceHeight));
                            const s32 ricw = (s32)(sourceWidth * scale);
                            const s32 rich = (s32)(sourceHeight * scale);
                            const s32 ricx = rtx;
                            const s32 ricy = bandY + (bandHeight - rich) / 2;
                            rtx = ricx + ricw + 10;
                            Drawer->RenderTexture(currichicon, ricx, ricy,
                                render::TextureRenderOptions(std::nullopt, ricw, rich,
                                    std::nullopt, std::nullopt, std::nullopt));
                        }
                    }
                    if(currichname != nullptr)
                    {
                        const s32 rich = render::GetTextureHeight(currichname);
                        const s32 ricy = bandY + (bandHeight - rich) / 2;
                        Drawer->RenderTexture(currichname, rtx, ricy);
                        rtx += render::GetTextureWidth(currichname) + 8;
                    }
                    if(loadedidx >= 0 && loadedidx < (s32)this->loadedbadges.size())
                    {
                        for(auto badgeTexture : this->loadedbadges[loadedidx])
                        {
                            if(badgeTexture == nullptr) continue;
                            const s32 badgeHeight = render::GetTextureHeight(badgeTexture);
                            const s32 badgeY = bandY + (bandHeight - badgeHeight) / 2;
                            Drawer->RenderTexture(badgeTexture, rtx, badgeY);
                            rtx += render::GetTextureWidth(badgeTexture) + 8;
                        }
                    }
                }
                Drawer->RenderTexture(curname, tx, ty);
            }
            if(this->itemWindowSize < this->itms.size())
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
                s32 sch = (this->rowWindowSize * this->isize);
                Drawer->RenderRectangleFill(this->scb, scx, scy, scw, sch);
                const auto thumb = browsegrid::scrollbarThumb(
                    this->itms.size(), firstItem, visibleRows, cols, sch, scy);
                Drawer->RenderRectangleFill(sclr, scx, thumb.y, scw, thumb.height);
            }
            Drawer->RenderShadowSimple(X, Y + (visibleRows * ch), this->w, 5, 160);
        }
    }

    void RichMenu::OnInput(const u64 Down, const u64 Up, const u64 Held, const pu::ui::TouchPoint Pos)
    {
        const auto inputTime = std::chrono::steady_clock::now();
        const bool repeatDown = this->dpadDownRepeat.update(
            (Down & HidNpadButton_Down) != 0, (Held & HidNpadButton_Down) != 0, inputTime);
        const bool repeatUp = this->dpadUpRepeat.update(
            (Down & HidNpadButton_Up) != 0, (Held & HidNpadButton_Up) != 0, inputTime);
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
                const s32 cols = browsegrid::columnCount(this->columns);
                const s32 firstItem = (this->fisel / cols) * cols;
                const s32 totalRows = browsegrid::rowCount(this->itms.size(), cols);
                const s32 visibleRows = std::max(0, std::min(this->rowWindowSize,
                    totalRows - (firstItem / cols)));
                const s32 contentWidth = cols > 1 ? this->w - 20 : this->w;
                const s32 hit = browsegrid::hitTest(Pos.x, Pos.y,
                    this->GetProcessedX(), this->GetProcessedY(), contentWidth, this->isize,
                    firstItem, visibleRows, cols, this->itms.size());
                if(!this->touchDrag.IsActive())
                {
                    if(hit >= 0 && Pos.IsPressed())
                    {
                        this->touchDrag.Begin(Pos.y);
                        this->touchPressedItem = hit;
                        this->touchLastItem = hit;
                        if(hit != this->isel)
                        {
                            this->previsel = this->isel;
                            this->isel = hit;
                            (this->onselch)();
                            this->selfact = 255;
                            this->pselfact = 0;
                        }
                    }
                    return;
                }
                const s32 rowDelta = this->touchDrag.Move(Pos.y, this->isize);
                if(this->touchDrag.IsDragging())
                {
                    this->touchLastItem = -1;
                    if(rowDelta != 0)
                    {
                        const s32 first = browsegrid::scrollFirstItem(this->fisel, rowDelta,
                            this->itms.size(), visibleRows, cols);
                        if(first != this->fisel)
                        {
                            this->fisel = first;
                            const s32 next = browsegrid::keepVisibleSelection(this->isel,
                                this->fisel, this->itms.size(), visibleRows, cols);
                            if(next != this->isel)
                            {
                                this->previsel = this->isel;
                                this->isel = next;
                                (this->onselch)();
                                this->selfact = 0;
                                this->pselfact = 255;
                            }
                            ReloadItemRenders();
                        }
                    }
                }
                else
                {
                    this->touchLastItem = hit;
                }
                return;
            }
            if(this->touchDrag.IsActive())
            {
                const bool isTap = this->touchDrag.End();
                if(isTap && this->touchPressedItem >= 0 &&
                   this->touchLastItem == this->touchPressedItem)
                {
                    if(this->icdown) this->icdown = false;
                    else (this->onclick)();
                }
                this->touchPressedItem = -1;
                this->touchLastItem = -1;
                return;
            }
            else
            {
                if(repeatDown || (Down & HidNpadButton_StickLDown) || (Held & HidNpadButton_StickRDown))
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
                        if(this->columns > 1)
                        {
                            const s32 next = browsegrid::stepVertical(
                                this->isel, (s32)this->itms.size(), this->columns, 1);
                            if(next != this->isel)
                            {
                                this->previsel = this->isel;
                                this->isel = next;
                                this->fisel = browsegrid::firstItemForSelection(
                                    this->isel, this->itms.size(), this->rowWindowSize, this->columns);
                                (this->onselch)();
                                this->selfact = 0;
                                this->pselfact = 255;
                                ReloadItemRenders();
                            }
                        }
                        else if(this->isel < (this->itms.size() - 1))
                        {
                            if((this->isel - this->fisel) == (this->itemWindowSize - 1))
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
                else if(repeatUp || (Down & HidNpadButton_StickLUp) || (Held & HidNpadButton_StickRUp))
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
                        if(this->columns > 1)
                        {
                            const s32 next = browsegrid::stepVertical(
                                this->isel, (s32)this->itms.size(), this->columns, -1);
                            if(next != this->isel)
                            {
                                this->previsel = this->isel;
                                this->isel = next;
                                this->fisel = browsegrid::firstItemForSelection(
                                    this->isel, this->itms.size(), this->rowWindowSize, this->columns);
                                (this->onselch)();
                                this->selfact = 0;
                                this->pselfact = 255;
                                ReloadItemRenders();
                            }
                        }
                        else if(this->isel > 0)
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
                            if(this->itms.size() >= this->itemWindowSize) this->fisel = this->itms.size() - this->itemWindowSize;
                            ReloadItemRenders();
                        }
                    }
                }
                else if(this->columns > 1 && (Down & HidNpadButton_Left))
                {
                    const s32 next = browsegrid::stepHorizontal(
                        this->isel, (s32)this->itms.size(), this->columns, -1);
                    if(next != this->isel)
                    {
                        this->previsel = this->isel;
                        this->isel = next;
                        (this->onselch)();
                        this->selfact = 0;
                        this->pselfact = 255;
                        ReloadItemRenders();
                    }
                }
                else if(this->columns > 1 && (Down & HidNpadButton_Right))
                {
                    const s32 next = browsegrid::stepHorizontal(
                        this->isel, (s32)this->itms.size(), this->columns, 1);
                    if(next != this->isel)
                    {
                        this->previsel = this->isel;
                        this->isel = next;
                        (this->onselch)();
                        this->selfact = 0;
                        this->pselfact = 255;
                        ReloadItemRenders();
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
        for(u32 i = 0; i < this->loadedrichicons.size(); i++) render::DeleteTexture(this->loadedrichicons[i]);
        for(const auto &row : this->loadedbadges)
            for(auto texture : row) render::DeleteTexture(texture);
        this->loadednames.clear();
        this->loadedicons.clear();
        this->loadedrichnames.clear();
        this->loadedrichicons.clear();
        this->loadedbadges.clear();
        // Keep in-flight jobs for rows that remain visible. Jobs for rows
        // that left the window are discarded by the identity/window checks.
        const s32 cols = browsegrid::columnCount(this->columns);
        const s32 cellWidth = cols > 1 ? std::max(1, (this->w - 20) / cols) : this->w;
        const s32 firstItem = (this->fisel / cols) * cols;
        s32 its = this->itemWindowSize;
        if(its > (s32)this->itms.size() - firstItem) its = (s32)this->itms.size() - firstItem;

        for(auto pending = this->pendingThumbs.begin(); pending != this->pendingThumbs.end();)
        {
            const PendingThumb &thumb = pending->second;
            const bool visible = thumb.itemIndex >= firstItem &&
                thumb.itemIndex < firstItem + its;
            const bool sameItem = thumb.itemIndex >= 0 &&
                thumb.itemIndex < (s32)this->itms.size() &&
                this->itms[thumb.itemIndex] == thumb.comic;
            if(!visible || !sameItem) pending = this->pendingThumbs.erase(pending);
            else ++pending;
        }
        for(s32 slot = 0; slot < its; slot++)
        {
            const s32 i = firstItem + slot;
            const s32 cellX = this->x + (slot % cols) * cellWidth;
            model::comic *item = this->itms[i];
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
            const bool thumbEligible = thumbpolicy::resolveListThumbEligibility(*item);
            std::string cached = thumbEligible ? web::findCachedThumb(*item) : std::string();
            switch(thumbpolicy::listThumbDecision(*item, !cached.empty())) {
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

            sdl2::Texture ricontex = nullptr;
            if(!item->id.empty()) {
                if(item->language != model::CLang::UNKNOWN) {
                    ricontex = render::LoadImageFromFile(fs::getFlagPath(item->language));
                } else {
                    ricontex = render::RenderText(this->richfont, designui::utf8(0xF1AB), theme.textSecondary);
                }
            }
            this->loadedrichicons.push_back(ricontex);

            std::vector<designui::Badge> badges;
            if(!item->id.empty()) {
                badges = designui::rowBadges(
                    web::hasAllCachedPages(*item), searchpath::isAiGenerated(*item),
                    this->crossSiteRows, item->site, activeVariant());
            }
            auto measureBadge = [&](const designui::Badge &badge) {
                return (int)render::GetTextWidth(this->richfont, designui::utf8(badge.glyph));
            };
            const s32 textStart = cellX + (thumbEligible && icontex != nullptr
                ? (cols > 1 ? this->isize + 40 : 151) : 25);
            const s32 rightEdge = cols > 1 ? cellX + cellWidth : this->x + this->w - 20;
            const int available = std::max(0, rightEdge - textStart);
            const int languageWidth = squareFitWidth(ricontex, this->isize / 3);
            const int idNaturalWidth = item->id.empty()
                ? 0 : (int)render::GetTextWidth(this->richfont, item->id);
            const designui::RowMetadataFit metadata = designui::fitRowMetadata(
                available, languageWidth, idNaturalWidth, badges, measureBadge);

            int badgeWidth = 0;
            for(const designui::Badge &badge : metadata.badges)
                badgeWidth += measureBadge(badge);
            if(metadata.badges.size() > 1)
                badgeWidth += (int)(metadata.badges.size() - 1) * 8;
            const int titleWidth = std::max(0, available - badgeWidth -
                (metadata.badges.empty() ? 0 : (int)metadata.badges.size() * 8));
            const std::string fittedTitle = textfit::fitLineToWidth(item->name, titleWidth,
                [&](const std::string &text) {
                    return (int)render::GetTextWidth(this->basefont, text);
                });
            this->loadednames.push_back(render::RenderText(this->basefont, fittedTitle, theme.textPrimary));

            const std::string fittedId = item->id.empty() ? std::string() :
                textfit::fitLineToWidth(item->id, metadata.idWidth,
                    [&](const std::string &text) {
                        return (int)render::GetTextWidth(this->richfont, text);
                    });
            this->loadedrichnames.push_back(item->id.empty()
                ? nullptr : render::RenderText(this->richfont, fittedId, theme.textSecondary));

            std::vector<sdl2::Texture> badgeTextures;
            badgeTextures.reserve(metadata.badges.size());
            for(const designui::Badge &badge : metadata.badges)
                badgeTextures.push_back(render::RenderText(
                    this->richfont, designui::utf8(badge.glyph), badgeColor(badge.role)));
            this->loadedbadges.push_back(std::move(badgeTextures));
        }
    }

    // ---- D1 (t_1f847469): async listing thumbnails ------------------------

    void RichMenu::enqueueThumb(s32 itemIndex)
    {
        model::comic *comic = this->itms[itemIndex];
        for(const auto &pending : this->pendingThumbs)
        {
            if(pending.second.itemIndex == itemIndex && pending.second.comic == comic)
                return;
        }
        // The netq worker resolves (+ downloads, cache-first) the listing
        // thumbnail; the completion arrives at ApplyImageResult. Enqueueing
        // is a mutex-guarded deque push - never blocks the UI thread.
        int seq = netq::enqueueImageResolve(*comic, 1, true);
        this->pendingThumbs[seq] = PendingThumb{itemIndex, comic};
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
        s32 its = this->itemWindowSize;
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
        render::DeleteTexture(tex);
        // The worker has persisted the image to the shared cache. Rebuild
        // this visible window so its title and metadata fit the new thumb.
        ReloadItemRenders();
    }
}