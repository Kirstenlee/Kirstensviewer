/**
 * @file llsetkeybinddialog.cpp
 * @brief LLSetKeyBindDialog class implementation.
 *
 * $LicenseInfo:firstyear=2019&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2019, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "llsetkeybinddialog.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfontdx.h"
#include "lleventtimer.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llui.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llkeyconflict.h"
#include "llviewercontrol.h"

namespace
{
    bool is_single_click(EMouseClickType clicktype)
    {
        return clicktype == CLICK_LEFT
            || clicktype == CLICK_RIGHT
            || clicktype == CLICK_MIDDLE;
    }

    EMouseClickType to_double_click(EMouseClickType clicktype)
    {
        switch (clicktype)
        {
        case CLICK_LEFT: return CLICK_DOUBLELEFT;
        case CLICK_RIGHT: return CLICK_DOUBLERIGHT;
        case CLICK_MIDDLE: return CLICK_DOUBLEMIDDLE;
        default: return CLICK_NONE;
        }
    }

    EMouseClickType to_single_click(EMouseClickType clicktype)
    {
        switch (clicktype)
        {
        case CLICK_DOUBLELEFT: return CLICK_LEFT;
        case CLICK_DOUBLERIGHT: return CLICK_RIGHT;
        case CLICK_DOUBLEMIDDLE: return CLICK_MIDDLE;
        default: return CLICK_NONE;
        }
    }

    bool is_double_click(EMouseClickType clicktype)
    {
        return clicktype == CLICK_DOUBLELEFT
            || clicktype == CLICK_DOUBLERIGHT
            || clicktype == CLICK_DOUBLEMIDDLE;
    }
}

class LLSetKeyBindDialog::Updater : public LLEventTimer
{
public:

    typedef std::function<void(EMouseClickType, MASK)> callback_t;

    Updater(callback_t cb, F32 period, EMouseClickType click, MASK mask)
        :LLEventTimer(period),
        mClick(click),
        mMask(mask),
        mCallback(cb)
    {
        mEventTimer.start();
    }

    virtual ~Updater(){}

protected:
    bool tick()
    {
        mCallback(mClick, mMask);
        // Deletes itseft after execution
        return true;
    }

private:
    EMouseClickType mClick;
    MASK mMask;
    callback_t mCallback;
};

bool LLSetKeyBindDialog::sRecordKeys = false;

LLSetKeyBindDialog::LLSetKeyBindDialog(const LLSD& key)
    : LLModalDialog(key),
    pParent(NULL),
    mKeyFilterMask(DEFAULT_KEY_FILTER),
    pUpdater(NULL),
    mLastMaskKey(0),
    mPendingMouseClick(CLICK_NONE),
    mContextConeOpacity(0.f),
    mContextConeInAlpha(CONTEXT_CONE_IN_ALPHA),
    mContextConeOutAlpha(CONTEXT_CONE_OUT_ALPHA),
    mContextConeFadeTime(CONTEXT_CONE_FADE_TIME)
{
}

LLSetKeyBindDialog::~LLSetKeyBindDialog()
{
}

//virtual
bool LLSetKeyBindDialog::postBuild()
{
    setFocus(true);
    gFocusMgr.setKeystrokesOnly(true);

    return true;
}

//virtual
void LLSetKeyBindDialog::onOpen(const LLSD& data)
{
     sRecordKeys = true;
     LLModalDialog::onOpen(data);
}

//virtual
void LLSetKeyBindDialog::onClose(bool app_quiting)
{
    sRecordKeys = false;
    mHeldMask = 0;
    if (pParent)
    {
        pParent->onCancelKeyBind();
        pParent = NULL;
    }
    if (pUpdater)
    {
        // Doubleclick timer has't fired, delete it
        delete pUpdater;
        pUpdater = NULL;
    }
    mPendingMouseClick = CLICK_NONE;
    LLModalDialog::onClose(app_quiting);
}

void LLSetKeyBindDialog::drawFrustum()
{
    static LLCachedControl<F32> max_opacity(gSavedSettings, "PickerContextOpacity", 0.4f);
    drawConeToOwner(mContextConeOpacity, max_opacity, mFrustumOrigin.get(), mContextConeFadeTime, mContextConeInAlpha, mContextConeOutAlpha);
}

//virtual
void LLSetKeyBindDialog::draw()
{
    drawFrustum();
    LLModalDialog::draw();
}

void LLSetKeyBindDialog::setParent(LLKeyBindResponderInterface* parent, LLView* frustum_origin, U32 key_mask)
{
    pParent = parent;
    mFrustumOrigin = frustum_origin->getHandle();
    mKeyFilterMask = key_mask;

    mApplyAll = false;
    mWarning.clear();
    mHeldMask = 0;
    const bool mouse = (key_mask & ALLOW_MOUSE) != 0;
    const bool keys = (key_mask & ALLOW_KEYS) != 0;
    if (mouse && keys) { mAllowed = "Any key, or a mouse button. A double click counts too."; }
    else if (keys) { mAllowed = "Any key."; }
    else { mAllowed = "A mouse button. A double click counts too."; }
}

// static
bool LLSetKeyBindDialog::recordKey(KEY key, MASK mask, bool down)
{
    if (sRecordKeys)
    {
        LLSetKeyBindDialog* dialog = LLFloaterReg::getTypedInstance<LLSetKeyBindDialog>("keybind_dialog", LLSD());
        if (dialog && dialog->getVisible())
        {
            return dialog->recordAndHandleKey(key, mask, down);
        }
        else
        {
            LL_WARNS() << "Key recording was set despite no open dialog" << LL_ENDL;
            sRecordKeys = false;
        }
    }
    return false;
}

bool LLSetKeyBindDialog::recordAndHandleKey(KEY key, MASK mask, bool down)
{
    // the modifier keys are shown as they are held
    mWarning.clear();
    mHeldMask = mask;
    if (!down)
    {
        if (key == KEY_SHIFT) { mHeldMask &= ~MASK_SHIFT; }
        if (key == KEY_CONTROL) { mHeldMask &= ~MASK_CONTROL; }
        if (key == KEY_ALT) { mHeldMask &= ~MASK_ALT; }
    }
    if ((key == 'Q' && mask == MASK_CONTROL)
        || key == KEY_ESCAPE)
    {
        sRecordKeys = false;
        closeFloater();
        return true;
    }

    if (key == KEY_DELETE)
    {
        setKeyBind(CLICK_NONE, KEY_NONE, MASK_NONE, false);
        sRecordKeys = false;
        closeFloater();
        return false;
    }

    // forbidden keys
    if (key == KEY_NONE
        || key == KEY_RETURN
        || key == KEY_BACKSPACE)
    {
        return false;
    }

    if (key == KEY_CONTROL || key == KEY_SHIFT || key == KEY_ALT)
    {
        // Mask keys get special treatment
        if ((mKeyFilterMask & ALLOW_MASKS) == 0)
        {
            // Masks by themself are not allowed
            return false;
        }
        if (down)
        {
            // Most keys are handled on 'down' event because menu is handled on 'down'
            // masks are exceptions to let other keys be handled
            mLastMaskKey = key;
            return false;
        }
        if (mLastMaskKey != key)
        {
            // This was mask+key combination that got rejected, don't handle mask's key
            // Or user did something like: press shift, press ctrl, release shift
            return false;
        }
        // Mask up event often generates things like 'shift key + shift mask', filter it out.
        if (key == KEY_CONTROL)
        {
            mask &= ~MASK_CONTROL;
        }
        if (key == KEY_SHIFT)
        {
            mask &= ~MASK_SHIFT;
        }
        if (key == KEY_ALT)
        {
            mask &= ~MASK_ALT;
        }
    }
    if ((mKeyFilterMask & ALLOW_KEYS) == 0)
    {
        // basic keys not allowed
        return false;
    }
    else if ((mKeyFilterMask & ALLOW_MASK_KEYS) == 0 && mask != 0)
    {
        // masked keys not allowed
        return false;
    }

    if (LLKeyConflictHandler::isReservedByMenu(key, mask))
    {
        mWarning = LLKeyboard::stringFromAccelerator(mask, key) + " belongs to a menu. Try another key.";
        mLastMaskKey = 0;
        return true;
    }

    setKeyBind(CLICK_NONE, key, mask, mApplyAll);
    // Note/Todo: To warranty zero interference we should also consume
    // an 'up' event if we recorded on 'down', not just close floater
    // on first recorded combination.
    sRecordKeys = false;
    closeFloater();
    return true;
}

bool LLSetKeyBindDialog::handleAnyMouseClick(S32 x, S32 y, MASK mask, EMouseClickType clicktype, bool down)
{
    bool result = false;
    if (!pParent)
    {
        // we already processed 'down' event, this is 'up', consume
        closeFloater();
        result = true;
    }

    // Resolve explicit double click.
    if (!result && down && is_double_click(clicktype))
    {
        if (pUpdater && mPendingMouseClick == to_single_click(clicktype))
        {
            delete pUpdater;
            pUpdater = NULL;
            mPendingMouseClick = CLICK_NONE;
        }

        if ((mKeyFilterMask & ALLOW_MOUSE) != 0
            && (clicktype != CLICK_DOUBLERIGHT || mask != 0) // reassigning menu button is not supported
            && ((mKeyFilterMask & ALLOW_MASK_MOUSE) != 0 || mask == 0))
        {
            setKeyBind(clicktype, KEY_NONE, mask, mApplyAll);
            result = true;
            closeFloater();
        }
    }

    if (!result && clicktype == CLICK_LEFT)
    {
        // try handling buttons first
        if (down)
        {
            result = LLView::handleMouseDown(x, y, mask);
        }
        else
        {
            result = LLView::handleMouseUp(x, y, mask);
        }
        if (result)
        {
            setFocus(true);
            gFocusMgr.setKeystrokesOnly(true);
        }
    }

    // If another same-button down happens while waiting, treat it as a double click.
    if (!result
        && down
        && is_single_click(clicktype)
        && pUpdater
        && mPendingMouseClick == clicktype)
    {
        EMouseClickType double_click = to_double_click(clicktype);
        if (double_click != CLICK_NONE
            && (mKeyFilterMask & ALLOW_MOUSE) != 0
            && (double_click != CLICK_DOUBLERIGHT || mask != 0)
            && ((mKeyFilterMask & ALLOW_MASK_MOUSE) != 0 || mask == 0))
        {
            delete pUpdater;
            pUpdater = NULL;
            mPendingMouseClick = CLICK_NONE;

            setKeyBind(double_click, KEY_NONE, mask, mApplyAll);
            result = true;
        }
    }

    // Start delayed single-click handling for left/right/middle.
    if (!result
        && down
        && is_single_click(clicktype)
        && ((mKeyFilterMask & ALLOW_MOUSE) != 0)
        && (clicktype != CLICK_RIGHT || mask != 0) // reassigning menu button is not supported
        && ((mKeyFilterMask & ALLOW_MASK_MOUSE) != 0 || mask == 0)
        && ((clicktype != CLICK_LEFT) || (mask & (MASK_SHIFT | MASK_CONTROL)) == 0) // ignore selection related combinations for left
        )
    {
        if (!pUpdater)
        {
            // Note: default doubleclick time is 500ms, but can stretch up to 5s
            pUpdater = new Updater(boost::bind(&onClickTimeout, this, _1, _2), 0.7f, clicktype, mask);
            mPendingMouseClick = clicktype;
        }
        result = true;
    }

    // Consume up while waiting for possible double click
    if (!result && !down && pUpdater && mPendingMouseClick == clicktype)
    {
        result = true;
    }

    if (!result
        && (clicktype != CLICK_LEFT) // subcases were handled above
        && ((mKeyFilterMask & ALLOW_MOUSE) != 0)
        && (clicktype != CLICK_RIGHT || mask != 0) // reassigning menu button is not supported
        && ((mKeyFilterMask & ALLOW_MASK_MOUSE) != 0 || mask == 0)) // reserved for selection
    {
        setKeyBind(clicktype, KEY_NONE, mask, mApplyAll);
        result = true;
        if (!down)
        {
            // wait for 'up' event before closing
            // alternative: set pUpdater
            closeFloater();
        }
    }

    return result;
}

//static
void LLSetKeyBindDialog::onCancel(void* user_data)
{
    LLSetKeyBindDialog* self = (LLSetKeyBindDialog*)user_data;
    self->closeFloater();
}

//static
void LLSetKeyBindDialog::onBlank(void* user_data)
{
    LLSetKeyBindDialog* self = (LLSetKeyBindDialog*)user_data;

    self->setKeyBind(CLICK_NONE, KEY_NONE, MASK_NONE, self->mApplyAll);
    self->closeFloater();
}

//static
void LLSetKeyBindDialog::onDefault(void* user_data)
{
    LLSetKeyBindDialog* self = (LLSetKeyBindDialog*)user_data;
    if (self->pParent)
    {
        self->pParent->onDefaultKeyBind(self->mApplyAll);
        self->pParent = NULL;
    }
    self->closeFloater();
}

//static
void LLSetKeyBindDialog::onClickTimeout(void* user_data, EMouseClickType clicktype, MASK mask)
{
    LLSetKeyBindDialog* self = (LLSetKeyBindDialog*)user_data;

    // timer will delete itself after timeout
    self->pUpdater = NULL;
    self->mPendingMouseClick = CLICK_NONE;

    self->setKeyBind(clicktype, KEY_NONE, mask, self->mApplyAll);
    self->closeFloater();
}

void LLSetKeyBindDialog::setKeyBind(EMouseClickType click, KEY key, MASK mask, bool all_modes)
{
    if (pParent)
    {
        pParent->onSetKeyBind(click, key, mask, all_modes);
        pParent = NULL;
    }
}

void LLSetKeyBindDialog::setEditing(const std::string& action, const std::string& context, const std::string& current)
{
    mAction = action;
    mContext = context;
    mCurrent = current;
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn "set a key" window                               |
// |                                                                          |
// | What is being set, what it is now, a prompt that shows the modifier keys |
// | as they are held, a warning when a key belongs to a menu, and the four   |
// | ways out: a key, Clear, Default or Cancel. The window's behaviour is the |
// | dialog's own; this is only how it looks.                                 |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kDlgBg(0.024f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kDlgGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kDlgText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDlgDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kDlgMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kDlgWarn(1.f, 0.706f, 0.329f, 1.f);

    enum DlgHit { DH_ALL, DH_CLEAR, DH_DEFAULT, DH_CANCEL };

    struct DlgRegion
    {
        LLRect rect;
        S32 kind = 0;
    };

    void dlgDisc(F32 cx, F32 cy, F32 radius, const LLColor4& color)
    {
        constexpr int kSegments = 32;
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
}

class KVKeyDialogView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVKeyDialogView(const Params& p) : LLView(p) {}

private:
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    void chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint);

    std::vector<DlgRegion> mRegions;
    TextList mText;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
};

static LLDefaultChildRegistry::Register<KVKeyDialogView> r_keydlg("kv_keybind_view");

void KVKeyDialogView::chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint)
{
    dx_rect_2d(r, on ? withAlpha(tint, 0.34f) : (hover ? withAlpha(tint, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on || hover ? withAlpha(tint, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kDlgText : kDlgDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVKeyDialogView::draw()
{
    LLSetKeyBindDialog* dlg = getParentByType<LLSetKeyBindDialog>();
    if (!dlg)
    {
        LLView::draw();
        return;
    }
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), a, b);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 lh = std::max(sm->getLineHeight(), 10);

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mRegions.clear();
    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kDlgBg, true);
    dx_rect_2d(rect, withAlpha(a, 0.55f), false);
    const S32 pad = 16;
    S32 y = H - 14;

    // what is being set, and in which mode
    addText(mText, "SET A KEY", sm, pad, y, kDlgMute);
    if (!dlg->getContext().empty()) { addText(mText, dlg->getContext(), sm, W - pad, y, kDlgMute, LLFontDX::RIGHT); }
    y -= lh + 6;
    addText(mText, fitText(big, dlg->getAction().empty() ? std::string("A trigger") : dlg->getAction(), W - 2 * pad), big, pad, y, kDlgText);
    y -= big->getLineHeight() + 4;

    // what it is now
    {
        addText(mText, "Now", sm, pad, y - 10, kDlgMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string cur = dlg->getCurrent().empty() ? std::string("not set") : dlg->getCurrent();
        const S32 cw = std::max(40, sm->getWidth(cur) + 18);
        const LLRect cr(pad + 36, y, pad + 36 + cw, y - 20);
        const bool empty = dlg->getCurrent().empty();
        fillChamfer(cr, 3, empty ? LLColor4(1.f, 1.f, 1.f, 0.04f) : LLColor4(1.f, 1.f, 1.f, 0.10f), LLColor4(1.f, 1.f, 1.f, 0.03f));
        outlineChamfer(cr, 3, LLColor4(1.f, 1.f, 1.f, 0.24f));
        addText(mText, cur, sm, (cr.mLeft + cr.mRight) / 2, (cr.mTop + cr.mBottom) / 2, empty ? kDlgMute : kDlgText, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    y -= 30;

    // the prompt: waiting for the new key
    {
        const S32 ph = 92;
        const LLRect zone(pad, y, W - pad, y - ph);
        const F32 breath = 0.5f + 0.5f * std::sin((F32)LLTimer::getElapsedSeconds() * 3.0f);
        fillChamfer(zone, 6, mix(kDlgGlass, a, 0.10f), mix(kDlgGlass, a, 0.04f));
        outlineChamfer(zone, 6, withAlpha(a, 0.35f + 0.4f * breath));
        const bool waiting_double = dlg->waitingForDoubleClick();
        addText(mText, waiting_double ? "Click again for a double click" : "Press the new key", bold, (zone.mLeft + zone.mRight) / 2, zone.mTop - 14, kDlgText, LLFontDX::HCENTER);
        // the modifier keys light as they are held
        static const struct { MASK mask; const char* label; } kMods[3] = { { MASK_SHIFT, "Shift" }, { MASK_CONTROL, "Ctrl" }, { MASK_ALT, "Alt" } };
        S32 total = 0;
        for (const auto& m : kMods) { total += sm->getWidth(m.label) + 26 + 6; }
        S32 mx = (zone.mLeft + zone.mRight) / 2 - total / 2;
        for (const auto& m : kMods)
        {
            const S32 w = sm->getWidth(m.label) + 26;
            const LLRect r(mx, zone.mTop - 38, mx + w, zone.mTop - 38 - 22);
            const bool held = (dlg->getHeldMask() & m.mask) != 0;
            fillChamfer(r, 3, held ? withAlpha(a, 0.55f) : LLColor4(1.f, 1.f, 1.f, 0.06f), held ? withAlpha(a, 0.3f) : LLColor4(1.f, 1.f, 1.f, 0.02f));
            outlineChamfer(r, 3, held ? withAlpha(a, 1.f) : LLColor4(1.f, 1.f, 1.f, 0.2f));
            addText(mText, m.label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, held ? kDlgText : kDlgMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
            mx += w + 6;
        }
        addText(mText, fitText(sm, dlg->getAllowedText(), W - 2 * pad - 20), sm, (zone.mLeft + zone.mRight) / 2, zone.mBottom + 16, kDlgDim, LLFontDX::HCENTER);
        y -= ph + 8;
    }
    // a key that belongs to a menu
    if (!dlg->getWarning().empty())
    {
        const LLRect wr(pad, y, W - pad, y - (lh + 10));
        dx_rect_2d(wr, withAlpha(kDlgWarn, 0.10f), true);
        dx_rect_2d(wr, withAlpha(kDlgWarn, 0.5f), false);
        addText(mText, fitText(sm, dlg->getWarning(), W - 2 * pad - 16), sm, wr.mLeft + 8, (wr.mTop + wr.mBottom) / 2, kDlgText, LLFontDX::LEFT, LLFontDX::VCENTER);
        y -= lh + 16;
    }

    // use it in every mode
    {
        const S32 rh = lh + 12;
        const LLRect row(pad, y, W - pad, y - rh);
        const S32 mid = y - rh / 2;
        if (over(row)) { dx_rect_2d(row, LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
        addText(mText, "Use it in every mode", sm, pad + 6, mid, kDlgText, LLFontDX::LEFT, LLFontDX::VCENTER);
        const bool state = dlg->applyAll();
        const S32 right = W - pad - 6;
        const S32 L = right - 34;
        const LLColor4 track = state ? mix(kDlgGlass, a, 0.8f) : mix(kDlgGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.17f);
        const LLColor4 rim = mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), state ? 0.35f : 0.22f);
        dlgDisc((F32)L + 8.f, (F32)mid, 9.f, rim);
        dlgDisc((F32)right - 8.f, (F32)mid, 9.f, rim);
        dx_rect_2d(LLRect(L + 8, mid + 9, right - 8, mid - 9), rim, true);
        dlgDisc((F32)L + 8.f, (F32)mid, 8.f, track);
        dlgDisc((F32)right - 8.f, (F32)mid, 8.f, track);
        dx_rect_2d(LLRect(L + 8, mid + 8, right - 8, mid - 8), track, true);
        const F32 kx = state ? (F32)right - 8.f : (F32)L + 8.f;
        dlgDisc(kx, (F32)mid - 0.5f, 6.6f, LLColor4(0.f, 0.f, 0.f, 0.35f));
        dlgDisc(kx, (F32)mid, 5.8f, state ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.80f, 0.85f, 0.92f, 1.f));
        DlgRegion reg;
        reg.rect = row;
        reg.kind = DH_ALL;
        mRegions.push_back(reg);
        if (over(row)) { setToolTip(LLStringExplicit("The viewer has different keys for different things you do in the world. This sets the same key in all of them.")); }
        y -= rh + 6;
    }

    // the way out
    {
        const S32 ch = lh + 12;
        addText(mText, "Esc cancels, Delete clears", sm, pad + 2, y - ch / 2, kDlgMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        S32 right = W - pad;
        static const struct { const char* label; S32 kind; } kButtons[3] = { { "Cancel", DH_CANCEL }, { "Default", DH_DEFAULT }, { "Clear", DH_CLEAR } };
        for (const auto& btn : kButtons)
        {
            const S32 w = sm->getWidth(btn.label) + 26;
            const LLRect r(right - w, y, right, y - ch);
            chip(r, btn.label, false, over(r), a);
            DlgRegion reg;
            reg.rect = r;
            reg.kind = btn.kind;
            mRegions.push_back(reg);
            right -= w + 6;
        }
    }
    flushText(mText);
}

// a click on one of the controls is handled here; any other click is left to the dialog, where it is a mouse button to bind
bool KVKeyDialogView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLSetKeyBindDialog* dlg = getParentByType<LLSetKeyBindDialog>();
    if (!dlg) { return false; }
    for (auto it = mRegions.rbegin(); it != mRegions.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        switch (it->kind)
        {
        case DH_ALL: dlg->setApplyAll(!dlg->applyAll()); break;
        case DH_CLEAR: dlg->clearBinding(); break;
        case DH_DEFAULT: dlg->useDefault(); break;
        case DH_CANCEL: dlg->cancelDialog(); break;
        default: break;
        }
        return true;
    }
    return false;
}

bool KVKeyDialogView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVKeyDialogView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}
