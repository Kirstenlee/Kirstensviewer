/**
 * @file kvsolitaire.h
 * @brief KV Solitaire - standalone Klondike floater, self-contained game
 * system fired from the S24 console ("play solitaire" / "solitaire" /
 * "klondike"). One custom-drawn view (KVSolitaireView in kvsolitaire.cpp)
 * draws the baize and the cards; the floater owns the game. Classic 3-card
 * draw, completion-based scoring, ends on a win or on a provable "no legal
 * move left" state.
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

#ifndef LL_KVSOLITAIRE_H
#define LL_KVSOLITAIRE_H

#include "llfloater.h"
#include "lltimer.h"
#include <vector>
#include <string>

class KVSolitaireView;

// The game: a stack of face-up cards moves as one run, a click picks a card up
// and a click on a column or foundation puts it down, a double click on a top
// card sends it to a foundation.
class KVFloaterSolitaire : public LLFloater
{
    friend class KVSolitaireView;

public:
    KVFloaterSolitaire(const LLSD& key);
    ~KVFloaterSolitaire();

    bool postBuild() override;
    void onClose(bool app_quitting) override;

private:
    static const S32 NUM_COLS = 7;
    // 19 is the real worst case for a single Klondike tableau column; the
    // fan step is sized so that many cards still fit inside the baize.
    static const S32 MAX_COL_SLOTS = 19;

    // rank 1=A .. 13=K, suit 0=S,1=H,2=D,3=C (same encoding as KV Blackjack's Card).
    struct Card
    {
        S32 rank = 0;
        S32 suit = 0;
        bool faceUp = false;
        bool isRed() const { return suit == 1 || suit == 2; }
    };

    enum class SourceType { None, Waste, Tableau };

    void newGame();
    void buildAndShuffleDeck(std::vector<Card>& deck);

    void onStockClicked();
    void onWasteClicked();
    void onTableauClicked(S32 col, S32 row);
    void onFoundationClicked(S32 suit);
    void onNewGameClicked();

    // The pop-out host forwards plain presses only, so a double click is two
    // presses on the same target within the system's double-click time.
    bool isDoubleClick(S32 kind, S32 col, S32 row);
    void autoSendToFoundation(const Card& c, SourceType src, S32 srcCol);

    void selectWasteTop();
    // Picks up a STACK, not just a single card - every card from `row` to the
    // column's top, inclusive. The face-up portion of any column is already
    // one valid descending/alternating run, because every card in it was only
    // ever placed there after passing canPlaceOnTableau().
    void selectTableauStack(S32 col, S32 row);
    void clearSelection();
    void tryMoveSelectedToTableau(S32 destCol, S32 clickedRow);
    void moveTableauRun(S32 srcCol, S32 srcRow, S32 destCol); // relocates [srcRow..top] of srcCol onto destCol
    void tryMoveSelectedToFoundation(S32 destSuit);

    bool canPlaceOnTableau(const Card& c, S32 col) const;
    bool canPlaceOnFoundation(const Card& c, S32 suit) const;
    void exposeNewTableauTop(S32 col); // flips the new top card face-up if needed, with a sound
    void onSuccessfulMove();           // marks progress, counts the move, checks for a win
    void checkForStuck();              // true "nothing at all can be done" - proactive, after every state change

    S32 foundationCardCount() const;
    S32 currentScore() const { return foundationCardCount() * 10; }
    S32 elapsedSeconds() const;
    bool hasAnyLegalMove() const;

    void endGame(bool won);

    void renderAll();                  // the state changed: refreshes the status line (the view draws everything else)
    void updateStatus();
    void setStatus(const std::string& text);
    void playSound(const char* settingsName);

    void loadStats();
    void saveStats();

    std::vector<Card> mStock;              // back() = next to draw
    std::vector<Card> mWaste;              // back() = top/playable card
    std::vector<Card> mTableau[NUM_COLS];  // back() = top card of each column
    std::vector<Card> mFoundation[4];      // indexed by suit; back() = top card

    SourceType mSelectedType = SourceType::None;
    S32 mSelectedCol = -1; // tableau column index, only meaningful when mSelectedType == Tableau
    S32 mSelectedRow = -1; // first row of the held stack within mSelectedCol (through to the column's top)

    LLTimer mClickTimer;
    S32 mLastClickKind = -1; // 0 = waste, 1 = tableau, -1 = none yet
    S32 mLastClickCol = -1;
    S32 mLastClickRow = -1;

    bool mGameOver = true;
    bool mProgressMadeThisPass = false; // reset on each stock recycle; a recycle with no progress since the last one ends the game

    S32 mMoves = 0;
    LLTimer mGameTimer;
    S32 mFinalSeconds = 0;
    std::string mStatus;

    S32 mBestScore = 0;
    S32 mGamesPlayed = 0;
    S32 mGamesWon = 0;
};

#endif // LL_KVSOLITAIRE_H
