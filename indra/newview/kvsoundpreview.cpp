/**
 * @file kvsoundpreview.cpp
 * @brief S24 Sound Preview: the body of the sound item window, one custom-drawn view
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

#include "kvsoundpreview.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llaudioengine.h"
#include "llavatarnamecache.h"
#include "llclipboard.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpreviewsound.h"
#include "lltimer.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Sound Preview                                                        |
// |                                                                          |
// | The name, the description box, a scope that runs while the sound plays,  |
// | Play Locally and Play In World, and the details: length, asset, creator   |
// | and rights. The bars of the scope are a picture of this sound's own      |
// | signature (taken from its asset id) moving to the clock; they are not a  |
// | measurement of the audio.                                                 |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVSoundView> r("kv_sound_view");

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
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);

    enum HitKind { H_LOCAL = 1, H_WORLD, H_THEME, H_COPY };
    enum Mode { M_IDLE = -1, M_LOCAL = 0, M_WORLD = 1 };

    const S32 kBars = 40;
    // the decoded sounds the viewer plays are 44.1 kHz mono 16 bit, so two bytes a sample
    const F64 kBytesPerSecond = 88200.0;
    const F64 kUnknownLengthShown = 3.0;
    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVSoundView::Hit
{
    LLRect rect;
    S32 kind = 0;
};

struct KVSoundView::Impl
{
    explicit Impl(KVSoundView& view) : v(view) {}

    KVSoundView& v;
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

    S32 mode = M_IDLE;
    F64 startAt = 0.0;
    F64 copiedAt = -10.0;
    LLRect descRect;

    // ---- sizes, from the line height ----
    S32 pad() const { return 10; }
    S32 width() const { return 372; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 scopeHeight() const { return lh * 5 + 8; }
    S32 actionHeight() const { return lh * 2 + 18; }
    S32 metaRow() const { return lh + 8; }
    S32 footHeight() const { return lh + 10; }
    S32 contentHeight() const
    {
        return pad() + headRow() * 2 + 8 + lh + 3 + fieldHeight() + 8 + scopeHeight() + 8 + actionHeight() + 10 + metaRow() * 4 + 4 + footHeight();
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

    LLPreviewSound* floater() { return v.getParentByType<LLPreviewSound>(); }
    const LLInventoryItem* item() { LLPreviewSound* f = floater(); return f ? f->getItem() : nullptr; }
    // seconds, or a negative number while the engine has not loaded the sound yet
    F64 lengthSeconds(const LLInventoryItem* it);
    bool audioReady() const { return gAudiop != nullptr; }
    bool playing(F64 len) const;
    void button(const LLRect& rc, const std::string& title, const std::string& sub, bool world, bool live, bool enabled, S32 kind);
    void chip(const LLRect& rc, const std::string& label, bool filled);
    void drawScope(const LLRect& rc, const LLInventoryItem* it, F64 len);
    void row(S32 y, const std::string& key, const std::string& value, bool mono);
    void syncDescription(S32 top, S32 left, S32 right);
    void press(const Hit& h);
};

KVSoundView::KVSoundView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVSoundView::~KVSoundView()
{
    delete mImpl;
}

S32 KVSoundView::desiredWidth()
{
    return mImpl->width();
}

S32 KVSoundView::desiredHeight()
{
    mImpl->lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight();
}

void KVSoundView::played(S32 mode)
{
    mImpl->mode = mode == 1 ? M_WORLD : M_LOCAL;
    mImpl->startAt = nowSec();
}

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

F64 KVSoundView::Impl::lengthSeconds(const LLInventoryItem* it)
{
    if (!it || !gAudiop) { return -1.0; }
    LLAudioData* data = gAudiop->getAudioData(it->getAssetUUID());
    LLAudioBuffer* buf = data ? data->getBuffer() : nullptr;
    if (!buf) { return -1.0; }
    const U32 bytes = buf->getLength();
    return bytes > 0 ? (F64)bytes / kBytesPerSecond : -1.0;
}

bool KVSoundView::Impl::playing(F64 len) const
{
    if (mode == M_IDLE) { return false; }
    const F64 elapsed = nowSec() - startAt;
    return elapsed < (len > 0.0 ? len + 0.15 : kUnknownLengthShown);
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVSoundView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, bool world, bool live, bool enabled, S32 kind)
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

void KVSoundView::Impl::chip(const LLRect& rc, const std::string& label, bool filled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = over(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, filled || hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// the bars follow the sound's own signature, taken from its asset id, and a clock; a picture, not a measurement
void KVSoundView::Impl::drawScope(const LLRect& rc, const LLInventoryItem* it, F64 len)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, kvtheme::themed(LLColor4(0.008f, 0.020f, 0.035f, 1.f)), true);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
    for (int i = 1; i < 4; ++i)
    {
        const S32 gy = rc.mBottom + rc.getHeight() * i / 4;
        dx_line_2d(rc.mLeft + 1, gy, rc.mRight - 1, gy, LLColor4(1.f, 1.f, 1.f, 0.05f));
    }

    const bool on = playing(len);
    const F64 elapsed = on ? nowSec() - startAt : 0.0;
    const F64 span = len > 0.0 ? len : kUnknownLengthShown;
    const F32 prog = on ? (F32)std::min(elapsed / span, 1.0) : 0.f;

    U8 sig[16] = {};
    if (it) { memcpy(sig, it->getAssetUUID().mData, 16); }

    const S32 inner = 6;
    const F32 gap = 2.f;
    const F32 bw = ((F32)rc.getWidth() - 2.f * inner - gap * (kBars - 1)) / (F32)kBars;
    const F32 top = (F32)rc.mTop - (F32)(lh + 12);
    const F32 base = (F32)rc.mBottom + 5.f;
    const F32 full = std::max(4.f, top - base);
    for (int i = 0; i < kBars; ++i)
    {
        const F32 shape = 0.30f + 0.70f * (F32)sig[i % 16] / 255.f;
        F32 amp = 0.05f;
        if (on)
        {
            const F32 env = std::pow(std::sin(3.14159f * std::min(1.f, (F32)(elapsed / span))), 0.6f);
            const F32 flick = std::fabs(std::sin((F32)i * 0.7f + (F32)elapsed * 9.f) * std::cos((F32)i * 0.23f - (F32)elapsed * 5.f));
            amp = shape * (0.30f + 0.70f * flick) * env;
            if ((F32)i / (F32)kBars > prog + 0.02f) { amp *= 0.18f; }
        }
        const F32 hgt = std::max(2.f, amp * full);
        const F32 x0 = (F32)rc.mLeft + inner + (F32)i * (bw + gap);
        LLColor4 c = LLColor4(1.f, 1.f, 1.f, 0.12f);
        if (on) { c = ((F32)i / (F32)kBars <= prog) ? (mode == M_WORLD ? kWarn : colA) : withAlpha(mode == M_WORLD ? kWarn : colA, 0.40f); }
        dx_rect_2d(LLRect((S32)x0, (S32)(base + hgt), (S32)(x0 + bw), (S32)base), c, true);
    }

    const bool live_mode = on && mode == M_WORLD;
    std::string state = on ? (live_mode ? kvtr("PLAYING - WORLD") : kvtr("PLAYING - LOCAL")) : (audioReady() ? kvtr("READY") : kvtr("UNAVAILABLE"));
    addText(text, state, sm, rc.mLeft + 8, rc.mTop - 6, on ? (live_mode ? kWarn : colA) : kMute, LLFontDX::LEFT, LLFontDX::TOP);
    if (on)
    {
        addText(text, llformat("%.1f / %s s", std::min(elapsed, span), len > 0.0 ? llformat("%.1f", len).c_str() : "--"), sm, rc.mRight - 8, rc.mTop - 6, kText, LLFontDX::RIGHT, LLFontDX::TOP);
    }
    else if (!audioReady())
    {
        addText(text, kvtr("AUDIO ENGINE OFF"), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
}

void KVSoundView::Impl::row(S32 y, const std::string& key, const std::string& value, bool mono)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 mid = y - metaRow() / 2;
    addText(text, fitText(sm, key, 58), sm, pad(), mid, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
    addText(text, fitText(sm, value, W - pad() * 2 - 150), sm, pad() + 62, mid, mono ? kDim : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
}

// the description box is a real text box, placed by the view
void KVSoundView::Impl::syncDescription(S32 top, S32 left, S32 right)
{
    LLLineEditor* desc = v.getParentByType<LLFloater>() ? v.getParentByType<LLFloater>()->findChild<LLLineEditor>("desc") : nullptr;
    if (!desc) { return; }
    LLRect rc(left, top, right, top - fieldHeight());
    descRect = rc;
    rc.translate(v.getRect().mLeft, v.getRect().mBottom);
    if (!(desc->getRect() == rc)) { desc->setShape(rc); }
    if (!desc->getVisible()) { desc->setVisible(true); }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVSoundView::draw()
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
    const F64 len = m.lengthSeconds(it);
    if (m.mode != M_IDLE && !m.playing(len)) { m.mode = M_IDLE; }
    const bool on = m.mode != M_IDLE;

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    S32 y = m.H - m.pad();
    const S32 pad = m.pad();

    // ---- header: the S24 mark, the type chip, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("SOUND"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dispRect(m.W - pad - dw, y - 2, m.W - pad, y - h + 2);
        m.chip(dispRect, disp, false);
        m.addHit(dispRect, H_THEME);
        const S32 tw = std::max(56, sm->getWidth(kvtr("SOUND")) + 16);
        const LLRect typeRect(m.W - pad - dw - 8 - tw, y - 2, m.W - pad - dw - 8, y - h + 2);
        m.chip(typeRect, kvtr("SOUND"), true);
        y -= h;
    }
    // ---- the name ----
    {
        const S32 h = m.headRow();
        const std::string name = it ? it->getName() : kvtr("Sound");
        addText(m.text, fitText(big, name, m.W - pad * 2), big, pad, y - h / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        y -= h + 8;
    }
    // ---- description ----
    addText(m.text, kvtr("DESCRIPTION"), sm, pad, y, kMute, LLFontDX::LEFT, LLFontDX::TOP);
    y -= m.lh + 3;
    m.syncDescription(y, pad, m.W - pad);
    y -= m.fieldHeight() + 8;

    // ---- scope ----
    const LLRect scope(pad, y, m.W - pad, y - m.scopeHeight());
    m.drawScope(scope, it, len);
    y -= m.scopeHeight() + 8;

    // ---- play buttons ----
    {
        const S32 h = m.actionHeight();
        const S32 half = (m.W - pad * 2 - 8) / 2;
        const bool audio = m.audioReady();
        m.button(LLRect(pad, y, pad + half, y - h), kvtr("PLAY LOCALLY"), kvtr("Only you hear it"), false, on && m.mode == M_LOCAL, audio, H_LOCAL);
        m.button(LLRect(pad + half + 8, y, m.W - pad, y - h), kvtr("PLAY IN WORLD"), kvtr("Everyone nearby hears it"), true, on && m.mode == M_WORLD, audio, H_WORLD);
        y -= h + 10;
    }

    // ---- the details ----
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_line_2d(pad, y + 5, m.W - pad, y + 5, LLColor4(1.f, 1.f, 1.f, 0.10f));
    {
        const std::string lenText = len > 0.0 ? llformat("%.1f s", len) : kvtr("known after the first play");
        m.row(y, kvtr("LENGTH"), lenText, false);
        y -= m.metaRow();

        const std::string asset = it ? it->getAssetUUID().asString() : std::string();
        m.row(y, kvtr("ASSET"), asset, true);
        const LLRect cp(m.W - pad - 56, y - 3, m.W - pad, y - m.metaRow() + 3);
        const bool copied = nowSec() - m.copiedAt < 1.2;
        m.chip(cp, copied ? kvtr("COPIED") : kvtr("COPY"), copied);
        m.addHit(cp, H_COPY);
        y -= m.metaRow();

        std::string creator = "...";
        if (it)
        {
            LLAvatarName av;
            if (LLAvatarNameCache::get(it->getCreatorUUID(), &av)) { creator = av.getCompleteName(); }
        }
        m.row(y, kvtr("CREATOR"), creator, false);
        y -= m.metaRow();

        // rights of this account on the item
        m.row(y, kvtr("RIGHTS"), std::string(), false);
        if (it)
        {
            const LLPermissions& perms = it->getPermissions();
            const bool can[3] = { perms.allowCopyBy(gAgent.getID()), perms.allowModifyBy(gAgent.getID()), perms.allowOperationBy(PERM_TRANSFER, gAgent.getID()) };
            const std::string names[3] = { kvtr("COPY", "permission"), kvtr("MOD", "permission"), kvtr("TRANS", "permission") };
            S32 x = pad + 62;
            const S32 mid = y - m.metaRow() / 2;
            for (int i = 0; i < 3; ++i)
            {
                const S32 w = sm->getWidth(names[i]) + 12;
                const LLRect pr(x, mid + m.lh / 2 + 2, x + w, mid - m.lh / 2 - 2);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(pr, can[i] ? withAlpha(kGood, 0.12f) : LLColor4(1.f, 1.f, 1.f, 0.03f), true);
                dx_rect_2d(pr, can[i] ? withAlpha(kGood, 0.5f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
                addText(m.text, names[i], sm, (pr.mLeft + pr.mRight) / 2, mid, can[i] ? kGood : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                x += w + 4;
            }
        }
        y -= m.metaRow() + 4;
    }

    // ---- state line ----
    {
        const S32 h = m.footHeight();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, y, m.W, y, LLColor4(1.f, 1.f, 1.f, 0.10f));
        std::string line;
        LLColor4 dot = kGood;
        if (!m.audioReady()) { line = kvtr("Audio engine is off. Turn sound on in Preferences."); dot = kBad; }
        else if (on) { line = m.mode == M_WORLD ? kvtr("Triggered for everyone nearby") : kvtr("Playing on your machine only"); dot = m.mode == M_WORLD ? kWarn : m.colA; }
        else
        {
            LLAudioData* data = it ? gAudiop->getAudioData(it->getAssetUUID()) : nullptr;
            line = (data && (data->hasDecodedData() || data->hasLocalData())) ? kvtr("Audio engine ready, sound cached") : kvtr("Audio engine ready, loads on first play");
        }
        fillCircle(pad + 4.f, (F32)(y - h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, y - h / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVSoundView::Impl::press(const Hit& h)
{
    LLPreviewSound* fl = floater();
    switch (h.kind)
    {
    case H_LOCAL: if (fl) { fl->playLocal(); } break;
    case H_WORLD: if (fl) { fl->playWorld(); } break;
    case H_THEME:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    case H_COPY:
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

bool KVSoundView::handleMouseDown(S32 x, S32 y, MASK mask)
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

bool KVSoundView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVSoundView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return LLView::handleHover(x, y, mask) || true;
}

void KVSoundView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
