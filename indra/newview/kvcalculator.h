/**
 * @file kvcalculator.h
 * @brief KV Calculator - pocket-calculator-styled utility floater. A VFD-look
 * cyan display plus a standard four-function keypad (digits, point, clear,
 * backspace, +-*|/, =). A row of currently-blank keypad buttons is reserved
 * for future SL-centric functions (currency, LI budget, color, tip split,
 * etc.) to be wired up in a later pass.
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

#ifndef LL_KVCALCULATOR_H
#define LL_KVCALCULATOR_H

#include "llfloater.h"
#include <string>
#include <vector>

class LLTextBox;

class KVFloaterCalculator : public LLFloater
{
public:
    KVFloaterCalculator(const LLSD& key);
    ~KVFloaterCalculator();

    bool postBuild() override;
    void onOpen(const LLSD& key) override;

    // [S24] keyboard: digits, the four operators, '.', '=' / Enter, '%', 'c' (clear) and Backspace
    bool handleUnicodeCharHere(llwchar uni_char) override;
    bool handleKeyHere(KEY key, MASK mask) override;

    // [S24] the keypad, driven by the custom-drawn view and the keyboard. Ids: "0".."9", ".", "ac", "del", "+", "-",
    // "*", "/", "=", "pct", "rate", "lind", "pi", "neg", "rnd", "sq", "sqrt", "disp".
    void pressKey(const std::string& id);

    // [S24] what the view draws
    const std::string& vfdText() const { return mVfdString; }
    const std::string& noteText() const { return mNote; }
    std::string exprLine() const;
    char pendingOp() const { return mPendingOp; }
    S32 vfdColorIndex() const { return mVfdColorIndex; }
    static LLColor4 vfdColor(S32 index);

    // [S24] a key to draw lit for a moment (set by the keyboard path as well as by clicks)
    // [S24] grows or shrinks the window downward by dh pixels (the top edge stays put); used when the tape or the
    // compact layout is switched so the keypad keeps its size
    void resizeBy(S32 dh);

    void flashKey(const std::string& id);
    bool isKeyFlashing(const std::string& id) const;

    // [S24] session tape of finished calculations; clicking a line brings its result back as the entry
    struct TapeLine
    {
        std::string expr;
        std::string result;
        F64 value = 0.0;
    };
    const std::vector<TapeLine>& tape() const { return mTape; }
    void useTapeLine(size_t index);
    void clearTape();

    // [S24] unit conversions applied to the number on the display. The L$ pair follows the live rate.
    static U32 convCount();
    static void convLabels(U32 index, bool reverse, std::string& from, std::string& to);
    void convert(U32 index, bool reverse);

    // [S24] the L$ per US$ rate shown on the display, and whether this session has fetched it from the feed
    static F32 rateUsd();
    static bool rateIsLive();

private:
    // Fetches the public, unauthenticated SL "exchange_rate" data feed once
    // per viewer session and stores it into KVCalcRateUSD - best-effort,
    // fire-and-forget: on any failure the existing/default rate is left
    // untouched. Runs as a coroutine so the HTTP wait never blocks the main
    // thread (same LLCoreHttpUtil::HttpCoroutineAdapter pattern used by
    // llfloatergridstatus.cpp). Static and takes no floater pointer so it's
    // safe even if this floater is closed before the response arrives.
    static void fetchLiveRateCoro();
    bool mRateFetchStarted = false;

    void onDigit(const std::string& digit);
    void onPoint();
    void onClear();
    void onBackspace();
    void onOperator(char op);
    void onEquals();

    // Casio-style percent key: finishes the pending op early with its
    // second operand treated as a percentage of the first, e.g.
    // "200 x 15 %" = 30 (15% of 200), "500 - 20 %" = 400 (20% off 500),
    // "1000 + 10 %" = 1100 (10% added to 1000). With no pending op, "%"
    // just divides the current entry by 100.
    void onPercent();

    // Drops the viewer's existing F_PI constant (llmath.h) into the current
    // entry, same as typing its digits by hand, but shows the pi symbol on
    // the VFD instead of the raw decimal until the entry is edited further.
    void onPi();

    // Flips the sign of whatever's currently being entered/displayed.
    void onToggleSign();

    // Drops a pseudo-random [0,1) value (viewer's ll_frand(), llrand.h)
    // into the current entry, rounded to 4 decimal places.
    void onRandom();

    // Squares whatever's currently being entered/displayed - e.g. for a
    // parcel's area: "32 x2" = 1024 (32m x 32m).
    void onSquare();
    // Square root - the reverse of x2, e.g. turns an area back into a
    // side length: "1024 sqrt" = 32.
    void onSquareRoot();

    // Cycles the VFD text through a small fixed palette, purely cosmetic.
    void onCycleVfdColor();
    S32 mVfdColorIndex = 0;

    // Shows the current estimated L$-per-US$ rate - a quick "what's
    // today's rate" lookup.
    void onShowRate();
    // Fixed-reference breakdown of what 100 L$ is worth in US$/EUR/GBP,
    // symbol-only to fit the one-line VFD.
    void onShowHundredLBreakdown();

    // Applies mPendingOp to mAccumulator and val. On divide-by-zero or an
    // overflow/NaN result it puts a message on the VFD instead (S24: the
    // "mathematical comedians" easter egg) and resets calculator state,
    // returning false so the caller leaves the message on screen rather
    // than overwriting it.
    bool applyPendingOp(F64 val);
    // Shared result landing for applyPendingOp()/onPercent(): on NaN/overflow
    // it shows the error message and resets state, returning false; on
    // success it stores the result into mAccumulator and returns true.
    bool finishWithResult(F64 result);
    void resetAfterError();

    void refreshDisplay();
    void setVFD(const std::string& text);

    std::string mVfdString = "0";   // what the result line shows
    std::string mNote;              // one line under it: what the last function or conversion did
    std::string mLastExpr;          // the finished expression, shown above the result until the next entry
    std::vector<TapeLine> mTape;
    std::string mFlashId;
    F64 mFlashUntil = 0.0;

    void pushTape(const std::string& expr, F64 value);

    // Classic "last operator wins" four-function logic (no operator
    // precedence) - matches how a real pocket calculator behaves, not a
    // scientific/expression one.
    F64 mAccumulator = 0.0;
    char mPendingOp = 0;          // '+','-','*','/' or 0 = none yet
    std::string mEntry;           // text of the number currently being typed
    bool mEntryIsResult = false;  // true right after '=' - next digit starts fresh
    bool mEntryFromFunction = false;  // entry holds a square/root result: still an operand, but the next digit starts fresh
};

#endif // LL_KVCALCULATOR_H
