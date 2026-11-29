/**
 * @file kvblackjack.cpp
 * @brief KV Blackjack - standalone card-table floater implementation.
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

#include "kvblackjack.h"

#include "DXRender2DUtils.h"
#include "kvgamedraw.h"
#include "llagent.h"
#include "llaudioengine.h"
#include "lldir.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llrand.h"
#include "llsdserialize.h"
#include "lltimer.h"
#include "llviewercontrol.h"

namespace
{
    // S24: global to the viewer install, not per-SL-account - same reasoning
    // LLFloaterMusicPlayer's playlist/EQ persistence already uses in this
    // codebase: a high score from messing around at the console isn't tied
    // to which avatar happened to be logged in when it was set.
    std::string blackjackBestScorePath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "kv_blackjack_best.xml");
    }

    const F32 SOUND_GAIN = 1.0f;
}

KVFloaterBlackjack::KVFloaterBlackjack(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterBlackjack::~KVFloaterBlackjack()
{
}

bool KVFloaterBlackjack::postBuild()
{
    loadBestScore();
    setStatus(kvtr("Press Deal to start a hand."));
    return LLFloater::postBuild();
}

void KVFloaterBlackjack::onClose(bool app_quitting)
{
    // S24: defensive save on close - noteBankrollForBestScore() already
    // saves immediately on every new high, but this catches the case where
    // mBestScore was bumped some other way in the future and nothing else
    // flushed it yet. Matches LLFloaterMusicPlayer's belt-and-suspenders
    // save-on-close for its own persisted state.
    saveBestScore();
}

void KVFloaterBlackjack::buildAndShuffleDeck()
{
    mDeck.clear();
    mDeck.reserve(52);
    for (S32 suit = 0; suit < 4; ++suit)
    {
        for (S32 rank = 1; rank <= 13; ++rank)
        {
            mDeck.push_back(Card{ rank, suit });
        }
    }

    // Fisher-Yates, viewer RNG (llcommon/llrand.h) - same source the rest of
    // the engine uses for anything that needs non-cryptographic randomness.
    for (S32 i = (S32)mDeck.size() - 1; i > 0; --i)
    {
        S32 j = ll_rand(i + 1);
        std::swap(mDeck[i], mDeck[j]);
    }
}

KVFloaterBlackjack::Card KVFloaterBlackjack::drawCard()
{
    // S24: a fresh 52-card deck is built per hand (see buildAndShuffleDeck(),
    // called from dealInitial()), so running out mid-hand is not reachable -
    // a hand cannot legally hold more than 21 cards before busting, let alone
    // 52. No empty-deck guard needed.
    Card c = mDeck.back();
    mDeck.pop_back();
    return c;
}

S32 KVFloaterBlackjack::handValue(const std::vector<Card>& hand) const
{
    S32 total = 0;
    S32 aces = 0;
    for (const Card& c : hand)
    {
        S32 v = llmin(c.rank, 10); // J/Q/K already 11-13, clamp to 10; ace stays 1 here
        total += v;
        if (c.rank == 1)
        {
            ++aces;
        }
    }
    // Promote one ace from 1 to 11 (adds 10) as long as it doesn't bust.
    if (aces > 0 && total + 10 <= 21)
    {
        total += 10;
    }
    return total;
}

bool KVFloaterBlackjack::isBlackjack(const std::vector<Card>& hand) const
{
    return hand.size() == 2 && handValue(hand) == 21;
}

bool KVFloaterBlackjack::isBust(const std::vector<Card>& hand) const
{
    return handValue(hand) > 21;
}

void KVFloaterBlackjack::onBetUp()
{
    if (mStage != Stage::Betting)
    {
        return;
    }
    mBet = llclamp(mBet + 5, 5, mBankroll);
}

void KVFloaterBlackjack::onBetDown()
{
    if (mStage != Stage::Betting)
    {
        return;
    }
    mBet = llclamp(mBet - 5, 5, mBankroll);
}

void KVFloaterBlackjack::onDealClicked()
{
    if (mStage != Stage::Betting)
    {
        return;
    }
    checkBroke();
    mBet = llclamp(mBet, 1, mBankroll);
    dealInitial();
}

void KVFloaterBlackjack::dealInitial()
{
    buildAndShuffleDeck();
    mPlayerHand.clear();
    mDealerHand.clear();
    mDoubled = false;
    mHandBet = mBet;
    mBankroll -= mHandBet;

    mPlayerHand.push_back(drawCard());
    mDealerHand.push_back(drawCard());
    mPlayerHand.push_back(drawCard());
    mDealerHand.push_back(drawCard()); // dealer's hole card - hidden until settle

    mStage = Stage::PlayerTurn;
    playSound("UISndClick");

    bool player_bj = isBlackjack(mPlayerHand);
    bool dealer_bj = isBlackjack(mDealerHand);

    if (player_bj || dealer_bj)
    {
        // Naturals resolve immediately, no hit/stand offered.
        mStage = Stage::DealerTurn;
        if (player_bj && dealer_bj)
        {
            settleHand(kvtr("Push - both blackjack."), mHandBet, nullptr);
        }
        else if (player_bj)
        {
            S32 payout = mHandBet + (mHandBet * 3) / 2; // stake back + 3:2
            settleHand(kvtrf("Blackjack! You win [AMOUNT].", { { "[AMOUNT]", llformat("%d", (mHandBet * 3) / 2) } }), payout, "UISndMoneyChangeUp");
        }
        else
        {
            settleHand(kvtr("Dealer has blackjack. You lose."), 0, "UISndInvalidOp");
        }
        return;
    }

    setStatus(kvtr("Your move: hit, stand, or double."));
}

void KVFloaterBlackjack::onHitClicked()
{
    if (mStage != Stage::PlayerTurn)
    {
        return;
    }
    mPlayerHand.push_back(drawCard());
    playSound("UISndClick");

    if (isBust(mPlayerHand))
    {
        mStage = Stage::DealerTurn;
        settleHand(kvtr("Bust! You lose."), 0, "UISndInvalidOp");
        return;
    }

    setStatus(kvtr("Your move: hit, stand, or double."));
}

void KVFloaterBlackjack::onStandClicked()
{
    if (mStage != Stage::PlayerTurn)
    {
        return;
    }
    mStage = Stage::DealerTurn;
    resolveDealerAndSettle();
}

void KVFloaterBlackjack::onDoubleClicked()
{
    // Only ever enabled (see the table's button states) on exactly two cards
    // with enough bankroll to cover the extra stake.
    if (mStage != Stage::PlayerTurn || mPlayerHand.size() != 2 || mBankroll < mHandBet)
    {
        return;
    }
    mBankroll -= mHandBet;
    mHandBet *= 2;
    mDoubled = true;

    mPlayerHand.push_back(drawCard());
    playSound("UISndClick");

    if (isBust(mPlayerHand))
    {
        mStage = Stage::DealerTurn;
        settleHand(kvtr("Bust on double! You lose."), 0, "UISndInvalidOp");
        return;
    }

    mStage = Stage::DealerTurn;
    resolveDealerAndSettle();
}

void KVFloaterBlackjack::onCashOutClicked()
{
    // Only between hands (same window as Deal/bet) - cashing out mid-hand
    // would mean walking away from a bet already on the table, which this
    // floater never lets you do any other way either.
    if (mStage != Stage::Betting)
    {
        return;
    }
    noteBankrollForBestScore();
    setStatus(kvtrf("Cashed out at [AMOUNT]. New stake: 500.", { { "[AMOUNT]", llformat("%d", mBankroll) } }));
    mBankroll = 500;
    mBet = llmin(mBet, mBankroll);
    playSound("UISndMoneyChangeUp");
}

void KVFloaterBlackjack::resolveDealerAndSettle()
{
    // S24: no reveal-delay timer here: the dealer's hand resolves in one
    // call and the player sees the final table immediately. Nothing about the
    // result depends on wall-clock time, so there is nothing to desync by not
    // animating it.
    while (handValue(mDealerHand) < 17)
    {
        mDealerHand.push_back(drawCard());
    }

    S32 player_total = handValue(mPlayerHand);
    S32 dealer_total = handValue(mDealerHand);

    if (dealer_total > 21)
    {
        settleHand(kvtrf("Dealer busts with [TOTAL]. You win [AMOUNT].", { { "[TOTAL]", llformat("%d", dealer_total) }, { "[AMOUNT]", llformat("%d", mHandBet) } }),
                   mHandBet * 2, "UISndMoneyChangeUp");
    }
    else if (dealer_total > player_total)
    {
        settleHand(kvtrf("Dealer wins, [DEALER] to [YOU].", { { "[DEALER]", llformat("%d", dealer_total) }, { "[YOU]", llformat("%d", player_total) } }), 0, "UISndMoneyChangeDown");
    }
    else if (player_total > dealer_total)
    {
        settleHand(kvtrf("You win, [YOU] to [DEALER].", { { "[YOU]", llformat("%d", player_total) }, { "[DEALER]", llformat("%d", dealer_total) } }),
                   mHandBet * 2, "UISndMoneyChangeUp");
    }
    else
    {
        settleHand(kvtrf("Push at [TOTAL].", { { "[TOTAL]", llformat("%d", player_total) } }), mHandBet, nullptr);
    }
}

void KVFloaterBlackjack::settleHand(const std::string& resultText, S32 bankrollDelta, const char* sound)
{
    // Back to Betting, not a dead-end "Settled" state - Deal/bet need to be
    // live again so the next hand can start. The result text (set below)
    // stays on screen until the next Deal overwrites it.
    mStage = Stage::Betting;
    mBankroll += bankrollDelta;
    noteBankrollForBestScore();
    if (sound)
    {
        playSound(sound);
    }
    setStatus(kvtrf("[RESULT]  (Deal for another hand.)", { { "[RESULT]", resultText } }));
    checkBroke();
}

void KVFloaterBlackjack::checkBroke()
{
    if (mBankroll <= 0)
    {
        mBankroll = 500;
        setStatus(kvtr("Broke! Bankroll reset to 500."));
    }
}

void KVFloaterBlackjack::noteBankrollForBestScore()
{
    if (mBankroll > mBestScore)
    {
        mBestScore = mBankroll;
        // Saved immediately, not just on close - this is what makes the
        // best score survive the floater being closed (which single-
        // instance floaters in this engine can destroy, not just hide),
        // and it also means an unclean viewer exit never loses a new high.
        saveBestScore();
    }
}

void KVFloaterBlackjack::loadBestScore()
{
    mBestScore = 500;

    std::string path = blackjackBestScorePath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (root.isMap() && root.has("best_score"))
    {
        mBestScore = llmax(500, root["best_score"].asInteger());
    }
}

void KVFloaterBlackjack::saveBestScore()
{
    LLSD root;
    root["best_score"] = mBestScore;

    std::string path = blackjackBestScorePath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "KV Blackjack: could not save best score to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

void KVFloaterBlackjack::playSound(const char* settingsName)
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

// +--------------------------------------------------------------------------+
// | THE TABLE                                                                |
// |                                                                          |
// | One view draws the whole window: the readouts, the terminal status line, |
// | the baize with both hands and the buttons. The floater above holds the   |
// | game; this only reads it and sends the clicks back.                      |
// +--------------------------------------------------------------------------+

namespace
{
    enum Act { A_DEAL = 1, A_HIT, A_STAND, A_DOUBLE, A_CASH, A_BETUP, A_BETDOWN, A_DISP };

    struct Hit
    {
        LLRect rect;
        S32 act = 0;
    };
}

class KVBlackjackView : public LLView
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
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVBlackjackView(const Params& p) : LLView(p) {}

private:
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    // a button: drawn in its state, and clickable only when enabled
    void button(const LLRect& r, const std::string& label, bool enabled, S32 act);
    // a number that glows, for the hand totals
    void glowNumber(const std::string& value, S32 x, S32 y);
    void drawHand(const std::vector<KVFloaterBlackjack::Card>& hand, const LLRect& baize, S32 top_offset, bool hide_last);

    kvui::TextList mText;
    LLColor4 mA, mB;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;
    F64 mPressAt = -10.0;
};

static LLDefaultChildRegistry::Register<KVBlackjackView> r("kv_blackjack_view");

void KVBlackjackView::button(const LLRect& r, const std::string& label, bool enabled, S32 act)
{
    kvgame::drawCutButton(mText, r, label, mA, enabled, enabled && over(r), enabled && lit(r));
    if (enabled)
    {
        Hit h;
        h.rect = r;
        h.act = act;
        mHits.push_back(h);
    }
}

void KVBlackjackView::glowNumber(const std::string& value, S32 x, S32 y)
{
    LLFontDX* huge = LLFontDX::getFontSansSerifHuge();
    kvui::addText(mText, value, huge, x - 1, y, kvui::withAlpha(mA, 0.25f), LLFontDX::RIGHT, LLFontDX::TOP);
    kvui::addText(mText, value, huge, x + 1, y, kvui::withAlpha(mA, 0.25f), LLFontDX::RIGHT, LLFontDX::TOP);
    kvui::addText(mText, value, huge, x, y, mA, LLFontDX::RIGHT, LLFontDX::TOP);
}

// one hand in a row of 60 x 88 cards, 64 pixels apart; the last card of the dealer's hand shows its back while the hand is played
void KVBlackjackView::drawHand(const std::vector<KVFloaterBlackjack::Card>& hand, const LLRect& baize, S32 top_offset, bool hide_last)
{
    const S32 shown = std::min((S32)hand.size(), (S32)KVFloaterBlackjack::MAX_SLOTS);
    for (S32 i = 0; i < shown; ++i)
    {
        const S32 x = baize.mLeft + 14 + i * 64;
        const LLRect r(x, baize.mTop - top_offset, x + 60, baize.mTop - top_offset - 88);
        // the skin's card pictures, as the old table used
        if (hide_last && i == (S32)hand.size() - 1) { kvgame::drawCardBackImage(r); }
        else { kvgame::drawCardImage(r, hand[i].rank, hand[i].suit, false, false); }
    }
}

void KVBlackjackView::draw()
{
    KVFloaterBlackjack* game = getParentByType<KVFloaterBlackjack>();
    if (!game)
    {
        LLView::draw();
        return;
    }
    kvgame::accents(mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mHits.clear();

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    kvui::softBackdrop(rect, kvgame::kInk, mA, mB);
    LLLocalClipRect clip(rect);

    const bool betting = game->mStage == KVFloaterBlackjack::Stage::Betting;
    const bool playing = game->mStage == KVFloaterBlackjack::Stage::PlayerTurn;

    // the readouts and the cash out button
    const S32 hud_top = H - 8;
    // tall enough for the label and a readable value: two small lines and the padding
    const S32 led_h = std::max(38, 2 * sm->getLineHeight() + 10);
    kvgame::drawLed(mText, LLRect(12, hud_top, 12 + 118, hud_top - led_h), kvui::fitText(sm, kvtr("BANKROLL"), 118 - 14), llformat("%d", game->mBankroll), mA);
    kvgame::drawLed(mText, LLRect(136, hud_top, 136 + 84, hud_top - led_h), kvui::fitText(sm, kvtr("BET"), 84 - 14), llformat("%d", game->mBet), mA);
    kvgame::drawLed(mText, LLRect(226, hud_top, 226 + 96, hud_top - led_h), kvui::fitText(sm, kvtr("BEST"), 96 - 14), llformat("%d", game->mBestScore), mA);
    button(LLRect(W - 12 - 86, hud_top - 7, W - 12, hud_top - 7 - 24), kvtr("Cash out"), betting, A_CASH);

    // the terminal line, with the DISP chip at its right end
    {
        const std::string disp = kvgame::dispLabel();
        const S32 cw = sm->getWidth(disp) + 20;
        const S32 line_top = H - 46;
        const LLRect chip(W - 12 - cw, line_top, W - 12, line_top - 20);
        button(chip, disp, true, A_DISP);
        kvgame::drawTerminal(mText, LLRect(12, line_top, chip.mLeft - 8, line_top - 20), game->mStatus, mA);
    }

    // the baize with the dealer's hand and yours
    const LLRect baize(12, H - 68, 12 + 536, H - 68 - 252);
    kvgame::drawBaize(baize, mA);
    kvgame::drawBrackets(baize, mA);
    kvui::addText(mText, kvtr("DEALER"), sm, baize.mLeft + 14, baize.mTop - 6, kvgame::kMute);
    kvui::addText(mText, kvtr("YOU"), sm, baize.mLeft + 14, baize.mTop - 128, kvgame::kMute);
    const bool hide_hole = playing;
    drawHand(game->mDealerHand, baize, 24, hide_hole);
    drawHand(game->mPlayerHand, baize, 146, false);
    if (!game->mDealerHand.empty()) { glowNumber(hide_hole ? std::string("?") : llformat("%d", game->handValue(game->mDealerHand)), baize.mRight - 16, baize.mTop - 6); }
    if (!game->mPlayerHand.empty()) { glowNumber(llformat("%d", game->handValue(game->mPlayerHand)), baize.mRight - 16, baize.mTop - 128); }

    // the buttons under the table: Deal, Hit, Stand and Double together, and the bet steps at the right
    const S32 row_top = baize.mBottom - 14;
    const S32 bh = 26;
    const bool can_double = playing && game->mPlayerHand.size() == 2 && game->mBankroll >= game->mHandBet;
    {
        const S32 widths[4] = { 70, 60, 60, 64 };
        const S32 total = widths[0] + widths[1] + widths[2] + widths[3] + 3 * 8;
        S32 x = (W - total) / 2;
        button(LLRect(x, row_top, x + widths[0], row_top - bh), kvtr("Deal", "blackjack"), betting && game->mBankroll > 0, A_DEAL);
        x += widths[0] + 8;
        button(LLRect(x, row_top, x + widths[1], row_top - bh), kvtr("Hit", "blackjack"), playing, A_HIT);
        x += widths[1] + 8;
        button(LLRect(x, row_top, x + widths[2], row_top - bh), kvtr("Stand", "blackjack"), playing, A_STAND);
        x += widths[2] + 8;
        button(LLRect(x, row_top, x + widths[3], row_top - bh), kvtr("Double", "blackjack"), can_double, A_DOUBLE);
    }
    {
        kvui::addText(mText, kvtr("BET"), sm, W - 12 - 30 - 6 - 30 - 8, row_top - bh / 2, kvgame::kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        button(LLRect(W - 12 - 30 - 6 - 30, row_top, W - 12 - 30 - 6, row_top - bh), "-", betting, A_BETDOWN);
        button(LLRect(W - 12 - 30, row_top, W - 12, row_top - bh), "+", betting, A_BETUP);
    }

    kvui::flushText(mText);
    LLView::draw();
}

bool KVBlackjackView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    mMouseX = x;
    mMouseY = y;
    KVFloaterBlackjack* game = getParentByType<KVFloaterBlackjack>();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        if (!game) { return true; }
        switch (it->act)
        {
        case A_DEAL: game->onDealClicked(); break;
        case A_HIT: game->onHitClicked(); break;
        case A_STAND: game->onStandClicked(); break;
        case A_DOUBLE: game->onDoubleClicked(); break;
        case A_CASH: game->onCashOutClicked(); break;
        case A_BETUP: game->onBetUp(); break;
        case A_BETDOWN: game->onBetDown(); break;
        case A_DISP: kvgame::cycleTheme(); break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVBlackjackView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVBlackjackView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVBlackjackView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}
