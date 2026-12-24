/**
 * @file kvgroupcreate.cpp
 * @brief S24 Create Group: one window to make a group, with nothing else opening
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

#include "kvgroupcreate.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llagentbenefits.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "llgroupactions.h"
#include "llgroupmgr.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llstatusbar.h"
#include "lltexteditor.h"
#include "lltextvalidate.h"
#include "lltimer.h"
#include "lltooldraganddrop.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Create Group                                                         |
// |                                                                          |
// | One window for one job. What the classic panel said in pop-ups (the name |
// | length, the content rating, the cost, a refusal from the server) is on   |
// | the page where it applies, the picture is dropped from the inventory or  |
// | pasted as a key, and the one confirmation is inside the window. The      |
// | request sent and the rules are the classic ones.                         |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);
    const LLColor4 kTint(0.275f, 0.941f, 0.784f, 1.f);       // the Groups tab colour

    constexpr S32 kNameMin = 4;
    constexpr S32 kNameMax = 35;
    constexpr S32 kCharterMax = 511;
    constexpr S32 kFeeMax = 99999;
    constexpr F64 kReplyTimeout = 60.0;     // [S24] seconds; a lost reply has no failure signal

    enum HitKind { H_CREATE, H_CANCEL, H_RATE, H_OPEN, H_FEE, H_FEESTEP, H_CLEARPIC, H_THEME, H_CONF_OK, H_CONF_CANCEL, H_INFO };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
    };

    struct Img
    {
        LLUUID id;
        LLPointer<LLViewerFetchedTexture> tex;

        void set(const LLUUID& new_id)
        {
            if (new_id == id) { return; }
            id = new_id;
            tex = nullptr;
            if (id.notNull())
            {
                tex = LLViewerTextureManager::getFetchedTexture(id, FTT_DEFAULT, MIPMAP_YES, DXTextureBase::BOOST_NONE, LLViewerTexture::LOD_TEXTURE);
            }
        }
        bool ready() const { return tex.notNull() && tex->hasGLTexture(); }

        void draw(const LLRect& r, const LLColor4& placeholder)
        {
            if (tex.notNull())
            {
                tex->addTextureStats((F32)(r.getWidth() * r.getHeight()));
                tex->setKnownDrawSize(r.getWidth(), r.getHeight());
            }
            if (!ready())
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                fillChamfer(r, 0, placeholder, mix(placeholder, LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f));
                return;
            }
            dx_draw_scaled_image(r.mLeft, r.mBottom, r.getWidth(), r.getHeight(), tex, LLColor4(1.f, 1.f, 1.f, 1.f), LLRectf(0.f, 1.f, 1.f, 0.f));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        }
    };
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVGroupCreateView : public LLView, public KVGroupCreateHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // KVGroupCreateHost
    void reset() override;
    bool created(const LLUUID& group_id) override;
    bool failed(const std::string& message) override;

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleKeyHere(KEY key, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data, EAcceptance* accept, std::string& tooltip_msg) override;

protected:
    friend class LLUICtrlFactory;
    KVGroupCreateView(const Params& p) : LLView(p) {}

private:
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0);
    void card(const LLRect& r);
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled);
    LLRect button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a = 0);
    void strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color);
    void shieldIcon(F32 cx, F32 cy, const LLColor4& color);
    void syncEditors(bool show, const LLRect& name_r, const LLRect& key_r, const LLRect& charter_r);
    void activate(const Hit& h);
    void send();
    void expirePending();
    bool takeReply();
    void setPicture(const LLUUID& id);

    std::string nameMessage(bool& ok, bool& bad) const;
    std::string trimmedName() const;
    std::vector<std::string> missing() const;
    S32 cost() const;
    S32 balance() const;

    // ---- the form ----
    std::string mName;
    std::string mKey;
    std::string mCharter;
    bool mOpen = false;
    bool mFee = false;
    S32 mFeeAmt = 0;
    S32 mRating = 0;                // 0 not chosen, 1 General, 2 Moderate
    Img mPic;
    LLRect mDropRect;

    // ---- where it stands ----
    bool mConfirm = false;
    bool mPending = false;          // the request is sent and the answer is awaited
    F64 mSentAt = 0.0;
    bool mNoAnswer = false;         // the wait was given up
    bool mLate = false;             // a given-up request may still answer; replies carry no request id
    bool mCreated = false;
    LLUUID mCreatedId;
    std::string mError;

    TextList mText;
    LLColor4 mA, mB;
    S32 mLh = 12;
    S32 mBh = 14;
    S32 mW = 0;
    S32 mH = 0;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;
    F64 mPressAt = -10.0;
};

static LLDefaultChildRegistry::Register<KVGroupCreateView> r("kv_group_create_view");

// +--------------------------------------------------------------------------+
// | THE FORM                                                                 |
// +--------------------------------------------------------------------------+

void KVGroupCreateView::reset()
{
    // [S24] reopening while a request is in flight keeps the form and the wait
    expirePending();
    if (mPending) { return; }
    mNoAnswer = false;
    mName.clear();
    mKey.clear();
    mCharter.clear();
    mOpen = false;
    mFee = false;
    mFeeAmt = 0;
    mRating = 0;
    mPic.set(LLUUID::null);
    mConfirm = false;
    mCreated = false;
    mCreatedId.setNull();
    mError.clear();
    if (LLFloater* fl = getParentByType<LLFloater>())
    {
        if (LLLineEditor* te = fl->findChild<LLLineEditor>("group_name")) { te->setText(LLStringExplicit(std::string())); }
        if (LLLineEditor* ke = fl->findChild<LLLineEditor>("pic_key")) { ke->setText(LLStringExplicit(std::string())); }
        if (LLTextEditor* ed = fl->findChild<LLTextEditor>("charter")) { ed->setText(LLStringExplicit(std::string())); }
    }
}

// [S24] stop waiting for a reply that has not come
void KVGroupCreateView::expirePending()
{
    if (!mPending || LLTimer::getElapsedSeconds() - mSentAt < kReplyTimeout) { return; }
    mPending = false;
    mNoAnswer = true;
    mLate = true;
    LL_WARNS() << "No CreateGroupReply after " << kReplyTimeout << " seconds" << LL_ENDL;
}

// [S24] true if the reply belongs to the form; after a given-up request the next reply cannot be attributed
bool KVGroupCreateView::takeReply()
{
    expirePending();
    const bool mine = mPending && !mLate;
    mNoAnswer = mPending && mLate;
    mPending = false;
    mLate = false;
    return mine;
}

bool KVGroupCreateView::created(const LLUUID& group_id)
{
    if (!takeReply()) { return false; }
    mConfirm = false;
    mCreated = true;
    mCreatedId = group_id;
    mError.clear();
    return true;
}

bool KVGroupCreateView::failed(const std::string& message)
{
    if (!takeReply()) { return false; }
    mConfirm = false;
    mError = message.empty() ? std::string(kvtr("The server could not create the group.")) : message;
    return true;
}

std::string KVGroupCreateView::trimmedName() const
{
    std::string n = mName;
    LLStringUtil::trim(n);
    return n;
}

// the name rule, as a message under the name
std::string KVGroupCreateView::nameMessage(bool& ok, bool& bad) const
{
    ok = false;
    bad = false;
    if (mName.empty()) { return kvtr("4 to 35 characters, no space at the start."); }
    if (mName[0] == ' ') { bad = true; return kvtr("The name cannot start with a space."); }
    const S32 n = (S32)trimmedName().size();
    if (n < kNameMin) { bad = true; return kvtr("A little longer: at least 4 characters."); }
    if (n > kNameMax) { bad = true; return kvtr("Too long: at most 35 characters."); }
    ok = true;
    return kvtr("That name is fine.");
}

S32 KVGroupCreateView::cost() const { return LLAgentBenefitsMgr::current().getCreateGroupCost(); }
S32 KVGroupCreateView::balance() const { return gStatusBar ? gStatusBar->getBalance() : 0; }

std::vector<std::string> KVGroupCreateView::missing() const
{
    std::vector<std::string> out;
    bool ok = false;
    bool bad = false;
    nameMessage(ok, bad);
    if (!ok) { out.push_back(kvtr("name")); }
    if (mRating == 0) { out.push_back(kvtr("rating")); }
    if (balance() < cost()) { out.push_back(llformat("L$ %d", cost())); }
    return out;
}

void KVGroupCreateView::setPicture(const LLUUID& id)
{
    mPic.set(id);
    if (LLFloater* fl = getParentByType<LLFloater>())
    {
        if (LLLineEditor* ke = fl->findChild<LLLineEditor>("pic_key")) { ke->setText(LLStringExplicit(id.isNull() ? std::string() : id.asString())); }
    }
}

// the same request the classic panel sends
void KVGroupCreateView::send()
{
    const S32 fee = mFee ? mFeeAmt : 0;
    mError.clear();
    mNoAnswer = false;
    mPending = true;
    mSentAt = LLTimer::getElapsedSeconds();
    LLGroupMgr::getInstance()->sendCreateGroupRequest(trimmedName(), mCharter, true, mPic.id, fee, mOpen, false, mRating == 2);
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVGroupCreateView::addHit(const LLRect& r, S32 kind, S32 a)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    mHits.push_back(h);
}

// a card in the colour of the Groups tab, with a faint highlight along its top edge, as on the Profile
void KVGroupCreateView::card(const LLRect& r)
{
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, kTint, 0.09f), mix(kGlass, kTint, 0.035f));
    outlineChamfer(r, 6, withAlpha(kTint, 0.26f));
    dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, kvpalette::veil(0.07f));
}

void KVGroupCreateView::chip(const LLRect& r, const std::string& label, bool on, bool enabled)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    if (!kvui::plate(r, mA, enabled, hover, down, on, false))
    {
        dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : kvpalette::veil(0.05f))), true);
        dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (on || hover ? withAlpha(mA, 0.9f) : kvpalette::veil(0.16f)), false);
    }
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
}

// idle faint, lit under the pointer, fully lit while pressed
LLRect KVGroupCreateView::button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    if (!kvui::plate(r, mA, enabled, hov, down, false, main))
    {
        dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : kvpalette::veil(0.07f)), true);
        dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : kvpalette::veil(main ? 0.32f : 0.16f)), false);
    }
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, DXFont::HCENTER, DXFont::VCENTER);
    if (enabled) { addHit(r, kind, a); }
    return r;
}

void KVGroupCreateView::strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    for (int i = 0; i <= 40; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / 40.f;
        pts.push_back(LLVector2(cx + std::cos(a) * r, cy + std::sin(a) * r));
    }
    ribbon(pts, half, color);
}

// the shield of the Groups tab, with the soft halo the other tab icons have
void KVGroupCreateView::shieldIcon(F32 x, F32 y, const LLColor4& color)
{
    std::vector<LLVector2> sh;
    sh.push_back(LLVector2(x, y + 9.f));
    sh.push_back(LLVector2(x + 8.f, y + 5.f));
    sh.push_back(LLVector2(x + 8.f, y - 1.f));
    sh.push_back(LLVector2(x + 4.f, y - 6.f));
    sh.push_back(LLVector2(x, y - 9.f));
    sh.push_back(LLVector2(x - 4.f, y - 6.f));
    sh.push_back(LLVector2(x - 8.f, y - 1.f));
    sh.push_back(LLVector2(x - 8.f, y + 5.f));
    sh.push_back(LLVector2(x, y + 9.f));
    ribbon(sh, 2.5f, withAlpha(color, 0.20f));
    ribbon(sh, 1.0f, color);
}

// the three real text boxes sit in their cards; they are hidden under a confirmation and after the group is made
void KVGroupCreateView::syncEditors(bool show, const LLRect& name_r, const LLRect& key_r, const LLRect& charter_r)
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLLineEditor* te = fl->findChild<LLLineEditor>("group_name");
    LLLineEditor* ke = fl->findChild<LLLineEditor>("pic_key");
    LLTextEditor* ed = fl->findChild<LLTextEditor>("charter");
    if (!te || !ke || !ed) { return; }
    if (!show)
    {
        if (te->getVisible()) { te->setVisible(false); }
        if (ke->getVisible()) { ke->setVisible(false); }
        if (ed->getVisible()) { ed->setVisible(false); }
        return;
    }
    auto place = [&](LLView* v, const LLRect& local)
    {
        LLRect r = local;
        r.translate(getRect().mLeft, getRect().mBottom);
        if (!(v->getRect() == r)) { v->setShape(r); }
        if (!v->getVisible()) { v->setVisible(true); }
    };
    place(te, name_r);
    place(ke, key_r);
    place(ed, charter_r);
    // what is typed goes into the form; a pasted key becomes the picture
    const std::string name_before = mName;
    mName = te->getText();
    if (mName != name_before) { mError.clear(); }
    mCharter = ed->getValue().asString();
    const std::string key = ke->getText();
    if (key != mKey)
    {
        mKey = key;
        LLUUID id;
        if (id.set(mKey, false)) { mPic.set(id); }
        else if (mKey.empty()) { mPic.set(LLUUID::null); }
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVGroupCreateView::draw()
{
    themeColors(kvui::windowTheme(this), mA, mB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    mHits.clear();
    setToolTip(LLStringExplicit(std::string()));
    expirePending();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, mA, mB);
    LLLocalClipRect clip(rect);

    const S32 head_h = 38;
    const S32 foot_h = 62;
    const S32 px = 8;
    const S32 cw = mW - 2 * px;

    // ---- the header: the Groups tab's tile and the colour chip ----
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, mH, mW, mH - head_h), kBar, true);
    dx_line_2d(0, mH - head_h, mW, mH - head_h, withAlpha(mA, 0.25f));
    {
        const std::string label = mCreated ? kvtr("Group created") : kvtr("New group");
        const LLRect tile(6, mH - 3, 6 + 34 + sm->getWidth(label) + 6, mH - head_h + 4);
        dx_rect_2d(tile, withAlpha(kTint, 0.16f), true);
        dx_rect_2d(tile, withAlpha(kTint, 0.5f), false);
        shieldIcon((F32)tile.mLeft + 17.f, (F32)(tile.mTop + tile.mBottom) / 2.f, kTint);
        addText(mText, label, sm, tile.mLeft + 32, (tile.mTop + tile.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        const S32 theme = kvui::windowTheme(this);
        const std::string tl = std::string("DISP: ") + themeName(theme);
        const S32 tw = sm->getWidth(tl) + 18;
        const S32 ty = mH - (head_h - (mLh + 8)) / 2;
        const LLRect tr(mW - 6 - tw, ty, mW - 6, ty - (mLh + 8));
        chip(tr, tl, false, true);
        addHit(tr, H_THEME);
    }

    bool show_editors = false;
    LLRect name_r, key_r, charter_r;
    const S32 cost_now = cost();
    const S32 balance_now = balance();

    if (mCreated)
    {
        // ---- done: the next step is Group Info ----
        S32 y = mH - head_h - 8;
        const S32 h = 110;
        const LLRect c(px, y, px + cw, y - h);
        card(c);
        addText(mText, kvtr("GROUP CREATED"), bold, c.mLeft + 12, y - 9, mix(kTint, kvpalette::veil(1.f), 0.45f));
        addText(mText, fitText(bold, trimmedName(), cw - 24), bold, c.mLeft + 12, y - 9 - mBh - 8, kText);
        const LinkLayout lay = layoutLinked(sm, kvtr("A group with only one member is deleted, so invite people within 48 hours. Group Info opens next, where you can invite them."), cw - 24);
        for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, c.mLeft + 12 + sg.x, y - 9 - 2 * mBh - 14 - sg.line * (mLh + 2), kDim); }
    }
    else
    {
        show_editors = !mConfirm;
        S32 y = mH - head_h - 8;
        const bool name_has_error = !mError.empty();

        // ---- name and picture ----
        {
            const S32 h = 102;
            card(LLRect(px, y, px + cw, y - h));
            mDropRect = LLRect(px + 12, y - 12, px + 12 + 72, y - 12 - 72);
            const bool dropping = over(mDropRect);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (mPic.id.notNull())
            {
                mPic.draw(mDropRect, kTint);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(mDropRect, withAlpha(kTint, 0.7f), false);
                const LLRect xr(mDropRect.mRight - 20, mDropRect.mTop - 2, mDropRect.mRight - 2, mDropRect.mTop - 20);
                dx_rect_2d(xr, LLColor4(0.f, 0.f, 0.f, 0.6f), true);
                addText(mText, "x", sm, (xr.mLeft + xr.mRight) / 2, (xr.mTop + xr.mBottom) / 2, over(xr) ? LLColor4(1.f, 0.42f, 0.506f, 1.f) : LLColor4(0.91f, 0.93f, 0.97f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
                addHit(xr, H_CLEARPIC);
            }
            else
            {
                dx_rect_2d(mDropRect, withAlpha(kTint, dropping ? 0.14f : 0.05f), true);
                // a dashed border says "drop something here"
                for (S32 t = mDropRect.mLeft; t < mDropRect.mRight; t += 8)
                {
                    const S32 e = std::min(t + 4, mDropRect.mRight);
                    dx_line_2d(t, mDropRect.mTop, e, mDropRect.mTop, withAlpha(kTint, 0.55f));
                    dx_line_2d(t, mDropRect.mBottom, e, mDropRect.mBottom, withAlpha(kTint, 0.55f));
                }
                for (S32 t = mDropRect.mBottom; t < mDropRect.mTop; t += 8)
                {
                    const S32 e = std::min(t + 4, mDropRect.mTop);
                    dx_line_2d(mDropRect.mLeft, t, mDropRect.mLeft, e, withAlpha(kTint, 0.55f));
                    dx_line_2d(mDropRect.mRight, t, mDropRect.mRight, e, withAlpha(kTint, 0.55f));
                }
                const S32 mx = (mDropRect.mLeft + mDropRect.mRight) / 2;
                const S32 my = (mDropRect.mTop + mDropRect.mBottom) / 2;
                // one phrase wrapped to the square, each line centred, with "(optional)" under it
                const LinkLayout hint = layoutLinked(sm, kvtr("Drop a texture"), mDropRect.getWidth() - 4);
                std::vector<std::string> lines(hint.lines);
                for (const LinkSeg& sg : hint.segs) { lines[sg.line] += (lines[sg.line].empty() ? "" : " ") + sg.text; }
                S32 hy = my + hint.lines * (mLh + 1) / 2;
                for (const std::string& line : lines)
                {
                    addText(mText, line, sm, mx, hy, kDim, DXFont::HCENTER, DXFont::VCENTER);
                    hy -= mLh + 1;
                }
                addText(mText, fitText(sm, kvtr("(optional)"), mDropRect.getWidth() - 2), sm, mx, hy, kMute, DXFont::HCENTER, DXFont::VCENTER);
            }
            const S32 x1 = mDropRect.mRight + 12;
            const S32 x2 = px + cw - 12;
            addText(mText, kvtr("Group name"), sm, x1, y - 10, kMute);
            addText(mText, llformat("%d / %d", (S32)mName.size(), kNameMax), sm, x2, y - 10, kMute, DXFont::RIGHT);
            name_r = LLRect(x1, y - 10 - (mLh + 4), x2, y - 10 - (mLh + 4) - 22);
            bool ok = false;
            bool bad = false;
            const std::string msg = nameMessage(ok, bad);
            addText(mText, fitText(sm, msg, x2 - x1), sm, x1, name_r.mBottom - 5, ok ? kGood : (bad ? kBad : kMute));
            key_r = LLRect(x1, name_r.mBottom - 5 - (mLh + 5), x2, name_r.mBottom - 5 - (mLh + 5) - 20);
            if (name_has_error)
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(LLRect(name_r.mLeft - 1, name_r.mTop + 1, name_r.mRight + 1, name_r.mBottom - 1), withAlpha(kBad, 0.9f), false);
            }
            y -= h + 8;
        }

        // ---- charter ----
        {
            const S32 h = 88;
            card(LLRect(px, y, px + cw, y - h));
            addText(mText, kvtr("Charter"), sm, px + 12, y - 10, kMute);
            addText(mText, llformat("%d / %d", (S32)mCharter.size(), kCharterMax), sm, px + cw - 12, y - 10, kMute, DXFont::RIGHT);
            charter_r = LLRect(px + 10, y - 10 - (mLh + 4), px + cw - 10, y - 10 - (mLh + 4) - 52);
            y -= h + 8;
        }

        // ---- settings ----
        {
            const S32 h = 108;
            card(LLRect(px, y, px + cw, y - h));
            const S32 rh = 34;
            const S32 right = px + cw - 12;
            // anyone can join
            S32 mid = y - 3 - rh / 2;
            addText(mText, kvtr("Anyone can join"), sm, px + 12, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            drawSwitch(right, mid, mOpen, kGlass, mA);
            addHit(LLRect(px + 6, y - 3, px + cw - 6, y - 3 - rh), H_OPEN);
            // a fee, with its amount beside the switch when on
            mid = y - 3 - rh - rh / 2;
            S32 label_end = right - 40;     // the fee label stops short of whatever sits to its right
            if (mFee)
            {
                const S32 bh = mLh + 8;
                S32 sx = right - 44;
                auto step = [&](const char* label, S32 delta)
                {
                    const S32 bw = sm->getWidth(label) + 14;
                    const LLRect r(sx - bw, mid + bh / 2, sx, mid - bh / 2);
                    chip(r, label, false, true);
                    addHit(r, H_FEESTEP, delta);
                    sx -= bw + 4;
                };
                step("+10", 10);
                const std::string amount = llformat("L$ %d", mFeeAmt);
                const S32 aw = std::max(60, sm->getWidth(amount) + 16);
                const LLRect ar(sx - aw, mid + bh / 2, sx, mid - bh / 2);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(ar, LLColor4(0.f, 0.f, 0.f, 0.3f), true);
                dx_rect_2d(ar, kvpalette::veil(0.16f), false);
                addText(mText, amount, bold, (ar.mLeft + ar.mRight) / 2, mid, kWarn, DXFont::HCENTER, DXFont::VCENTER);
                sx -= aw + 4;
                step("-10", -10);
                label_end = sx;
            }
            addText(mText, fitText(sm, kvtr("Charge a fee to join"), label_end - (px + 12) - 4), sm, px + 12, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            drawSwitch(right, mid, mFee, kGlass, mA);
            addHit(LLRect(right - 40, y - 3 - rh, right + 6, y - 3 - 2 * rh), H_FEE);
            if (!mFee) { addHit(LLRect(px + 6, y - 3 - rh, right - 44, y - 3 - 2 * rh), H_FEE); }
            // the content rating, chosen here and not asked about in a pop-up
            mid = y - 3 - 2 * rh - rh / 2;
            const S32 bw = 92;
            addText(mText, fitText(sm, kvtr("Content rating"), right - 2 * bw - 6 - (px + 12) - 4), sm, px + 12, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            const S32 bh = 24;
            for (S32 i = 1; i >= 0; --i)
            {
                const bool mature = i == 1;
                const S32 x0 = mature ? right - bw : right - 2 * bw - 6;
                const LLRect r(x0, mid + bh / 2, x0 + bw, mid - bh / 2);
                const bool on = mRating == (mature ? 2 : 1);
                const bool hov = over(r);
                const bool down = hov && lit(r);
                if (!kvui::plate(r, mRating == 0 ? kWarn : mA, true, hov, down, on, mRating == 0))
                {
                    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.30f) : (hov ? withAlpha(mA, 0.18f) : kvpalette::veil(0.05f))), true);
                    dx_rect_2d(r, on || hov ? withAlpha(mA, 0.9f) : (mRating == 0 ? withAlpha(kWarn, 0.7f) : kvpalette::veil(0.16f)), false);
                }
                const LLColor4 badge = mature ? LLColor4(0.85f, 0.64f, 0.11f, 1.f) : LLColor4(0.18f, 0.62f, 0.35f, 1.f);
                fillCircle((F32)r.mLeft + 13.f, (F32)(r.mTop + r.mBottom) / 2.f, 8.f, badge, 20);
                addText(mText, mature ? "M" : "G", bold, r.mLeft + 13, (r.mTop + r.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
                addText(mText, mature ? LLTrans::getString("SIM_ACCESS_MATURE") : LLTrans::getString("SIM_ACCESS_PG"), sm, r.mLeft + 26, (r.mTop + r.mBottom) / 2, on ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
                addHit(r, H_RATE, mature ? 2 : 1);
            }
            y -= h + 8;
        }

        // ---- cost ----
        {
            const S32 h = 112;
            card(LLRect(px, y, px + cw, y - h));
            S32 ly = y - 11;
            addText(mText, kvtr("Creating this group costs"), sm, px + 12, ly, kDim);
            addText(mText, llformat("L$ %d", cost_now), bold, px + cw - 12, ly, kWarn, DXFont::RIGHT);
            ly -= 20;
            addText(mText, kvtr("Your balance"), sm, px + 12, ly, kDim);
            addText(mText, llformat("L$ %d", balance_now), bold, px + cw - 12, ly, balance_now < cost_now ? kBad : kGood, DXFont::RIGHT);
            ly -= 23;
            // the fee of each membership level, yours highlighted
            S32 tx = px + 12;
            static const char* const kTiers[3] = { "Base", "Premium", "Premium_Plus" };
            bool first = true;
            for (const char* t : kTiers)
            {
                if (!LLAgentBenefitsMgr::has(t)) { continue; }
                const bool current = LLAgentBenefitsMgr::isCurrent(t);
                const std::string piece = LLTrans::getString(std::string(t) + "Membership") + llformat(" L$ %d", LLAgentBenefitsMgr::get(t).getCreateGroupCost());
                if (!first) { addText(mText, "|", sm, tx, ly, kMute); tx += sm->getWidth("|") + 8; }
                addText(mText, piece, sm, tx, ly, current ? kWarn : kDim);
                tx += sm->getWidth(piece) + 8;
                first = false;
            }
            ly -= mLh + 9;
            const LinkLayout lay = layoutLinked(sm, kvtr("A group with one member is deleted: invite people within 48 hours."), cw - 24);
            for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, px + 12 + sg.x, ly - sg.line * (mLh + 2), kMute); }
            y -= h + 8;
        }
    }

    // ---- the footer: what is still needed, or what went wrong, and the two buttons ----
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(0, foot_h, mW, 0), kBar, true);
        dx_line_2d(0, foot_h, mW, foot_h, kvpalette::veil(0.1f));
        const S32 bh = mLh + 10;
        const S32 top = 10 + bh;
        S32 right = mW - 8;
        std::string msg;
        LLColor4 col = kMute;
        if (mCreated)
        {
            const std::string label = kvtr("Open Group Info");
            const S32 bw = sm->getWidth(label) + 26;
            button(LLRect(right - bw, top, right, top - bh), label, true, true, H_INFO);
            msg = kvtrf("L$ [AMOUNT] charged.", { { "[AMOUNT]", llformat("%d", cost_now) } });
        }
        else
        {
            const std::vector<std::string> need = missing();
            const std::string create_label = kvtrf("Create group for L$ [AMOUNT]", { { "[AMOUNT]", llformat("%d", cost_now) } });
            const S32 cbw = sm->getWidth(create_label) + 26;
            const bool can = need.empty() && !mPending && !mConfirm;
            button(LLRect(right - cbw, top, right, top - bh), create_label, true, can, H_CREATE);
            right -= cbw + 6;
            const S32 xbw = sm->getWidth(kvtr("Cancel")) + 22;
            button(LLRect(right - xbw, top, right, top - bh), kvtr("Cancel"), false, true, H_CANCEL);
            if (!mError.empty()) { msg = mError; col = kBad; }
            else if (mPending) { msg = kvtr("Creating the group..."); col = kWarn; }
            else if (mNoAnswer) { msg = kvtr("No reply from the server. Check your groups first."); col = kWarn; }
            else if (!need.empty())
            {
                std::string list;
                for (size_t i = 0; i < need.size(); ++i) { list += (i ? ", " : "") + need[i]; }
                msg = kvtrf("Still needed: [LIST]", { { "[LIST]", list } });
            }
            else { msg = kvtr("Ready to create."); col = kGood; }
        }
        (void)right;
        // one line above the buttons; a long reason from the server shows in full when the pointer is over it
        addText(mText, fitText(sm, msg, mW - 22), sm, 11, foot_h - 8, col);
        if (sm->getWidth(msg) > mW - 22 && over(LLRect(0, foot_h, mW, foot_h - mLh - 12))) { setToolTip(LLStringExplicit(msg)); }
    }
    flushText(mText);

    // ---- the one confirmation, inside the window ----
    if (mConfirm && !mCreated)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rect, LLColor4(0.f, 0.f, 0.f, 0.66f), true);
        mHits.clear();
        const S32 w = 320;
        const S32 h = 146;
        const LLRect r((mW - w) / 2, (mH + h) / 2, (mW + w) / 2, (mH - h) / 2);
        card(r);
        addText(mText, kvtr("CREATE THIS GROUP"), bold, r.mLeft + 14, r.mTop - 12, mix(kTint, kvpalette::veil(1.f), 0.45f));
        addText(mText, fitText(bold, trimmedName(), w - 28), bold, r.mLeft + 14, r.mTop - 12 - mBh - 6, kText);
        std::string what = mRating == 2
            ? (mOpen ? kvtr("Moderate content, anyone can join") : kvtr("Moderate content, by invitation"))
            : (mOpen ? kvtr("General content, anyone can join") : kvtr("General content, by invitation"));
        if (mFee) { what = kvtrf("[SUMMARY], joining costs L$ [AMOUNT]", { { "[SUMMARY]", what }, { "[AMOUNT]", llformat("%d", mFeeAmt) } }); }
        const LinkLayout lay = layoutLinked(sm, what, w - 28);
        for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, r.mLeft + 14 + sg.x, r.mTop - 12 - 2 * mBh - 10 - sg.line * (mLh + 2), kDim); }
        S32 ky = r.mTop - 12 - 2 * mBh - 10 - 2 * (mLh + 2) - 6;
        addText(mText, kvtr("Charged now"), sm, r.mLeft + 14, ky, kMute);
        addText(mText, llformat("L$ %d", cost_now), bold, r.mRight - 14, ky, kWarn, DXFont::RIGHT);
        ky -= mLh + 6;
        addText(mText, kvtr("Balance after"), sm, r.mLeft + 14, ky, kMute);
        addText(mText, llformat("L$ %d", balance_now - cost_now), sm, r.mRight - 14, ky, kText, DXFont::RIGHT);
        const S32 bh = mLh + 10;
        const std::string pay = kvtrf("Pay L$ [AMOUNT] and create", { { "[AMOUNT]", llformat("%d", cost_now) } });
        const S32 pw = sm->getWidth(pay) + 26;
        button(LLRect(r.mRight - 14 - pw, r.mBottom + 12 + bh, r.mRight - 14, r.mBottom + 12), pay, true, true, H_CONF_OK);
        const S32 bw = sm->getWidth(kvtr("Back")) + 22;
        button(LLRect(r.mRight - 14 - pw - 6 - bw, r.mBottom + 12 + bh, r.mRight - 14 - pw - 6, r.mBottom + 12), kvtr("Back"), false, true, H_CONF_CANCEL);
        flushText(mText);
    }

    syncEditors(show_editors, name_r, key_r, charter_r);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVGroupCreateView::activate(const Hit& h)
{
    switch (h.kind)
    {
    case H_THEME: kvui::nextWindowTheme(this); break;
    case H_RATE: mRating = h.a; break;
    case H_OPEN: mOpen = !mOpen; break;
    case H_FEE: mFee = !mFee; break;
    case H_FEESTEP: mFeeAmt = std::clamp(mFeeAmt + h.a, 0, kFeeMax); break;
    case H_CLEARPIC: setPicture(LLUUID::null); break;
    case H_CANCEL:
        if (LLFloater* fl = getParentByType<LLFloater>()) { fl->closeFloater(); }
        break;
    case H_CREATE:
        if (missing().empty() && !mPending) { mConfirm = true; }
        break;
    case H_CONF_CANCEL: mConfirm = false; break;
    case H_CONF_OK:
        mConfirm = false;
        send();
        break;
    case H_INFO:
    {
        const LLUUID id = mCreatedId;
        if (LLFloater* fl = getParentByType<LLFloater>()) { fl->closeFloater(); }
        if (id.notNull()) { LLGroupActions::show(id); }
        break;
    }
    default: break;
    }
}

bool KVGroupCreateView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        mMouseX = x;
        mMouseY = y;
        activate(h);
        return true;
    }
    if (mConfirm) { return true; }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGroupCreateView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVGroupCreateView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVGroupCreateView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVGroupCreateView::handleKeyHere(KEY key, MASK mask)
{
    if (key == KEY_ESCAPE && mConfirm)
    {
        mConfirm = false;
        return true;
    }
    return LLView::handleKeyHere(key, mask);
}

// a texture dragged from the inventory onto the square becomes the group's picture
bool KVGroupCreateView::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data, EAcceptance* accept, std::string& tooltip_msg)
{
    if (mCreated || mConfirm || !mDropRect.pointInRect(x, y))
    {
        return LLView::handleDragAndDrop(x, y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg);
    }
    LLInventoryItem* item = (LLInventoryItem*)cargo_data;
    if (cargo_type == DAD_TEXTURE && item)
    {
        *accept = ACCEPT_YES_SINGLE;
        if (drop) { setPicture(item->getAssetUUID()); }
    }
    else
    {
        *accept = ACCEPT_NO;
    }
    return true;
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVGroupCreate::LLFloaterKVGroupCreate(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVGroupCreate::postBuild()
{
    if (LLLineEditor* te = findChild<LLLineEditor>("group_name")) { te->setPrevalidate(LLTextValidate::validateASCIINoLeadingSpace); }
    return true;
}

void LLFloaterKVGroupCreate::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

static KVGroupCreateHost* createHost()
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_group_create");
    return fl ? dynamic_cast<KVGroupCreateHost*>(fl->findChild<LLView>("create_view")) : nullptr;
}

void LLFloaterKVGroupCreate::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    if (KVGroupCreateHost* host = dynamic_cast<KVGroupCreateHost*>(findChild<LLView>("create_view"))) { host->reset(); }
}

// static
void LLFloaterKVGroupCreate::show()
{
    LLFloaterReg::showInstance("kv_group_create");
}

// static
void LLFloaterKVGroupCreate::created(const LLUUID& group_id)
{
    LLStatusBar::sendMoneyBalanceRequest();
    KVGroupCreateHost* host = createHost();
    if (!host || !host->created(group_id)) { LLGroupActions::show(group_id); }
}

// static
bool LLFloaterKVGroupCreate::failed(const std::string& message)
{
    // [S24] the view is told even when closed, so it stops waiting
    KVGroupCreateHost* host = createHost();
    return host && host->failed(message) && LLFloaterReg::instanceVisible("kv_group_create");
}
