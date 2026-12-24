/**
 * @file kvcamera.cpp
 * @brief S24 Camera Controls: the orbit dial, track pad, zoom and quick views, with the presets, lens, guides and recorder one arrow away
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

#include "kvcamera.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llfloatercamera.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "llpresetsmanager.h"
#include "lltimer.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Camera Controls                                                      |
// |                                                                          |
// | Small by default: an orbit dial, a track pad, a zoom rail and the five   |
// | quick views. The arrow opens a strip of four tabs (lens, presets, guides |
// | and the recorder). The camera itself is driven the way the old joysticks |
// | drove it: the same orbit, pan and zoom keys, held for as long as the     |
// | mouse is down, ramping up from a gentle nudge.                           |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVCameraView> r("kv_camera_view");

namespace
{
    using namespace kvui;

    const F32 NUDGE_TIME = 0.25f;        // in seconds
    const F32 ORBIT_NUDGE_RATE = 0.05f;  // fraction of normal speed

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    enum Tab { T_LENS = 0, T_PRESETS, T_GUIDES, T_REC, T_COUNT };
    const char* const kTabName[T_COUNT] = { KVTR_NOOP("Lens"), KVTR_NOOP("Presets"), KVTR_NOOP("Guides"), KVTR_NOOP("Recorder") };
    const U32 kTabColors[T_COUNT] = { 0x5AD1FF, 0xFF6AC8, 0xFFB454, 0x3DDC97 };

    enum HitKind { H_DIAL, H_PAD, H_ZIN, H_ZOUT, H_RAIL, H_VIEW, H_MORE, H_TAB, H_THEME, H_SLIDER, H_ACT };

    enum Act
    {
        A_PRESET = 1, A_SAVEPRESET, A_MANAGEPRESETS, A_RESET, A_PRECISE, A_GUIDE_ON, A_GUIDE_TYPE, A_FOV_SET,
        A_REC, A_STOP, A_PLAY, A_PAUSE, A_CLEAR, A_LOOP, A_SMOOTH, A_SPEED
    };

    enum Slider { SL_FOV = 0, SL_OPACITY, SL_SCALE, SL_COUNT };

    enum Drag { D_NONE, D_DIAL, D_PAD, D_ZIN, D_ZOUT, D_RAIL, D_SLIDER };

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    // the speeds the recorder plays at, as the old combo offered
    const F32 kSpeeds[5] = { 0.25f, 0.5f, 1.0f, 1.5f, 2.0f };
    const char* const kSpeedName[5] = { "0.25x", "0.5x", "1x", "1.5x", "2x" };

    std::string clock(F32 seconds)
    {
        const S32 minutes = (S32)(seconds / 60.0f);
        const S32 secs = (S32)seconds % 60;
        return llformat("%d:%02d", minutes, secs);
    }

    F32 wrap180(F32 deg)
    {
        while (deg > 180.f) { deg -= 360.f; }
        while (deg < -180.f) { deg += 360.f; }
        return deg;
    }
}

struct KVCameraView::Hit
{
    LLRect rect;
    S32 kind = 0;
    S32 a = 0;
    std::string text;
};

struct KVCameraView::Impl
{
    explicit Impl(KVCameraView& view) : v(view) {}

    KVCameraView& v;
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

    S32 tab = T_LENS;
    bool expanded = false;
    S32 drag = D_NONE;
    S32 dragSlider = 0;
    F64 dragStart = 0.0;
    LLRect sliderRect[SL_COUNT];
    LLRect dialRect, padRect, railRect;

    std::vector<std::string> presetNames;
    std::string toastText;
    F64 toastUntil = 0.0;

    // ---- sizes, from the line height ----
    S32 pad() const { return 8; }
    S32 dialSize() const { return lh * 6 + 4; }
    S32 zoomWidth() const { return 22; }
    S32 gap() const { return 6; }
    S32 width() const { return 2 * pad() + 2 * dialSize() + zoomWidth() + 2 * gap(); }
    S32 dockHeight() const { return lh + 10; }
    S32 tabHeight() const { return 26; }
    S32 footHeight() const { return lh + 8; }
    S32 rigBottomOffset() const { return pad() + dialSize(); }
    S32 compactHeight() const { return pad() + dialSize() + 6 + dockHeight() + pad(); }

    // ---- state of the camera ----
    LLFloaterCamera* floater() { return dynamic_cast<LLFloaterCamera*>(v.getParentByType<LLFloater>()); }
    S32 selectedView();
    void readings(F32& az, F32& el, F32& dist, F32& fov);

    // ---- helpers ----
    bool over(const LLRect& r) const { return inside && r.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - pressAt < (pressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& s = std::string());
    LLColor4 tabColor() const { return fromRgb(kTabColors[tab]); }
    LLColor4 heading() const { return mix(tabColor(), kvpalette::veil(1.f), 0.45f); }
    void card(const LLRect& r, const LLColor4& tint);
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled, const LLColor4& tint);
    void button(const LLRect& r, const std::string& label, bool enabled, S32 a, const std::string& s = std::string());
    void glyphButton(const LLRect& r, S32 glyph, bool enabled, bool on, const LLColor4& tint, S32 a);
    void strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color);
    void viewIcon(S32 which, F32 cx, F32 cy, const LLColor4& color);
    void tabIcon(S32 which, F32 cx, F32 cy, const LLColor4& color, bool glow);
    void toast(const std::string& s) { toastText = s; toastUntil = LLTimer::getElapsedSeconds() + 2.0; }
    void slider(bool paint, S32 x, S32 y, S32 w, S32 id, const std::string& label, const std::string& value, F32 f, const LLColor4& tint, S32& used);
    S32 chipRow(bool paint, S32 x, S32 y, S32 w, const std::vector<std::string>& labels, S32 selected, S32 act, const LLColor4& tint);

    // ---- the pieces ----
    void drawRig(S32 top);
    void drawDock(S32 top);
    void drawTabs(S32 top);
    S32 bodyFor(bool paint, S32 x, S32 y, S32 w);
    S32 bodyLens(bool paint, S32 x, S32 y, S32 w);
    S32 bodyPresets(bool paint, S32 x, S32 y, S32 w);
    S32 bodyGuides(bool paint, S32 x, S32 y, S32 w);
    S32 bodyRec(bool paint, S32 x, S32 y, S32 w);
    S32 contentHeight();
    void drawFoot(S32 top);

    // ---- input ----
    void applyHeld();
    void dragSliderTo(S32 x);
    void press(const Hit& h, S32 x, S32 y);
    void act(const Hit& h);
    void endDrag();
};

KVCameraView::KVCameraView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
    mImpl->expanded = gSavedSettings.getBOOL("KVCameraExpanded");
    mImpl->tab = std::clamp(gSavedSettings.getS32("KVCameraTab"), 0, (S32)T_COUNT - 1);
}

KVCameraView::~KVCameraView()
{
    delete mImpl;
}

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

// which quick view is the current one, the way the old buttons decided it: -1 when none
S32 KVCameraView::Impl::selectedView()
{
    if (gAgentCamera.getCameraMode() == CAMERA_MODE_MOUSELOOK) { return 4; }
    LLFloaterCamera* fl = floater();
    if (fl && fl->mCurrMode == CAMERA_CTRL_MODE_FREE_CAMERA) { return 3; }
    if (LLFloaterCamera::sFreeCamera) { return -1; }
    const ECameraPreset preset = (ECameraPreset)gSavedSettings.getU32("CameraPresetType");
    if (preset == CAMERA_PRESET_FRONT_VIEW) { return 0; }
    if (preset == CAMERA_PRESET_GROUP_VIEW) { return 1; }
    if (preset == CAMERA_PRESET_REAR_VIEW) { return 2; }
    return -1;
}

// where the camera is looking from: heading round the avatar (0 is straight behind it), the angle up or down, the distance and the view angle
void KVCameraView::Impl::readings(F32& az, F32& el, F32& dist, F32& fov)
{
    LLViewerCamera* cam = LLViewerCamera::getInstance();
    const LLVector3 at = cam->getAtAxis();
    const LLVector3 body = gAgent.getAtAxis();
    const F32 cam_yaw = std::atan2(at.mV[VY], at.mV[VX]) * RAD_TO_DEG;
    const F32 body_yaw = std::atan2(body.mV[VY], body.mV[VX]) * RAD_TO_DEG;
    az = wrap180(cam_yaw - body_yaw);
    el = std::asin(std::clamp(at.mV[VZ], -1.f, 1.f)) * RAD_TO_DEG;
    const LLVector3 focus = gAgent.getPosAgentFromGlobal(gAgentCamera.calcFocusPositionTargetGlobal());
    dist = (cam->getOrigin() - focus).length();
    fov = cam->getView() * RAD_TO_DEG;
}

S32 KVCameraView::desiredWidth()
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    mImpl->lh = std::max(sm->getLineHeight(), 10);
    return mImpl->width();
}

S32 KVCameraView::desiredHeight()
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    mImpl->lh = std::max(sm->getLineHeight(), 10);
    return mImpl->contentHeight();
}

S32 KVCameraView::Impl::contentHeight()
{
    S32 h = compactHeight();
    if (expanded)
    {
        // the dock row, then the tabs, the open tab's card and the footer
        h += 6 + tabHeight() + 6 + bodyFor(false, 0, 0, width() - 2 * pad()) + 6 + footHeight();
    }
    return h;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVCameraView::Impl::addHit(const LLRect& r, S32 kind, S32 a, const std::string& s)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.text = s;
    hits.push_back(h);
}

void KVCameraView::Impl::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.035f));
    outlineChamfer(r, 6, withAlpha(tint, 0.26f));
    dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, kvpalette::veil(0.07f));
}

void KVCameraView::Impl::chip(const LLRect& r, const std::string& label, bool on, bool enabled, const LLColor4& tint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, tint, enabled, hover, down, on, false))
    {
        dx_rect_2d(r, down ? withAlpha(tint, 0.8f) : (on ? withAlpha(tint, 0.34f) : (hover ? withAlpha(tint, 0.22f) : kvpalette::veil(0.05f))), true);
        dx_rect_2d(r, down ? withAlpha(tint, 1.f) : (on || hover ? withAlpha(tint, 0.9f) : kvpalette::veil(0.16f)), false);
    }
    addText(text, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
}

void KVCameraView::Impl::button(const LLRect& r, const std::string& label, bool enabled, S32 a, const std::string& s)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, colA, enabled, hov, down, false, false))
    {
        dx_rect_2d(r, down ? withAlpha(colA, 0.8f) : (hov ? withAlpha(colA, 0.28f) : kvpalette::veil(0.07f)), true);
        dx_rect_2d(r, down ? withAlpha(colA, 1.f) : (hov ? withAlpha(colA, 0.9f) : kvpalette::veil(0.2f)), false);
    }
    addText(text, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, DXFont::HCENTER, DXFont::VCENTER);
    if (enabled) { addHit(r, H_ACT, a, s); }
}

void KVCameraView::Impl::strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    for (int i = 0; i <= 40; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / 40.f;
        pts.push_back(LLVector2(cx + std::cos(a) * radius, cy + std::sin(a) * radius));
    }
    ribbon(pts, half, color);
}

// the five quick views: front, side, rear, the object view and the mouselook eye
void KVCameraView::Impl::viewIcon(S32 which, F32 cx, F32 cy, const LLColor4& color)
{
    auto stroke = [&](const std::vector<LLVector2>& pts, F32 half) { ribbon(pts, half, color); };
    auto arc = [&](F32 ox, F32 oy, F32 rx, F32 ry, F32 a0, F32 a1)
    {
        std::vector<LLVector2> pts;
        for (int i = 0; i <= 12; ++i)
        {
            const F32 a = a0 + (a1 - a0) * (F32)i / 12.f;
            pts.push_back(LLVector2(ox + std::cos(a) * rx, oy + std::sin(a) * ry));
        }
        stroke(pts, 0.8f);
    };
    switch (which)
    {
    case 0:    // front: the face and the shoulders
        strokeCircle(cx, cy + 3.f, 3.2f, 0.8f, color);
        arc(cx, cy - 7.f, 6.f, 6.f, 0.f, 3.14159f);
        break;
    case 1:    // side: the profile
        strokeCircle(cx + 1.f, cy + 3.f, 3.2f, 0.8f, color);
        arc(cx - 1.f, cy - 7.f, 4.f, 6.f, 0.4f, 3.14159f);
        stroke({ LLVector2(cx + 4.4f, cy + 3.f), LLVector2(cx + 6.f, cy + 2.f) }, 0.8f);
        break;
    case 2:    // rear: the same, from behind (the head is a ring with a parting)
        strokeCircle(cx, cy + 3.f, 3.2f, 0.8f, color);
        stroke({ LLVector2(cx, cy + 6.f), LLVector2(cx, cy + 1.f) }, 0.6f);
        arc(cx, cy - 7.f, 6.f, 6.f, 0.f, 3.14159f);
        break;
    case 3:    // the object view: a cube
        stroke({ LLVector2(cx, cy + 7.f), LLVector2(cx + 6.f, cy + 3.5f), LLVector2(cx + 6.f, cy - 3.5f), LLVector2(cx, cy - 7.f), LLVector2(cx - 6.f, cy - 3.5f), LLVector2(cx - 6.f, cy + 3.5f), LLVector2(cx, cy + 7.f) }, 0.8f);
        stroke({ LLVector2(cx - 6.f, cy + 3.5f), LLVector2(cx, cy), LLVector2(cx + 6.f, cy + 3.5f) }, 0.8f);
        stroke({ LLVector2(cx, cy), LLVector2(cx, cy - 7.f) }, 0.8f);
        break;
    default:   // mouselook: an eye
        arc(cx, cy + 2.f, 7.f, 4.f, 0.f, 3.14159f);
        arc(cx, cy - 2.f, 7.f, 4.f, 3.14159f, 6.2832f);
        strokeCircle(cx, cy, 2.f, 0.8f, color);
        break;
    }
}

// the tab icons, with the soft halo the other windows' tab icons have
void KVCameraView::Impl::tabIcon(S32 which, F32 cx, F32 cy, const LLColor4& color, bool glow)
{
    auto stroke = [&](const std::vector<LLVector2>& pts, F32 half)
    {
        ribbon(pts, half * (glow ? 2.8f : 2.0f), withAlpha(color, glow ? 0.20f : 0.24f));
        ribbon(pts, half * 1.15f, color);
    };
    switch (which)
    {
    case T_LENS:
        strokeCircle(cx, cy, 8.f, 0.9f, color);
        strokeCircle(cx, cy, 3.5f, 0.9f, color);
        stroke({ LLVector2(cx - 8.f, cy), LLVector2(cx - 3.5f, cy) }, 0.9f);
        break;
    case T_PRESETS:
        stroke({ LLVector2(cx - 5.f, cy + 8.f), LLVector2(cx + 5.f, cy + 8.f), LLVector2(cx + 5.f, cy - 8.f), LLVector2(cx, cy - 4.f), LLVector2(cx - 5.f, cy - 8.f), LLVector2(cx - 5.f, cy + 8.f) }, 0.9f);
        break;
    case T_GUIDES:
        stroke({ LLVector2(cx - 8.f, cy + 7.f), LLVector2(cx + 8.f, cy + 7.f), LLVector2(cx + 8.f, cy - 7.f), LLVector2(cx - 8.f, cy - 7.f), LLVector2(cx - 8.f, cy + 7.f) }, 0.9f);
        stroke({ LLVector2(cx - 2.7f, cy + 7.f), LLVector2(cx - 2.7f, cy - 7.f) }, 0.8f);
        stroke({ LLVector2(cx + 2.7f, cy + 7.f), LLVector2(cx + 2.7f, cy - 7.f) }, 0.8f);
        stroke({ LLVector2(cx - 8.f, cy + 2.3f), LLVector2(cx + 8.f, cy + 2.3f) }, 0.8f);
        stroke({ LLVector2(cx - 8.f, cy - 2.3f), LLVector2(cx + 8.f, cy - 2.3f) }, 0.8f);
        break;
    default:
        strokeCircle(cx, cy, 8.f, 0.9f, color);
        fillCircle(cx, cy, 3.2f, color, 16);
        break;
    }
}

// a button that carries a drawn symbol: 0 record, 1 stop, 2 play, 3 pause, 4 clear
void KVCameraView::Impl::glyphButton(const LLRect& r, S32 glyph, bool enabled, bool on, const LLColor4& tint, S32 a)
{
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, tint, true, hov, down, on, false))
    {
        dx_rect_2d(r, down ? withAlpha(tint, 0.8f) : (on ? withAlpha(tint, 0.34f) : (hov ? withAlpha(tint, 0.22f) : kvpalette::veil(0.06f))), true);
        dx_rect_2d(r, down || on || hov ? withAlpha(tint, 0.9f) : kvpalette::veil(0.2f), false);
    }
    const F32 cx = (F32)(r.mLeft + r.mRight) / 2.f;
    const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
    const LLColor4 col = !enabled ? kMute : (glyph == 0 ? kBad : kText);
    switch (glyph)
    {
    case 0: fillCircle(cx, cy, 4.f, col, 16); break;
    case 1: dx_rect_2d(LLRect((S32)cx - 3, (S32)cy + 3, (S32)cx + 4, (S32)cy - 4), col, true); break;
    case 2:
    {
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(col.mV);
        gDX.vertex2f(cx - 3.f, cy - 4.5f);
        gDX.vertex2f(cx - 3.f, cy + 4.5f);
        gDX.vertex2f(cx + 4.5f, cy);
        gDX.end();
        break;
    }
    case 3:
        dx_rect_2d(LLRect((S32)cx - 4, (S32)cy + 4, (S32)cx - 1, (S32)cy - 4), col, true);
        dx_rect_2d(LLRect((S32)cx + 2, (S32)cy + 4, (S32)cx + 5, (S32)cy - 4), col, true);
        break;
    default:
        ribbon({ LLVector2(cx - 4.f, cy + 3.f), LLVector2(cx + 4.f, cy + 3.f) }, 0.7f, col);
        ribbon({ LLVector2(cx - 3.f, cy + 3.f), LLVector2(cx - 2.f, cy - 4.f), LLVector2(cx + 2.f, cy - 4.f), LLVector2(cx + 3.f, cy + 3.f) }, 0.7f, col);
        break;
    }
    if (enabled) { addHit(r, H_ACT, a); }
}

// a label and its value over a track: drag it to set the value
void KVCameraView::Impl::slider(bool paint, S32 x, S32 y, S32 w, S32 id, const std::string& label, const std::string& value, F32 f, const LLColor4& tint, S32& used)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    if (paint)
    {
        addText(text, label, sm, x + 2, y - used, kDim);
        addText(text, value, sm, x + w - 2, y - used, tint, DXFont::RIGHT);
    }
    used += lh + 4;
    const LLRect track(x + 2, y - used - 6, x + w - 2, y - used - 12);
    if (paint)
    {
        sliderRect[id] = LLRect(x, y - used + 2, x + w, y - used - 18);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(track, kvpalette::veil(0.10f), true);
        const S32 kx = track.mLeft + (S32)(std::clamp(f, 0.f, 1.f) * (F32)track.getWidth());
        dx_rect_2d(LLRect(track.mLeft, track.mTop, kx, track.mBottom), withAlpha(tint, 0.65f), true);
        const bool hot = over(sliderRect[id]) || (drag == D_SLIDER && dragSlider == id);
        const S32 ky = (track.mTop + track.mBottom) / 2, kr = hot ? 6 : 5;
        kvui::sliderKnob(LLRect(kx - kr, ky + kr, kx + kr, ky - kr), tint, true, hot);
        addHit(sliderRect[id], H_SLIDER, id);
    }
    used += 20;
}

// chips laid out in rows that wrap; returns the height used
S32 KVCameraView::Impl::chipRow(bool paint, S32 x, S32 y, S32 w, const std::vector<std::string>& labels, S32 selected, S32 act_code, const LLColor4& tint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    S32 cx = x;
    S32 rows = 1;
    const S32 ch = lh + 8;
    for (size_t i = 0; i < labels.size(); ++i)
    {
        const S32 cw = sm->getWidth(labels[i]) + 16;
        if (cx + cw > x + w && cx > x) { cx = x; ++rows; }
        if (paint)
        {
            const LLRect r(cx, y - (rows - 1) * (ch + 4), cx + cw, y - (rows - 1) * (ch + 4) - ch);
            chip(r, labels[i], (S32)i == selected, true, tint);
            addHit(r, H_ACT, act_code, std::to_string(i));
        }
        cx += cw + 4;
    }
    return rows * (ch + 4);
}

// +--------------------------------------------------------------------------+
// | THE RIG                                                                  |
// +--------------------------------------------------------------------------+

void KVCameraView::Impl::drawRig(S32 top)
{
    const S32 D = dialSize();
    const S32 zw = zoomWidth();
    const S32 gp = gap();
    const S32 x0 = (W - (2 * D + zw + 2 * gp)) / 2;
    dialRect = LLRect(x0, top, x0 + D, top - D);
    const LLRect zoomRect(dialRect.mRight + gp, top, dialRect.mRight + gp + zw, top - D);
    padRect = LLRect(zoomRect.mRight + gp, top, zoomRect.mRight + gp + D, top - D);
    DXFont* sm = DXFont::getFontSansSerifSmall();

    F32 az = 0.f, el = 0.f, dist = 0.f, fov = 0.f;
    readings(az, el, dist, fov);

    // ---- the orbit dial ----
    {
        const F32 cx = (F32)(dialRect.mLeft + dialRect.mRight) / 2.f;
        const F32 cy = (F32)(dialRect.mTop + dialRect.mBottom) / 2.f;
        const F32 R = (F32)D / 2.f - 1.f;
        const bool hot = drag == D_DIAL || over(dialRect);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillCircle(cx, cy, R, mix(kBg, colA, 0.07f), 40);
        strokeCircle(cx, cy, R, 0.7f, withAlpha(colA, hot ? 0.9f : 0.5f));
        strokeCircle(cx, cy, R * 0.62f, 0.5f, kvpalette::veil(0.12f));
        for (int i = 0; i < 36; ++i)
        {
            const F32 a = (F32)i * 3.14159f / 18.f;
            const bool major = (i % 9) == 0;
            const F32 r0 = R - (major ? 6.f : 3.f);
            dx_line_2d((S32)(cx + std::sin(a) * r0), (S32)(cy + std::cos(a) * r0), (S32)(cx + std::sin(a) * (R - 1.f)), (S32)(cy + std::cos(a) * (R - 1.f)),
                major ? withAlpha(colA, 0.9f) : kvpalette::veil(0.28f));
        }
        // the pointer: heading round the avatar, and how high the camera looks up or down along it
        const F32 a = az * 3.14159f / 180.f;
        const F32 rr = R * (0.30f + 0.5f * std::clamp((el + 80.f) / 160.f, 0.f, 1.f));
        ribbon({ LLVector2(cx, cy), LLVector2(cx + std::sin(a) * rr, cy + std::cos(a) * rr) }, 0.9f, withAlpha(colA, 0.9f));
        fillCircle(cx + std::sin(a) * rr, cy + std::cos(a) * rr, 3.5f, colA, 14);
        fillCircle(cx, cy, 2.f, kvpalette::veil(0.85f), 10);
        // the readings, in the dial itself
        addText(text, llformat("AZ %+d", (S32)std::round(az)), sm, (S32)cx, (S32)cy - lh / 2 - 6, kDim, DXFont::HCENTER, DXFont::VCENTER);
        addText(text, llformat("EL %+d", (S32)std::round(el)), sm, (S32)cx, (S32)cy - lh / 2 - 6 - lh, kDim, DXFont::HCENTER, DXFont::VCENTER);
        addHit(dialRect, H_DIAL);
    }

    // ---- the zoom rail ----
    {
        const S32 bh = zw - 2;
        const LLRect plus(zoomRect.mLeft, zoomRect.mTop, zoomRect.mRight, zoomRect.mTop - bh);
        const LLRect minus(zoomRect.mLeft, zoomRect.mBottom + bh, zoomRect.mRight, zoomRect.mBottom);
        railRect = LLRect(zoomRect.mLeft, plus.mBottom - 3, zoomRect.mRight, minus.mTop + 3);
        auto zbtn = [&](const LLRect& r, bool is_plus, S32 kind, S32 which)
        {
            const bool hov = over(r) || drag == which;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(r, hov ? withAlpha(colA, drag == which ? 0.7f : 0.25f) : kvpalette::veil(0.06f), true);
            dx_rect_2d(r, hov ? withAlpha(colA, 0.9f) : kvpalette::veil(0.2f), false);
            const S32 mx = (r.mLeft + r.mRight) / 2;
            const S32 my = (r.mTop + r.mBottom) / 2;
            dx_line_2d(mx - 4, my, mx + 4, my, kText);
            if (is_plus) { dx_line_2d(mx, my - 4, mx, my + 4, kText); }
            addHit(r, kind);
        };
        zbtn(plus, true, H_ZIN, D_ZIN);
        zbtn(minus, false, H_ZOUT, D_ZOUT);
        const S32 mid = (railRect.mLeft + railRect.mRight) / 2;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(mid - 2, railRect.mTop - 3, mid + 3, railRect.mBottom + 3), kvpalette::veil(0.10f), true);
        dx_rect_2d(LLRect(mid - 2, railRect.mTop - 3, mid + 3, railRect.mBottom + 3), kvpalette::veil(0.18f), false);
        const F32 f = std::clamp(gAgentCamera.getCameraZoomFraction(), 0.f, 1.f);
        const S32 ky = railRect.mBottom + 3 + (S32)(f * (F32)(railRect.getHeight() - 6));
        dx_rect_2d(LLRect(mid - 2, railRect.mTop - 3, mid + 3, ky), withAlpha(colA, 0.45f), true);
        const bool hot = over(railRect) || drag == D_RAIL;
        dx_rect_2d(LLRect(zoomRect.mLeft + 1, ky + 3, zoomRect.mRight - 1, ky - 3), hot ? colA : withAlpha(colA, 0.85f), true);
        addHit(railRect, H_RAIL);
    }

    // ---- the track pad ----
    {
        const bool hot = drag == D_PAD || over(padRect);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(padRect, mix(kBg, colA, 0.07f), true);
        for (int i = 1; i < 4; ++i)
        {
            const S32 gx = padRect.mLeft + padRect.getWidth() * i / 4;
            const S32 gy = padRect.mBottom + padRect.getHeight() * i / 4;
            dx_line_2d(gx, padRect.mTop, gx, padRect.mBottom, kvpalette::veil(i == 2 ? 0.20f : 0.08f));
            dx_line_2d(padRect.mLeft, gy, padRect.mRight, gy, kvpalette::veil(i == 2 ? 0.20f : 0.08f));
        }
        dx_rect_2d(padRect, withAlpha(colA, hot ? 0.9f : 0.5f), false);
        const S32 cx = (padRect.mLeft + padRect.mRight) / 2;
        const S32 cy = (padRect.mTop + padRect.mBottom) / 2;
        dx_line_2d(cx - 6, cy, cx + 6, cy, colA);
        dx_line_2d(cx, cy - 6, cx, cy + 6, colA);
        if (drag == D_PAD)
        {
            const S32 px = std::clamp(mouseX, padRect.mLeft + 4, padRect.mRight - 4);
            const S32 py = std::clamp(mouseY, padRect.mBottom + 4, padRect.mTop - 4);
            fillCircle((F32)px, (F32)py, 4.f, colA, 14);
        }
        addText(text, kvtr("TRACK"), sm, cx, padRect.mBottom + 7, kMute, DXFont::HCENTER, DXFont::VCENTER);
        addHit(padRect, H_PAD);
    }
}

void KVCameraView::Impl::drawDock(S32 top)
{
    const S32 dh = dockHeight();
    const S32 x0 = pad();
    const S32 total = W - 2 * pad();
    const S32 more_w = dh;
    const S32 gp = 3;
    const S32 bw = (total - more_w - 5 * gp) / 5;
    const S32 sel = selectedView();
    S32 x = x0;
    static const char* const kViewTip[5] = { KVTR_NOOP("Front view"), KVTR_NOOP("Side view"), KVTR_NOOP("Rear view"), KVTR_NOOP("Object view"), KVTR_NOOP("Mouselook") };
    for (S32 i = 0; i < 5; ++i)
    {
        const LLRect r(x, top, x + bw, top - dh);
        const bool on = i == sel;
        const bool hov = over(r);
        const bool down = hov && lit(r);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(r, colA, true, hov, down, on, false))
        {
            dx_rect_2d(r, down ? withAlpha(colA, 0.8f) : (on ? withAlpha(colA, 0.30f) : (hov ? withAlpha(colA, 0.18f) : kvpalette::veil(0.05f))), true);
            dx_rect_2d(r, on || hov ? withAlpha(colA, 0.9f) : kvpalette::veil(0.16f), false);
        }
        viewIcon(i, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f, on || hov ? kText : kDim);
        addHit(r, H_VIEW, i);
        if (hov) { v.setToolTip(LLStringExplicit(kvtr(kViewTip[i]))); }
        x += bw + gp;
    }
    const LLRect mr(x, top, x + more_w, top - dh);
    const bool hov = over(mr);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(mr, colA, true, hov, false, expanded, false))
    {
        dx_rect_2d(mr, expanded ? withAlpha(colA, 0.22f) : (hov ? withAlpha(colA, 0.18f) : kvpalette::veil(0.05f)), true);
        dx_rect_2d(mr, hov || expanded ? withAlpha(colA, 0.9f) : kvpalette::veil(0.16f), false);
    }
    const F32 cx = (F32)(mr.mLeft + mr.mRight) / 2.f;
    const F32 cy = (F32)(mr.mTop + mr.mBottom) / 2.f;
    std::vector<LLVector2> chev;
    if (expanded) { chev = { LLVector2(cx - 4.f, cy - 2.f), LLVector2(cx, cy + 2.f), LLVector2(cx + 4.f, cy - 2.f) }; }
    else { chev = { LLVector2(cx - 4.f, cy + 2.f), LLVector2(cx, cy - 2.f), LLVector2(cx + 4.f, cy + 2.f) }; }
    ribbon(chev, 0.9f, hov || expanded ? kText : kDim);
    addHit(mr, H_MORE);
    if (hov) { v.setToolTip(LLStringExplicit(expanded ? kvtr("Fewer controls") : kvtr("Lens, presets, guides and the recorder"))); }
}

void KVCameraView::Impl::drawTabs(S32 top)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 th = tabHeight();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    S32 widths[T_COUNT];
    S32 total = 0;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        widths[t] = 30 + (t == tab ? sm->getWidth(kvtr(kTabName[t])) + 4 : 0);
        total += widths[t];
    }
    const S32 avail = W - 2 * pad();
    const S32 gp = std::max(0, avail - total) / (T_COUNT - 1);
    S32 x = pad();
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        const LLColor4 col = fromRgb(kTabColors[t]);
        const LLRect r(x, top, x + widths[t], top - th);
        const bool sel = t == tab;
        const bool hov = over(r);
        if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
        else if (hov) { dx_rect_2d(r, kvpalette::veil(0.06f), true); }
        tabIcon(t, (F32)r.mLeft + 15.f, (F32)(r.mTop + r.mBottom) / 2.f, sel || hov ? col : mix(col, kDim, 0.4f), sel);
        if (sel) { addText(text, kvtr(kTabName[t]), sm, r.mLeft + 28, (r.mTop + r.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER); }
        addHit(r, H_TAB, t);
        x += widths[t] + gp;
    }
}

void KVCameraView::Impl::drawFoot(S32 top)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 fh = footHeight();
    std::string msg;
    LLColor4 col = kMute;
    if (LLTimer::getElapsedSeconds() < toastUntil && !toastText.empty()) { msg = toastText; col = kGood; }
    else
    {
        F32 az = 0.f, el = 0.f, dist = 0.f, fov = 0.f;
        readings(az, el, dist, fov);
        msg = kvtrf("[DISTANCE] m  |  view [ANGLE]", { { "[DISTANCE]", llformat("%.1f", dist) }, { "[ANGLE]", llformat("%d", (S32)std::round(fov)) } });
    }
    const S32 theme = kvui::windowTheme(&v);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 16;
    const LLRect tr(W - pad() - tw, top, W - pad(), top - fh);
    chip(tr, tl, false, true, colA);
    addHit(tr, H_THEME);
    addText(text, fitText(sm, msg, tr.mLeft - pad() - 6), sm, pad() + 2, (top + top - fh) / 2, col, DXFont::LEFT, DXFont::VCENTER);
}

// +--------------------------------------------------------------------------+
// | TAB BODIES                                                               |
// +--------------------------------------------------------------------------+

S32 KVCameraView::Impl::bodyFor(bool paint, S32 x, S32 y, S32 w)
{
    S32 inner = 0;
    switch (tab)
    {
    case T_LENS: inner = bodyLens(false, x + 8, y - 8, w - 16); break;
    case T_PRESETS: inner = bodyPresets(false, x + 8, y - 8, w - 16); break;
    case T_GUIDES: inner = bodyGuides(false, x + 8, y - 8, w - 16); break;
    default: inner = bodyRec(false, x + 8, y - 8, w - 16); break;
    }
    const S32 h = inner + 16;
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tabColor());
        switch (tab)
        {
        case T_LENS: bodyLens(true, x + 8, y - 8, w - 16); break;
        case T_PRESETS: bodyPresets(true, x + 8, y - 8, w - 16); break;
        case T_GUIDES: bodyGuides(true, x + 8, y - 8, w - 16); break;
        default: bodyRec(true, x + 8, y - 8, w - 16); break;
        }
    }
    return h;
}

S32 KVCameraView::Impl::bodyLens(bool paint, S32 x, S32 y, S32 w)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    LLViewerCamera* cam = LLViewerCamera::getInstance();
    S32 used = 0;
    const F32 lo = cam->getMinView();
    const F32 hi = cam->getMaxView();
    const F32 now = cam->getView();
    slider(paint, x, y, w, SL_FOV, kvtr("View angle"), llformat("%d deg", (S32)std::round(now * RAD_TO_DEG)), (now - lo) / std::max(0.001f, hi - lo), tabColor(), used);
    // wide, normal and tele
    {
        static const char* const kLabel[3] = { KVTR_NOOP("Wide 24"), KVTR_NOOP("Normal 60"), KVTR_NOOP("Tele 85") };
        static const F32 kDeg[3] = { 24.f, 60.f, 85.f };
        S32 cx = x;
        const S32 ch = lh + 8;
        for (S32 i = 0; i < 3; ++i)
        {
            const S32 cw = (w - 2 * 4) / 3;
            if (paint)
            {
                const LLRect r(cx, y - used, cx + cw, y - used - ch);
                chip(r, kvtr(kLabel[i]), std::fabs(now * RAD_TO_DEG - kDeg[i]) < 0.6f, true, tabColor());
                addHit(r, H_ACT, A_FOV_SET, std::to_string(i));
            }
            cx += cw + 4;
        }
        used += ch + 8;
    }
    // the camera's own readings
    {
        F32 az = 0.f, el = 0.f, dist = 0.f, fov = 0.f;
        readings(az, el, dist, fov);
        if (paint)
        {
            const std::string line = kvtrf("Heading [HEADING]   Elevation [ELEVATION]   Distance [DISTANCE] m",
                { { "[HEADING]", llformat("%+d", (S32)std::round(az)) }, { "[ELEVATION]", llformat("%+d", (S32)std::round(el)) },
                  { "[DISTANCE]", llformat("%.1f", dist) } });
            addText(text, fitText(sm, line, w - 4), sm, x + 2, y - used, kDim);
        }
        used += lh + 8;
    }
    {
        const S32 bh = lh + 8;
        S32 rw = sm->getWidth(kvtr("Reset camera")) + 20;
        S32 pw = sm->getWidth(kvtr("Precise controls")) + 20;
        if (rw + 4 + pw > w) { rw = pw = (w - 4) / 2; }
        if (paint)
        {
            button(LLRect(x, y - used, x + rw, y - used - bh), kvtr("Reset camera"), true, A_RESET);
            button(LLRect(x + rw + 4, y - used, x + rw + 4 + pw, y - used - bh), kvtr("Precise controls"), true, A_PRECISE);
        }
        used += bh;
    }
    return used;
}

S32 KVCameraView::Impl::bodyPresets(bool paint, S32 x, S32 y, S32 w)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    S32 used = 0;
    if (presetNames.empty())
    {
        if (paint) { addText(text, fitText(sm, kvtr("No saved camera presets yet."), w - 4), sm, x + 2, y - used, kMute); }
        used += lh + 8;
    }
    else
    {
        const std::string active = gSavedSettings.getString("PresetCameraActive");
        const bool custom = (ECameraPreset)gSavedSettings.getU32("CameraPresetType") == CAMERA_PRESET_CUSTOM;
        S32 sel = -1;
        for (size_t i = 0; i < presetNames.size(); ++i) { if (custom && presetNames[i] == active) { sel = (S32)i; } }
        used += chipRow(paint, x, y - used, w, presetNames, sel, A_PRESET, tabColor());
        used += 4;
    }
    const S32 bh = lh + 8;
    S32 sw_ = sm->getWidth(kvtr("Save this view...")) + 20;
    S32 mw = sm->getWidth(kvtr("Manage")) + 20;
    if (sw_ + 4 + mw > w) { sw_ = mw = (w - 4) / 2; }
    if (paint)
    {
        button(LLRect(x, y - used, x + sw_, y - used - bh), kvtr("Save this view..."), true, A_SAVEPRESET);
        button(LLRect(x + sw_ + 4, y - used, x + sw_ + 4 + mw, y - used - bh), kvtr("Manage"), true, A_MANAGEPRESETS);
    }
    used += bh;
    return used;
}

S32 KVCameraView::Impl::bodyGuides(bool paint, S32 x, S32 y, S32 w)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    S32 used = 0;
    const bool on = gSavedSettings.getBOOL("CameraFramingEnabled");
    const S32 rh = lh + 12;
    if (paint)
    {
        const S32 mid = y - used - rh / 2;
        addText(text, fitText(sm, kvtr("Show the guide on screen"), w - 44), sm, x + 2, mid, kText, DXFont::LEFT, DXFont::VCENTER);
        drawSwitch(x + w - 2, mid, on, kGlass, tabColor());
        addHit(LLRect(x, y - used, x + w, y - used - rh), H_ACT, A_GUIDE_ON);
    }
    used += rh;
    const std::vector<std::string> names = { kvtr("Thirds", "guide"), kvtr("Golden", "guide"), kvtr("Cross", "guide"), kvtr("Safe", "guide"),
                                             kvtr("Diagonal", "guide"), kvtr("Triangle", "guide") };
    used += chipRow(paint, x, y - used, w, names, std::clamp(gSavedSettings.getS32("CameraFramingType"), 0, 5), A_GUIDE_TYPE, tabColor());
    used += 6;
    const F32 op = gSavedSettings.getF32("CameraFramingOpacity");
    slider(paint, x, y, w, SL_OPACITY, kvtr("Opacity"), llformat("%d%%", (S32)std::round(op * 100.f)), (op - 0.1f) / 0.9f, tabColor(), used);
    const F32 sc = gSavedSettings.getF32("CameraFramingScale");
    slider(paint, x, y, w, SL_SCALE, kvtr("Scale"), llformat("%.2fx", sc), (sc - 0.5f) / 1.5f, tabColor(), used);
    return used;
}

S32 KVCameraView::Impl::bodyRec(bool paint, S32 x, S32 y, S32 w)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    LLFloaterCamera* fl = floater();
    S32 used = 0;
    const LLFloaterCamera::ERecorderState state = fl ? fl->mRecorderState : LLFloaterCamera::RECORDER_STOPPED;
    const bool has_keys = fl && !fl->mCameraKeyframes.empty();
    const LLColor4 tc = tabColor();

    // the five buttons
    {
        const S32 gp = 3;
        const S32 bw = (w - 4 * gp) / 5;
        const S32 bh = lh + 10;
        if (paint)
        {
            S32 bx = x;
            const LLRect rr(bx, y - used, bx + bw, y - used - bh); bx += bw + gp;
            glyphButton(rr, 0, true, state == LLFloaterCamera::RECORDER_RECORDING, kBad, A_REC);
            const LLRect rs(bx, y - used, bx + bw, y - used - bh); bx += bw + gp;
            glyphButton(rs, 1, state != LLFloaterCamera::RECORDER_STOPPED, false, tc, A_STOP);
            const LLRect rp(bx, y - used, bx + bw, y - used - bh); bx += bw + gp;
            glyphButton(rp, 2, has_keys, state == LLFloaterCamera::RECORDER_PLAYING, tc, A_PLAY);
            const LLRect ra(bx, y - used, bx + bw, y - used - bh); bx += bw + gp;
            glyphButton(ra, 3, state == LLFloaterCamera::RECORDER_PLAYING, state == LLFloaterCamera::RECORDER_PAUSED, tc, A_PAUSE);
            const LLRect rc(bx, y - used, bx + bw, y - used - bh);
            glyphButton(rc, 4, has_keys, false, tc, A_CLEAR);
            const LLRect all(x, y - used, x + w, y - used - bh);
            if (over(rr)) { v.setToolTip(LLStringExplicit(kvtr("Record the camera. It unlocks from the avatar while recording."))); }
            else if (over(rs)) { v.setToolTip(LLStringExplicit(kvtr("Stop recording or playback"))); }
            else if (over(rp)) { v.setToolTip(LLStringExplicit(kvtr("Play the recorded path. The avatar can still move."))); }
            else if (over(ra)) { v.setToolTip(LLStringExplicit(kvtr("Pause playback"))); }
            else if (over(rc)) { v.setToolTip(LLStringExplicit(kvtr("Clear the recorded path"))); }
            (void)all;
        }
        used += bh + 8;
    }
    // the timeline
    {
        F32 now_t = 0.f, total = 0.f;
        std::string status = kvtr("Ready");
        LLColor4 scol = kDim;
        if (fl)
        {
            total = has_keys ? fl->mCameraKeyframes.back().timestamp : 0.f;
            switch (state)
            {
            case LLFloaterCamera::RECORDER_RECORDING:
                status = kvtr("Recording");
                scol = kBad;
                now_t = (F32)LLTimer::getElapsedSeconds() - fl->mRecordStartTime;
                total = gSavedSettings.getF32("CameraRecorderMaxDuration");
                break;
            case LLFloaterCamera::RECORDER_PLAYING: status = kvtr("Playing"); scol = kGood; now_t = fl->mPlaybackCurrentTime; break;
            case LLFloaterCamera::RECORDER_PAUSED: status = kvtr("Paused"); scol = kWarn; now_t = fl->mPlaybackCurrentTime; break;
            default: break;
            }
        }
        const S32 th = 10;
        if (paint)
        {
            const LLRect tl(x + 2, y - used, x + w - 2, y - used - th);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(tl, LLColor4(0.f, 0.f, 0.f, 0.35f), true);
            dx_rect_2d(tl, kvpalette::veil(0.14f), false);
            const F32 f = total > 0.f ? std::clamp(now_t / total, 0.f, 1.f) : 0.f;
            const S32 px = tl.mLeft + (S32)(f * (F32)tl.getWidth());
            dx_rect_2d(LLRect(tl.mLeft + 1, tl.mTop - 1, px, tl.mBottom + 1), withAlpha(state == LLFloaterCamera::RECORDER_RECORDING ? kBad : tc, 0.55f), true);
            dx_line_2d(px, tl.mTop + 2, px, tl.mBottom - 2, kText);
            addText(text, status, sm, x + 2, y - used - th - 4, scol);
            addText(text, clock(now_t) + " / " + clock(total), sm, x + w - 2, y - used - th - 4, kDim, DXFont::RIGHT);
        }
        used += th + 4 + lh + 8;
    }
    // loop, smooth and the speed
    {
        const S32 rh = lh + 12;
        const bool loop = gSavedSettings.getBOOL("CameraRecorderLoop");
        const bool smooth = gSavedSettings.getBOOL("CameraRecorderSmoothInterpolation");
        if (paint)
        {
            const S32 mid = y - used - rh / 2;
            addText(text, fitText(sm, kvtr("Loop"), w / 2 - 40), sm, x + 2, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            drawSwitch(x + w / 2 - 6, mid, loop, kGlass, tc);
            addHit(LLRect(x, y - used, x + w / 2 - 2, y - used - rh), H_ACT, A_LOOP);
            addText(text, fitText(sm, kvtr("Smooth"), w / 2 - 40), sm, x + w / 2 + 6, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            drawSwitch(x + w - 2, mid, smooth, kGlass, tc);
            addHit(LLRect(x + w / 2 + 2, y - used, x + w, y - used - rh), H_ACT, A_SMOOTH);
        }
        used += rh + 2;
        const F32 speed = gSavedSettings.getF32("CameraRecorderPlaybackSpeed");
        S32 sel = 2;
        for (S32 i = 0; i < 5; ++i) { if (std::fabs(speed - kSpeeds[i]) < 0.01f) { sel = i; } }
        std::vector<std::string> names(kSpeedName, kSpeedName + 5);
        used += chipRow(paint, x, y - used, w, names, sel, A_SPEED, tc);
    }
    return used;
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVCameraView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));
    if (mPresetsDirty)
    {
        mPresetsDirty = false;
        LLPresetsManager::preset_name_list_t names;
        LLPresetsManager::getInstance()->loadPresetNamesFromDir(PRESETS_CAMERA, names, DEFAULT_HIDE);
        m.presetNames.assign(names.begin(), names.end());
    }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    m.applyHeld();

    S32 y = m.H - m.pad();
    m.drawRig(y);
    y -= m.dialSize() + 6;
    m.drawDock(y);
    y -= m.dockHeight();
    if (m.expanded)
    {
        y -= 6;
        m.drawTabs(y);
        y -= m.tabHeight() + 6;
        const S32 h = m.bodyFor(true, m.pad(), y, m.W - 2 * m.pad());
        y -= h + 6;
        m.drawFoot(y);
    }
    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// the camera moves for as long as the mouse is held on the dial, the pad or the zoom keys, the way the old joysticks moved it
void KVCameraView::Impl::applyHeld()
{
    if (drag == D_NONE || drag == D_RAIL || drag == D_SLIDER) { return; }
    const F32 held = (F32)(LLTimer::getElapsedSeconds() - dragStart);
    if (drag == D_ZIN || drag == D_ZOUT)
    {
        const F32 rate = held < NUDGE_TIME ? ORBIT_NUDGE_RATE + held * (1.f - ORBIT_NUDGE_RATE) / NUDGE_TIME : 1.f;
        gAgentCamera.unlockView();
        if (drag == D_ZIN) { gAgentCamera.setOrbitInKey(rate); }
        else { gAgentCamera.setOrbitOutKey(rate); }
        return;
    }
    // how far the pointer is from the middle, past a dead zone, as 0 to 1; the speed follows the square of it, so a small
    // move is slow and fine and only the very edge is fast
    auto deflection = [](S32 offset, S32 half)
    {
        const S32 dead = std::max(5, half / 4);
        const S32 d = std::abs(offset);
        if (d <= dead) { return 0.f; }
        const F32 a = std::min(1.f, (F32)(d - dead) / (F32)std::max(1, half - dead));
        return 0.03f + 0.97f * a * a;
    };
    if (drag == D_DIAL)
    {
        const F32 ramp = held < NUDGE_TIME ? ORBIT_NUDGE_RATE + held * (1.f - ORBIT_NUDGE_RATE) / NUDGE_TIME : 1.f;
        const S32 half = dialSize() / 2;
        const S32 dx = mouseX - (dialRect.mLeft + dialRect.mRight) / 2;
        const S32 dy = mouseY - (dialRect.mTop + dialRect.mBottom) / 2;
        const F32 side = ramp * 0.45f * deflection(dx, half);
        const F32 tilt = ramp * 0.28f * deflection(dy, half);   // up and down is gentler, so it does not slam into the top
        if (side > 0.f)
        {
            gAgentCamera.unlockView();
            if (dx > 0) { gAgentCamera.setOrbitLeftKey(side); }
            else { gAgentCamera.setOrbitRightKey(side); }
        }
        if (tilt > 0.f)
        {
            gAgentCamera.unlockView();
            if (dy > 0) { gAgentCamera.setOrbitUpKey(tilt); }
            else { gAgentCamera.setOrbitDownKey(tilt); }
        }
        return;
    }
    // the pad: a rate that climbs from a stand-still, so it can be used for fine moves
    F32 ramp = 0.f;
    if (held < NUDGE_TIME) { ramp = ORBIT_NUDGE_RATE * (held / NUDGE_TIME); }
    else { ramp = ORBIT_NUDGE_RATE + (1.f - ORBIT_NUDGE_RATE) * std::min((held - NUDGE_TIME) / 1.0f, 1.f); }
    const S32 half = padRect.getWidth() / 2;
    const S32 dx = mouseX - (padRect.mLeft + padRect.mRight) / 2;
    const S32 dy = mouseY - (padRect.mTop + padRect.mBottom) / 2;
    const F32 sx = ramp * 0.5f * deflection(dx, half);
    const F32 sy = ramp * 0.5f * deflection(dy, half);
    if (sx > 0.f)
    {
        gAgentCamera.unlockView();
        if (dx > 0) { gAgentCamera.setPanRightKey(sx); }
        else { gAgentCamera.setPanLeftKey(sx); }
    }
    if (sy > 0.f)
    {
        gAgentCamera.unlockView();
        if (dy > 0) { gAgentCamera.setPanUpKey(sy); }
        else { gAgentCamera.setPanDownKey(sy); }
    }
}

void KVCameraView::Impl::endDrag()
{
    if (drag == D_DIAL || drag == D_PAD) { gAgent.setMovementLocked(false); }
    drag = D_NONE;
}

void KVCameraView::Impl::dragSliderTo(S32 x)
{
    const LLRect& tr = sliderRect[dragSlider];
    const F32 f = std::clamp((F32)(x - (tr.mLeft + 2)) / (F32)std::max(1, tr.getWidth() - 4), 0.f, 1.f);
    switch (dragSlider)
    {
    case SL_FOV:
    {
        LLViewerCamera* cam = LLViewerCamera::getInstance();
        gSavedSettings.setF32("CameraAngle", cam->getMinView() + f * (cam->getMaxView() - cam->getMinView()));
        break;
    }
    case SL_OPACITY: gSavedSettings.setF32("CameraFramingOpacity", 0.1f + f * 0.9f); break;
    default: gSavedSettings.setF32("CameraFramingScale", 0.5f + f * 1.5f); break;
    }
}

void KVCameraView::Impl::press(const Hit& h, S32 x, S32 y)
{
    dragStart = LLTimer::getElapsedSeconds();
    switch (h.kind)
    {
    case H_DIAL:
    {
        const S32 cx = (dialRect.mLeft + dialRect.mRight) / 2;
        const S32 cy = (dialRect.mTop + dialRect.mBottom) / 2;
        if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= 36) { gAgentCamera.resetCameraOrbit(); return; }
        drag = D_DIAL;
        gAgent.setMovementLocked(true);
        break;
    }
    case H_PAD:
    {
        const S32 cx = (padRect.mLeft + padRect.mRight) / 2;
        const S32 cy = (padRect.mTop + padRect.mBottom) / 2;
        if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= 36) { gAgentCamera.resetCameraPan(); return; }
        drag = D_PAD;
        gAgent.setMovementLocked(true);
        break;
    }
    case H_ZIN: drag = D_ZIN; break;
    case H_ZOUT: drag = D_ZOUT; break;
    case H_RAIL:
    {
        drag = D_RAIL;
        const F32 f = std::clamp((F32)(y - (railRect.mBottom + 3)) / (F32)std::max(1, railRect.getHeight() - 6), 0.f, 1.f);
        gAgentCamera.unlockView();
        gAgentCamera.setCameraZoomFraction(f);
        break;
    }
    case H_SLIDER:
        drag = D_SLIDER;
        dragSlider = h.a;
        dragSliderTo(x);
        break;
    default:
        act(h);
        return;
    }
    gFocusMgr.setMouseCapture(&v);
}

void KVCameraView::Impl::act(const Hit& h)
{
    LLFloaterCamera* fl = floater();
    switch (h.kind)
    {
    case H_VIEW:
    {
        static const std::string kNames[5] = { PRESETS_FRONT_VIEW, PRESETS_SIDE_VIEW, PRESETS_REAR_VIEW, "object_view", "mouselook_view" };
        LLFloaterCamera::onClickCameraItem(LLSD(kNames[std::clamp(h.a, 0, 4)]));
        break;
    }
    case H_MORE:
        expanded = !expanded;
        gSavedSettings.setBOOL("KVCameraExpanded", expanded);
        if (expanded) { v.presetsChanged(); }
        break;
    case H_TAB:
        tab = h.a;
        gSavedSettings.setS32("KVCameraTab", tab);
        if (tab == T_PRESETS) { v.presetsChanged(); }
        break;
    case H_THEME: kvui::nextWindowTheme(&v); break;
    case H_ACT:
        switch (h.a)
        {
        case A_PRESET:
        {
            const size_t i = (size_t)std::atoi(h.text.c_str());
            if (i < presetNames.size()) { LLFloaterCamera::switchToPreset(presetNames[i]); }
            break;
        }
        case A_SAVEPRESET:
            LLFloaterReg::hideInstance("delete_pref_preset", PRESETS_CAMERA);
            LLFloaterReg::hideInstance("load_pref_preset", PRESETS_CAMERA);
            LLFloaterReg::showInstance("save_camera_preset");
            break;
        case A_MANAGEPRESETS: LLFloaterReg::showInstance("camera_presets", LLSD(), false); break;
        case A_RESET: gAgentCamera.resetView(); toast(kvtr("Camera reset")); break;
        case A_PRECISE: LLFloaterReg::showInstance("prefs_view_advanced", LLSD(), false); break;
        case A_GUIDE_ON: gSavedSettings.setBOOL("CameraFramingEnabled", !gSavedSettings.getBOOL("CameraFramingEnabled")); break;
        case A_GUIDE_TYPE: gSavedSettings.setS32("CameraFramingType", std::atoi(h.text.c_str())); break;
        case A_FOV_SET:
        {
            static const F32 kDeg[3] = { 24.f, 60.f, 85.f };
            LLViewerCamera* cam = LLViewerCamera::getInstance();
            gSavedSettings.setF32("CameraAngle", std::clamp(kDeg[std::clamp(std::atoi(h.text.c_str()), 0, 2)] * DEG_TO_RAD, cam->getMinView(), cam->getMaxView()));
            break;
        }
        case A_REC: if (fl) { fl->onCameraRecord(); } break;
        case A_STOP: if (fl) { fl->onCameraStop(); } break;
        case A_PLAY: if (fl) { fl->onCameraPlay(); } break;
        case A_PAUSE: if (fl) { fl->onCameraPause(); } break;
        case A_CLEAR: if (fl) { fl->onCameraClear(); } break;
        case A_LOOP: gSavedSettings.setBOOL("CameraRecorderLoop", !gSavedSettings.getBOOL("CameraRecorderLoop")); break;
        case A_SMOOTH: gSavedSettings.setBOOL("CameraRecorderSmoothInterpolation", !gSavedSettings.getBOOL("CameraRecorderSmoothInterpolation")); break;
        case A_SPEED: gSavedSettings.setF32("CameraRecorderPlaybackSpeed", kSpeeds[std::clamp(std::atoi(h.text.c_str()), 0, 4)]); break;
        default: break;
        }
        break;
    default: break;
    }
}

bool KVCameraView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = true;
    m.pressAt = LLTimer::getElapsedSeconds();
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        m.press(h, x, y);
        // a click on a zoom key acts at once, so a quick tap still nudges the camera
        m.applyHeld();
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVCameraView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = false;
    if (m.drag != D_NONE)
    {
        m.endDrag();
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

void KVCameraView::onMouseCaptureLost()
{
    mImpl->endDrag();
    mImpl->pressed = false;
}

bool KVCameraView::handleHover(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    m.inside = true;
    if (m.drag == D_RAIL)
    {
        const F32 f = std::clamp((F32)(y - (m.railRect.mBottom + 3)) / (F32)std::max(1, m.railRect.getHeight() - 6), 0.f, 1.f);
        gAgentCamera.unlockView();
        gAgentCamera.setCameraZoomFraction(f);
    }
    else if (m.drag == D_SLIDER) { m.dragSliderTo(x); }
    return true;
}

// the wheel over the controls zooms the camera
bool KVCameraView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    gAgentCamera.unlockView();
    gAgentCamera.setCameraZoomFraction(std::clamp(gAgentCamera.getCameraZoomFraction() - (F32)clicks * 0.04f, 0.f, 1.f));
    return true;
}

void KVCameraView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
