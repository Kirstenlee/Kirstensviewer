/**
 * @file kvmove.cpp
 * @brief S24 Walk / Run / Fly: a large, stretchable movement window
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

#include "kvmove.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llbutton.h"
#include "llcallbacklist.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "llmoveview.h"
#include "lltimer.h"
#include "lltooltip.h"
#include "llviewercontrol.h"
#include "llvoavatarself.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Walk / Run / Fly                                                     |
// |                                                                          |
// | The directions are driven from an idle callback, the same agent calls as |
// | the classic joystick buttons with their opening nudge.                   |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVMoveView> r("kv_move_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kInk = kvpalette::tone(kvpalette::T_INK);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kGo = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kStop = kvpalette::tone(kvpalette::T_BAD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);

    const F32 NUDGE_SECONDS = 0.25f;     // as the classic joystick

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
    bool sitting() { return isAgentAvatarValid() && gAgentAvatarp->isSitting(); }

    struct Size { const char* name; S32 width; S32 height; };
    const Size kSizes[4] = { { "S", 190, 200 }, { "M", 340, 340 }, { "L", 460, 440 }, { "XL", 600, 560 } };

    // +----------------------------------------------------------------------+
    // | ICONS: white line shapes in a 24 unit box, y downwards as drawn      |
    // +----------------------------------------------------------------------+
    struct Pen
    {
        F32 cx, cy, unit, half;
        LLColor4 color;
        LLVector2 at(F32 x, F32 y) const { return LLVector2(cx + (x - 12.f) * unit, cy - (y - 12.f) * unit); }
        void line(std::initializer_list<std::pair<F32, F32>> pts) const
        {
            std::vector<LLVector2> p;
            for (const auto& q : pts) { p.push_back(at(q.first, q.second)); }
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            std::vector<LLVector2> dense;
            densify(p, dense, 1);
            ribbon(dense, half, color);
            // round the joints
            for (const LLVector2& v : p) { fillCircle(v.mV[0], v.mV[1], half, color, 8); }
        }
        void dot(F32 x, F32 y, F32 radius) const
        {
            const LLVector2 v = at(x, y);
            fillCircle(v.mV[0], v.mV[1], radius * unit, color, 14);
        }
        void triangle(F32 x0, F32 y0, F32 x1, F32 y1, F32 x2, F32 y2) const
        {
            const LLVector2 a = at(x0, y0), b = at(x1, y1), c = at(x2, y2);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            gDX.begin(DXRender::TRIANGLES);
            gDX.color4fv(color.mV);
            gDX.vertex2f(a.mV[0], a.mV[1]);
            gDX.vertex2f(b.mV[0], b.mV[1]);
            gDX.vertex2f(c.mV[0], c.mV[1]);
            gDX.end();
        }
        // a turning arrow: three quarters of a circle with a head
        void turn(bool left) const
        {
            std::vector<std::pair<F32, F32>> arc;
            for (S32 i = 0; i <= 14; ++i)
            {
                const F32 a = (-40.f + 260.f * (F32)i / 14.f) * DEG_TO_RAD;
                const F32 x = 12.f + 7.f * cosf(a), y = 13.f + 7.f * sinf(a);
                arc.push_back({ left ? x : 24.f - x, y });
            }
            std::vector<LLVector2> p;
            for (const auto& q : arc) { p.push_back(at(q.first, q.second)); }
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            ribbon(p, half, color);
            const F32 tx = left ? arc.back().first : arc.back().first, ty = arc.back().second;
            triangle(tx - 4.5f, ty + 1.f, tx + 4.5f, ty + 1.f, tx + (left ? 1.f : -1.f), ty - 6.f);
        }
    };

    void drawDirIcon(S32 dir, const Pen& p)
    {
        switch (dir)
        {
        case KVMoveView::D_FORWARD: p.triangle(12, 4, 21, 19, 3, 19); break;
        case KVMoveView::D_BACK: p.triangle(3, 5, 21, 5, 12, 20); break;
        case KVMoveView::D_STEP_LEFT: p.triangle(4, 12, 19, 3, 19, 21); break;
        case KVMoveView::D_STEP_RIGHT: p.triangle(5, 3, 20, 12, 5, 21); break;
        case KVMoveView::D_TURN_LEFT: p.turn(true); break;
        case KVMoveView::D_TURN_RIGHT: p.turn(false); break;
        case KVMoveView::D_UP:
            p.line({ { 5, 4 }, { 19, 4 } });
            p.line({ { 12, 20 }, { 12, 10 } });
            p.triangle(12, 6, 17, 13, 7, 13);
            break;
        default:
            p.line({ { 5, 20 }, { 19, 20 } });
            p.line({ { 12, 4 }, { 12, 14 } });
            p.triangle(7, 11, 17, 11, 12, 18);
            break;
        }
    }

    void drawModeIcon(S32 mode, const Pen& p)
    {
        if (mode == 0)
        {
            p.dot(13, 4, 2.2f);
            p.line({ { 12, 8 }, { 11, 14 }, { 8, 21 } });
            p.line({ { 11, 14 }, { 14, 17 }, { 15, 21 } });
            p.line({ { 12, 9 }, { 9, 11 }, { 8, 14 } });
            p.line({ { 12, 9 }, { 15, 12 }, { 18, 13 } });
        }
        else if (mode == 1)
        {
            p.dot(16, 4, 2.2f);
            p.line({ { 13, 8 }, { 10, 13 }, { 14, 15 }, { 12, 21 } });
            p.line({ { 10, 13 }, { 8, 17 }, { 3, 18 } });
            p.line({ { 13, 8 }, { 9, 7 }, { 6, 10 } });
            p.line({ { 13, 8 }, { 16, 11 }, { 20, 10 } });
        }
        else
        {
            p.dot(19, 7, 2.2f);
            p.line({ { 16, 10 }, { 9, 13 }, { 3, 14 } });
            p.line({ { 9, 13 }, { 5, 18 } });
            p.line({ { 14, 11 }, { 11, 5 } });
            p.line({ { 14, 11 }, { 17, 16 } });
        }
    }
}

KVMoveView::KVMoveView(const Params& p)
    : LLView(p)
{
    gIdleCallbacks.addFunction(onIdle, this);
}

KVMoveView::~KVMoveView()
{
    gIdleCallbacks.deleteFunction(onIdle, this);
    if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
}

// +--------------------------------------------------------------------------+
// | MOVING                                                                   |
// +--------------------------------------------------------------------------+

bool KVMoveView::anyActive() const
{
    for (bool on : mActive) { if (on) { return true; } }
    return false;
}

void KVMoveView::setDir(S32 dir, bool on)
{
    if (dir < 0 || dir >= D_COUNT || mActive[dir] == on) { return; }
    if (on)
    {
        // opposite directions never run together
        static const S32 kOpposite[D_COUNT] = { D_TURN_RIGHT, D_BACK, D_TURN_LEFT, D_DOWN, D_STEP_RIGHT, D_FORWARD, D_STEP_LEFT, D_UP };
        mActive[kOpposite[dir]] = false;
        mSince[dir] = nowSec();
    }
    mActive[dir] = on;
}

void KVMoveView::releaseHeld()
{
    if (mHeld >= 0)
    {
        setDir(mHeld, false);
        mHeld = -1;
    }
    if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
}

void KVMoveView::stopAll()
{
    releaseHeld();
    for (bool& on : mActive) { on = false; }
}

// static
void KVMoveView::onIdle(void* data)
{
    static_cast<KVMoveView*>(data)->drive();
}

void KVMoveView::drive()
{
    if (!anyActive()) { return; }
    const LLFloater* floater = getParentByType<LLFloater>();
    // nobody is left walking unattended
    if (!floater || floater->isMinimized() || gAgent.getTeleportState() != LLAgent::TELEPORT_NONE || sitting())
    {
        stopAll();
        return;
    }
    const F64 now = nowSec();
    for (S32 d = 0; d < D_COUNT; ++d)
    {
        if (!mActive[d]) { continue; }
        const F32 held = (F32)(now - mSince[d]);
        const bool nudge = held < NUDGE_SECONDS;
        switch (d)
        {
        case D_FORWARD: if (nudge) { gAgent.moveAtNudge(1); } else { gAgent.moveAt(1); } break;
        case D_BACK: if (nudge) { gAgent.moveAtNudge(-1); } else { gAgent.moveAt(-1); } break;
        case D_STEP_LEFT: if (nudge) { gAgent.moveLeftNudge(1); } else { gAgent.moveLeft(1); } break;
        case D_STEP_RIGHT: if (nudge) { gAgent.moveLeftNudge(-1); } else { gAgent.moveLeft(-1); } break;
        case D_TURN_LEFT: gAgent.moveYaw(LLFloaterMove::getYawRate(held)); break;
        case D_TURN_RIGHT: gAgent.moveYaw(-LLFloaterMove::getYawRate(held)); break;
        case D_UP: gAgent.moveUp(1); break;
        default: gAgent.moveUp(-1); break;
        }
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVMoveView::draw()
{
    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const bool compact = W < 260;
    const S32 pad = compact ? 5 : 12;
    const S32 gap = compact ? 3 : 6;
    const bool toggle = gSavedSettings.getBOOL("KVMoveToggle");
    const bool sit = sitting();
    const bool flying = gAgent.getFlying();
    const bool running = gAgent.getAlwaysRun();
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index, const std::string& tip)
    {
        Hit h;
        h.rect = rc;
        h.action = a;
        h.index = index;
        h.tip = tip;
        mHits.push_back(h);
    };
    // a lit button is solid with a white edge: it reads without relying on colour
    auto face = [&](const LLRect& rc, bool lit, bool enabled, const LLColor4& tint)
    {
        const bool hov = enabled && over(rc);
        const S32 cut = compact ? 3 : 8;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, tint, enabled, hov, false, false, false, lit))
        {
            if (lit)
            {
                fillChamfer(rc, cut, tint, tint);
                outlineChamfer(rc, cut, kvpalette::veil(1.f));
                LLRect inner = rc;
                inner.stretch(-1);
                outlineChamfer(inner, cut, kvpalette::veil(1.f));
            }
            else
            {
                fillChamfer(rc, cut, mix(kGlass, tint, hov ? 0.34f : (enabled ? 0.16f : 0.05f)), mix(kGlass, tint, hov ? 0.22f : (enabled ? 0.09f : 0.02f)));
                outlineChamfer(rc, cut, withAlpha(tint, enabled ? (hov ? 1.f : 0.65f) : 0.2f));
        }
        }
        return lit ? kInk : (enabled ? kText : withAlpha(kText, 0.3f));
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, Action a, const std::string& tip)
    {
        const bool hov = over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, accent, true, hov, false, on, false))
        {
            dx_rect_2d(rc, on ? withAlpha(accent, 0.28f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.9f) : kvpalette::veil(0.16f), false);
        }
        addText(text, fitText(sm, label, rc.getWidth() - 4), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, on ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
        hit(rc, a, 0, tip);
    };

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    S32 top = H - pad;
    if (!compact)
    {
        const S32 h = lh + 12;
        addText(text, kvui::headTitle("S24 " + kvtr("WALK / RUN / FLY")), bold, pad, top - h / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const S32 dw = sm->getWidth(disp) + 16;
        if (pad + bold->getWidth(kvui::headTitle("S24 " + kvtr("WALK / RUN / FLY"))) + 10 < W - pad - dw) { chip(LLRect(W - pad - dw, top, W - pad, top - h), disp, false, A_DISP, kvtr("Window colours")); }
        top -= h + gap;
    }

    // from the bottom up: status, the option row, Stand / Stop, the three modes; the arrows take what is left
    S32 bottom = pad;
    if (!compact)
    {
        const std::string kName[D_COUNT] = { kvtr("Turning left"), kvtr("Forward", "movement"), kvtr("Turning right"), kvtr("Up", "movement"),
                                             kvtr("Stepping left"), kvtr("Back", "movement"), kvtr("Stepping right"), kvtr("Down", "movement") };
        std::string line;
        for (S32 d = 0; d < D_COUNT; ++d) { if (mActive[d]) { line += (line.empty() ? "" : " + ") + kName[d]; } }
        if (!line.empty() && toggle) { line = kvtrf("[MOVES] (until pressed again)", { { "[MOVES]", line } }); }
        if (line.empty()) { line = sit ? kvtr("You are sitting.") : (flying ? kvtr("Flying, not moving.") : kvtr("Standing still.")); }
        const bool moving = anyActive();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillCircle(pad + 4.f, bottom + lh / 2.f, 4.f, moving ? kGo : withAlpha(kDim, 0.5f));
        addText(text, fitText(sm, line, W - pad * 2 - 16), sm, pad + 14, bottom + lh / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
        bottom += lh + gap + 2;
    }
    {
        const S32 h = lh + (compact ? 6 : 10);
        S32 size_index = 0;
        for (S32 i = 0; i < 4; ++i) { if (W >= kSizes[i].width - 20) { size_index = i; } }
        const std::string hold = compact ? kvtr("HOLD") : (W >= 420 ? kvtr("MOMENTARY") : kvtr("HOLD"));
        const std::string cam = compact ? kvtr("CAM") : (W >= 420 ? kvtr("CAMERA CONTROLS") : kvtr("CAMERA"));
        const std::string size = kvtrf("SIZE [SIZE]", { { "[SIZE]", kSizes[size_index].name } });
        const S32 slack = compact ? 8 : 14;
        S32 x = pad;
        const S32 hw = sm->getWidth(hold) + slack;
        chip(LLRect(x, bottom + h, x + hw, bottom), hold, !toggle, A_MOMENTARY, kvtr("Momentary: moves only while held"));
        x += hw + 2;
        const std::string tog = compact ? kvtr("TOG") : kvtr("TOGGLE");
        const S32 tw = sm->getWidth(tog) + slack;
        chip(LLRect(x, bottom + h, x + tw, bottom), tog, toggle, A_TOGGLE, kvtr("Toggle: press to start, press again to stop"));
        const S32 cw = sm->getWidth(cam) + slack;
        chip(LLRect(W - pad - cw, bottom + h, W - pad, bottom), cam, false, A_CAMERA, kvtr("Camera controls"));
        const std::string size_label = compact ? kvtr("SIZE") : size;
        const S32 sw = sm->getWidth(size_label) + slack;
        if (W - pad - cw - 2 - sw > x + tw + 2)
        {
            chip(LLRect(W - pad - cw - 2 - sw, bottom + h, W - pad - cw - 2, bottom), size_label, false, A_SIZE, kvtr("Next window size"));
        }
        bottom += h + gap;
    }
    // Stand, Stop Flying and Stop, only when they apply
    {
        const S32 h = compact ? 26 : std::clamp(H / 9, 34, 56);
        std::vector<std::pair<std::string, Action>> wide;
        if (sit) { wide.push_back({ kvtr("STAND UP"), A_STAND }); }
        else if (flying) { wide.push_back({ kvtr("STOP FLYING"), A_STOP_FLY }); }
        if (toggle && anyActive()) { wide.push_back({ kvtr("STOP", "movement"), A_STOP }); }
        if (!wide.empty())
        {
            const S32 n = (S32)wide.size();
            const S32 w = (W - pad * 2 - gap * (n - 1)) / n;
            for (S32 i = 0; i < n; ++i)
            {
                const LLRect rc(pad + i * (w + gap), bottom + h, pad + i * (w + gap) + w, bottom);
                const LLColor4 c = face(rc, false, true, wide[i].second == A_STOP ? kStop : kWarn);
                addText(text, fitText(bold, wide[i].first, w - 6), bold, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, c, DXFont::HCENTER, DXFont::VCENTER);
                hit(rc, wide[i].second, 0, wide[i].first);
            }
            bottom += h + gap;
        }
    }
    // Walk, Run, Fly
    {
        const S32 h = compact ? 30 : std::clamp(H / 8, 36, 64);
        const S32 w = (W - pad * 2 - gap * 2) / 3;
        const std::string kName[3] = { kvtr("WALK", "movement"), kvtr("RUN", "movement"), kvtr("FLY", "movement") };
        const std::string kTip[3] = { kvtr("Walking mode"), kvtr("Running mode"), kvtr("Flying mode") };
        const Action actions[3] = { A_WALK, A_RUN, A_FLY };
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect rc(pad + i * (w + gap), bottom + h, pad + i * (w + gap) + w, bottom);
            const bool lit = !sit && (i == 2 ? flying : (!flying && (i == 1) == running));
            const bool enabled = !sit && (i != 2 || flying || gAgent.canFly());
            const LLColor4 c = face(rc, lit, enabled, accent);
            const F32 icon = (F32)std::min(h - 8, w - 8);
            const S32 label_w = bold->getWidth(kName[i]);
            const bool worded = !compact && w >= (S32)icon + label_w + 18;
            const S32 mid = (rc.mTop + rc.mBottom) / 2;
            const F32 total = worded ? icon + 6.f + (F32)label_w : icon;
            const F32 left = (F32)(rc.mLeft + rc.mRight) / 2.f - total / 2.f;
            Pen pen = { left + icon / 2.f, (F32)mid, icon / 24.f, std::max(0.9f, icon / 24.f), c };
            drawModeIcon(i, pen);
            if (worded) { addText(text, kName[i], bold, (S32)(left + icon + 6.f), mid, c, DXFont::LEFT, DXFont::VCENTER); }
            if (enabled) { hit(rc, actions[i], 0, kTip[i]); }
        }
        bottom += h + gap;
    }
    // the directions: turn left, forward, turn right, up / step left, back, step right, down
    {
        const std::string names[D_COUNT] = { kvtr("Turn left"), flying ? kvtr("Fly forward") : (running ? kvtr("Run forward") : kvtr("Walk forward")),
                                             kvtr("Turn right"), flying ? kvtr("Fly up") : kvtr("Jump"),
                                             kvtr("Step left"), flying ? kvtr("Fly back") : (running ? kvtr("Run back") : kvtr("Walk back")),
                                             kvtr("Step right"), flying ? kvtr("Fly down") : kvtr("Crouch") };
        static const char* const kKeys[D_COUNT] = { "A / Left", "W / Up", "D / Right", "E", "Shift+A", "S / Down", "Shift+D", "C" };
        const S32 w = (W - pad * 2 - gap * 3) / 4;
        const S32 h = std::max(16, (top - bottom - gap) / 2);
        for (S32 d = 0; d < D_COUNT; ++d)
        {
            const S32 col = d % 4, row = d / 4;
            const LLRect rc(pad + col * (w + gap), top - row * (h + gap), pad + col * (w + gap) + w, top - row * (h + gap) - h);
            const LLColor4 c = face(rc, mActive[d], !sit, accent);
            // detail by the room there is: the icon, then the word, then the key
            const bool worded = !compact && h >= 24 + lh + 10 && bold->getWidth(names[d]) <= w - 6;
            const bool keyed = worded && h >= 30 + lh * 2 + 12 && sm->getWidth(kKeys[d]) <= w - 6;
            const S32 below = (worded ? lh + 4 : 0) + (keyed ? lh : 0);
            const F32 icon = (F32)std::max(10, std::min(w - 10, h - below - 10));
            const F32 size = std::min(icon, std::max(18.f, (F32)h * 0.45f));
            const F32 block = size + (F32)below;
            const F32 icon_top = (F32)(rc.mTop + rc.mBottom) / 2.f + block / 2.f;
            Pen pen = { (F32)(rc.mLeft + rc.mRight) / 2.f, icon_top - size / 2.f, size / 24.f, std::max(1.f, size / 18.f), c };
            drawDirIcon(d, pen);
            if (worded) { addText(text, names[d], bold, (rc.mLeft + rc.mRight) / 2, (S32)(icon_top - size) - 3, c, DXFont::HCENTER, DXFont::TOP); }
            if (keyed) { addText(text, kKeys[d], sm, (rc.mLeft + rc.mRight) / 2, (S32)(icon_top - size) - 5 - lh, mActive[d] ? kInk : kDim, DXFont::HCENTER, DXFont::TOP); }
            if (!sit) { hit(rc, A_DIR, d, names[d] + " (" + kKeys[d] + ")"); }
        }
    }

    flushText(text);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

bool KVMoveView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        LLFloater* floater = getParentByType<LLFloater>();
        auto press = [&](const char* name)
        {
            if (!floater) { return; }
            if (LLButton* b = floater->findChild<LLButton>(name)) { b->onCommit(); }
        };
        switch (h.action)
        {
        case A_DIR:
            if (gSavedSettings.getBOOL("KVMoveToggle")) { setDir(h.index, !mActive[h.index]); }
            else
            {
                releaseHeld();
                mHeld = h.index;
                setDir(h.index, true);
                gFocusMgr.setMouseCapture(this);
            }
            break;
        case A_WALK: press("mode_walk_btn"); break;
        case A_RUN: press("mode_run_btn"); break;
        // the classic Fly button toggles flight, so it is only pressed from the ground
        case A_FLY: if (!gAgent.getFlying()) { press("mode_fly_btn"); } break;
        case A_STAND: gAgent.standUp(); break;
        case A_STOP_FLY: gAgent.setFlying(false); break;
        case A_STOP: stopAll(); break;
        case A_MOMENTARY: stopAll(); gSavedSettings.setBOOL("KVMoveToggle", false); break;
        case A_TOGGLE: stopAll(); gSavedSettings.setBOOL("KVMoveToggle", true); break;
        case A_CAMERA: LLFloaterReg::showInstance("camera"); break;
        case A_DISP: kvui::nextWindowTheme(this); break;
        case A_SIZE:
            if (floater)
            {
                S32 index = 0;
                for (S32 i = 0; i < 4; ++i) { if (floater->getRect().getWidth() >= kSizes[i].width - 20) { index = i; } }
                const Size& next = kSizes[(index + 1) % 4];
                const S32 old_top = floater->getRect().mTop;
                floater->reshape(next.width, next.height);
                floater->translate(0, old_top - floater->getRect().mTop);
            }
            break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVMoveView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    // a quick second press is another press
    return handleMouseDown(x, y, mask);
}

bool KVMoveView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    releaseHeld();
    return true;
}

void KVMoveView::onMouseCaptureLost()
{
    if (mHeld >= 0)
    {
        setDir(mHeld, false);
        mHeld = -1;
    }
}

bool KVMoveView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVMoveView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVMoveView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (h.rect.pointInRect(x, y) && !h.tip.empty())
        {
            LLRect screen;
            localRectToScreen(h.rect, &screen);
            LLToolTip::Params params;
            params.message = h.tip;
            params.sticky_rect = screen;
            LLToolTipMgr::instance().show(params);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}
