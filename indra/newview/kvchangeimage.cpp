/**
 * @file kvchangeimage.cpp
 * @brief S24 Change Image: the body of the change item image window, one custom-drawn view
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "llviewerprecompiledheaders.h"

#include "kvchangeimage.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llfloater.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "llfontdx.h"
#include "lliconctrl.h"
#include "lllocalcliprect.h"
#include "lltextbox.h"
#include "llthumbnailctrl.h"
#include "llviewercontrol.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Change Image                                                         |
// |                                                                          |
// | The item plate, the framed picture (the real thumbnail control sits in   |
// | the frame), six action tiles and the hovered action's name. The floater |
// | does everything; this view reads and presses its hidden buttons.        |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVChangeImageView> r("kv_changeimage_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kFrame(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);

    enum HitKind { H_DISP = 1, H_TILE };

    // the six actions: the classic button, and the floater string that names it
    struct TileInfo { const char* button; const char* label; };
    const S32 kTileCount = 6;
    const TileInfo kTiles[kTileCount] = {
        { "upload_local",         "tooltip_upload_local" },
        { "upload_snapshot",      "tooltip_upload_snapshot" },
        { "use_texture",          "tooltip_use_texture" },
        { "copy_to_clipboard",    "tooltip_copy_to_clipboard" },
        { "paste_from_clipboard", "tooltip_paste_from_clipboard" },
        { "remove_image",         "tooltip_remove_image" }
    };

    const S32 kPicture = 256;
}

struct KVChangeImageView::Impl
{
    struct Hit { LLRect rect; S32 kind = 0; S32 a = 0; };

    explicit Impl(KVChangeImageView& view) : v(view) {}

    KVChangeImageView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;

    S32 pad() const { return 12; }
    S32 headRow() const { return lh + 8; }
    S32 whoH() const { return lh + 18; }
    S32 picH() const { return kPicture + 22; }
    S32 tileH() const { return 40; }
    S32 hintH() const { return lh + 18; }
    S32 foot() const { return lh + 10; }
    S32 contentHeight() const
    {
        return pad() + headRow() + 10 + whoH() + 10 + picH() + 10 + tileH() + 10 + hintH() + 12 + foot();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        hits.push_back(h);
    }

    LLFloater* floater() { return v.getParentByType<LLFloater>(); }
    template <class T> T* find(const char* name)
    {
        LLFloater* fl = floater();
        return fl ? fl->findChild<T>(name) : nullptr;
    }
    void glyph(S32 tile, F32 cx, F32 cy, const LLColor4& c);
    void press(const Hit& h);
};

KVChangeImageView::KVChangeImageView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVChangeImageView::~KVChangeImageView()
{
    delete mImpl;
}

S32 KVChangeImageView::desiredWidth()
{
    return 340;
}

S32 KVChangeImageView::desiredHeight()
{
    mImpl->lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight();
}

// +--------------------------------------------------------------------------+
// | DRAWING                                                                  |
// +--------------------------------------------------------------------------+

// the line drawing of each action, centred on (cx, cy)
void KVChangeImageView::Impl::glyph(S32 tile, F32 cx, F32 cy, const LLColor4& c)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    const S32 x = (S32)cx, y = (S32)cy;
    auto line = [&](S32 x1, S32 y1, S32 x2, S32 y2)
    {
        dx_line_2d(x + x1, y + y1, x + x2, y + y2, c);
        dx_line_2d(x + x1 + 1, y + y1, x + x2 + 1, y + y2, c);
    };
    switch (tile)
    {
    case 0: // upload: arrow up over a base
        line(0, -6, 0, 6);
        line(-5, 1, 0, 6);
        line(5, 1, 0, 6);
        line(-8, -9, 8, -9);
        break;
    case 1: // snapshot: camera body and lens
        dx_rect_2d(x - 9, y + 6, x + 9, y - 7, c, false);
        fillCircle((F32)x, (F32)y - 0.5f, 4.f, c, 14);
        fillCircle((F32)x, (F32)y - 0.5f, 2.2f, kFrame, 12);
        line(-4, 8, 3, 8);
        break;
    case 2: // texture: the row icon
        kv_draw_type_glyph(KV_ICON_TEXTURE, x - 7, y - 7, c);
        break;
    case 3: // copy: two sheets
        dx_rect_2d(x - 2, y + 8, x + 9, y - 3, c, false);
        dx_rect_2d(x - 8, y + 3, x + 3, y - 8, c, false);
        break;
    case 4: // paste: a board with a clip
        dx_rect_2d(x - 7, y + 7, x + 7, y - 9, c, false);
        dx_rect_2d(x - 3, y + 10, x + 3, y + 5, c, true);
        line(-3, 0, 3, 0);
        line(-3, -4, 3, -4);
        break;
    default: // remove: the row trash icon
        kv_draw_type_glyph(KV_ICON_TRASH, x - 7, y - 7, c);
        break;
    }
}

void KVChangeImageView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    themeColors(theme, m.colA, m.colB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();

    LLFloater* floater = m.floater();
    LLThumbnailCtrl* thumb = m.find<LLThumbnailCtrl>("item_thumbnail");
    LLIconCtrl* icon = m.find<LLIconCtrl>("item_type_icon");
    LLUICtrl* name = m.find<LLUICtrl>("item_name");
    LLTextBox* multiple = m.find<LLTextBox>("multiple_lbl");
    if (!floater || !thumb) { return; }

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    const S32 cw = m.W - pad * 2;
    S32 y = m.H - pad;

    // header: the S24 mark and DISP
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("CHANGE IMAGE"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dr(m.W - pad - dw, y - 2, m.W - pad, y - h + 2);
        const bool hov = m.over(dr);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(dr, hov ? withAlpha(m.colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        dx_rect_2d(dr, hov ? withAlpha(m.colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(m.text, disp, sm, (dr.mLeft + dr.mRight) / 2, (dr.mTop + dr.mBottom) / 2, hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        m.addHit(dr, H_DISP);
        y -= h + 10;
    }

    // the plate: icon, name, ITEM or FOLDER or SEVERAL
    const bool single = !name || name->getValue().asString() != floater->getString("multiple_item_names");
    {
        const S32 h = m.whoH();
        const LLRect pr(pad, y, pad + cw, y - h);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(pr, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(pr, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        S32 x = pr.mLeft + 10;
        const S32 mid = (pr.mTop + pr.mBottom) / 2;
        if (icon)
        {
            if (single)
            {
                LLRect ir;
                localRectToOtherView(LLRect(x, mid + 8, x + 16, mid - 8), &ir, floater);
                icon->setShape(ir);
                x += 24;
            }
        }
        const bool folder = floater->getTitle() == floater->getString("title_folder_thumbnail");
        const std::string kind = !single ? kvtr("SEVERAL") : (folder ? kvtr("FOLDER") : kvtr("ITEM"));
        const S32 kw = sm->getWidth(kind);
        addText(m.text, kind, sm, pr.mRight - 10, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        const std::string nm = name ? name->getValue().asString() : std::string();
        addText(m.text, fitText(bold, nm, pr.mRight - 10 - kw - 10 - x), bold, x, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (name && !single) { setToolTip(name->getToolTip()); }
        y -= h + 10;
    }

    // the picture frame
    bool empty = false;
    {
        const S32 h = m.picH();
        const LLRect card(pad, y, pad + cw, y - h);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(card, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(card, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        const S32 left = (card.mLeft + card.mRight) / 2 - kPicture / 2;
        const LLRect fr(left, card.mTop - 11, left + kPicture, card.mTop - 11 - kPicture);
        dx_rect_2d(fr, kFrame, true);

        const bool several = multiple && multiple->getVisible();
        empty = thumb->getValue().asUUID().isNull();
        // the real thumbnail control draws the picture inside the frame
        thumb->setVisible(!several && !empty);
        LLRect tr;
        localRectToOtherView(fr, &tr, floater);
        thumb->setShape(tr);

        if (several || empty)
        {
            const std::string head = several ? kvtr("MULTIPLE IMAGES") : kvtr("NO IMAGE YET");
            const std::string sub = several ? kvtr("Each item has its own") : kvtr("Drop a texture here, or pick an action below");
            addText(m.text, fitText(bold, head, kPicture - 24), bold, (fr.mLeft + fr.mRight) / 2, (fr.mTop + fr.mBottom) / 2 + m.lh / 2 + 3, kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
            addText(m.text, fitText(sm, sub, kPicture - 24), sm, (fr.mLeft + fr.mRight) / 2, (fr.mTop + fr.mBottom) / 2 - m.lh / 2 - 3, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        dx_rect_2d(fr, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
        y -= h + 10;
    }

    // the six actions
    S32 hovered = -1;
    {
        const S32 h = m.tileH();
        const S32 gap = 6;
        const S32 tw = (cw - gap * (kTileCount - 1)) / kTileCount;
        for (S32 i = 0; i < kTileCount; ++i)
        {
            const LLRect tr(pad + i * (tw + gap), y, pad + i * (tw + gap) + tw, y - h);
            LLButton* b = m.find<LLButton>(kTiles[i].button);
            const bool enabled = b && b->getEnabled();
            const bool hov = enabled && m.over(tr);
            if (hov) { hovered = i; }
            const LLColor4 tint = i == 5 ? kBad : m.colA;
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(tr, hov ? withAlpha(tint, 0.16f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.03f : 0.015f), true);
            dx_rect_2d(tr, hov ? withAlpha(tint, 0.8f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.12f : 0.06f), false);
            m.glyph(i, (F32)(tr.mLeft + tr.mRight) / 2.f, (F32)(tr.mTop + tr.mBottom) / 2.f, hov ? tint : (enabled ? kDim : withAlpha(kMute, 0.4f)));
            if (enabled) { m.addHit(tr, H_TILE, i); }
        }
        y -= h + 10;
    }

    // the name of the hovered action
    {
        const S32 h = m.hintH();
        const LLRect hr(pad, y, pad + cw, y - h);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(hr, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(hr, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        std::string label = kvtr("Hover an action to see what it does");
        bool lit = false;
        if (hovered >= 0 && floater->hasString(kTiles[hovered].label))
        {
            label = floater->getString(kTiles[hovered].label);
            lit = true;
        }
        addText(m.text, fitText(sm, label, cw - 12), sm, (hr.mLeft + hr.mRight) / 2, (hr.mTop + hr.mBottom) / 2, lit ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }

    // state line
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, LLColor4(1.f, 1.f, 1.f, 0.10f));
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, LLColor4(0.24f, 0.86f, 0.59f, 1.f));
        addText(m.text, fitText(sm, kvtr("Drop a texture on the picture to use it"), m.W - pad * 2 - 14), sm, pad + 14, h / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVChangeImageView::Impl::press(const Hit& h)
{
    if (h.kind == H_DISP)
    {
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
    }
    else if (h.kind == H_TILE)
    {
        if (LLButton* b = find<LLButton>(kTiles[std::clamp(h.a, 0, kTileCount - 1)].button)) { b->onCommit(); }
    }
}

bool KVChangeImageView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Impl::Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVChangeImageView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVChangeImageView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
