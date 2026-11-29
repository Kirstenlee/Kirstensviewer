/**
 * @file kvtuneup.cpp
 * @brief S24 Tune-Up: a frame rate check with changes you can try, and what things cost to draw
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
#include "kvlang.h"

#include "kvtuneup.h"

#include "DXRender2DUtils.h"
#include "dxpipeline.h"
#include "kvblackbox.h"
#include "kvuidraw.h"
#include "krlvname.h" // KRLV_TOUCHPOINT: @shownames / @shownearby avatar names in the nearby cost list
#include "llagent.h"
#include "llappearancemgr.h"
#include "llfloaterkvprefs.h"
#include "llfloaterreg.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llmutelist.h"
#include "llviewerobjectlist.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerjointattachment.h"
#include "llviewerwindow.h"
#include "llvoavatar.h"
#include "llvoavatarself.h"
#include "llwindow.h"
#include "llworld.h"
#include "pipeline.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Tune-Up                                                              |
// |                                                                          |
// | The check reads KVblackbox for a few seconds (switching it on for that   |
// | time if it was off) and asks one question first: is the graphics card    |
// | busy for nearly the whole frame? A change is tried by measuring, making  |
// | it, letting the scene settle and measuring again.                        |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);

    const F64 CHECK_SECONDS = 5.0;
    const F64 SAMPLE_SECONDS = 3.0;
    const F64 SETTLE_SECONDS = 3.0;
    const F32 GPU_LIMIT_SHARE = 0.85f;   // the card is the limit when it is busy this much of the frame

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }
    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }

    F32 median(std::vector<F32>& v)
    {
        if (v.empty()) { return -1.f; }
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return v[v.size() / 2];
    }

    // one measurement: the frames drawn since it started, read back from the flight recorder
    struct Meter
    {
        bool running = false;
        bool owned = false;      // we switched the recorder on
        F64 start = 0.0;
        U32 first_frame = 0;
        F32 wall = -1.f;
        F32 gpu = -1.f;

        void begin()
        {
            if (!KVBlackbox::active()) { KVBlackbox::setEnabled(true); owned = true; }
            running = true;
            start = nowSec();
            first_frame = LLFrameTimer::getFrameCount();
        }
        void release()
        {
            if (owned && !gSavedSettings.getBOOL("KVBlackboxEnabled")) { KVBlackbox::setEnabled(false); }
            owned = false;
            running = false;
        }
        bool done(F64 seconds)
        {
            if (!running || nowSec() - start < seconds) { return false; }
            std::vector<KVBlackboxSample> samples;
            const U32 frames = LLFrameTimer::getFrameCount() - first_frame;
            KVBlackbox::graph(samples, frames > 5 ? frames - 3 : frames);
            std::vector<F32> walls, gpus;
            for (const KVBlackboxSample& s : samples)
            {
                if (s.wall_ms > 0.f) { walls.push_back(s.wall_ms); }
                if (s.gpu_ms >= 0.f) { gpus.push_back(s.gpu_ms); }
            }
            wall = median(walls);
            gpu = median(gpus);
            release();
            return true;
        }
        F32 fps() const { return wall > 0.f ? 1000.f / wall : 0.f; }
    };

    struct Suggestion
    {
        std::string title;
        std::string loss;
        std::string setting;
        LLSD before;
        LLSD after;
        bool kept = false;
        bool tried = false;
        F32 fps_before = 0.f;
        F32 fps_after = 0.f;
    };

    void applySetting(const std::string& name, const LLSD& value)
    {
        if (LLControlVariable* c = gSavedSettings.getControl(name))
        {
            c->setValue(value);
            if (name == "RenderAvatarMaxNonImpostors") { LLVOAvatar::updateImpostorRendering((U32)value.asInteger()); }
        }
    }

    // the changes worth offering for the limit found, from the settings as they are now; three at most
    std::vector<Suggestion> suggestionsFor(bool gpu_limit)
    {
        std::vector<Suggestion> out;
        auto add = [&](const std::string& title, const std::string& loss, const char* setting, const LLSD& after)
        {
            if (out.size() >= 3) { return; }
            for (const Suggestion& s : out) { if (s.setting == setting) { return; } }
            Suggestion s;
            s.title = title;
            s.loss = loss;
            s.setting = setting;
            s.before = gSavedSettings.getLLSD(setting);
            s.after = after;
            out.push_back(s);
        };
        const S32 shadows = gSavedSettings.getS32("RenderShadowDetail");
        const F32 far_clip = gSavedSettings.getF32("RenderFarClip");
        const F32 nearer = std::max(64.f, (F32)(((S32)(far_clip * 0.625f) / 16) * 16));
        const U32 full_avatars = gSavedSettings.getU32("RenderAvatarMaxNonImpostors");
        const F32 lod = gSavedSettings.getF32("RenderVolumeLODFactor");
        auto add_shadows = [&]()
        {
            if (shadows >= 2) { add(kvtr("Shadows: sun and moon only"), kvtr("Lamps stop casting shadows."), "RenderShadowDetail", LLSD(1)); }
            else if (shadows == 1) { add(kvtr("Shadows off"), kvtr("Nothing casts a shadow."), "RenderShadowDetail", LLSD(0)); }
        };
        auto add_distance = [&]()
        {
            if (far_clip > 96.f) { add(kvtrf("Draw distance [FROM] m to [TO] m", { { "[FROM]", llformat("%d", (S32)far_clip) }, { "[TO]", llformat("%d", (S32)nearer) } }), kvtr("Far scenery disappears sooner."), "RenderFarClip", LLSD((F64)nearer)); }
        };
        if (gpu_limit)
        {
            add_shadows();
            if (gSavedSettings.getBOOL("RenderScreenSpaceReflections")) { add(kvtr("Screen-space reflections off"), kvtr("Water and shiny floors reflect less."), "RenderScreenSpaceReflections", LLSD(false)); }
            if (gSavedSettings.getBOOL("RenderDepthOfField")) { add(kvtr("Depth of field off"), kvtr("The background is no longer blurred."), "RenderDepthOfField", LLSD(false)); }
            if (gSavedSettings.getBOOL("RenderDeferredSSAO")) { add(kvtr("Ambient occlusion off"), kvtr("Corners and creases look flatter."), "RenderDeferredSSAO", LLSD(false)); }
            add_distance();
        }
        else
        {
            add_distance();
            if (full_avatars == 0 || full_avatars > 12) { add(kvtr("Fully draw 12 nearest avatars"), kvtr("Others become flat stand-ins."), "RenderAvatarMaxNonImpostors", LLSD(12)); }
            else if (full_avatars > 6) { add(kvtr("Fully draw 6 nearest avatars"), kvtr("Others become flat stand-ins."), "RenderAvatarMaxNonImpostors", LLSD(6)); }
            if (lod > 1.25f) { add(kvtr("Object detail one step down"), kvtr("Distant shapes look rougher."), "RenderVolumeLODFactor", LLSD((F64)std::max(1.f, lod - 1.f))); }
            add_shadows();
        }
        return out;
    }

    struct Cost
    {
        LLUUID id;
        std::string name;
        F32 ms = 0.f;
        bool self = false;
        S32 mute = 0;
    };
}

class KVTuneUpView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    enum Tab { T_TUNE, T_AVATARS, T_ATTACHMENTS, T_HUDS, T_COUNT };
    enum Stage { S_IDLE, S_CHECKING, S_RESULT };
    enum Verdict { V_GPU, V_CPU, V_CAPPED, V_FAST, V_UNKNOWN };
    enum Trial { R_NONE, R_BASE, R_SETTLE, R_AFTER, R_DONE };
    enum Action { A_DISP = 1, A_TAB, A_CHECK, A_CANCEL, A_TRY, A_KEEP, A_UNDO, A_SETTINGS, A_DETACH, A_HIDE, A_ALWAYS, A_EXCEPTIONS, A_LIMIT_OFF };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // the window is closing: a change still on trial goes back, and the recorder is released
    void abandon()
    {
        dropTrial();
        mMeter.release();
        if (mStage == S_CHECKING) { mStage = S_IDLE; }
    }

protected:
    friend class LLUICtrlFactory;
    KVTuneUpView(const Params& p) : LLView(p) {}

private:
    struct Hit { LLRect rect; S32 action = 0; S32 index = 0; };

    S32 mTab = T_TUNE;
    Stage mStage = S_IDLE;
    Verdict mVerdict = V_UNKNOWN;
    Meter mMeter;
    F32 mFps = 0.f, mWall = 0.f, mGpu = 0.f;
    S32 mRefresh = 0;
    std::vector<Suggestion> mSuggestions;
    Trial mTrial = R_NONE;
    S32 mTrialIndex = -1;
    F64 mSettleStart = 0.0;
    std::vector<Cost> mCosts;
    F64 mCostTime = 0.0;
    S32 mScroll = 0;
    std::vector<Hit> mHits;
    S32 mMouseX = -1, mMouseY = -1;
    bool mInside = false;
    kvui::TextList mText;

    bool over(const LLRect& rc) const { return mInside && rc.pointInRect(mMouseX, mMouseY); }
    void addHit(const LLRect& rc, S32 action, S32 index = 0)
    {
        Hit h;
        h.rect = rc;
        h.action = action;
        h.index = index;
        mHits.push_back(h);
    }
    void step();
    void finishCheck();
    void dropTrial();
    void gatherCosts();
    void chip(const LLRect& rc, const std::string& label, bool on, bool enabled, S32 action, S32 index = 0);
    void button(S32 left, S32 top, const std::string& label, bool enabled, S32 action, S32 index = 0);
    void card(const LLRect& rc);
    void drawTune(const LLRect& area);
    void drawCosts(const LLRect& area);
};

static LLDefaultChildRegistry::Register<KVTuneUpView> r("kv_tuneup_view");

void KVTuneUpView::finishCheck()
{
    mWall = mMeter.wall;
    mGpu = mMeter.gpu;
    mFps = mMeter.fps();
    mRefresh = gViewerWindow->getWindow()->getRefreshRate();
    const bool at_screen_rate = mRefresh > 0 && mFps >= (F32)mRefresh * 0.95f;
    if (mWall <= 0.f) { mVerdict = V_UNKNOWN; }
    else if (at_screen_rate) { mVerdict = gSavedSettings.getBOOL("RenderVSyncEnable") ? V_CAPPED : V_FAST; }
    else if (mGpu < 0.f) { mVerdict = V_UNKNOWN; }
    else { mVerdict = mGpu >= mWall * GPU_LIMIT_SHARE ? V_GPU : V_CPU; }
    // changes already kept stay listed so that they can still be undone
    std::vector<Suggestion> next;
    for (const Suggestion& s : mSuggestions) { if (s.kept) { next.push_back(s); } }
    if (mVerdict == V_GPU || mVerdict == V_CPU)
    {
        for (const Suggestion& s : suggestionsFor(mVerdict == V_GPU))
        {
            bool listed = false;
            for (const Suggestion& k : next) { if (k.setting == s.setting) { listed = true; } }
            if (!listed) { next.push_back(s); }
        }
    }
    mSuggestions = next;
    mStage = S_RESULT;
}

void KVTuneUpView::dropTrial()
{
    if (mTrial != R_NONE && mTrialIndex >= 0 && mTrialIndex < (S32)mSuggestions.size())
    {
        Suggestion& s = mSuggestions[mTrialIndex];
        // only what was really applied is put back
        if (mTrial != R_BASE) { applySetting(s.setting, s.before); }
        s.tried = false;
    }
    if (mTrial == R_BASE || mTrial == R_AFTER) { mMeter.release(); }
    mTrial = R_NONE;
    mTrialIndex = -1;
}

void KVTuneUpView::step()
{
    if (mStage == S_CHECKING && mMeter.done(CHECK_SECONDS)) { finishCheck(); }
    if (mTrialIndex < 0 || mTrialIndex >= (S32)mSuggestions.size()) { return; }
    Suggestion& s = mSuggestions[mTrialIndex];
    if (mTrial == R_BASE && mMeter.done(SAMPLE_SECONDS))
    {
        s.fps_before = mMeter.fps();
        applySetting(s.setting, s.after);
        mSettleStart = nowSec();
        mTrial = R_SETTLE;
    }
    else if (mTrial == R_SETTLE && nowSec() - mSettleStart >= SETTLE_SECONDS)
    {
        mMeter.begin();
        mTrial = R_AFTER;
    }
    else if (mTrial == R_AFTER && mMeter.done(SAMPLE_SECONDS))
    {
        s.fps_after = mMeter.fps();
        s.tried = true;
        mTrial = R_DONE;
    }
}

void KVTuneUpView::gatherCosts()
{
    mCosts.clear();
    if (!isAgentAvatarValid()) { return; }
    if (mTab == T_AVATARS)
    {
        std::vector<LLVOAvatar*> nearby;
        LLWorld::getInstance()->getNearbyAvatarsAndMaxGPUTime(nearby);
        for (LLVOAvatar* av : nearby)
        {
            Cost c;
            c.id = av->getID();
            c.self = av->isSelf();
            c.mute = LLRenderMuteList::getInstance()->getSavedVisualMuteSetting(c.id);
            c.ms = std::max(0.f, av->getGPURenderTime());
            if (c.self) { c.name = kvtr("You"); }
            // KRLV_TOUCHPOINT: @shownames / @shownearby
            else if (KRlv::isNameCensored(c.id) || KRlv::isNearbyNameHidden()) { c.name = kvtr("A resident"); }
            else { c.name = av->getFullname(); }
            mCosts.push_back(c);
        }
    }
    else
    {
        DXPipeline::profileAvatar(gPipeline, gAgentAvatarp, true);
        const bool huds = mTab == T_HUDS;
        for (const auto& point : gAgentAvatarp->mAttachmentPoints)
        {
            LLViewerJointAttachment* attachment = point.second;
            if (!attachment) { continue; }
            for (const auto& ptr : attachment->mAttachedObjects)
            {
                LLViewerObject* obj = ptr.get();
                if (!obj || obj->isHUDAttachment() != huds) { continue; }
                Cost c;
                c.id = obj->getID();
                c.name = obj->getAttachmentItemName();
                c.ms = obj->mGPURenderTime;
                mCosts.push_back(c);
            }
        }
    }
    std::sort(mCosts.begin(), mCosts.end(), [](const Cost& a, const Cost& b) { return a.ms != b.ms ? a.ms > b.ms : a.id < b.id; });
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVTuneUpView::chip(const LLRect& rc, const std::string& label, bool on, bool enabled, S32 action, S32 index)
{
    LLColor4 a, b;
    themeColors(themeIndex(), a, b);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = enabled && over(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, on ? withAlpha(a, hov ? 0.30f : 0.20f) : (hov ? withAlpha(a, 0.20f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
    dx_rect_2d(rc, on || hov ? withAlpha(a, 0.85f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f), false);
    addText(mText, fitText(sm, label, rc.getWidth() - 4), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { addHit(rc, action, index); }
}

void KVTuneUpView::button(S32 left, S32 top, const std::string& label, bool enabled, S32 action, S32 index)
{
    LLColor4 a, b;
    themeColors(themeIndex(), a, b);
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const LLRect rc(left, top, left + bold->getWidth(label) + 28, top - (bold->getLineHeight() + 14));
    const bool hov = enabled && over(rc);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(rc, 7, mix(kGlass, a, hov ? 0.34f : (enabled ? 0.18f : 0.05f)), mix(kGlass, a, hov ? 0.22f : (enabled ? 0.09f : 0.02f)));
    outlineChamfer(rc, 7, withAlpha(a, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
    addText(mText, label, bold, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { addHit(rc, action, index); }
}

void KVTuneUpView::card(const LLRect& rc)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
    dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.12f), false);
}

void KVTuneUpView::draw()
{
    step();
    // attachment timings arrive over several frames
    DXPipeline::pollAttachmentProfiles();
    if (mTab != T_TUNE && nowSec() - mCostTime >= 1.0)
    {
        mCostTime = nowSec();
        gatherCosts();
    }

    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    mHits.clear();

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);
    LLLocalClipRect clip(rect);

    S32 y = H - pad;
    {
        const S32 h = 28;
        addText(mText, "S24 " + kvtr("TUNE-UP"), bold, pad, y - h / 2, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(themeIndex());
        const S32 w = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - w, y - 3, W - pad, y - h + 3), disp, false, true, A_DISP);
        y -= h + 6;
    }
    {
        static const char* const kNames[T_COUNT] = { KVTR_NOOP("TUNE-UP"), KVTR_NOOP("NEARBY AVATARS"), KVTR_NOOP("MY ATTACHMENTS"), KVTR_NOOP("MY HUDS") };
        const S32 h = lh + 12;
        S32 x = pad;
        for (S32 i = 0; i < T_COUNT; ++i)
        {
            const std::string& name = kvtr(kNames[i]);
            const S32 w = sm->getWidth(name) + 22;
            chip(LLRect(x, y, x + w, y - h), name, mTab == i, true, A_TAB, i);
            x += w + 4;
        }
        y -= h + 10;
    }

    const S32 foot = lh + 22;
    const LLRect area(pad, y, W - pad, foot + 8);
    if (mTab == T_TUNE) { drawTune(area); }
    else { drawCosts(area); }

    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, LLColor4(1.f, 1.f, 1.f, 0.10f));
        std::string line = kvtr("Stand where it feels slow, then check.");
        if (mTab != T_TUNE) { line = kvtr("Updates once a second while this tab is open."); }
        else if (mTrial == R_BASE || mTrial == R_SETTLE || mTrial == R_AFTER) { line = kvtr("Trying a change: keep the view still."); }
        else if (mStage == S_CHECKING) { line = kvtr("Checking..."); }
        else if (mStage == S_RESULT) { line = kvtr("Nothing changes unless you ask."); }
        addText(mText, line, sm, pad, foot / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string all = kvtr("ALL GRAPHICS SETTINGS");
        const S32 w = sm->getWidth(all) + 18;
        chip(LLRect(W - pad - w, foot - 4, W - pad, 4), all, false, true, A_SETTINGS);
    }

    flushText(mText);
    LLView::draw();
}

void KVTuneUpView::drawTune(const LLRect& area)
{
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const S32 bh = std::max(big->getLineHeight(), lh);
    const S32 left = area.mLeft + 12, right = area.mRight - 12;
    S32 y = area.mTop;

    if (mStage != S_RESULT)
    {
        const LLRect rc(area.mLeft, y, area.mRight, y - (14 + bh + 8 + lh + 14 + (lh + 14) + 14));
        card(rc);
        y -= 14;
        const bool checking = mStage == S_CHECKING;
        addText(mText, checking ? kvtr("Watching your frames") : kvtr("Is it running slowly here?"), big, left, y, kText, LLFontDX::LEFT, LLFontDX::TOP);
        y -= bh + 8;
        addText(mText, checking ? kvtr("Keep the view still for the best answer.") : kvtr("The check watches for a few seconds. It changes nothing."), sm, left, y, kDim, LLFontDX::LEFT, LLFontDX::TOP);
        y -= lh + 14;
        if (checking)
        {
            const F32 t = llclamp((F32)((nowSec() - mMeter.start) / CHECK_SECONDS), 0.f, 1.f);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(left, y + 6, left + 220, y + 3), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
            dx_rect_2d(LLRect(left, y + 6, left + (S32)(220.f * t), y + 3), accent, true);
            button(left, y - 4, kvtr("CANCEL"), true, A_CANCEL);
        }
        else
        {
            button(left, y, kvtr("CHECK MY FRAME RATE"), true, A_CHECK);
        }
        return;
    }

    // the verdict
    std::string head, why;
    switch (mVerdict)
    {
    case V_GPU: head = kvtr("Your graphics card is the limit here"); why = kvtr("It is busy for nearly all of every frame."); break;
    case V_CPU: head = kvtr("Your processor is the limit here"); why = kvtr("The graphics card waits for it. Usually many avatars or objects are in view."); break;
    case V_CAPPED: head = kvtrf("You are at your frame rate cap: [FPS] fps", { { "[FPS]", llformat("%d", mRefresh) } }); why = kvtr("VSync is holding the rate. Lowering graphics would not make it faster."); break;
    case V_FAST: head = kvtr("You are already faster than your screen"); why = kvtr("There is nothing to gain by lowering graphics here."); break;
    default: head = kvtr("The check could not read your frames"); why = kvtr("Try it again."); break;
    }
    const bool meters = mWall > 0.f && mGpu >= 0.f;
    {
        const S32 h = 12 + bh + 6 + lh + (meters ? 10 + (lh + 6) * 2 : 0) + 12;
        card(LLRect(area.mLeft, y, area.mRight, y - h));
        S32 cy = y - 12;
        const std::string fps = llformat("%d fps", ll_round(mFps));
        addText(mText, fitText(big, head, right - left - big->getWidth(fps) - 16), big, left, cy, kText, LLFontDX::LEFT, LLFontDX::TOP);
        addText(mText, fps, big, right, cy, kText, LLFontDX::RIGHT, LLFontDX::TOP);
        cy -= bh + 6;
        addText(mText, fitText(sm, why, right - left), sm, left, cy, kDim, LLFontDX::LEFT, LLFontDX::TOP);
        cy -= lh + 10;
        if (meters)
        {
            const char* const names[2] = { KVTR_NOOP("Whole frame"), KVTR_NOOP("Graphics card") };
            const F32 values[2] = { mWall, mGpu };
            for (S32 i = 0; i < 2; ++i)
            {
                const S32 mid = cy - lh / 2;
                addText(mText, fitText(sm, kvtr(names[i]), 104), sm, left, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                const S32 x0 = left + 110, x1 = right - 70;
                const S32 w = (S32)((F32)(x1 - x0) * llclamp(values[i] / mWall, 0.f, 1.f));
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(LLRect(x0, mid + 4, x1, mid - 4), LLColor4(1.f, 1.f, 1.f, 0.08f), true);
                dx_rect_2d(LLRect(x0, mid + 4, x0 + w, mid - 4), i == 1 && mVerdict == V_GPU ? kWarn : kMute, true);
                addText(mText, llformat("%.1f ms", values[i]), sm, right, mid, kText, LLFontDX::RIGHT, LLFontDX::VCENTER);
                cy -= lh + 6;
            }
        }
        y -= h + 10;
    }

    // the changes to try
    const bool busy = mTrial == R_BASE || mTrial == R_SETTLE || mTrial == R_AFTER;
    if (!mSuggestions.empty())
    {
        const S32 row = lh * 2 + 18;
        const S32 result_h = lh + 22;
        const S32 h = 12 + lh + 8 + (S32)mSuggestions.size() * row + (mTrial == R_DONE ? result_h : 0) + 6;
        card(LLRect(area.mLeft, y, area.mRight, y - h));
        S32 cy = y - 12;
        addText(mText, kvtr("THINGS YOU COULD TRY"), bold, left, cy, accent, LLFontDX::LEFT, LLFontDX::TOP);
        cy -= lh + 8;
        const S32 try_w = std::max(bold->getWidth(kvtr("KEPT - UNDO")), bold->getWidth(kvtr("TRY IT"))) + 28;
        for (S32 i = 0; i < (S32)mSuggestions.size(); ++i)
        {
            const Suggestion& s = mSuggestions[i];
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_line_2d(left, cy, right, cy, LLColor4(1.f, 1.f, 1.f, 0.10f));
            addText(mText, fitText(bold, s.title, right - left - try_w - 12), bold, left, cy - 8, kText, LLFontDX::LEFT, LLFontDX::TOP);
            addText(mText, fitText(sm, s.loss, right - left - try_w - 12), sm, left, cy - 10 - lh, kDim, LLFontDX::LEFT, LLFontDX::TOP);
            const bool current = mTrialIndex == i;
            if (s.kept) { button(right - try_w, cy - 7, kvtr("KEPT - UNDO"), !busy, A_UNDO, i); }
            else if (current && busy) { addText(mText, kvtr("Trying..."), sm, right, cy - row / 2, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER); }
            else if (!current) { button(right - bold->getWidth(kvtr("TRY IT")) - 28, cy - 7, kvtr("TRY IT"), !busy && mStage == S_RESULT, A_TRY, i); }
            cy -= row;
            if (current && mTrial == R_DONE)
            {
                const bool gain = s.fps_after >= s.fps_before * 1.05f && s.fps_after >= s.fps_before + 1.f;
                const LLRect box(left, cy, right, cy - result_h + 4);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(box, gain ? withAlpha(kGood, 0.09f) : LLColor4(1.f, 1.f, 1.f, 0.03f), true);
                dx_rect_2d(box, gain ? withAlpha(kGood, 0.45f) : LLColor4(1.f, 1.f, 1.f, 0.12f), false);
                const std::string before = llformat("%d", ll_round(s.fps_before)), after = llformat("%d", ll_round(s.fps_after));
                const std::string said = gain ? kvtrf("[BEFORE] to [AFTER] fps measured with this change", { { "[BEFORE]", before }, { "[AFTER]", after } })
                                              : kvtrf("No clear gain here ([BEFORE] fps before, [AFTER] after).", { { "[BEFORE]", before }, { "[AFTER]", after } });
                const S32 kw = sm->getWidth(kvtr("KEEP ANYWAY")) + 18, uw = sm->getWidth(kvtr("UNDO")) + 18;
                addText(mText, fitText(sm, said, box.getWidth() - kw - uw - 30), sm, box.mLeft + 8, (box.mTop + box.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                chip(LLRect(box.mRight - 6 - uw, box.mTop - 3, box.mRight - 6, box.mBottom + 3), kvtr("UNDO"), !gain, true, A_UNDO, i);
                chip(LLRect(box.mRight - 12 - uw - kw, box.mTop - 3, box.mRight - 12 - uw, box.mBottom + 3), gain ? kvtr("KEEP") : kvtr("KEEP ANYWAY"), gain, true, A_KEEP, i);
                cy -= result_h;
            }
        }
        y -= h + 10;
    }
    button(area.mLeft, y, kvtr("CHECK AGAIN"), !busy, A_CHECK);
}

void KVTuneUpView::drawCosts(const LLRect& area)
{
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    card(area);
    const S32 left = area.mLeft + 12, right = area.mRight - 12;
    S32 y = area.mTop - 10;
    static const char* const kTitle[T_COUNT] = { "", KVTR_NOOP("NEARBY AVATARS"), KVTR_NOOP("MY ATTACHMENTS"), KVTR_NOOP("MY HUDS") };
    static const char* const kSub[T_COUNT] = { "", KVTR_NOOP("Time to draw each person, most expensive first."), KVTR_NOOP("What each thing you wear costs to draw."), KVTR_NOOP("What each HUD costs to draw.") };
    addText(mText, kvtr(kTitle[mTab]), bold, left, y, accent, LLFontDX::LEFT, LLFontDX::TOP);
    if (mTab == T_AVATARS)
    {
        const std::string ex = kvtr("EXCEPTIONS");
        const S32 w = sm->getWidth(ex) + 16;
        chip(LLRect(right - w, y + 4, right, y - lh - 4), ex, false, true, A_EXCEPTIONS);
        // a render time limit set by the old window would otherwise have no switch
        if (gSavedSettings.getF32("RenderAvatarMaxART") < log10f(50000.f))
        {
            const std::string off = kvtr("TIME LIMIT IS ON: TURN OFF");
            const S32 ow = sm->getWidth(off) + 16;
            chip(LLRect(right - w - 4 - ow, y + 4, right - w - 4, y - lh - 4), off, true, true, A_LIMIT_OFF);
        }
    }
    y -= lh + 6;
    addText(mText, kvtr(kSub[mTab]), sm, left, y, kDim, LLFontDX::LEFT, LLFontDX::TOP);
    y -= lh + 8;

    if (mCosts.empty())
    {
        addText(mText, mTab == T_HUDS ? kvtr("You are wearing no HUDs.") : kvtr("Nothing to show yet."), sm, left, y - 10, kMute, LLFontDX::LEFT, LLFontDX::TOP);
        return;
    }
    const S32 row = lh + 12;
    const S32 rows = std::max(1, (y - (area.mBottom + 6)) / row);
    mScroll = llclamp(mScroll, 0, std::max(0, (S32)mCosts.size() - rows));
    const F32 top_ms = std::max(0.001f, mCosts.front().ms);
    const S32 dw = sm->getWidth(kvtr("DON'T DRAW")) + 16, aw = sm->getWidth(kvtr("ALWAYS DRAW")) + 16, xw = sm->getWidth(kvtr("DETACH")) + 16;
    const S32 actions = mTab == T_AVATARS ? dw + aw + 4 : xw;
    const S32 bar_w = std::min(110, (right - left) / 5);
    const S32 name_right = right - actions - 12 - 62 - bar_w - 12;
    for (S32 n = 0; n < rows && mScroll + n < (S32)mCosts.size(); ++n)
    {
        const S32 i = mScroll + n;
        const Cost& c = mCosts[i];
        const S32 top = y - n * row, mid = top - row / 2;
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(left, top, right, top, LLColor4(1.f, 1.f, 1.f, 0.10f));
        addText(mText, fitText(sm, c.name, name_right - left), sm, left, mid, c.self ? kWarn : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        const S32 bx = name_right + 6;
        dx_rect_2d(LLRect(bx, mid + 4, bx + bar_w, mid - 4), LLColor4(1.f, 1.f, 1.f, 0.08f), true);
        dx_rect_2d(LLRect(bx, mid + 4, bx + (S32)((F32)bar_w * llclamp(c.ms / top_ms, 0.f, 1.f)), mid - 4), i == 0 ? kWarn : kMute, true);
        addText(mText, c.ms > 0.f ? llformat("%.2f ms", c.ms) : std::string("..."), sm, bx + bar_w + 62, mid, kText, LLFontDX::RIGHT, LLFontDX::VCENTER);
        const S32 ct = top - 3, cb = top - row + 3;
        if (mTab == T_AVATARS)
        {
            if (!c.self)
            {
                chip(LLRect(right - aw - 4 - dw, ct, right - aw - 4, cb), kvtr("DON'T DRAW"), c.mute == (S32)LLVOAvatar::AV_DO_NOT_RENDER, true, A_HIDE, i);
                chip(LLRect(right - aw, ct, right, cb), kvtr("ALWAYS DRAW"), c.mute == (S32)LLVOAvatar::AV_ALWAYS_RENDER, true, A_ALWAYS, i);
            }
        }
        else
        {
            chip(LLRect(right - xw, ct, right, cb), kvtr("DETACH"), false, true, A_DETACH, i);
        }
    }
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

bool KVTuneUpView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        const S32 i = h.index;
        const bool suggestion = i >= 0 && i < (S32)mSuggestions.size();
        const bool cost = i >= 0 && i < (S32)mCosts.size();
        switch (h.action)
        {
        case A_DISP: gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount); break;
        case A_TAB:
            mTab = i;
            mScroll = 0;
            mCosts.clear();
            mCostTime = 0.0;
            break;
        case A_CHECK:
            // a change waiting for an answer goes back before the new check
            dropTrial();
            mStage = S_CHECKING;
            mMeter.begin();
            break;
        case A_CANCEL:
            mMeter.release();
            mStage = S_IDLE;
            break;
        case A_TRY:
            if (suggestion)
            {
                const std::string setting = mSuggestions[i].setting;
                dropTrial();
                mSuggestions[i].before = gSavedSettings.getLLSD(setting);
                mTrialIndex = i;
                mTrial = R_BASE;
                mMeter.begin();
            }
            break;
        case A_KEEP:
            if (suggestion && mTrialIndex == i)
            {
                mSuggestions[i].kept = true;
                mTrial = R_NONE;
                mTrialIndex = -1;
            }
            break;
        case A_UNDO:
            if (suggestion && mTrialIndex == i) { dropTrial(); }
            else if (suggestion && mSuggestions[i].kept)
            {
                applySetting(mSuggestions[i].setting, mSuggestions[i].before);
                mSuggestions[i].kept = false;
            }
            break;
        case A_SETTINGS: LLFloaterKVPrefs::openGroup("graphic"); break;
        case A_EXCEPTIONS: LLFloaterReg::showInstance("avatar_render_settings"); break;
        case A_LIMIT_OFF:
            if (LLControlVariable* c = gSavedSettings.getControl("RenderAvatarMaxART")) { c->resetToDefault(true); }
            break;
        case A_DETACH:
            if (cost)
            {
                if (LLViewerObject* obj = gObjectList.findObject(mCosts[i].id))
                {
                    LLAppearanceMgr::instance().removeItemFromAvatar(obj->getAttachmentItemID());
                    mCostTime = 0.0;
                }
            }
            break;
        case A_HIDE:
        case A_ALWAYS:
            if (cost)
            {
                if (LLViewerObject* obj = gObjectList.findObject(mCosts[i].id))
                {
                    if (obj->isAvatar())
                    {
                        const LLVOAvatar::VisualMuteSettings want = h.action == A_HIDE ? LLVOAvatar::AV_DO_NOT_RENDER : LLVOAvatar::AV_ALWAYS_RENDER;
                        LLVOAvatar* av = (LLVOAvatar*)obj;
                        // pressing the lit one returns the person to normal
                        const bool lit = LLRenderMuteList::getInstance()->getSavedVisualMuteSetting(mCosts[i].id) == (S32)want;
                        av->setVisualMuteSettings(lit ? LLVOAvatar::AV_RENDER_NORMALLY : want);
                        mCostTime = 0.0;
                    }
                }
            }
            break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVTuneUpView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

bool KVTuneUpView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::max(0, mScroll + clicks);
    return true;
}

void KVTuneUpView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// +--------------------------------------------------------------------------+
// | FLOATER                                                                  |
// +--------------------------------------------------------------------------+

LLFloaterKVTuneUp::LLFloaterKVTuneUp(const LLSD& key)
    : LLFloater(key)
{
}

void LLFloaterKVTuneUp::onClose(bool app_quitting)
{
    if (KVTuneUpView* view = findChild<KVTuneUpView>("tuneup_view")) { view->abandon(); }
}
