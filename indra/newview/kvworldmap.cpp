/**
 * @file kvworldmap.cpp
 * @brief S24 World Map: the body of the World Map window, one custom-drawn view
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

#include "kvworldmap.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llbutton.h"
#include "llcombobox.h"
#include "llfloaterworldmap.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "llsearcheditor.h"
#include "llsliderctrl.h"
#include "llspinctrl.h"
#include "lltimer.h"
#include "lltracker.h"
#include "llviewercontrol.h"
#include "llworldmap.h"
#include "llworldmapview.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 World Map                                                            |
// |                                                                          |
// | The floater (LLFloaterWorldMap) does everything. The real map is placed  |
// | in a frame by this view; the layer chips, the find, selection and events |
// | cards and the zoom read and press the classic controls, which stay as    |
// | hidden state. The effects on the map itself are drawn by LLWorldMapView. |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVWorldMapView> r("kv_worldmap_view");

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

    // text and washes over a backdrop that is dark under every theme
    LLColor4 onDark(int role) { return kvpalette::light() ? kvpalette::defaultTone(role, false) : kvpalette::tone(role); }

    enum HitKind { H_DISP = 1, H_SHOW, H_FXBTN, H_MYLOC, H_HOME, H_COLLAPSE, H_TAB, H_RESULT, H_FIND, H_CLEAR, H_COMBO, H_TELEPORT, H_SLURL,
                   H_SHOWSEL, H_EVENT, H_ZIN, H_ZOUT, H_LIFT, H_FXROW, H_ZOOM };

    struct ShowDef { const char* label; const char* setting; };
    const S32 kShowCount = 5;
    const ShowDef kShow[kShowCount] = {
        { KVTR_NOOP("PEOPLE"), "MapShowPeople" }, { KVTR_NOOP("INFOHUBS"), "MapShowInfohubs" }, { KVTR_NOOP("LAND FOR SALE"), "MapShowLandForSale" },
        { KVTR_NOOP("EVENTS"), "MapShowEvents" }, { KVTR_NOOP("GRID COORDS"), "MapShowGridCoords" } };

    struct FxDef { const char* label; const char* setting; };
    const S32 kFxCount = 10;
    const FxDef kFx[kFxCount] = {
        { KVTR_NOOP("Shaded relief"), "KVMapRelief" }, { KVTR_NOOP("Contour lines"), "KVMapContours" }, { KVTR_NOOP("Water depth"), "KVMapWater" },
        { KVTR_NOOP("Buildings"), "KVMapBuildings" }, { KVTR_NOOP("Sun shadows"), "KVMapShadows" }, { KVTR_NOOP("Edge glow"), "KVMapGlow" },
        { KVTR_NOOP("Maturity borders"), "KVMapBorders" }, { KVTR_NOOP("Activity glow"), "KVMapHeat" }, { KVTR_NOOP("Compass ring"), "KVMapCompass" },
        { KVTR_NOOP("Scan lines + vignette"), "KVMapFx" } };

    const S32 kTabCount = 3;
    const char* const kTabName[kTabCount] = { KVTR_NOOP("REGIONS"), KVTR_NOOP("FRIENDS"), KVTR_NOOP("LANDMARKS") };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }

    // the drop-down list of a combo box is one of its children
    bool listOpen(const LLView* combo)
    {
        for (const LLView* child : *combo->getChildList())
        {
            if (dynamic_cast<const LLScrollListCtrl*>(child)) { return child->getVisible(); }
        }
        return false;
    }
}

struct KVWorldMapView::Impl
{
    struct Hit { LLRect rect; S32 kind = 0; S32 a = 0; };

    explicit Impl(KVWorldMapView& view) : v(view) {}

    KVWorldMapView& v;
    TextList text;
    std::vector<Hit> hits;
    std::vector<Hit> ovHits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    bool sideHidden = false;
    bool fxOpen = false;
    S32 tab = 0;
    S32 resScroll = 0;
    S32 resScrollMax = 0;
    bool dragZoom = false;
    bool wired = false;
    LLRect zoomTrack;
    LLRect mapRect;          // the frame of the real map, in floater coordinates
    LLRect floaterRect;

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(std::vector<Hit>& list, const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        list.push_back(h);
    }

    LLFloaterWorldMap* floater() { return v.getParentByType<LLFloaterWorldMap>(); }
    template <class T> T* find(const char* name)
    {
        LLFloaterWorldMap* fl = floater();
        return fl ? fl->findChild<T>(name) : nullptr;
    }
    LLWorldMapView* mapView() { return dynamic_cast<LLWorldMapView*>(find<LLView>("objects_mapview")); }
    void pressButton(const char* name)
    {
        if (LLButton* b = find<LLButton>(name)) { b->onCommit(); }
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
    void chip(std::vector<Hit>& list, const LLRect& rc, const std::string& label, bool on, bool enabled, S32 kind, S32 a = 0, const LLColor4* tint = nullptr, TextList* into = nullptr)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const LLColor4 t = tint ? *tint : colA;
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        // chips given their own text list lie over the map picture
        const bool plated = kvui::plate(rc, t, enabled, hov, false, on, false);
        const bool over_map = into && !plated;
        if (!plated)
        {
            dx_rect_2d(rc, on ? withAlpha(t, hov ? 0.30f : 0.18f) : (hov ? withAlpha(t, 0.20f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(t, 0.85f) : (over_map ? LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f) : kvpalette::veil(enabled ? 0.16f : 0.08f)), false);
        }
        addText(into ? *into : text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
            over_map ? onDark(enabled ? (on || hov ? kvpalette::T_TEXT : kvpalette::T_DIM) : kvpalette::T_MUTE)
                     : (enabled ? (on || hov ? kText : kDim) : kMute), DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { addHit(list, rc, kind, a); }
    }
    void button(const LLRect& rc, const std::string& title, const std::string& sub, bool enabled, S32 kind)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        DXFont* bold = DXFont::getFontSansSerifSmallBold();
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, colA, enabled, hov, false, false, false))
        {
            fillChamfer(rc, 8, mix(kGlass, colA, hov ? 0.30f : (enabled ? 0.16f : 0.05f)), mix(kGlass, colA, hov ? 0.20f : (enabled ? 0.08f : 0.02f)));
            outlineChamfer(rc, 8, withAlpha(colA, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
        }
        addText(text, fitText(bold, title, rc.getWidth() - 20), bold, rc.mLeft + 10, rc.mTop - 7, enabled ? kText : kMute, DXFont::LEFT, DXFont::TOP);
        addText(text, fitText(sm, sub, rc.getWidth() - 20), sm, rc.mLeft + 10, rc.mBottom + 6, enabled ? kDim : kMute, DXFont::LEFT, DXFont::BOTTOM);
        if (enabled) { addHit(hits, rc, kind); }
    }
    void switchRow(const LLRect& rc, const std::string& label, bool on, S32 kind, S32 a, std::vector<Hit>& list, TextList* into = nullptr)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const S32 mid = (rc.mTop + rc.mBottom) / 2;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        drawSwitch(rc.mRight - 4, mid, on, kGlass, colA);
        addText(into ? *into : text, fitText(sm, label, rc.getWidth() - 44), sm, rc.mLeft + 4, mid, kText, DXFont::LEFT, DXFont::VCENTER);
        addHit(list, rc, kind, a);
    }
    void select(const LLRect& rc, const std::string& value, bool enabled, S32 kind, S32 a)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, kvpalette::veil(enabled ? 0.05f : 0.025f), true);
        dx_rect_2d(rc, hov ? withAlpha(colA, 0.8f) : kvpalette::veil(enabled ? 0.16f : 0.08f), false);
        addText(text, fitText(sm, value, rc.getWidth() - 26), sm, rc.mLeft + 8, (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
        addText(text, "v", sm, rc.mRight - 10, (rc.mTop + rc.mBottom) / 2, enabled ? kDim : kMute, DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { addHit(hits, rc, kind, a); }
    }

    void wire();
    void press(const Hit& h);
    void drawFind(const LLRect& card);
    void drawSelection(const LLRect& card);
};

KVWorldMapView::KVWorldMapView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVWorldMapView::~KVWorldMapView()
{
    delete mImpl;
}

// the three coordinate boxes are real editors that set the classic spinners
void KVWorldMapView::Impl::wire()
{
    if (wired) { return; }
    LLLineEditor* boxes[3] = { find<LLLineEditor>("kv_x"), find<LLLineEditor>("kv_y"), find<LLLineEditor>("kv_z") };
    const char* const spinners[3] = { "teleport_coordinate_x", "teleport_coordinate_y", "teleport_coordinate_z" };
    if (!boxes[0] || !boxes[1] || !boxes[2]) { return; }
    wired = true;
    for (S32 i = 0; i < 3; ++i)
    {
        LLLineEditor* box = boxes[i];
        const char* spinner_name = spinners[i];
        box->setCommitOnFocusLost(true);
        box->setPrevalidate(LLTextValidate::validateNonNegativeS32);
        box->setCommitCallback([this, box, spinner_name](LLUICtrl*, const LLSD&)
        {
            if (LLUICtrl* spin = find<LLUICtrl>(spinner_name))
            {
                spin->setValue(LLSD((S32)atoi(box->getText().c_str())));
                spin->onCommit();
            }
        });
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVWorldMapView::draw()
{
    Impl& m = *mImpl;
    LLFloaterWorldMap* fl = m.floater();
    LLWorldMapView* map = m.mapView();
    if (!fl || !map) { return; }
    m.wire();

    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.floaterRect = fl->getLocalRect();
    m.hits.clear();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = 12;
    const S32 top = m.H - pad;
    const S32 SIDE = 300;

    // header: the S24 mark, how live the map is, DISP
    const bool live = map->getScale() >= 160.f;
    {
        const S32 h = 28;
        addText(m.text, kvui::headTitle("S24 " + kvtr("MAP")), bold, pad, top - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        S32 right = m.W - pad;
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 18;
        m.chip(m.hits, LLRect(right - dw, top - 3, right, top - h + 3), disp, false, true, H_DISP);
        right -= dw + 8;
        const std::string badge = live ? kvtr("LIVE DATA NEAR YOU") : kvtr("FLAT TILES: WHOLE GRID");
        const LLColor4 bc = live ? kGood : kWarn;
        const S32 bw = sm->getWidth(badge) + 18;
        const LLRect br(right - bw, top - 3, right, top - h + 3);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(br, withAlpha(bc, 0.12f), true);
        dx_rect_2d(br, withAlpha(bc, 0.55f), false);
        addText(m.text, badge, sm, (br.mLeft + br.mRight) / 2, (br.mTop + br.mBottom) / 2, bc, DXFont::HCENTER, DXFont::VCENTER);
    }

    // the tools row: what to show, then the effects, my location and home
    S32 y = top - 28 - 6;
    {
        const S32 h = m.lh + 10;
        S32 x = pad;
        addText(m.text, kvtr("SHOW"), sm, x, y - h / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
        x += sm->getWidth(kvtr("SHOW")) + 8;
        const bool enabled = map->showRegionInfo();
        for (S32 i = 0; i < kShowCount; ++i)
        {
            const S32 w = sm->getWidth(kvtr(kShow[i].label)) + 16;
            m.chip(m.hits, LLRect(x, y, x + w, y - h), kvtr(kShow[i].label), gSavedSettings.getBOOL(kShow[i].setting), enabled, H_SHOW, i);
            x += w + 3;
        }
        S32 rx = m.W - pad;
        auto rchip = [&](const std::string& label, bool on, S32 kind)
        {
            const S32 w = sm->getWidth(label) + 16;
            if (rx - w < x + 6) { return; }
            m.chip(m.hits, LLRect(rx - w, y, rx, y - h), label, on, true, kind);
            rx -= w + 3;
        };
        rchip(kvtr("GO HOME"), false, H_HOME);
        rchip(kvtr("MY LOCATION"), false, H_MYLOC);
        rchip(kvtr("EFFECTS"), m.fxOpen, H_FXBTN);
        y -= h + 8;
    }

    // the frame of the map, the zoom under it, and the side column
    const S32 foot = m.lh + 12;
    const S32 zoom_h = m.lh + 14;
    const S32 map_right = m.sideHidden ? m.W - pad - 20 : m.W - pad - SIDE - 24;
    const S32 map_bottom = foot + 8 + zoom_h + 8;
    const LLRect frame(pad, y, std::max(pad + 120, map_right), std::max(map_bottom + 80, map_bottom));
    m.mapRect = LLRect(frame.mLeft + 1, frame.mTop - 1, frame.mRight - 1, frame.mBottom + 1);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(frame, LLColor4(0.f, 0.f, 0.f, 0.5f), true);
    dx_rect_2d(frame, kvpalette::veil(0.14f), false);
    m.place(map, m.mapRect);

    // the collapse tab between the map and the side column
    {
        const LLRect tab(frame.mRight + 4, frame.mTop, frame.mRight + 20, frame.mBottom);
        m.chip(m.hits, tab, m.sideHidden ? "<" : ">", false, true, H_COLLAPSE);
    }

    // the zoom
    {
        LLSliderCtrl* slider = m.find<LLSliderCtrl>("zoom slider");
        const S32 mid = foot + 8 + zoom_h / 2;
        addText(m.text, kvtr("ZOOM"), sm, pad, mid, kMute, DXFont::LEFT, DXFont::VCENTER);
        const S32 left = pad + sm->getWidth(kvtr("ZOOM")) + 12;
        const S32 right = frame.mRight - 60;
        m.zoomTrack = LLRect(left, mid + 8, std::max(left + 40, right), mid - 8);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(m.zoomTrack.mLeft, mid + 2, m.zoomTrack.mRight, mid - 2), kvpalette::veil(0.10f), true);
        if (slider)
        {
            const F32 lo = slider->getMinValue(), hi = slider->getMaxValue();
            const F32 t = hi > lo ? llclamp(((F32)slider->getValue().asReal() - lo) / (hi - lo), 0.f, 1.f) : 0.f;
            const S32 kx = m.zoomTrack.mLeft + (S32)(t * (F32)m.zoomTrack.getWidth());
            dx_rect_2d(LLRect(m.zoomTrack.mLeft, mid + 2, kx, mid - 2), withAlpha(m.colA, 0.8f), true);
            fillCircle((F32)kx, (F32)mid, 5.f, kText, 12);
        }
        const std::string scale = llformat("%d px", (S32)map->getScale());
        addText(m.text, scale, sm, frame.mRight, mid, kDim, DXFont::RIGHT, DXFont::VCENTER);
        m.addHit(m.hits, LLRect(m.zoomTrack.mLeft - 4, mid + 10, m.zoomTrack.mRight + 4, mid - 10), H_ZOOM);
    }

    // the side column
    LLLineEditor* xyz[3] = { m.find<LLLineEditor>("kv_x"), m.find<LLLineEditor>("kv_y"), m.find<LLLineEditor>("kv_z") };
    LLSearchEditor* search = m.find<LLSearchEditor>("location");
    LLComboBox* friends = m.find<LLComboBox>("friend combo");
    LLComboBox* landmarks = m.find<LLComboBox>("landmark combo");
    if (m.sideHidden)
    {
        for (LLView* c : { (LLView*)xyz[0], (LLView*)xyz[1], (LLView*)xyz[2], (LLView*)search, (LLView*)friends, (LLView*)landmarks })
        {
            if (c) { c->setVisible(false); }
        }
    }
    else
    {
        const S32 left = m.W - pad - SIDE;
        const S32 right = m.W - pad;
        S32 sy = y;
        const S32 select_h = 10 + m.lh + 8 + (m.lh + 4) * 4 + 8 + (m.lh + 14) + 8 + 46 + 8 + 46 + 10;
        const S32 gap = 8;
        S32 find_h = (sy - (foot + 8)) - select_h - gap;
        find_h = std::clamp(find_h, 150, 520);
        m.drawFind(LLRect(left, sy, right, sy - find_h));
        sy -= find_h + gap;
        m.drawSelection(LLRect(left, sy, right, sy - select_h));
        sy -= select_h + gap;
        // the coordinate boxes are placed in drawSelection; the others are placed in drawFind
        (void)xyz;
        (void)search;
        (void)friends;
        (void)landmarks;
    }

    // the state line
    {
        const S32 h = foot;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, kvpalette::veil(0.10f));
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, kGood);
        addText(m.text, fitText(sm, kvtr("Drag to move, wheel to zoom, double-click to teleport"), m.W - pad * 2 - 20), sm, pad + 14, h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// the find card: regions by name, friends, landmarks
void KVWorldMapView::Impl::drawFind(const LLRect& cardRect)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    card(cardRect, kvtr("FIND"));
    const S32 left = cardRect.mLeft + 10, right = cardRect.mRight - 10;
    S32 y = cardRect.mTop - 8 - lh - 6;
    {
        const S32 h = lh + 12;
        const S32 gap = 2;
        const S32 w = (right - left - gap * (kTabCount - 1)) / kTabCount;
        for (S32 i = 0; i < kTabCount; ++i)
        {
            chip(hits, LLRect(left + i * (w + gap), y, left + i * (w + gap) + w, y - h), kvtr(kTabName[i]), tab == i, true, H_TAB, i);
        }
        y -= h + 8;
    }
    LLSearchEditor* search = find<LLSearchEditor>("location");
    LLComboBox* friends = find<LLComboBox>("friend combo");
    LLComboBox* landmarks = find<LLComboBox>("landmark combo");
    // only the one box of the chosen tab is shown
    if (search) { search->setVisible(tab == 0); }
    // a combo is on screen only while its list is open: the list is its child, and an idle one draws a stray line
    if (friends) { friends->setVisible(tab == 1 && listOpen(friends)); }
    if (landmarks) { landmarks->setVisible(tab == 2 && listOpen(landmarks)); }
    const S32 fh = lh + 14;
    if (tab == 0)
    {
        const S32 btn_w = sm->getWidth(kvtr("FIND")) + 18;
        const LLRect field(left, y, right - btn_w - 4, y - fh);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(field, kvpalette::veil(0.05f), true);
        dx_rect_2d(field, kvpalette::veil(0.16f), false);
        place(search, LLRect(field.mLeft + 1, field.mTop - 1, field.mRight - 1, field.mBottom + 1));
        chip(hits, LLRect(right - btn_w, y, right, y - fh), kvtr("FIND"), false, true, H_FIND);
        y -= fh + 6;
        // the results
        LLScrollListCtrl* results = find<LLScrollListCtrl>("search_results");
        const S32 rowh = lh + 10;
        const S32 avail = y - (cardRect.mBottom + 36);
        const S32 rows = std::max(1, avail / rowh);
        const S32 count = results ? results->getItemCount() : 0;
        const LLRect box(left, y, right, y - rows * rowh - 2);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(box, LLColor4(0.f, 0.f, 0.f, 0.25f), true);
        dx_rect_2d(box, kvpalette::veil(0.10f), false);
        resScrollMax = std::max(0, count - rows);
        resScroll = std::clamp(resScroll, 0, resScrollMax);
        const S32 sel = results ? results->getFirstSelectedIndex() : -1;
        if (count == 0)
        {
            addText(text, fitText(sm, kvtr("Type a region name and press Find"), box.getWidth() - 8), sm, (box.mLeft + box.mRight) / 2, (box.mTop + box.mBottom) / 2, kMute, DXFont::HCENTER, DXFont::VCENTER);
        }
        for (S32 i = 0; i < rows && resScroll + i < count; ++i)
        {
            const S32 idx = resScroll + i;
            LLScrollListItem* item = results->getItemByIndex(idx);
            if (!item) { continue; }
            const LLRect rr(box.mLeft + 1, box.mTop - 1 - i * rowh, box.mRight - 1, box.mTop - 1 - (i + 1) * rowh);
            const bool on = idx == sel;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (on) { dx_rect_2d(rr, withAlpha(colA, 0.16f), true); dx_rect_2d(LLRect(rr.mLeft, rr.mTop, rr.mLeft + 2, rr.mBottom), colA, true); }
            else if (over(rr)) { dx_rect_2d(rr, kvpalette::veil(0.05f), true); }
            std::string name;
            for (S32 c = 0; c < 3; ++c)
            {
                if (const LLScrollListCell* cell = item->getColumn(c))
                {
                    const std::string s = cell->getValue().asString();
                    if (!s.empty()) { name = s; }
                }
            }
            addText(text, fitText(sm, name, rr.getWidth() - 20), sm, rr.mLeft + 10, (rr.mTop + rr.mBottom) / 2, on ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
            addHit(hits, rr, H_RESULT, idx);
        }
        // the Clear button of the classic window: reset the map and its tracking lines
        chip(hits, LLRect(left, cardRect.mBottom + 8 + (lh + 12), right, cardRect.mBottom + 8), kvtr("CLEAR TRACKING AND RESET MAP"), false, true, H_CLEAR);
    }
    else
    {
        LLComboBox* combo = tab == 1 ? friends : landmarks;
        const LLRect field(left, y, right, y - fh);
        select(field, combo ? combo->getSimple() : std::string(), combo != nullptr, H_COMBO, tab);
        // the list is the combo's own, dropped from a one pixel high widget along the bottom of the box, as wide as the box
        if (combo) { place(combo, LLRect(field.mLeft, field.mBottom + 1, field.mRight, field.mBottom)); }
        y -= fh + 8;
        addText(text, fitText(sm, tab == 1 ? kvtr("Pick an online friend to find them.") : kvtr("Pick a landmark to show it."), right - left), sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
    }
}

// the selection card: where the map points, how far, the coordinates and the buttons
void KVWorldMapView::Impl::drawSelection(const LLRect& cardRect)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    card(cardRect, kvtr("SELECTION"));
    const S32 left = cardRect.mLeft + 10, right = cardRect.mRight - 10;
    LLFloaterWorldMap* fl = floater();
    const LLTracker::ETrackingStatus status = LLTracker::getTrackingStatus();
    const bool tracking = status != LLTracker::TRACKING_NOTHING;
    const bool pending = LLWorldMap::getInstance()->isTracking();
    LLVector3d pos = tracking ? LLTracker::getTrackedPositionGlobal() : LLWorldMap::getInstance()->getTrackedPositionGlobal();
    std::string region = kvtr("Nothing chosen"), position = "-", distance = "-", people = "-", rating;
    bool adult = false, moderate = false;
    bool chosen = false;
    if ((tracking || pending) && !pos.isExactlyZero())
    {
        if (LLSimInfo* info = LLWorldMap::getInstance()->simInfoFromPosGlobal(pos))
        {
            region = info->getName();
            chosen = true;
            people = llformat("%d", info->getAgentCount());
            rating = info->getAccessString();
            adult = info->isAdult();
            moderate = !info->isAdult() && !info->isPG() && !info->isDown();
        }
        position = llformat("%d, %d, %d", (S32)fmod(pos.mdV[VX], 256.0), (S32)fmod(pos.mdV[VY], 256.0), (S32)pos.mdV[VZ]);
        const F64 d = (pos - gAgent.getPositionGlobal()).length();
        distance = d >= 1000.0 ? llformat("%.1f km", d / 1000.0) : llformat("%d m", (S32)d);
    }
    if (!rating.empty())
    {
        const LLColor4 rc = adult ? kBad : (moderate ? kWarn : kGood);
        const S32 rw = sm->getWidth(rating) + 16;
        const LLRect rr(cardRect.mRight - 10 - rw, cardRect.mTop - 6, cardRect.mRight - 10, cardRect.mTop - 6 - (lh + 6));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rr, withAlpha(rc, 0.12f), true);
        dx_rect_2d(rr, withAlpha(rc, 0.55f), false);
        addText(text, rating, sm, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, rc, DXFont::HCENTER, DXFont::VCENTER);
    }
    S32 y = cardRect.mTop - 10 - lh - 8;
    struct Row { std::string k; std::string v; };
    const Row rows[4] = { { kvtr("Region"), region }, { kvtr("Position"), position }, { kvtr("Distance"), distance }, { kvtr("People"), people } };
    for (const Row& row : rows)
    {
        addText(text, row.k, sm, left, y, kMute, DXFont::LEFT, DXFont::TOP);
        addText(text, fitText(sm, row.v, right - left - 80), sm, right, y, kText, DXFont::RIGHT, DXFont::TOP);
        y -= lh + 4;
    }
    y -= 4;

    // the coordinates the teleport goes to: real boxes that set the classic spinners
    {
        const S32 fh = lh + 14;
        const S32 gap = 6;
        const S32 w = (right - left - gap * 2) / 3;
        const char* const labels[3] = { "X", "Y", "Z" };
        const char* const spinners[3] = { "teleport_coordinate_x", "teleport_coordinate_y", "teleport_coordinate_z" };
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect field(left + i * (w + gap), y, left + i * (w + gap) + w, y - fh);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(field, kvpalette::veil(0.05f), true);
            dx_rect_2d(field, kvpalette::veil(0.16f), false);
            addText(text, labels[i], sm, field.mLeft + 6, (field.mTop + field.mBottom) / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
            const char* names[3] = { "kv_x", "kv_y", "kv_z" };
            LLLineEditor* box = find<LLLineEditor>(names[i]);
            if (box)
            {
                box->setVisible(true);
                place(box, LLRect(field.mLeft + 16, field.mTop - 1, field.mRight - 1, field.mBottom + 1));
                if (!box->hasFocus())
                {
                    if (LLUICtrl* spin = find<LLUICtrl>(spinners[i])) { box->setText(llformat("%d", spin->getValue().asInteger())); }
                }
            }
        }
        y -= fh + 8;
    }

    // Teleport and Copy SLurl, then Show Selection
    {
        const S32 bh = 46;
        const S32 half = (right - left - 6) / 2;
        LLButton* teleport = find<LLButton>("Teleport");
        LLButton* copy = find<LLButton>("copy_slurl");
        LLButton* show = find<LLButton>("Show Destination");
        button(LLRect(left, y, left + half, y - bh), kvtr("TELEPORT"), chosen ? kvtrf("to [REGION]", { { "[REGION]", region } }) : kvtr("choose a place"), teleport && teleport->getEnabled(), H_TELEPORT);
        button(LLRect(left + half + 6, y, right, y - bh), kvtr("COPY SLURL"), kvtr("to the clipboard"), copy && copy->getEnabled(), H_SLURL);
        y -= bh + 8;
        button(LLRect(left, y, right, y - bh), kvtr("SHOW SELECTION"), kvtr("centre the map on it"), show && show->getEnabled(), H_SHOWSEL);
    }
    (void)fl;
}

// +--------------------------------------------------------------------------+
// | OVERLAY: the tools over the map                                          |
// +--------------------------------------------------------------------------+

void KVWorldMapView::drawOverlay()
{
    Impl& m = *mImpl;
    LLFloaterWorldMap* fl = m.floater();
    LLWorldMapView* map = m.mapView();
    if (!fl || !map || m.mapRect.getWidth() < 60) { return; }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    m.ovHits.clear();
    TextList text;
    const LLRect frame = m.mapRect;

    // zoom and 3D, top right of the map
    {
        const S32 s = m.lh + 12;
        S32 y = frame.mTop - 8;
        const S32 x = frame.mRight - 8 - s;
        m.chip(m.ovHits, LLRect(x, y, x + s, y - s), "+", false, true, H_ZIN, 0, nullptr, &text);
        y -= s + 3;
        m.chip(m.ovHits, LLRect(x, y, x + s, y - s), "-", false, true, H_ZOUT, 0, nullptr, &text);
        y -= s + 3;
        m.chip(m.ovHits, LLRect(x, y, x + s, y - s), "3D", gSavedSettings.getF32("KVMapLift") > 0.05f, true, H_LIFT, 0, nullptr, &text);
    }
    // the effects drawer, top left of the map
    if (m.fxOpen)
    {
        const S32 rh = m.lh + 10;
        const S32 w = 230;
        const LLRect card(frame.mLeft + 8, frame.mTop - 8, frame.mLeft + 8 + w, frame.mTop - 8 - (kFxCount * rh + 14 + m.lh + 8));
        const kvtheme::Themed glass(0.039f, 0.067f, 0.110f, 0.95f);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(card, 6, withAlpha(mix(glass, m.colA, 0.10f), 0.95f), withAlpha(mix(glass, m.colA, 0.04f), 0.95f));
        outlineChamfer(card, 6, withAlpha(m.colA, 0.4f));
        addText(text, kvtr("MAP EFFECTS"), bold, card.mLeft + 10, card.mTop - 8, m.colA, DXFont::LEFT, DXFont::TOP);
        S32 y = card.mTop - 10 - m.lh - 8;
        for (S32 i = 0; i < kFxCount; ++i)
        {
            const LLRect row(card.mLeft + 8, y, card.mRight - 8, y - rh);
            m.switchRow(row, kvtr(kFx[i].label), gSavedSettings.getBOOL(kFx[i].setting), H_FXROW, i, m.ovHits, &text);
            y -= rh;
        }
        // the card swallows clicks that would otherwise move the map
        Impl::Hit bg;
        bg.rect = card;
        bg.kind = 0;
        m.ovHits.push_back(bg);
    }

    // what is under the pointer, bottom left of the map
    {
        S32 mx = 0, my = 0;
        LLUI::getInstance()->getMousePositionLocal(fl, &mx, &my);
        std::string region = "-", rating = "-";
        S32 px = 0, py = 0;
        bool known = false;
        if (frame.pointInRect(mx, my))
        {
            LLRect map_local;
            LLView* mv = fl->findChild<LLView>("objects_mapview");
            if (mv)
            {
                const LLVector3d g = map->viewPosToGlobal(mx - mv->getRect().mLeft, my - mv->getRect().mBottom);
                if (LLSimInfo* info = LLWorldMap::getInstance()->simInfoFromPosGlobal(g))
                {
                    region = info->getName();
                    rating = info->getAccessString();
                    px = (S32)fmod(g.mdV[VX], 256.0);
                    py = (S32)fmod(g.mdV[VY], 256.0);
                    known = true;
                }
            }
        }
        S32 x = frame.mLeft + 8;
        const S32 y = frame.mBottom + 8;
        auto tag = [&](const std::string& label, const std::string& value)
        {
            const std::string t = label + " " + value;
            const S32 w = sm->getWidth(t) + 14;
            const LLRect r(x, y + m.lh + 6, x + w, y);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(r, kvtheme::themed(LLColor4(0.02f, 0.03f, 0.06f, 0.82f)), true);
            dx_rect_2d(r, kvpalette::veil(0.14f), false);
            addText(text, label, sm, r.mLeft + 7, (r.mTop + r.mBottom) / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
            addText(text, value, sm, r.mLeft + 7 + sm->getWidth(label) + 5, (r.mTop + r.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER);
            x += w + 4;
        };
        if (known)
        {
            tag(kvtr("REGION"), region);
            tag("X", llformat("%d", px));
            tag("Y", llformat("%d", py));
            tag(kvtr("RATING"), rating);
        }
    }

    // the scale bar, bottom right of the map
    {
        const F32 m_per_px = 256.f / std::max(1.f, map->getScale());
        const F32 target = 80.f * m_per_px;
        static const F32 steps[] = { 10.f, 50.f, 100.f, 250.f, 500.f, 1000.f, 2500.f, 5000.f, 10000.f, 25000.f, 50000.f, 100000.f };
        F32 s = steps[0];
        for (F32 v : steps) { if (v <= target) { s = v; } }
        const S32 w = (S32)(s / m_per_px);
        const S32 x1 = frame.mRight - 10, y = frame.mBottom + 12;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(x1 - w, y, x1, y, onDark(kvpalette::T_TEXT));
        dx_line_2d(x1 - w, y, x1 - w, y + 4, onDark(kvpalette::T_TEXT));
        dx_line_2d(x1, y, x1, y + 4, onDark(kvpalette::T_TEXT));
        addText(text, s >= 1000.f ? llformat("%g km", s / 1000.f) : llformat("%d m", (S32)s), sm, x1, y + 6, onDark(kvpalette::T_TEXT), DXFont::RIGHT, DXFont::BOTTOM);
    }

    flushText(text);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVWorldMapView::Impl::press(const Hit& h)
{
    LLWorldMapView* map = mapView();
    LLSliderCtrl* slider = find<LLSliderCtrl>("zoom slider");
    switch (h.kind)
    {
    case H_DISP:
        kvui::nextWindowTheme(&v);
        break;
    case H_SHOW:
    {
        const char* s = kShow[std::clamp(h.a, 0, kShowCount - 1)].setting;
        gSavedSettings.setBOOL(s, !gSavedSettings.getBOOL(s));
        break;
    }
    case H_FXBTN: fxOpen = !fxOpen; break;
    case H_MYLOC: pressButton("Show My Location"); break;
    case H_HOME: pressButton("Go Home"); break;
    case H_COLLAPSE: sideHidden = !sideHidden; break;
    case H_TAB: tab = h.a; break;
    case H_RESULT:
        if (LLScrollListCtrl* results = find<LLScrollListCtrl>("search_results"))
        {
            results->selectNthItem(h.a);
            results->onCommit();
        }
        break;
    case H_FIND: pressButton("DoSearch"); break;
    case H_CLEAR: pressButton("Clear"); break;
    case H_COMBO:
        if (LLComboBox* c = find<LLComboBox>(h.a == 1 ? "friend combo" : "landmark combo"))
        {
            c->setVisible(true);
            c->onButtonMouseDown();
        }
        break;
    case H_TELEPORT: pressButton("Teleport"); break;
    case H_SLURL: pressButton("copy_slurl"); break;
    case H_SHOWSEL: pressButton("Show Destination"); break;
    case H_EVENT:
    {
        static const char* const kEvKey[3] = { "MapShowEvents", "ShowMatureEvents", "ShowAdultEvents" };
        const char* s = kEvKey[std::clamp(h.a, 0, 2)];
        gSavedSettings.setBOOL(s, !gSavedSettings.getBOOL(s));
        break;
    }
    case H_ZIN:
        if (slider) { slider->setValue(LLSD((F64)std::min(slider->getMaxValue(), (F32)slider->getValue().asReal() + 0.5f))); }
        break;
    case H_ZOUT:
        if (slider) { slider->setValue(LLSD((F64)std::max(slider->getMinValue(), (F32)slider->getValue().asReal() - 0.5f))); }
        break;
    case H_LIFT:
        gSavedSettings.setF32("KVMapLift", gSavedSettings.getF32("KVMapLift") > 0.05f ? 0.f : 0.7f);
        break;
    case H_FXROW:
    {
        const char* s = kFx[std::clamp(h.a, 0, kFxCount - 1)].setting;
        gSavedSettings.setBOOL(s, !gSavedSettings.getBOOL(s));
        break;
    }
    case H_ZOOM:
        dragZoom = true;
        gFocusMgr.setMouseCapture(&v);
        break;
    default: break;
    }
    (void)map;
}

bool KVWorldMapView::overlayMouseDown(S32 x, S32 y)
{
    Impl& m = *mImpl;
    for (auto it = m.ovHits.begin(); it != m.ovHits.end(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        if (it->kind != 0) { m.press(*it); }
        return true;
    }
    return false;
}

void KVWorldMapView::overlayHover(S32 x, S32 y)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
}

bool KVWorldMapView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Impl::Hit h = *it;
        m.press(h);
        if (h.kind == H_ZOOM) { handleHover(x, y, mask); }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVWorldMapView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mImpl->dragZoom)
    {
        mImpl->dragZoom = false;
        gFocusMgr.setMouseCapture(nullptr);
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVWorldMapView::handleHover(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    m.inside = true;
    if (m.dragZoom)
    {
        if (LLSliderCtrl* slider = m.find<LLSliderCtrl>("zoom slider"))
        {
            const F32 t = llclamp((F32)(x - m.zoomTrack.mLeft) / (F32)std::max(1, m.zoomTrack.getWidth()), 0.f, 1.f);
            slider->setValue(LLSD((F64)(slider->getMinValue() + t * (slider->getMaxValue() - slider->getMinValue()))));
        }
    }
    return true;
}

bool KVWorldMapView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    Impl& m = *mImpl;
    // the results list scrolls under the wheel; over the map the floater zooms
    for (const Impl::Hit& h : m.hits)
    {
        if (h.kind == H_RESULT && h.rect.pointInRect(x, y))
        {
            m.resScroll = std::clamp(m.resScroll + clicks, 0, m.resScrollMax);
            return true;
        }
    }
    return LLView::handleScrollWheel(x, y, clicks);
}

void KVWorldMapView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
