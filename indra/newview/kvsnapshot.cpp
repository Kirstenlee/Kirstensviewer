/**
 * @file kvsnapshot.cpp
 * @brief S24 Snapshot Studio: the body of the Snapshot window, one custom-drawn view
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

#include "kvsnapshot.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcombobox.h"
#include "llfloatersnapshot.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "llimage.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpanelsnapshot.h"
#include "llradiogroup.h"
#include "llsidetraypanelcontainer.h"
#include "llsliderctrl.h"
#include "llsnapshotlivepreview.h"
#include "llspinctrl.h"
#include "lltextbox.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Snapshot Studio                                                      |
// |                                                                          |
// | The floater (LLFloaterSnapshot) does everything and draws the preview    |
// | picture itself; this view draws the window around it and reads and       |
// | presses the classic controls, which stay as hidden state. The pro        |
// | read-outs (histogram, clipping marks, the 1:1 loupe) are taken from the  |
// | very pixels that will be saved.                                          |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVSnapshotView> r("kv_snapshot_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);

    enum HitKind { H_DISP = 1, H_GUIDE, H_TOOL, H_TAB, H_PRESET, H_LOCK, H_RAW, H_SWITCH, H_STEREO, H_FILTER, H_SLIDER, H_FMT, H_STEP,
                   H_BRACKET, H_ACTION, H_EASE, H_DEST, H_CAPTURE, H_SAVEAS, H_LOCATION, H_LINK360 };
    enum Tool { T_REFRESH = 0, T_CLIP, T_LOUPE };
    enum Slider { S_EXPOSURE = 0, S_GUIDEOPACITY, S_QUALITY };

    const S32 kTabCount = 4;
    const char* const kTabName[kTabCount] = { KVTR_NOOP("CAPTURE"), KVTR_NOOP("LOOK"), KVTR_NOOP("OUTPUT"), KVTR_NOOP("SEQUENCE") };

    const S32 kGuideCount = 7;
    const char* const kGuideLabel[kGuideCount] = { KVTR_NOOP("THIRDS"), KVTR_NOOP("GOLDEN"), KVTR_NOOP("DIAGONALS"), KVTR_NOOP("CENTRE"), KVTR_NOOP("SAFE 16:9"), "4:3", "1:1" };
    const char* const kGuideSetting[kGuideCount] = { "SnapshotGuideThirds", "SnapshotGuideGolden", "SnapshotGuideDiagonals", "SnapshotGuideCenter",
                                                     "SnapshotGuideSafe169", "SnapshotGuideSafe43", "SnapshotGuideSafe11" };

    const S32 kPresetCount = 6;
    const char* const kPresetLabel[kPresetCount] = { "16:9 HD", "16:9 4K", KVTR_NOOP("9:16 REEL"), KVTR_NOOP("1:1 SQUARE"), KVTR_NOOP("2.39:1 CINE"), KVTR_NOOP("WINDOW") };
    const char* const kPresetSub[kPresetCount] = { "1920 x 1080", "3840 x 2160", "1080 x 1920", "1080 x 1080", "2048 x 858", KVTR_NOOP("as it is now") };
    const char* const kPresetName[kPresetCount] = { "preset_169_1080", "preset_169_4k", "preset_916_reel", "preset_11_square", "preset_239_cine", "preset_current_window" };

    struct SwitchDef { const char* label; const char* sub; const char* ctrl; const char* setting; };
    const S32 kSwitchCount = 6;
    const SwitchDef kSwitches[kSwitchCount] = {
        { KVTR_NOOP("Interface"), "", "ui_check", "RenderUIInSnapshot" },
        { KVTR_NOOP("HUDs"), "", "hud_check", "RenderHUDInSnapshot" },
        { KVTR_NOOP("L$ balance"), "", "balance_check", "RenderBalanceInSnapshot" },
        { KVTR_NOOP("No post-processing"), "", "no_post_check", "RenderSnapshotNoPost" },
        { KVTR_NOOP("Freeze frame"), "", "freeze_frame_check", "UseFreezeFrame" },
        { KVTR_NOOP("Auto-refresh"), "", "auto_snapshot_check", "AutoSnapshot" },
    };

    const S32 kDestCount = 4;
    const char* const kDestLabel[kDestCount] = { KVTR_NOOP("DISK"), KVTR_NOOP("INVENTORY"), KVTR_NOOP("PROFILE"), KVTR_NOOP("E-MAIL") };
    const char* const kDestButton[kDestCount] = { "save_to_computer_btn", "save_to_inventory_btn", "save_to_profile_btn", "save_to_email_btn" };
    const char* const kDestPanel[kDestCount] = { "panel_snapshot_local", "panel_snapshot_inventory", "panel_snapshot_profile", "panel_snapshot_postcard" };
    const char* const kDestAction[kDestCount] = { "save_btn", "save_btn", "post_btn", "send_btn" };

    const S32 kBins = 64;
    const S32 kBlocksX = 96;
    const S32 kBlocksY = 54;

    // [S24] the window: its full size, and the wide low one used when the screen has no room for that
    const S32 kFullW = 1100;
    const S32 kFullH = 812;
    const S32 kCompactW = 1240;
    const S32 kCompactH = 640;
    const S32 kLeastW = 640;
    const S32 kLeastH = 360;

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVSnapshotView::Impl
{
    struct Hit { LLRect rect; S32 kind = 0; S32 a = 0; S32 b = 0; };
    struct SliderRect { LLRect rect; S32 id = 0; F32 lo = 0.f; F32 hi = 1.f; };
    struct Stats
    {
        bool valid = false;
        S32 bins[3][kBins] = {};
        U8 clip[kBlocksX * kBlocksY] = {};
        F32 clipPercent = 0.f;
        LLImageRaw* source = nullptr;
        S32 w = 0;
        S32 h = 0;
    };

    explicit Impl(KVSnapshotView& view) : v(view) {}

    KVSnapshotView& v;
    TextList text;
    std::vector<Hit> hits;
    std::vector<SliderRect> sliders;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    S32 tab = 0;
    S32 dragging = -1;
    S32 lastDest = 0;
    bool wired = false;
    bool showClip = false;
    bool showLoupe = true;
    bool lastUpToDate = false;
    bool compact = false;      // [S24] three columns side by side, for a screen too small for the full window
    Stats stats;
    LLRect imageRect;          // the picture as drawn, in floater coordinates, set by draw()

    // ---- layout, from the line height ----
    S32 pad() const { return 12; }
    S32 headRow() const { return 30; }
    S32 rightW() const { return 330; }
    // [S24] compact: the width of the pane column and of the destination column; the picture column keeps the rest
    S32 sideW() const
    {
        const S32 spare = W - pad() * 2 - 20;
        return std::max(120, std::min(std::clamp((spare - 520) / 2, 290, 330), (spare - 200) / 2));
    }
    S32 barH() const { return 56; }
    S32 footH() const { return lh + 12; }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0, S32 b = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        h.b = b;
        hits.push_back(h);
    }

    LLFloaterSnapshot* floater() { return v.getParentByType<LLFloaterSnapshot>(); }
    template <class T> T* find(const char* name)
    {
        LLFloater* fl = floater();
        return fl ? fl->findChild<T>(name) : nullptr;
    }
    LLSideTrayPanelContainer* container() { return find<LLSideTrayPanelContainer>("panel_container"); }
    LLPanelSnapshot* activePanel()
    {
        LLSideTrayPanelContainer* c = container();
        return c ? dynamic_cast<LLPanelSnapshot*>(c->getCurrentPanel()) : nullptr;
    }
    template <class T> T* inActive(const char* name)
    {
        LLPanelSnapshot* p = activePanel();
        return p ? p->findChild<T>(name) : nullptr;
    }
    S32 currentDest()
    {
        LLSideTrayPanelContainer* c = container();
        LLPanel* p = c ? c->getCurrentPanel() : nullptr;
        if (!p) { return -1; }
        for (S32 i = 0; i < kDestCount; ++i)
        {
            if (p->getName() == kDestPanel[i]) { return i; }
        }
        return -1;
    }
    LLSnapshotLivePreview* preview()
    {
        LLFloaterSnapshot* fl = floater();
        return fl ? fl->getPreviewView() : nullptr;
    }
    bool checkValue(const char* name)
    {
        LLUICtrl* c = find<LLUICtrl>(name);
        return c && c->getValue().asBoolean();
    }
    void press(const Hit& h);
    void pressControl(const char* name)
    {
        if (LLUICtrl* c = find<LLUICtrl>(name)) { c->onCommit(); }
    }
    void toggleControl(const char* name)
    {
        if (LLUICtrl* c = find<LLUICtrl>(name))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
            c->onCommit();
        }
    }
    void place(LLView* c, const LLRect& rc)
    {
        if (!c || !c->getParent()) { return; }
        LLRect r;
        v.localRectToOtherView(rc, &r, c->getParent());
        if (!(c->getRect() == r)) { c->setShape(r); }
    }

    // ---- drawing pieces ----
    void card(const LLRect& rc, const std::string& title)
    {
        DXFont* bold = DXFont::getFontSansSerifSmallBold();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, kvpalette::veil(0.025f), true);
        dx_rect_2d(rc, kvpalette::veil(0.10f), false);
        if (!title.empty()) { addText(text, title, bold, rc.mLeft + 10, rc.mTop - 8, colA, DXFont::LEFT, DXFont::TOP); }
    }
    void chip(const LLRect& rc, const std::string& label, bool on, bool enabled, S32 kind, S32 a = 0, const LLColor4* tint = nullptr)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const LLColor4 t = tint ? *tint : colA;
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, t, enabled, hov, false, on, false))
        {
            dx_rect_2d(rc, on ? withAlpha(t, hov ? 0.30f : 0.18f) : (hov ? withAlpha(t, 0.20f) : kvpalette::veil(enabled ? 0.05f : 0.025f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(t, 0.85f) : kvpalette::veil(enabled ? 0.16f : 0.08f), false);
        }
        addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
            enabled ? (on || hov ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { addHit(rc, kind, a); }
    }
    void switchRow(const LLRect& rc, const std::string& label, const std::string& sub, bool on, bool enabled, S32 kind, S32 a)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const S32 mid = (rc.mTop + rc.mBottom) / 2;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        drawSwitch(rc.mRight - 4, mid, on, kGlass, colA);
        if (sub.empty())
        {
            addText(text, label, sm, rc.mLeft + 4, mid, kText, DXFont::LEFT, DXFont::VCENTER);
        }
        else
        {
            addText(text, label, sm, rc.mLeft + 4, mid + lh / 2 + 1, enabled ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
            addText(text, fitText(sm, sub, rc.getWidth() - 56), sm, rc.mLeft + 4, mid - lh / 2 - 1, kMute, DXFont::LEFT, DXFont::VCENTER);
        }
        if (enabled) { addHit(rc, kind, a); }
    }
    void sliderRow(const LLRect& rc, const std::string& label, const std::string& value, F32 t, S32 id, F32 lo, F32 hi, bool enabled)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        addText(text, label, sm, rc.mLeft, rc.mTop - 1, enabled ? kDim : kMute, DXFont::LEFT, DXFont::TOP);
        addText(text, value, sm, rc.mRight, rc.mTop - 1, enabled ? kText : kMute, DXFont::RIGHT, DXFont::TOP);
        const S32 y = rc.mTop - lh - 9;
        const LLRect track(rc.mLeft, y + 2, rc.mRight, y - 2);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(track, kvpalette::veil(0.10f), true);
        const S32 kx = rc.mLeft + (S32)(std::clamp(t, 0.f, 1.f) * (F32)rc.getWidth());
        dx_rect_2d(LLRect(rc.mLeft, y + 2, kx, y - 2), withAlpha(colA, enabled ? 0.8f : 0.25f), true);
        fillCircle((F32)kx, (F32)y, 5.f, enabled ? kText : kMute, 12);
        if (enabled)
        {
            SliderRect s;
            s.rect = LLRect(rc.mLeft - 4, y + 9, rc.mRight + 4, y - 9);
            s.id = id;
            s.lo = lo;
            s.hi = hi;
            sliders.push_back(s);
        }
    }
    void stepper(const LLRect& rc, const std::string& label, const std::string& value, S32 which)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        addText(text, label, sm, rc.mLeft, (rc.mTop + rc.mBottom) / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
        const S32 bw = 26;
        const S32 vw = 64;
        const LLRect plus(rc.mRight - bw, rc.mTop, rc.mRight, rc.mBottom);
        const LLRect val(plus.mLeft - vw, rc.mTop, plus.mLeft, rc.mBottom);
        const LLRect minus(val.mLeft - bw, rc.mTop, val.mLeft, rc.mBottom);
        chip(minus, "-", false, true, H_STEP, which, nullptr);
        hits.back().b = -1;
        chip(plus, "+", false, true, H_STEP, which, nullptr);
        hits.back().b = 1;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(val, kvpalette::veil(0.04f), true);
        dx_rect_2d(val, kvpalette::veil(0.12f), false);
        addText(text, value, DXFont::getFontSansSerifSmallBold(), (val.mLeft + val.mRight) / 2, (val.mTop + val.mBottom) / 2, kText, DXFont::HCENTER, DXFont::VCENTER);
    }
    void select(const LLRect& rc, const std::string& value, bool enabled, S32 kind)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, kvpalette::veil(enabled ? 0.05f : 0.025f), true);
        dx_rect_2d(rc, hov ? withAlpha(colA, 0.8f) : kvpalette::veil(enabled ? 0.16f : 0.08f), false);
        addText(text, fitText(sm, value, rc.getWidth() - 26), sm, rc.mLeft + 8, (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
        addText(text, "v", sm, rc.mRight - 10, (rc.mTop + rc.mBottom) / 2, enabled ? kDim : kMute, DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { addHit(rc, kind); }
    }
    void button(const LLRect& rc, const std::string& title, const std::string& sub, bool enabled, S32 kind, S32 a = 0)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        DXFont* bold = DXFont::getFontSansSerifBold();
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, colA, enabled, hov, false, false, false))
        {
            fillChamfer(rc, 10, mix(kGlass, colA, hov ? 0.30f : (enabled ? 0.16f : 0.05f)), mix(kGlass, colA, hov ? 0.20f : (enabled ? 0.08f : 0.02f)));
            outlineChamfer(rc, 10, withAlpha(colA, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
        }
        addText(text, fitText(bold, title, rc.getWidth() - 36), bold, rc.mLeft + 18, (rc.mTop + rc.mBottom) / 2 + lh / 2 + 1, enabled ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
        addText(text, fitText(sm, sub, rc.getWidth() - 36), sm, rc.mLeft + 18, (rc.mTop + rc.mBottom) / 2 - lh / 2 - 2, enabled ? kDim : kMute, DXFont::LEFT, DXFont::VCENTER);
        if (enabled) { addHit(rc, kind, a); }
    }

    void computeStats(LLImageRaw* raw);
    void wire();
    void drawLeft(LLSnapshotLivePreview* pv, S32 left, S32 top, S32 width, S32 bottom);
    void drawRight(S32 left, S32 top, S32 width, S32 bottom);
    void drawDestination(const LLRect& card);
    void drawPane(const LLRect& pane);
    void applySize();
};

KVSnapshotView::KVSnapshotView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVSnapshotView::~KVSnapshotView()
{
    delete mImpl;
}

// +--------------------------------------------------------------------------+
// | PIXEL READ-OUTS                                                          |
// +--------------------------------------------------------------------------+

// histogram and the clipped areas, from the picture that will be saved (a sample of its pixels, once per new picture)
void KVSnapshotView::Impl::computeStats(LLImageRaw* raw)
{
    stats = Stats();
    if (!raw || raw->isBufferInvalid() || raw->getComponents() < 3) { return; }
    LLImageDataSharedLock lock(raw);
    const U8* d = raw->getData();
    const S32 w = raw->getWidth();
    const S32 h = raw->getHeight();
    const S32 comps = raw->getComponents();
    if (!d || w <= 0 || h <= 0) { return; }
    const S32 sx = std::max(1, w / 320);
    const S32 sy = std::max(1, h / 180);
    static S32 clipCount[kBlocksX * kBlocksY];
    static S32 allCount[kBlocksX * kBlocksY];
    std::fill(clipCount, clipCount + kBlocksX * kBlocksY, 0);
    std::fill(allCount, allCount + kBlocksX * kBlocksY, 0);
    S32 samples = 0, clipped = 0;
    for (S32 y = 0; y < h; y += sy)
    {
        const S32 by = std::min(kBlocksY - 1, y * kBlocksY / h);
        for (S32 x = 0; x < w; x += sx)
        {
            const U8* p = d + ((size_t)y * w + x) * comps;
            ++stats.bins[0][p[0] >> 2];
            ++stats.bins[1][p[1] >> 2];
            ++stats.bins[2][p[2] >> 2];
            const S32 bi = by * kBlocksX + std::min(kBlocksX - 1, x * kBlocksX / w);
            ++allCount[bi];
            ++samples;
            if (p[0] >= 250 || p[1] >= 250 || p[2] >= 250) { ++clipCount[bi]; ++clipped; }
        }
    }
    for (S32 i = 0; i < kBlocksX * kBlocksY; ++i)
    {
        stats.clip[i] = (allCount[i] > 0 && clipCount[i] * 2 > allCount[i]) ? 1 : 0;
    }
    stats.clipPercent = samples > 0 ? 100.f * (F32)clipped / (F32)samples : 0.f;
    stats.valid = true;
    stats.source = raw;
    stats.w = w;
    stats.h = h;
}

// +--------------------------------------------------------------------------+
// | SETUP                                                                    |
// +--------------------------------------------------------------------------+

// the two size boxes are real editors; their commit applies the size the way the presets do
void KVSnapshotView::Impl::wire()
{
    if (wired) { return; }
    LLLineEditor* we = find<LLLineEditor>("kv_w");
    LLLineEditor* he = find<LLLineEditor>("kv_h");
    if (!we || !he) { return; }
    wired = true;
    for (LLLineEditor* e : { we, he })
    {
        e->setCommitOnFocusLost(true);
        e->setPrevalidate(LLTextValidate::validateNonNegativeS32);
        e->setCommitCallback([this, e, we](LLUICtrl*, const LLSD&)
        {
            // the other side follows when the proportions are locked
            LLPanelSnapshot* p = activePanel();
            LLSpinCtrl* ws = p ? p->getWidthSpinner() : nullptr;
            LLSpinCtrl* hs = p ? p->getHeightSpinner() : nullptr;
            LLUICtrl* lock = p ? p->findChild<LLUICtrl>(p->getAspectRatioCBName()) : nullptr;
            if (!ws || !hs) { return; }
            S32 w = std::max(16, atoi(find<LLLineEditor>("kv_w")->getText().c_str()));
            S32 h = std::max(16, atoi(find<LLLineEditor>("kv_h")->getText().c_str()));
            const S32 curW = std::max(1, ws->getValue().asInteger());
            const S32 curH = std::max(1, hs->getValue().asInteger());
            if (lock && lock->getValue().asBoolean())
            {
                if (e == we) { h = std::max(16, (S32)std::lround((F64)w * curH / curW)); }
                else { w = std::max(16, (S32)std::lround((F64)h * curW / curH)); }
            }
            ws->forceSetValue(w);
            hs->forceSetValue(h);
            // [S24] inventory: the panel's own commit rounds both sides up to texture sizes, as in the classic window
            if (currentDest() == 1)
            {
                static_cast<LLUICtrl*>(ws)->onCommit();
                find<LLLineEditor>("kv_w")->setText(llformat("%d", ws->getValue().asInteger()));
                find<LLLineEditor>("kv_h")->setText(llformat("%d", hs->getValue().asInteger()));
            }
            else if (LLFloaterSnapshot* fl = floater())
            {
                fl->notify(LLSD().with("custom-res-change", LLSD().with("w", w).with("h", h)));
            }
        });
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

// [S24] sizes the window for the room between the toolbars: full size when it fits, else wide and low, and wholly on screen.
// The size depends on that room alone, so calling this every frame settles at once.
void KVSnapshotView::fitFloater(bool reseat)
{
    LLFloater* fl = getParentByType<LLFloater>();
    LLFloaterView* host = fl ? dynamic_cast<LLFloaterView*>(fl->getParent()) : nullptr;
    if (!host || fl->isMinimized()) { return; }
    const LLRect room = host->getSnapRect();
    if (room.getWidth() <= 0 || room.getHeight() <= 0) { return; }
    const bool full = room.getWidth() >= kFullW && room.getHeight() >= kFullH;
    const S32 w = full ? kFullW : std::clamp(room.getWidth(), kLeastW, kCompactW);
    const S32 h = full ? kFullH : std::clamp(room.getHeight(), kLeastH, kCompactH);
    const LLRect cur = fl->getRect();
    const bool resize = cur.getWidth() != w || cur.getHeight() != h;
    if (resize)
    {
        LLRect r;
        r.setLeftTopAndSize(cur.mLeft, cur.mTop, w, h);
        fl->setShape(r);
    }
    if (resize || reseat) { host->adjustToFitScreen(fl, false, true); }
}

void KVSnapshotView::draw()
{
    Impl& m = *mImpl;
    LLFloaterSnapshot* fl = m.floater();
    LLSnapshotLivePreview* pv = m.preview();
    if (!fl) { return; }
    m.wire();
    fitFloater();
    m.compact = fl->getRect().getWidth() < kFullW || fl->getRect().getHeight() < kFullH;

    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    m.sliders.clear();

    // a destination is always chosen: the classic start page of buttons is never shown
    {
        const S32 d = m.currentDest();
        if (d >= 0) { m.lastDest = d; }
        else { m.pressControl(kDestButton[m.lastDest]); }
    }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    const S32 top = m.H - pad;

    // new picture: read its pixels once
    if (pv)
    {
        LLImageRaw* raw = pv->getInspectRaw();
        const bool up = pv->getSnapshotUpToDate();
        if (up && raw && (!m.lastUpToDate || raw != m.stats.source || !m.stats.valid)) { m.computeStats(raw); }
        if (!up) { m.stats.valid = false; }
        m.lastUpToDate = up;
    }

    // header: the S24 mark, the detail badge, DISP
    {
        const S32 h = m.headRow();
        addText(m.text, kvui::headTitle("S24 " + kvtr("SNAPSHOT STUDIO")), bold, pad, top - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        S32 right = m.W - pad;
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 18;
        LLRect dr(right - dw, top - 4, right, top - h + 4);
        m.chip(dr, disp, false, true, H_DISP);
        right = dr.mLeft - 8;
        if (pv && pv->getSnapshotUpToDate())
        {
            const S32 ow = pv->getEncodedImageWidth(), oh = pv->getEncodedImageHeight();
            const bool up = ow > gViewerWindow->getWindowWidthRaw() || oh > gViewerWindow->getWindowHeightRaw();
            const std::string badge = up ? kvtr("UPSCALED") : kvtr("TRUE DETAIL");
            const LLColor4 bc = up ? kWarn : kGood;
            const S32 bw = sm->getWidth(badge) + 18;
            const LLRect br(right - bw, top - 4, right, top - h + 4);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(br, withAlpha(bc, 0.12f), true);
            dx_rect_2d(br, withAlpha(bc, 0.55f), false);
            addText(m.text, badge, sm, (br.mLeft + br.mRight) / 2, (br.mTop + br.mBottom) / 2, bc, DXFont::HCENTER, DXFont::VCENTER);
        }
    }

    const S32 content_top = top - m.headRow() - 6;
    // [S24] compact: picture, pane and destination side by side, the capture buttons under the destination
    const S32 side = m.sideW();
    const S32 content_bottom = m.compact ? m.footH() + 8 : m.footH() + 8 + m.barH() + 10;
    const S32 right_left = m.compact ? m.W - pad - side * 2 - 10 : m.W - pad - m.rightW();
    m.drawLeft(pv, pad, content_top, right_left - pad - 10, content_bottom);
    m.drawRight(right_left, content_top, m.compact ? side : m.rightW(), content_bottom);

    // the capture bar and the state line
    {
        LLSnapshotLivePreview* p2 = pv;
        const S32 dest = std::max(0, m.currentDest());
        LLUICtrl* action = m.inActive<LLUICtrl>(kDestAction[dest]);
        const bool ready = action && action->getEnabled();
        const bool working = fl->impl && fl->impl->getStatus() == LLFloaterSnapshotBase::ImplBase::STATUS_WORKING;
        const S32 bh = m.barH();
        const S32 by = m.footH() + 8 + bh;
        const bool local = dest == 0;
        const S32 sw = local ? 150 : 0;
        LLRect cap(pad, by, m.W - pad - (local ? sw + 10 : 0), by - bh);
        LLRect save(cap.mRight + 10, by, m.W - pad, by - bh);
        if (m.compact)
        {
            const S32 cl = m.W - pad - side;
            const S32 sh = 2 * m.lh + 20;
            S32 cb = content_bottom;
            if (local)
            {
                save = LLRect(cl, cb + sh, m.W - pad, cb);
                cb += sh + 8;
            }
            cap = LLRect(cl, cb + bh, m.W - pad, cb);
            m.drawDestination(LLRect(cl, content_top, m.W - pad, cap.mTop + 10));
        }
        std::string title = working ? kvtr("WORKING...") : kvtr("CAPTURE");
        // [S24] saving to inventory costs money: the price is on the button, zero included
        if (dest == 1 && p2) { title += llformat("  -  L$ %d", p2->getTextureUploadCost()); }
        std::string sub;
        if (p2)
        {
            sub = llformat("%d x %d", p2->getEncodedImageWidth(), p2->getEncodedImageHeight());
        }
        static const char* const kDestSub[kDestCount] = { KVTR_NOOP("save to disk"), KVTR_NOOP("save to inventory"), KVTR_NOOP("post to your profile feed"), KVTR_NOOP("send as e-mail") };
        sub += std::string("  -  ") + kvtr(kDestSub[dest]);
        if (!ready && !working) { sub = kvtr("Refresh the picture first"); }
        m.button(cap, title, sub, ready && !working, H_CAPTURE);
        if (local)
        {
            m.button(save, kvtr("SAVE AS"), kvtr("choose a file"), ready && !working, H_SAVEAS);
        }
        if (working)
        {
            const F32 t = (F32)std::fmod(nowSec() * 0.7, 1.0);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            const S32 pw = (S32)(cap.getWidth() * 0.25f);
            const S32 px = cap.mLeft + (S32)((cap.getWidth() - pw) * t);
            dx_rect_2d(LLRect(px, cap.mBottom + 3, px + pw, cap.mBottom), m.colA, true);
        }
    }
    {
        const S32 h = m.footH();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, kvpalette::veil(0.10f));
        std::string line = kvtr("Ready");
        LLColor4 dot = kGood;
        auto flagged = [&](const char* name) { LLView* c = m.find<LLView>(name); return c && c->getVisible(); };
        auto textOf = [&](const char* name) { LLTextBox* t = m.find<LLTextBox>(name); return t ? t->getText() : std::string(); };
        if (flagged("failed_panel")) { line = textOf("failed_lbl"); dot = kBad; }
        else if (flagged("succeeded_panel")) { line = textOf("succeeded_lbl"); dot = kGood; }
        else if (fl->impl && fl->impl->getStatus() == LLFloaterSnapshotBase::ImplBase::STATUS_WORKING) { line = textOf("working_lbl"); dot = kWarn; }
        else if (flagged("refresh_lbl")) { line = textOf("refresh_lbl"); dot = kWarn; }
        else if (pv && pv->getSnapshotUpToDate()) {
            line = kvtrf("Ready  -  [WIDTH] x [HEIGHT]", { { "[WIDTH]", llformat("%d", pv->getEncodedImageWidth()) }, { "[HEIGHT]", llformat("%d", pv->getEncodedImageHeight()) } });
        }
        else { line = kvtr("Rendering the picture..."); dot = kWarn; }
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 20), sm, pad + 14, h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    // tool tips for the little tools
    {
        std::string tip;
        for (const Impl::Hit& h : m.hits)
        {
            if (!m.over(h.rect)) { continue; }
            if (h.kind == H_TOOL)
            {
                tip = h.a == T_REFRESH ? kvtr("Take the picture again") : (h.a == T_CLIP ? kvtr("Red marks show where the picture is blown out to pure white")
                    : kvtr("Hold the mouse over the picture to see its real pixels six times larger"));
            }
            else if (h.kind == H_GUIDE) { tip = kvtrf("Show the [GUIDE] guide over the picture", { { "[GUIDE]", kvtr(kGuideLabel[std::clamp(h.a, 0, kGuideCount - 1)]) } }); }
            else if (h.kind == H_LINK360) { tip = kvtr("Take a 360 degree snapshot"); }
            else if (h.kind == H_PRESET)
            {
                // the last preset has words for its size, not numbers
                const S32 preset = std::clamp(h.a, 0, kPresetCount - 1);
                tip = preset == kPresetCount - 1 ? kvtr("Set the picture to the window as it is now")
                    : kvtrf("Set the picture to [SIZE]", { { "[SIZE]", kPresetSub[preset] } });
            }
            break;
        }
        setToolTip(LLStringExplicit(tip));
    }

    flushText(m.text);
    LLView::draw();
}

// the left column: guide tools, the picture frame, the three read-out cards
void KVSnapshotView::Impl::drawLeft(LLSnapshotLivePreview* pv, S32 left, S32 top, S32 width, S32 bottom)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 right = left + width;

    // tools row: guides, then the read-out switches, refresh and the 360 link
    S32 y = top;
    if (compact)
    {
        // [S24] the chips run on to further rows, so none is ever left out
        const S32 h = lh + 10;
        S32 x = left;
        addText(text, kvtr("GUIDES"), sm, x, y - h / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
        x += sm->getWidth(kvtr("GUIDES")) + 8;
        auto flow = [&](const std::string& label, bool on, S32 kind, S32 a)
        {
            const S32 w = std::min((S32)sm->getWidth(label) + 14, std::max(20, width));
            if (x + w > right && x > left) { x = left; y -= h + 3; }
            chip(LLRect(x, y, x + w, y - h), label, on, true, kind, a);
            x += w + 3;
        };
        for (S32 i = 0; i < kGuideCount; ++i)
        {
            flow(kvtr(kGuideLabel[i]), gSavedSettings.getBOOL(kGuideSetting[i]), H_GUIDE, i);
        }
        // the four tools stay together at the right, on this row if it has room
        const std::string tool[4] = { kvtr("CLIP", "clipping marks"), kvtr("LOUPE"), kvtr("REFRESH"), "360" };
        S32 tw = 3 * 3;
        for (const std::string& t : tool) { tw += sm->getWidth(t) + 14; }
        if (x + 6 + tw > right) { x = left; y -= h + 3; }
        x = std::max(x, right - tw);
        flow(tool[0], showClip, H_TOOL, T_CLIP);
        flow(tool[1], showLoupe, H_TOOL, T_LOUPE);
        flow(tool[2], false, H_TOOL, T_REFRESH);
        flow(tool[3], false, H_LINK360, 0);
        y -= h + 6;
    }
    else
    {
        const S32 h = lh + 10;
        S32 x = left;
        addText(text, kvtr("GUIDES"), sm, x, y - h / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
        x += sm->getWidth(kvtr("GUIDES")) + 8;
        for (S32 i = 0; i < kGuideCount; ++i)
        {
            const S32 w = sm->getWidth(kvtr(kGuideLabel[i])) + 14;
            chip(LLRect(x, y, x + w, y - h), kvtr(kGuideLabel[i]), gSavedSettings.getBOOL(kGuideSetting[i]), true, H_GUIDE, i);
            x += w + 3;
        }
        S32 rx = right;
        auto rchip = [&](const std::string& label, bool on, S32 kind, S32 a)
        {
            const S32 w = sm->getWidth(label) + 14;
            if (rx - w < x + 6) { return; }
            chip(LLRect(rx - w, y, rx, y - h), label, on, true, kind, a);
            rx -= w + 3;
        };
        rchip("360", false, H_LINK360, 0);
        rchip(kvtr("REFRESH"), false, H_TOOL, T_REFRESH);
        rchip(kvtr("LOUPE"), showLoupe, H_TOOL, T_LOUPE);
        rchip(kvtr("CLIP", "clipping marks"), showClip, H_TOOL, T_CLIP);
        y -= h + 6;
    }

    // the picture frame; the floater draws the picture inside the placeholder it is given
    const S32 info_h = 108;
    const S32 frame_h = std::max(compact ? 60 : 120, (y - bottom) - info_h - 8);
    const LLRect frame(left, y, right, y - frame_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(frame, LLColor4(0.f, 0.f, 0.f, 1.f), true);
    dx_rect_2d(frame, kvpalette::veil(0.14f), false);
    if (LLFloater* fl = floater())
    {
        if (LLUICtrl* ph = fl->findChild<LLUICtrl>("thumbnail_placeholder"))
        {
            LLRect r;
            v.localRectToOtherView(LLRect(frame.mLeft + 1, frame.mTop - 1, frame.mRight - 1, frame.mBottom + 1), &r, fl);
            if (!(ph->getRect() == r)) { ph->setShape(r); }
            ph->setVisible(true);
            imageRect = r;
        }
    }
    if (!pv || !pv->getThumbnailImage())
    {
        addText(text, kvtr("Rendering the picture..."), sm, (frame.mLeft + frame.mRight) / 2, (frame.mTop + frame.mBottom) / 2, LLColor4(0.37f, 0.42f, 0.49f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
    }
    y -= frame_h + 8;

    // read-out cards
    const S32 gap = 8;
    const S32 cw = (width - gap * 2) / 3;
    // [S24] compact: the detail card has the longest words and takes the larger share
    const S32 cn = compact ? (width - gap * 2) * 3 / 10 : cw;
    const LLRect c1(left, y, left + cn, y - info_h);
    const LLRect c2(c1.mRight + gap, y, c1.mRight + gap + cn, y - info_h);
    const LLRect c3(c2.mRight + gap, y, right, y - info_h);

    card(c1, kvtr("HISTOGRAM"));
    {
        const LLRect hr(c1.mLeft + 10, c1.mTop - 10 - lh - 6, c1.mRight - 10, c1.mBottom + 10);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(hr, LLColor4(0.f, 0.f, 0.f, 0.35f), true);
        if (stats.valid)
        {
            S32 peak = 1;
            for (S32 c = 0; c < 3; ++c) { for (S32 i = 0; i < kBins; ++i) { peak = std::max(peak, stats.bins[c][i]); } }
            const LLColor4 chan[3] = { LLColor4(1.f, 0.33f, 0.44f, 0.55f), LLColor4(0.24f, 0.86f, 0.59f, 0.55f), LLColor4(0.35f, 0.82f, 1.f, 0.55f) };
            for (S32 c = 0; c < 3; ++c)
            {
                for (S32 i = 0; i < kBins; ++i)
                {
                    const F32 t = std::sqrt((F32)stats.bins[c][i] / (F32)peak);
                    const S32 x0 = hr.mLeft + i * hr.getWidth() / kBins;
                    const S32 x1 = hr.mLeft + (i + 1) * hr.getWidth() / kBins;
                    const S32 hh = (S32)(t * (F32)(hr.getHeight() - 2));
                    if (hh > 0) { dx_rect_2d(LLRect(x0, hr.mBottom + hh, std::max(x1, x0 + 1), hr.mBottom), chan[c], true); }
                }
            }
            // [S24] compact: the card is too narrow for this beside its title, so it goes inside the graph
            addText(text, kvtrf("clipped [PERCENT]", { { "[PERCENT]", llformat("%.1f%%", stats.clipPercent) } }), sm, compact ? hr.mRight - 4 : c1.mRight - 10, compact ? hr.mTop - 2 : c1.mTop - 8, stats.clipPercent > 1.f ? kBad : kMute, DXFont::RIGHT, DXFont::TOP);
        }
    }

    card(c2, kvtr("OUTPUT"));
    {
        S32 ow = 0, oh = 0;
        if (pv && pv->getSnapshotUpToDate()) { ow = pv->getEncodedImageWidth(); oh = pv->getEncodedImageHeight(); }
        const F64 mp = (F64)ow * oh / 1e6;
        std::string aspect = "-";
        if (ow > 0 && oh > 0)
        {
            const F32 a = (F32)ow / (F32)oh;
            aspect = std::fabs(a - 16.f / 9.f) < 0.01f ? "16:9" : std::fabs(a - 9.f / 16.f) < 0.01f ? "9:16" : std::fabs(a - 1.f) < 0.01f ? "1:1"
                : std::fabs(a - 4.f / 3.f) < 0.01f ? "4:3" : llformat("%.2f:1", a);
        }
        const S32 kb = pv && pv->getSnapshotUpToDate() ? pv->getDataSize() >> 10 : 0;
        static const char* const kFormat[3] = { "PNG", "JPEG", "BMP" };
        struct Row { std::string k; std::string v; };
        const Row rows[4] = { { kvtr("Size"), ow > 0 ? llformat("%d x %d", ow, oh) : std::string("-") }, { kvtr("Aspect"), aspect },
                              { kvtr("Megapixels"), ow > 0 ? llformat("%.1f MP", mp) : std::string("-") },
                              { kvtr("File", "snapshot size"), ow > 0 ? (kb >= 1024 ? llformat("%.1f MB", kb / 1024.0) : llformat("%d KB", kb)) + " " + kFormat[std::clamp(gSavedSettings.getS32("SnapshotFormat"), 0, 2)] : std::string("-") } };
        S32 ry = c2.mTop - 10 - lh - 6;
        for (const Row& row : rows)
        {
            addText(text, row.k, sm, c2.mLeft + 10, ry, kMute, DXFont::LEFT, DXFont::TOP);
            addText(text, row.v, sm, c2.mRight - 10, ry, kText, DXFont::RIGHT, DXFont::TOP);
            ry -= lh + 4;
        }
    }

    card(c3, kvtr("DETAIL"));
    {
        const S32 ww = gViewerWindow->getWindowWidthRaw(), wh = gViewerWindow->getWindowHeightRaw();
        S32 ow = 0, oh = 0;
        if (pv && pv->getSnapshotUpToDate()) { ow = pv->getEncodedImageWidth(); oh = pv->getEncodedImageHeight(); }
        const bool up = ow > ww || oh > wh;
        // [S24] 1:1 when one side is the window's own, or with raw pixels (which EXR cannot use)
        const bool exact = ow == ww || oh == wh || (pv && pv->useRawPixels() && pv->getSnapshotFormat() != LLSnapshotModel::SNAPSHOT_FORMAT_EXR);
        const bool ui = gSavedSettings.getBOOL("RenderUIInSnapshot") || gSavedSettings.getBOOL("RenderHUDInSnapshot");
        struct Row { std::string k; std::string v; LLColor4 c; };
        const Row rows[4] = {
            { kvtr("Window"), llformat("%d x %d", ww, wh), kText },
            { kvtr("Rendered"), ow > 0 ? (up ? kvtr("window size, scaled") : exact ? kvtr("real pixels") : kvtr("resized")) : std::string("-"), up || !exact ? kWarn : kGood },
            { kvtr("Look"), gSavedSettings.getBOOL("RenderSnapshotNoPost") ? kvtr("raw (no post)") : kvtr("with post"), kText },
            { kvtr("Limit"), ui ? kvtr("window size (UI/HUD)") : kvtr("none", "limit"), ui ? kWarn : kText } };
        S32 ry = c3.mTop - 10 - lh - 6;
        for (const Row& row : rows)
        {
            addText(text, row.k, sm, c3.mLeft + 10, ry, kMute, DXFont::LEFT, DXFont::TOP);
            addText(text, fitText(sm, row.v, c3.getWidth() - 80), sm, c3.mRight - 10, ry, row.c, DXFont::RIGHT, DXFont::TOP);
            ry -= lh + 4;
        }
    }
}

// the right column: the tabs, the pane, the destination
void KVSnapshotView::Impl::drawRight(S32 left, S32 top, S32 width, S32 bottom)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    S32 y = top;
    // tabs
    {
        const S32 h = lh + 14;
        const S32 gap = 2;
        const S32 tw = (width - gap * (kTabCount - 1)) / kTabCount;
        for (S32 i = 0; i < kTabCount; ++i)
        {
            const LLRect r(left + i * (tw + gap), y, left + i * (tw + gap) + tw, y - h);
            chip(r, kvtr(kTabName[i]), tab == i, true, H_TAB, i);
        }
        y -= h + 6;
    }
    // the destination card is as tall as what it holds, and the pane takes the rest of the column
    if (compact)
    {
        // [S24] the pane has the whole column; draw() puts the destination in a column of its own
        drawPane(LLRect(left, y, left + width, bottom));
        return;
    }
    static const S32 kDestHeight[kDestCount] = { 150, 150, 200, 244 };
    const S32 dest_h = kDestHeight[std::max(0, currentDest())];
    const LLRect pane(left, y, left + width, bottom + dest_h + 8);
    drawPane(pane);
    drawDestination(LLRect(left, bottom + dest_h, left + width, bottom));
    (void)sm;
}

void KVSnapshotView::Impl::drawPane(const LLRect& pane)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const F32 sc = std::clamp((F32)pane.getHeight() / 392.f, 0.88f, 1.08f);
    auto u = [sc](S32 v) { return (S32)std::lround((F32)v * sc); };
    const S32 rowH = u(lh + 12);
    const S32 left = pane.mLeft + 10;
    if (LLComboBox* filters = find<LLComboBox>("filters_combobox"))
    {
        // its list opens only while it is visible, so it is shown on the Look tab alone
        if (tab != 1) { filters->setVisible(false); }
    }
    for (const char* name : { "kv_w", "kv_h" })
    {
        if (LLView* box = find<LLView>(name)) { box->setVisible(tab == 0); }
    }
    const S32 right = pane.mRight - 10;
    card(pane, std::string());

    S32 y = pane.mTop - 8;
    if (tab == 0)
    {
        addText(text, kvtr("SIZE"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        // presets, two rows of three
        const S32 gap = 5;
        const S32 pw = (right - left - gap * 2) / 3;
        const S32 ph = u(42);
        for (S32 i = 0; i < kPresetCount; ++i)
        {
            const S32 col = i % 3, row = i / 3;
            const LLRect pr(left + col * (pw + gap), y - row * (ph + gap), left + col * (pw + gap) + pw, y - row * (ph + gap) - ph);
            const bool hov = over(pr);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(pr, hov ? withAlpha(colA, 0.18f) : kvpalette::veil(0.04f), true);
            dx_rect_2d(pr, hov ? withAlpha(colA, 0.8f) : kvpalette::veil(0.14f), false);
            addText(text, fitText(DXFont::getFontSansSerifSmallBold(), kvtr(kPresetLabel[i]), pw - 4), DXFont::getFontSansSerifSmallBold(), (pr.mLeft + pr.mRight) / 2, (pr.mTop + pr.mBottom) / 2 + lh / 2 + 2, hov ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
            addText(text, fitText(sm, kvtr(kPresetSub[i]), pw - 4), sm, (pr.mLeft + pr.mRight) / 2, (pr.mTop + pr.mBottom) / 2 - lh / 2 - 2, kMute, DXFont::HCENTER, DXFont::VCENTER);
            addHit(pr, H_PRESET, i);
        }
        y -= (ph + gap) * 2 + u(8);

        // custom size: the two real boxes
        {
            LLPanelSnapshot* p = activePanel();
            LLSpinCtrl* ws = p ? p->getWidthSpinner() : nullptr;
            LLSpinCtrl* hs = p ? p->getHeightSpinner() : nullptr;
            LLLineEditor* we = find<LLLineEditor>("kv_w");
            LLLineEditor* he = find<LLLineEditor>("kv_h");
            const S32 fh = u(lh + 12);
            const S32 label_w = std::clamp((S32)sm->getWidth(kvtr("Width")) + 8, 44, 80);
            addText(text, fitText(sm, kvtr("Width"), label_w - 2), sm, left, y - fh / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
            const LLRect wr(left + label_w, y, left + label_w + 74, y - fh);
            addText(text, "x", sm, wr.mRight + 8, y - fh / 2, kMute, DXFont::HCENTER, DXFont::VCENTER);
            const LLRect hr(wr.mRight + 18, y, wr.mRight + 18 + 74, y - fh);
            addText(text, fitText(sm, kvtr("Height"), right - hr.mRight - 8), sm, hr.mRight + 8, y - fh / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
            for (const LLRect& rc : { wr, hr })
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(rc, kvpalette::veil(0.05f), true);
                dx_rect_2d(rc, kvpalette::veil(0.16f), false);
            }
            place(we, LLRect(wr.mLeft + 1, wr.mTop - 1, wr.mRight - 1, wr.mBottom + 1));
            place(he, LLRect(hr.mLeft + 1, hr.mTop - 1, hr.mRight - 1, hr.mBottom + 1));
            if (we && ws && !we->hasFocus()) { we->setText(llformat("%d", ws->getValue().asInteger())); }
            if (he && hs && !he->hasFocus()) { he->setText(llformat("%d", hs->getValue().asInteger())); }
            const bool enabled = ws && ws->getEnabled();
            we->setEnabled(enabled);
            he->setEnabled(enabled);
            y -= fh + u(10);
            LLUICtrl* lock = p ? p->findChild<LLUICtrl>(p->getAspectRatioCBName()) : nullptr;
            // [S24] textures never use it, so inventory has no switch
            if (currentDest() != 1)
            {
                // [S24] side by side: the column has no height to spare for a second row
                const S32 mid = (left + right) / 2;
                chip(LLRect(left, y, mid - 2, y - rowH), kvtr("Keep proportions"), lock && lock->getValue().asBoolean(), lock && lock->getEnabled(), H_LOCK, 0);
                chip(LLRect(mid + 2, y, right, y - rowH), kvtr("Raw pixels"), gSavedSettings.getBOOL("SnapshotRawPixels"), true, H_RAW, 0);
                y -= rowH + u(10);
            }
        }

        y -= u(4);
        for (S32 i = 0; i < kSwitchCount; ++i)
        {
            LLUICtrl* c = find<LLUICtrl>(kSwitches[i].ctrl);
            const bool two = kSwitches[i].sub[0] != 0;
            const S32 h = two ? u(2 * lh + 16) : rowH;
            // L$ balance only means something while the interface is in the picture
            const bool en = c != nullptr && (i != 2 || gSavedSettings.getBOOL("RenderUIInSnapshot"));
            switchRow(LLRect(left, y, right, y - h), kvtr(kSwitches[i].label), kSwitches[i].sub, gSavedSettings.getBOOL(kSwitches[i].setting), en, H_SWITCH, i);
            y -= h;
        }
        // 3D, for saving to disk
        {
            const S32 layout = gSavedSettings.getS32("SnapshotStereo");
            const bool enabled = currentDest() == 0 && !gSavedSettings.getBOOL("RenderUIInSnapshot");
            const S32 h = rowH;
            static const char* const kStereo[3] = { KVTR_NOOP("OFF"), KVTR_NOOP("ANAGLYPH"), KVTR_NOOP("SIDE BY SIDE") };
            addText(text, kvtr("3D"), sm, left + 4, y - h / 2, kText, DXFont::LEFT, DXFont::VCENTER);
            const S32 label_w = 34;
            const S32 sw = (right - left - label_w) / 3;
            for (S32 i = 0; i < 3; ++i)
            {
                const S32 x = left + label_w + i * sw;
                chip(LLRect(x, y, x + sw, y - h), kvtr(kStereo[i]), layout == i, enabled, H_STEREO, i);
            }
        }
    }
    else if (tab == 1)
    {
        addText(text, kvtr("FILTER"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        LLComboBox* filters = find<LLComboBox>("filters_combobox");
        if (filters) { filters->setVisible(true); }
        const S32 fh = u(lh + 14);
        const LLRect fr(left, y, right, y - fh);
        select(fr, filters ? filters->getSimple() : kvtr("No Filter"), filters != nullptr, H_FILTER);
        if (filters) { place(filters, LLRect(fr.mLeft, fr.mBottom + 1, fr.mLeft + 1, fr.mBottom)); }
        y -= fh + u(22);
        addText(text, kvtr("EXPOSURE"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        const F32 ex = gSavedSettings.getF32("RenderExposure");
        sliderRow(LLRect(left, y, right, y - 34), kvtr("Exposure"), llformat("%.2f", ex), ex / 8.f, S_EXPOSURE, 0.f, 8.f, true);
        y -= u(50);
        addText(text, kvtr("GUIDES"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        const F32 gop = gSavedSettings.getF32("SnapshotGuideOpacity");
        sliderRow(LLRect(left, y, right, y - 34), kvtr("Opacity"), llformat("%.0f%%", gop * 100.f), gop, S_GUIDEOPACITY, 0.f, 1.f, true);
        y -= u(50);
        switchRow(LLRect(left, y, right, y - rowH), kvtr("No post-processing"), "", gSavedSettings.getBOOL(kSwitches[3].setting), true, H_SWITCH, 3);
    }
    else if (tab == 2)
    {
        addText(text, kvtr("FORMAT"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        LLComboBox* fmt = find<LLComboBox>("local_format_combo");
        const S32 fmt_index = gSavedSettings.getS32("SnapshotFormat");
        const bool local = currentDest() == 0;
        static const char* const kFmt[4] = { "PNG", "JPEG", "BMP", "EXR+PNG" };
        const S32 h = u(lh + 14);
        const S32 sw = (right - left) / 4;
        for (S32 i = 0; i < 4; ++i)
        {
            chip(LLRect(left + i * sw, y, left + (i + 1) * sw, y - h), kFmt[i], fmt_index == i, local && fmt, H_FMT, i);
        }
        y -= h + u(22);
        LLUICtrl* qs = inActive<LLUICtrl>("image_quality_slider");
        const bool qe = qs && qs->getVisible();
        const S32 q = gSavedSettings.getS32("SnapshotQuality");
        sliderRow(LLRect(left, y, right, y - 34), kvtr("Quality"), llformat("%d", q), (F32)(q - 1) / 99.f, S_QUALITY, 1.f, 100.f, qe);
        y -= u(46);
        if (!local)
        {
            addText(text, fitText(sm, kvtr("Format is fixed for this destination."), right - left), sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
        }
        else if (!qe)
        {
            addText(text, fitText(sm, kvtr("Quality applies to JPEG."), right - left), sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
        }
    }
    else
    {
        // burst
        addText(text, kvtr("BURST"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        const S32 sh = u(lh + 12);
        stepper(LLRect(left, y, right, y - sh), kvtr("Shots"), llformat("%d", gSavedSettings.getS32("SnapshotBurstCount")), 0);
        y -= sh + u(8);
        stepper(LLRect(left, y, right, y - sh), kvtr("Every (s)"), llformat("%.2f", gSavedSettings.getF32("SnapshotBurstIntervalSec")), 1);
        y -= sh + u(8);
        switchRow(LLRect(left, y, right, y - rowH), kvtr("Exposure bracket"), "", gSavedSettings.getBOOL("SnapshotBracketEnable"), true, H_BRACKET, 0);
        y -= rowH + u(4);
        stepper(LLRect(left, y, right, y - sh), kvtr("EV step"), llformat("%.2f", gSavedSettings.getF32("SnapshotBracketEVStep")), 2);
        y -= sh + u(12);
        {
            const S32 bw = (right - left);
            chip(LLRect(left, y, left + bw, y - sh), kvtr("START BURST"), false, true, H_ACTION, 0);
            y -= sh + u(22);
        }
        // camera sweep
        addText(text, kvtr("CAMERA SWEEP"), DXFont::getFontSansSerifSmallBold(), left, y, colA, DXFont::LEFT, DXFont::TOP);
        y -= u(lh + 8);
        const S32 half = (right - left - 4) / 2;
        chip(LLRect(left, y, left + half, y - sh), kvtr("SET A"), false, true, H_ACTION, 1);
        chip(LLRect(left + half + 4, y, right, y - sh), kvtr("SET B"), false, true, H_ACTION, 2);
        y -= sh + u(8);
        if (LLTextBox* st = find<LLTextBox>("interp_status"))
        {
            addText(text, st->getText(), sm, left, y, kDim, DXFont::LEFT, DXFont::TOP);
        }
        y -= lh + u(10);
        stepper(LLRect(left, y, right, y - sh), kvtr("Frames"), llformat("%d", gSavedSettings.getS32("SnapshotInterpSteps")), 3);
        y -= sh + u(8);
        {
            const std::string kEaseLabel[4] = { kvtr("LINEAR", "easing"), kvtr("IN", "easing"), kvtr("OUT", "easing"), kvtr("IN/OUT", "easing") };
            // the setting is the index of the curve: 0 linear, 1 in, 2 out, 3 in/out
            const S32 cur = std::clamp(gSavedSettings.getS32("SnapshotInterpEase"), 0, 3);
            const S32 ew = (right - left) / 4;
            for (S32 i = 0; i < 4; ++i)
            {
                chip(LLRect(left + i * ew, y, left + (i + 1) * ew, y - sh), kEaseLabel[i], cur == i, true, H_EASE, i);
            }
            y -= sh + u(10);
        }
        chip(LLRect(left, y, right, y - sh), kvtr("RENDER SWEEP"), false, true, H_ACTION, 3);
    }
}

void KVSnapshotView::Impl::drawDestination(const LLRect& cardRect)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    card(cardRect, kvtr("DESTINATION"));
    const S32 dest = std::max(0, currentDest());
    const S32 left = cardRect.mLeft + 10;
    const S32 right = cardRect.mRight - 10;
    S32 y = cardRect.mTop - 8 - lh - 6;
    {
        const S32 h = lh + 12;
        const S32 gap = 3;
        S32 widths[kDestCount];
        S32 total = 0;
        for (S32 i = 0; i < kDestCount; ++i) { widths[i] = sm->getWidth(kvtr(kDestLabel[i])) + 18; total += widths[i]; }
        const S32 spare = std::max(0, (right - left - gap * (kDestCount - 1)) - total) / kDestCount;
        S32 x = left;
        for (S32 i = 0; i < kDestCount; ++i)
        {
            // equal shares when the words are too long for the row
            const S32 room = right - left - gap * (kDestCount - 1);
            const S32 w = total > room ? room / kDestCount : widths[i] + spare;
            chip(LLRect(x, y, x + w, y - h), kvtr(kDestLabel[i]), dest == i, true, H_DEST, i);
            x += w + gap;
        }
        y -= h + 8;
    }
    // the real destination panels sit in this area; only the active one shows its own editors
    const LLRect area(left, y, right, cardRect.mBottom + 8);
    if (LLSideTrayPanelContainer* c = container())
    {
        LLRect r;
        v.localRectToOtherView(area, &r, c->getParent());
        if (!(c->getRect() == r)) { c->setShape(r); }
    }
    const S32 fh = lh + 10;
    if (dest == 0)
    {
        addText(text, kvtr("Saves to"), sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
        addText(text, fitText(sm, LLViewerWindow::getLastSnapshotDir().empty() ? kvtr("your Pictures folder, you choose with Save As") : LLViewerWindow::getLastSnapshotDir(), right - left), sm, left, y - lh - 3, kDim, DXFont::LEFT, DXFont::TOP);
    }
    else if (dest == 1)
    {
        if (LLTextBox* hint = inActive<LLTextBox>("hint_lbl"))
        {
            for (const std::string& line : wrapUtf8(sm, hint->getText(), right - left))
            {
                if (y - lh < cardRect.mBottom) { break; }
                addText(text, line, sm, left, y, kDim, DXFont::LEFT, DXFont::TOP);
                y -= lh + 1;
            }
        }
    }
    else if (dest == 2)
    {
        addText(text, kvtr("Caption"), sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
        y -= lh + 4;
        const LLRect cr(left, y, right, y - fh * 2 - 4);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(cr, kvpalette::veil(0.05f), true);
        dx_rect_2d(cr, kvpalette::veil(0.16f), false);
        place(inActive<LLView>("caption"), LLRect(cr.mLeft + 1, cr.mTop - 1, cr.mRight - 1, cr.mBottom + 1));
        y -= fh * 2 + 12;
        LLUICtrl* loc = inActive<LLUICtrl>("add_location_cb");
        switchRow(LLRect(left, y, right, y - fh - 2), kvtr("Include location"), "", loc && loc->getValue().asBoolean(), loc != nullptr, H_LOCATION, 0);
        // the classic check box is a real control and is moved out of the way
        if (loc) { place(loc, LLRect(left, y, left + 1, y - 1)); }
    }
    else
    {
        struct F { std::string label; const char* ctrl; };
        const F fields[3] = { { kvtr("To", "e-mail"), "to_form" }, { kvtr("Your name"), "name_form" }, { kvtr("Subject", "e-mail"), "subject_form" } };
        for (const F& f : fields)
        {
            addText(text, fitText(sm, f.label, 68), sm, left, y - fh / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
            const LLRect fr(left + 70, y, right, y - fh);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(fr, kvpalette::veil(0.05f), true);
            dx_rect_2d(fr, kvpalette::veil(0.16f), false);
            place(inActive<LLView>(f.ctrl), LLRect(fr.mLeft + 1, fr.mTop - 1, fr.mRight - 1, fr.mBottom + 1));
            y -= fh + 3;
        }
        const LLRect mr(left, y, right, cardRect.mBottom + 8);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(mr, kvpalette::veil(0.05f), true);
        dx_rect_2d(mr, kvpalette::veil(0.16f), false);
        place(inActive<LLView>("msg_form"), LLRect(mr.mLeft + 1, mr.mTop - 1, mr.mRight - 1, mr.mBottom + 1));
    }
}

// +--------------------------------------------------------------------------+
// | OVERLAY: clipping marks and the loupe, over the picture                  |
// +--------------------------------------------------------------------------+

void KVSnapshotView::drawOverlay()
{
    Impl& m = *mImpl;
    LLFloaterSnapshot* fl = m.floater();
    LLSnapshotLivePreview* pv = m.preview();
    if (!fl || !pv || !pv->getThumbnailImage() || !pv->getSnapshotUpToDate()) { return; }
    DXFont* sm = DXFont::getFontSansSerifSmall();

    const LLRect& ph = m.imageRect;
    const S32 tw = pv->getThumbnailWidth();
    const S32 th = pv->getThumbnailHeight();
    if (tw <= 0 || th <= 0) { return; }
    const S32 ox = ph.mLeft + (ph.getWidth() - tw) / 2;
    const S32 oy = ph.mBottom + (ph.getHeight() - th) / 2;
    const LLRect img(ox, oy + th, ox + tw, oy);

    // clipped areas: a red check over the blocks that are blown out
    if (m.showClip && m.stats.valid)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        const LLColor4 red(1.f, 0.42f, 0.506f, 0.32f);
        for (S32 by = 0; by < kBlocksY; ++by)
        {
            for (S32 bx = 0; bx < kBlocksX; ++bx)
            {
                if (!m.stats.clip[by * kBlocksX + bx]) { continue; }
                // the raw picture is stored from the bottom row up
                const S32 x0 = img.mLeft + bx * tw / kBlocksX;
                const S32 x1 = img.mLeft + (bx + 1) * tw / kBlocksX;
                const S32 y0 = img.mBottom + by * th / kBlocksY;
                const S32 y1 = img.mBottom + (by + 1) * th / kBlocksY;
                dx_rect_2d(LLRect(x0, y1 + 1, x1 + 1, y0), red, true);
            }
        }
    }

    // the loupe: real pixels of the saved picture, six times larger
    S32 mx = 0, my = 0;
    LLUI::getInstance()->getMousePositionLocal(fl, &mx, &my);
    if (!m.showLoupe || !img.pointInRect(mx, my) || !m.stats.valid) { return; }
    LLImageRaw* raw = pv->getInspectRaw();
    if (!raw || raw->isBufferInvalid() || raw->getComponents() < 3) { return; }
    const S32 rw = raw->getWidth(), rh = raw->getHeight();
    const S32 px = std::clamp((S32)((F64)(mx - img.mLeft) / tw * rw), 0, rw - 1);
    const S32 py = std::clamp((S32)((F64)(my - img.mBottom) / th * rh), 0, rh - 1);
    const S32 N = 21;
    const S32 Z = 6;
    const S32 box = N * Z;
    S32 lx = mx + 22;
    S32 ly = my + 22;
    const LLRect floater_rect = fl->getLocalRect();
    if (lx + box > floater_rect.mRight - 4) { lx = mx - 22 - box; }
    if (ly + box > floater_rect.mTop - 24) { ly = my - 22 - box; }
    lx = std::max(4, lx);
    ly = std::max(4, ly);

    LLImageDataSharedLock lock(raw);
    const U8* d = raw->getData();
    const S32 comps = raw->getComponents();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(lx - 1, ly + box + 1, lx + box + 1, ly - 1), LLColor4(0.f, 0.f, 0.f, 1.f), true);
    U8 centre[3] = { 0, 0, 0 };
    for (S32 j = 0; j < N; ++j)
    {
        for (S32 i = 0; i < N; ++i)
        {
            const S32 sx = std::clamp(px - N / 2 + i, 0, rw - 1);
            const S32 sy = std::clamp(py - N / 2 + j, 0, rh - 1);
            const U8* p = d + ((size_t)sy * rw + sx) * comps;
            if (i == N / 2 && j == N / 2) { centre[0] = p[0]; centre[1] = p[1]; centre[2] = p[2]; }
            dx_rect_2d(LLRect(lx + i * Z, ly + (j + 1) * Z, lx + (i + 1) * Z, ly + j * Z), LLColor4(p[0] / 255.f, p[1] / 255.f, p[2] / 255.f, 1.f), true);
        }
    }
    const LLRect cr(lx + (N / 2) * Z, ly + (N / 2 + 1) * Z, lx + (N / 2 + 1) * Z, ly + (N / 2) * Z);
    dx_rect_2d(cr, m.colA, false);
    dx_rect_2d(LLRect(lx - 1, ly + box + 1, lx + box + 1, ly - 1), m.colA, false);
    // the read-out strip under the loupe
    const std::string info = llformat("%d, %d   #%02X%02X%02X   %d %d %d", px, py, centre[0], centre[1], centre[2], centre[0], centre[1], centre[2]);
    dx_rect_2d(LLRect(lx - 1, ly - 1, lx + box + 1, ly - 1 - (m.lh + 6)), LLColor4(0.f, 0.f, 0.f, 0.85f), true);
    TextList text;
    addText(text, info, sm, lx + 4, ly - 4 - m.lh / 2, LLColor4(0.91f, 0.93f, 0.97f, 1.f), DXFont::LEFT, DXFont::VCENTER);
    flushText(text);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVSnapshotView::Impl::press(const Hit& h)
{
    LLFloaterSnapshot* fl = floater();
    switch (h.kind)
    {
    case H_DISP:
        kvui::nextWindowTheme(&v);
        break;
    case H_GUIDE:
    {
        const char* s = kGuideSetting[std::clamp(h.a, 0, kGuideCount - 1)];
        gSavedSettings.setBOOL(s, !gSavedSettings.getBOOL(s));
        break;
    }
    case H_TOOL:
        if (h.a == T_REFRESH) { pressControl("new_snapshot_btn"); }
        else if (h.a == T_CLIP) { showClip = !showClip; }
        else { showLoupe = !showLoupe; }
        break;
    case H_LINK360:
        if (fl) { fl->on360Snapshot(); }
        break;
    case H_TAB: tab = h.a; break;
    case H_PRESET:
        if (fl) { fl->onPresetClicked(kPresetName[std::clamp(h.a, 0, kPresetCount - 1)]); }
        break;
    case H_LOCK:
        if (LLPanelSnapshot* p = activePanel())
        {
            if (LLUICtrl* c = p->findChild<LLUICtrl>(p->getAspectRatioCBName()))
            {
                c->setValue(LLSD(!c->getValue().asBoolean()));
                c->onCommit();
            }
        }
        break;
    case H_RAW:
        gSavedSettings.setBOOL("SnapshotRawPixels", !gSavedSettings.getBOOL("SnapshotRawPixels"));
        if (fl) { fl->notify(LLSD().with("raw-pixels-change", true)); }
        break;
    case H_SWITCH:
    {
        const SwitchDef& sw = kSwitches[std::clamp(h.a, 0, kSwitchCount - 1)];
        const bool now = !gSavedSettings.getBOOL(sw.setting);
        gSavedSettings.setBOOL(sw.setting, now);
        // the classic check box follows, and its own handler does what the window did on a click
        if (LLUICtrl* c = find<LLUICtrl>(sw.ctrl))
        {
            c->setValue(LLSD(now));
            c->onCommit();
        }
        break;
    }
    case H_STEREO:
        gSavedSettings.setS32("SnapshotStereo", h.a);
        break;
    case H_FILTER:
        if (LLComboBox* c = find<LLComboBox>("filters_combobox")) { c->showList(); }
        break;
    case H_FMT:
        if (LLComboBox* c = find<LLComboBox>("local_format_combo"))
        {
            c->selectNthItem(h.a);
            c->onCommit();
        }
        break;
    case H_STEP:
    {
        const S32 dir = h.b;
        if (h.a == 0) { gSavedSettings.setS32("SnapshotBurstCount", std::clamp(gSavedSettings.getS32("SnapshotBurstCount") + dir, 1, 60)); }
        else if (h.a == 1) { gSavedSettings.setF32("SnapshotBurstIntervalSec", std::clamp(gSavedSettings.getF32("SnapshotBurstIntervalSec") + 0.25f * dir, 0.1f, 60.f)); }
        else if (h.a == 2) { gSavedSettings.setF32("SnapshotBracketEVStep", std::clamp(gSavedSettings.getF32("SnapshotBracketEVStep") + 0.25f * dir, 0.1f, 3.f)); }
        else { gSavedSettings.setS32("SnapshotInterpSteps", std::clamp(gSavedSettings.getS32("SnapshotInterpSteps") + dir, 2, 600)); }
        break;
    }
    case H_BRACKET:
        gSavedSettings.setBOOL("SnapshotBracketEnable", !gSavedSettings.getBOOL("SnapshotBracketEnable"));
        break;
    case H_ACTION:
        pressControl(h.a == 0 ? "burst_start_btn" : (h.a == 1 ? "interp_set_a_btn" : (h.a == 2 ? "interp_set_b_btn" : "interp_render_btn")));
        break;
    case H_EASE:
        gSavedSettings.setS32("SnapshotInterpEase", std::clamp(h.a, 0, 3));
        break;
    case H_DEST:
        pressControl(kDestButton[std::clamp(h.a, 0, kDestCount - 1)]);
        break;
    case H_CAPTURE:
    case H_SAVEAS:
    {
        const S32 dest = std::max(0, currentDest());
        if (LLUICtrl* action = inActive<LLUICtrl>(kDestAction[dest]))
        {
            if (dest == 0) { action->setValue(LLSD(h.kind == H_SAVEAS ? "save as" : "save")); }
            action->onCommit();
        }
        break;
    }
    case H_LOCATION:
        if (LLUICtrl* c = inActive<LLUICtrl>("add_location_cb"))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
            c->onCommit();
        }
        break;
    default:
        break;
    }
}

bool KVSnapshotView::handleMouseDown(S32 x, S32 y, MASK mask)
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
    for (const Impl::SliderRect& s : m.sliders)
    {
        if (!s.rect.pointInRect(x, y)) { continue; }
        m.dragging = s.id;
        gFocusMgr.setMouseCapture(this);
        handleHover(x, y, mask);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVSnapshotView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mImpl->dragging >= 0)
    {
        mImpl->dragging = -1;
        gFocusMgr.setMouseCapture(nullptr);
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVSnapshotView::handleHover(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    m.inside = true;
    if (m.dragging >= 0)
    {
        for (const Impl::SliderRect& s : m.sliders)
        {
            if (s.id != m.dragging) { continue; }
            const F32 t = std::clamp((F32)(x - (s.rect.mLeft + 4)) / (F32)std::max(1, s.rect.getWidth() - 8), 0.f, 1.f);
            const F32 value = s.lo + (s.hi - s.lo) * t;
            if (s.id == S_EXPOSURE) { gSavedSettings.setF32("RenderExposure", value); }
            else if (s.id == S_GUIDEOPACITY) { gSavedSettings.setF32("SnapshotGuideOpacity", value); }
            else if (s.id == S_QUALITY)
            {
                if (LLUICtrl* q = m.inActive<LLUICtrl>("image_quality_slider"))
                {
                    q->setValue(LLSD((S32)std::lround(value)));
                    q->onCommit();
                }
            }
            break;
        }
    }
    return true;
}

void KVSnapshotView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
