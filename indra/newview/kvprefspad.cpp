/**
 * @file kvprefspad.cpp
 * @brief The game controller page of S24 Preferences: a drawn controller, what each part does in each mode, and the device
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

#include "DXRender2DUtils.h"
#include "kvprefspage.h"
#include "kvuidraw.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llgamecontrol.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llui.h"
#include "llviewercontrol.h"

#include <functional>

// +--------------------------------------------------------------------------+
// | The game controller page                                                 |
// |                                                                          |
// | Everything it shows and changes is held by LLGameControl, which applies  |
// | each change at once, so this page keeps no settings of its own beyond a   |
// | copy taken on opening for Revert. A mode maps each action to one input;   |
// | the drawing turns that round: pick a part of the controller and see or    |
// | change the action it has in the chosen mode.                              |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.024f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.071f, 0.125f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kGood(0.31f, 0.89f, 0.64f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kCrit(1.f, 0.365f, 0.424f, 1.f);

    constexpr S32 kPad = 14;
    constexpr S32 kGap = 10;
    const U32 kPageColor = 0xFF8A4C;

    // the five modes, in the order of LLGameControl::AgentControlMode
    constexpr S32 kModeCount = 5;
    const char* const kModeTitles[kModeCount] = { KVTR_NOOP("Avatar"), KVTR_NOOP("Mouselook"), KVTR_NOOP("Flycam"), KVTR_NOOP("Sitting"), KVTR_NOOP("Mouse cursor") };

    // the actions a mode lets you give to an axis or a button, as the old tabs listed them
    struct ActionList
    {
        const char* const* axes;
        S32 axisCount;
        const char* const* buttons;
        S32 buttonCount;
    };
    const char* const kAvatarAxes[] = { KVTR_NOOP("Strafe left/right"), KVTR_NOOP("Advance forward/back"), KVTR_NOOP("Turn left/right"), KVTR_NOOP("Look up/down"), KVTR_NOOP("Fly up/down"), KVTR_NOOP("Zoom +/-"), KVTR_NOOP("Scroll +/-") };
    const char* const kMouselookAxes[] = { KVTR_NOOP("Strafe left/right"), KVTR_NOOP("Advance forward/back"), KVTR_NOOP("Turn left/right"), KVTR_NOOP("Look up/down"), KVTR_NOOP("Fly up/down"), KVTR_NOOP("Zoom +/-") };
    const char* const kFlycamAxes[] = { KVTR_NOOP("Truck left/right"), KVTR_NOOP("Dolly forward/back"), KVTR_NOOP("Pan left/right"), KVTR_NOOP("Tilt up/down"), KVTR_NOOP("Boom up/down"), KVTR_NOOP("Roll CCW/CW"), KVTR_NOOP("Zoom in/out") };
    const char* const kCursorAxes[] = { KVTR_NOOP("Mouse left/right"), KVTR_NOOP("Mouse up/down"), KVTR_NOOP("Turn left/right"), KVTR_NOOP("Look up/down"), KVTR_NOOP("Fly up/down"), KVTR_NOOP("Strafe left/right"), KVTR_NOOP("Advance forward/back") };
    const char* const kAvatarButtons[] = { KVTR_NOOP("Jump"), KVTR_NOOP("Crouch"), KVTR_NOOP("Toggle sit"), KVTR_NOOP("Toggle speak"), KVTR_NOOP("Toggle mouselook"), KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Toggle mouse cursor"), KVTR_NOOP("Advance forward"), KVTR_NOOP("Advance back"),
        KVTR_NOOP("Strafe left"), KVTR_NOOP("Strafe right"), KVTR_NOOP("Fly up"), KVTR_NOOP("Fly down"), KVTR_NOOP("Turn left"), KVTR_NOOP("Turn right"), KVTR_NOOP("Zoom +"), KVTR_NOOP("Zoom -"), KVTR_NOOP("Scroll +"), KVTR_NOOP("Scroll -") };
    const char* const kMouselookButtons[] = { KVTR_NOOP("Jump"), KVTR_NOOP("Crouch"), KVTR_NOOP("Toggle sit"), KVTR_NOOP("Toggle speak"), KVTR_NOOP("Toggle mouselook"), KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Toggle mouse cursor"), KVTR_NOOP("Mouse click left"), KVTR_NOOP("Mouse click right"),
        KVTR_NOOP("Advance forward"), KVTR_NOOP("Advance back"), KVTR_NOOP("Strafe left"), KVTR_NOOP("Strafe right"), KVTR_NOOP("Fly up"), KVTR_NOOP("Fly down"), KVTR_NOOP("Turn left"), KVTR_NOOP("Turn right"), KVTR_NOOP("Zoom +"), KVTR_NOOP("Zoom -"), KVTR_NOOP("ESC") };
    const char* const kFlycamButtons[] = { KVTR_NOOP("Zoom out"), KVTR_NOOP("Pan right"), KVTR_NOOP("Pan left"), KVTR_NOOP("Zoom in"), KVTR_NOOP("Toggle mouse cursor"), KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Unroll"), KVTR_NOOP("Roll CCW"), KVTR_NOOP("Roll CW"), KVTR_NOOP("Orbit"), KVTR_NOOP("Dolly forward"),
        KVTR_NOOP("Dolly back"), KVTR_NOOP("Truck left"), KVTR_NOOP("Truck right"), KVTR_NOOP("Boom up"), KVTR_NOOP("Boom down"), KVTR_NOOP("ESC") };
    const char* const kCaptiveButtons[] = { KVTR_NOOP("Toggle sit"), KVTR_NOOP("Toggle speak"), KVTR_NOOP("Toggle mouselook"), KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Toggle mouse cursor"), KVTR_NOOP("Zoom +"), KVTR_NOOP("Zoom -") };
    const char* const kCursorButtons[] = { KVTR_NOOP("Jump"), KVTR_NOOP("Crouch"), KVTR_NOOP("Toggle sit"), KVTR_NOOP("Toggle speak"), KVTR_NOOP("Toggle mouselook"), KVTR_NOOP("Toggle flycam"), KVTR_NOOP("Toggle mouse cursor"), KVTR_NOOP("Mouse click left"), KVTR_NOOP("Mouse click right"),
        KVTR_NOOP("Advance forward"), KVTR_NOOP("Advance back"), KVTR_NOOP("Strafe left"), KVTR_NOOP("Strafe right"), KVTR_NOOP("Fly up"), KVTR_NOOP("Fly down"), KVTR_NOOP("Turn left"), KVTR_NOOP("Turn right"), KVTR_NOOP("Cursor up"), KVTR_NOOP("Cursor down"), KVTR_NOOP("Cursor left"), KVTR_NOOP("Cursor right"), KVTR_NOOP("ESC") };
#define KV_COUNT(a) ((S32)(sizeof(a) / sizeof(a[0])))
    const ActionList kActions[kModeCount] =
    {
        { kAvatarAxes, KV_COUNT(kAvatarAxes), kAvatarButtons, KV_COUNT(kAvatarButtons) },
        { kMouselookAxes, KV_COUNT(kMouselookAxes), kMouselookButtons, KV_COUNT(kMouselookButtons) },
        { kFlycamAxes, KV_COUNT(kFlycamAxes), kFlycamButtons, KV_COUNT(kFlycamButtons) },
        { nullptr, 0, kCaptiveButtons, KV_COUNT(kCaptiveButtons) },
        { kCursorAxes, KV_COUNT(kCursorAxes), kCursorButtons, KV_COUNT(kCursorButtons) },
    };

    // one input of the controller: an axis or a button, with the words for it and the number the live state uses
    struct Input
    {
        bool axis;
        const char* value;      // as stored: AXIS_LEFTX, BUTTON_SOUTH
        const char* label;
        S32 index;
    };

    enum Part { P_LS, P_RS, P_TRIG, P_LB, P_RB, P_A, P_B, P_X, P_Y, P_VIEW, P_MENU, P_GUIDE, P_DPAD, P_EXTRA, P_COUNT };

    const char* const kPartNames[P_COUNT] = { KVTR_NOOP("Left stick"), KVTR_NOOP("Right stick"), KVTR_NOOP("Triggers"), KVTR_NOOP("Left bumper"), KVTR_NOOP("Right bumper"), "A", "B", "X", "Y", KVTR_NOOP("View"), KVTR_NOOP("Menu"), KVTR_NOOP("Guide"), KVTR_NOOP("D-pad"), KVTR_NOOP("Other buttons") };

    const Input kLS[] = { { true, "AXIS_LEFTX", KVTR_NOOP("Sideways"), LLGameControl::AXIS_LEFTX }, { true, "AXIS_LEFTY", KVTR_NOOP("Up and down"), LLGameControl::AXIS_LEFTY },
        { false, "BUTTON_LEFT_STICK", KVTR_NOOP("Press"), LLGameControl::BUTTON_LEFT_STICK } };
    const Input kRS[] = { { true, "AXIS_RIGHTX", KVTR_NOOP("Sideways"), LLGameControl::AXIS_RIGHTX }, { true, "AXIS_RIGHTY", KVTR_NOOP("Up and down"), LLGameControl::AXIS_RIGHTY },
        { false, "BUTTON_RIGHT_STICK", KVTR_NOOP("Press"), LLGameControl::BUTTON_RIGHT_STICK } };
    const Input kTrig[] = { { true, "AXIS_TRIGGERS", KVTR_NOOP("Both triggers: the left pulls one way, the right the other"), LLGameControl::AXIS_LEFT_TRIGGER } };
    const Input kLB[] = { { false, "BUTTON_LEFT_SHOULDER", KVTR_NOOP("Press"), LLGameControl::BUTTON_LEFT_SHOULDER } };
    const Input kRB[] = { { false, "BUTTON_RIGHT_SHOULDER", KVTR_NOOP("Press"), LLGameControl::BUTTON_RIGHT_SHOULDER } };
    const Input kA[] = { { false, "BUTTON_SOUTH", KVTR_NOOP("Press"), LLGameControl::BUTTON_SOUTH } };
    const Input kB[] = { { false, "BUTTON_EAST", KVTR_NOOP("Press"), LLGameControl::BUTTON_EAST } };
    const Input kX[] = { { false, "BUTTON_WEST", KVTR_NOOP("Press"), LLGameControl::BUTTON_WEST } };
    const Input kY[] = { { false, "BUTTON_NORTH", KVTR_NOOP("Press"), LLGameControl::BUTTON_NORTH } };
    const Input kView[] = { { false, "BUTTON_SELECT", KVTR_NOOP("Press"), LLGameControl::BUTTON_SELECT } };
    const Input kMenu[] = { { false, "BUTTON_START", KVTR_NOOP("Press"), LLGameControl::BUTTON_START } };
    const Input kGuide[] = { { false, "BUTTON_HOME", KVTR_NOOP("Press"), LLGameControl::BUTTON_HOME } };
    const Input kDpad[] = { { false, "BUTTON_DPAD_UP", KVTR_NOOP("Up"), LLGameControl::BUTTON_DPAD_UP }, { false, "BUTTON_DPAD_DOWN", KVTR_NOOP("Down"), LLGameControl::BUTTON_DPAD_DOWN },
        { false, "BUTTON_DPAD_LEFT", KVTR_NOOP("Left"), LLGameControl::BUTTON_DPAD_LEFT }, { false, "BUTTON_DPAD_RIGHT", KVTR_NOOP("Right"), LLGameControl::BUTTON_DPAD_RIGHT } };
    const Input kExtra[] = { { false, "BUTTON_PADDLE1", KVTR_NOOP("Paddle 1"), LLGameControl::BUTTON_PADDLE1 }, { false, "BUTTON_PADDLE2", KVTR_NOOP("Paddle 2"), LLGameControl::BUTTON_PADDLE2 },
        { false, "BUTTON_PADDLE3", KVTR_NOOP("Paddle 3"), LLGameControl::BUTTON_PADDLE3 }, { false, "BUTTON_PADDLE4", KVTR_NOOP("Paddle 4"), LLGameControl::BUTTON_PADDLE4 },
        { false, "BUTTON_TOUCHPAD", KVTR_NOOP("Touchpad"), LLGameControl::BUTTON_TOUCHPAD }, { false, "BUTTON_15", KVTR_NOOP("Extra button 1"), LLGameControl::BUTTON_MISC1 },
        { false, "BUTTON_21", KVTR_NOOP("Button 21"), 21 }, { false, "BUTTON_22", KVTR_NOOP("Button 22"), 22 }, { false, "BUTTON_23", KVTR_NOOP("Button 23"), 23 }, { false, "BUTTON_24", KVTR_NOOP("Button 24"), 24 },
        { false, "BUTTON_25", KVTR_NOOP("Button 25"), 25 }, { false, "BUTTON_26", KVTR_NOOP("Button 26"), 26 }, { false, "BUTTON_27", KVTR_NOOP("Button 27"), 27 }, { false, "BUTTON_28", KVTR_NOOP("Button 28"), 28 },
        { false, "BUTTON_29", KVTR_NOOP("Button 29"), 29 }, { false, "BUTTON_30", KVTR_NOOP("Button 30"), 30 }, { false, "BUTTON_31", KVTR_NOOP("Button 31"), 31 } };
    struct PartInputs { const Input* inputs; S32 count; };
    const PartInputs kPartInputs[P_COUNT] =
    {
        { kLS, KV_COUNT(kLS) }, { kRS, KV_COUNT(kRS) }, { kTrig, KV_COUNT(kTrig) }, { kLB, 1 }, { kRB, 1 }, { kA, 1 }, { kB, 1 }, { kX, 1 }, { kY, 1 }, { kView, 1 }, { kMenu, 1 }, { kGuide, 1 },
        { kDpad, KV_COUNT(kDpad) }, { kExtra, KV_COUNT(kExtra) },
    };

    LLColor4 fromRgb(U32 rgb, F32 a = 1.f)
    {
        return LLColor4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    }

    // a smooth disc
    void fillDisc(F32 cx, F32 cy, F32 radius, const LLColor4& color)
    {
        constexpr int kSegments = 40;
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4fv(color.mV);
        for (int i = 0; i < kSegments; ++i)
        {
            const F32 a0 = 6.2831853f * (F32)i / (F32)kSegments;
            const F32 a1 = 6.2831853f * (F32)(i + 1) / (F32)kSegments;
            gDX.vertex2f(cx, cy);
            gDX.vertex2f(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius);
            gDX.vertex2f(cx + std::cos(a1) * radius, cy + std::sin(a1) * radius);
        }
        gDX.end();
    }

    void ringDisc(F32 cx, F32 cy, F32 radius, const LLColor4& color)
    {
        std::vector<LLVector2> ring;
        for (int i = 0; i <= 40; ++i)
        {
            const F32 a = 6.2831853f * (F32)i / 40.f;
            ring.push_back(LLVector2(cx + std::cos(a) * radius, cy + std::sin(a) * radius));
        }
        ribbon(ring, 0.9f, color);
    }

    // the count of values that differ between two settings trees
    S32 diffCount(const LLSD& a, const LLSD& b)
    {
        if (a.isMap() && b.isMap())
        {
            S32 n = 0;
            for (auto it = a.beginMap(); it != a.endMap(); ++it) { n += b.has(it->first) ? diffCount(it->second, b[it->first]) : 1; }
            for (auto it = b.beginMap(); it != b.endMap(); ++it) { if (!a.has(it->first)) { ++n; } }
            return n;
        }
        if (a.isArray() && b.isArray())
        {
            S32 n = 0;
            for (S32 i = 0; i < std::max(a.size(), b.size()); ++i) { n += (i < a.size() && i < b.size()) ? diffCount(a[i], b[i]) : 1; }
            return n;
        }
        if (a.isBoolean() || b.isBoolean()) { return a.asBoolean() == b.asBoolean() ? 0 : 1; }
        if (a.isString() || b.isString()) { return a.asString() == b.asString() ? 0 : 1; }
        return std::fabs(a.asReal() - b.asReal()) < 1e-6 ? 0 : 1;
    }

    enum HitKind
    {
        H_DEVICE, H_CALIBRATE, H_RESTORE, H_MODE, H_ENABLE, H_PART, H_ACTION, H_INVERT, H_SPEED, H_OPTION, H_FOLD, H_DZ, H_OFFSET, H_AXINV, H_MAPAXIS, H_MAPBTN, H_SERVER, H_SCROLL, H_POP
    };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
    };

    enum DragKind { D_NONE, D_SPEED, D_DZ, D_OFFSET, D_SCROLL };

    struct Choice
    {
        std::string label;
        std::string value;
    };

    // one input of the selected part, with the action it has now
    struct Row
    {
        const Input* input;
        std::string action;
    };
}

class KVPadView : public KVPrefsPage
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    S32 changeCount() const override;
    S32 minWidth() const override { return 600; }
    void applyChanges() override;
    void cancelChanges() override;
    void snapshot() override;

protected:
    friend class LLUICtrlFactory;
    KVPadView(const Params& p) : KVPrefsPage(p) {}

private:
    // ---- the controller's settings ----
    std::string modeName() const { return LLGameControl::getModeName((LLGameControl::AgentControlMode)mMode); }
    std::string actionOf(const Input& in) const;
    void setActionOf(const Input& in, const std::string& action);
    std::string partSummary(S32 part) const;
    std::vector<Choice> actionChoices(bool axis) const;
    const LLGameControl::Device* selectedDevice() const;
    void saveDevice(const LLGameControl::Device& dev, const LLGameControl::Options& options);
    void autoCalibrate();
    void restoreModeDefaults();

    // ---- drawing ----
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    void chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint);
    void drawSwitch(S32 right, S32 midY, bool state);
    void card(const LLRect& r, const LLColor4& tint);
    void drawController(const LLRect& area);
    S32 drawSelected(S32 x, S32 y, S32 w);
    S32 drawOptions(S32 x, S32 y, S32 w);
    S32 drawGlance(S32 x, S32 y, S32 w);
    S32 drawDevice(S32 x, S32 y, S32 w);
    S32 drawSelect(const std::string& label, const std::string& value, S32 x0, S32 x1, S32 y, S32 hit_kind, S32 a, S32 b = 0);
    void openPopup(const LLRect& anchor, const std::vector<Choice>& choices, const std::string& current, std::function<void(const std::string&)> apply);
    void drawPopup();
    S32 partAt(S32 x, S32 y) const;
    void dragTo(S32 x, S32 y);
    void applyHit(const Hit& h, S32 x, S32 y);

    std::vector<Hit> mHits;
    std::vector<Hit> mPopHits;
    TextList mText;
    TextList mPopText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBh = 15;
    S32 mMode = 0;
    S32 mPart = P_LS;
    LLSD mOpen;
    bool mHaveOpen = false;
    // [S24] changeCount()'s last result (-1: count again) and the settings revision it was made at
    mutable S32 mCount = -1;
    mutable U32 mCountRevision = 0;
    std::string mDeviceGuid;
    bool mFoldOpen[3] = { false, false, false };    // device tuning, device mapping, data for scripts
    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    S32 mDragKind = D_NONE;
    S32 mDragAxis = 0;
    LLRect mDragRect;

    // controller drawing: where it is on screen, so a click can be turned back into a part
    F32 mDrawScale = 1.f;
    F32 mDrawX = 0.f;
    F32 mDrawY = 0.f;
    bool mHaveDraw = false;

    // the open drop-down list
    bool mPopOpen = false;
    LLRect mPopRect;
    std::vector<Choice> mPopChoices;
    std::string mPopCurrent;
    std::function<void(const std::string&)> mPopApply;

    // auto calibration
    bool mCalibrating = false;
    S32 mCalibSamples = 0;
    std::vector<std::vector<S16>> mCalib;
    F64 mToastUntil = 0.0;
    std::string mToast;
};

static LLDefaultChildRegistry::Register<KVPadView> r("kv_pad_view");

// +--------------------------------------------------------------------------+
// | THE SETTINGS                                                             |
// +--------------------------------------------------------------------------+

S32 KVPadView::changeCount() const
{
    if (!mHaveOpen) { return 0; }
    // [S24] asked every frame: the settings tree is built and compared only after it or the copy has changed
    const U32 revision = LLGameControl::getSettingsRevision();
    if (mCount < 0 || mCountRevision != revision)
    {
        mCount = diffCount(LLGameControl::getSettingsAsLLSD(), mOpen);
        mCountRevision = revision;
    }
    return mCount;
}

// Done: what is set now is written to the settings
void KVPadView::applyChanges()
{
    LLGameControl::saveToSettings();
    mOpen = LLGameControl::getSettingsAsLLSD();
    mCount = -1;
}

// the window has opened: the controller as it stands is what Revert goes back to
void KVPadView::snapshot()
{
    mOpen = LLGameControl::getSettingsAsLLSD();
    mHaveOpen = true;
    mCount = -1;
}

// Revert: back to what the window opened with
void KVPadView::cancelChanges()
{
    if (mHaveOpen) { LLGameControl::applySettingsFromLLSD(mOpen); }
}

// the action that has this input in the current mode, or empty
std::string KVPadView::actionOf(const Input& in) const
{
    const LLSD mapping = LLGameControl::getModeMapping(modeName(), in.axis ? "Axes" : "Buttons");
    if (!mapping.isMap()) { return std::string(); }
    for (auto it = mapping.beginMap(); it != mapping.endMap(); ++it)
    {
        if (it->second.asString() == in.value) { return it->first; }
    }
    return std::string();
}

// the input has one action: the one it had lets go of it, and the new action moves to it
void KVPadView::setActionOf(const Input& in, const std::string& action)
{
    const std::string mode = modeName();
    const char* kind = in.axis ? "Axes" : "Buttons";
    const char* none = in.axis ? "AXIS_NONE" : "BUTTON_NONE";
    const std::string old = actionOf(in);
    if (!old.empty() && old != action) { LLGameControl::updateModeMapping(mode, kind, old, none); }
    if (!action.empty()) { LLGameControl::updateModeMapping(mode, kind, action, in.value); }
}

std::vector<Choice> KVPadView::actionChoices(bool axis) const
{
    std::vector<Choice> out;
    out.push_back({ kvtr("Nothing"), "" });
    const ActionList& list = kActions[mMode];
    const char* const* names = axis ? list.axes : list.buttons;
    const S32 n = axis ? list.axisCount : list.buttonCount;
    for (S32 i = 0; i < n; ++i) { out.push_back({ kvtr(names[i]), names[i] }); }
    return out;
}

// what a part does, in a few words, for the drawing and the list
std::string KVPadView::partSummary(S32 part) const
{
    std::string s;
    for (S32 i = 0; i < kPartInputs[part].count; ++i)
    {
        if (part == P_EXTRA) { break; }
        const std::string a = actionOf(kPartInputs[part].inputs[i]);
        if (a.empty()) { continue; }
        s += (s.empty() ? "" : ", ") + a;
    }
    return s;
}

const LLGameControl::Device* KVPadView::selectedDevice() const
{
    const LLGameControl::Device* first = nullptr;
    for (const LLGameControl::Device& d : LLGameControl::getDevices())
    {
        if (!first) { first = &d; }
        if (d.getGUID() == mDeviceGuid) { return &d; }
    }
    return first;
}

void KVPadView::saveDevice(const LLGameControl::Device& dev, const LLGameControl::Options& options)
{
    LLGameControl::setDeviceOptions(dev.getGUID(), options);
}

// the axes that were still while sampling are taken to be at rest, and their offset and dead zone follow from that
void KVPadView::autoCalibrate()
{
    const LLGameControl::Device* dev = selectedDevice();
    if (!dev) { return; }
    mCalib.assign(LLGameControl::NUM_AXES, {});
    mCalibSamples = 0;
    mCalibrating = true;
}

void KVPadView::restoreModeDefaults()
{
    const std::string mode = modeName();
    const LLSD defaults = LLGameControl::getDefaultModeMappings();
    if (defaults.has(mode))
    {
        for (const char* kind : { "Axes", "Buttons", "AxesInvert" })
        {
            if (defaults[mode].has(kind)) { LLGameControl::setModeMapping(mode, kind, defaults[mode][kind]); }
        }
    }
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVPadView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    mHits.push_back(h);
}

void KVPadView::chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint)
{
    dx_rect_2d(r, on ? withAlpha(tint, 0.30f) : (hover ? withAlpha(tint, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on || hover ? withAlpha(tint, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVPadView::drawSwitch(S32 right, S32 midY, bool state)
{
    const S32 L = right - 34;
    const S32 r = 8;
    const LLColor4 track = state ? mix(kGlass, mA, 0.80f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.17f);
    const LLColor4 rim = state ? mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.22f);
    fillDisc((F32)L + r, (F32)midY, (F32)r + 1.f, rim);
    fillDisc((F32)right - r, (F32)midY, (F32)r + 1.f, rim);
    dx_rect_2d(LLRect(L + r, midY + r + 1, right - r, midY - r - 1), rim, true);
    fillDisc((F32)L + r, (F32)midY, (F32)r, track);
    fillDisc((F32)right - r, (F32)midY, (F32)r, track);
    dx_rect_2d(LLRect(L + r, midY + r, right - r, midY - r), track, true);
    const F32 kx = state ? (F32)right - r : (F32)L + r;
    fillDisc(kx, (F32)midY - 0.5f, 6.6f, LLColor4(0.f, 0.f, 0.f, 0.35f));
    fillDisc(kx, (F32)midY, 5.8f, state ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.80f, 0.85f, 0.92f, 1.f));
}

void KVPadView::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.04f));
    outlineChamfer(r, 6, withAlpha(tint, 0.26f));
}

// a label and a box that opens a list of choices
S32 KVPadView::drawSelect(const std::string& label, const std::string& value, S32 x0, S32 x1, S32 y, S32 hit_kind, S32 a, S32 b)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 h = mLh + 12;
    const S32 mid = y - h / 2;
    const S32 bw = std::min(220, (x1 - x0) * 3 / 5);
    const LLRect box(x1 - bw, mid + (mLh + 6) / 2, x1, mid - (mLh + 6) / 2);
    addText(mText, fitText(sm, label, x1 - bw - x0 - 10), sm, x0, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_rect_2d(box, over(box) ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.07f), true);
    dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, fitText(sm, value, bw - 26), sm, box.mLeft + 8, mid, value == kvtr("Nothing") ? kMute : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_triangle_2d(box.mRight - 15, mid + 2, box.mRight - 7, mid + 2, box.mRight - 11, mid - 3, kDim, true);
    addHit(box, hit_kind, a, b);
    return h;
}

// the open list
void KVPadView::openPopup(const LLRect& anchor, const std::vector<Choice>& choices, const std::string& current, std::function<void(const std::string&)> apply)
{
    mPopOpen = true;
    mPopRect = anchor;
    mPopChoices = choices;
    mPopCurrent = current;
    mPopApply = apply;
}

void KVPadView::drawPopup()
{
    mPopHits.clear();
    if (!mPopOpen) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 w = mPopRect.getWidth();
    for (const Choice& c : mPopChoices) { w = std::max(w, sm->getWidth(c.label) + 30); }
    const S32 rh = mLh + 8;
    const S32 viewH = getRect().getHeight();
    const S32 n = (S32)mPopChoices.size();
    S32 h = n * rh + 4;
    S32 top = mPopRect.mBottom - 1;
    if (top - h < 0)
    {
        // not enough room under the box: it opens over it, and long lists are cut to fit
        top = std::min(viewH - 2, mPopRect.mTop + h + 1);
        if (top - h < 2) { top = h + 2; }
    }
    const LLRect box(mPopRect.mRight - w, top, mPopRect.mRight, top - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kBar, true);
    dx_rect_2d(box, withAlpha(mA, 0.65f), false);
    for (S32 k = 0; k < n; ++k)
    {
        const LLRect r(box.mLeft + 2, top - 2 - k * rh, box.mRight - 2, top - 2 - (k + 1) * rh);
        const bool cur = mPopChoices[k].value == mPopCurrent;
        if (over(r)) { dx_rect_2d(r, withAlpha(mA, 0.28f), true); }
        else if (cur) { dx_rect_2d(r, withAlpha(mA, 0.14f), true); }
        addText(mPopText, mPopChoices[k].label, sm, r.mLeft + 8, (r.mTop + r.mBottom) / 2, cur || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        Hit hit;
        hit.rect = r;
        hit.kind = H_POP;
        hit.a = k;
        mPopHits.push_back(hit);
    }
    flushText(mPopText);
}

// +--------------------------------------------------------------------------+
// | THE CONTROLLER DRAWING                                                   |
// +--------------------------------------------------------------------------+

namespace
{
    // the drawing is made on a 700 by 450 sheet
    constexpr F32 kSheetW = 700.f;
    constexpr F32 kSheetH = 450.f;

    struct Disc { F32 x, y, r; };
    const Disc kLSDisc = { 210.f, 208.f, 40.f };
    const Disc kRSDisc = { 430.f, 300.f, 40.f };
    const Disc kYDisc = { 490.f, 168.f, 19.f };
    const Disc kBDisc = { 524.f, 204.f, 19.f };
    const Disc kADisc = { 490.f, 240.f, 19.f };
    const Disc kXDisc = { 456.f, 204.f, 19.f };
    const Disc kViewDisc = { 304.f, 206.f, 11.f };
    const Disc kMenuDisc = { 396.f, 206.f, 11.f };
    const Disc kGuideDisc = { 350.f, 176.f, 16.f };
    const F32 kDpadX = 271.f;
    const F32 kDpadY = 316.f;

    struct Box { F32 x0, y0, x1, y1; };
    const Box kLTBox = { 188.f, 68.f, 266.f, 114.f };
    const Box kRTBox = { 434.f, 68.f, 512.f, 114.f };
    const Box kLBBox = { 178.f, 118.f, 274.f, 140.f };
    const Box kRBBox = { 426.f, 118.f, 522.f, 140.f };

    bool inDisc(const Disc& d, F32 x, F32 y) { return (x - d.x) * (x - d.x) + (y - d.y) * (y - d.y) <= d.r * d.r; }
    bool inBox(const Box& b, F32 x, F32 y) { return x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1; }
}

S32 KVPadView::partAt(S32 sx, S32 sy) const
{
    if (!mHaveDraw) { return -1; }
    const F32 x = ((F32)sx - mDrawX) / mDrawScale;
    const F32 y = (mDrawY - (F32)sy) / mDrawScale;
    if (inDisc(kGuideDisc, x, y)) { return P_GUIDE; }
    if (inDisc(kViewDisc, x, y)) { return P_VIEW; }
    if (inDisc(kMenuDisc, x, y)) { return P_MENU; }
    if (inDisc(kLSDisc, x, y)) { return P_LS; }
    if (inDisc(kRSDisc, x, y)) { return P_RS; }
    if (inDisc(kYDisc, x, y)) { return P_Y; }
    if (inDisc(kBDisc, x, y)) { return P_B; }
    if (inDisc(kADisc, x, y)) { return P_A; }
    if (inDisc(kXDisc, x, y)) { return P_X; }
    if (std::fabs(x - kDpadX) < 27.f && std::fabs(y - kDpadY) < 27.f) { return P_DPAD; }
    if (inBox(kLBBox, x, y)) { return P_LB; }
    if (inBox(kRBBox, x, y)) { return P_RB; }
    if (inBox(kLTBox, x, y) || inBox(kRTBox, x, y)) { return P_TRIG; }
    return -1;
}

// a controller, drawn from shapes: it lights where the real one is being pressed or pushed
void KVPadView::drawController(const LLRect& area)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const F32 scale = std::min((F32)area.getWidth() / kSheetW, (F32)area.getHeight() / kSheetH);
    const F32 ox = (F32)area.mLeft + ((F32)area.getWidth() - kSheetW * scale) * 0.5f;
    const F32 oy = (F32)area.mTop;
    mDrawScale = scale;
    mDrawX = ox;
    mDrawY = oy;
    mHaveDraw = true;
    auto X = [&](F32 x) { return ox + x * scale; };
    auto Y = [&](F32 y) { return oy - y * scale; };
    auto R = [&](F32 r) { return r * scale; };
    const bool connected = !LLGameControl::getDevices().empty();
    const LLGameControl::State& st = LLGameControl::getState();
    auto pressed = [&](S32 button) { return connected && button >= 0 && button < 32 && ((st.mButtons >> button) & 1u) != 0; };
    auto axis_value = [&](S32 axis) -> F32
    {
        if (!connected || (size_t)(axis * 2 + 1) >= st.mAxes.size()) { return 0.f; }
        return ((F32)st.mAxes[axis * 2] - (F32)st.mAxes[axis * 2 + 1]) / 32767.f;
    };
    auto pull = [&](S32 axis) -> F32
    {
        if (!connected || (size_t)(axis * 2 + 1) >= st.mAxes.size()) { return 0.f; }
        return std::max((F32)st.mAxes[axis * 2], (F32)st.mAxes[axis * 2 + 1]) / 32767.f;
    };
    auto selected = [&](S32 part) { return mPart == part; };
    auto mapped = [&](S32 part) { return !partSummary(part).empty(); };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    // the body
    {
        const F32 pts[][2] = { { 205, 140 }, { 160, 172 }, { 114, 250 }, { 94, 340 }, { 102, 392 }, { 135, 414 }, { 168, 392 }, { 215, 330 }, { 272, 304 }, { 350, 298 }, { 428, 304 },
            { 485, 330 }, { 532, 392 }, { 565, 414 }, { 598, 392 }, { 606, 340 }, { 586, 250 }, { 540, 172 }, { 495, 140 }, { 350, 130 } };
        std::vector<LLVector2> in, dense;
        const S32 n = (S32)(sizeof(pts) / sizeof(pts[0]));
        for (S32 i = 0; i < n + 3; ++i) { in.push_back(LLVector2(X(pts[i % n][0]), Y(pts[i % n][1]))); }
        densify(in, dense, 6);
        // the closed loop is the middle part (the points before it and after it only shape the ends)
        std::vector<LLVector2> loop(dense.begin() + 6, dense.begin() + 6 + n * 6);
        const LLColor4 body = mix(kGlass, mA, 0.06f);
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4fv(body.mV);
        const LLVector2 c(X(350.f), Y(240.f));
        for (size_t i = 0; i < loop.size(); ++i)
        {
            const LLVector2& p = loop[i];
            const LLVector2& q = loop[(i + 1) % loop.size()];
            gDX.vertex2f(c.mV[0], c.mV[1]);
            gDX.vertex2f(p.mV[0], p.mV[1]);
            gDX.vertex2f(q.mV[0], q.mV[1]);
        }
        gDX.end();
        loop.push_back(loop.front());
        ribbon(loop, 1.4f, withAlpha(mA, 0.45f));
    }
    auto part_fill = [&](S32 part, bool live)
    {
        return live ? mix(kGlass, mA, 0.75f) : (selected(part) ? mix(kGlass, mA, 0.28f) : (mapped(part) ? mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.12f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.05f)));
    };
    auto part_edge = [&](S32 part, const LLRect& hover_rect) { return selected(part) ? withAlpha(mA, 1.f) : (over(hover_rect) ? withAlpha(mA, 0.8f) : LLColor4(1.f, 1.f, 1.f, 0.35f)); };

    // triggers and bumpers
    const F32 lt = pull(LLGameControl::AXIS_LEFT_TRIGGER);
    const F32 rt = pull(LLGameControl::AXIS_RIGHT_TRIGGER);
    {
        const bool live = lt > 0.05f || rt > 0.05f;
        const LLRect lr((S32)X(kLTBox.x0), (S32)Y(kLTBox.y0), (S32)X(kLTBox.x1), (S32)Y(kLTBox.y1));
        const LLRect rr((S32)X(kRTBox.x0), (S32)Y(kRTBox.y0), (S32)X(kRTBox.x1), (S32)Y(kRTBox.y1));
        fillChamfer(lr, 6, part_fill(P_TRIG, lt > 0.05f), part_fill(P_TRIG, lt > 0.05f));
        outlineChamfer(lr, 6, part_edge(P_TRIG, lr));
        fillChamfer(rr, 6, part_fill(P_TRIG, rt > 0.05f), part_fill(P_TRIG, rt > 0.05f));
        outlineChamfer(rr, 6, part_edge(P_TRIG, rr));
        (void)live;
        addText(mText, "LT", sm, (lr.mLeft + lr.mRight) / 2, (lr.mTop + lr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(mText, "RT", sm, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    {
        const LLRect lr((S32)X(kLBBox.x0), (S32)Y(kLBBox.y0), (S32)X(kLBBox.x1), (S32)Y(kLBBox.y1));
        const LLRect rr((S32)X(kRBBox.x0), (S32)Y(kRBBox.y0), (S32)X(kRBBox.x1), (S32)Y(kRBBox.y1));
        fillChamfer(lr, 5, part_fill(P_LB, pressed(LLGameControl::BUTTON_LEFT_SHOULDER)), part_fill(P_LB, pressed(LLGameControl::BUTTON_LEFT_SHOULDER)));
        outlineChamfer(lr, 5, part_edge(P_LB, lr));
        fillChamfer(rr, 5, part_fill(P_RB, pressed(LLGameControl::BUTTON_RIGHT_SHOULDER)), part_fill(P_RB, pressed(LLGameControl::BUTTON_RIGHT_SHOULDER)));
        outlineChamfer(rr, 5, part_edge(P_RB, rr));
        addText(mText, "LB", sm, (lr.mLeft + lr.mRight) / 2, (lr.mTop + lr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(mText, "RB", sm, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    // the sticks
    auto stick = [&](const Disc& d, S32 part, S32 ax, S32 ay, S32 button, const char* label)
    {
        const LLRect hr((S32)X(d.x - d.r), (S32)Y(d.y - d.r), (S32)X(d.x + d.r), (S32)Y(d.y + d.r));
        fillDisc(X(d.x), Y(d.y), R(d.r), part_fill(part, false));
        ringDisc(X(d.x), Y(d.y), R(d.r), part_edge(part, hr));
        const F32 dx = axis_value(ax) * 11.f;
        const F32 dy = -axis_value(ay) * 11.f;
        const bool down = pressed(button);
        fillDisc(X(d.x + dx), Y(d.y - dy), R(27.f), down ? mix(kGlass, mA, 0.8f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.17f));
        ringDisc(X(d.x + dx), Y(d.y - dy), R(27.f), LLColor4(1.f, 1.f, 1.f, 0.4f));
        addText(mText, label, sm, (S32)X(d.x + dx), (S32)Y(d.y - dy), kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
    };
    stick(kLSDisc, P_LS, LLGameControl::AXIS_LEFTX, LLGameControl::AXIS_LEFTY, LLGameControl::BUTTON_LEFT_STICK, "LS");
    stick(kRSDisc, P_RS, LLGameControl::AXIS_RIGHTX, LLGameControl::AXIS_RIGHTY, LLGameControl::BUTTON_RIGHT_STICK, "RS");
    // the d-pad
    {
        const LLRect hr((S32)X(kDpadX - 27.f), (S32)Y(kDpadY - 27.f), (S32)X(kDpadX + 27.f), (S32)Y(kDpadY + 27.f));
        const F32 a = 9.f;
        const F32 L = 27.f;
        const F32 cross[12][2] = { { -a, -L }, { a, -L }, { a, -a }, { L, -a }, { L, a }, { a, a }, { a, L }, { -a, L }, { -a, a }, { -L, a }, { -L, -a }, { -a, -a } };
        const bool live = pressed(LLGameControl::BUTTON_DPAD_UP) || pressed(LLGameControl::BUTTON_DPAD_DOWN) || pressed(LLGameControl::BUTTON_DPAD_LEFT) || pressed(LLGameControl::BUTTON_DPAD_RIGHT);
        const LLColor4 fill = part_fill(P_DPAD, live);
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4fv(fill.mV);
        for (int i = 1; i < 11; ++i)
        {
            gDX.vertex2f(X(kDpadX + cross[0][0]), Y(kDpadY + cross[0][1]));
            gDX.vertex2f(X(kDpadX + cross[i][0]), Y(kDpadY + cross[i][1]));
            gDX.vertex2f(X(kDpadX + cross[i + 1][0]), Y(kDpadY + cross[i + 1][1]));
        }
        gDX.end();
        std::vector<LLVector2> edge;
        for (int i = 0; i <= 12; ++i) { edge.push_back(LLVector2(X(kDpadX + cross[i % 12][0]), Y(kDpadY + cross[i % 12][1]))); }
        ribbon(edge, 0.9f, part_edge(P_DPAD, hr));
    }
    // the face buttons, in their colours
    auto face = [&](const Disc& d, S32 part, S32 button, const char* label, U32 rgb)
    {
        const LLRect hr((S32)X(d.x - d.r), (S32)Y(d.y - d.r), (S32)X(d.x + d.r), (S32)Y(d.y + d.r));
        const LLColor4 col = fromRgb(rgb);
        const bool down = pressed(button);
        fillDisc(X(d.x), Y(d.y), R(d.r), withAlpha(col, down ? 1.f : (mapped(part) ? 0.8f : 0.35f)));
        ringDisc(X(d.x), Y(d.y), R(d.r), selected(part) ? LLColor4(1.f, 1.f, 1.f, 1.f) : (over(hr) ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.35f)));
        addText(mText, label, bold, (S32)X(d.x), (S32)Y(d.y), LLColor4(0.02f, 0.06f, 0.1f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
    };
    face(kYDisc, P_Y, LLGameControl::BUTTON_NORTH, "Y", 0xFFD166);
    face(kBDisc, P_B, LLGameControl::BUTTON_EAST, "B", 0xFF7A8A);
    face(kADisc, P_A, LLGameControl::BUTTON_SOUTH, "A", 0x4FE3A4);
    face(kXDisc, P_X, LLGameControl::BUTTON_WEST, "X", 0x6AA8FF);
    // view, menu and guide
    auto round_button = [&](const Disc& d, S32 part, S32 button)
    {
        const LLRect hr((S32)X(d.x - d.r), (S32)Y(d.y - d.r), (S32)X(d.x + d.r), (S32)Y(d.y + d.r));
        fillDisc(X(d.x), Y(d.y), R(d.r), part_fill(part, pressed(button)));
        ringDisc(X(d.x), Y(d.y), R(d.r), part_edge(part, hr));
    };
    round_button(kViewDisc, P_VIEW, LLGameControl::BUTTON_SELECT);
    round_button(kMenuDisc, P_MENU, LLGameControl::BUTTON_START);
    round_button(kGuideDisc, P_GUIDE, LLGameControl::BUTTON_HOME);

    // what each part does, beside it
    auto callout = [&](S32 part, F32 px, F32 py, F32 tx, F32 ty, bool left)
    {
        const std::string sum = partSummary(part);
        const S32 w = (S32)(150.f * std::max(0.6f, scale));
        const S32 sx = (S32)X(tx);
        const S32 sy = (S32)Y(ty);
        dx_line_2d((S32)X(px), (S32)Y(py), left ? sx + 4 : sx - 4, sy - 7, withAlpha(mA, 0.28f));
        addText(mText, kvtr(kPartNames[part]), bold, sx, sy, selected(part) ? kText : mix(kDim, mA, 0.3f), left ? LLFontDX::LEFT : LLFontDX::RIGHT);
        addText(mText, fitText(sm, sum.empty() ? std::string("not used") : sum, w), sm, sx, sy - mLh - 1, sum.empty() ? kMute : kDim, left ? LLFontDX::LEFT : LLFontDX::RIGHT);
    };
    callout(P_TRIG, 190.f, 90.f, 6.f, 50.f, true);
    callout(P_LB, 180.f, 129.f, 6.f, 112.f, true);
    callout(P_LS, 172.f, 208.f, 6.f, 196.f, true);
    callout(P_DPAD, 244.f, 322.f, 6.f, 340.f, true);
    callout(P_RB, 520.f, 129.f, 694.f, 112.f, false);
    callout(P_Y, 509.f, 160.f, 694.f, 160.f - 14.f, false);
    callout(P_B, 543.f, 204.f, 694.f, 204.f - 14.f, false);
    callout(P_A, 509.f, 246.f, 694.f, 246.f - 4.f, false);
    callout(P_RS, 470.f, 300.f, 694.f, 322.f, false);
    callout(P_X, 440.f, 222.f, 410.f, 372.f, false);
    if (!connected)
    {
        addText(mText, kvtr("No controller connected"), bold, (S32)X(350.f), (S32)Y(432.f), kWarn, LLFontDX::HCENTER);
    }
    (void)bold;
}

// +--------------------------------------------------------------------------+
// | THE CARDS AROUND THE DRAWING                                             |
// +--------------------------------------------------------------------------+

// the part that is chosen: each input it has, with the action it does in this mode
S32 KVPadView::drawSelected(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const PartInputs& pi = kPartInputs[mPart];
    const S32 row_h = mLh + 12;
    const bool axes_ok = kActions[mMode].axisCount > 0;
    S32 rows_h = 0;
    for (S32 i = 0; i < pi.count; ++i)
    {
        const Input& in = pi.inputs[i];
        rows_h += row_h;
        if (in.axis && axes_ok && !actionOf(in).empty()) { rows_h += row_h; }
    }
    const S32 h = 8 + mBh + 8 + rows_h + (mLh + 6) + 8;
    const LLRect r(x, y, x + w, y - h);
    card(r, fromRgb(kPageColor));
    addText(mText, kvtr(kPartNames[mPart]), bold, x + kPad, y - 8, mix(fromRgb(kPageColor), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    addText(mText, kvtrf("[NAME] mode", { { "[NAME]", kvtr(kModeTitles[mMode]) } }), sm, x + w - kPad, y - 8, kMute, LLFontDX::RIGHT);
    S32 ty = y - 8 - mBh - 8;
    const S32 x0 = x + kPad;
    const S32 x1 = x + w - kPad;
    for (S32 i = 0; i < pi.count; ++i)
    {
        const Input& in = pi.inputs[i];
        if (in.axis && !axes_ok)
        {
            addText(mText, kvtr("No sticks are used while sitting."), sm, x0, ty - row_h / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            ty -= row_h;
            continue;
        }
        const std::string action = actionOf(in);
        const std::string label = pi.count > 1 || in.axis ? kvtr(in.label) : kvtr("Does");
        ty -= drawSelect(label, action.empty() ? kvtr("Nothing") : kvtr(action.c_str()), x0, x1, ty, H_ACTION, i);
        if (in.axis && !action.empty())
        {
            const S32 mid = ty - row_h / 2;
            addText(mText, kvtr("Invert"), sm, x0 + 14, mid, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            const bool inv = LLGameControl::getAxisInvert(modeName(), action);
            const LLRect hr(x0, ty, x1, ty - row_h);
            drawSwitch(x1, mid, inv);
            addHit(hr, H_INVERT, i);
            ty -= row_h;
        }
    }
    addText(mText, kvtr("Click a part of the controller to choose it."), sm, x0, ty - 3, kMute);
    return h;
}

// the options of the mode: on or off, how fast, and for the flycam its extras
S32 KVPadView::drawOptions(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const std::string mode = modeName();
    const bool has_speed = mMode <= 2;
    const bool flycam = mMode == 2;
    const S32 row_h = mLh + 12;
    const S32 rows = 1 + (has_speed ? 1 : 0) + (flycam ? 3 : 0);
    const S32 h = 8 + mBh + 8 + rows * row_h + (has_speed ? mLh : 0) + 8;
    const LLRect r(x, y, x + w, y - h);
    card(r, fromRgb(kPageColor));
    addText(mText, kvtrf("[NAME] options", { { "[NAME]", kvtr(kModeTitles[mMode]) } }), bold, x + kPad, y - 8, mix(fromRgb(kPageColor), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    const S32 x0 = x + kPad;
    const S32 x1 = x + w - kPad;
    S32 ty = y - 8 - mBh - 8;
    auto toggle = [&](const std::string& label, bool state, S32 which)
    {
        const S32 mid = ty - row_h / 2;
        const LLRect hr(x0, ty, x1, ty - row_h);
        if (over(hr)) { dx_rect_2d(LLRect(x0, ty - 1, x1, ty - row_h + 1), LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
        addText(mText, label, sm, x0, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        drawSwitch(x1, mid, state);
        addHit(hr, which == 100 ? H_ENABLE : H_OPTION, which);
        ty -= row_h;
    };
    toggle(kvtr("This mode is on"), LLGameControl::isModeEnabled(mode), 100);
    if (has_speed)
    {
        const F32 speed = LLGameControl::getSpeedFactor(mode);
        const S32 mid = ty - row_h / 2;
        addText(mText, kvtr("Speed"), sm, x0, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(mText, llformat("%.1fx", speed), sm, x1, mid, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
        ty -= row_h;
        const LLRect track(x0, ty + 4, x1, ty - 14);
        const S32 L = track.mLeft + 5;
        const S32 Rr = track.mRight - 5;
        const F64 frac = std::clamp(((F64)speed - 0.5) / 1.5, 0.0, 1.0);
        const S32 kx = L + (S32)(frac * (F64)(Rr - L));
        const S32 cy = ty - 4;
        dx_rect_2d(LLRect(L, cy + 1, Rr, cy - 2), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)L, (F32)cy + 1.f); gDX.vertex2f((F32)L, (F32)cy - 2.f);
        gDX.color4fv(mB.mV); gDX.vertex2f((F32)kx, (F32)cy + 1.f); gDX.vertex2f((F32)kx, (F32)cy - 2.f);
        gDX.end();
        const LLRect knob(kx - 5, cy + 5, kx + 5, cy - 5);
        fillChamfer(knob, 3, LLColor4(1.f, 1.f, 1.f, 1.f), LLColor4(0.78f, 0.84f, 0.92f, 1.f));
        outlineChamfer(knob, 3, withAlpha(mA, 0.9f));
        addHit(track, H_SPEED);
        addText(mText, kvtr("Slow"), sm, L, ty - 14, kMute, LLFontDX::LEFT);
        addText(mText, kvtr("Fast"), sm, Rr, ty - 14, kMute, LLFontDX::RIGHT);
        ty -= mLh + 4;
    }
    if (flycam)
    {
        toggle(kvtr("Allow roll"), LLGameControl::isFlycamRollAllowed(), 0);
        toggle(kvtr("Show a crosshair"), LLGameControl::isFlycamCrosshairEnabled(), 1);
        toggle(kvtr("Hide the mouse cursor"), LLGameControl::isFlycamHideCursorEnabled(), 2);
    }
    return h;
}

S32 KVPadView::drawGlance(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 row_h = mLh + 8;
    const S32 h = 8 + mBh + 6 + P_EXTRA * row_h + 8;
    const LLRect r(x, y, x + w, y - h);
    card(r, fromRgb(kPageColor));
    addText(mText, kvtr("At a glance"), bold, x + kPad, y - 8, mix(fromRgb(kPageColor), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    S32 ty = y - 8 - mBh - 6;
    for (S32 p = 0; p < P_EXTRA; ++p)
    {
        const LLRect rr(x + 4, ty, x + w - 4, ty - row_h);
        if (p == mPart) { dx_rect_2d(rr, withAlpha(mA, 0.14f), true); }
        else if (over(rr)) { dx_rect_2d(rr, LLColor4(1.f, 1.f, 1.f, 0.05f), true); }
        const std::string sum = partSummary(p);
        addText(mText, kvtr(kPartNames[p]), sm, x + kPad, ty - row_h / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(mText, fitText(sm, sum.empty() ? std::string("not used") : sum, w - 140), sm, x + w - kPad, ty - row_h / 2, sum.empty() ? kMute : kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
        addHit(rr, H_PART, p);
        ty -= row_h;
    }
    return h;
}

namespace
{
    struct ButtonName { S32 index; const char* label; };
    const ButtonName kMainButtons[] =
    {
        { LLGameControl::BUTTON_SOUTH, "A" }, { LLGameControl::BUTTON_EAST, "B" }, { LLGameControl::BUTTON_WEST, "X" }, { LLGameControl::BUTTON_NORTH, "Y" },
        { LLGameControl::BUTTON_SELECT, KVTR_NOOP("View") }, { LLGameControl::BUTTON_HOME, KVTR_NOOP("Guide") }, { LLGameControl::BUTTON_START, KVTR_NOOP("Menu") },
        { LLGameControl::BUTTON_LEFT_STICK, KVTR_NOOP("Left stick press") }, { LLGameControl::BUTTON_RIGHT_STICK, KVTR_NOOP("Right stick press") },
        { LLGameControl::BUTTON_LEFT_SHOULDER, KVTR_NOOP("Left bumper") }, { LLGameControl::BUTTON_RIGHT_SHOULDER, KVTR_NOOP("Right bumper") },
        { LLGameControl::BUTTON_DPAD_UP, KVTR_NOOP("D-pad up") }, { LLGameControl::BUTTON_DPAD_DOWN, KVTR_NOOP("D-pad down") },
        { LLGameControl::BUTTON_DPAD_LEFT, KVTR_NOOP("D-pad left") }, { LLGameControl::BUTTON_DPAD_RIGHT, KVTR_NOOP("D-pad right") },
    };
    const char* const kAxisOutputNames[8] = { KVTR_NOOP("Left stick sideways"), KVTR_NOOP("Left stick up and down"), KVTR_NOOP("Right stick sideways"), KVTR_NOOP("Right stick up and down"), KVTR_NOOP("Left trigger"), KVTR_NOOP("Right trigger"), KVTR_NOOP("Nothing"), KVTR_NOOP("Both triggers") };

    std::string buttonName(S32 out)
    {
        for (const ButtonName& b : kMainButtons) { if (b.index == out) { return kvtr(b.label); } }
        for (const Input& in : kExtra) { if (in.index == out) { return kvtr(in.label); } }
        return kvtr("Nothing");
    }
}

// the device: how its axes are tuned, which input each physical one is taken for, and the data sent to scripts
S32 KVPadView::drawDevice(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const LLColor4 tint = fromRgb(kPageColor);
    const LLGameControl::Device* dev = selectedDevice();
    const S32 top = y;
    static const char* const kFoldTitles[3] = { KVTR_NOOP("Device tuning: dead zone, offset and invert for each axis"), KVTR_NOOP("Device mapping: for controllers the viewer does not know"), KVTR_NOOP("Data for scripts") };
    for (S32 f = 0; f < 3; ++f)
    {
        const S32 head_h = mLh + 16;
        S32 body_h = 0;
        if (mFoldOpen[f])
        {
            if (f == 0 && dev) { body_h = (S32)dev->getOptions().getAxisOptions().size() * (2 * mLh + 18) + 8; }
            else if (f == 1 && dev) { body_h = ((S32)dev->getOptions().getAxisMap().size() + ((S32)dev->getOptions().getButtonMap().size() + 1) / 2) * (mLh + 12) + 14; }
            else if (f == 2) { body_h = (mLh + 14) + (mLh + 10); }
            else { body_h = mLh + 14; }
        }
        const S32 h = head_h + body_h;
        const LLRect r(x, y, x + w, y - h);
        card(r, tint);
        const LLRect hr(x, y, x + w, y - head_h);
        addText(mText, (mFoldOpen[f] ? "- " : "+ ") + std::string(kvtr(kFoldTitles[f])), bold, x + kPad, y - head_h / 2, over(hr) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        addHit(hr, H_FOLD, f);
        if (mFoldOpen[f])
        {
            S32 ty = y - head_h;
            const S32 x0 = x + kPad;
            const S32 x1 = x + w - kPad;
            if (f == 2)
            {
                const S32 mid = ty - (mLh + 14) / 2;
                const LLRect sr(x0, ty, x1, ty - (mLh + 14));
                addText(mText, fitText(sm, kvtr("Send the controller state to the region so scripts can read it"), x1 - x0 - 50), sm, x0, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                drawSwitch(x1, mid, LLGameControl::sendToServer());
                addHit(sr, H_SERVER);
                ty -= mLh + 14;
                addText(mText, kvtr("Scripts see the controller as set above, not the raw device."), sm, x0, ty - 3, kMute);
            }
            else if (!dev)
            {
                addText(mText, kvtr("No controller connected."), sm, x0, ty - 6, kMute);
            }
            else if (f == 0)
            {
                const LLGameControl::Options& opt = dev->getOptions();
                const LLGameControl::State& st = dev->getState();
                for (S32 a = 0; a < (S32)opt.getAxisOptions().size(); ++a)
                {
                    const LLGameControl::Options::AxisOptions& ao = opt.getAxisOptions()[a];
                    const S32 line = mLh + 8;
                    addText(mText, kvtrf("Axis [NUMBER]", { { "[NUMBER]", llformat("%d", a) } }), sm, x0, ty - line / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                    // the live bar: where the axis is, with the dead zone marked
                    const S32 bar_w = (x1 - x0 - 60) * 45 / 100;
                    const LLRect bar(x0 + 60, ty - line / 2 + 3, x0 + 60 + bar_w, ty - line / 2 - 3);
                    dx_rect_2d(bar, LLColor4(1.f, 1.f, 1.f, 0.10f), true);
                    const F32 dz = (F32)ao.mDeadZone / 32768.f;
                    dx_rect_2d(LLRect(bar.mLeft + (S32)((0.5f - dz * 0.5f) * (F32)bar_w), bar.mTop, bar.mLeft + (S32)((0.5f + dz * 0.5f) * (F32)bar_w), bar.mBottom), withAlpha(kCrit, 0.35f), true);
                    const F32 raw = (a < (S32)st.mPhysicalRawAxes.size()) ? (F32)st.mPhysicalRawAxes[a] / 32768.f : 0.f;
                    const F32 fixed = (a < (S32)st.mPhysicalFixedAxes.size()) ? (F32)st.mPhysicalFixedAxes[a] / 32768.f : 0.f;
                    const S32 rx = bar.mLeft + (S32)((0.5f + raw * 0.5f) * (F32)bar_w);
                    dx_rect_2d(LLRect(rx - 1, bar.mTop + 2, rx + 1, bar.mBottom - 2), LLColor4(1.f, 1.f, 1.f, 0.9f), true);
                    addText(mText, llformat("%.2f", fixed), sm, bar.mRight + 8, ty - line / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                    const S32 ix = bar.mRight + 70;
                    addText(mText, kvtr("Invert"), sm, ix, ty - line / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                    drawSwitch(x1, ty - line / 2, ao.mMultiplier < 0);
                    addHit(LLRect(ix, ty, x1, ty - line), H_AXINV, a);
                    ty -= line;
                    const S32 sl = mLh + 10;
                    const S32 half = (x1 - x0 - 20) / 2;
                    auto slider = [&](S32 sx0, const std::string& name, F32 frac, const std::string& val, S32 kind)
                    {
                        const S32 cy = ty - sl / 2;
                        const S32 L = sx0 + 60;
                        const S32 Rr = sx0 + half - 44;
                        addText(mText, name, sm, sx0, cy, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                        dx_rect_2d(LLRect(L, cy + 1, Rr, cy - 2), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
                        const S32 kx = L + (S32)(std::clamp(frac, 0.f, 1.f) * (F32)(Rr - L));
                        dx_rect_2d(LLRect(L, cy + 1, kx, cy - 2), withAlpha(mA, 0.7f), true);
                        const LLRect knob(kx - 4, cy + 4, kx + 4, cy - 4);
                        fillChamfer(knob, 2, LLColor4(1.f, 1.f, 1.f, 1.f), LLColor4(0.78f, 0.84f, 0.92f, 1.f));
                        addText(mText, val, sm, sx0 + half, cy, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
                        addHit(LLRect(L - 4, ty, Rr + 4, ty - sl), kind, a);
                    };
                    slider(x0, kvtr("Dead zone"), (F32)ao.mDeadZone / (F32)LLGameControl::MAX_AXIS_DEAD_ZONE, llformat("%d", (S32)ao.mDeadZone), H_DZ);
                    slider(x0 + half + 20, kvtr("Offset"), ((F32)ao.mOffset + (F32)LLGameControl::MAX_AXIS_OFFSET) / (2.f * (F32)LLGameControl::MAX_AXIS_OFFSET), llformat("%d", (S32)ao.mOffset), H_OFFSET);
                    ty -= sl;
                }
            }
            else
            {
                const LLGameControl::Options& opt = dev->getOptions();
                const S32 half = (x1 - x0 - 16) / 2;
                S32 col_y = ty - 4;
                for (S32 a = 0; a < (S32)opt.getAxisMap().size(); ++a)
                {
                    const U8 out = opt.getAxisMap()[a];
                    col_y -= drawSelect(kvtrf("Axis [NUMBER]", { { "[NUMBER]", llformat("%d", a) } }), out < 8 ? kvtr(kAxisOutputNames[out]) : kvtr("Nothing"), x0, x1, col_y, H_MAPAXIS, a);
                }
                S32 by = col_y - 6;
                const S32 buttons = (S32)opt.getButtonMap().size();
                for (S32 b = 0; b < (buttons + 1) / 2; ++b)
                {
                    for (S32 side = 0; side < 2; ++side)
                    {
                        const S32 idx = b * 2 + side;
                        if (idx >= buttons) { continue; }
                        const S32 sx = x0 + side * (half + 16);
                        drawSelect(kvtrf("Button [NUMBER]", { { "[NUMBER]", llformat("%d", idx) } }), buttonName((S32)opt.getButtonMap()[idx]), sx, sx + half, by, H_MAPBTN, idx);
                    }
                    by -= mLh + 12;
                }
            }
        }
        y -= h + kGap;
    }
    return top - y;
}

// +--------------------------------------------------------------------------+
// | FRAME                                                                    |
// +--------------------------------------------------------------------------+

void KVPadView::draw()
{
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    if (!mHaveOpen)
    {
        mOpen = LLGameControl::getSettingsAsLLSD();
        mHaveOpen = true;
        mCount = -1;
    }
    const LLGameControl::Device* dev = selectedDevice();
    if (dev) { mDeviceGuid = dev->getGUID(); }

    // auto calibration: a few frames of the raw axes, then the axes that stood still are centred
    if (mCalibrating && dev)
    {
        const LLGameControl::State& st = dev->getState();
        for (size_t i = 0; i < mCalib.size() && i < st.mPhysicalRawAxes.size(); ++i) { mCalib[i].push_back(st.mPhysicalRawAxes[i]); }
        if (++mCalibSamples >= 5)
        {
            mCalibrating = false;
            LLGameControl::Options opt = dev->getOptions();
            for (size_t i = 0; i < mCalib.size() && i < opt.getAxisOptions().size(); ++i)
            {
                const std::vector<S16>& s = mCalib[i];
                bool steady = !s.empty();
                for (size_t k = 1; k < s.size() && steady; ++k) { steady = s[k] == s[0]; }
                if (!steady) { continue; }
                const S32 offset = std::clamp<S32>(-(S32)s[0], -(S32)LLGameControl::MAX_AXIS_OFFSET, (S32)LLGameControl::MAX_AXIS_OFFSET);
                const S32 dead = std::clamp(2 * std::abs(offset), (S32)LLGameControl::DEFAULT_AXIS_DEAD_ZONE, (S32)LLGameControl::MAX_AXIS_DEAD_ZONE);
                opt.getAxisOptions()[i].mOffset = (S16)offset;
                opt.getAxisOptions()[i].mDeadZone = (U16)dead;
            }
            saveDevice(*dev, opt);
            mCalib.clear();
            mToast = kvtr("Controller calibrated");
            mToastUntil = (F64)LLTimer::getElapsedSeconds() + 2.0;
        }
    }

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mHits.clear();
    mHaveDraw = false;
    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    const S32 x = kPad;
    const S32 w = W - 2 * kPad - 8;
    const S32 y0 = H + mScroll - 10;
    S32 y = y0;

    // the device, and the buttons for it
    {
        const S32 ch = mLh + 10;
        const std::string name = dev ? dev->getName() : std::string(kvtr("No controller connected"));
        // the device box gives way to the two buttons beside it
        const S32 buttons_w = sm->getWidth(kvtr("Restore defaults")) + sm->getWidth(kvtr("Calibrating...")) + 2 * 22 + 12;
        const S32 dw = std::min(std::min(320, std::max(180, sm->getWidth(name) + 40)), std::max(120, w - buttons_w));
        const LLRect dr(x, y, x + dw, y - ch);
        const S32 dmid = (dr.mTop + dr.mBottom) / 2;
        dx_rect_2d(dr, over(dr) ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.07f), true);
        dx_rect_2d(dr, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
        fillDisc((F32)dr.mLeft + 12.f, (F32)dmid, 3.5f, dev ? kGood : kMute);
        addText(mText, fitText(sm, name, dw - 44), sm, dr.mLeft + 24, dmid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        dx_triangle_2d(dr.mRight - 15, dmid + 2, dr.mRight - 7, dmid + 2, dr.mRight - 11, dmid - 3, kDim, true);
        addHit(dr, H_DEVICE);
        S32 right = x + w;
        const std::string restore = kvtr("Restore defaults");
        const S32 rw = sm->getWidth(restore) + 22;
        const LLRect rr(right - rw, y, right, y - ch);
        chip(rr, restore, false, over(rr), mA);
        addHit(rr, H_RESTORE, 0);
        right -= rw + 6;
        const std::string cal = mCalibrating ? kvtr("Calibrating...") : kvtr("Auto calibrate");
        const S32 cw = sm->getWidth(cal) + 22;
        const LLRect cr(right - cw, y, right, y - ch);
        chip(cr, cal, mCalibrating, over(cr), mA);
        addHit(cr, H_CALIBRATE);
        y -= ch + 8;
    }
    // the mode
    {
        const S32 ch = mLh + 10;
        S32 cx = x;
        for (S32 m = 0; m < kModeCount; ++m)
        {
            const S32 cw = sm->getWidth(kvtr(kModeTitles[m])) + 22;
            const LLRect r(cx, y, cx + cw, y - ch);
            chip(r, kvtr(kModeTitles[m]), m == mMode, over(r), mA);
            addHit(r, H_MODE, m);
            cx += cw + 4;
        }
        y -= ch + 10;
    }
    const bool mode_on = LLGameControl::isModeEnabled(modeName());
    const bool wide = w >= 760;
    const S32 left_w = wide ? w * 58 / 100 : w;
    const S32 right_w = wide ? w - left_w - kGap : w;
    const S32 col_top = y;

    // the controller
    S32 left_h = 0;
    {
        const S32 title_h = mBh + 8;
        const S32 area_h = (S32)((F32)(left_w - 2 * kPad) * kSheetH / kSheetW);
        left_h = 8 + title_h + area_h + 8;
        const LLRect r(x, y, x + left_w, y - left_h);
        card(r, fromRgb(kPageColor));
        addText(mText, kvtr("Controller"), bold, x + kPad, y - 8, mix(fromRgb(kPageColor), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
        addText(mText, kvtr("Click a part to see or change what it does"), sm, x + left_w - kPad, y - 8, kMute, LLFontDX::RIGHT);
        const LLRect area(x + kPad, y - 8 - title_h, x + left_w - kPad, y - 8 - title_h - area_h);
        drawController(area);
        addHit(area, H_PART, -1);
    }
    // the cards beside it, or under it
    S32 side_y = wide ? col_top : col_top - left_h - kGap;
    const S32 side_x = wide ? x + left_w + kGap : x;
    side_y -= drawSelected(side_x, side_y, right_w) + kGap;
    side_y -= drawOptions(side_x, side_y, right_w) + kGap;
    side_y -= drawGlance(side_x, side_y, right_w) + kGap;
    y = wide ? std::min(col_top - left_h - kGap, side_y) : side_y;
    if (!mode_on)
    {
        addText(mText, kvtr("This mode is switched off, so the controller does nothing in it."), sm, x + w / 2, y + 4, kWarn, LLFontDX::HCENTER);
        y -= mLh + 6;
    }
    y -= drawDevice(x, y, w);
    mContentH = (y0 - y) + 10;
    mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - H));
    flushText(mText);

    if ((F64)LLTimer::getElapsedSeconds() < mToastUntil)
    {
        const S32 tw = sm->getWidth(mToast) + 24;
        const LLRect tr(x, 30, x + tw, 6);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(tr, kBar, true);
        dx_rect_2d(tr, withAlpha(kGood, 0.7f), false);
        addText(mText, mToast, sm, (tr.mLeft + tr.mRight) / 2, (tr.mTop + tr.mBottom) / 2, kGood, LLFontDX::HCENTER, LLFontDX::VCENTER);
        flushText(mText);
    }
    if (mContentH > H)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const S32 track_h = H - 8;
        const S32 thumb_h = std::max(24, track_h * H / mContentH);
        const S32 max_scroll = std::max(1, mContentH - H);
        const S32 thumb_top = H - 4 - (track_h - thumb_h) * mScroll / max_scroll;
        const LLRect track(W - 9, H - 4, W - 1, 4);
        dx_rect_2d(LLRect(W - 6, thumb_top, W - 3, thumb_top - thumb_h), withAlpha(mA, over(track) || mDragKind == D_SCROLL ? 0.8f : 0.5f), true);
        addHit(track, H_SCROLL);
    }
    drawPopup();
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVPadView::dragTo(S32 x, S32 y)
{
    switch (mDragKind)
    {
    case D_SPEED:
    {
        const F64 frac = std::clamp((F64)(x - (mDragRect.mLeft + 5)) / (F64)std::max(1, mDragRect.getWidth() - 10), 0.0, 1.0);
        LLGameControl::setSpeedFactor(modeName(), (F32)(std::round((0.5 + frac * 1.5) * 10.0) / 10.0));
        break;
    }
    case D_DZ:
    case D_OFFSET:
    {
        const LLGameControl::Device* dev = selectedDevice();
        if (!dev) { break; }
        LLGameControl::Options opt = dev->getOptions();
        if (mDragAxis >= (S32)opt.getAxisOptions().size()) { break; }
        const F64 frac = std::clamp((F64)(x - (mDragRect.mLeft + 4)) / (F64)std::max(1, mDragRect.getWidth() - 8), 0.0, 1.0);
        LLGameControl::Options::AxisOptions& ao = opt.getAxisOptions()[mDragAxis];
        if (mDragKind == D_DZ) { ao.mDeadZone = (U16)std::round(frac * (F64)LLGameControl::MAX_AXIS_DEAD_ZONE); }
        else { ao.mOffset = (S16)std::round((frac * 2.0 - 1.0) * (F64)LLGameControl::MAX_AXIS_OFFSET); }
        saveDevice(*dev, opt);
        break;
    }
    case D_SCROLL:
    {
        const F64 f = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(f * (F64)std::max(0, mContentH - getRect().getHeight()));
        break;
    }
    default:
        break;
    }
}

void KVPadView::applyHit(const Hit& h, S32 x, S32 y)
{
    const std::string mode = modeName();
    switch (h.kind)
    {
    case H_DEVICE:
    {
        std::vector<Choice> choices;
        for (const LLGameControl::Device& d : LLGameControl::getDevices()) { choices.push_back({ d.getName(), d.getGUID() }); }
        if (!choices.empty()) { openPopup(h.rect, choices, mDeviceGuid, [this](const std::string& v) { mDeviceGuid = v; }); }
        break;
    }
    case H_CALIBRATE: autoCalibrate(); break;
    case H_RESTORE:
        restoreModeDefaults();
        if (const LLGameControl::Device* dev = selectedDevice())
        {
            LLGameControl::Options opt = dev->getOptions();
            opt.resetToDefaults();
            saveDevice(*dev, opt);
        }
        mToast = kvtr("Controller back at its defaults");
        mToastUntil = (F64)LLTimer::getElapsedSeconds() + 2.0;
        break;
    case H_MODE:
        mMode = h.a;
        mScroll = 0;
        break;
    case H_ENABLE: LLGameControl::setModeEnabled(mode, !LLGameControl::isModeEnabled(mode)); break;
    case H_PART:
    {
        const S32 p = h.a >= 0 ? h.a : partAt(x, y);
        if (p >= 0) { mPart = p; }
        break;
    }
    case H_ACTION:
    {
        const Input* in = &kPartInputs[mPart].inputs[h.a];
        openPopup(h.rect, actionChoices(in->axis), actionOf(*in), [this, in](const std::string& v) { setActionOf(*in, v); });
        break;
    }
    case H_INVERT:
    {
        const Input& in = kPartInputs[mPart].inputs[h.a];
        const std::string action = actionOf(in);
        if (!action.empty()) { LLGameControl::setAxisInvert(mode, action, !LLGameControl::getAxisInvert(mode, action)); }
        break;
    }
    case H_SPEED:
        mDragKind = D_SPEED;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_OPTION:
        if (h.a == 0) { LLGameControl::setFlycamRollAllowed(!LLGameControl::isFlycamRollAllowed()); }
        else if (h.a == 1) { LLGameControl::setFlycamCrosshairEnabled(!LLGameControl::isFlycamCrosshairEnabled()); }
        else if (h.a == 2) { LLGameControl::setFlycamHideCursorEnabled(!LLGameControl::isFlycamHideCursorEnabled()); }
        break;
    case H_FOLD: mFoldOpen[h.a] = !mFoldOpen[h.a]; break;
    case H_DZ:
    case H_OFFSET:
        mDragKind = h.kind == H_DZ ? D_DZ : D_OFFSET;
        mDragAxis = h.a;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_AXINV:
        if (const LLGameControl::Device* dev = selectedDevice())
        {
            LLGameControl::Options opt = dev->getOptions();
            if (h.a < (S32)opt.getAxisOptions().size())
            {
                opt.getAxisOptions()[h.a].mMultiplier = opt.getAxisOptions()[h.a].mMultiplier < 0 ? 1 : -1;
                saveDevice(*dev, opt);
            }
        }
        break;
    case H_MAPAXIS:
        if (const LLGameControl::Device* dev = selectedDevice())
        {
            std::vector<Choice> choices;
            for (S32 c = 0; c < 8; ++c) { choices.push_back({ kvtr(kAxisOutputNames[c]), llformat("%d", c) }); }
            const S32 axis = h.a;
            openPopup(h.rect, choices, llformat("%d", (S32)dev->getOptions().getAxisMap()[axis]), [this, axis](const std::string& v)
            {
                if (const LLGameControl::Device* d = selectedDevice())
                {
                    LLGameControl::Options opt = d->getOptions();
                    opt.getAxisMap()[axis] = (U8)std::atoi(v.c_str());
                    saveDevice(*d, opt);
                }
            });
        }
        break;
    case H_MAPBTN:
        if (const LLGameControl::Device* dev = selectedDevice())
        {
            std::vector<Choice> choices;
            for (const ButtonName& b : kMainButtons) { choices.push_back({ kvtr(b.label), llformat("%d", b.index) }); }
            for (const Input& in : kExtra) { choices.push_back({ kvtr(in.label), llformat("%d", in.index) }); }
            choices.push_back({ kvtr("Nothing"), llformat("%d", (S32)LLGameControl::NUM_BUTTONS) });
            const S32 button = h.a;
            openPopup(h.rect, choices, llformat("%d", (S32)dev->getOptions().getButtonMap()[button]), [this, button](const std::string& v)
            {
                if (const LLGameControl::Device* d = selectedDevice())
                {
                    LLGameControl::Options opt = d->getOptions();
                    opt.getButtonMap()[button] = (U8)std::atoi(v.c_str());
                    saveDevice(*d, opt);
                }
            });
        }
        break;
    case H_SERVER: LLGameControl::setSendToServer(!LLGameControl::sendToServer()); break;
    case H_SCROLL:
        mDragKind = D_SCROLL;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    default:
        break;
    }
}

bool KVPadView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mPopOpen)
    {
        for (auto it = mPopHits.rbegin(); it != mPopHits.rend(); ++it)
        {
            if (it->rect.pointInRect(x, y) && it->a >= 0 && it->a < (S32)mPopChoices.size())
            {
                const std::string value = mPopChoices[it->a].value;
                auto apply = mPopApply;
                mPopOpen = false;
                if (apply) { apply(value); }
                return true;
            }
        }
        mPopOpen = false;
        return true;
    }
    const Hit* found = nullptr;
    for (auto it = mHits.rbegin(); it != mHits.rend() && !found; ++it)
    {
        if (it->rect.pointInRect(x, y)) { found = &*it; }
    }
    if (!found) { return LLView::handleMouseDown(x, y, mask); }
    const Hit hit = *found;
    applyHit(hit, x, y);
    return true;
}

bool KVPadView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragKind != D_NONE)
    {
        mDragKind = D_NONE;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVPadView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragKind != D_NONE) { dragTo(x, y); }
    return true;
}

void KVPadView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVPadView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mPopOpen) { return true; }
    mScroll = std::max(0, mScroll + clicks * 54);
    return true;
}
