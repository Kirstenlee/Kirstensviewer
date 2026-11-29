/**
 * @file kvminesweeper.cpp
 * @brief KV Minesweeper - standalone Minesweeper floater implementation.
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

#include "kvminesweeper.h"

#include "kvgamedraw.h"
#include "llagent.h"
#include "llappviewer.h" // gFrameIntervalSeconds
#include "llaudioengine.h"
#include "lldir.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llrand.h"
#include "llsdserialize.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

namespace
{
    std::string minesweeperBestPath()
    {
        // S24: global to the viewer install, not per-SL-account - same
        // reasoning as every other best-score/stats file in this series.
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "kv_minesweeper_best.xml");
    }

    const S32 CELL = 24;
    const S32 GRID_LEFT = 12;
    const S32 HEADER = 22;           // the floater's title bar, above the view
    const S32 GRID_TOP_OFFSET = 112; // distance from the floater's TOP edge down to the grid's top
    const S32 BOTTOM_MARGIN = 12;
    const S32 CONTROL_MIN_WIDTH = 380; // narrowest the floater can be and still fit the control row (Small board is narrower than this on its own)

    const F32 SOUND_GAIN = 1.0f;
    const F64 HOLD_SECONDS = 0.45;   // a press this long on a covered cell flags it

    // the header: readouts, the status line and the best time. Its height follows the small font, and the board sits under it.
    S32 ledHeight() { return std::max(34, 2 * LLFontDX::getFontSansSerifSmall()->getLineHeight() + 10); }
    S32 gridTopInView()
    {
        const S32 lh = LLFontDX::getFontSansSerifSmall()->getLineHeight();
        return std::max(GRID_TOP_OFFSET - HEADER, 8 + ledHeight() + 4 + (lh + 8) + 4 + (lh + 4) + 6);
    }
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

// The whole window under the title bar: the readouts and buttons, the status line and the board. It reads the game state from the
// floater and sends the clicks back to it.
class KVMinesweeperView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVMinesweeperView(const Params& p) : LLView(p) {}

private:
    enum HitKind { H_NEW, H_SIZE, H_DIFF, H_DISP };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
    };

    KVFloaterMinesweeper* owner() { return dynamic_cast<KVFloaterMinesweeper*>(getParentByType<LLFloater>()); }
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    void cutButton(const LLRect& r, const std::string& label, S32 kind, bool on = false);
    bool cellAt(S32 x, S32 y, S32& row, S32& col) const;
    LLRect cellRect(S32 row, S32 col) const;
    void drawCell(KVFloaterMinesweeper* fl, S32 row, S32 col);
    void drawFlag(F32 cx, F32 cy);
    void drawMine(F32 cx, F32 cy, const LLColor4& color);

    void cancelHold() { mHolding = false; mHoldFired = false; }

    kvui::TextList mText;
    LLColor4 mA, mB;
    std::vector<Hit> mHits;
    LLRect mGridRect;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;

    // a press on a covered cell that is held for HOLD_SECONDS flags it; released sooner it reveals it
    bool mHolding = false;
    bool mHoldFired = false;
    S32 mHoldRow = -1;
    S32 mHoldCol = -1;
    F64 mHoldStart = 0.0;
};

static LLDefaultChildRegistry::Register<KVMinesweeperView> r("kv_minesweeper_view");

LLRect KVMinesweeperView::cellRect(S32 row, S32 col) const
{
    const S32 left = mGridRect.mLeft + col * CELL;
    const S32 top = mGridRect.mTop - row * CELL;
    return LLRect(left, top, left + CELL, top - CELL);
}

bool KVMinesweeperView::cellAt(S32 x, S32 y, S32& row, S32& col) const
{
    if (!mGridRect.pointInRect(x, y)) { return false; }
    col = (x - mGridRect.mLeft) / CELL;
    row = (mGridRect.mTop - y) / CELL;
    return true;
}

void KVMinesweeperView::cutButton(const LLRect& r, const std::string& label, S32 kind, bool on)
{
    const bool hover = over(r);
    kvgame::drawCutButton(mText, r, label, mA, true, hover || on, hover && mPressed);
    Hit h;
    h.rect = r;
    h.kind = kind;
    mHits.push_back(h);
}

// a flag on a pole
void KVMinesweeperView::drawFlag(F32 cx, F32 cy)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    kvgame::tri(cx - 2.f, cy + 7.f, cx + 7.f, cy + 3.f, cx - 2.f, cy - 1.f, kvgame::kWarn);
    dx_line_2d((S32)cx - 2, (S32)cy - 7, (S32)cx - 2, (S32)cy + 7, kvgame::kText);
    dx_line_2d((S32)cx - 5, (S32)cy - 7, (S32)cx + 2, (S32)cy - 7, kvgame::kText);
}

// a mine: a dark core with eight spikes
void KVMinesweeperView::drawMine(F32 cx, F32 cy, const LLColor4& color)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    for (S32 i = 0; i < 8; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / 8.f;
        dx_line_2d((S32)(cx + std::cos(a) * 3.f), (S32)(cy + std::sin(a) * 3.f), (S32)(cx + std::cos(a) * 8.f), (S32)(cy + std::sin(a) * 8.f), color);
    }
    kvui::fillCircle(cx, cy, 4.6f, color, 14);
    kvui::fillCircle(cx - 1.3f, cy + 1.3f, 1.2f, LLColor4(1.f, 1.f, 1.f, 0.85f), 8);
}

void KVMinesweeperView::drawCell(KVFloaterMinesweeper* fl, S32 row, S32 col)
{
    const S32 idx = row * fl->mCols + col;
    const KVFloaterMinesweeper::Cell& cell = fl->mGrid[idx];
    const LLRect full = cellRect(row, col);
    const LLRect r(full.mLeft + 1, full.mTop - 1, full.mRight - 1, full.mBottom + 1);
    const F32 cx = (F32)(full.mLeft + full.mRight) / 2.f;
    const F32 cy = (F32)(full.mTop + full.mBottom) / 2.f;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    if (!cell.revealed)
    {
        const bool hover = !fl->mGameOver && over(full);
        kvui::fillChamfer(r, 3, kvui::mix(kvgame::kPanel, mA, hover ? 0.48f : 0.30f), kvui::mix(kvgame::kPanel, mA, hover ? 0.24f : 0.10f));
        kvui::outlineChamfer(r, 3, kvui::withAlpha(mA, hover ? 0.95f : 0.50f));
        dx_line_2d(r.mLeft + 3, r.mTop - 1, r.mRight - 3, r.mTop - 1, LLColor4(1.f, 1.f, 1.f, 0.16f));
        if (cell.flagged) { drawFlag(cx, cy); }
        return;
    }

    if (idx == fl->mExplodedIdx) { dx_rect_2d(r, LLColor4(1.f, 0.42f, 0.506f, 0.45f), true); }
    else { dx_rect_2d(r, LLColor4(0.f, 0.f, 0.f, 0.35f), true); }
    if (cell.isMine)
    {
        drawMine(cx, cy, idx == fl->mExplodedIdx ? LLColor4(1.f, 0.85f, 0.88f, 1.f) : kvgame::kBad);
    }
    else if (cell.adjacent > 0)
    {
        kvui::addText(mText, llformat("%d", cell.adjacent), LLFontDX::getFontSansSerifBold(), (S32)cx, (S32)cy, fl->numberColor(cell.adjacent), LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
}

void KVMinesweeperView::draw()
{
    KVFloaterMinesweeper* fl = owner();
    if (!fl) { return; }
    kvgame::accents(mA, mB);
    mHits.clear();
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    LLFontDX* mono = LLFontDX::getFontMonospace();

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    kvui::softBackdrop(rect, kvgame::kInk, mA, mB);
    LLLocalClipRect clip(rect);

    // ---- the readouts on the left, the size and level in the middle and the New game button on the right ----
    LLFontDX* small_font = LLFontDX::getFontSansSerifSmall();
    const S32 lh = small_font->getLineHeight();
    const S32 pad = 12;
    const S32 top = H - 8;
    const S32 led_h = ledHeight();
    {
        const S32 mines_left = fl->mMineCount - fl->mFlagCount;
        const LLRect mines_r(pad, top, pad + 78, top - led_h);
        const LLRect time_r(mines_r.mRight + 8, top, mines_r.mRight + 8 + 78, top - led_h);
        kvgame::drawLed(mText, mines_r, kvui::fitText(small_font, kvtr("MINES"), mines_r.getWidth() - 14), llformat("%03d", mines_left), mA, mines_left < 0);
        kvgame::drawLed(mText, time_r, kvui::fitText(small_font, kvtr("TIME"), time_r.getWidth() - 14), llformat("%03d", std::min(999, (S32)fl->mElapsedSeconds)), mA);

        const S32 ng_w = 90;
        const S32 ng_h = lh + 10;
        const LLRect ng_r(W - pad - ng_w, top - (led_h - ng_h) / 2, W - pad, top - (led_h - ng_h) / 2 - ng_h);
        cutButton(ng_r, kvtr("New game"), H_NEW);

        // the two choices fill the space between the TIME readout and the New game button, one over the other
        const S32 bx = time_r.mRight + 8;
        const S32 bw = std::min(118, ng_r.mLeft - 8 - bx);
        if (bw >= 60)
        {
            const S32 bh = (led_h - 2) / 2;
            cutButton(LLRect(bx, top, bx + bw, top - bh), kvtrf("Size: [SIZE]", { { "[SIZE]", kvtr(fl->sizeLabel(fl->mSize).c_str()) } }), H_SIZE);
            cutButton(LLRect(bx, top - led_h + bh, bx + bw, top - led_h), kvtrf("Level: [LEVEL]", { { "[LEVEL]", kvtr(fl->difficultyLabel(fl->mDifficulty).c_str()) } }), H_DIFF);
        }
    }

    // ---- under them: the DISP chip at the right with the terminal line to its left, and the best time ----
    {
        const std::string chip = kvgame::dispLabel();
        const S32 chip_w = small_font->getWidth(chip) + 18;
        const S32 row_top = top - led_h - 4;
        const S32 row_h = lh + 8;
        cutButton(LLRect(W - pad - chip_w, row_top, W - pad, row_top - row_h), chip, H_DISP);
        kvgame::drawTerminal(mText, LLRect(pad, row_top, W - pad - chip_w - 6, row_top - row_h), fl->mStatus, mA);
        kvui::addText(mText, fl->bestLabel(), mono, pad + 2, row_top - row_h - 4 - (lh + 4) / 2, kvgame::kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    // ---- the board ----
    const S32 grid_top = H - gridTopInView();
    mGridRect = LLRect(GRID_LEFT, grid_top, GRID_LEFT + fl->mCols * CELL, grid_top - fl->mRows * CELL);
    kvgame::drawBaize(mGridRect, mA);
    for (S32 row = 0; row < fl->mRows; ++row)
    {
        for (S32 col = 0; col < fl->mCols; ++col) { drawCell(fl, row, col); }
    }
    kvgame::drawBrackets(LLRect(mGridRect.mLeft - 5, mGridRect.mTop + 5, mGridRect.mRight + 5, mGridRect.mBottom - 5), mA);
    // a press that is being held on a cell: a ring fills, and at the end the flag is set
    if (mHolding && !fl->mGameOver)
    {
        const F64 held = LLTimer::getElapsedSeconds() - mHoldStart;
        if (!mHoldFired && held >= HOLD_SECONDS)
        {
            mHoldFired = true;
            fl->onCellRightClicked(mHoldRow, mHoldCol);
        }
        const LLRect hc = cellRect(mHoldRow, mHoldCol);
        const F32 f = mHoldFired ? 1.f : (F32)std::min(1.0, held / HOLD_SECONDS);
        const F32 cx = (F32)(hc.mLeft + hc.mRight) / 2.f;
        const F32 cy = (F32)(hc.mTop + hc.mBottom) / 2.f;
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(hc.mLeft + 1, hc.mTop - 1, hc.mRight - 1, hc.mBottom + 1), kvui::withAlpha(kvgame::kWarn, 0.10f + 0.30f * f), true);
        std::vector<LLVector2> arc;
        const S32 steps = std::max(2, (S32)(24.f * f));
        for (S32 i = 0; i <= steps; ++i)
        {
            const F32 a = 1.5708f - 6.2831853f * f * (F32)i / (F32)steps;
            arc.push_back(LLVector2(cx + std::cos(a) * 9.f, cy + std::sin(a) * 9.f));
        }
        kvui::ribbon(arc, 1.2f, kvgame::kWarn);
    }
    kvui::flushText(mText);

    // ---- the end of the game, over the board ----
    if (fl->mGameOver && fl->mMinesPlaced)
    {
        const bool lost = fl->mExplodedIdx >= 0;
        LLFontDX* huge = LLFontDX::getFontSansSerifHuge();
        const std::string msg = lost ? kvtr("BOOM") : kvtr("CLEARED");
        const LLColor4 col = lost ? kvgame::kBad : kvgame::kGood;
        const S32 cx = (mGridRect.mLeft + mGridRect.mRight) / 2;
        const S32 cy = (mGridRect.mTop + mGridRect.mBottom) / 2;
        const S32 hw = huge->getWidth(msg) / 2 + 22;
        const S32 hh = huge->getLineHeight() / 2 + 8;
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(cx - hw, cy + hh, cx + hw, cy - hh), LLColor4(0.f, 0.f, 0.f, 0.62f), true);
        dx_rect_2d(LLRect(cx - hw, cy + hh, cx + hw, cy - hh), kvui::withAlpha(col, 0.7f), false);
        kvui::addText(mText, msg, huge, cx - 1, cy, kvui::withAlpha(col, 0.3f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        kvui::addText(mText, msg, huge, cx + 1, cy, kvui::withAlpha(col, 0.3f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        kvui::addText(mText, msg, huge, cx, cy, col, LLFontDX::HCENTER, LLFontDX::VCENTER);
        kvui::flushText(mText);
    }
    LLView::draw();
}

bool KVMinesweeperView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    KVFloaterMinesweeper* fl = owner();
    mPressed = true;
    mMouseX = x;
    mMouseY = y;
    if (!fl) { return LLView::handleMouseDown(x, y, mask); }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        switch (it->kind)
        {
        case H_NEW: cancelHold(); fl->onNewGameClicked(); break;
        case H_SIZE: fl->onSizeClicked(); break;
        case H_DIFF: fl->onDifficultyClicked(); break;
        case H_DISP: kvgame::cycleTheme(); break;
        default: break;
        }
        return true;
    }
    S32 row = 0;
    S32 col = 0;
    if (cellAt(x, y, row, col) && row < fl->mRows && col < fl->mCols)
    {
        const KVFloaterMinesweeper::Cell& cell = fl->mGrid[row * fl->mCols + col];
        if (fl->mGameOver) { return true; }
        if (cell.revealed) { return true; }
        // a covered cell waits for the release: a short press reveals it, a long one flags it
        mHolding = true;
        mHoldFired = false;
        mHoldRow = row;
        mHoldCol = col;
        mHoldStart = LLTimer::getElapsedSeconds();
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVMinesweeperView::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    KVFloaterMinesweeper* fl = owner();
    S32 row = 0;
    S32 col = 0;
    if (fl && cellAt(x, y, row, col) && row < fl->mRows && col < fl->mCols)
    {
        fl->onCellRightClicked(row, col);
        return true;
    }
    return LLView::handleRightMouseDown(x, y, mask);
}

bool KVMinesweeperView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    if (mHolding)
    {
        KVFloaterMinesweeper* fl = owner();
        S32 row = 0;
        S32 col = 0;
        // released on the cell it started on, before the flag was set: a plain click
        const bool same = cellAt(x, y, row, col) && row == mHoldRow && col == mHoldCol;
        const bool fired = mHoldFired;
        const S32 hr = mHoldRow;
        const S32 hc = mHoldCol;
        cancelHold();
        if (fl && same && !fired && hr < fl->mRows && hc < fl->mCols) { fl->onCellClicked(hr, hc); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVMinesweeperView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (mHolding)
    {
        // moving off the cell cancels the press
        S32 row = 0;
        S32 col = 0;
        if (!(cellAt(x, y, row, col) && row == mHoldRow && col == mHoldCol)) { cancelHold(); }
    }
    return true;
}

void KVMinesweeperView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    mPressed = false;
    cancelHold();
    LLView::onMouseLeave(x, y, mask);
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

KVFloaterMinesweeper::KVFloaterMinesweeper(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterMinesweeper::~KVFloaterMinesweeper()
{
}

bool KVFloaterMinesweeper::postBuild()
{
    mView = getChild<KVMinesweeperView>("minesweeper_view");

    loadBestTimes();
    newGame();

    return LLFloater::postBuild();
}

void KVFloaterMinesweeper::onClose(bool app_quitting)
{
    // best times are already saved immediately on every new best (see
    // maybeSaveBestTime()) - nothing in-progress is worth persisting here.
}

void KVFloaterMinesweeper::draw()
{
    if (mTiming && !mGameOver)
    {
        mElapsedSeconds += gFrameIntervalSeconds;
    }
    LLFloater::draw();
}

S32 KVFloaterMinesweeper::rowsForSize(BoardSize s) const
{
    switch (s)
    {
        case BoardSize::Small:  return 9;
        case BoardSize::Medium: return 16;
        case BoardSize::Large:  return 16;
    }
    return 9;
}

S32 KVFloaterMinesweeper::colsForSize(BoardSize s) const
{
    switch (s)
    {
        case BoardSize::Small:  return 9;
        case BoardSize::Medium: return 16;
        case BoardSize::Large:  return 30;
    }
    return 9;
}

F32 KVFloaterMinesweeper::densityForDifficulty(Difficulty d) const
{
    switch (d)
    {
        case Difficulty::Easy:   return 0.10f;
        case Difficulty::Medium: return 0.15f;
        case Difficulty::Hard:   return 0.20f;
    }
    return 0.10f;
}

std::string KVFloaterMinesweeper::sizeLabel(BoardSize s) const
{
    switch (s)
    {
        case BoardSize::Small:  return KVTR_NOOP("Small");
        case BoardSize::Medium: return KVTR_NOOP("Medium");
        case BoardSize::Large:  return KVTR_NOOP("Large");
    }
    return "Small";
}

std::string KVFloaterMinesweeper::difficultyLabel(Difficulty d) const
{
    switch (d)
    {
        case Difficulty::Easy:   return KVTR_NOOP("Easy");
        case Difficulty::Medium: return KVTR_NOOP("Medium");
        case Difficulty::Hard:   return KVTR_NOOP("Hard");
    }
    return "Easy";
}

// the number colours, bright enough to read on the dark tiles
LLColor4 KVFloaterMinesweeper::numberColor(S32 n) const
{
    switch (n)
    {
        case 1: return LLColor4(0.35f, 0.82f, 1.0f, 1.0f);   // blue-cyan
        case 2: return LLColor4(0.24f, 0.86f, 0.59f, 1.0f);  // green
        case 3: return LLColor4(1.0f, 0.42f, 0.51f, 1.0f);   // red
        case 4: return LLColor4(0.65f, 0.55f, 1.0f, 1.0f);   // violet
        case 5: return LLColor4(1.0f, 0.71f, 0.33f, 1.0f);   // amber
        case 6: return LLColor4(0.18f, 0.88f, 0.82f, 1.0f);  // teal
        case 7: return LLColor4(1.0f, 1.0f, 1.0f, 1.0f);     // white
        default: return LLColor4(0.59f, 0.64f, 0.71f, 1.0f); // grey (8)
    }
}

void KVFloaterMinesweeper::onSizeClicked()
{
    switch (mSize)
    {
        case BoardSize::Small:  mSize = BoardSize::Medium; break;
        case BoardSize::Medium: mSize = BoardSize::Large;  break;
        case BoardSize::Large:  mSize = BoardSize::Small;  break;
    }
}

void KVFloaterMinesweeper::onDifficultyClicked()
{
    switch (mDifficulty)
    {
        case Difficulty::Easy:   mDifficulty = Difficulty::Medium; break;
        case Difficulty::Medium: mDifficulty = Difficulty::Hard;   break;
        case Difficulty::Hard:   mDifficulty = Difficulty::Easy;   break;
    }
}

void KVFloaterMinesweeper::onNewGameClicked()
{
    newGame();
}

void KVFloaterMinesweeper::newGame()
{
    rebuildGrid();
    setStatus(kvtr("Click to reveal, right-click or hold to flag. First click is always safe."));
}

void KVFloaterMinesweeper::rebuildGrid()
{
    mRows = rowsForSize(mSize);
    mCols = colsForSize(mSize);
    S32 totalCells = mRows * mCols;
    mMineCount = llclamp((S32)llround(totalCells * densityForDifficulty(mDifficulty)), 1, totalCells - 9);

    mGrid.assign(totalCells, Cell());
    mFlagCount = 0;
    mRevealedCount = 0;
    mExplodedIdx = -1;
    mMinesPlaced = false;
    mGameOver = false;
    mTiming = false;
    mElapsedSeconds = 0.0f;

    S32 gridWidth = mCols * CELL;
    S32 gridHeight = mRows * CELL;
    S32 floaterWidth = llmax(gridWidth + 2 * GRID_LEFT, CONTROL_MIN_WIDTH);
    S32 floaterHeight = HEADER + gridTopInView() + gridHeight + BOTTOM_MARGIN;

    // S24: resize by editing the rect directly rather than calling
    // reshape() - reshape() anchors BOTTOM-left and grows the rect
    // up/right, which would walk the title bar up the screen every time
    // the board grows (Small -> Large). setShape() (the same call the
    // floater's own resize handles use for a live drag-resize, see
    // llresizehandle.cpp/llresizebar.cpp) does the full reshape+reposition
    // dance correctly in one proven step. The view follows all four edges,
    // so it grows with the floater and draws the board at its own top left.
    LLRect cur = getRect();
    LLRect target(cur.mLeft, cur.mTop, cur.mLeft + floaterWidth, cur.mTop - floaterHeight);
    setShape(target, false);
}

void KVFloaterMinesweeper::placeMines(S32 safeRow, S32 safeCol)
{
    S32 total = mRows * mCols;
    S32 safeIdx = safeRow * mCols + safeCol;

    std::vector<S32> candidates;
    candidates.reserve(total - 1);
    for (S32 i = 0; i < total; ++i)
    {
        if (i != safeIdx)
        {
            candidates.push_back(i);
        }
    }

    S32 toPlace = llmin(mMineCount, (S32)candidates.size());
    for (S32 i = 0; i < toPlace; ++i)
    {
        S32 j = i + ll_rand((S32)candidates.size() - i);
        std::swap(candidates[i], candidates[j]);
        mGrid[candidates[i]].isMine = true;
    }

    computeAdjacents();
    mMinesPlaced = true;
}

void KVFloaterMinesweeper::computeAdjacents()
{
    for (S32 r = 0; r < mRows; ++r)
    {
        for (S32 c = 0; c < mCols; ++c)
        {
            Cell& cell = mGrid[r * mCols + c];
            if (cell.isMine)
            {
                continue;
            }
            S32 count = 0;
            for (S32 dr = -1; dr <= 1; ++dr)
            {
                for (S32 dc = -1; dc <= 1; ++dc)
                {
                    if (dr == 0 && dc == 0) continue;
                    S32 nr = r + dr, nc = c + dc;
                    if (nr < 0 || nr >= mRows || nc < 0 || nc >= mCols) continue;
                    if (mGrid[nr * mCols + nc].isMine) ++count;
                }
            }
            cell.adjacent = count;
        }
    }
}

void KVFloaterMinesweeper::onCellClicked(S32 row, S32 col)
{
    if (mGameOver)
    {
        return;
    }

    Cell& cell = mGrid[row * mCols + col];
    if (cell.flagged || cell.revealed)
    {
        return;
    }

    if (!mMinesPlaced)
    {
        placeMines(row, col);
        mTiming = true;
        mElapsedSeconds = 0.0f;
    }

    if (cell.isMine)
    {
        cell.revealed = true;
        mGameOver = true;
        mTiming = false;
        mExplodedIdx = row * mCols + col;
        revealAllMines();
        setStatus(kvtr("Boom! Game over - New Game to try again."));
        playSound("UISndInvalidOp");
        return;
    }

    floodReveal(row, col);
    playSound("UISndClick");

    if (checkWinCondition())
    {
        mGameOver = true;
        mTiming = false;
        setStatus(kvtrf("You win! Time: [SECONDS]s", { { "[SECONDS]", llformat("%d", (S32)mElapsedSeconds) } }));
        maybeSaveBestTime();
        playSound("UISndMoneyChangeUp");
    }
}

void KVFloaterMinesweeper::onCellRightClicked(S32 row, S32 col)
{
    if (mGameOver)
    {
        return;
    }

    Cell& cell = mGrid[row * mCols + col];
    if (cell.revealed)
    {
        return;
    }

    cell.flagged = !cell.flagged;
    mFlagCount += cell.flagged ? 1 : -1;
    playSound("UISndClick");
}

void KVFloaterMinesweeper::floodReveal(S32 row, S32 col)
{
    std::vector<S32> stack;
    stack.push_back(row * mCols + col);

    while (!stack.empty())
    {
        S32 idx = stack.back();
        stack.pop_back();

        Cell& cell = mGrid[idx];
        if (cell.revealed || cell.flagged || cell.isMine)
        {
            continue;
        }
        cell.revealed = true;
        ++mRevealedCount;

        if (cell.adjacent == 0)
        {
            S32 r = idx / mCols;
            S32 c = idx % mCols;
            for (S32 dr = -1; dr <= 1; ++dr)
            {
                for (S32 dc = -1; dc <= 1; ++dc)
                {
                    if (dr == 0 && dc == 0) continue;
                    S32 nr = r + dr, nc = c + dc;
                    if (nr < 0 || nr >= mRows || nc < 0 || nc >= mCols) continue;
                    S32 nidx = nr * mCols + nc;
                    const Cell& ncell = mGrid[nidx];
                    if (!ncell.revealed && !ncell.flagged && !ncell.isMine)
                    {
                        stack.push_back(nidx);
                    }
                }
            }
        }
    }
}

void KVFloaterMinesweeper::revealAllMines()
{
    for (Cell& cell : mGrid)
    {
        if (cell.isMine)
        {
            cell.revealed = true;
        }
    }
}

bool KVFloaterMinesweeper::checkWinCondition() const
{
    return mRevealedCount == mRows * mCols - mMineCount;
}

void KVFloaterMinesweeper::maybeSaveBestTime()
{
    std::string key = bestTimeKey();
    std::map<std::string, F32>::iterator it = mBestTimes.find(key);
    if (it == mBestTimes.end() || mElapsedSeconds < it->second)
    {
        mBestTimes[key] = mElapsedSeconds;
        saveBestTimes();
    }
}

// the best time for the size and difficulty that are picked now
std::string KVFloaterMinesweeper::bestLabel() const
{
    std::map<std::string, F32>::const_iterator it = mBestTimes.find(bestTimeKey());
    if (it != mBestTimes.end())
    {
        return kvtrf("BEST [SECONDS]s", { { "[SECONDS]", llformat("%d", (S32)it->second) } });
    }
    return kvtr("BEST --");
}

void KVFloaterMinesweeper::setStatus(const std::string& text)
{
    mStatus = text;
}

void KVFloaterMinesweeper::playSound(const char* settingsName)
{
    if (!gAudiop)
    {
        return;
    }
    LLUUID sound_id(gSavedSettings.getString(settingsName));
    if (sound_id.notNull())
    {
        gAudiop->triggerSound(sound_id, gAgent.getID(), SOUND_GAIN, LLAudioEngine::AUDIO_TYPE_UI);
    }
}

std::string KVFloaterMinesweeper::bestTimeKey() const
{
    std::string key = sizeLabel(mSize) + "_" + difficultyLabel(mDifficulty);
    LLStringUtil::toLower(key);
    return key;
}

void KVFloaterMinesweeper::loadBestTimes()
{
    mBestTimes.clear();

    std::string path = minesweeperBestPath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (!root.isMap())
    {
        return;
    }
    for (LLSD::map_const_iterator it = root.beginMap(); it != root.endMap(); ++it)
    {
        mBestTimes[it->first] = (F32)it->second.asReal();
    }
}

void KVFloaterMinesweeper::saveBestTimes()
{
    LLSD root;
    for (std::map<std::string, F32>::const_iterator it = mBestTimes.begin(); it != mBestTimes.end(); ++it)
    {
        root[it->first] = it->second;
    }

    std::string path = minesweeperBestPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "KV Minesweeper: could not save best times to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}
