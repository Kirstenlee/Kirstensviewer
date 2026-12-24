/**
 * @file kvreversi.cpp
 * @brief KV Reversi - standalone Othello/Reversi floater implementation.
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

#include "kvreversi.h"

#include "kvgamedraw.h"
#include "llagent.h"
#include "llappviewer.h" // gFrameIntervalSeconds
#include "llaudioengine.h"
#include "lldir.h"
#include "lllocalcliprect.h"
#include "llrand.h"
#include "llsdserialize.h"
#include "lltimer.h"
#include "llviewercontrol.h"

namespace
{
    std::string reversiStatsPath()
    {
        // S24: global to the viewer install, not per-SL-account - same
        // reasoning as KV Blackjack's best-score file.
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "kv_reversi_stats.xml");
    }

    const S32 kDirs[8][2] =
    {
        { -1, -1 }, { -1, 0 }, { -1, 1 },
        {  0, -1},             {  0, 1 },
        {  1, -1 }, {  1, 0 }, {  1, 1 }
    };

    const F32 SOUND_GAIN = 1.0f;
    const F32 kFlipStepSeconds = 0.08f; // cascade speed - cheap but visibly staggered
    const F32 kAiThinkMinSeconds = 0.5f;
    const F32 kAiThinkMaxExtraSeconds = 0.4f; // total think time: 0.5-0.9s
    const F32 kFlipAnimSeconds = 0.30f;       // one disc turning over
    const F32 kPlaceAnimSeconds = 0.18f;      // the disc a move puts down growing in
}

KVFloaterReversi::KVFloaterReversi(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterReversi::~KVFloaterReversi()
{
}

bool KVFloaterReversi::postBuild()
{
    loadStats();
    newGame();

    return LLFloater::postBuild();
}

void KVFloaterReversi::onClose(bool app_quitting)
{
    // Defensive save - saveStats() already runs immediately at every game
    // end (see checkForGameEnd()), this just catches any future code path
    // that changes the tally some other way. Same belt-and-suspenders
    // discipline as KV Blackjack's best score.
    saveStats();
}

void KVFloaterReversi::draw()
{
    for (S32 r = 0; r < N; ++r)
    {
        for (S32 c = 0; c < N; ++c)
        {
            if (mFlipT[r][c] > 0.0f)
            {
                mFlipT[r][c] = llmax(0.0f, mFlipT[r][c] - (F32)gFrameIntervalSeconds.value());
            }
        }
    }

    if (mAnimPhase == AnimPhase::Flipping)
    {
        mFlipStepRemaining -= gFrameIntervalSeconds;
        if (mFlipStepRemaining <= 0.0f)
        {
            if (!mFlipQueue.empty())
            {
                Cell cell = mFlipQueue.front();
                mFlipQueue.erase(mFlipQueue.begin());
                mFlipFrom[cell.first][cell.second] = mBoard[cell.first][cell.second];
                mFlipT[cell.first][cell.second] = kFlipAnimSeconds;
                mBoard[cell.first][cell.second] = mMoverColor;
                playTickSound();
                mFlipStepRemaining = kFlipStepSeconds;
            }
            if (mFlipQueue.empty())
            {
                mAnimPhase = AnimPhase::None;
                onMoveAnimationComplete();
            }
        }
    }
    else if (mAiThinking)
    {
        mAiThinkRemaining -= gFrameIntervalSeconds;
        if (mAiThinkRemaining <= 0.0f)
        {
            mAiThinking = false;
            performAiMove();
        }
    }

    LLFloater::draw();
}

void KVFloaterReversi::newGame()
{
    for (S32 r = 0; r < N; ++r)
    {
        for (S32 c = 0; c < N; ++c)
        {
            mBoard[r][c] = EMPTY;
            mFlipFrom[r][c] = EMPTY;
            mFlipT[r][c] = 0.0f;
        }
    }
    // Standard Othello starting position.
    mBoard[3][3] = WHITE;
    mBoard[3][4] = BLACK;
    mBoard[4][3] = BLACK;
    mBoard[4][4] = WHITE;

    // S24: fair colour assignment - randomized fresh every game, not always
    // handing the human the first-move seat. Black always moves first
    // regardless of who holds it, same as the real rules; this just decides
    // who that is each time, and says so clearly.
    mHumanColor = (ll_rand(2) == 0) ? BLACK : WHITE;
    mCurrentPlayer = BLACK;
    mGameOver = false;
    mAnimPhase = AnimPhase::None;
    mFlipQueue.clear();
    mAiThinking = false;
    mPlayerLegalMoves.clear();

    updateStatusAndScore();

    std::string you_are = llformat("You are playing %s.", colorName(mHumanColor).c_str());

    if (mCurrentPlayer == mHumanColor)
    {
        playerTurnBegin();
        setStatus(you_are + " You move first.");
    }
    else
    {
        setStatus(you_are + " " + colorName(aiColor()) + " moves first and is thinking...");
        beginAiThinking();
    }
}

bool KVFloaterReversi::isOnBoard(S32 r, S32 c) const
{
    return r >= 0 && r < N && c >= 0 && c < N;
}

std::vector<KVFloaterReversi::Cell> KVFloaterReversi::getFlips(S32 r, S32 c, S32 player) const
{
    std::vector<Cell> flips;
    if (!isOnBoard(r, c) || mBoard[r][c] != EMPTY)
    {
        return flips;
    }
    S32 opponent = (player == BLACK) ? WHITE : BLACK;

    for (const auto& d : kDirs)
    {
        std::vector<Cell> line;
        S32 rr = r + d[0];
        S32 cc = c + d[1];
        while (isOnBoard(rr, cc) && mBoard[rr][cc] == opponent)
        {
            line.emplace_back(rr, cc);
            rr += d[0];
            cc += d[1];
        }
        // A valid flanking line must end on the player's OWN disc, and must
        // have at least one opponent disc in between - an immediate own-disc
        // neighbour (empty `line`) flanks nothing.
        if (!line.empty() && isOnBoard(rr, cc) && mBoard[rr][cc] == player)
        {
            flips.insert(flips.end(), line.begin(), line.end());
        }
    }
    return flips;
}

std::vector<KVFloaterReversi::Cell> KVFloaterReversi::getLegalMoves(S32 player) const
{
    std::vector<Cell> moves;
    for (S32 r = 0; r < N; ++r)
    {
        for (S32 c = 0; c < N; ++c)
        {
            if (!getFlips(r, c, player).empty())
            {
                moves.emplace_back(r, c);
            }
        }
    }
    return moves;
}

S32 KVFloaterReversi::countDiscs(S32 player) const
{
    S32 total = 0;
    for (S32 r = 0; r < N; ++r)
    {
        for (S32 c = 0; c < N; ++c)
        {
            if (mBoard[r][c] == player)
            {
                ++total;
            }
        }
    }
    return total;
}

S32 KVFloaterReversi::scoreMoveForAi(S32 r, S32 c, S32 flipCount) const
{
    // S24: a light positional heuristic, not a search - corners are
    // permanent once taken (never flippable again), so they dominate the
    // score. The diagonal-adjacent "X-square" is the classic beginner
    // mistake that hands the opponent a free corner next turn, so it's
    // penalized specifically (not just "any square near a corner" - the
    // orthogonally-adjacent "C-squares" are far less dangerous and aren't
    // penalized here, keeping this a simple, explainable rule rather than
    // a full 8x8 weight table).
    bool is_corner = (r == 0 || r == N - 1) && (c == 0 || c == N - 1);
    bool is_x_square = (r == 1 || r == N - 2) && (c == 1 || c == N - 2);
    bool is_edge = (r == 0 || r == N - 1 || c == 0 || c == N - 1);

    S32 score = flipCount;
    if (is_corner) score += 20;
    else if (is_x_square) score -= 15;
    else if (is_edge) score += 3;
    return score;
}

KVFloaterReversi::Cell KVFloaterReversi::chooseAiMove(const std::vector<Cell>& legal) const
{
    // Easy: a uniformly random legal move - genuinely beatable, no strategy.
    if (mDifficulty == Difficulty::Easy || legal.size() == 1)
    {
        return legal[ll_rand((S32)legal.size())];
    }

    // Medium and Hard both pick the highest-scoring move, ties broken
    // randomly so the AI isn't eerily deterministic. Medium's score is
    // pure flip-count (greedy); Hard adds the corner/X-square/edge weights.
    S32 ai_color = aiColor();
    S32 best_score = -1000;
    std::vector<Cell> best;
    for (const Cell& mv : legal)
    {
        std::vector<Cell> flips = getFlips(mv.first, mv.second, ai_color);
        S32 score = (mDifficulty == Difficulty::Hard)
            ? scoreMoveForAi(mv.first, mv.second, (S32)flips.size())
            : (S32)flips.size();

        if (score > best_score)
        {
            best_score = score;
            best.clear();
            best.push_back(mv);
        }
        else if (score == best_score)
        {
            best.push_back(mv);
        }
    }
    return best[ll_rand((S32)best.size())];
}

void KVFloaterReversi::onCellClicked(S32 r, S32 c)
{
    if (mGameOver || mAnimPhase != AnimPhase::None || mAiThinking || mCurrentPlayer != mHumanColor)
    {
        return;
    }
    if (getFlips(r, c, mHumanColor).empty())
    {
        return; // not a legal move - silently ignored, same as clicking an occupied cell
    }

    startMoveAnimation(r, c, mHumanColor);
}

void KVFloaterReversi::startMoveAnimation(S32 r, S32 c, S32 player)
{
    std::vector<Cell> flips = getFlips(r, c, player);

    mBoard[r][c] = player;
    mFlipFrom[r][c] = EMPTY; // the anchor disc itself appears at once and grows in, no cascade
    mFlipT[r][c] = kPlaceAnimSeconds;
    playTickSound();

    mMoverColor = player;
    mFlipQueue = flips;

    if (mFlipQueue.empty())
    {
        onMoveAnimationComplete();
    }
    else
    {
        mAnimPhase = AnimPhase::Flipping;
        mFlipStepRemaining = kFlipStepSeconds;
    }
}

void KVFloaterReversi::onMoveAnimationComplete()
{
    updateStatusAndScore();

    if (mMoverColor == mHumanColor)
    {
        std::vector<Cell> ai_moves = getLegalMoves(aiColor());
        if (ai_moves.empty())
        {
            setStatus(colorName(aiColor()) + " has no legal moves - passing back to you.");
            playerTurnBegin();
        }
        else
        {
            mCurrentPlayer = aiColor();
            setStatus(colorName(aiColor()) + " is thinking...");
            beginAiThinking();
        }
    }
    else
    {
        playerTurnBegin();
    }
}

void KVFloaterReversi::beginAiThinking()
{
    mAiThinking = true;
    mAiThinkRemaining = kAiThinkMinSeconds + (F32)ll_rand(1000) / 1000.0f * kAiThinkMaxExtraSeconds;
}

void KVFloaterReversi::performAiMove()
{
    std::vector<Cell> legal = getLegalMoves(aiColor());
    if (legal.empty())
    {
        // Shouldn't be reachable (checked before the thinking delay started),
        // but stay safe rather than animate a move that doesn't exist.
        playerTurnBegin();
        return;
    }
    Cell mv = chooseAiMove(legal);
    startMoveAnimation(mv.first, mv.second, aiColor());
}

void KVFloaterReversi::playerTurnBegin()
{
    mPlayerLegalMoves = getLegalMoves(mHumanColor);
    std::vector<Cell> ai_moves = getLegalMoves(aiColor());

    if (mPlayerLegalMoves.empty() && ai_moves.empty())
    {
        checkForGameEnd();
        return;
    }

    if (mPlayerLegalMoves.empty())
    {
        setStatus(colorName(mHumanColor) + " (you) has no legal moves - passing.");
        mCurrentPlayer = aiColor();
        beginAiThinking();
        return;
    }

    mCurrentPlayer = mHumanColor;
    updateStatusAndScore();
}

void KVFloaterReversi::checkForGameEnd()
{
    mGameOver = true;
    S32 human_discs = countDiscs(mHumanColor);
    S32 ai_discs = countDiscs(aiColor());

    std::string result;
    const char* sound = nullptr;
    if (human_discs > ai_discs)
    {
        result = llformat("You win, %d to %d!", human_discs, ai_discs);
        ++mWins;
        sound = "UISndMoneyChangeUp";
    }
    else if (ai_discs > human_discs)
    {
        result = llformat("%s wins, %d to %d.", colorName(aiColor()).c_str(), ai_discs, human_discs);
        ++mLosses;
        sound = "UISndInvalidOp";
    }
    else
    {
        result = llformat("Draw, %d to %d.", human_discs, ai_discs);
        ++mDraws;
    }

    setStatus(result + "  (New Game to play again.)");
    saveStats();

    if (sound)
    {
        playSound(sound);
    }
}

void KVFloaterReversi::onNewGameClicked()
{
    newGame();
}

void KVFloaterReversi::onResetScoresClicked()
{
    // S24: in-progress game is untouched - this only clears the persisted
    // Wins/Losses/Draws tally, not the board. Saved immediately, same
    // "don't rely on close to flush it" discipline as every other stat
    // write in this floater.
    mWins = 0;
    mLosses = 0;
    mDraws = 0;
    saveStats();
}

void KVFloaterReversi::onDifficultyClicked()
{
    // S24: cycle, same "click to advance" pattern as a lot of small S24
    // toggles - avoids needing three radio buttons for a three-way choice
    // that only matters before a game starts anyway.
    switch (mDifficulty)
    {
        case Difficulty::Easy:   mDifficulty = Difficulty::Medium; break;
        case Difficulty::Medium: mDifficulty = Difficulty::Hard;   break;
        case Difficulty::Hard:   mDifficulty = Difficulty::Easy;   break;
    }
}

void KVFloaterReversi::updateStatusAndScore()
{
    if (!mGameOver)
    {
        setStatus(mCurrentPlayer == mHumanColor ? "Your move." : (colorName(aiColor()) + " is thinking..."));
    }
}

void KVFloaterReversi::setStatus(const std::string& text)
{
    mStatusLine = text;
}

void KVFloaterReversi::playTickSound()
{
    playSound("UISndClick");
}

void KVFloaterReversi::playSound(const char* settingsName)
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

void KVFloaterReversi::loadStats()
{
    mWins = 0;
    mLosses = 0;
    mDraws = 0;

    std::string path = reversiStatsPath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (root.isMap())
    {
        mWins = root["wins"].asInteger();
        mLosses = root["losses"].asInteger();
        mDraws = root["draws"].asInteger();
    }
}

void KVFloaterReversi::saveStats()
{
    LLSD root;
    root["wins"] = mWins;
    root["losses"] = mLosses;
    root["draws"] = mDraws;

    std::string path = reversiStatsPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "KV Reversi: could not save stats to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// |                                                                          |
// | The whole window: the two disc counts and the difficulty, the terminal   |
// | line, the 8 x 8 board on the baize and the bottom row. It reads the game |
// | from the floater and sends the clicks back to it.                        |
// +--------------------------------------------------------------------------+

class KVReversiView : public LLView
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
    KVReversiView(const Params& p) : LLView(p) {}

private:
    enum HitKind { H_CELL, H_NEW, H_DIFF, H_RESET, H_THEME };
    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
    };

    KVFloaterReversi* game();
    LLRect box(S32 x, S32 y_from_top, S32 w, S32 h) const { return LLRect(x, mH - y_from_top, x + w, mH - y_from_top - h); }
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = r;
        h.kind = kind;
        h.a = a;
        mHits.push_back(h);
    }
    void cutButton(const LLRect& r, const std::string& label, S32 kind);
    void drawDisc(F32 cx, F32 cy, S32 color, F32 sx, F32 sy);

    kvgame::TextList mText;
    std::vector<Hit> mHits;
    LLColor4 mA, mB;
    S32 mW = 0;
    S32 mH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;
};

static LLDefaultChildRegistry::Register<KVReversiView> sRegisterReversiView("kv_reversi_view");

KVFloaterReversi* KVReversiView::game()
{
    return dynamic_cast<KVFloaterReversi*>(getParentByType<LLFloater>());
}

void KVReversiView::cutButton(const LLRect& r, const std::string& label, S32 kind)
{
    const bool hov = over(r);
    kvgame::drawCutButton(mText, r, label, mA, true, hov, hov && mPressed);
    addHit(r, kind);
}

// a disc from the skin textures, 36 x 36 centred in its cell as the old buttons showed it; sx and sy squeeze it through a turn
void KVReversiView::drawDisc(F32 cx, F32 cy, S32 color, F32 sx, F32 sy)
{
    DXUIImagePtr img = kvgame::uiImage(color == 2 ? "reversi/white_disc.png" : "reversi/black_disc.png");
    if (img.isNull()) { return; }
    const S32 w = llmax(1, (S32)(36.f * sx));
    const S32 h = llmax(1, (S32)(36.f * sy));
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    img->draw((S32)cx - w / 2, (S32)cy - h / 2, w, h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
}

void KVReversiView::draw()
{
    kvgame::accents(this, mA, mB);
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    mHits.clear();

    KVFloaterReversi* g = game();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    kvui::softBackdrop(rect, kvgame::kInk, mA, mB);
    LLLocalClipRect clip(rect);
    if (!g)
    {
        LLView::draw();
        return;
    }

    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 human = g->mHumanColor;

    // the counts, and the difficulty at the right
    {
        const S32 black = g->countDiscs(KVFloaterReversi::BLACK);
        const S32 white = g->countDiscs(KVFloaterReversi::WHITE);
        kvgame::drawLed(mText, box(11, 8, 104, 40), llformat("BLACK %s", human == KVFloaterReversi::BLACK ? "(YOU)" : "(AI)"), llformat("%02d", black), mA);
        kvgame::drawLed(mText, box(121, 8, 104, 40), llformat("WHITE %s", human == KVFloaterReversi::WHITE ? "(YOU)" : "(AI)"), llformat("%02d", white), mA);
        const char* diff = g->mDifficulty == KVFloaterReversi::Difficulty::Easy ? "Easy" : (g->mDifficulty == KVFloaterReversi::Difficulty::Medium ? "Medium" : "Hard");
        cutButton(box(mW - 11 - 128, 15, 128, 24), std::string("Difficulty: ") + diff, H_DIFF);
    }

    // the terminal line, with the DISP chip at its right end
    {
        const std::string label = kvgame::dispLabel(this);
        const S32 cw = sm->getWidth(label) + 22;
        const LLRect chip = box(mW - 11 - cw, 52, cw, 20);
        std::string line = g->mStatusLine;
        LLStringUtil::toUpper(line);
        kvgame::drawTerminal(mText, box(11, 52, mW - 22 - cw - 8, 20), line, mA);
        cutButton(chip, label, H_THEME);
    }

    // the baize and the board
    const LLRect baize = box(22, 78, 376, 376);
    kvgame::drawBaize(baize, mA);
    kvgame::drawBrackets(baize, mA);
    const bool hints = !g->mGameOver && g->mAnimPhase == KVFloaterReversi::AnimPhase::None && !g->mAiThinking && g->mCurrentPlayer == g->mHumanColor;
    for (S32 r = 0; r < KVFloaterReversi::N; ++r)
    {
        for (S32 c = 0; c < KVFloaterReversi::N; ++c)
        {
            const LLRect cell(baize.mLeft + 12 + c * 44, baize.mTop - 12 - r * 44, baize.mLeft + 12 + c * 44 + 44, baize.mTop - 12 - r * 44 - 44);
            const bool hov = over(cell);
            bool legal = false;
            if (hints)
            {
                for (const KVFloaterReversi::Cell& mv : g->mPlayerLegalMoves) { if (mv.first == r && mv.second == c) { legal = true; break; } }
            }
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (hov) { dx_rect_2d(cell, kvui::withAlpha(mA, legal ? 0.22f : 0.10f), true); }
            dx_rect_2d(cell, kvui::withAlpha(mA, hov ? 0.65f : 0.30f), false);
            const F32 cx = (F32)(cell.mLeft + cell.mRight) / 2.f;
            const F32 cy = (F32)(cell.mTop + cell.mBottom) / 2.f;
            const S32 now = g->mBoard[r][c];
            if (now != KVFloaterReversi::EMPTY)
            {
                S32 shown = now;
                F32 sx = 1.f;
                F32 sy = 1.f;
                const F32 t = g->mFlipT[r][c];
                if (t > 0.f)
                {
                    const bool placing = g->mFlipFrom[r][c] == KVFloaterReversi::EMPTY;
                    const F32 dur = placing ? kPlaceAnimSeconds : kFlipAnimSeconds;
                    const F32 p = llclamp(1.f - t / dur, 0.f, 1.f);
                    if (placing) { sx = 0.25f + 0.75f * p; sy = sx; }
                    else
                    {
                        sx = fabsf(cosf(F_PI * p));
                        shown = p < 0.5f ? g->mFlipFrom[r][c] : now;
                    }
                }
                drawDisc(cx, cy, shown, sx, sy);
            }
            else if (legal)
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                kvui::fillCircle(cx, cy, 9.f, kvui::withAlpha(mA, 0.20f), 20);
                kvui::fillCircle(cx, cy, 5.f, kvui::withAlpha(mA, 0.90f), 16);
            }
            addHit(cell, H_CELL, r * KVFloaterReversi::N + c);
        }
    }

    // the bottom row: New game, Reset scores and the record
    {
        const S32 y = 464;
        cutButton(box(22, y + 6, 96, 26), "New game", H_NEW);
        cutButton(box(124, y + 6, 104, 26), "Reset scores", H_RESET);
        kvgame::drawLed(mText, box(mW - 22 - 150, y, 150, 40), "RECORD  W / L / D", llformat("%d/%d/%d", g->mWins, g->mLosses, g->mDraws), mA);
    }

    kvgame::flushText(mText);
    LLView::draw();
}

bool KVReversiView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mMouseX = x;
    mMouseY = y;
    KVFloaterReversi* g = game();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        if (!g) { return true; }
        switch (h.kind)
        {
        case H_CELL: g->onCellClicked(h.a / KVFloaterReversi::N, h.a % KVFloaterReversi::N); break;
        case H_NEW: g->onNewGameClicked(); break;
        case H_DIFF: g->onDifficultyClicked(); break;
        case H_RESET: g->onResetScoresClicked(); break;
        case H_THEME: kvgame::cycleTheme(this); break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVReversiView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVReversiView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVReversiView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    mPressed = false;
    LLView::onMouseLeave(x, y, mask);
}
