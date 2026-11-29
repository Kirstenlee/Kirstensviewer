/**
 * @file kvanimpreview.cpp
 * @brief S24 Animation Preview: the body of the animation item window, one custom-drawn view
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

#include "kvanimpreview.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llinventory.h"
#include "llkeyframemotion.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpreviewanim.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llvoavatarself.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Animation Preview                                                    |
// |                                                                          |
// | The name, the description box, a timeline built from the animation's own |
// | ease in, hold and ease out, Play Locally and Play In World (each turns   |
// | into Stop while it plays, the other is locked), and the numbers of the   |
// | motion. Nothing is guessed: the timeline and the tiles read the motion.  |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVAnimView> r("kv_anim_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);

    enum HitKind { H_LOCAL = 1, H_WORLD, H_THEME };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVAnimView::Hit
{
    LLRect rect;
    S32 kind = 0;
};

// what the motion says about itself; ready is false while the animation is still loading
struct MotionInfo
{
    bool ready = false;
    F32 duration = 0.f;
    F32 easeIn = 0.f;
    F32 easeOut = 0.f;
    bool loop = false;
    S32 priority = 0;
    S32 joints = 0;
};

struct KVAnimView::Impl
{
    explicit Impl(KVAnimView& view) : v(view) {}

    KVAnimView& v;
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

    // play state read from the floater: 0 none, 1 local, 2 world
    S32 mode = 0;
    F64 startAt = 0.0;     // when the motion became active
    bool started = false;  // the motion is active
    LLUUID knownAsset;     // the motion last read, and what it said
    MotionInfo known;

    // ---- sizes, from the line height ----
    S32 pad() const { return 10; }
    S32 width() const { return 372; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 scopeHeight() const { return lh * 6 + 12; }
    S32 actionHeight() const { return lh * 2 + 18; }
    S32 tileHeight() const { return lh * 2 + 14; }
    S32 footHeight() const { return lh + 10; }
    S32 contentHeight() const
    {
        return pad() + headRow() * 2 + 8 + lh + 3 + fieldHeight() + 8 + scopeHeight() + 8 + actionHeight() + 10 + tileHeight() * 2 + 6 + 4 + footHeight();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& rc) const { return over(rc) && nowSec() - pressAt < (pressed ? 2.0 : 0.18); }
    void addHit(const LLRect& rc, S32 kind)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        hits.push_back(h);
    }

    LLPreviewAnim* floater() { return v.getParentByType<LLPreviewAnim>(); }
    const LLInventoryItem* item() { LLPreviewAnim* f = floater(); return f ? f->getItem() : nullptr; }
    MotionInfo motion(const LLInventoryItem* it);
    void button(const LLRect& rc, const std::string& title, const std::string& sub, bool world, bool live, bool enabled, S32 kind);
    void chip(const LLRect& rc, const std::string& label, bool filled);
    void drawTimeline(const LLRect& rc, const MotionInfo& mi);
    void tile(const LLRect& rc, const std::string& key, const std::string& value, const std::string& unit, const LLColor4& color);
    void syncDescription(S32 top, S32 left, S32 right);
    void press(const Hit& h);
};

KVAnimView::KVAnimView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVAnimView::~KVAnimView()
{
    delete mImpl;
}

S32 KVAnimView::desiredWidth()
{
    return mImpl->width();
}

S32 KVAnimView::desiredHeight()
{
    mImpl->lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight();
}

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

MotionInfo KVAnimView::Impl::motion(const LLInventoryItem* it)
{
    MotionInfo mi;
    if (!it || !isAgentAvatarValid()) { return mi; }
    const LLUUID asset = it->getAssetUUID();
    LLMotion* m = gAgentAvatarp->findMotion(asset);
    // the avatar drops motions that are not playing when it holds too many: ask for it back, and meanwhile keep showing
    // what was read from it, so a loaded animation never goes back to "loading"
    if (!m) { m = gAgentAvatarp->createMotion(asset); }
    if (!m || m->getDuration() <= 0.f) { return asset == knownAsset ? known : mi; }
    mi.ready = true;
    mi.duration = m->getDuration();
    mi.easeIn = m->getEaseInDuration();
    mi.easeOut = m->getEaseOutDuration();
    mi.loop = m->getLoop();
    mi.priority = (S32)m->getPriority();
    mi.joints = (S32)m->getNumJointMotions();
    knownAsset = asset;
    known = mi;
    return mi;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVAnimView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, bool world, bool live, bool enabled, S32 kind)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const LLColor4 tint = world ? kWarn : colA;
    const bool hov = enabled && over(rc);
    const bool down = hov && lit(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(rc, 8, down ? withAlpha(tint, 0.55f) : mix(kGlass, tint, hov ? 0.30f : (live ? 0.26f : 0.16f)), mix(kGlass, tint, hov ? 0.20f : 0.08f));
    outlineChamfer(rc, 8, withAlpha(tint, enabled ? (hov || live ? 1.f : 0.55f) : 0.2f));
    const S32 x = rc.mLeft + 10;
    addText(text, fitText(bold, title, rc.getWidth() - 18), bold, x, rc.mTop - 8, enabled ? (world ? kWarn : kText) : kMute, LLFontDX::LEFT, LLFontDX::TOP);
    addText(text, fitText(sm, sub, rc.getWidth() - 18), sm, x, rc.mBottom + 7, enabled ? kDim : kMute, LLFontDX::LEFT, LLFontDX::BOTTOM);
    if (enabled) { addHit(rc, kind); }
}

void KVAnimView::Impl::chip(const LLRect& rc, const std::string& label, bool filled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = over(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, filled || hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVAnimView::Impl::tile(const LLRect& rc, const std::string& key, const std::string& value, const std::string& unit, const LLColor4& color)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerif();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
    addText(text, fitText(sm, key, rc.getWidth() - 12), sm, rc.mLeft + 8, rc.mTop - 5, kMute, LLFontDX::LEFT, LLFontDX::TOP);
    addText(text, value, big, rc.mLeft + 8, rc.mBottom + 5, color, LLFontDX::LEFT, LLFontDX::BOTTOM);
    if (!unit.empty())
    {
        addText(text, unit, sm, rc.mLeft + 8 + big->getWidth(value) + 3, rc.mBottom + 6, kDim, LLFontDX::LEFT, LLFontDX::BOTTOM);
    }
}

// ease in, hold and ease out, drawn from the motion's own numbers, with a playhead while it plays
void KVAnimView::Impl::drawTimeline(const LLRect& rc, const MotionInfo& mi)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, kvtheme::themed(LLColor4(0.008f, 0.020f, 0.035f, 1.f)), true);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);

    const S32 padX = 14;
    const S32 left = rc.mLeft + padX, right = rc.mRight - padX;
    const S32 top = rc.mTop - (lh + 16);
    const S32 bottom = rc.mBottom + lh + 8;
    const S32 span_x = std::max(1, right - left);
    const S32 span_y = std::max(1, top - bottom);
    for (int i = 0; i <= 4; ++i)
    {
        const S32 gy = bottom + span_y * i / 4;
        dx_line_2d(left, gy, right, gy, LLColor4(1.f, 1.f, 1.f, 0.05f));
    }

    const bool world = mode == 2;
    const bool active = mode != 0;
    const LLColor4 acc = world ? kWarn : colA;

    std::string state = !mi.ready ? kvtr("LOADING MOTION") : (active ? (started ? (world ? kvtr("PLAYING - WORLD") : kvtr("PLAYING - LOCAL")) : kvtr("STARTING")) : kvtr("READY"));
    addText(text, state, sm, rc.mLeft + 8, rc.mTop - 6, active && mi.ready ? acc : kMute, LLFontDX::LEFT, LLFontDX::TOP);

    if (!mi.ready)
    {
        // a dashed baseline while the motion is fetched
        for (S32 x = left; x < right; x += 12) { dx_line_2d(x, bottom, std::min(x + 6, right), bottom, LLColor4(1.f, 1.f, 1.f, 0.18f)); }
        return;
    }

    // time ticks at the smallest round interval whose labels still have room between them, so a long loop reads as
    // clearly as a short one; unlabelled ticks mark the fifths where there is space
    {
        static const F32 kSteps[] = { 0.1f, 0.25f, 0.5f, 1.f, 2.f, 5.f, 10.f, 15.f, 30.f, 60.f, 120.f, 300.f, 600.f, 900.f, 1800.f, 3600.f };
        const bool minutes = mi.duration >= 90.f;
        const S32 label_w = sm->getWidth(minutes ? "00:00" : "00.00s") + 12;
        const S32 room = std::max(1, span_x / std::max(1, label_w));
        F32 step = kSteps[0];
        for (F32 candidate : kSteps)
        {
            step = candidate;
            if (mi.duration / candidate <= (F32)room) { break; }
        }
        // longer than the table covers
        while (mi.duration / step > (F32)room) { step *= 2.f; }

        const F32 minor = step / 5.f;
        if ((F32)span_x * minor / mi.duration >= 5.f)
        {
            const S32 count = (S32)(mi.duration / minor);
            for (S32 i = 0; i <= count; ++i)
            {
                const S32 x = left + (S32)((F32)span_x * (F32)i * minor / mi.duration);
                dx_line_2d(x, bottom, x, bottom - 2, LLColor4(1.f, 1.f, 1.f, 0.18f));
            }
        }
        const S32 count = (S32)(mi.duration / step + 1e-3f);
        for (S32 i = 0; i <= count; ++i)
        {
            const F32 t = (F32)i * step;
            const S32 x = left + (S32)((F32)span_x * t / mi.duration);
            dx_line_2d(x, bottom, x, bottom - 4, LLColor4(1.f, 1.f, 1.f, 0.35f));
            std::string label;
            if (minutes) { label = llformat("%d:%02d", (S32)t / 60, (S32)t % 60); }
            else if (step < 0.5f) { label = llformat("%.2fs", t); }
            else if (step < 1.f) { label = llformat("%.1fs", t); }
            else { label = llformat("%.0fs", t); }
            addText(text, label, sm, x, bottom - 6, kMute, LLFontDX::HCENTER, LLFontDX::TOP);
        }
    }

    // the envelope: 0 to 1 over the ease in, held, 1 to 0 over the ease out
    auto env = [&](F32 t)
    {
        F32 e = 1.f;
        if (mi.easeIn > 0.f && t < mi.easeIn) { e = t / mi.easeIn; }
        if (mi.easeOut > 0.f && t > mi.duration - mi.easeOut) { e = std::min(e, (mi.duration - t) / mi.easeOut); }
        return std::clamp(e, 0.f, 1.f);
    };
    const int N = 72;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gDX.begin(LLRender::TRIANGLE_STRIP);
    for (int i = 0; i <= N; ++i)
    {
        const F32 t = mi.duration * (F32)i / (F32)N;
        const F32 x = (F32)left + (F32)span_x * (F32)i / (F32)N;
        const F32 y = (F32)bottom + (F32)span_y * env(t);
        gDX.color4fv(withAlpha(acc, 0.38f).mV);
        gDX.vertex2f(x, y);
        gDX.color4fv(withAlpha(acc, 0.04f).mV);
        gDX.vertex2f(x, (F32)bottom);
    }
    gDX.end();
    gDX.begin(LLRender::LINE_STRIP);
    gDX.color4fv(withAlpha(acc, 0.95f).mV);
    for (int i = 0; i <= N; ++i)
    {
        const F32 t = mi.duration * (F32)i / (F32)N;
        gDX.vertex2f((F32)left + (F32)span_x * (F32)i / (F32)N, (F32)bottom + (F32)span_y * env(t));
    }
    gDX.end();

    // IN, HOLD and OUT, only when each part is wide enough to carry its name
    const S32 xi = left + (S32)((F32)span_x * mi.easeIn / mi.duration);
    const S32 xo = right - (S32)((F32)span_x * mi.easeOut / mi.duration);
    if (xi - left > sm->getWidth(kvtr("IN", "ease")) + 8) { addText(text, kvtr("IN", "ease"), sm, left + 4, top, kDim, LLFontDX::LEFT, LLFontDX::TOP); }
    if (xo - xi > sm->getWidth(kvtr("HOLD", "ease")) + 12) { addText(text, kvtr("HOLD", "ease"), sm, (xi + xo) / 2, top, kDim, LLFontDX::HCENTER, LLFontDX::TOP); }
    if (right - xo > sm->getWidth(kvtr("OUT", "ease")) + 8) { addText(text, kvtr("OUT", "ease"), sm, right - 4, top, kDim, LLFontDX::RIGHT, LLFontDX::TOP); }
    if (mi.loop) { addText(text, kvtr("LOOP"), sm, rc.mRight - 8, rc.mTop - 6, acc, LLFontDX::RIGHT, LLFontDX::TOP); }

    if (active && started)
    {
        F32 el = (F32)(nowSec() - startAt);
        if (mi.loop) { el = std::fmod(el, mi.duration); }
        el = std::min(el, mi.duration);
        const S32 px = left + (S32)((F32)span_x * el / mi.duration);
        dx_line_2d(px, top + 6, px, bottom, LLColor4(1.f, 1.f, 1.f, 0.95f));
        dx_line_2d(px + 1, top + 6, px + 1, bottom, LLColor4(1.f, 1.f, 1.f, 0.6f));
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4f(1.f, 1.f, 1.f, 1.f);
        gDX.vertex2f((F32)px - 4.f, (F32)top + 8.f);
        gDX.vertex2f((F32)px + 5.f, (F32)top + 8.f);
        gDX.vertex2f((F32)px + 0.5f, (F32)top + 1.f);
        gDX.end();
        addText(text, llformat("%.2f / %.2f s", el, mi.duration), sm, rc.mRight - (mi.loop ? std::max(48, sm->getWidth(kvtr("LOOP")) + 18) : 8), rc.mTop - 6, kText, LLFontDX::RIGHT, LLFontDX::TOP);
    }
}

// the description box is a real text box, placed by the view
void KVAnimView::Impl::syncDescription(S32 top, S32 left, S32 right)
{
    LLFloater* fl = v.getParentByType<LLFloater>();
    LLLineEditor* desc = fl ? fl->findChild<LLLineEditor>("desc") : nullptr;
    if (!desc) { return; }
    LLRect rc(left, top, right, top - fieldHeight());
    rc.translate(v.getRect().mLeft, v.getRect().mBottom);
    if (!(desc->getRect() == rc)) { desc->setShape(rc); }
    if (!desc->getVisible()) { desc->setVisible(true); }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVAnimView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    themeColors(theme, m.colA, m.colB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    LLFontDX* big = LLFontDX::getFontSansSerif();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));

    const LLInventoryItem* it = m.item();
    const MotionInfo mi = m.motion(it);

    // the play state lives in the floater's two hidden buttons, as in the classic window
    LLPreviewAnim* fl = m.floater();
    LLButton* inworld = fl ? fl->findChild<LLButton>("Inworld") : nullptr;
    LLButton* locally = fl ? fl->findChild<LLButton>("Locally") : nullptr;
    const bool world_on = inworld && inworld->getToggleState();
    const bool local_on = locally && locally->getToggleState();
    const S32 new_mode = world_on ? 2 : (local_on ? 1 : 0);
    if (new_mode != m.mode)
    {
        m.mode = new_mode;
        m.started = false;
    }
    if (m.mode != 0 && !m.started && it && isAgentAvatarValid() && gAgentAvatarp->isMotionActive(it->getAssetUUID()))
    {
        m.started = true;
        m.startAt = nowSec();
    }
    const bool can_world = inworld && inworld->getEnabled() && mi.ready;
    const bool can_local = locally && locally->getEnabled() && mi.ready;

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    S32 y = m.H - m.pad();
    const S32 pad = m.pad();

    // ---- header: the S24 mark, the type chip, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("ANIMATION"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dispRect(m.W - pad - dw, y - 2, m.W - pad, y - h + 2);
        m.chip(dispRect, disp, false);
        m.addHit(dispRect, H_THEME);
        const std::string type = kvtr("ANIMATION");
        const S32 tw = sm->getWidth(type) + 16;
        const LLRect typeRect(m.W - pad - dw - 8 - tw, y - 2, m.W - pad - dw - 8, y - h + 2);
        m.chip(typeRect, type, true);
        y -= h;
    }
    // ---- the name ----
    {
        const S32 h = m.headRow();
        const std::string name = it ? it->getName() : kvtr("Animation");
        addText(m.text, fitText(big, name, m.W - pad * 2), big, pad, y - h / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        y -= h + 8;
    }
    // ---- description ----
    addText(m.text, kvtr("DESCRIPTION"), sm, pad, y, kMute, LLFontDX::LEFT, LLFontDX::TOP);
    y -= m.lh + 3;
    m.syncDescription(y, pad, m.W - pad);
    y -= m.fieldHeight() + 8;

    // ---- timeline ----
    m.drawTimeline(LLRect(pad, y, m.W - pad, y - m.scopeHeight()), mi);
    y -= m.scopeHeight() + 8;

    // ---- play buttons ----
    {
        const S32 h = m.actionHeight();
        const S32 half = (m.W - pad * 2 - 8) / 2;
        m.button(LLRect(pad, y, pad + half, y - h), local_on ? kvtr("STOP") : kvtr("PLAY LOCALLY"), local_on ? kvtr("Playing on you only") : kvtr("Only you can see it"), false, local_on, local_on || can_local, H_LOCAL);
        m.button(LLRect(pad + half + 8, y, m.W - pad, y - h), world_on ? kvtr("STOP") : kvtr("PLAY IN WORLD"), world_on ? kvtr("Visible to everyone nearby") : kvtr("Other people can see it"), true, world_on, world_on || can_world, H_WORLD);
        y -= h + 10;
    }

    // ---- the numbers of the motion ----
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_line_2d(pad, y + 5, m.W - pad, y + 5, LLColor4(1.f, 1.f, 1.f, 0.10f));
    {
        const S32 th = m.tileHeight();
        const S32 gap = 6;
        const S32 tw = (m.W - pad * 2 - gap * 2) / 3;
        auto cell = [&](S32 col, S32 row) { return LLRect(pad + col * (tw + gap), y - row * (th + gap), pad + col * (tw + gap) + tw, y - row * (th + gap) - th); };
        const std::string none = "--";
        m.tile(cell(0, 0), kvtr("PRIORITY"), mi.ready ? llformat("P%d", mi.priority) : none, "", mi.ready && mi.priority >= 3 ? kWarn : (mi.ready ? kText : kMute));
        m.tile(cell(1, 0), kvtr("DURATION"), mi.ready ? llformat("%.2f", mi.duration) : none, mi.ready ? "s" : "", mi.ready ? kText : kMute);
        m.tile(cell(2, 0), kvtr("JOINTS"), mi.ready ? llformat("%d", mi.joints) : none, "", mi.ready ? kText : kMute);
        m.tile(cell(0, 1), kvtr("EASE IN"), mi.ready ? llformat("%.2f", mi.easeIn) : none, mi.ready ? "s" : "", mi.ready ? kText : kMute);
        m.tile(cell(1, 1), kvtr("EASE OUT"), mi.ready ? llformat("%.2f", mi.easeOut) : none, mi.ready ? "s" : "", mi.ready ? kText : kMute);
        m.tile(cell(2, 1), kvtr("LOOP"), mi.ready ? (mi.loop ? kvtr("YES") : kvtr("NO")) : none, "", mi.ready && mi.loop ? kGood : (mi.ready ? kText : kMute));
        y -= th * 2 + gap + 4;
    }

    // ---- state line ----
    {
        const S32 h = m.footHeight();
        dx_line_2d(0, y, m.W, y, LLColor4(1.f, 1.f, 1.f, 0.10f));
        std::string line;
        LLColor4 dot = kGood;
        if (!mi.ready) { line = kvtr("Fetching the animation, play unlocks when it is ready"); dot = kWarn; }
        else if (world_on) { line = kvtr("Everyone nearby can see this animation"); dot = kWarn; }
        else if (local_on) { line = kvtr("Only you can see this animation"); dot = m.colA; }
        else { line = kvtr("Motion loaded"); }
        fillCircle(pad + 4.f, (F32)(y - h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, y - h / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVAnimView::Impl::press(const Hit& h)
{
    LLPreviewAnim* fl = floater();
    switch (h.kind)
    {
    case H_LOCAL: if (fl) { fl->play(LLSD("Locally")); } break;
    case H_WORLD: if (fl) { fl->play(LLSD("Inworld")); } break;
    case H_THEME:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    default: break;
    }
}

bool KVAnimView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // a click elsewhere in the window lets go of the description box, so that keys go back to the world
    if (LLFloater* fl = getParentByType<LLFloater>())
    {
        LLView* desc = fl->findChild<LLView>("desc");
        if (desc && gFocusMgr.childHasKeyboardFocus(desc)) { gFocusMgr.setKeyboardFocus(nullptr); }
        else if (desc && gFocusMgr.getKeyboardFocus() == dynamic_cast<LLUICtrl*>(desc)) { gFocusMgr.setKeyboardFocus(nullptr); }
    }
    Impl& m = *mImpl;
    m.pressed = true;
    m.pressAt = nowSec();
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVAnimView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVAnimView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVAnimView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
