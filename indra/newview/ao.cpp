/**
 * @file ao.cpp
 * @brief Anything concerning the Viewer Side Animation Overrider GUI
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * Copyright (C) 2011, Zi Ree @ Second Life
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

#include "ao.h"
#include "aoengine.h"
#include "aoset.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "lltextvalidate.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerinventory.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Animation Overrider                                                  |
// |                                                                          |
// | A strip that is always on show: the power, the state you are in, the     |
// | animation playing for it and the set. One arrow opens the editor (every  |
// | state as a chip, the animations of the state, the cycle) and the options.|
// | The engine does everything; this file only draws what it holds and sends |
// | the clicks to it. Buttons, switches, the slider and the level bars take  |
// | the DISP colour; each tab keeps its own colour for its icon and headings.|
// +--------------------------------------------------------------------------+

namespace
{
	using namespace kvui;

	const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
	const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
	const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
	const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
	const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
	const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
	const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);
	const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);

	enum Tab { T_EDIT = 0, T_OPT, T_COUNT };
	const char* const kTabName[T_COUNT] = { "Editor", "Options" };
	const U32 kTabColors[T_COUNT] = { 0xFF6AC8, 0x3DDC97 };

	enum HitKind
	{
		H_POWER, H_PREV, H_NEXT, H_SETBTN, H_RENAME, H_SITS, H_MORE, H_TAB, H_THEME,
		H_ACTIVATE, H_DEFAULT, H_ADD, H_REMOVE, H_RELOAD, H_STATE, H_ROW, H_UP, H_DOWN, H_TRASH,
		H_CYCLE, H_RANDOM, H_SLIDER, H_STEP, H_OPT, H_SETITEM, H_DROPBG, H_LISTSCROLL
	};

	enum Opt { O_SITS = 0, O_SMART, O_STANDS, O_MOUSELOOK };

	const S32 kRowHeight = 22;
	const S32 kRowsShown = 6;
	const S32 kSliderMax = 120;

	struct StateChip
	{
		const char* label;
		S32 state;
	};

	struct StateGroup
	{
		const char* title;
		std::vector<StateChip> chips;
	};

	// every state of a set, in the groups the editor shows them in
	const std::vector<StateGroup>& stateGroups()
	{
		static const std::vector<StateGroup> groups =
		{
			{ "Ground", {
				{ "Standing", AOSet::Standing }, { "Walking", AOSet::Walking }, { "Running", AOSet::Running },
				{ "Turning Right", AOSet::TurningRight }, { "Turning Left", AOSet::TurningLeft }, { "Jumping", AOSet::Jumping },
				{ "Pre Jumping", AOSet::PreJumping }, { "Landing", AOSet::Landing }, { "Soft Landing", AOSet::SoftLanding },
				{ "Standing Up", AOSet::StandingUp }, { "Typing", AOSet::Typing } } },
			{ "Crouch and sit", {
				{ "Sitting", AOSet::Sitting }, { "Sitting On Ground", AOSet::SittingOnGround },
				{ "Crouching", AOSet::Crouching }, { "Crouch Walking", AOSet::CrouchWalking } } },
			{ "Air", {
				{ "Falling", AOSet::Falling }, { "Flying", AOSet::Flying }, { "Flying Slow", AOSet::FlyingSlow },
				{ "Flying Up", AOSet::FlyingUp }, { "Flying Down", AOSet::FlyingDown }, { "Hovering", AOSet::Hovering } } },
			{ "Water", {
				{ "Floating", AOSet::Floating }, { "Swimming Forward", AOSet::SwimmingForward },
				{ "Swimming Up", AOSet::SwimmingUp }, { "Swimming Down", AOSet::SwimmingDown } } }
		};
		return groups;
	}

	LLColor4 fromRgb(U32 rgb)
	{
		return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
	}

	struct Hit
	{
		LLRect rect;
		S32 kind = 0;
		S32 a = 0;
		std::string text;
	};
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVAOView : public LLView
{
public:
	struct Params : public LLInitParam::Block<Params, LLView::Params>
	{
		Params() {}
	};

	// the height the view wants right now: the strip, or the strip with the open tab
	S32 desiredHeight();

	void draw() override;
	bool handleMouseDown(S32 x, S32 y, MASK mask) override;
	bool handleMouseUp(S32 x, S32 y, MASK mask) override;
	bool handleHover(S32 x, S32 y, MASK mask) override;
	bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
	void onMouseLeave(S32 x, S32 y, MASK mask) override;
	void onMouseCaptureLost() override;

	// the drop strip, in this view's own coordinates
	LLRect dropRect() const { return mDropRect; }
	void finishRename();

protected:
	friend class LLUICtrlFactory;
	KVAOView(const Params& p) : LLView(p) {}

private:
	FloaterAO* floater() const { return dynamic_cast<FloaterAO*>(getParentByType<LLFloater>()); }
	void metrics();
	S32 run(bool paint);
	void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
	void listHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
	bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
	bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
	LLColor4 tabColor() const { return fromRgb(kTabColors[mTab]); }
	LLColor4 heading() const { return mix(tabColor(), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f); }
	void card(const LLRect& r, const LLColor4& tint);
	void chip(const LLRect& r, const std::string& label, bool on, bool enabled, const LLColor4& tint);
	void button(const LLRect& r, const std::string& label, bool main, bool enabled);
	void strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color);
	void tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow);
	void drawSwitchAt(S32 right, S32 mid, bool on, bool enabled);
	void drawPower(const LLRect& r, bool on, bool enabled);
	void drawLevel(S32 x, S32 bottom, bool live);
	void drawDropdown(FloaterAO* f, const LLRect& anchor);
	void syncEditor(FloaterAO* f);
	void setSliderFromX(S32 x);
	void press(const Hit& h, S32 x, S32 y);
	void act(const Hit& h);
	std::string stateName(FloaterAO* f, const AOSet::AOState* st) const;

	// ---- state ----
	S32 mTab = T_EDIT;
	bool mDropdown = false;
	S32 mDropScroll = 0;
	bool mRenaming = false;
	bool mEditorWired = false;
	LLRect mRenameRect;
	S32 mListScroll = 0;
	S32 mListRows = 0;
	LLRect mList;
	LLRect mTrack;
	LLRect mSliderRect;
	LLRect mDropRect;
	bool mDragList = false;
	bool mDragSlider = false;
	std::string mArmed;
	F64 mLastRowClick = -10.0;
	S32 mLastRow = -1;
	F64 mLastSetClick = 0.0;

	TextList mText;
	LLColor4 mA, mB;
	S32 mLh = 12;
	S32 mBigLh = 18;
	S32 mW = 0;
	S32 mH = 0;
	std::vector<Hit> mHits;
	S32 mMouseX = -1;
	S32 mMouseY = -1;
	bool mInside = false;
	bool mPressed = false;
	F64 mPressAt = -10.0;
};

static LLDefaultChildRegistry::Register<KVAOView> r("kv_ao_view");

void KVAOView::metrics()
{
	LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
	mLh = std::max(sm->getLineHeight(), 10);
	mBigLh = LLFontDX::getFontSansSerifBig()->getLineHeight();
}

S32 KVAOView::desiredHeight()
{
	metrics();
	FloaterAO* f = floater();
	mW = getRect().getWidth() > 0 ? getRect().getWidth() : (f ? f->getRect().getWidth() : 350);
	return run(false);
}

void KVAOView::addHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
	if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
	Hit h;
	h.rect = r;
	h.kind = kind;
	h.a = a;
	h.text = text;
	mHits.push_back(h);
}

// a hit inside the animation list only counts where the list is showing
void KVAOView::listHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
	LLRect c = r;
	c.mTop = std::min(c.mTop, mList.mTop);
	c.mBottom = std::max(c.mBottom, mList.mBottom);
	addHit(c, kind, a, text);
}

void KVAOView::card(const LLRect& r, const LLColor4& tint)
{
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.035f));
	outlineChamfer(r, 6, withAlpha(tint, 0.26f));
	dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, LLColor4(1.f, 1.f, 1.f, 0.07f));
}

// chips and buttons take the DISP colour
void KVAOView::chip(const LLRect& r, const std::string& label, bool on, bool enabled, const LLColor4& tint)
{
	LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
	const bool hover = enabled && over(r);
	const bool down = hover && lit(r);
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	dx_rect_2d(r, down ? withAlpha(tint, 0.8f) : (on ? withAlpha(tint, 0.30f) : (hover ? withAlpha(tint, 0.20f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
	dx_rect_2d(r, down ? withAlpha(tint, 1.f) : (on || hover ? withAlpha(tint, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f)), false);
	addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVAOView::button(const LLRect& r, const std::string& label, bool main, bool enabled)
{
	LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
	const bool hov = enabled && over(r);
	const bool down = hov && lit(r);
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	const F32 a = !enabled ? 0.04f : (down ? 0.60f : (hov ? 0.28f : (main ? 0.13f : 0.07f)));
	fillChamfer(r, 4, withAlpha(mA, a), withAlpha(mA, a * 0.6f));
	outlineChamfer(r, 4, !enabled ? LLColor4(1.f, 1.f, 1.f, 0.10f) : (down || hov ? withAlpha(mA, 1.f) : (main ? withAlpha(mA, 0.6f) : LLColor4(1.f, 1.f, 1.f, 0.2f))));
	addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVAOView::strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color)
{
	std::vector<LLVector2> pts;
	for (int i = 0; i <= 40; ++i)
	{
		const F32 a = 6.2831853f * (F32)i / 40.f;
		pts.push_back(LLVector2(cx + std::cos(a) * radius, cy + std::sin(a) * radius));
	}
	ribbon(pts, half, color);
}

void KVAOView::tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow)
{
	auto stroke = [&](const std::vector<LLVector2>& pts, F32 half)
	{
		ribbon(pts, half * (glow ? 2.8f : 2.0f), withAlpha(color, glow ? 0.20f : 0.24f));
		ribbon(pts, half * 1.15f, color);
	};
	if (tab == T_EDIT)
	{
		// a pencil
		stroke({ LLVector2(cx - 7.f, cy - 7.f), LLVector2(cx - 5.f, cy - 2.f), LLVector2(cx + 4.f, cy + 7.f), LLVector2(cx + 7.f, cy + 4.f), LLVector2(cx - 2.f, cy - 5.f), LLVector2(cx - 7.f, cy - 7.f) }, 0.9f);
		stroke({ LLVector2(cx + 2.f, cy + 5.f), LLVector2(cx + 5.f, cy + 2.f) }, 0.8f);
	}
	else
	{
		// three sliders
		for (S32 i = 0; i < 3; ++i)
		{
			const F32 y = cy + 6.f - (F32)i * 6.f;
			stroke({ LLVector2(cx - 8.f, y), LLVector2(cx + 8.f, y) }, 0.8f);
			fillCircle(cx - 4.f + (F32)((i * 5) % 9), y, 2.2f, color, 12);
		}
	}
}

void KVAOView::drawSwitchAt(S32 right, S32 mid, bool on, bool enabled)
{
	drawSwitch(right, mid, on, kGlass, enabled ? mA : kMute);
}

// the round power button: a glow while it is on
void KVAOView::drawPower(const LLRect& r, bool on, bool enabled)
{
	const F32 cx = (F32)(r.mLeft + r.mRight) / 2.f;
	const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
	const F32 rad = (F32)r.getWidth() / 2.f - 1.f;
	const bool hov = enabled && over(r);
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	if (on)
	{
		fillCircle(cx, cy, rad + 6.f, withAlpha(mA, 0.07f), 32);
		fillCircle(cx, cy, rad + 3.f, withAlpha(mA, 0.12f), 32);
	}
	fillCircle(cx, cy, rad, mix(kBg, mA, on ? 0.20f : 0.07f), 32);
	strokeCircle(cx, cy, rad, 1.2f, withAlpha(mA, on ? 1.f : (hov ? 0.8f : 0.5f)));
	const LLColor4 col = on ? mA : (hov ? kDim : kMute);
	std::vector<LLVector2> arc;
	for (int i = 0; i <= 24; ++i)
	{
		const F32 a = 1.5708f + 0.62f + (6.2832f - 1.24f) * (F32)i / 24.f;
		arc.push_back(LLVector2(cx + std::cos(a) * rad * 0.46f, cy + std::sin(a) * rad * 0.46f));
	}
	ribbon(arc, on ? 1.6f : 1.3f, col);
	ribbon({ LLVector2(cx, cy + rad * 0.12f), LLVector2(cx, cy + rad * 0.56f) }, on ? 1.6f : 1.3f, col);
}

// seven bars that move while the overrider is on and sit flat while it is off
void KVAOView::drawLevel(S32 x, S32 bottom, bool live)
{
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	const F64 t = LLTimer::getElapsedSeconds();
	for (S32 i = 0; i < 7; ++i)
	{
		F32 h = 2.f;
		if (live) { h = 3.f + 11.f * (0.5f + 0.5f * (F32)std::sin(t * (3.1 + i * 0.9) + i * 1.7)); }
		const LLRect b(x + i * 5, bottom + (S32)h, x + i * 5 + 3, bottom);
		dx_rect_2d(b, live ? withAlpha(mA, 0.95f) : withAlpha(mA, 0.3f), true);
	}
}

std::string KVAOView::stateName(FloaterAO* f, const AOSet::AOState* st) const
{
	if (f && f->mSetList.empty()) { return f->getString("ao_no_sets_loaded"); }
	return st ? st->mName : std::string("No state");
}

// +--------------------------------------------------------------------------+
// | LAYOUT AND DRAWING                                                       |
// +--------------------------------------------------------------------------+

// the whole view from the top, one flow for measuring and for painting; returns the height used
S32 KVAOView::run(bool paint)
{
	FloaterAO* f = floater();
	LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
	LLFontDX* bold = LLFontDX::getFontSansSerifBold();
	LLFontDX* big = LLFontDX::getFontSansSerifBig();
	const S32 W = mW;
	const S32 pad = 10;
	S32 y = paint ? mH : 0;
	const S32 top0 = y;

	const bool reloading = f && f->mReloading;
	const bool sets_ok = f && f->mSetControlsEnabled && f->mSelectedSet;
	const bool states_ok = f && f->mStateControlsEnabled && f->mSelectedState;
	AOEngine& engine = AOEngine::instance();
	const bool power = gSavedPerAccountSettings.getBOOL("UseAO");
	const AOSet::AOState* now_state = f ? engine.getCurrentState() : nullptr;

	// ---- the strip: power, the state and what plays, previous and next ----
	y -= 8;
	const S32 np_h = std::max(46, mBigLh + mLh + 12);
	if (paint)
	{
		const LLRect pr(pad, y, pad + 46, y - 46);
		drawPower(pr, power, true);
		addHit(pr, H_POWER);
		if (over(pr)) { setToolTip(LLStringExplicit("Turn the overrider on or off")); }

		const S32 bs = 28;
		const LLRect nx(W - pad - bs, y - 2, W - pad, y - 2 - bs);
		const LLRect pv(nx.mLeft - 4 - bs, y - 2, nx.mLeft - 4, y - 2 - bs);
		auto arrow = [&](const LLRect& r, bool left, S32 kind, const char* tip)
		{
			const bool en = states_ok && !reloading;
			const bool hov = en && over(r);
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(r, hov ? withAlpha(mA, lit(r) ? 0.6f : 0.2f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
			dx_rect_2d(r, hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
			const F32 cx = (F32)(r.mLeft + r.mRight) / 2.f;
			const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
			const F32 d = left ? -1.f : 1.f;
			ribbon({ LLVector2(cx - d * 2.5f, cy + 5.f), LLVector2(cx + d * 2.5f, cy), LLVector2(cx - d * 2.5f, cy - 5.f) }, 1.0f, en ? (hov ? kText : kDim) : kMute);
			if (en) { addHit(r, kind); }
			if (hov) { setToolTip(LLStringExplicit(tip)); }
		};
		arrow(pv, true, H_PREV, "Previous animation of this state");
		arrow(nx, false, H_NEXT, "Next animation of this state");

		const S32 x0 = pr.mRight + 12;
		const S32 avail = pv.mLeft - 10 - x0;
		const std::string sname = stateName(f, now_state);
		std::string anim;
		if (now_state && power)
		{
			for (const AOSet::AOAnimation& a : now_state->mAnimations)
			{
				if (a.mAssetUUID == now_state->mCurrentAnimationID) { anim = a.mName; break; }
			}
			if (anim.empty() && now_state->mCurrentAnimation < now_state->mAnimations.size()) { anim = now_state->mAnimations[now_state->mCurrentAnimation].mName; }
		}
		if (!power) { anim = "overrider off"; }
		else if (anim.empty()) { anim = now_state ? std::string("no animation") : std::string("waiting for an animation"); }
		const LLColor4 glow = power ? mA : kMute;
		addText(mText, fitText(big, sname, avail), big, x0 + 1, y - 2, withAlpha(glow, 0.25f));
		addText(mText, fitText(big, sname, avail), big, x0, y - 2, glow);
		addText(mText, fitText(sm, anim, avail - 44), sm, x0, y - 2 - mBigLh - 3, kDim);
		drawLevel(pv.mLeft - 6 - 33, y - np_h + 4, power && now_state);
	}
	y -= np_h + 8;

	// ---- the set row: the set, rename, sits and the arrow that opens the editor ----
	const S32 qh = std::max(26, mLh + 14);
	LLRect set_btn;
	if (paint)
	{
		const S32 more_w = sm->getWidth("Editor") + 34;
		const S32 sits_w = sm->getWidth("Sits") + 42;
		const S32 pen_w = qh;
		const LLRect more(W - pad - more_w, y, W - pad, y - qh);
		const LLRect sits(more.mLeft - 8 - sits_w, y, more.mLeft - 8, y - qh);
		const LLRect pen(sits.mLeft - 6 - pen_w, y, sits.mLeft - 6, y - qh);
		set_btn = LLRect(pad, y, pen.mLeft - 4, y - qh);
		mRenameRect = set_btn;

		// the set
		{
			const bool en = sets_ok && !reloading;
			const bool hov = en && over(set_btn);
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(set_btn, LLColor4(0.f, 0.f, 0.f, 0.35f), true);
			dx_rect_2d(set_btn, hov || mDropdown ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
			std::string label = f && f->mSetList.empty() ? f->getString("ao_no_sets_loaded") : (f ? f->mSetName : std::string());
			if (f && f->mSelectedSet && engine.getCurrentSet() == f->mSelectedSet) { label += "  (active)"; }
			if (!mRenaming) { addText(mText, fitText(sm, label, set_btn.getWidth() - 30), sm, set_btn.mLeft + 8, (set_btn.mTop + set_btn.mBottom) / 2, en ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER); }
			const F32 cx = (F32)set_btn.mRight - 12.f;
			const F32 cy = (F32)(set_btn.mTop + set_btn.mBottom) / 2.f;
			ribbon({ LLVector2(cx - 3.5f, cy + 2.f), LLVector2(cx, cy - 1.5f), LLVector2(cx + 3.5f, cy + 2.f) }, 0.9f, en ? kDim : kMute);
			if (en) { addHit(set_btn, H_SETBTN); }
			if (hov) { setToolTip(LLStringExplicit("Choose the set to edit")); }
		}
		// rename
		{
			const bool en = sets_ok && !reloading;
			const bool hov = en && over(pen);
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(pen, hov ? withAlpha(mA, 0.2f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
			dx_rect_2d(pen, hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
			const F32 cx = (F32)(pen.mLeft + pen.mRight) / 2.f;
			const F32 cy = (F32)(pen.mTop + pen.mBottom) / 2.f;
			const LLColor4 col = en ? (hov ? kText : kDim) : kMute;
			ribbon({ LLVector2(cx - 5.f, cy - 5.f), LLVector2(cx - 4.f, cy - 1.f), LLVector2(cx + 3.f, cy + 6.f), LLVector2(cx + 6.f, cy + 3.f), LLVector2(cx - 1.f, cy - 4.f), LLVector2(cx - 5.f, cy - 5.f) }, 0.8f, col);
			if (en) { addHit(pen, H_RENAME); }
			if (hov) { setToolTip(LLStringExplicit("Rename this set")); }
		}
		// the sit override, on the set that is selected
		{
			const bool en = sets_ok && !reloading;
			addText(mText, "Sits", sm, sits.mLeft + 2, (sits.mTop + sits.mBottom) / 2, en ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
			drawSwitchAt(sits.mRight - 2, (sits.mTop + sits.mBottom) / 2, f && f->mSelectedSet && f->mSelectedSet->getSitOverride(), en);
			if (en) { addHit(sits, H_SITS); }
			if (over(sits)) { setToolTip(LLStringExplicit("Use the sit animations of this set")); }
		}
		// the arrow
		{
			const bool hov = over(more);
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(more, f && f->mMore ? withAlpha(mA, 0.22f) : (hov ? withAlpha(mA, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
			dx_rect_2d(more, hov || (f && f->mMore) ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
			addText(mText, "Editor", sm, more.mLeft + 9, (more.mTop + more.mBottom) / 2, hov || (f && f->mMore) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
			const F32 cx = (F32)more.mRight - 13.f;
			const F32 cy = (F32)(more.mTop + more.mBottom) / 2.f;
			std::vector<LLVector2> chev;
			if (f && f->mMore) { chev = { LLVector2(cx - 3.5f, cy - 1.5f), LLVector2(cx, cy + 2.f), LLVector2(cx + 3.5f, cy - 1.5f) }; }
			else { chev = { LLVector2(cx - 3.5f, cy + 2.f), LLVector2(cx, cy - 1.5f), LLVector2(cx + 3.5f, cy + 2.f) }; }
			ribbon(chev, 0.9f, hov || (f && f->mMore) ? kText : kDim);
			addHit(more, H_MORE);
		}
	}
	y -= qh + 8;

	std::string footer;
	if (f && f->mMore)
	{
		// ---- the tabs and the DISP chip ----
		const S32 tab_h = 30;
		if (paint)
		{
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(LLRect(0, y + 4, W, y - tab_h - 4), kBar, true);
			dx_line_2d(0, y + 4, W, y + 4, LLColor4(1.f, 1.f, 1.f, 0.10f));
			dx_line_2d(0, y - tab_h - 4, W, y - tab_h - 4, withAlpha(mA, 0.25f));
			const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
			const std::string tl = std::string("DISP: ") + themeName(theme);
			const S32 tw = sm->getWidth(tl) + 18;
			const S32 ch = mLh + 8;
			const LLRect tr(W - 8 - tw, y - (tab_h - ch) / 2, W - 8, y - (tab_h - ch) / 2 - ch);
			chip(tr, tl, false, true, mA);
			addHit(tr, H_THEME);
			S32 x = 8;
			for (S32 t = 0; t < T_COUNT; ++t)
			{
				const LLColor4 col = fromRgb(kTabColors[t]);
				const S32 w = 32 + (t == mTab ? sm->getWidth(kTabName[t]) + 6 : 0);
				const LLRect r(x, y, x + w, y - tab_h);
				const bool sel = t == mTab;
				const bool hov = over(r);
				if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
				else if (hov) { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
				tabIcon(t, (F32)r.mLeft + 16.f, (F32)(r.mTop + r.mBottom) / 2.f, sel || hov ? col : mix(col, kDim, 0.4f), sel);
				if (sel) { addText(mText, kTabName[t], sm, r.mLeft + 30, (r.mTop + r.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER); }
				addHit(r, H_TAB, t);
				x += w + 3;
			}
		}
		y -= tab_h + 12;

		const S32 cw = W - 2 * pad;
		if (mTab == T_EDIT)
		{
			// the set actions
			{
				const S32 bh = mLh + 10;
				if (paint)
				{
					const bool en = sets_ok && !reloading;
					const bool is_active = f->mSelectedSet && engine.getCurrentSet() == f->mSelectedSet;
					const bool is_default = f->mSelectedSet && engine.getDefaultSet() == f->mSelectedSet;
					S32 x = pad;
					auto place = [&](const char* label, S32 kind, bool main, bool enabled, const char* tip)
					{
						const S32 bw = sm->getWidth(label) + 20;
						const LLRect r(x, y, x + bw, y - bh);
						button(r, label, main, enabled);
						if (enabled) { addHit(r, kind); }
						if (enabled && over(r)) { setToolTip(LLStringExplicit(tip)); }
						x += bw + 4;
					};
					place(is_active ? "Active" : "Activate", H_ACTIVATE, true, en && !is_active, "Use this set now");
					place(is_default ? "Default set" : "Make default", H_DEFAULT, false, en && !is_default, "The set that plays when you log in");
					// new, remove and reload sit at the right
					S32 rx = W - pad;
					const S32 rw = sm->getWidth("Reload") + 20;
					const LLRect rr(rx - rw, y, rx, y - bh);
					button(rr, "Reload", false, !reloading && !f->mImportRunning);
					if (!reloading && !f->mImportRunning) { addHit(rr, H_RELOAD); }
					rx = rr.mLeft - 4;
					const LLRect rm(rx - bh, y, rx, y - bh);
					button(rm, "-", false, en);
					if (en) { addHit(rm, H_REMOVE); }
					if (en && over(rm)) { setToolTip(LLStringExplicit("Remove this set")); }
					rx = rm.mLeft - 4;
					const LLRect ad(rx - bh, y, rx, y - bh);
					button(ad, "+", false, !reloading);
					if (!reloading) { addHit(ad, H_ADD); }
					if (!reloading && over(ad)) { setToolTip(LLStringExplicit("Make a new set")); }
				}
				y -= bh + 10;
			}

			// the state chips
			for (const StateGroup& g : stateGroups())
			{
				if (paint)
				{
					std::string up = g.title;
					LLStringUtil::toUpper(up);
					addText(mText, up, bold, pad + 2, y, heading());
				}
				y -= mLh + 5;
				S32 x = pad;
				for (const StateChip& c : g.chips)
				{
					AOSet::AOState* st = f && f->mSelectedSet ? f->mSelectedSet->getState(c.state) : nullptr;
					const S32 count = st ? (S32)st->mAnimations.size() : 0;
					const std::string count_text = llformat("%d", count);
					const S32 cw2 = sm->getWidth(c.label) + sm->getWidth(count_text) + 24;
					if (x + cw2 > W - pad && x > pad) { x = pad; y -= mLh + 8 + 3; }
					if (paint)
					{
						const LLRect r(x, y, x + cw2, y - (mLh + 8));
						const bool editing = f->mStateIndex == c.state;
						const bool here = st && st == now_state;
						const bool hov = states_ok && over(r);
						gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
						dx_rect_2d(r, editing ? withAlpha(tabColor(), 0.24f) : (hov ? withAlpha(mA, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
						dx_rect_2d(r, here ? kGood : (editing ? withAlpha(tabColor(), 0.9f) : (hov ? withAlpha(mA, 0.8f) : LLColor4(1.f, 1.f, 1.f, 0.16f))), false);
						const LLColor4 ink = !states_ok ? kMute : (editing || hov ? kText : (count ? kDim : kMute));
						addText(mText, c.label, sm, r.mLeft + 6, (r.mTop + r.mBottom) / 2, ink, LLFontDX::LEFT, LLFontDX::VCENTER);
						addText(mText, count_text, sm, r.mRight - 6, (r.mTop + r.mBottom) / 2, count ? withAlpha(mA, 0.95f) : kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
						if (states_ok) { addHit(r, H_STATE, c.state); }
					}
					x += cw2 + 3;
				}
				y -= mLh + 8 + 8;
			}

			// the animations of the state
			AOSet::AOState* st = f->mSelectedState;
			const S32 count = st ? (S32)st->mAnimations.size() : 0;
			mListRows = count;
			const S32 shown = std::max(1, std::min(count, kRowsShown));
			const S32 list_h = shown * kRowHeight;
			const S32 list_w = cw - (count > kRowsShown ? 10 : 0);
			if (paint)
			{
				mList = LLRect(pad, y, pad + cw, y - list_h);
				mListScroll = std::clamp(mListScroll, 0, std::max(0, count * kRowHeight - list_h));
				flushText(mText);
				gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
				dx_rect_2d(mList, LLColor4(0.f, 0.f, 0.f, 0.28f), true);
				dx_rect_2d(mList, withAlpha(tabColor(), 0.35f), false);
				{
					LLLocalClipRect list_clip(mList);
					if (count == 0)
					{
						addText(mText, f->getString("ao_no_animations_loaded"), sm, mList.mLeft + 10, (mList.mTop + mList.mBottom) / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
					}
					for (S32 i = 0; i < count; ++i)
					{
						const S32 rt = mList.mTop + mListScroll - i * kRowHeight;
						if (rt < mList.mBottom || rt - kRowHeight > mList.mTop) { continue; }
						const LLRect rr(mList.mLeft, rt, mList.mLeft + list_w, rt - kRowHeight);
						const AOSet::AOAnimation& an = st->mAnimations[i];
						const bool sel = i == f->mSelectedRow;
						const bool playing = f->mSelectedSet && f->mSelectedSet->getMotion() == st->mRemapID && st->mCurrentAnimationID == an.mAssetUUID;
						const bool hov = states_ok && over(rr) && mList.pointInRect(mMouseX, mMouseY);
						gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
						if (sel) { dx_rect_2d(rr, withAlpha(tabColor(), 0.20f), true); }
						else if (hov) { dx_rect_2d(rr, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
						dx_line_2d(rr.mLeft, rr.mBottom, rr.mRight, rr.mBottom, LLColor4(1.f, 1.f, 1.f, 0.05f));
						addText(mText, llformat("%d", i + 1), sm, rr.mLeft + 8, (rr.mTop + rr.mBottom) / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
						addText(mText, fitText(sm, an.mName, list_w - 70), sm, rr.mLeft + 30, (rr.mTop + rr.mBottom) / 2, playing ? kGood : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
						if (playing && power)
						{
							const F64 t = LLTimer::getElapsedSeconds();
							for (S32 b = 0; b < 4; ++b)
							{
								const S32 bh = 2 + (S32)(7.f * (0.5f + 0.5f * (F32)std::sin(t * (3.0 + b * 1.1) + b * 1.9)));
								dx_rect_2d(LLRect(rr.mRight - 30 + b * 5, rr.mBottom + 7 + bh, rr.mRight - 27 + b * 5, rr.mBottom + 7), kGood, true);
							}
						}
						if (states_ok) { listHit(rr, H_ROW, i); }
					}
					flushText(mText);
				}
				// the scroll thumb
				mTrack = LLRect();
				if (count > kRowsShown)
				{
					const S32 th = mList.getHeight() - 4;
					const S32 thumb_h = std::max(18, th * list_h / (count * kRowHeight));
					const F32 fr = (F32)mListScroll / (F32)std::max(1, count * kRowHeight - list_h);
					const S32 thumb_top = mList.mTop - 2 - (S32)(fr * (F32)(th - thumb_h));
					mTrack = LLRect(mList.mRight - 9, mList.mTop - 2, mList.mRight - 1, mList.mBottom + 2);
					dx_rect_2d(LLRect(mList.mRight - 6, thumb_top, mList.mRight - 3, thumb_top - thumb_h), withAlpha(mA, over(mTrack) || mDragList ? 0.8f : 0.45f), true);
					addHit(mTrack, H_LISTSCROLL);
				}
			}
			y -= list_h + 8;

			// move, remove, cycle and random
			{
				const S32 bh = mLh + 10;
				if (paint)
				{
					const bool row_ok = states_ok && f->mSelectedRow >= 0 && f->mSelectedRow < count;
					S32 x = pad;
					const LLRect up(x, y, x + bh, y - bh);
					button(up, "^", false, row_ok && f->mSelectedRow > 0);
					if (row_ok && f->mSelectedRow > 0) { addHit(up, H_UP); }
					x += bh + 4;
					const LLRect dn(x, y, x + bh, y - bh);
					button(dn, "v", false, row_ok && f->mSelectedRow < count - 1);
					if (row_ok && f->mSelectedRow < count - 1) { addHit(dn, H_DOWN); }
					x += bh + 4;
					const bool armed = mArmed == "trash";
					const std::string rl = armed ? "Confirm remove" : "Remove";
					const S32 rw = sm->getWidth("Confirm remove") + 20;
					const LLRect rm(x, y, x + rw, y - bh);
					button(rm, rl, false, row_ok);
					if (row_ok) { addHit(rm, H_TRASH); }
					// cycle and random
					const bool cyc = st && st->mCycle;
					const bool cyc_en = states_ok && !reloading;
					S32 rx = W - pad;
					const S32 sw_w = 36;
					const S32 mid = y - bh / 2;
					const LLRect rnd(rx - (sm->getWidth("Random") + 8 + sw_w), y, rx, y - bh);
					addText(mText, "Random", sm, rnd.mLeft + 2, mid, cyc && cyc_en ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
					drawSwitchAt(rnd.mRight - 2, mid, st && st->mRandom, cyc && cyc_en);
					if (cyc && cyc_en) { addHit(rnd, H_RANDOM); }
					const LLRect cy(rnd.mLeft - 10 - (sm->getWidth("Cycle") + 8 + sw_w), y, rnd.mLeft - 10, y - bh);
					addText(mText, "Cycle", sm, cy.mLeft + 2, mid, cyc_en ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
					drawSwitchAt(cy.mRight - 2, mid, cyc, cyc_en);
					if (cyc_en) { addHit(cy, H_CYCLE); }
				}
				y -= bh + 8;
			}

			// the cycle time
			{
				const S32 rh = std::max(24, mLh + 12);
				if (paint)
				{
					const bool cyc = st && st->mCycle;
					const bool en = states_ok && !reloading && cyc;
					const F32 seconds = st ? st->mCycleTime : 0.f;
					addText(mText, "Cycle time", sm, pad + 2, y - rh / 2, en ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
					const S32 sx0 = pad + sm->getWidth("Cycle time") + 16;
					const S32 step = rh - 4;
					const LLRect plus(W - pad - step, y - 2, W - pad, y - 2 - step);
					const LLRect minus(plus.mLeft - 3 - step, y - 2, plus.mLeft - 3, y - 2 - step);
					const S32 ro_w = std::max(50, sm->getWidth("000 s") + 14);
					const LLRect ro(minus.mLeft - 8 - ro_w, y, minus.mLeft - 8, y - rh);
					const LLRect track(sx0, y - rh / 2 + 3, ro.mLeft - 12, y - rh / 2 - 3);
					mSliderRect = LLRect(track.mLeft - 4, y, track.mRight + 4, y - rh);
					gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
					dx_rect_2d(track, LLColor4(1.f, 1.f, 1.f, 0.10f), true);
					const F32 fr = std::clamp(seconds / (F32)kSliderMax, 0.f, 1.f);
					const S32 kx = track.mLeft + (S32)(fr * (F32)track.getWidth());
					dx_rect_2d(LLRect(track.mLeft, track.mTop, kx, track.mBottom), withAlpha(en ? mA : kMute, 0.65f), true);
					fillCircle((F32)kx, (F32)(track.mTop + track.mBottom) / 2.f, over(mSliderRect) || mDragSlider ? 6.f : 5.f, en ? mA : kMute, 16);
					if (en) { addHit(mSliderRect, H_SLIDER); }
					dx_rect_2d(ro, LLColor4(0.f, 0.f, 0.f, 0.35f), true);
					dx_rect_2d(ro, withAlpha(en ? mA : kMute, 0.35f), false);
					const std::string readout = seconds <= 0.f ? std::string("off") : llformat("%d s", (S32)std::round(seconds));
					addText(mText, readout, bold, (ro.mLeft + ro.mRight) / 2, (ro.mTop + ro.mBottom) / 2, en ? mA : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
					button(minus, "-", false, en);
					if (en) { addHit(minus, H_STEP, -1); }
					button(plus, "+", false, en);
					if (en) { addHit(plus, H_STEP, 1); }
				}
				y -= rh + 6;
			}

			// the drop strip for a notecard of animations
			{
				const S32 dh = mLh + 14;
				if (paint)
				{
					mDropRect = LLRect(pad, y, pad + cw, y - dh);
					const bool hot = LLTimer::getElapsedSeconds() < f->mDropHotUntil;
					gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
					if (hot) { dx_rect_2d(mDropRect, withAlpha(mA, 0.14f), true); }
					const LLColor4 dc = withAlpha(mA, hot ? 0.95f : 0.5f);
					for (S32 t = mDropRect.mLeft; t < mDropRect.mRight; t += 8)
					{
						const S32 e = std::min(t + 4, mDropRect.mRight);
						dx_line_2d(t, mDropRect.mTop, e, mDropRect.mTop, dc);
						dx_line_2d(t, mDropRect.mBottom, e, mDropRect.mBottom, dc);
					}
					for (S32 t = mDropRect.mBottom; t < mDropRect.mTop; t += 8)
					{
						const S32 e = std::min(t + 4, mDropRect.mTop);
						dx_line_2d(mDropRect.mLeft, t, mDropRect.mLeft, e, dc);
						dx_line_2d(mDropRect.mRight, t, mDropRect.mRight, e, dc);
					}
					addText(mText, "Drop an animation notecard or animations here", sm, (mDropRect.mLeft + mDropRect.mRight) / 2, (mDropRect.mTop + mDropRect.mBottom) / 2, hot ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
				}
				y -= dh + 10;
			}

			if (f->mSelectedSet)
			{
				const S32 n = f->mSelectedState ? (S32)f->mSelectedState->mAnimations.size() : 0;
				footer = llformat("%s%s  |  %d animation%s in %s", f->mSetName.c_str(), engine.getCurrentSet() == f->mSelectedSet ? " (active)" : "", n, n == 1 ? "" : "s", f->mSelectedState ? f->mSelectedState->mName.c_str() : "this state");
			}
		}
		else
		{
			// ---- the options ----
			struct Option { S32 code; const char* title; const char* text; };
			static const Option options[4] = {
				{ O_SITS, "Override sits", "Use the sit animations of the set when you sit." },
				{ O_SMART, "Smart sits", "Pause the override when it would clash with the animation the object plays." },
				{ O_STANDS, "Use stands", "Play the stand animations. Reload the overrider to see the change." },
				{ O_MOUSELOOK, "Disable stands in mouselook", "Keep your own stand animation while you are in mouselook." } };
			S32 total = 0;
			std::vector<S32> heights;
			for (const Option& o : options)
			{
				const LinkLayout lay = layoutLinked(sm, o.text, cw - 24 - 46);
				heights.push_back(mLh + 6 + lay.lines * (mLh + 2) + 12);
				total += heights.back();
			}
			if (paint)
			{
				card(LLRect(pad, y, pad + cw, y - total - 12), tabColor());
			}
			S32 oy = y - 6;
			for (S32 i = 0; i < 4; ++i)
			{
				const Option& o = options[i];
				if (paint)
				{
					const bool sit_on = f->mSelectedSet && f->mSelectedSet->getSitOverride();
					bool on = false;
					bool en = sets_ok && !reloading;
					switch (o.code)
					{
					case O_SITS: on = sit_on; break;
					case O_SMART: on = f->mSelectedSet && f->mSelectedSet->getSmart(); en = en && sit_on; break;
					case O_STANDS: on = gSavedPerAccountSettings.getBOOL("UseAOStands"); en = true; break;
					default: on = f->mSelectedSet && f->mSelectedSet->getMouselookStandDisable(); break;
					}
					const LLRect row(pad + 6, oy, pad + cw - 6, oy - heights[i]);
					addText(mText, o.title, bold, row.mLeft + 6, oy - 4, en ? kText : kMute);
					const LinkLayout lay = layoutLinked(sm, o.text, cw - 24 - 46);
					for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, row.mLeft + 6 + sg.x, oy - 4 - mLh - 3 - sg.line * (mLh + 2), kMute); }
					drawSwitchAt(row.mRight - 6, (row.mTop + row.mBottom) / 2, on, en);
					if (en) { addHit(row, H_OPT, o.code); }
					if (i < 3) { gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE); dx_line_2d(row.mLeft + 6, row.mBottom, row.mRight - 6, row.mBottom, LLColor4(1.f, 1.f, 1.f, 0.07f)); }
				}
				oy -= heights[i];
			}
			y -= total + 12 + 10;
			if (f->mSelectedSet) { footer = f->mSetName + (engine.getCurrentSet() == f->mSelectedSet ? " (active)" : ""); }
		}

		// ---- the footer ----
		const S32 fh = mLh + 10;
		if (paint)
		{
			gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
			dx_rect_2d(LLRect(0, y + 2, W, y - fh), kBar, true);
			dx_line_2d(0, y + 2, W, y + 2, LLColor4(1.f, 1.f, 1.f, 0.10f));
			if (reloading) { footer = "Reloading the overrider..."; }
			addText(mText, fitText(sm, footer, W - 20), sm, 10, y - fh / 2 + 1, reloading ? kGood : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
		}
		y -= fh;
	}
	else { y -= 0; }

	const S32 total = (paint ? top0 : 0) - y;

	// ---- the set list, over everything ----
	if (paint && mDropdown && f)
	{
		flushText(mText);
		drawDropdown(f, set_btn);
	}
	return total;
}

// the sets, as a card under the set button
void KVAOView::drawDropdown(FloaterAO* f, const LLRect& anchor)
{
	LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
	AOEngine& engine = AOEngine::instance();
	addHit(LLRect(0, mH, mW, 0), H_DROPBG);
	const S32 rh = mLh + 10;
	const S32 n = (S32)f->mSetList.size();
	const S32 shown = std::max(1, std::min(n, 8));
	mDropScroll = std::clamp(mDropScroll, 0, std::max(0, n - shown));
	const LLRect cardr(anchor.mLeft, anchor.mBottom - 2, anchor.mRight + 40, anchor.mBottom - 2 - shown * rh - 6);
	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	fillChamfer(cardr, 4, kvtheme::themed(LLColor4(0.03f, 0.06f, 0.10f, 0.98f)), kvtheme::themed(LLColor4(0.02f, 0.045f, 0.08f, 0.98f)));
	outlineChamfer(cardr, 4, withAlpha(mA, 0.9f));
	addHit(cardr, H_DROPBG + 1000);
	for (S32 i = 0; i < shown; ++i)
	{
		const S32 idx = i + mDropScroll;
		if (idx >= n) { break; }
		AOSet* s = f->mSetList[idx];
		const LLRect r(cardr.mLeft + 3, cardr.mTop - 3 - i * rh, cardr.mRight - 3, cardr.mTop - 3 - (i + 1) * rh);
		const bool sel = s->getName() == f->mSetName;
		const bool hov = over(r);
		gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
		if (hov) { dx_rect_2d(r, withAlpha(mA, 0.25f), true); }
		else if (sel) { dx_rect_2d(r, withAlpha(mA, 0.12f), true); }
		std::string label = s->getName();
		if (s == engine.getDefaultSet()) { label += " (default)"; }
		addText(mText, fitText(sm, label, r.getWidth() - 60), sm, r.mLeft + 8, (r.mTop + r.mBottom) / 2, sel ? mA : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
		if (s == engine.getCurrentSet()) { addText(mText, "active", sm, r.mRight - 8, (r.mTop + r.mBottom) / 2, kGood, LLFontDX::RIGHT, LLFontDX::VCENTER); }
		addHit(r, H_SETITEM, idx, s->getName());
	}
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

// the rename box is a real text box, placed over the set name while a set is being renamed
void KVAOView::syncEditor(FloaterAO* f)
{
	LLLineEditor* editor = f->findChild<LLLineEditor>("ao_rename");
	if (!editor) { return; }
	if (!mEditorWired)
	{
		mEditorWired = true;
		editor->setCommitCallback(boost::bind(&KVAOView::finishRename, this));
		editor->setFocusLostCallback(boost::bind(&KVAOView::finishRename, this));
	}
	if (!mRenaming || mRenameRect.getWidth() < 20)
	{
		if (editor->getVisible()) { editor->setVisible(false); }
		return;
	}
	LLRect r = mRenameRect;
	r.translate(getRect().mLeft, getRect().mBottom);
	if (!(editor->getRect() == r)) { editor->setShape(r); }
	if (!editor->getVisible()) { editor->setVisible(true); }
}

void KVAOView::finishRename()
{
	if (!mRenaming) { return; }
	mRenaming = false;
	FloaterAO* f = floater();
	if (!f) { return; }
	LLLineEditor* editor = f->findChild<LLLineEditor>("ao_rename");
	if (!editor) { return; }
	const std::string name = editor->getText();
	editor->setVisible(false);
	if (!name.empty() && name != f->mSetName) { f->onRenameSet(name); }
}

void KVAOView::draw()
{
	themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
	metrics();
	const LLRect rect = getLocalRect();
	mW = rect.getWidth();
	mH = rect.getHeight();
	mHits.clear();
	setToolTip(LLStringExplicit(std::string()));
	FloaterAO* f = floater();

	gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
	softBackdrop(rect, kBg, mA, mB);
	LLLocalClipRect clip(rect);
	if (f)
	{
		run(true);
		flushText(mText);
		syncEditor(f);
	}
	LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVAOView::setSliderFromX(S32 x)
{
	FloaterAO* f = floater();
	if (!f || !f->mSelectedState) { return; }
	const S32 left = mSliderRect.mLeft + 4;
	const S32 width = std::max(1, mSliderRect.getWidth() - 8);
	const F32 fr = std::clamp((F32)(x - left) / (F32)width, 0.f, 1.f);
	f->onChangeCycleTime((F32)std::round(fr * (F32)kSliderMax));
}

void KVAOView::press(const Hit& h, S32 x, S32 y)
{
	switch (h.kind)
	{
	case H_SLIDER:
		mDragSlider = true;
		setSliderFromX(x);
		gFocusMgr.setMouseCapture(this);
		break;
	case H_LISTSCROLL:
		mDragList = true;
		gFocusMgr.setMouseCapture(this);
		break;
	case H_ROW:
	{
		// two presses on one row close together are a double click (a popped-out window forwards only plain presses)
		const F64 now = LLTimer::getElapsedSeconds();
		const bool twice = h.a == mLastRow && now - mLastRowClick <= (F64)GetDoubleClickTime() / 1000.0;
		mLastRow = h.a;
		mLastRowClick = twice ? -10.0 : now;
		act(h);
		if (twice)
		{
			if (FloaterAO* f = floater()) { f->onDoubleClick(); }
		}
		break;
	}
	default: act(h); break;
	}
}

void KVAOView::act(const Hit& h)
{
	FloaterAO* f = floater();
	if (!f) { return; }
	if (h.kind != H_TRASH) { mArmed.clear(); }
	switch (h.kind)
	{
	case H_POWER: gSavedPerAccountSettings.setBOOL("UseAO", !gSavedPerAccountSettings.getBOOL("UseAO")); break;
	case H_PREV: f->onClickPrevious(); break;
	case H_NEXT: f->onClickNext(); break;
	case H_SETBTN: mDropdown = !mDropdown; mDropScroll = 0; break;
	case H_DROPBG: mDropdown = false; break;
	case H_SETITEM:
		mDropdown = false;
		// the small strip activates the set it picks, the editor only picks it to be edited
		f->onSelectSetByName(h.text, !f->mMore);
		break;
	case H_RENAME:
		if (f->mSelectedSet)
		{
			if (LLLineEditor* editor = f->findChild<LLLineEditor>("ao_rename"))
			{
				mDropdown = false;
				mRenaming = true;
				editor->setText(LLStringExplicit(f->mSetName));
				editor->setFocus(true);
				editor->selectAll();
			}
		}
		break;
	case H_SITS: if (f->mSelectedSet) { f->onCheckOverrideSits(!f->mSelectedSet->getSitOverride()); } break;
	case H_MORE: if (f->mMore) { f->onClickLess(); } else { f->onClickMore(); } break;
	case H_TAB: mTab = h.a; break;
	case H_THEME: gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount); break;
	case H_ACTIVATE: f->onClickActivate(); break;
	case H_DEFAULT: f->onCheckDefault(); break;
	case H_ADD: f->onClickAdd(); break;
	case H_REMOVE: f->onClickRemove(); break;
	case H_RELOAD: f->onClickReload(); break;
	case H_STATE: f->onSelectState(h.a); mListScroll = 0; break;
	case H_ROW: f->mSelectedRow = f->mSelectedRow == h.a ? -1 : h.a; break;
	case H_UP: f->onClickMoveUp(); break;
	case H_DOWN: f->onClickMoveDown(); break;
	case H_TRASH:
		if (mArmed == "trash") { f->onClickTrash(); mArmed.clear(); }
		else { mArmed = "trash"; }
		break;
	case H_CYCLE: if (f->mSelectedState) { f->onCheckCycle(!f->mSelectedState->mCycle); } break;
	case H_RANDOM: if (f->mSelectedState) { f->onCheckRandomize(!f->mSelectedState->mRandom); } break;
	case H_STEP: if (f->mSelectedState) { f->onChangeCycleTime(std::max(0.f, f->mSelectedState->mCycleTime + (F32)h.a)); } break;
	case H_OPT:
		if (!f->mSelectedSet && h.a != O_STANDS) { break; }
		switch (h.a)
		{
		case O_SITS: f->onCheckOverrideSits(!f->mSelectedSet->getSitOverride()); break;
		case O_SMART: f->onCheckSmart(!f->mSelectedSet->getSmart()); break;
		case O_STANDS: gSavedPerAccountSettings.setBOOL("UseAOStands", !gSavedPerAccountSettings.getBOOL("UseAOStands")); break;
		default: f->onCheckDisableStands(!f->mSelectedSet->getMouselookStandDisable()); break;
		}
		break;
	default: break;
	}
}

bool KVAOView::handleMouseDown(S32 x, S32 y, MASK mask)
{
	mPressed = true;
	mPressAt = LLTimer::getElapsedSeconds();
	mMouseX = x;
	mMouseY = y;
	if (mRenaming)
	{
		// a press outside the box ends the rename (the box also commits when it loses focus)
		finishRename();
	}
	for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
	{
		if (!it->rect.pointInRect(x, y)) { continue; }
		const Hit h = *it;
		if (h.kind == H_DROPBG + 1000) { return true; }
		press(h, x, y);
		return true;
	}
	return LLView::handleMouseDown(x, y, mask);
}

bool KVAOView::handleMouseUp(S32 x, S32 y, MASK mask)
{
	mPressed = false;
	if (mDragSlider || mDragList)
	{
		mDragSlider = false;
		mDragList = false;
		if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
		return true;
	}
	return LLView::handleMouseUp(x, y, mask);
}

void KVAOView::onMouseCaptureLost()
{
	mDragSlider = false;
	mDragList = false;
	mPressed = false;
}

bool KVAOView::handleHover(S32 x, S32 y, MASK mask)
{
	mMouseX = x;
	mMouseY = y;
	mInside = true;
	if (mDragSlider) { setSliderFromX(x); }
	else if (mDragList && mListRows > kRowsShown)
	{
		const S32 span = std::max(1, mTrack.getHeight());
		const F32 fr = std::clamp((F32)(mTrack.mTop - y) / (F32)span, 0.f, 1.f);
		mListScroll = (S32)(fr * (F32)(mListRows * kRowHeight - mList.getHeight()));
	}
	return true;
}

bool KVAOView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
	if (mDropdown) { mDropScroll += clicks > 0 ? 1 : -1; return true; }
	if (mList.pointInRect(x, y) && mListRows > kRowsShown)
	{
		mListScroll = std::clamp(mListScroll + clicks * kRowHeight, 0, std::max(0, mListRows * kRowHeight - mList.getHeight()));
		return true;
	}
	return LLView::handleScrollWheel(x, y, clicks);
}

void KVAOView::onMouseLeave(S32 x, S32 y, MASK mask)
{
	mInside = false;
	LLView::onMouseLeave(x, y, mask);
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

FloaterAO::FloaterAO(const LLSD& key)
	: LLTransientDockableFloater(nullptr, true, key), LLEventTimer(10.f),
	mSelectedSet(nullptr),
	mSelectedState(nullptr),
	mStateIndex(AOSet::Standing),
	mSelectedRow(-1),
	mReloading(false),
	mSetControlsEnabled(false),
	mStateControlsEnabled(false),
	mCanDragAndDrop(false),
	mImportRunning(false),
	mMore(true),
	mDropHotUntil(0.0),
	mView(nullptr)
{
	mEventTimer.stop();
}

void FloaterAO::setFocus(bool b)
{
	if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
	LLTransientDockableFloater::setFocus(b);
}

// the window is as tall as the view wants: the strip, or the strip with the open tab
void FloaterAO::draw()
{
	// a minimised window keeps its bar: sizing it to the view would stretch the bar back out
	if (mView && !isMinimized())
	{
		const S32 want_h = mView->desiredHeight() + 22;
		if (getRect().getHeight() != want_h)
		{
			const S32 old_h = getRect().getHeight();
			reshape(getRect().getWidth(), want_h);
			translate(0, old_h - want_h);
		}
	}
	LLTransientDockableFloater::draw();
}

void FloaterAO::reloading(bool reload)
{
	if (reload)
	{
		mEventTimer.start();
	}
	else
	{
		mEventTimer.stop();
	}

	mReloading = reload;
	enableSetControls(!reload);
	enableStateControls(!reload);
}

bool FloaterAO::tick()
{
	// reloading took too long, probably missed the signal, so we hide the reload cover
	LL_WARNS("AOEngine") << "AO reloading timeout." << LL_ENDL;
	updateList();
	return false;
}

// the state being edited, for the set that is selected
void FloaterAO::updateAnimationList()
{
	mSelectedRow = -1;
	mSelectedState = mSelectedSet ? mSelectedSet->getState(mStateIndex) : nullptr;

	if (!mSelectedSet)
	{
		enableStateControls(false);
		return;
	}

	if (!mReloading)
	{
		enableStateControls(true);
	}
}

void FloaterAO::updateList()
{
	mImportRunning = false;

	// Lambda provides simple Alpha sorting, note this is case sensitive.
	auto sortRuleLambda = [](const AOSet* s1, const AOSet* s2) -> bool
		{
			return s1->getName() < s2->getName();
		};

	mSetList = AOEngine::instance().getSetList();
	std::sort(mSetList.begin(), mSetList.end(), sortRuleLambda);

	// remember currently selected animation set name
	std::string currentSetName = mSetName;

	mSelectedRow = -1;
	reloading(false);

	if (mSetList.empty())
	{
		LL_DEBUGS("AOEngine") << "empty set list" << LL_ENDL;
		mSetName.clear();
		mSelectedSet = nullptr;
		mSelectedState = nullptr;
		enableSetControls(false);
		return;
	}

	// make sure we have an animation set name to display
	if (currentSetName.empty())
	{
		// selected animation set was empty, get the currently active animation set from the engine
		currentSetName = AOEngine::instance().getCurrentSetName();
		LL_DEBUGS("AOEngine") << "Current set name was empty, fetched name \"" << currentSetName << "\" from AOEngine" << LL_ENDL;

		if (currentSetName.empty())
		{
			// selected animation set was empty, get the name of the first animation set in the list
			currentSetName = mSetList[0]->getName();
			LL_DEBUGS("AOEngine") << "Current set name still empty, fetched first set's name \"" << currentSetName << "\"" << LL_ENDL;
		}
	}

	AOSet* found = nullptr;
	for (AOSet* set : mSetList)
	{
		if (set->getName() == currentSetName) { found = set; break; }
	}
	if (!found)
	{
		// the set that was selected is gone: the first one takes its place
		found = mSetList[0];
		currentSetName = found->getName();
	}

	mSetName = currentSetName;
	mSelectedSet = AOEngine::instance().selectSetByName(currentSetName);
	if (!mSelectedSet) { mSelectedSet = found; }
	updateAnimationList();

	enableSetControls(true);
}

bool FloaterAO::postBuild()
{
	mView = getChild<KVAOView>("ao_view");

	AOEngine::instance().setReloadCallback(boost::bind(&FloaterAO::updateList, this));
	AOEngine::instance().setAnimationChangedCallback(boost::bind(&FloaterAO::onAnimationChanged, this, _1));

	mMore = gSavedPerAccountSettings.getBOOL("UseFullAOInterface");
	setCanResize(mMore);

	reloading(true);

	updateList();

	return LLDockableFloater::postBuild();
}

void FloaterAO::enableSetControls(bool enable)
{
	mSetControlsEnabled = enable;

	if (!enable)
	{
		enableStateControls(enable);
	}
}

void FloaterAO::enableStateControls(bool enable)
{
	mStateControlsEnabled = enable;
	mCanDragAndDrop = enable;
}

void FloaterAO::onOpen(const LLSD& key)
{
	updateList(); // S24 do something :D
}

void FloaterAO::onClose(bool app_quitting)
{
	// S24 we are out of here
	if (app_quitting)
		return;
}

// pick the set to edit; the small strip activates it as well
void FloaterAO::onSelectSetByName(const std::string& name, bool activate)
{
	AOSet* set = AOEngine::instance().getSetByName(name);
	if (!set)
	{
		return;
	}

	// only update the interface when we actually selected a different set - FIRE-29542
	if (mSelectedSet != set)
	{
		mSelectedSet = set;
		mSetName = name;

		updateAnimationList();
	}

	if (activate)
	{
		onClickActivate();
	}
}

void FloaterAO::onSelectState(S32 state_index)
{
	mStateIndex = llclamp(state_index, 0, (S32)AOSet::AOSTATES_MAX - 1);
	mSelectedRow = -1;
	mSelectedState = mSelectedSet ? mSelectedSet->getState(mStateIndex) : nullptr;
}

void FloaterAO::onRenameSet(const std::string& new_name)
{
	if (!mSelectedSet)
	{
		LL_WARNS("AOEngine") << "Rename AO set without set selected." << LL_ENDL;
		return;
	}

	std::string name = new_name;
	LLStringUtil::trim(name);

	LLUIString new_set_name = name;

	if (!name.empty())
	{
		if (
			LLTextValidate::validateASCIIPrintableNoPipe.validate(new_set_name.getWString()) && // only allow ASCII
			name.find_first_of(":|") == std::string::npos)                              // don't allow : or |
		{
			if (AOEngine::instance().renameSet(mSelectedSet, name))
			{
				mSetName = name;
				reloading(true);
				return;
			}
		}
		else
		{
			LLSD args;
			args["AO_SET_NAME"] = name;
			LLNotificationsUtil::add("RenameAOMustBeASCII", args);
		}
	}
}

void FloaterAO::onClickActivate()
{
	if (!mSelectedSet)
	{
		return;
	}

	LL_DEBUGS("AOEngine") << "Set activated: " << mSetName << LL_ENDL;
	AOEngine::instance().selectSet(mSelectedSet);
}

void FloaterAO::onClickReload()
{
	reloading(true);

	mSelectedSet = nullptr;
	mSelectedState = nullptr;

	AOEngine::instance().reload(false);
	updateList();
}

void FloaterAO::onClickAdd()
{
	LLNotificationsUtil::add("NewAOSet", LLSD(), LLSD(), boost::bind(&FloaterAO::newSetCallback, this, _1, _2));
}

bool FloaterAO::newSetCallback(const LLSD& notification, const LLSD& response)
{
	std::string newSetName = response["message"].asString();
	S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

	LLStringUtil::trim(newSetName);

	LLUIString new_set_name = newSetName;

	if (newSetName.empty())
	{
		return false;
	}
	if (
		!LLTextValidate::validateASCIIPrintableNoPipe.validate(new_set_name.getWString()) ||        // only allow ASCII
		newSetName.find_first_of(":|") != std::string::npos)                            // don't allow : or |
	{
		LLSD args;
		args["AO_SET_NAME"] = newSetName;
		LLNotificationsUtil::add("NewAOCantContainNonASCII", args);
		return false;
	}

	if (option == 0)
	{
		AOEngine::instance().addSet(newSetName, [this](const LLUUID& new_cat_id)
			{
				reloading(true);
			});
	}
	return false;
}

void FloaterAO::onClickRemove()
{
	if (!mSelectedSet)
	{
		return;
	}

	LLSD args;
	args["AO_SET_NAME"] = mSelectedSet->getName();
	LLNotificationsUtil::add("RemoveAOSet", args, LLSD(), boost::bind(&FloaterAO::removeSetCallback, this, _1, _2));
}

bool FloaterAO::removeSetCallback(const LLSD& notification, const LLSD& response)
{
	S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

	if (option == 0)
	{
		if (AOEngine::instance().removeSet(mSelectedSet))
		{
			reloading(true);
			// to prevent snapping back to deleted set
			mSetName.clear();
			mSelectedSet = nullptr;
			mSelectedState = nullptr;
			mSelectedRow = -1;
			return true;
		}
	}
	return false;
}

// the default set can be made the default, not unmade: another set takes over
void FloaterAO::onCheckDefault()
{
	if (mSelectedSet && mSelectedSet != AOEngine::instance().getDefaultSet())
	{
		AOEngine::instance().setDefaultSet(mSelectedSet);
	}
}

void FloaterAO::onCheckOverrideSits(bool on)
{
	if (mSelectedSet)
	{
		AOEngine::instance().setOverrideSits(mSelectedSet, on);
	}
}

void FloaterAO::onCheckSmart(bool on)
{
	if (mSelectedSet)
	{
		AOEngine::instance().setSmart(mSelectedSet, on);
	}
}

void FloaterAO::onCheckDisableStands(bool on)
{
	if (mSelectedSet)
	{
		AOEngine::instance().setDisableMouselookStands(mSelectedSet, on);
	}
}

void FloaterAO::onClickMoveUp()
{
	if (!mSelectedState || mSelectedRow < 0)
	{
		return;
	}

	if (AOEngine::instance().swapWithPrevious(mSelectedState, mSelectedRow))
	{
		--mSelectedRow;
	}
}

void FloaterAO::onClickMoveDown()
{
	if (!mSelectedState || mSelectedRow < 0 || mSelectedRow >= (S32)mSelectedState->mAnimations.size() - 1)
	{
		return;
	}

	if (AOEngine::instance().swapWithNext(mSelectedState, mSelectedRow))
	{
		++mSelectedRow;
	}
}

void FloaterAO::onClickTrash()
{
	if (!mSelectedState || mSelectedRow < 0)
	{
		return;
	}

	AOEngine::instance().removeAnimation(mSelectedSet, mSelectedState, mSelectedRow);
	mSelectedRow = -1;
}

void FloaterAO::onCheckCycle(bool on)
{
	if (mSelectedState)
	{
		AOEngine::instance().setCycle(mSelectedState, on);
	}
}

void FloaterAO::onCheckRandomize(bool on)
{
	if (mSelectedState)
	{
		AOEngine::instance().setRandomize(mSelectedState, on);
	}
}

void FloaterAO::onChangeCycleTime(F32 seconds)
{
	if (mSelectedState)
	{
		AOEngine::instance().setCycleTime(mSelectedState, llclamp(seconds, 0.f, 999.f));
	}
}

void FloaterAO::onClickPrevious()
{
	AOEngine::instance().cycle(AOEngine::CyclePrevious, true);
}

void FloaterAO::onClickNext()
{
	AOEngine::instance().cycle(AOEngine::CycleNext, true);
}

// <AS:Chanayane> Double click on animation in AO
void FloaterAO::onDoubleClick()
{
	if (!mSelectedState || mSelectedRow < 0 || mSelectedRow >= (S32)mSelectedState->mAnimations.size())
	{
		return;
	}
	const LLUUID animUUID = mSelectedState->mAnimations[mSelectedRow].mInventoryUUID;
	if (animUUID.isNull())
	{
		return;
	}

	// do nothing if animation is for a different state than the active state
	if (mSelectedState != AOEngine::instance().getCurrentState())
	{
		return;
	}

	// activate AO set if necessary
	if (AOEngine::instance().getCurrentSet() != mSelectedSet)
	{
		LL_DEBUGS("AOEngine") << "Set activated: " << mSetName << LL_ENDL;
		AOEngine::instance().selectSet(mSelectedSet);
	}

	AOEngine::instance().playAnimation(animUUID);
}
// </AS:Chanayane>

void FloaterAO::onClickMore()
{
	mMore = true;
	setCanResize(true);

	gSavedPerAccountSettings.setBOOL("UseFullAOInterface", true);
}

void FloaterAO::onClickLess()
{
	mMore = false;
	setCanResize(false);

	gSavedPerAccountSettings.setBOOL("UseFullAOInterface", false);
}

void FloaterAO::onAnimationChanged(const LLUUID& animation)
{
	LL_DEBUGS("AOEngine") << "Received animation change to " << animation << LL_ENDL;

	// the playing row is worked out from the state each frame; this keeps the id for anything that asks
	mPlayingId = animation;
}

// virtual
bool FloaterAO::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType type, void* data,
	EAcceptance* accept, std::string& tooltipMsg)
{
	// no drag & drop on small interface
	if (!mMore)
	{
		tooltipMsg = getString("ao_dnd_only_on_full_interface");
		*accept = ACCEPT_NO;
		return true;
	}

	LLInventoryItem* item = (LLInventoryItem*)data;

	if (type == DAD_NOTECARD)
	{
		if (mImportRunning)
		{
			*accept = ACCEPT_NO;
			return true;
		}
		*accept = ACCEPT_YES_SINGLE;
		if (!drop) { mDropHotUntil = LLTimer::getElapsedSeconds() + 0.25; }
		if (item && drop)
		{
			if (AOEngine::instance().importNotecard(item))
			{
				reloading(true);
				mImportRunning = true;
			}
		}
	}
	else if (type == DAD_ANIMATION)
	{
		if (!drop && (!mSelectedSet || !mSelectedState || !mCanDragAndDrop))
		{
			*accept = ACCEPT_NO;
			return true;
		}
		*accept = ACCEPT_YES_MULTI;
		if (!drop) { mDropHotUntil = LLTimer::getElapsedSeconds() + 0.25; }
		if (item && drop)
		{
			AOEngine::instance().addAnimation(mSelectedSet, mSelectedState, item);

			reloading(true);
		}
	}
	else
	{
		*accept = ACCEPT_NO;
	}

	return true;
}
