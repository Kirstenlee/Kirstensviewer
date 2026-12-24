/**
 * @file kvtexpreview.cpp
 * @brief S24 Texture Preview: the body of the texture item window, one custom-drawn view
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

#include "kvtexpreview.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llavatarnamecache.h"
#include "llbutton.h"
#include "llclipboard.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpreviewtexture.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Texture Preview                                                      |
// |                                                                          |
// | The image is the hero and takes whatever room the window has. FIT scales  |
// | it into the room, 1:1 shows real pixels (drag to pan), the alpha grid    |
// | shows through a transparent texture. The image itself is drawn by the    |
// | same texture path the classic window used; this view only decides where. |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVTexView> r("kv_tex_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    enum HitKind { H_THEME = 1, H_FIT, H_ONE, H_GRID, H_RATIO, H_KEEP, H_DISCARD, H_SAVE, H_COPYTOINV, H_COPYID, H_IMAGE };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }

    const S32 kRatioCount = 6;
    const char* const kRatioName[kRatioCount] = { KVTR_NOOP("FREE"), "1:1", "4:3", "16:9", "3:4", "9:16" };
    const F32 kRatioValue[kRatioCount] = { 0.f, 1.f, 4.f / 3.f, 16.f / 9.f, 3.f / 4.f, 9.f / 16.f };
}

struct KVTexView::Hit
{
    LLRect rect;
    S32 kind = 0;
    S32 a = 0;
};

struct KVTexView::Impl
{
    explicit Impl(KVTexView& view) : v(view) {}

    KVTexView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    bool pressed = false;
    F64 pressAt = -10.0;

    bool fit = true;
    bool grid = true;
    S32 panX = 0;
    S32 panY = 0;
    bool panning = false;
    S32 panFromX = 0, panFromY = 0, panStartX = 0, panStartY = 0;
    LLRect imageRect;
    F64 copiedAt = -10.0;

    // ---- sizes, from the line height ----
    S32 pad() const { return 10; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 imgFootHeight() const { return lh + 10; }
    S32 ratioRow() const { return lh + 12; }
    S32 actionHeight() const { return lh * 2 + 16; }
    S32 metaRow() const { return lh + 8; }
    S32 footHeight() const { return lh + 10; }
    S32 minImage() const { return 110; }
    // everything but the image area
    S32 fixedHeight(bool controls) const
    {
        S32 h = pad() + headRow() * 2 + 8;
        if (controls) { h += lh + 3 + fieldHeight() + 8; }
        h += imgFootHeight() + 8;
        if (controls) { h += ratioRow() + 8 + actionHeight() + 10; }
        h += metaRow() * 3 + 4 + footHeight();
        return h;
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& rc) const { return over(rc) && nowSec() - pressAt < (pressed ? 2.0 : 0.18); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        hits.push_back(h);
    }

    LLPreviewTexture* floater() { return v.getParentByType<LLPreviewTexture>(); }
    const LLInventoryItem* item() { LLPreviewTexture* f = floater(); return f ? f->getItem() : nullptr; }
    void button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind);
    void chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a = 0);
    void tool(const LLRect& rc, const std::string& label, bool on, S32 kind);
    void syncBoxes(LLPreviewTexture* fl, bool controls, const LLRect& desc, const LLRect& ratio);
    void drawImage(LLPreviewTexture* fl, LLViewerFetchedTexture* tex, bool dims_known, S32 iw, S32 ih);
    void press(const Hit& h);
    void clickButton(const char* name);
};

KVTexView::KVTexView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVTexView::~KVTexView()
{
    delete mImpl;
}

S32 KVTexView::minimumHeight()
{
    mImpl->lh = std::max(DXFont::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->fixedHeight(true) + mImpl->minImage();
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVTexView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLColor4 tint = tone == 1 ? kGood : (tone == 2 ? kBad : colA);
    const bool hov = enabled && over(rc);
    const bool down = hov && lit(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, tint, enabled, hov, down, false, tone != 0))
    {
        fillChamfer(rc, 8, down ? withAlpha(tint, 0.55f) : mix(kGlass, tint, hov ? 0.30f : 0.16f), mix(kGlass, tint, hov ? 0.20f : 0.08f));
        outlineChamfer(rc, 8, withAlpha(tint, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
    }
    const S32 x = rc.mLeft + 10;
    addText(text, fitText(bold, title, rc.getWidth() - 18), bold, x, rc.mTop - 8, enabled ? (tone ? tint : kText) : kMute, DXFont::LEFT, DXFont::TOP);
    addText(text, fitText(sm, sub, rc.getWidth() - 18), sm, x, rc.mBottom + 7, enabled ? kDim : kMute, DXFont::LEFT, DXFont::BOTTOM);
    if (enabled) { addHit(rc, kind); }
}

void KVTexView::Impl::chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = over(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, colA, true, hov, false, filled, false))
    {
        dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : kvpalette::veil(0.05f)), true);
        dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : kvpalette::veil(0.16f), false);
    }
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, filled || hov ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
    if (kind) { addHit(rc, kind, a); }
}

void KVTexView::Impl::tool(const LLRect& rc, const std::string& label, bool on, S32 kind)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = over(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, colA, true, hov, false, on, false))
    {
        dx_rect_2d(rc, on ? withAlpha(colA, 0.25f) : kvtheme::themed(LLColor4(0.01f, 0.03f, 0.05f, 0.80f)), true);
        dx_rect_2d(rc, on || hov ? withAlpha(colA, 0.9f) : kvpalette::veil(0.16f), false);
    }
    addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, on || hov ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
    addHit(rc, kind);
}

// the two real text boxes: the description and the typed ratio
void KVTexView::Impl::syncBoxes(LLPreviewTexture* fl, bool controls, const LLRect& descRc, const LLRect& ratioRc)
{
    LLLineEditor* desc = fl ? fl->findChild<LLLineEditor>("desc") : nullptr;
    LLLineEditor* ratio = fl ? fl->findChild<LLLineEditor>("ratio_edit") : nullptr;
    const S32 originX = v.getRect().mLeft, originY = v.getRect().mBottom;
    auto place = [&](LLLineEditor* e, const LLRect& rc, bool show)
    {
        if (!e) { return; }
        if (!show) { if (e->getVisible()) { e->setVisible(false); } return; }
        LLRect r = rc;
        r.translate(originX, originY);
        if (!(e->getRect() == r)) { e->setShape(r); }
        if (!e->getVisible()) { e->setVisible(true); }
    };
    place(desc, descRc, controls);
    place(ratio, ratioRc, controls && ratioRc.getWidth() > 0);
}

// the image, scaled into the room (FIT) or at its real size (1:1) and panned; the checker behind it shows its alpha
void KVTexView::Impl::drawImage(LLPreviewTexture* fl, LLViewerFetchedTexture* tex, bool dims_known, S32 iw, S32 ih)
{
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    LLLocalClipRect clip(imageRect);
    if (grid) { dx_rect_2d_checkerboard(imageRect); }
    else { dx_rect_2d(imageRect, kvtheme::themed(LLColor4(0.02f, 0.04f, 0.07f, 1.f)), true); }

    if (!tex) { return; }
    const F32 ratio = fl->getViewRatio();
    const F32 native = dims_known ? (F32)iw / (F32)std::max(ih, 1) : 1.f;
    const F32 ar = ratio > 0.f ? ratio : native;
    const S32 aw = imageRect.getWidth(), ah = imageRect.getHeight();
    S32 w, h;
    if (fit)
    {
        const F32 s = std::min((F32)aw / ar, (F32)ah);
        w = std::max(1, (S32)std::lround(s * ar));
        h = std::max(1, (S32)std::lround(s));
    }
    else
    {
        w = dims_known ? iw : aw;
        h = std::max(1, (S32)std::lround((F32)w / ar));
    }
    // a picture larger than the room can be panned by half the overhang each way
    const S32 maxPanX = std::max(0, (w - aw) / 2);
    const S32 maxPanY = std::max(0, (h - ah) / 2);
    panX = std::clamp(panX, -maxPanX, maxPanX);
    panY = std::clamp(panY, -maxPanY, maxPanY);
    const S32 ox = imageRect.mLeft + (aw - w) / 2 + (fit ? 0 : panX);
    const S32 oy = imageRect.mBottom + (ah - h) / 2 + (fit ? 0 : panY);

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    gDX.diffuseColor3f(1.f, 1.f, 1.f);
    dx_draw_scaled_image(ox, oy, w, h, tex);
    dx_rect_2d(LLRect(ox, oy + h, ox + w, oy), kvpalette::veil(0.18f), false);
    fl->pumpImage(std::min(w, aw), std::min(h, ah));
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVTexView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    DXFont* big = DXFont::getFontSansSerif();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));

    LLPreviewTexture* fl = m.floater();
    if (!fl) { return; }
    const LLInventoryItem* it = m.item();
    LLViewerFetchedTexture* tex = fl->getImage();
    const bool controls = !fl->controlsHidden();
    const bool copy_mode = fl->isCopyMode();
    const bool keep_discard = fl->showsKeepDiscard();
    const S32 iw = tex ? tex->getFullWidth() : 0;
    const S32 ih = tex ? tex->getFullHeight() : 0;
    const bool dims_known = iw > 0 && ih > 0;
    const bool missing = tex && tex->isMissingAsset();
    const bool saving = fl->isLoadingFull();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    S32 y = m.H - m.pad();
    const S32 pad = m.pad();

    // ---- header: the S24 mark, the type chip, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, kvui::headTitle("S24 " + kvtr("TEXTURE")), bold, pad, y - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dispRect(m.W - pad - dw, y - 2, m.W - pad, y - h + 2);
        m.chip(dispRect, disp, false, H_THEME);
        const std::string type = kvtr("TEXTURE");
        const S32 tw = sm->getWidth(type) + 16;
        const LLRect typeRect(m.W - pad - dw - 8 - tw, y - 2, m.W - pad - dw - 8, y - h + 2);
        m.chip(typeRect, type, true, 0);
        y -= h;
    }
    // ---- the name ----
    {
        const S32 h = m.headRow();
        const std::string name = it ? it->getName() : kvtr("Texture");
        addText(m.text, fitText(big, name, m.W - pad * 2), big, pad, y - h / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        y -= h + 8;
    }
    // ---- description ----
    LLRect descRc;
    if (controls)
    {
        addText(m.text, kvtr("DESCRIPTION"), sm, pad, y, kMute, DXFont::LEFT, DXFont::TOP);
        y -= m.lh + 3;
        descRc = LLRect(pad, y, m.W - pad, y - m.fieldHeight());
        y -= m.fieldHeight() + 8;
    }

    // ---- the image area: whatever room is left ----
    const S32 below = m.imgFootHeight() + 8 + (controls ? m.ratioRow() + 8 + m.actionHeight() + 10 : 0) + m.metaRow() * 3 + 4 + m.footHeight();
    const S32 area_h = std::max(m.minImage(), y - below);
    m.imageRect = LLRect(pad, y, m.W - pad, y - area_h);
    m.drawImage(fl, tex, dims_known, iw, ih);

    // ---- loading: a dim veil, the words and the real download progress ----
    if (!missing && (!dims_known || saving))
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(m.imageRect, kvtheme::themed(LLColor4(0.01f, 0.03f, 0.05f, 0.72f)), true);
        const S32 cx = (m.imageRect.mLeft + m.imageRect.mRight) / 2;
        const S32 cy = (m.imageRect.mTop + m.imageRect.mBottom) / 2;
        const F32 prog = tex ? std::clamp(tex->getDownloadProgress(), 0.f, 1.f) : 0.f;
        const std::string what = saving ? kvtr("RECEIVING THE FULL IMAGE") : kvtr("RECEIVING");
        addText(m.text, tex && prog > 0.f ? llformat("%s  %d%%", what.c_str(), (S32)(prog * 100.f)) : what, bold, cx, cy + 10, m.colA, DXFont::HCENTER, DXFont::VCENTER);
        const S32 bw = std::max(60, m.imageRect.getWidth() * 6 / 10);
        const LLRect bar(cx - bw / 2, cy - 6, cx + bw / 2, cy - 12);
        dx_rect_2d(bar, kvpalette::veil(0.06f), true);
        dx_rect_2d(bar, withAlpha(m.colA, 0.45f), false);
        if (prog > 0.f) { dx_rect_2d(LLRect(bar.mLeft, bar.mTop, bar.mLeft + (S32)((F32)bw * prog), bar.mBottom), m.colA, true); }
    }
    if (missing)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(m.imageRect, LLColor4(0.06f, 0.02f, 0.03f, 0.85f), true);
        dx_line_2d(m.imageRect.mLeft + 20, m.imageRect.mTop - 20, m.imageRect.mRight - 20, m.imageRect.mBottom + 20, withAlpha(kvpalette::defaultTone(kvpalette::T_BAD, false), 0.6f));
        dx_line_2d(m.imageRect.mRight - 20, m.imageRect.mTop - 20, m.imageRect.mLeft + 20, m.imageRect.mBottom + 20, withAlpha(kvpalette::defaultTone(kvpalette::T_BAD, false), 0.6f));
        addText(m.text, kvtr("ASSET MISSING"), bold, (m.imageRect.mLeft + m.imageRect.mRight) / 2, (m.imageRect.mTop + m.imageRect.mBottom) / 2, kvpalette::defaultTone(kvpalette::T_BAD, false), DXFont::HCENTER, DXFont::VCENTER);
    }

    // ---- the tools in the corner of the image ----
    {
        const S32 th = m.lh + 6;
        S32 right = m.imageRect.mRight - 6;
        const S32 top = m.imageRect.mTop - 6;
        auto place = [&](const std::string& label, bool on, S32 kind)
        {
            const S32 w = sm->getWidth(label) + 14;
            m.tool(LLRect(right - w, top, right, top - th), label, on, kind);
            right -= w + 4;
        };
        place(kvtr("ALPHA GRID"), m.grid, H_GRID);
        place("1:1", !m.fit, H_ONE);
        place(kvtr("FIT"), m.fit, H_FIT);
    }
    // the picture can be dragged out of the window as before, but only while it is not being panned
    {
        LLRect client = m.imageRect;
        client.translate(getRect().mLeft, getRect().mBottom);
        fl->setImageClientRect(m.fit && !missing ? client : LLRect());
    }
    m.addHit(m.imageRect, H_IMAGE);
    y -= area_h;

    // ---- under the image: size, ratio, format, detail ----
    {
        const S32 h = m.imgFootHeight();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(pad, y, m.W - pad, y, kvpalette::veil(0.10f));
        const S32 mid = y - h / 2;
        const std::string dim = dims_known ? llformat("%d x %d px", iw, ih) : std::string("-- x -- px");
        addText(m.text, dim, sm, pad + 2, mid, dims_known ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
        S32 x = pad + 2 + sm->getWidth(dim) + 14;
        if (dims_known)
        {
            S32 a = iw, b = ih;
            while (b) { const S32 t = a % b; a = b; b = t; }
            addText(m.text, llformat("%d:%d", iw / std::max(a, 1), ih / std::max(a, 1)), sm, x, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
            x += sm->getWidth("0000:0000") + 4;
            const S32 comps = tex->getComponents();
            const std::string kind = comps == 1 ? kvtr("GRAY") : (comps == 2 ? kvtr("GRAY + ALPHA") : std::string(comps == 3 ? "RGB" : "RGBA"));
            addText(m.text, kind, sm, x, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
            const S32 level = tex->getDiscardLevel();
            const S32 maxlevel = std::max(tex->getMaxDiscardLevel(), 1);
            const bool full = level <= 0;
            addText(m.text, full ? kvtr("full detail") : kvtrf("detail [LEVEL] of [COUNT]", { { "[LEVEL]", llformat("%d", std::max(1, maxlevel - level + 1)) }, { "[COUNT]", llformat("%d", maxlevel + 1) } }), sm, m.W - pad - 2, mid, full ? kGood : kWarn, DXFont::RIGHT, DXFont::VCENTER);
        }
        y -= h + 8;
    }

    // ---- ratio row ----
    LLRect ratioRc;
    if (controls)
    {
        const S32 h = m.ratioRow();
        const S32 mid = y - h / 2;
        addText(m.text, kvtr("VIEW AS"), sm, pad, mid, kMute, DXFont::LEFT, DXFont::VCENTER);
        S32 x = pad + sm->getWidth(kvtr("VIEW AS")) + 8;
        const F32 cur = fl->getViewRatio();
        for (S32 i = 0; i < kRatioCount; ++i)
        {
            const S32 w = sm->getWidth(kvtr(kRatioName[i])) + 14;
            const bool on = i == 0 ? cur <= 0.f : std::fabs(cur - kRatioValue[i]) < 0.002f;
            m.chip(LLRect(x, y - 2, x + w, y - h + 2), kvtr(kRatioName[i]), on, H_RATIO, i);
            x += w + 4;
        }
        // a typed ratio, as the old combo allowed
        const S32 rw = std::min(90, m.W - pad - x);
        ratioRc = rw >= 50 ? LLRect(m.W - pad - rw, y - 1, m.W - pad, y - h + 1) : LLRect();
        y -= h + 8;
    }
    m.syncBoxes(fl, controls, descRc, ratioRc);

    // ---- action buttons ----
    if (controls)
    {
        const S32 h = m.actionHeight();
        const bool can_save = fl->canSaveAs();
        std::string save_sub = kvtr("Write the full image to a file");
        if (saving) { save_sub = kvtr("Saving, receiving the image"); }
        else if (missing) { save_sub = kvtr("Asset not available"); }
        else if (!tex || !dims_known) { save_sub = kvtr("Available when loaded"); }
        else if (!fl->isFullPerm()) { save_sub = kvtr("Needs full permissions"); }

        const bool keep_on = fl->findChild<LLButton>("Keep") && fl->findChild<LLButton>("Keep")->getEnabled();
        const bool discard_on = fl->findChild<LLButton>("Discard") && fl->findChild<LLButton>("Discard")->getEnabled();
        const S32 count = (copy_mode || keep_discard) ? (keep_discard ? 3 : 2) : 1;
        const S32 gap = 8;
        const S32 bw = (m.W - pad * 2 - gap * (count - 1)) / count;
        S32 x = pad;
        auto cell = [&]() { const LLRect rc(x, y, x + bw, y - h); x += bw + gap; return rc; };
        if (copy_mode) { m.button(cell(), kvtr("COPY TO INVENTORY"), kvtr("Take a copy of this texture"), 0, keep_on, H_COPYTOINV); }
        if (keep_discard)
        {
            m.button(cell(), kvtr("OK"), kvtr("Keep it and close"), 1, keep_on, H_KEEP);
            m.button(cell(), kvtr("DISCARD"), kvtr("Move it to the trash"), 2, discard_on, H_DISCARD);
        }
        m.button(cell(), kvtr("SAVE AS"), save_sub, 0, can_save, H_SAVE);
        y -= h + 10;
    }

    // ---- the details ----
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_line_2d(pad, y + 5, m.W - pad, y + 5, kvpalette::veil(0.10f));
    {
        const S32 row = m.metaRow();
        auto line = [&](S32 yy, const std::string& key, const std::string& value, bool mono)
        {
            const S32 mid = yy - row / 2;
            addText(m.text, fitText(sm, key, 58), sm, pad, mid, kMute, DXFont::LEFT, DXFont::VCENTER);
            addText(m.text, fitText(sm, value, m.W - pad * 2 - 150), sm, pad + 62, mid, mono ? kDim : kText, DXFont::LEFT, DXFont::VCENTER);
        };
        const LLUUID asset = it ? it->getAssetUUID() : LLUUID::null;
        line(y, kvtr("ASSET"), asset.notNull() ? asset.asString() : std::string("--"), true);
        if (asset.notNull())
        {
            const LLRect cp(m.W - pad - 56, y - 3, m.W - pad, y - row + 3);
            const bool copied = nowSec() - m.copiedAt < 1.2;
            m.chip(cp, copied ? kvtr("COPIED") : kvtr("COPY"), copied, H_COPYID);
        }
        y -= row;

        std::string creator = "--";
        if (it)
        {
            creator = "...";
            LLAvatarName av;
            if (LLAvatarNameCache::get(it->getCreatorUUID(), &av)) { creator = av.getCompleteName(); }
        }
        line(y, kvtr("CREATOR"), creator, false);
        y -= row;

        line(y, kvtr("RIGHTS"), std::string(), false);
        if (it)
        {
            const LLPermissions& perms = it->getPermissions();
            const bool can[3] = { perms.allowCopyBy(gAgent.getID()), perms.allowModifyBy(gAgent.getID()), perms.allowOperationBy(PERM_TRANSFER, gAgent.getID()) };
            const std::string names[3] = { kvtr("COPY", "permission"), kvtr("MOD", "permission"), kvtr("TRANS", "permission") };
            S32 x = pad + 62;
            const S32 mid = y - row / 2;
            for (int i = 0; i < 3; ++i)
            {
                const S32 w = sm->getWidth(names[i]) + 12;
                const LLRect pr(x, mid + m.lh / 2 + 2, x + w, mid - m.lh / 2 - 2);
                dx_rect_2d(pr, can[i] ? withAlpha(kGood, 0.12f) : kvpalette::veil(0.03f), true);
                dx_rect_2d(pr, can[i] ? withAlpha(kGood, 0.5f) : kvpalette::veil(0.14f), false);
                addText(m.text, names[i], sm, (pr.mLeft + pr.mRight) / 2, mid, can[i] ? kGood : kMute, DXFont::HCENTER, DXFont::VCENTER);
                x += w + 4;
            }
        }
        y -= row + 4;
    }

    // ---- state line ----
    {
        const S32 h = m.footHeight();
        dx_line_2d(0, y, m.W, y, kvpalette::veil(0.10f));
        std::string line;
        LLColor4 dot = kGood;
        if (missing) { line = kvtr("The asset is missing or has not arrived"); dot = kBad; }
        else if (saving) { line = kvtr("Receiving the full image to save it"); dot = kWarn; }
        else if (!dims_known) { line = kvtr("Receiving the image"); dot = kWarn; }
        else if (fl->justSaved()) { line = kvtr("File saved"); }
        else if (copy_mode) { line = kvtr("From an object, take a copy to keep it"); }
        else if (!fl->isFullPerm()) { line = kvtr("Save is locked: you do not have full permissions"); dot = kWarn; }
        else if (tex->getDiscardLevel() > 0) { line = kvtr("Showing a reduced detail level, the rest is still arriving"); dot = kWarn; }
        else { line = kvtr("Full image loaded"); }
        fillCircle(pad + 4.f, (F32)(y - h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, y - h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// the floater keeps the keep, discard and save logic behind its own buttons; the view presses them
void KVTexView::Impl::clickButton(const char* name)
{
    if (LLPreviewTexture* fl = floater())
    {
        if (LLButton* b = fl->findChild<LLButton>(name)) { b->onCommit(); }
    }
}

void KVTexView::Impl::press(const Hit& h)
{
    LLPreviewTexture* fl = floater();
    switch (h.kind)
    {
    case H_THEME:
        kvui::nextWindowTheme(&v);
        break;
    case H_FIT: fit = true; panX = panY = 0; break;
    case H_ONE: fit = false; panX = panY = 0; break;
    case H_GRID: grid = !grid; break;
    case H_RATIO:
        if (fl)
        {
            fl->setViewRatio(kRatioValue[std::clamp(h.a, 0, kRatioCount - 1)]);
            if (LLLineEditor* e = fl->findChild<LLLineEditor>("ratio_edit")) { e->setText(LLStringExplicit(std::string())); }
        }
        break;
    case H_KEEP: clickButton("Keep"); break;
    case H_DISCARD: clickButton("Discard"); break;
    case H_COPYTOINV: clickButton("Keep"); break;
    case H_SAVE: clickButton("save_tex_btn"); break;
    case H_COPYID:
        if (const LLInventoryItem* it = item())
        {
            const std::string id = it->getAssetUUID().asString();
            LLClipboard::instance().copyToClipboard(utf8str_to_wstring(id), 0, (S32)id.size());
            copiedAt = nowSec();
        }
        break;
    default: break;
    }
}

bool KVTexView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = true;
    m.pressAt = nowSec();
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        if (h.kind == H_IMAGE)
        {
            // at real size the picture is dragged to pan; in FIT the floater takes the click for the drag-out
            if (!m.fit)
            {
                m.panning = true;
                m.panFromX = x;
                m.panFromY = y;
                m.panStartX = m.panX;
                m.panStartY = m.panY;
                gFocusMgr.setMouseCapture(this);
            }
            return true;
        }
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVTexView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = false;
    if (m.panning)
    {
        m.panning = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

void KVTexView::onMouseCaptureLost()
{
    mImpl->panning = false;
    mImpl->pressed = false;
}

bool KVTexView::handleHover(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    m.inside = true;
    if (m.panning)
    {
        m.panX = m.panStartX + (x - m.panFromX);
        m.panY = m.panStartY + (y - m.panFromY);
    }
    return true;
}

// the wheel switches between FIT and real size
bool KVTexView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    Impl& m = *mImpl;
    if (m.imageRect.pointInRect(x, y))
    {
        m.fit = clicks > 0;
        m.panX = m.panY = 0;
        return true;
    }
    return LLView::handleScrollWheel(x, y, clicks);
}

void KVTexView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
