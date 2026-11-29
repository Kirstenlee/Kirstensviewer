/**
 * @file kvprefskeys.cpp
 * @brief The keyboard page of S24 Preferences: key bindings by function, over a map of the keyboard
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
#include "kvprefskeysdata.h"
#include "kvprefspage.h"
#include "kvuidraw.h"
#include "llfloater.h"
#include "llfloaterpreference.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llkeyconflict.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llsetkeybinddialog.h"
#include "lltimer.h"
#include "llui.h"
#include "llviewercontrol.h"

#include <array>
#include <map>
#include <set>

// +--------------------------------------------------------------------------+
// | The keyboard page                                                        |
// |                                                                          |
// | The bindings themselves are kept by LLKeyConflictHandler, one for each   |
// | mode, exactly as the old Controls tab did; this page is only how they    |
// | are shown and changed. A key cap or a key chip opens the same "press the |
// | new key" window as before.                                               |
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
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);

    constexpr S32 kPad = 14;
    constexpr S32 kGap = 10;
    constexpr S32 kMinCard = 360;

    struct ModeInfo
    {
        const char* title;
        LLKeyConflictHandler::ESourceMode mode;
    };
    const ModeInfo kModes[5] =
    {
        { KVTR_NOOP("Third person"), LLKeyConflictHandler::MODE_THIRD_PERSON },
        { KVTR_NOOP("Mouselook"), LLKeyConflictHandler::MODE_FIRST_PERSON },
        { KVTR_NOOP("Editing avatar"), LLKeyConflictHandler::MODE_EDIT_AVATAR },
        { KVTR_NOOP("Sitting"), LLKeyConflictHandler::MODE_SITTING },
        { KVTR_NOOP("Flycam"), LLKeyConflictHandler::MODE_FLYCAM },
    };
    constexpr S32 kModeCount = 5;

    // a key of the keyboard map: what it is, what it says, and where it sits (in key widths from the top left)
    struct Cap
    {
        KEY key;
        EMouseClickType mouse;
        const char* label;
        F32 x;
        F32 y;
        F32 w;
    };
    const Cap kCaps[] =
    {
        { '1', CLICK_NONE, "1", 0.f, 0.f, 1.f }, { '2', CLICK_NONE, "2", 1.f, 0.f, 1.f }, { '3', CLICK_NONE, "3", 2.f, 0.f, 1.f }, { '4', CLICK_NONE, "4", 3.f, 0.f, 1.f },
        { '5', CLICK_NONE, "5", 4.f, 0.f, 1.f }, { '6', CLICK_NONE, "6", 5.f, 0.f, 1.f }, { '7', CLICK_NONE, "7", 6.f, 0.f, 1.f }, { '8', CLICK_NONE, "8", 7.f, 0.f, 1.f },
        { '9', CLICK_NONE, "9", 8.f, 0.f, 1.f }, { '0', CLICK_NONE, "0", 9.f, 0.f, 1.f },
        { 'Q', CLICK_NONE, "Q", 0.5f, 1.f, 1.f }, { 'W', CLICK_NONE, "W", 1.5f, 1.f, 1.f }, { 'E', CLICK_NONE, "E", 2.5f, 1.f, 1.f }, { 'R', CLICK_NONE, "R", 3.5f, 1.f, 1.f },
        { 'T', CLICK_NONE, "T", 4.5f, 1.f, 1.f }, { 'Y', CLICK_NONE, "Y", 5.5f, 1.f, 1.f }, { 'U', CLICK_NONE, "U", 6.5f, 1.f, 1.f }, { 'I', CLICK_NONE, "I", 7.5f, 1.f, 1.f },
        { 'O', CLICK_NONE, "O", 8.5f, 1.f, 1.f }, { 'P', CLICK_NONE, "P", 9.5f, 1.f, 1.f },
        { 'A', CLICK_NONE, "A", 0.8f, 2.f, 1.f }, { 'S', CLICK_NONE, "S", 1.8f, 2.f, 1.f }, { 'D', CLICK_NONE, "D", 2.8f, 2.f, 1.f }, { 'F', CLICK_NONE, "F", 3.8f, 2.f, 1.f },
        { 'G', CLICK_NONE, "G", 4.8f, 2.f, 1.f }, { 'H', CLICK_NONE, "H", 5.8f, 2.f, 1.f }, { 'J', CLICK_NONE, "J", 6.8f, 2.f, 1.f }, { 'K', CLICK_NONE, "K", 7.8f, 2.f, 1.f },
        { 'L', CLICK_NONE, "L", 8.8f, 2.f, 1.f }, { KEY_RETURN, CLICK_NONE, "Enter", 9.8f, 2.f, 1.6f },
        { 'Z', CLICK_NONE, "Z", 1.3f, 3.f, 1.f }, { 'X', CLICK_NONE, "X", 2.3f, 3.f, 1.f }, { 'C', CLICK_NONE, "C", 3.3f, 3.f, 1.f }, { 'V', CLICK_NONE, "V", 4.3f, 3.f, 1.f },
        { 'B', CLICK_NONE, "B", 5.3f, 3.f, 1.f }, { 'N', CLICK_NONE, "N", 6.3f, 3.f, 1.f }, { 'M', CLICK_NONE, "M", 7.3f, 3.f, 1.f },
        { ' ', CLICK_NONE, "Space", 2.3f, 4.f, 6.f },
        { KEY_HOME, CLICK_NONE, "Home", 12.f, 0.f, 1.f }, { KEY_END, CLICK_NONE, "End", 13.f, 0.f, 1.f }, { KEY_PAGE_UP, CLICK_NONE, "PgUp", 14.f, 0.f, 1.f },
        { KEY_PAGE_DOWN, CLICK_NONE, "PgDn", 15.f, 0.f, 1.f },
        { KEY_UP, CLICK_NONE, "Up", 13.f, 2.f, 1.f }, { KEY_LEFT, CLICK_NONE, "Left", 12.f, 3.f, 1.f }, { KEY_DOWN, CLICK_NONE, "Down", 13.f, 3.f, 1.f },
        { KEY_RIGHT, CLICK_NONE, "Right", 14.f, 3.f, 1.f }, { KEY_DIVIDE, CLICK_NONE, "Num /", 12.f, 1.f, 1.5f },
        { KEY_NONE, CLICK_LEFT, "LMB", 12.f, 4.f, 1.f }, { KEY_NONE, CLICK_MIDDLE, "MMB", 13.f, 4.f, 1.f }, { KEY_NONE, CLICK_RIGHT, "RMB", 14.f, 4.f, 1.f },
    };
    constexpr S32 kCapCount = (S32)(sizeof(kCaps) / sizeof(kCaps[0]));

    LLColor4 fromRgb(U32 rgb, F32 a = 1.f)
    {
        return LLColor4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    }

    std::string lower(std::string s)
    {
        LLStringUtil::toLower(s);
        return s;
    }

    std::vector<std::string> wrapWords(const LLFontDX* font, const std::string& text, S32 max_w)
    {
        return kvui::wrapUtf8(font, text, max_w);
    }

    enum HitKind { H_MODE, H_LAYER, H_RESTORE, H_SLOT, H_RESET, H_ROW, H_UNDO, H_FOLD, H_SCROLL };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
    };

    typedef std::array<LLKeyData, 3> slots_t;

    // the three bindings of one action, kept to restore it
    struct Snap
    {
        std::string cmd;
        slots_t slots;
    };
}

class KVKeysView : public KVPrefsPage, public LLKeyBindResponderInterface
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

    void setQuery(const std::string& query) override { mQuery = query; }
    S32 changeCount() const override;
    S32 minWidth() const override;
    void applyChanges() override;
    void cancelChanges() override;

    // from the "press the new key" window
    void onCancelKeyBind() override { mEditCmd.clear(); }
    void onDefaultKeyBind(bool all_modes) override;
    bool onSetKeyBind(EMouseClickType click, KEY key, MASK mask, bool all_modes) override;

protected:
    friend class LLUICtrlFactory;
    KVKeysView(const Params& p) : KVPrefsPage(p) {}

private:
    LLKeyConflictHandler& handler(S32 m) { return mHandler[kModes[m].mode]; }
    void ensureLoaded(S32 m);
    bool shown(S32 m, S32 cmd);
    bool customised(S32 m, const std::string& name);
    bool differs(S32 m, const std::string& name);
    static unsigned char filesOf(S32 m);
    void takeSnap(S32 m, const std::string& name, Snap& s);
    void restoreSnap(S32 m, const Snap& s);
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    void chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint);
    static void resetIcon(S32 cx, S32 cy, bool hover);
    void drawMap(S32 x, S32 y, S32 w);
    S32 mapHeight(S32 w) const;
    S32 drawCommands(S32 x, S32 y, S32 w);
    void beginEdit(S32 cmd, S32 slot);
    S32 cmdIndex(const std::string& name) const;
    void afterBindingChange(const std::string& name, EMouseClickType click, bool all_modes);

    LLKeyConflictHandler mHandler[LLKeyConflictHandler::MODE_COUNT];
    bool mLoaded[LLKeyConflictHandler::MODE_COUNT] = {};
    std::map<std::string, slots_t> mOpen[LLKeyConflictHandler::MODE_COUNT];     // what each mode held when it was loaded
    S32 mMode = 0;                  // index into kModes
    bool mLayer[3] = { false, false, false };   // show keys with Shift, Ctrl, Alt
    bool mFoldOpen = false;
    std::string mQuery;
    std::string mEditCmd;
    S32 mEditSlot = 0;
    S32 mEditMode = 0;
    std::string mNotice;
    std::vector<Snap> mUndo;
    S32 mUndoMode = 0;
    std::string mHoverCmd;
    F64 mArmedUntil = 0.0;

    std::vector<Hit> mHits;
    TextList mText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBh = 15;
    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    bool mDragging = false;
    LLRect mDragRect;
};

static LLDefaultChildRegistry::Register<KVKeysView> r("kv_keys_view");

// +--------------------------------------------------------------------------+
// | THE BINDINGS                                                             |
// +--------------------------------------------------------------------------+

void KVKeysView::ensureLoaded(S32 m)
{
    const S32 mode = (S32)kModes[m].mode;
    if (mLoaded[mode]) { return; }
    mLoaded[mode] = true;
    handler(m).loadFromSettings(kModes[m].mode);
    // remember what the mode held, to count and show what changes
    mOpen[mode].clear();
    for (S32 c = 0; c < kvkeys::kCmdCount; ++c)
    {
        slots_t s;
        for (S32 i = 0; i < 3; ++i) { s[i] = handler(m).getControl(kvkeys::kCmds[c].name, i); }
        mOpen[mode][kvkeys::kCmds[c].name] = s;
    }
}

// the old table files decided which actions a mode lists
unsigned char KVKeysView::filesOf(S32 m)
{
    switch (kModes[m].mode)
    {
    case LLKeyConflictHandler::MODE_FIRST_PERSON: return kvkeys::F_MOVEMENT | kvkeys::F_MEDIA;
    case LLKeyConflictHandler::MODE_FLYCAM: return kvkeys::F_FLYCAM;
    default: return kvkeys::F_MOVEMENT | kvkeys::F_CAMERA | kvkeys::F_EDITING | kvkeys::F_MEDIA;
    }
}

// an action that is a placeholder (not assignable and empty) is not listed
bool KVKeysView::shown(S32 m, S32 cmd)
{
    const kvkeys::Cmd& c = kvkeys::kCmds[cmd];
    if (!(c.files & filesOf(m))) { return false; }
    LLKeyConflictHandler& h = handler(m);
    return h.canAssignControl(c.name) || !h.isControlEmpty(c.name);
}

// differs from the default binding
bool KVKeysView::customised(S32 m, const std::string& name)
{
    LLKeyConflictHandler& h = handler(m);
    for (S32 i = 0; i < 3; ++i)
    {
        if (h.getControl(name, i) != h.getDefaultControl(name, i)) { return true; }
    }
    return false;
}

// differs from what the mode held when it was loaded
bool KVKeysView::differs(S32 m, const std::string& name)
{
    const S32 mode = (S32)kModes[m].mode;
    const auto it = mOpen[mode].find(name);
    if (it == mOpen[mode].end()) { return false; }
    for (S32 i = 0; i < 3; ++i)
    {
        if (handler(m).getControl(name, i) != it->second[i]) { return true; }
    }
    return false;
}

// the keyboard map at its smallest key size, or the row of modes, whichever is wider
S32 KVKeysView::minWidth() const
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 modes = 0;
    for (S32 m = 0; m < kModeCount; ++m) { modes += sm->getWidth(kvtr(kModes[m].title)) + 22 + 4; }
    return std::max(2 * kPad + 8 + 2 * kPad + 15 * 4 + 16 * 30, 2 * kPad + 8 + modes);
}

S32 KVKeysView::changeCount() const
{
    KVKeysView* self = const_cast<KVKeysView*>(this);
    S32 n = 0;
    for (S32 m = 0; m < kModeCount; ++m)
    {
        if (!mLoaded[(S32)kModes[m].mode]) { continue; }
        for (S32 c = 0; c < kvkeys::kCmdCount; ++c)
        {
            if (self->differs(m, kvkeys::kCmds[c].name)) { ++n; }
        }
    }
    return n;
}

// Done: what was bound is kept, and each mode reloads from the saved settings
void KVKeysView::applyChanges()
{
    for (S32 m = 0; m < kModeCount; ++m)
    {
        const S32 mode = (S32)kModes[m].mode;
        if (!mLoaded[mode]) { continue; }
        if (handler(m).hasUnsavedChanges()) { handler(m).saveToSettings(); }
        handler(m).clear();
        mLoaded[mode] = false;
    }
    mUndo.clear();
    mNotice.clear();
}

// Revert: whatever was changed is dropped
void KVKeysView::cancelChanges()
{
    for (S32 m = 0; m < kModeCount; ++m)
    {
        const S32 mode = (S32)kModes[m].mode;
        if (!mLoaded[mode]) { continue; }
        if (handler(m).hasUnsavedChanges())
        {
            handler(m).clear();
            mLoaded[mode] = false;
        }
    }
    mUndo.clear();
    mNotice.clear();
}

S32 KVKeysView::cmdIndex(const std::string& name) const
{
    for (S32 c = 0; c < kvkeys::kCmdCount; ++c)
    {
        if (name == kvkeys::kCmds[c].name) { return c; }
    }
    return -1;
}

void KVKeysView::takeSnap(S32 m, const std::string& name, Snap& s)
{
    s.cmd = name;
    for (S32 i = 0; i < 3; ++i) { s.slots[i] = handler(m).getControl(name, i); }
}

// puts an action's three bindings back as they were
void KVKeysView::restoreSnap(S32 m, const Snap& s)
{
    for (S32 i = 0; i < 3; ++i) { handler(m).clearControl(s.cmd, i); }
}

// opens the window that waits for the new key
void KVKeysView::beginEdit(S32 cmd, S32 slot)
{
    LLSetKeyBindDialog* dialog = LLFloaterReg::getTypedInstance<LLSetKeyBindDialog>("keybind_dialog", LLSD());
    if (!dialog) { return; }
    mEditCmd = kvkeys::kCmds[cmd].name;
    mEditSlot = slot;
    mEditMode = mMode;
    dialog->setParent(this, this, DEFAULT_KEY_FILTER);
    dialog->setEditing(kvtr(kvkeys::kCmds[cmd].label), kvtr(kModes[mMode].title), handler(mMode).getControl(mEditCmd, slot).isEmpty() ? std::string() : handler(mMode).getControlString(mEditCmd, slot));
    LLFloater* root = gFloaterView->getParentFloater(this);
    if (root) { root->addDependentFloater(dialog); }
    dialog->openFloater();
    dialog->setFocus(true);
}

// the click actions in Move & View read the third person bindings of walk_to, teleport_to and the left button
void KVKeysView::afterBindingChange(const std::string& name, EMouseClickType click, bool all_modes)
{
    if ((kModes[mMode].mode == LLKeyConflictHandler::MODE_THIRD_PERSON || all_modes)
        && (name == "walk_to" || name == "teleport_to" || click == CLICK_LEFT || click == CLICK_DOUBLELEFT))
    {
    }
}

bool KVKeysView::onSetKeyBind(EMouseClickType click, KEY key, MASK mask, bool all_modes)
{
    if (mEditCmd.empty()) { return true; }
    const S32 m = mEditMode;
    if (!handler(m).canAssignControl(mEditCmd)) { return true; }

    if (all_modes)
    {
        for (S32 k = 0; k < kModeCount; ++k)
        {
            ensureLoaded(k);
            handler(k).registerControl(mEditCmd, mEditSlot, click, key, mask, true);
            handler(k).saveToSettings(true);
        }
        mUndo.clear();
        mNotice.clear();
    }
    else
    {
        // whatever else the mode had on this key gives it up; remember both so it can be undone
        std::string loser;
        if (click != CLICK_NONE || key != KEY_NONE)
        {
            for (S32 c = 0; c < kvkeys::kCmdCount; ++c)
            {
                const std::string name = kvkeys::kCmds[c].name;
                if (name != mEditCmd && shown(m, c) && handler(m).canHandleControl(name, click, key, mask)) { loser = name; break; }
            }
        }
        mUndo.clear();
        mUndoMode = m;
        Snap mine;
        takeSnap(m, mEditCmd, mine);
        mUndo.push_back(mine);
        if (!loser.empty())
        {
            Snap theirs;
            takeSnap(m, loser, theirs);
            mUndo.push_back(theirs);
        }
        handler(m).registerControl(mEditCmd, mEditSlot, click, key, mask, true);
        handler(m).saveToSettings(true);
        if (!loser.empty())
        {
            const kvkeys::Cmd& lc = kvkeys::kCmds[cmdIndex(loser)];
            const kvkeys::Cmd& mc = kvkeys::kCmds[cmdIndex(mEditCmd)];
            mNotice = kvtrf("[OLD] gave up that key. It now does [NEW].", { { "[OLD]", kvtr(lc.label) }, { "[NEW]", kvtr(mc.label) } });
        }
        else
        {
            mNotice.clear();
            mUndo.clear();
        }
    }
    afterBindingChange(mEditCmd, click, all_modes);
    return true;
}

void KVKeysView::onDefaultKeyBind(bool all_modes)
{
    if (mEditCmd.empty()) { return; }
    const S32 m = mEditMode;
    if (!handler(m).canAssignControl(mEditCmd)) { return; }
    if (all_modes)
    {
        for (S32 k = 0; k < kModeCount; ++k)
        {
            ensureLoaded(k);
            handler(k).resetToDefault(mEditCmd, mEditSlot);
            handler(k).saveToSettings(true);
        }
    }
    else
    {
        handler(m).resetToDefault(mEditCmd, mEditSlot);
        handler(m).saveToSettings(true);
    }
    mUndo.clear();
    mNotice.clear();
    afterBindingChange(mEditCmd, CLICK_NONE, all_modes);
}

// +--------------------------------------------------------------------------+
// | DRAWING                                                                  |
// +--------------------------------------------------------------------------+

void KVKeysView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    mHits.push_back(h);
}

void KVKeysView::chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint)
{
    dx_rect_2d(r, on ? withAlpha(tint, 0.30f) : (hover ? withAlpha(tint, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on || hover ? withAlpha(tint, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// a small counter-clockwise arrow: "back to the default"
void KVKeysView::resetIcon(S32 cx, S32 cy, bool hover)
{
    const LLColor4 c = hover ? kText : kWarn;
    std::vector<LLVector2> arc;
    for (S32 k = 0; k <= 9; ++k)
    {
        const F32 a = 0.6f + 4.6f * (F32)k / 9.f;
        arc.push_back(LLVector2((F32)cx + std::cos(a) * 4.5f, (F32)cy + std::sin(a) * 4.5f));
    }
    ribbon(arc, 0.6f, c);
    const LLVector2& e = arc.back();
    dx_triangle_2d((S32)e.mV[0] - 3, (S32)e.mV[1] + 1, (S32)e.mV[0] + 3, (S32)e.mV[1] + 2, (S32)e.mV[0], (S32)e.mV[1] - 4, c, true);
}

// the size of one key: the widest row (Home to Right, 16 keys with 15 gaps) has to fit between the card's paddings
static S32 mapUnit(S32 w)
{
    return std::clamp((w - 2 * kPad - 15 * 4) / 16, 30, 40);
}

S32 KVKeysView::mapHeight(S32 w) const
{
    const S32 unit = mapUnit(w);
    return 5 * (unit + 4) + 8;
}

// the keyboard: every key that does something in this mode lights in the colour of its function
void KVKeysView::drawMap(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 unit = mapUnit(w);
    const S32 gap = 4;
    const MASK want = (mLayer[0] ? MASK_SHIFT : 0) | (mLayer[1] ? MASK_CONTROL : 0) | (mLayer[2] ? MASK_ALT : 0);
    LLKeyConflictHandler& h = handler(mMode);
    std::vector<S32> cmds;
    for (S32 c = 0; c < kvkeys::kCmdCount; ++c) { if (shown(mMode, c)) { cmds.push_back(c); } }
    std::string tip;
    for (S32 i = 0; i < kCapCount; ++i)
    {
        const Cap& cap = kCaps[i];
        std::vector<S32> bound;
        for (S32 c : cmds)
        {
            for (S32 s = 0; s < 3; ++s)
            {
                const LLKeyData d = h.getControl(kvkeys::kCmds[c].name, s);
                if (d.isEmpty() || d.mMask != want) { continue; }
                const bool hit = cap.mouse != CLICK_NONE ? d.mMouse == cap.mouse : (d.mMouse == CLICK_NONE && d.mKey == cap.key);
                if (hit) { bound.push_back(c); break; }
            }
        }
        const S32 cx = x + kPad + (S32)(cap.x * (F32)(unit + gap));
        const S32 cy = y - 4 - (S32)(cap.y * (F32)(unit + gap));
        const S32 cw = (S32)(cap.w * (F32)unit + (cap.w - 1.f) * (F32)gap);
        const LLRect r(cx, cy, cx + cw, cy - unit);
        const bool lit = !bound.empty();
        LLColor4 col = lit ? fromRgb(kvkeys::kGroups[kvkeys::kCmds[bound[0]].group].color) : kMute;
        bool pulse = false;
        for (S32 c : bound) { if (mHoverCmd == kvkeys::kCmds[c].name) { pulse = true; } }
        if (lit)
        {
            fillChamfer(r, 4, withAlpha(col, pulse ? 0.65f : 0.38f), withAlpha(col, pulse ? 0.4f : 0.18f));
            outlineChamfer(r, 4, withAlpha(mix(col, LLColor4(1.f, 1.f, 1.f, 1.f), 0.4f), pulse ? 1.f : 0.8f));
        }
        else
        {
            fillChamfer(r, 4, LLColor4(1.f, 1.f, 1.f, 0.05f), LLColor4(1.f, 1.f, 1.f, 0.02f));
            outlineChamfer(r, 4, LLColor4(1.f, 1.f, 1.f, 0.12f));
        }
        addText(mText, fitText(sm, cap.label, cw - 4), sm, cx + cw / 2, cy - unit / 2, lit ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        if (lit && over(r))
        {
            for (S32 c : bound) { tip += (tip.empty() ? "" : ", ") + std::string(kvtr(kvkeys::kCmds[c].label)); }
        }
        if (lit) { addHit(r, H_ROW, bound[0], 1); }
    }
    setToolTip(tip);
}

// the cards of actions, by function
S32 KVKeysView::drawCommands(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 row_h = mLh + 14;
    const S32 cols = std::clamp((w + kGap) / (kMinCard + kGap), 1, 3);
    const S32 unit = (w - (cols - 1) * kGap) / cols;
    std::string q = lower(mQuery);
    LLStringUtil::trim(q);
    const S32 top = y;
    const S32 viewH = getRect().getHeight();

    struct Plan { S32 group; std::vector<S32> cmds; S32 h; S32 col; };
    std::vector<Plan> plans;
    LLKeyConflictHandler& h = handler(mMode);
    for (S32 g = 0; g < kvkeys::kGroupCount; ++g)
    {
        Plan p;
        p.group = g;
        for (S32 c = 0; c < kvkeys::kCmdCount; ++c)
        {
            if (kvkeys::kCmds[c].group != g || !shown(mMode, c)) { continue; }
            if (!q.empty())
            {
                std::string hay = lower(std::string(kvtr(kvkeys::kCmds[c].label)) + " " + kvkeys::kCmds[c].label + " " + kvkeys::kCmds[c].name);
                for (S32 s = 0; s < 3; ++s) { hay += " " + lower(h.getControlString(kvkeys::kCmds[c].name, s)); }
                if (hay.find(q) == std::string::npos) { continue; }
            }
            p.cmds.push_back(c);
        }
        if (p.cmds.empty()) { continue; }
        p.h = 8 + (mBh + 8) + (S32)p.cmds.size() * row_h + 6;
        p.col = 0;
        plans.push_back(std::move(p));
    }
    if (plans.empty())
    {
        addText(mText, kvtr("No action or key matches the search."), LLFontDX::getFontSansSerifBig(), x + w / 2, y - 40, kMute, LLFontDX::HCENTER);
        return 90;
    }

    std::vector<size_t> row;
    S32 used = 0;
    S32 row_top_h = 0;
    auto paint_card = [&](const Plan& p, S32 cx, S32 cy)
    {
        const kvkeys::Group& grp = kvkeys::kGroups[p.group];
        const LLColor4 tint = fromRgb(grp.color);
        const LLRect r(cx, cy, cx + unit, cy - p.h);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.04f));
        outlineChamfer(r, 6, withAlpha(tint, 0.26f));
        addText(mText, kvtr(grp.title), bold, cx + kPad, cy - 8, mix(tint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
        S32 ry = cy - 8 - (mBh + 8);
        for (S32 c : p.cmds)
        {
            const std::string name = kvkeys::kCmds[c].name;
            const LLRect rr(cx + 4, ry, cx + unit - 4, ry - row_h);
            const S32 mid = ry - row_h / 2;
            const bool hover = over(rr);
            if (hover || mHoverCmd == name) { dx_rect_2d(rr, withAlpha(tint, 0.10f), true); }
            addHit(rr, H_ROW, c, 0);
            const bool custom = customised(mMode, name);
            if (custom) { fillCircle((F32)cx + 9.f, (F32)mid, 2.8f, kWarn); }
            // the chips, from the right
            S32 right = cx + unit - kPad;
            const bool assignable = h.canAssignControl(name);
            if (custom && assignable)
            {
                const LLRect ir(right - 14, mid + 8, right + 2, mid - 8);
                dx_rect_2d(ir, over(ir) ? LLColor4(1.f, 1.f, 1.f, 0.1f) : LLColor4(0.f, 0.f, 0.f, 0.f), true);
                resetIcon(right - 6, mid, over(ir));
                addHit(ir, H_RESET, c);
                right -= 20;
            }
            S32 used_slots = 0;
            for (S32 s = 0; s < 3; ++s) { if (!h.getControl(name, s).isEmpty()) { ++used_slots; } }
            const bool can_add = assignable && used_slots < 3;
            std::vector<std::pair<S32, std::string>> chips;
            for (S32 s = 0; s < 3; ++s)
            {
                if (!h.getControl(name, s).isEmpty()) { chips.push_back({ s, h.getControlString(name, s) }); }
            }
            S32 first_free = 0;
            for (S32 s = 0; s < 3; ++s) { if (h.getControl(name, s).isEmpty()) { first_free = s; break; } }
            std::vector<std::pair<S32, std::string>> draw_list = chips;
            if (can_add) { draw_list.push_back({ first_free, "+" }); }
            // right to left
            for (auto it = draw_list.rbegin(); it != draw_list.rend(); ++it)
            {
                const bool add = it->second == "+" && can_add && it == draw_list.rbegin();
                const S32 cw = std::max(add ? 24 : 32, sm->getWidth(it->second) + 16);
                const LLRect cr(right - cw, mid + (mLh + 8) / 2, right, mid - (mLh + 8) / 2);
                const bool editing = !mEditCmd.empty() && mEditCmd == name && mEditSlot == it->first && mEditMode == mMode;
                const bool hv = over(cr) && assignable;
                if (add) { dx_rect_2d(cr, hv ? withAlpha(mA, 0.2f) : LLColor4(0.f, 0.f, 0.f, 0.f), true); dx_rect_2d(cr, LLColor4(1.f, 1.f, 1.f, hv ? 0.4f : 0.16f), false); }
                else { fillChamfer(cr, 3, hv ? withAlpha(mA, 0.3f) : LLColor4(1.f, 1.f, 1.f, 0.10f), hv ? withAlpha(mA, 0.12f) : LLColor4(1.f, 1.f, 1.f, 0.04f)); outlineChamfer(cr, 3, editing ? kWarn : LLColor4(1.f, 1.f, 1.f, hv ? 0.5f : 0.24f)); }
                addText(mText, editing ? kvtr("Press a key") : it->second, sm, (cr.mLeft + cr.mRight) / 2, mid, assignable ? (add ? kMute : kText) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                if (assignable) { addHit(cr, H_SLOT, c, it->first); }
                right -= cw + 4;
            }
            addText(mText, fitText(sm, kvtr(kvkeys::kCmds[c].label), right - (cx + 20)), sm, cx + 18, mid, assignable ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            ry -= row_h;
        }
    };
    auto flush = [&]()
    {
        for (size_t k : row)
        {
            const Plan& p = plans[k];
            const S32 cx = x + p.col * (unit + kGap);
            if (y > 0 && y - p.h < viewH) { paint_card(p, cx, y); }
        }
        y -= row_top_h + kGap;
        row.clear();
        used = 0;
        row_top_h = 0;
    };
    for (size_t k = 0; k < plans.size(); ++k)
    {
        if (used + 1 > cols) { flush(); }
        plans[k].col = used;
        row.push_back(k);
        row_top_h = std::max(row_top_h, plans[k].h);
        ++used;
    }
    flush();
    return top - y;
}

void KVKeysView::draw()
{
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = LLFontDX::getFontSansSerifBold()->getLineHeight();
    ensureLoaded(mMode);

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mHits.clear();
    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    const S32 x = kPad;
    const S32 w = W - 2 * kPad - 8;
    const S32 y0 = H + mScroll - 10;
    S32 y = y0;

    // the mode, the layers and Restore defaults; the layers and Restore defaults drop to a second line when they do not fit
    {
        const S32 ch = mLh + 10;
        S32 cx = x;
        S32 modes_w = 0;
        for (S32 m = 0; m < kModeCount; ++m) { modes_w += sm->getWidth(kvtr(kModes[m].title)) + 22 + 4; }
        const S32 right_w = sm->getWidth("Shift") + sm->getWidth("Ctrl") + sm->getWidth("Alt") + 3 * (18 + 4) + 12 + sm->getWidth(kvtr("Restore defaults...")) + 22;
        for (S32 m = 0; m < kModeCount; ++m)
        {
            const S32 cw = sm->getWidth(kvtr(kModes[m].title)) + 22;
            const LLRect r(cx, y, cx + cw, y - ch);
            chip(r, kvtr(kModes[m].title), m == mMode, over(r), mA);
            addHit(r, H_MODE, m);
            cx += cw + 4;
        }
        if (modes_w + right_w + 24 > w) { y -= ch + 6; }
        S32 right = x + w;
        const std::string restore = (F64)LLTimer::getElapsedSeconds() < mArmedUntil ? std::string(kvtr("Restore defaults...")) : std::string(kvtr("Restore defaults"));
        const S32 rw = sm->getWidth(restore) + 22;
        const LLRect rr(right - rw, y, right, y - ch);
        chip(rr, restore, false, over(rr), mA);
        addHit(rr, H_RESTORE);
        right -= rw + 12;
        static const char* const kLayerNames[3] = { "Shift", "Ctrl", "Alt" };
        for (S32 k = 2; k >= 0; --k)
        {
            const S32 cw = sm->getWidth(kLayerNames[k]) + 18;
            const LLRect r(right - cw, y, right, y - ch);
            chip(r, kLayerNames[k], mLayer[k], over(r), mA);
            addHit(r, H_LAYER, k);
            right -= cw + 4;
        }
        if (right - 6 - sm->getWidth(kvtr("Show keys with")) > cx + 8) { addText(mText, kvtr("Show keys with"), sm, right - 6, y - ch / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER); }
        y -= ch + 8;
    }
    if (!mNotice.empty())
    {
        const S32 nh = mLh + 12;
        const LLRect r(x, y, x + w, y - nh);
        dx_rect_2d(r, withAlpha(kWarn, 0.10f), true);
        dx_rect_2d(r, withAlpha(kWarn, 0.5f), false);
        addText(mText, fitText(sm, mNotice, w - 90), sm, x + 10, y - nh / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (!mUndo.empty())
        {
            const S32 uw = sm->getWidth(kvtr("Undo")) + 20;
            const LLRect ur(x + w - uw - 6, y - 4, x + w - 6, y - nh + 4);
            chip(ur, kvtr("Undo"), false, over(ur), kWarn);
            addHit(ur, H_UNDO);
        }
        y -= nh + 8;
    }
    // the map
    {
        const S32 title_h = mBh + 8;
        const S32 map_h = mapHeight(w);
        // the legend: the colour of each function in use, wrapped to the card's width
        std::vector<S32> used_groups;
        for (S32 g = 0; g < kvkeys::kGroupCount; ++g)
        {
            for (S32 c = 0; c < kvkeys::kCmdCount; ++c) { if (kvkeys::kCmds[c].group == g && shown(mMode, c)) { used_groups.push_back(g); break; } }
        }
        const S32 legend_avail = w - 2 * kPad;
        S32 legend_lines = 1;
        {
            S32 lx = 0;
            for (S32 g : used_groups)
            {
                const S32 tw = sm->getWidth(kvkeys::kGroups[g].title) + 30;
                if (lx > 0 && lx + tw > legend_avail) { ++legend_lines; lx = 0; }
                lx += tw;
            }
        }
        const S32 legend_h = legend_lines * (mLh + 6) + 6;
        const S32 total = 8 + title_h + map_h + legend_h + 4;
        const LLRect card(x, y, x + w, y - total);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const LLColor4 tint = fromRgb(0xFFB454);
        fillChamfer(card, 6, mix(kGlass, tint, 0.07f), mix(kGlass, tint, 0.03f));
        outlineChamfer(card, 6, withAlpha(tint, 0.24f));
        std::string sub = kvtr(kModes[mMode].title);
        std::string layers;
        if (mLayer[1]) { layers += "Ctrl"; }
        if (mLayer[2]) { layers += (layers.empty() ? "" : "+") + std::string("Alt"); }
        if (mLayer[0]) { layers += (layers.empty() ? "" : "+") + std::string("Shift"); }
        if (!layers.empty()) { sub = kvtrf("[MODE], with [KEYS]", { { "[MODE]", sub }, { "[KEYS]", layers } }); }
        addText(mText, kvtr("Keyboard map"), LLFontDX::getFontSansSerifBold(), x + kPad, y - 8, mix(tint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
        addText(mText, sub, sm, x + w - kPad, y - 8, kMute, LLFontDX::RIGHT);
        drawMap(x, y - 8 - title_h, w);
        {
            S32 lx = x + kPad;
            S32 ly = y - 8 - title_h - map_h - 2;
            for (S32 g : used_groups)
            {
                const LLColor4 col = fromRgb(kvkeys::kGroups[g].color);
                const S32 tw = sm->getWidth(kvkeys::kGroups[g].title);
                if (lx > x + kPad && lx + tw + 30 > x + w - kPad) { lx = x + kPad; ly -= mLh + 6; }
                fillChamfer(LLRect(lx, ly - 2, lx + 9, ly - 11), 2, col, withAlpha(col, 0.5f));
                addText(mText, kvkeys::kGroups[g].title, sm, lx + 14, ly - 1, kDim);
                lx += tw + 30;
            }
        }
        y -= total + kGap;
    }
    // the actions
    y -= drawCommands(x, y, w);

    // the keys that stand in for game controller buttons
    {
        LLKeyConflictHandler& h = handler(mMode);
        if (kModes[mMode].mode != LLKeyConflictHandler::MODE_FLYCAM)
        {
            const std::string head = kvtr("Keys as controller buttons") + (mFoldOpen ? "  -" : "  +");
            const LLRect fr(x, y, x + w, y - (mLh + 12));
            addText(mText, head, LLFontDX::getFontSansSerifBold(), x + 4, y - (mLh + 12) / 2, over(fr) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            addText(mText, "scripts that read a game controller can be sent a key press as a button", sm, x + w, y - (mLh + 12) / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
            addHit(fr, H_FOLD);
            y -= mLh + 16;
            if (mFoldOpen)
            {
                const S32 cols = std::clamp(w / 150, 2, 6);
                const S32 cw = w / cols;
                for (S32 n = 0; n < 32; ++n)
                {
                    const std::string name = llformat("game_control_button_%d", n);
                    const S32 col = n % cols;
                    const S32 rowi = n / cols;
                    const S32 cx = x + col * cw;
                    const S32 cy = y - rowi * (mLh + 12);
                    const LLRect cr(cx + 70, cy - 2, cx + cw - 8, cy - mLh - 10);
                    addText(mText, kvtrf("Button [NUMBER]", { { "[NUMBER]", llformat("%d", n) } }), sm, cx + 6, cy - (mLh + 12) / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                    const std::string s = h.getControl(name, 0).isEmpty() ? std::string("+") : h.getControlString(name, 0);
                    const bool hv = over(cr);
                    fillChamfer(cr, 3, hv ? withAlpha(mA, 0.3f) : LLColor4(1.f, 1.f, 1.f, 0.08f), LLColor4(1.f, 1.f, 1.f, 0.03f));
                    outlineChamfer(cr, 3, LLColor4(1.f, 1.f, 1.f, hv ? 0.5f : 0.2f));
                    addText(mText, s, sm, (cr.mLeft + cr.mRight) / 2, (cr.mTop + cr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
                    // these have no entry in the table of actions; the first of them stands for all
                    addHit(cr, H_SLOT, -1 - n, 0);
                }
                y -= ((31 / cols) + 1) * (mLh + 12) + 8;
            }
        }
    }
    {
        const std::vector<std::string> lines = wrapWords(sm, kvtr("A key does one thing in each mode. Binding a key that is already in use moves it, and you can undo that. "
            "Controller inputs for an action are set on the Game Controller page."), w);
        for (const std::string& l : lines) { addText(mText, l, sm, x + 2, y - 2, kMute); y -= mLh + 2; }
        y -= 10;
    }
    mContentH = (y0 - y) + 10;
    mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - H));
    flushText(mText);

    if (mContentH > H)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const S32 track_h = H - 8;
        const S32 thumb_h = std::max(24, track_h * H / mContentH);
        const S32 max_scroll = std::max(1, mContentH - H);
        const S32 thumb_top = H - 4 - (track_h - thumb_h) * mScroll / max_scroll;
        const LLRect track(W - 9, H - 4, W - 1, 4);
        dx_rect_2d(LLRect(W - 6, thumb_top, W - 3, thumb_top - thumb_h), withAlpha(mA, over(track) || mDragging ? 0.8f : 0.5f), true);
        addHit(track, H_SCROLL);
    }
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

bool KVKeysView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    const Hit* found = nullptr;
    for (auto it = mHits.rbegin(); it != mHits.rend() && !found; ++it)
    {
        if (it->rect.pointInRect(x, y) && it->kind != H_ROW) { found = &*it; }
    }
    if (!found) { return LLView::handleMouseDown(x, y, mask); }
    const Hit h = *found;
    switch (h.kind)
    {
    case H_MODE:
        mMode = h.a;
        mNotice.clear();
        mUndo.clear();
        mScroll = 0;
        break;
    case H_LAYER: mLayer[h.a] = !mLayer[h.a]; break;
    case H_RESTORE:
        // the same question the old tab asked: all modes, this one, or neither
        LLNotificationsUtil::add("PreferenceControlsDefaults", LLSD(), LLSD(), [this](const LLSD& notification, const LLSD& response)
        {
            const S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
            if (option == 0)
            {
                for (S32 m = 0; m < kModeCount; ++m)
                {
                    if (!mLoaded[(S32)kModes[m].mode]) { ensureLoaded(m); }
                    handler(m).resetToDefaults();
                    handler(m).saveToSettings(true);
                }
            }
            else if (option == 1)
            {
                handler(mMode).resetToDefaults();
                handler(mMode).saveToSettings(true);
                if (kModes[mMode].mode == LLKeyConflictHandler::MODE_THIRD_PERSON)
                {
                }
            }
            mUndo.clear();
            mNotice.clear();
            return false;
        });
        break;
    case H_SLOT:
    {
        if (h.a >= 0) { beginEdit(h.a, h.b); }
        else
        {
            // a key standing for a controller button: these actions are not in the table
            LLSetKeyBindDialog* dialog = LLFloaterReg::getTypedInstance<LLSetKeyBindDialog>("keybind_dialog", LLSD());
            if (dialog)
            {
                mEditCmd = llformat("game_control_button_%d", -1 - h.a);
                mEditSlot = 0;
                mEditMode = mMode;
                dialog->setParent(this, this, DEFAULT_KEY_FILTER);
                dialog->setEditing(llformat("Controller button %d", -1 - h.a), kvtr(kModes[mMode].title), handler(mMode).getControl(mEditCmd, 0).isEmpty() ? std::string() : handler(mMode).getControlString(mEditCmd, 0));
                LLFloater* root = gFloaterView->getParentFloater(this);
                if (root) { root->addDependentFloater(dialog); }
                dialog->openFloater();
                dialog->setFocus(true);
            }
        }
        break;
    }
    case H_RESET:
    {
        const std::string name = kvkeys::kCmds[h.a].name;
        handler(mMode).resetToDefault(name);
        handler(mMode).saveToSettings(true);
        mUndo.clear();
        mNotice.clear();
        afterBindingChange(name, CLICK_NONE, false);
        break;
    }
    case H_UNDO:
    {
        const S32 m = mUndoMode;
        for (const Snap& s : mUndo) { restoreSnap(m, s); }
        for (const Snap& s : mUndo)
        {
            for (S32 i = 0; i < 3; ++i)
            {
                const LLKeyData& d = s.slots[i];
                if (!d.isEmpty()) { handler(m).registerControl(s.cmd, i, d.mMouse, d.mKey, d.mMask, true); }
            }
        }
        handler(m).saveToSettings(true);
        mUndo.clear();
        mNotice.clear();
        break;
    }
    case H_FOLD: mFoldOpen = !mFoldOpen; break;
    case H_SCROLL:
    {
        mDragging = true;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        const F64 f = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(f * (F64)std::max(0, mContentH - getRect().getHeight()));
        break;
    }
    default:
        break;
    }
    return true;
}

bool KVKeysView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragging)
    {
        mDragging = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVKeysView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragging)
    {
        const F64 f = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(f * (F64)std::max(0, mContentH - getRect().getHeight()));
        return true;
    }
    mHoverCmd.clear();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->kind == H_ROW && it->b == 0 && it->rect.pointInRect(x, y)) { mHoverCmd = kvkeys::kCmds[it->a].name; break; }
    }
    return true;
}

void KVKeysView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    mHoverCmd.clear();
    LLView::onMouseLeave(x, y, mask);
}

bool KVKeysView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::max(0, mScroll + clicks * 54);
    return true;
}
