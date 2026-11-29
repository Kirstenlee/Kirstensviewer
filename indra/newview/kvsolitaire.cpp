/**
 * @file kvsolitaire.cpp
 * @brief KV Solitaire - standalone Klondike floater implementation.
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

#include "kvsolitaire.h"

#include "kvgamedraw.h"
#include "llagent.h"
#include "llaudioengine.h"
#include "lldir.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llrand.h"
#include "llsdserialize.h"
#include "llviewercontrol.h"

namespace
{
    std::string solitaireStatsPath()
    {
        // global to the viewer install, not per-SL-account - same
        // reasoning as KV Blackjack's best-score file and KV Reversi's
        // win/loss/draw record.
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "kv_solitaire_stats.xml");
    }

    const F32 SOUND_GAIN = 1.0f;

    // The window is 550 x 714: the view fills it below the 22 pixel title bar. Everything below is in view
    // coordinates measured from the view's top edge.
    const S32 kCardW = 60;
    const S32 kCardH = 88;
    const S32 kFanStep = 19;
    const S32 kBaizeLeft = 11;
    const S32 kBaizeTop = 62;
    const S32 kBaizeW = 528;
    const S32 kBaizeH = 558;
}

KVFloaterSolitaire::KVFloaterSolitaire(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterSolitaire::~KVFloaterSolitaire()
{
}

bool KVFloaterSolitaire::postBuild()
{
    loadStats();
    newGame();

    return LLFloater::postBuild();
}

void KVFloaterSolitaire::onClose(bool app_quitting)
{
    // Defensive save - saveStats() already runs immediately at every game
    // end (see endGame()), this just catches any future code path that
    // changes the tally some other way. Same belt-and-suspenders discipline
    // as the other two games in this series.
    saveStats();
}

void KVFloaterSolitaire::buildAndShuffleDeck(std::vector<Card>& deck)
{
    deck.clear();
    deck.reserve(52);
    for (S32 suit = 0; suit < 4; ++suit)
    {
        for (S32 rank = 1; rank <= 13; ++rank)
        {
            deck.push_back(Card{ rank, suit, false });
        }
    }
    for (S32 i = (S32)deck.size() - 1; i > 0; --i)
    {
        S32 j = ll_rand(i + 1);
        std::swap(deck[i], deck[j]);
    }
}

void KVFloaterSolitaire::newGame()
{
    std::vector<Card> deck;
    buildAndShuffleDeck(deck);

    for (S32 s = 0; s < 4; ++s)
    {
        mFoundation[s].clear();
    }
    for (S32 col = 0; col < NUM_COLS; ++col)
    {
        mTableau[col].clear();
    }
    mWaste.clear();
    mStock.clear();

    S32 idx = 0;
    for (S32 col = 0; col < NUM_COLS; ++col)
    {
        for (S32 row = 0; row <= col; ++row)
        {
            Card c = deck[idx++];
            c.faceUp = (row == col); // only the last-dealt card in each column starts face-up
            mTableau[col].push_back(c);
        }
    }
    while (idx < (S32)deck.size())
    {
        Card c = deck[idx++];
        c.faceUp = false;
        mStock.push_back(c);
    }

    mSelectedType = SourceType::None;
    mSelectedCol = -1;
    mGameOver = false;
    mProgressMadeThisPass = true; // fresh deal - don't flag "no progress" on the very first recycle
    mMoves = 0;
    mFinalSeconds = 0;
    mGameTimer.reset();
    ++mGamesPlayed;

    renderAll();
    setStatus(kvtr("New deal. Click a card to select it, or click Stock to draw."));
}

void KVFloaterSolitaire::onNewGameClicked()
{
    newGame();
}

void KVFloaterSolitaire::onStockClicked()
{
    if (mGameOver)
    {
        return;
    }
    clearSelection();

    if (!mStock.empty())
    {
        S32 n = llmin((S32)3, (S32)mStock.size());
        for (S32 i = 0; i < n; ++i)
        {
            Card c = mStock.back();
            mStock.pop_back();
            c.faceUp = true;
            mWaste.push_back(c);
        }
        ++mMoves;
        playSound("UISndClick");
        renderAll();
        return;
    }

    if (!mWaste.empty())
    {
        if (!mProgressMadeThisPass)
        {
            // A full pass through stock+waste with zero tableau/foundation
            // progress - recycling again would just repeat the same cycle
            // forever. This is "no valid move left" even though technically
            // more draws are always possible.
            endGame(false);
            return;
        }
        // Recycle: waste goes back into stock in the order it will be
        // redealt in (nothing is reshuffled).
        mStock.assign(mWaste.rbegin(), mWaste.rend());
        for (Card& c : mStock)
        {
            c.faceUp = false;
        }
        mWaste.clear();
        mProgressMadeThisPass = false;
        ++mMoves;
        playSound("UISndClick");
        renderAll();
        return;
    }

    // Both empty - nothing to draw or recycle. Shouldn't normally be
    // reachable (checkForStuck() would already have ended the game), but
    // check again defensively rather than leaving a dead click.
    checkForStuck();
}

bool KVFloaterSolitaire::isDoubleClick(S32 kind, S32 col, S32 row)
{
    bool is_double = (kind == mLastClickKind && col == mLastClickCol && row == mLastClickRow
                       && mClickTimer.getElapsedTimeF32() < (F32)GetDoubleClickTime() / 1000.f);
    mLastClickKind = kind;
    mLastClickCol = col;
    mLastClickRow = row;
    mClickTimer.reset();
    return is_double;
}

void KVFloaterSolitaire::autoSendToFoundation(const Card& c, SourceType src, S32 srcCol)
{
    for (S32 s = 0; s < 4; ++s)
    {
        if (canPlaceOnFoundation(c, s))
        {
            if (src == SourceType::Waste)
            {
                mWaste.pop_back();
            }
            else
            {
                mTableau[srcCol].pop_back();
                exposeNewTableauTop(srcCol);
            }
            mFoundation[s].push_back(c);
            clearSelection();
            onSuccessfulMove();
            return;
        }
    }
    // No legal foundation for this card right now - fall back to a normal
    // selection so the double-click isn't just a dead click.
    if (src == SourceType::Waste)
    {
        selectWasteTop();
    }
    else
    {
        selectTableauStack(srcCol, (S32)mTableau[srcCol].size() - 1);
    }
}

void KVFloaterSolitaire::onWasteClicked()
{
    if (mGameOver)
    {
        return;
    }
    if (isDoubleClick(0, -1, -1) && !mWaste.empty())
    {
        autoSendToFoundation(mWaste.back(), SourceType::Waste, -1);
        return;
    }
    if (mSelectedType == SourceType::Waste)
    {
        clearSelection();
        renderAll();
        return;
    }
    selectWasteTop();
}

void KVFloaterSolitaire::onTableauClicked(S32 col, S32 row)
{
    if (mGameOver)
    {
        return;
    }

    S32 count = (S32)mTableau[col].size();
    if (isDoubleClick(1, col, row) && row == count - 1 && count > 0 && mTableau[col].back().faceUp)
    {
        // Double-click only ever makes sense on the column's actual top
        // card - a multi-card stack can never go to a foundation anyway.
        autoSendToFoundation(mTableau[col].back(), SourceType::Tableau, col);
        return;
    }

    if (mSelectedType == SourceType::Tableau && mSelectedCol == col)
    {
        clearSelection();
        renderAll();
        return;
    }
    if (mSelectedType != SourceType::None)
    {
        tryMoveSelectedToTableau(col, row);
        return;
    }
    selectTableauStack(col, row);
}

void KVFloaterSolitaire::onFoundationClicked(S32 suit)
{
    if (mGameOver || mSelectedType == SourceType::None)
    {
        return; // foundations are never a move SOURCE in this ruleset
    }
    tryMoveSelectedToFoundation(suit);
}

void KVFloaterSolitaire::selectWasteTop()
{
    if (mWaste.empty())
    {
        return;
    }
    mSelectedType = SourceType::Waste;
    mSelectedCol = -1;
    mSelectedRow = -1;
    renderAll();
}

void KVFloaterSolitaire::selectTableauStack(S32 col, S32 row)
{
    if (row < 0 || row >= (S32)mTableau[col].size() || !mTableau[col][row].faceUp)
    {
        return;
    }
    mSelectedType = SourceType::Tableau;
    mSelectedCol = col;
    mSelectedRow = row;
    renderAll();
}

void KVFloaterSolitaire::clearSelection()
{
    mSelectedType = SourceType::None;
    mSelectedCol = -1;
    mSelectedRow = -1;
}

void KVFloaterSolitaire::tryMoveSelectedToTableau(S32 destCol, S32 clickedRow)
{
    if (mSelectedType == SourceType::Waste)
    {
        if (mWaste.empty() || !canPlaceOnTableau(mWaste.back(), destCol))
        {
            playSound("UISndInvalidOp");
            clearSelection();
            renderAll();
            return;
        }
        Card c = mWaste.back();
        mWaste.pop_back();
        mTableau[destCol].push_back(c);
        clearSelection();
        onSuccessfulMove();
        return;
    }

    if (mSelectedType == SourceType::Tableau)
    {
        S32 srcCol = mSelectedCol;
        S32 srcRow = mSelectedRow;
        if (srcCol != destCol && srcRow >= 0 && srcRow < (S32)mTableau[srcCol].size()
            && canPlaceOnTableau(mTableau[srcCol][srcRow], destCol))
        {
            moveTableauRun(srcCol, srcRow, destCol);
            return;
        }

        // S24: forward direction wasn't legal - the player may have simply
        // clicked the two cards in the opposite order (the intended
        // DESTINATION card first, the stack they actually want to move
        // second). Try it the other way before giving up: can the
        // just-clicked card's own run legally land on the originally
        // selected column instead? This is what makes splitting a
        // 2+ card run and relocating the top piece feel order-independent
        // rather than requiring "select the mover first" every time.
        if (destCol != srcCol && clickedRow >= 0 && clickedRow < (S32)mTableau[destCol].size()
            && mTableau[destCol][clickedRow].faceUp
            && canPlaceOnTableau(mTableau[destCol][clickedRow], srcCol))
        {
            moveTableauRun(destCol, clickedRow, srcCol);
            return;
        }

        playSound("UISndInvalidOp");
        clearSelection();
        renderAll();
    }
}

void KVFloaterSolitaire::moveTableauRun(S32 srcCol, S32 srcRow, S32 destCol)
{
    std::vector<Card> moving(mTableau[srcCol].begin() + srcRow, mTableau[srcCol].end());
    mTableau[srcCol].resize(srcRow);
    exposeNewTableauTop(srcCol);
    for (const Card& c : moving)
    {
        mTableau[destCol].push_back(c);
    }
    clearSelection();
    onSuccessfulMove();
}

void KVFloaterSolitaire::tryMoveSelectedToFoundation(S32 destSuit)
{
    Card c;
    bool haveSource = false;
    S32 srcCol = -1;

    if (mSelectedType == SourceType::Waste && !mWaste.empty())
    {
        c = mWaste.back();
        haveSource = true;
    }
    else if (mSelectedType == SourceType::Tableau && mSelectedCol >= 0)
    {
        // A foundation only ever takes a single card - only allow this
        // when the held "stack" is actually just the column's lone top
        // card (srcRow pointing at the last element), never a multi-card
        // run.
        S32 count = (S32)mTableau[mSelectedCol].size();
        if (mSelectedRow == count - 1 && count > 0)
        {
            c = mTableau[mSelectedCol].back();
            srcCol = mSelectedCol;
            haveSource = true;
        }
    }

    if (!haveSource || !canPlaceOnFoundation(c, destSuit))
    {
        playSound("UISndInvalidOp");
        clearSelection();
        renderAll();
        return;
    }

    if (mSelectedType == SourceType::Waste)
    {
        mWaste.pop_back();
    }
    else
    {
        mTableau[srcCol].pop_back();
        exposeNewTableauTop(srcCol);
    }
    mFoundation[destSuit].push_back(c);
    clearSelection();
    onSuccessfulMove();
}

bool KVFloaterSolitaire::canPlaceOnTableau(const Card& c, S32 col) const
{
    if (mTableau[col].empty())
    {
        return c.rank == 13; // only a King may start an empty column
    }
    const Card& top = mTableau[col].back();
    if (!top.faceUp)
    {
        return false;
    }
    return (c.isRed() != top.isRed()) && (c.rank == top.rank - 1);
}

bool KVFloaterSolitaire::canPlaceOnFoundation(const Card& c, S32 suit) const
{
    if (c.suit != suit)
    {
        return false;
    }
    if (mFoundation[suit].empty())
    {
        return c.rank == 1; // Ace starts a foundation
    }
    return mFoundation[suit].back().rank == c.rank - 1;
}

void KVFloaterSolitaire::exposeNewTableauTop(S32 col)
{
    if (!mTableau[col].empty() && !mTableau[col].back().faceUp)
    {
        mTableau[col].back().faceUp = true;
        playSound("UISndClick");
    }
}

void KVFloaterSolitaire::onSuccessfulMove()
{
    mProgressMadeThisPass = true;
    ++mMoves;
    playSound("UISndClick");

    if (foundationCardCount() == 52)
    {
        endGame(true); // renders internally
        return;
    }
    checkForStuck(); // may end the game (and render) itself
    if (!mGameOver)
    {
        renderAll();
    }
}

void KVFloaterSolitaire::checkForStuck()
{
    if (mGameOver)
    {
        return;
    }
    if (mStock.empty() && mWaste.empty() && !hasAnyLegalMove())
    {
        endGame(false);
    }
}

bool KVFloaterSolitaire::hasAnyLegalMove() const
{
    if (!mWaste.empty())
    {
        const Card& c = mWaste.back();
        for (S32 s = 0; s < 4; ++s)
        {
            if (canPlaceOnFoundation(c, s)) return true;
        }
        for (S32 col = 0; col < NUM_COLS; ++col)
        {
            if (canPlaceOnTableau(c, col)) return true;
        }
    }

    for (S32 col = 0; col < NUM_COLS; ++col)
    {
        if (mTableau[col].empty() || !mTableau[col].back().faceUp)
        {
            continue;
        }
        const Card& c = mTableau[col].back();
        for (S32 s = 0; s < 4; ++s)
        {
            if (canPlaceOnFoundation(c, s)) return true;
        }
        for (S32 col2 = 0; col2 < NUM_COLS; ++col2)
        {
            if (col2 == col) continue;
            if (canPlaceOnTableau(c, col2)) return true;
        }
    }
    return false;
}

S32 KVFloaterSolitaire::foundationCardCount() const
{
    S32 total = 0;
    for (S32 s = 0; s < 4; ++s)
    {
        total += (S32)mFoundation[s].size();
    }
    return total;
}

void KVFloaterSolitaire::endGame(bool won)
{
    mFinalSeconds = elapsedSeconds();
    mGameOver = true;
    S32 score = currentScore();
    S32 count = foundationCardCount();

    if (won)
    {
        ++mGamesWon;
        playSound("UISndMoneyChangeUp");
        setStatus(kvtrf("You win! All 52 cards home. Score: [SCORE]  (New Game to play again.)", { { "[SCORE]", llformat("%d", score) } }));
    }
    else
    {
        playSound("UISndInvalidOp");
        setStatus(kvtrf("No moves left. [COUNT]/52 cards home ([PERCENT]). Score: [SCORE]  (New Game to play again.)",
            { { "[COUNT]", llformat("%d", count) }, { "[PERCENT]", llformat("%d%%", count * 100 / 52) }, { "[SCORE]", llformat("%d", score) } }));
    }

    if (score > mBestScore)
    {
        mBestScore = score;
    }
    saveStats();

    clearSelection();
    renderAll(); // updateStatus()'s !mGameOver guard protects the message just set above
}

void KVFloaterSolitaire::renderAll()
{
    updateStatus();
}

void KVFloaterSolitaire::updateStatus()
{
    if (!mGameOver)
    {
        setStatus(mSelectedType != SourceType::None
            ? kvtr("Card selected - click a column or foundation to move it (or click it again to deselect).")
            : kvtr("Click a card to select it, or Stock to draw 3 (recycles when empty)."));
    }
}

void KVFloaterSolitaire::setStatus(const std::string& text)
{
    mStatus = text;
}

S32 KVFloaterSolitaire::elapsedSeconds() const
{
    return mGameOver ? mFinalSeconds : (S32)mGameTimer.getElapsedTimeF32();
}

void KVFloaterSolitaire::playSound(const char* settingsName)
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

void KVFloaterSolitaire::loadStats()
{
    mBestScore = 0;
    mGamesPlayed = 0;
    mGamesWon = 0;

    std::string path = solitaireStatsPath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (root.isMap())
    {
        mBestScore = root["best_score"].asInteger();
        mGamesPlayed = root["games_played"].asInteger();
        mGamesWon = root["games_won"].asInteger();
    }
}

void KVFloaterSolitaire::saveStats()
{
    LLSD root;
    root["best_score"] = mBestScore;
    root["games_played"] = mGamesPlayed;
    root["games_won"] = mGamesWon;

    std::string path = solitaireStatsPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "KV Solitaire: could not save stats to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// |                                                                          |
// | The whole window below the title bar: the readouts, the terminal line,   |
// | the baize with the stock, the waste, the four foundations and seven      |
// | columns, and the statistics. Every click goes to the floater's own       |
// | handlers, so the rules are the ones the game always had.                 |
// +--------------------------------------------------------------------------+

class KVSolitaireView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVSolitaireView(const Params& p) : LLView(p) {}

private:
    enum HitKind { H_STOCK, H_WASTE, H_FOUNDATION, H_TABLEAU, H_NEW, H_DISP };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
    };

    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool hovered(S32 kind, S32 a, S32 b) const { return mHoverKind == kind && mHoverA == a && mHoverB == b; }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    void drawHud(KVFloaterSolitaire* g);
    void drawTable(KVFloaterSolitaire* g);
    void drawBottom(KVFloaterSolitaire* g);

    kvui::TextList mText;
    LLColor4 mA, mB;
    S32 mW = 0;
    S32 mH = 0;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;
    S32 mHoverKind = -1;
    S32 mHoverA = 0;
    S32 mHoverB = 0;
};

static LLDefaultChildRegistry::Register<KVSolitaireView> r("kv_solitaire_view");

void KVSolitaireView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    mHits.push_back(h);
}

// a rectangle from the view's top edge down
static LLRect fromTop(S32 viewHeight, S32 x, S32 top, S32 w, S32 h)
{
    return LLRect(x, viewHeight - top, x + w, viewHeight - top - h);
}

void KVSolitaireView::drawHud(KVFloaterSolitaire* g)
{
    const S32 right = kBaizeLeft + kBaizeW;
    const S32 led_w = 112;
    const S32 led_h = 36;
    const S32 led_top = 4;
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft, led_top, led_w, led_h), kvui::fitText(sm, kvtr("SCORE"), led_w - 14), llformat("%04d", g->currentScore()), mA);
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft + led_w + 6, led_top, led_w, led_h), kvui::fitText(sm, kvtr("MOVES"), led_w - 14), llformat("%03d", g->mMoves), mA);
    const S32 secs = g->elapsedSeconds();
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft + 2 * (led_w + 6), led_top, led_w, led_h), kvui::fitText(sm, kvtr("TIME"), led_w - 14), llformat("%d:%02d", secs / 60, secs % 60), mA, g->mGameOver);

    // New game on top and the DISP chip directly under it, aligned right
    const LLRect new_r = fromTop(mH, right - 112, led_top, 112, 17);
    kvgame::drawCutButton(mText, new_r, kvtr("New game"), mA, true, over(new_r), over(new_r) && mPressed);
    addHit(new_r, H_NEW);
    const LLRect chip_r = fromTop(mH, right - 112, led_top + 19, 112, 17);
    kvgame::drawCutButton(mText, chip_r, kvgame::dispLabel(), mA, true, over(chip_r), over(chip_r) && mPressed);
    addHit(chip_r, H_DISP);

    // the terminal line, under the readouts
    kvgame::drawTerminal(mText, fromTop(mH, kBaizeLeft, 44, kBaizeW, 17), g->mStatus, mA);
}

void KVSolitaireView::drawTable(KVFloaterSolitaire* g)
{
    const LLRect bz = fromTop(mH, kBaizeLeft, kBaizeTop, kBaizeW, kBaizeH);
    kvgame::drawBaize(bz, mA);
    kvgame::drawBrackets(bz, mA);

    auto card_rect = [&](S32 x, S32 y) { return LLRect(bz.mLeft + x, bz.mTop - y, bz.mLeft + x + kCardW, bz.mTop - y - kCardH); };
    // the skin's own card pictures: opaque, so drawing them in order is all the layering they need
    auto face = [&](const LLRect& r, const KVFloaterSolitaire::Card& c, bool selected, bool hover)
    {
        kvgame::drawCardImage(r, c.rank, c.suit, selected, hover);
    };
    auto back = [&](const LLRect& r, bool hover)
    {
        kvgame::drawCardBackImage(r);
        if (hover) { gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE); dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.8f), false); }
    };

    // the stock
    {
        const LLRect r = card_rect(8, 8);
        const bool hover = hovered(H_STOCK, 0, 0);
        if (g->mStock.empty()) { kvgame::drawCardSlotImage(r, hover); }
        else { back(r, hover); }
        addHit(r, H_STOCK);
    }

    // the waste: the last three cards fanned, the top one playable
    {
        const LLRect slot = card_rect(85, 8);
        kvgame::drawCardSlotImage(slot, false);
        addHit(slot, H_WASTE);
        const S32 n = (S32)g->mWaste.size();
        const S32 shown = std::min(n, 3);
        for (S32 i = 0; i < shown; ++i)
        {
            const bool top = i == shown - 1;
            const LLRect r = card_rect(85 + 12 * i, 8);
            face(r, g->mWaste[n - shown + i], top && g->mSelectedType == KVFloaterSolitaire::SourceType::Waste, top && hovered(H_WASTE, 0, 0));
            if (top) { addHit(r, H_WASTE); }
        }
    }

    // the foundations, one for each suit
    for (S32 s = 0; s < 4; ++s)
    {
        const LLRect r = card_rect(193 + 65 * s, 8);
        const bool hover = hovered(H_FOUNDATION, s, 0);
        if (g->mFoundation[s].empty())
        {
            kvgame::drawCardSlotImage(r, hover);
            kvgame::drawSuit(s, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f, (F32)kCardW * 0.2f, kvui::withAlpha(mA, 0.25f));
        }
        else { face(r, g->mFoundation[s].back(), false, hover); }
        addHit(r, H_FOUNDATION, s);
    }

    // the seven columns, each fanned down by 19 pixels a card
    for (S32 col = 0; col < KVFloaterSolitaire::NUM_COLS; ++col)
    {
        const std::vector<KVFloaterSolitaire::Card>& column = g->mTableau[col];
        const S32 x = 8 + 72 * col;
        if (column.empty())
        {
            // an empty column stays a target: a King can start it
            const LLRect r = card_rect(x, 120);
            kvgame::drawCardSlotImage(r, hovered(H_TABLEAU, col, 0));
            addHit(r, H_TABLEAU, col, 0);
            continue;
        }
        for (S32 row = 0; row < (S32)column.size(); ++row)
        {
            const LLRect r = card_rect(x, 120 + kFanStep * row);
            const KVFloaterSolitaire::Card& c = column[row];
            const bool selected = g->mSelectedType == KVFloaterSolitaire::SourceType::Tableau && g->mSelectedCol == col && row >= g->mSelectedRow;
            const bool hover = hovered(H_TABLEAU, col, row);
            if (c.faceUp) { face(r, c, selected, hover); }
            else { back(r, hover); }
            addHit(r, H_TABLEAU, col, row);
        }
    }
}

// the statistics and the controls hint under the baize
void KVSolitaireView::drawBottom(KVFloaterSolitaire* g)
{
    const S32 top = kBaizeTop + kBaizeH + 8;
    const S32 led_w = 112;
    const S32 led_h = 34;
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft, top, led_w, led_h), kvui::fitText(sm, kvtr("BEST"), led_w - 14), llformat("%04d", g->mBestScore), mA);
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft + led_w + 6, top, led_w, led_h), kvui::fitText(sm, kvtr("PLAYED"), led_w - 14), llformat("%03d", g->mGamesPlayed), mA);
    kvgame::drawLed(mText, fromTop(mH, kBaizeLeft + 2 * (led_w + 6), top, led_w, led_h), kvui::fitText(sm, kvtr("WON"), led_w - 14), llformat("%03d", g->mGamesWon), mA);

    LLFontDX* mono = LLFontDX::getFontMonospace();
    const S32 y = mH - (top + led_h + 18);
    kvui::addText(mText, kvui::fitText(mono, kvtr("CLICK A CARD, THEN A COLUMN  |  DOUBLE-CLICK SENDS IT UP  |  STOCK DRAWS 3"), kBaizeW), mono, kBaizeLeft + 2, y, kvui::withAlpha(mA, 0.7f), LLFontDX::LEFT, LLFontDX::VCENTER);
}

void KVSolitaireView::draw()
{
    kvgame::accents(mA, mB);
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();

    // what the pointer is over, from the cards drawn the last time (the later a card was drawn, the higher it is)
    mHoverKind = -1;
    if (mInside)
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (it->rect.pointInRect(mMouseX, mMouseY))
            {
                mHoverKind = it->kind;
                mHoverA = it->a;
                mHoverB = it->b;
                break;
            }
        }
    }
    mHits.clear();

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    kvui::softBackdrop(rect, kvgame::kInk, mA, mB);
    LLLocalClipRect clip(rect);

    KVFloaterSolitaire* g = getParentByType<KVFloaterSolitaire>();
    if (g)
    {
        drawHud(g);
        kvui::flushText(mText);
        drawTable(g);
        drawBottom(g);
        kvui::flushText(mText);
    }
    LLView::draw();
}

bool KVSolitaireView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mMouseX = x;
    mMouseY = y;
    KVFloaterSolitaire* g = getParentByType<KVFloaterSolitaire>();
    if (!g) { return true; }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        switch (h.kind)
        {
        case H_STOCK: g->onStockClicked(); break;
        case H_WASTE: g->onWasteClicked(); break;
        case H_FOUNDATION: g->onFoundationClicked(h.a); break;
        case H_TABLEAU: g->onTableauClicked(h.a, h.b); break;
        case H_NEW: g->onNewGameClicked(); break;
        case H_DISP: kvgame::cycleTheme(); break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

// the second press of a double click arrives as a double click in the main window: it is one more press
bool KVSolitaireView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    return handleMouseDown(x, y, mask);
}

bool KVSolitaireView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVSolitaireView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVSolitaireView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}
