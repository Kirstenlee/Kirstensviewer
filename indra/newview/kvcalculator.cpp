/**
 * @file kvcalculator.cpp
 * @brief See kvcalculator.h.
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
#include "kvpalette.h"
#include "kvuidraw.h"
#include "kvlang.h"

#include "kvcalculator.h"

#include "DXDraw2D.h"
#include "indra_constants.h"
#include "llcorehttputil.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "DXRender.h"
#include "lltimer.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"

#include <cstdlib>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cmath>

namespace
{
    F64 parseFloatOr(const std::string& s, F64 fallback)
    {
        if (s.empty()) return fallback;
        return strtod(s.c_str(), nullptr);
    }

    F64 applyOp(F64 a, F64 b, char op)
    {
        switch (op)
        {
            case '+': return a + b;
            case '-': return a - b;
            case '*': return a * b;
            case '/': return a / b; // divide-by-zero handled by the caller before this is reached
            default:  return b;
        }
    }

    // Matches the keypad button labels ('x' for multiply) rather than the
    // internal op char, so the VFD reads the same symbol the user pressed.
    std::string opSymbol(char op)
    {
        return (op == '*') ? "x" : std::string(1, op);
    }

    const LLColor4 VFD_COLORS[] = {
        LLColor4(0.15f, 0.95f, 0.95f, 1.f), // cyan (default)
        LLColor4(0.95f, 0.55f, 0.15f, 1.f), // amber
        LLColor4(0.35f, 0.95f, 0.35f, 1.f), // green
        LLColor4(0.95f, 0.35f, 0.75f, 1.f), // magenta
        LLColor4(0.95f, 0.95f, 0.35f, 1.f), // yellow
    };
    constexpr S32 VFD_COLOR_COUNT = 5;

    // Casio-style percent semantics: b is treated as a percentage of a,
    // combined per the pending operator (b itself, e.g. 0 != 0.0 for '/',
    // is guarded by the caller before this is reached).
    F64 applyPercentOp(F64 a, F64 b, char op)
    {
        switch (op)
        {
            case '+': return a + a * (b / 100.0);
            case '-': return a - a * (b / 100.0);
            case '*': return a * (b / 100.0);
            case '/': return a / (b / 100.0);
            default:  return a * (b / 100.0);
        }
    }

    // Trims to a sane number of decimals and strips trailing zeros so the
    // VFD reads like a real calculator ("12.5" not "12.50000000").
    // set once this session's fetch of the exchange rate has succeeded
    bool sRateLive = false;

    std::string formatNumber(F64 v)
    {
        if (std::fabs(v) < 1e-12) v = 0.0;
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(8) << v;
        std::string s = ss.str();
        if (s.find('.') != std::string::npos)
        {
            size_t last = s.find_last_not_of('0');
            if (s[last] == '.') last--;
            s.erase(last + 1);
        }
        return s;
    }
}

KVFloaterCalculator::KVFloaterCalculator(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterCalculator::~KVFloaterCalculator()
{
}

void KVFloaterCalculator::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // The old calculator was a fixed 300x400 window and its saved rect still says so; once, open at the new default
    // size so the conversion and function rows have room.
    if (!gSavedSettings.getBOOL("KVCalcLayoutV2"))
    {
        gSavedSettings.setBOOL("KVCalcLayoutV2", true);
        const LLRect r = getRect();
        setShape(LLRect(r.mLeft, r.mTop, r.mLeft + 360, r.mTop - 600), true);
    }

    if (!mRateFetchStarted)
    {
        mRateFetchStarted = true;
        LLCoros::instance().launch("KVFloaterCalculator::fetchLiveRateCoro",
            boost::bind(&KVFloaterCalculator::fetchLiveRateCoro));
    }
}

// static - deliberately touches no floater instance, so it stays safe to
// run to completion even if this floater has already been closed.
void KVFloaterCalculator::fetchLiveRateCoro()
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t httpAdapter =
        std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("fetchLiveRateCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();

    static const std::string url = "https://api.secondlife.com/datafeeds/homepage.txt";

    LLSD result = httpAdapter->getRawAndSuspend(httpRequest, url);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);
    if (!status) return; // best-effort: leave whatever rate is already saved

    const LLSD::Binary& rawBody = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
    std::string body(rawBody.begin(), rawBody.end());

    // Feed format is alternating lines: key, then value, e.g.
    //   exchange_rate_updated_slt\n2026-11-09 15:22:58\nexchange_rate\n248.08\n
    std::istringstream stream(body);
    std::string line, prevKey;
    while (std::getline(stream, line))
    {
        if (prevKey == "exchange_rate")
        {
            F32 rate = (F32)strtod(line.c_str(), nullptr);
            if (rate > 0.f)
            {
                gSavedSettings.setF32("KVCalcRateUSD", rate);
                sRateLive = true;
            }
            break;
        }
        prevKey = line;
    }
}

bool KVFloaterCalculator::postBuild()
{
    setVFD("0");
    return LLFloater::postBuild();
}

void KVFloaterCalculator::setVFD(const std::string& text)
{
    mVfdString = text;
}

void KVFloaterCalculator::refreshDisplay()
{
    setVFD(mEntry.empty() ? "0" : mEntry);
}

void KVFloaterCalculator::onDigit(const std::string& digit)
{
    if (mEntryIsResult || mEntryFromFunction)
    {
        mLastExpr.clear();
        mEntry.clear();
        mEntryIsResult = false;
        mEntryFromFunction = false;
    }

    if (mEntry == "0")
    {
        mEntry.clear();
    }

    if (mEntry.size() < 15)
    {
        mEntry += digit;
    }

    refreshDisplay();
}

void KVFloaterCalculator::onPoint()
{
    if (mEntryIsResult || mEntryFromFunction)
    {
        mEntry.clear();
        mEntryIsResult = false;
        mEntryFromFunction = false;
    }

    if (mEntry.empty())
    {
        mEntry = "0";
    }

    if (mEntry.find('.') == std::string::npos)
    {
        mEntry += ".";
    }

    refreshDisplay();
}

void KVFloaterCalculator::onClear()
{
    mLastExpr.clear();
    mEntry.clear();
    mAccumulator = 0.0;
    mPendingOp = 0;
    mEntryIsResult = false;
    setVFD("0");
}

void KVFloaterCalculator::onBackspace()
{
    if (mEntryIsResult) return;

    if (!mEntry.empty())
    {
        mEntry.erase(mEntry.size() - 1);
    }

    refreshDisplay();
}

bool KVFloaterCalculator::finishWithResult(F64 result)
{
    if (std::isnan(result))
    {
        setVFD(kvtr("Err"));
        resetAfterError();
        return false;
    }

    if (std::isinf(result) || std::fabs(result) > 1e15)
    {
        setVFD(kvtr("Overflow"));
        resetAfterError();
        return false;
    }

    mAccumulator = result;
    return true;
}

bool KVFloaterCalculator::applyPendingOp(F64 val)
{
    if (mPendingOp == '/' && val == 0.0)
    {
        setVFD(kvtr("VERY FUNNY!"));
        resetAfterError();
        return false;
    }

    return finishWithResult(applyOp(mAccumulator, val, mPendingOp));
}

void KVFloaterCalculator::resetAfterError()
{
    mAccumulator = 0.0;
    mPendingOp = 0;
    mEntry.clear();
    mEntryIsResult = true; // next digit starts fresh; VFD keeps the message until then
}

void KVFloaterCalculator::onOperator(char op)
{
    F64 val = parseFloatOr(mEntry, mAccumulator);

    if (mPendingOp != 0 && !mEntryIsResult)
    {
        if (!applyPendingOp(val)) return;
    }
    else
    {
        mAccumulator = val;
    }

    mPendingOp = op;
    mLastExpr.clear();
    mEntry.clear();
    mEntryIsResult = true;
    setVFD(formatNumber(mAccumulator));
}

void KVFloaterCalculator::onPercent()
{
    F64 b = parseFloatOr(mEntry, 0.0);

    if (mPendingOp == 0)
    {
        mAccumulator = b / 100.0;
        mEntry.clear();
        mEntryIsResult = true;
        setVFD(formatNumber(mAccumulator));
        return;
    }

    if (mPendingOp == '/' && b == 0.0)
    {
        setVFD(kvtr("VERY FUNNY!"));
        resetAfterError();
        return;
    }

    const std::string expr = formatNumber(mAccumulator) + " " + opSymbol(mPendingOp) + " " + formatNumber(b) + " %";
    if (!finishWithResult(applyPercentOp(mAccumulator, b, mPendingOp))) return;

    mPendingOp = 0;
    mEntry.clear();
    mEntryIsResult = true;
    setVFD(formatNumber(mAccumulator));
    pushTape(expr, mAccumulator);
}

void KVFloaterCalculator::onPi()
{
    if (mEntryIsResult)
    {
        mEntry.clear();
        mEntryIsResult = false;
    }

    mEntry = formatNumber((F64)F_PI);
    setVFD("\xcf\x80"); // U+03C0 GREEK SMALL LETTER PI
}

void KVFloaterCalculator::onToggleSign()
{
    if (!mEntry.empty())
    {
        if (mEntry[0] == '-')
        {
            mEntry.erase(0, 1);
        }
        else if (mEntry != "0")
        {
            mEntry.insert(0, "-");
        }
        refreshDisplay();
        return;
    }

    // Nothing actively being typed - flip whatever result/value is showing.
    mAccumulator = -mAccumulator;
    setVFD(formatNumber(mAccumulator));
}

void KVFloaterCalculator::onRandom()
{
    if (mEntryIsResult)
    {
        mEntry.clear();
        mEntryIsResult = false;
    }

    F32 r = ll_frand(); // [0, 1)
    mEntry = llformat("%.4f", r);
    refreshDisplay();
}

void KVFloaterCalculator::onSquare()
{
    if (!mEntry.empty())
    {
        F64 v = parseFloatOr(mEntry, 0.0);
        F64 result = v * v;

        if (std::isnan(result) || std::isinf(result) || std::fabs(result) > 1e15)
        {
            setVFD(std::isnan(result) ? kvtr("Err") : kvtr("Overflow"));
            resetAfterError();
            return;
        }

        mEntry = formatNumber(result);
        mEntryFromFunction = true;
        refreshDisplay();
        return;
    }

    if (!finishWithResult(mAccumulator * mAccumulator)) return;
    setVFD(formatNumber(mAccumulator));
}

void KVFloaterCalculator::onSquareRoot()
{
    if (!mEntry.empty())
    {
        F64 v = parseFloatOr(mEntry, 0.0);
        F64 result = std::sqrt(v);

        if (std::isnan(result) || std::isinf(result) || std::fabs(result) > 1e15)
        {
            setVFD(std::isnan(result) ? kvtr("Err") : kvtr("Overflow"));
            resetAfterError();
            return;
        }

        mEntry = formatNumber(result);
        mEntryFromFunction = true;
        refreshDisplay();
        return;
    }

    if (!finishWithResult(std::sqrt(mAccumulator))) return;
    setVFD(formatNumber(mAccumulator));
}

void KVFloaterCalculator::onCycleVfdColor()
{
    mVfdColorIndex = (mVfdColorIndex + 1) % VFD_COLOR_COUNT;
}

void KVFloaterCalculator::onShowRate()
{
    F32 rate = gSavedSettings.getF32("KVCalcRateUSD");
    if (rate <= 0.f) rate = 250.f;

    mEntry.clear();
    mPendingOp = 0;
    mEntryIsResult = true;
    setVFD(formatNumber(std::round((F64)rate * 100.0) / 100.0));
    mNote = sRateLive ? kvtr("L$ per US$ (live)") : kvtr("L$ per US$ (saved)");
}

void KVFloaterCalculator::onShowHundredLBreakdown()
{
    F32 rateUsd = gSavedSettings.getF32("KVCalcRateUSD");
    if (rateUsd <= 0.f) rateUsd = 250.f;
    F32 usdToEur = gSavedSettings.getF32("KVCalcUsdToEur");
    if (usdToEur <= 0.f) usdToEur = 0.92f;
    F32 usdToGbp = gSavedSettings.getF32("KVCalcUsdToGbp");
    if (usdToGbp <= 0.f) usdToGbp = 0.79f;

    F64 usd = 100.0 / (F64)rateUsd;
    F64 eur = usd * (F64)usdToEur;
    F64 gbp = usd * (F64)usdToGbp;

    mEntry.clear();
    mPendingOp = 0;
    mEntryIsResult = true;
    setVFD(llformat("$%.2f", usd));
    mNote = llformat("100 L$ = $%.2f   \xe2\x82\xac%.2f   \xc2\xa3%.2f", usd, eur, gbp);
}

void KVFloaterCalculator::onEquals()
{
    if (mPendingOp == 0) return;

    F64 val = parseFloatOr(mEntry, mAccumulator);
    const std::string expr = formatNumber(mAccumulator) + " " + opSymbol(mPendingOp) + " " + formatNumber(val);
    if (!applyPendingOp(val)) return;

    mPendingOp = 0;
    mEntry.clear();
    mEntryIsResult = true;
    setVFD(formatNumber(mAccumulator));
    mLastExpr = expr + " =";
    pushTape(expr, mAccumulator);
}

// +--------------------------------------------------------------------------+
// | KEYPAD API, TAPE, CONVERSIONS                                            |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] one conversion: b = a * factor, except the L$ pair whose factor is the live rate
    struct ConvDef
    {
        const char* a;
        const char* b;
        F64 factor;
        bool lindens;
    };

    const ConvDef CONVERSIONS[] =
    {
        { "L$",     "US$",     0.0,                     true  },
        { "m",      "ft",      3.280839895,             false },
        { "m",      KVTR_NOOP("regions wide"), 1.0 / 256.0,        false },  // a region is 256 m on a side
        { "m\xc2\xb2", KVTR_NOOP("regions"), 1.0 / 65536.0,        false },  // 256 x 256 m = 65,536 m2 of area
        { "m\xc2\xb2", "LI",   15000.0 / 65536.0,       false },  // land impact allowance of a standard region
        { "deg",    "rad",     F_PI / 180.0,            false },
        { "0-1",    "0-255",   255.0,                   false },  // colour channels
        { "m/s",    "km/h",    3.6,                     false },
        { "kg",     "lb",      2.2046226218,            false },
        { "s",      "min",     1.0 / 60.0,              false },
    };
    constexpr U32 CONVERSION_COUNT = (U32)(sizeof(CONVERSIONS) / sizeof(CONVERSIONS[0]));
    constexpr size_t TAPE_LIMIT = 100;
}

// [S24] the live rate when the feed has answered, the saved one otherwise, 250 if neither is usable
F32 KVFloaterCalculator::rateUsd()
{
    F32 rate = gSavedSettings.getF32("KVCalcRateUSD");
    return rate > 0.f ? rate : 250.f;
}

bool KVFloaterCalculator::rateIsLive()
{
    return sRateLive;
}

// [S24] the VFD palette, by index
LLColor4 KVFloaterCalculator::vfdColor(S32 index)
{
    return VFD_COLORS[((index % VFD_COLOR_COUNT) + VFD_COLOR_COUNT) % VFD_COLOR_COUNT];
}

// [S24] the pending expression while an operand is being typed, otherwise the one just finished
std::string KVFloaterCalculator::exprLine() const
{
    if (mPendingOp != 0)
    {
        std::string s = formatNumber(mAccumulator) + " " + opSymbol(mPendingOp);
        if (!mEntry.empty() && !mEntryIsResult)
        {
            s += " " + mEntry;
        }
        return s;
    }
    return mLastExpr;
}

void KVFloaterCalculator::resizeBy(S32 dh)
{
    const LLRect r = getRect();
    const S32 height = std::max(r.getHeight() + dh, 300);
    setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - height), true);
}

void KVFloaterCalculator::flashKey(const std::string& id)
{
    mFlashId = id;
    mFlashUntil = (F64)LLTimer::getElapsedSeconds() + 0.12;
}

bool KVFloaterCalculator::isKeyFlashing(const std::string& id) const
{
    return id == mFlashId && (F64)LLTimer::getElapsedSeconds() < mFlashUntil;
}

void KVFloaterCalculator::pushTape(const std::string& expr, F64 value)
{
    if (mTape.size() >= TAPE_LIMIT)
    {
        mTape.erase(mTape.begin());
    }
    TapeLine line;
    line.expr = expr;
    line.result = formatNumber(value);
    line.value = value;
    mTape.push_back(line);
}

// [S24] a tape line's result becomes the entry, still usable as an operand
void KVFloaterCalculator::useTapeLine(size_t index)
{
    if (index >= mTape.size()) return;
    mEntry = formatNumber(mTape[index].value);
    mEntryIsResult = false;
    mEntryFromFunction = true;
    mLastExpr.clear();
    mNote = kvtr("from tape");
    refreshDisplay();
}

void KVFloaterCalculator::clearTape()
{
    mTape.clear();
}

U32 KVFloaterCalculator::convCount()
{
    return CONVERSION_COUNT;
}

void KVFloaterCalculator::convLabels(U32 index, bool reverse, std::string& from, std::string& to)
{
    if (index >= CONVERSION_COUNT) return;
    from = reverse ? CONVERSIONS[index].b : CONVERSIONS[index].a;
    to = reverse ? CONVERSIONS[index].a : CONVERSIONS[index].b;
}

// [S24] converts the entry (or the last result when nothing is being typed) and leaves the answer as the entry
void KVFloaterCalculator::convert(U32 index, bool reverse)
{
    if (index >= CONVERSION_COUNT) return;
    const ConvDef& c = CONVERSIONS[index];

    const F64 factor = c.lindens ? 1.0 / (F64)rateUsd() : c.factor;
    const F64 v = parseFloatOr(mEntry, mAccumulator);
    const F64 r = reverse ? v / factor : v * factor;

    if (std::isnan(r) || std::isinf(r) || std::fabs(r) > 1e15)
    {
        setVFD(std::isnan(r) ? kvtr("Err") : kvtr("Overflow"));
        resetAfterError();
        return;
    }

    std::string from, to;
    convLabels(index, reverse, from, to);
    const bool money = (to == "US$");
    const std::string shown = money ? llformat("%.2f", r) : formatNumber(r);

    mPendingOp = 0;
    mLastExpr.clear();
    mEntry = formatNumber(r);
    mEntryIsResult = false;
    mEntryFromFunction = true;
    refreshDisplay();
    const std::string& from_shown = kvtr(from.c_str());
    const std::string& to_shown = kvtr(to.c_str());
    mNote = formatNumber(v) + " " + from_shown + " = " + shown + " " + to_shown;
    pushTape(formatNumber(v) + " " + from_shown + " \xe2\x86\x92 " + to_shown, r);
}

void KVFloaterCalculator::pressKey(const std::string& id)
{
    flashKey(id);
    mNote.clear();

    if (id.size() == 1 && id[0] >= '0' && id[0] <= '9') { onDigit(id); return; }
    if (id == ".")    { onPoint(); return; }
    if (id == "ac")   { onClear(); return; }
    if (id == "del")  { onBackspace(); return; }
    if (id == "+" || id == "-" || id == "*" || id == "/") { onOperator(id[0]); return; }
    if (id == "=")    { onEquals(); return; }
    if (id == "pct")  { onPercent(); return; }
    if (id == "rate") { onShowRate(); return; }
    if (id == "lind") { onShowHundredLBreakdown(); return; }
    if (id == "pi")   { onPi(); return; }
    if (id == "neg")  { onToggleSign(); return; }
    if (id == "rnd")  { onRandom(); return; }
    if (id == "sq")   { onSquare(); return; }
    if (id == "sqrt") { onSquareRoot(); return; }
    if (id == "disp") { onCycleVfdColor(); return; }
}

// [S24] the same keys from the keyboard, with the matching key lit
bool KVFloaterCalculator::handleUnicodeCharHere(llwchar c)
{
    if (c >= '0' && c <= '9') { pressKey(std::string(1, (char)c)); return true; }
    switch (c)
    {
        case '.': case ',': pressKey("."); return true;
        case '+': pressKey("+"); return true;
        case '-': pressKey("-"); return true;
        case '*': case 'x': case 'X': pressKey("*"); return true;
        case '/': pressKey("/"); return true;
        case '=': pressKey("="); return true;
        case '%': pressKey("pct"); return true;
        case 'c': case 'C': pressKey("ac"); return true;
        default: return false;
    }
}

bool KVFloaterCalculator::handleKeyHere(KEY key, MASK mask)
{
    if (mask != MASK_NONE) return false;
    if (key == KEY_RETURN) { pressKey("="); return true; }
    if (key == KEY_BACKSPACE) { pressKey("del"); return true; }
    return false;
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn keypad, display, conversion row and tape         |
// |                                                                          |
// | Same look as the statistics floater: dark glass, a cyan edge, keys       |
// | tinted by role. Every size comes from the fonts' line heights, and the   |
// | extra rows drop out in this order when the window is too short: the     |
// | conversion row, then the two function rows.                              |
// +--------------------------------------------------------------------------+

namespace
{
    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4 kAmber(1.f, 0.71f, 0.33f, 1.f);
    const LLColor4 kCyan(0.21f, 0.82f, 1.f, 1.f);

    enum KeyCat { CAT_NUM, CAT_OP, CAT_FN, CAT_AC, CAT_EQ };

    struct KeyDef
    {
        const char* id;
        const char* label;
        KeyCat cat;
        S32 span;
    };

    const KeyDef FN_ROW_1[] = { { "pct", "%", CAT_FN, 1 }, { "rate", "RATE", CAT_FN, 1 }, { "lind", "L$?", CAT_FN, 1 }, { "pi", "\xcf\x80", CAT_FN, 1 } };
    const KeyDef FN_ROW_2[] = { { "neg", "\xc2\xb1", CAT_FN, 1 }, { "rnd", "RND?", CAT_FN, 1 }, { "sq", "x\xc2\xb2", CAT_FN, 1 }, { "sqrt", "\xe2\x88\x9a", CAT_FN, 1 } };
    const KeyDef MAIN_ROWS[5][4] =
    {
        { { "ac", "AC", CAT_AC, 1 },  { "del", "DEL", CAT_NUM, 1 }, { "/", "\xc3\xb7", CAT_OP, 1 }, { "*", "\xc3\x97", CAT_OP, 1 } },
        { { "7", "7", CAT_NUM, 1 },   { "8", "8", CAT_NUM, 1 },     { "9", "9", CAT_NUM, 1 },       { "-", "-", CAT_OP, 1 } },
        { { "4", "4", CAT_NUM, 1 },   { "5", "5", CAT_NUM, 1 },     { "6", "6", CAT_NUM, 1 },       { "+", "+", CAT_OP, 1 } },
        { { "1", "1", CAT_NUM, 1 },   { "2", "2", CAT_NUM, 1 },     { "3", "3", CAT_NUM, 1 },       { "disp", "DISP", CAT_FN, 1 } },
        { { "0", "0", CAT_NUM, 2 },   { ".", ".", CAT_NUM, 1 },     { "=", "=", CAT_EQ, 1 },        { nullptr, nullptr, CAT_NUM, 0 } }
    };

    LLColor4 catColor(KeyCat c)
    {
        switch (c)
        {
        case CAT_OP: return LLColor4(0.357f, 0.643f, 1.f, 1.f);
        case CAT_FN: return LLColor4(0.247f, 0.839f, 0.769f, 1.f);
        case CAT_AC: return LLColor4(1.f, 0.706f, 0.329f, 1.f);
        case CAT_EQ: return LLColor4(0.208f, 0.82f, 1.f, 1.f);
        default:     return LLColor4(0.667f, 0.722f, 0.808f, 1.f);
        }
    }

    LLColor4 withAlpha(const LLColor4& c, F32 a) { return LLColor4(c.mV[0], c.mV[1], c.mV[2], a); }

    // the text cut to fit max_w pixels, ending in ".." when it had to be shortened
    std::string fitText(const DXFont* font, const std::string& str, S32 max_w)
    {
        if (max_w <= 0) { return std::string(); }
        if (font->getWidth(str) <= max_w) { return str; }
        std::string t = str;
        while (t.size() > 1)
        {
            t.pop_back();
            if (font->getWidth(t + "..") <= max_w) { return t + ".."; }
        }
        return std::string();
    }

    // an octagon with its corners cut, filled with a vertical gradient, as the key shape
    void chamferPoints(const LLRect& r, S32 c, F32 pts[8][2])
    {
        const F32 L = (F32)r.mLeft, R = (F32)r.mRight, T = (F32)r.mTop, B = (F32)r.mBottom, k = (F32)c;
        const F32 v[8][2] = { { L + k, T }, { R - k, T }, { R, T - k }, { R, B + k }, { R - k, B }, { L + k, B }, { L, B + k }, { L, T - k } };
        for (int i = 0; i < 8; ++i) { pts[i][0] = v[i][0]; pts[i][1] = v[i][1]; }
    }

    void fillChamfer(const LLRect& r, S32 c, const LLColor4& top, const LLColor4& bottom)
    {
        F32 p[8][2];
        chamferPoints(r, c, p);
        const F32 T = (F32)r.mTop, B = (F32)r.mBottom;
        auto col = [&](F32 y)
        {
            const F32 t = std::clamp((T - y) / std::max(1.f, T - B), 0.f, 1.f);
            return LLColor4(top.mV[0] + (bottom.mV[0] - top.mV[0]) * t, top.mV[1] + (bottom.mV[1] - top.mV[1]) * t,
                top.mV[2] + (bottom.mV[2] - top.mV[2]) * t, top.mV[3] + (bottom.mV[3] - top.mV[3]) * t);
        };
        const LLColor4 mid = col((T + B) * 0.5f);
        gDX.begin(DXRender::TRIANGLES);
        for (int i = 0; i < 8; ++i)
        {
            const int j = (i + 1) % 8;
            gDX.color4fv(mid.mV);
            gDX.vertex2f(((F32)r.mLeft + (F32)r.mRight) * 0.5f, (T + B) * 0.5f);
            const LLColor4 a = col(p[i][1]);
            gDX.color4fv(a.mV);
            gDX.vertex2f(p[i][0], p[i][1]);
            const LLColor4 b = col(p[j][1]);
            gDX.color4fv(b.mV);
            gDX.vertex2f(p[j][0], p[j][1]);
        }
        gDX.end();
    }

    void outlineChamfer(const LLRect& r, S32 c, const LLColor4& color)
    {
        F32 p[8][2];
        chamferPoints(r, c, p);
        gDX.begin(DXRender::LINE_STRIP);
        gDX.color4fv(color.mV);
        for (int i = 0; i <= 8; ++i) { gDX.vertex2f(p[i % 8][0], p[i % 8][1]); }
        gDX.end();
    }

    struct TextCmd
    {
        std::string text;
        DXFont* font;
        S32 x;
        S32 y;
        LLColor4 color;
        DXFont::HAlign halign;
        DXFont::VAlign valign;
    };
    typedef std::vector<TextCmd> TextList;

    void addText(TextList& list, const std::string& s, DXFont* font, S32 x, S32 y, const LLColor4& c,
        DXFont::HAlign h = DXFont::LEFT, DXFont::VAlign v = DXFont::TOP)
    {
        TextCmd t;
        t.text = s;
        t.font = font;
        t.x = x;
        t.y = y;
        t.color = c;
        t.halign = h;
        t.valign = v;
        list.push_back(std::move(t));
    }

    void flushText(TextList& list)
    {
        for (const TextCmd& t : list)
        {
            t.font->renderUTF8(t.text, 0, t.x, t.y, t.color, t.halign, t.valign);
        }
        list.clear();
    }

    enum HitKind { HIT_KEY, HIT_CONV, HIT_CONV_FLIP, HIT_TAPE_LINE, HIT_TAPE_CLEAR, HIT_TOGGLE_TAPE, HIT_TOGGLE_COMPACT, HIT_RATE };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        std::string id;
        S32 arg = 0;
    };

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 7;
}

class KVCalcView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVCalcView(const Params& p) : LLView(p) {}

private:
    void drawKey(const LLRect& r, const KeyDef& def, bool hover, bool lit, TextList& text);
    const Hit* hitAt(S32 x, S32 y) const;

    std::vector<Hit> mHits;
    TextList mText;
    TextList mConvText;
    TextList mTapeText;
    LLRect mConvArea;
    LLRect mTapeArea;
    S32 mConvScroll = 0;
    S32 mConvScrollMax = 0;
    S32 mConvContentW = 0;
    S32 mTapeScroll = 0;
    S32 mTapeScrollMax = 0;
    S32 mHiddenRowsH = 0;
    bool mRowsShown = true;
    S32 mTapeRowsH = 0;
    U32 mFlipMask = 0;      // conversions currently running b to a
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
};

static LLDefaultChildRegistry::Register<KVCalcView> r("kv_calc_view");

const Hit* KVCalcView::hitAt(S32 x, S32 y) const
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

// [S24] one key: tinted by role, lit under the pointer and for a moment after a press
void KVCalcView::drawKey(const LLRect& r, const KeyDef& def, bool hover, bool lit, TextList& text)
{
    const LLColor4 c = catColor(def.cat);
    LLRect rr = r;
    if (lit) { rr.translate(0, -1); }

    LLColor4 top, bottom, border, label;
    if (def.cat == CAT_EQ)
    {
        top = lit ? LLColor4(0.16f, 0.62f, 0.80f, 1.f) : LLColor4(0.29f, 0.855f, 1.f, 1.f);
        bottom = lit ? LLColor4(0.10f, 0.48f, 0.64f, 1.f) : LLColor4(0.12f, 0.71f, 0.90f, 1.f);
        border = LLColor4(0.48f, 0.90f, 1.f, 1.f);
        label = LLColor4(0.016f, 0.078f, 0.110f, 1.f);
    }
    else
    {
        const F32 a_top = lit ? 0.07f : (hover ? 0.30f : 0.18f);
        top = withAlpha(c, a_top);
        bottom = withAlpha(c, a_top * 0.42f);
        border = withAlpha(c, hover ? 0.85f : 0.38f);
        label = def.cat == CAT_NUM ? kText
            : LLColor4(c.mV[0] * 0.35f + kText.mV[0] * 0.65f, c.mV[1] * 0.35f + kText.mV[1] * 0.65f, c.mV[2] * 0.35f + kText.mV[2] * 0.65f, 1.f);
    }

    if (hover && def.cat != CAT_EQ)
    {
        // soft glow just outside the key
        fillChamfer(LLRect(rr.mLeft - 2, rr.mTop + 2, rr.mRight + 2, rr.mBottom - 2), 5, withAlpha(c, 0.10f), withAlpha(c, 0.10f));
    }
    fillChamfer(rr, 4, top, bottom);
    outlineChamfer(rr, 4, border);

    DXFont* font = (def.cat == CAT_NUM || def.cat == CAT_OP || def.cat == CAT_EQ) ? DXFont::getFontSansSerifBig() : DXFont::getFontSansSerif();
    addText(text, def.label, font, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, label, DXFont::HCENTER, DXFont::VCENTER);
}

// [S24] one frame: layout is recomputed from the view's size, the fonts and the two mode settings
void KVCalcView::draw()
{
    KVFloaterCalculator* calc = getParentByType<KVFloaterCalculator>();
    if (!calc)
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<bool> tape_pref(gSavedSettings, "KVCalcTapeOpen", false);
    static LLCachedControl<bool> compact_pref(gSavedSettings, "KVCalcCompact", false);
    const bool tape_open = tape_pref;
    const bool compact = compact_pref;

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();

    mHits.clear();
    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // the result line takes the largest of these that fits
    DXFont* const result_fonts[] = { DXFont::getFontSansSerifHuge(), DXFont::getFontSansSerifBig(), DXFont::getFontSansSerif(), sm };
    const S32 inner_w = W - 2 * kPad - 20;
    const std::string& result_text = calc->vfdText();
    DXFont* result_font = result_fonts[3];
    for (DXFont* f : result_fonts)
    {
        if (f->getWidth(result_text) <= inner_w) { result_font = f; break; }
    }
    const S32 result_h = DXFont::getFontSansSerifHuge()->getLineHeight() + 4;   // the row keeps the Huge height so the display does not jump

    // heights of the blocks above the keys
    const S32 toolbar_h = lh + 12;
    const S32 disp_h = 8 + (lh + 6) + (lh + 4) + result_h + (lh + 6) + 6;
    const S32 conv_h = (lh + 6) + 32;
    const S32 tape_h = tape_open ? 150 : 0;   // fixed: the window grows by this much when the tape opens

    auto key_height = [&](bool fn, bool conv)
    {
        const S32 rows = fn ? 7 : 5;
        S32 used = kPad + toolbar_h + kGap + disp_h + kGap + (conv ? conv_h + kGap : 0) + (tape_open ? tape_h + kGap : 0) + kPad;
        used += (rows - 1) * kGap + (fn ? 8 : 0);
        return (H - used) / rows;
    };
    bool show_fn = !compact;
    bool show_conv = !compact;
    S32 key_h = key_height(show_fn, show_conv);
    if (key_h < 30 && show_conv) { show_conv = false; key_h = key_height(show_fn, show_conv); }
    if (key_h < 30 && show_fn) { show_fn = false; key_h = key_height(show_fn, show_conv); }
    key_h = std::clamp(key_h, 26, 50);
    // what the conversion row and the two function rows add to the window height at this key size
    mHiddenRowsH = conv_h + kGap + 2 * (key_h + kGap) + 8;
    mTapeRowsH = 150 + kGap;
    mRowsShown = show_fn && show_conv;

    S32 y = H - kPad;

    // ---- toolbar: title, and the Compact and Tape switches
    {
        addText(mText, kvui::headTitle("S24 " + kvtr("Calculator")), bold, kPad, y - toolbar_h / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        S32 x = W - kPad;
        auto button = [&](const char* label, HitKind kind, bool on)
        {
            const S32 w = sm->getWidth(label) + 16;
            const LLRect r(x - w, y - 2, x, y - toolbar_h + 2);
            if (!kvui::plate(r, kCyan, true, false, false, on, false))
            {
                dx_rect_2d(r, on ? withAlpha(kCyan, 0.22f) : kvpalette::veil(0.05f), true);
                dx_rect_2d(r, on ? withAlpha(kCyan, 0.7f) : kvpalette::veil(0.14f), false);
            }
            addText(mText, label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
            Hit h;
            h.rect = r;
            h.kind = kind;
            mHits.push_back(h);
            x -= w + 5;
        };
        button(kvtr("Compact").c_str(), HIT_TOGGLE_COMPACT, compact);
        button(kvtr("Tape").c_str(), HIT_TOGGLE_TAPE, tape_open);
        y -= toolbar_h + kGap;
    }

    // ---- display
    {
        const LLRect box(kPad, y, W - kPad, y - disp_h);
        dx_rect_2d(box, kvui::glassFill(kGlass), true);
        dx_rect_2d(box, withAlpha(kCyan, 0.28f), false);
        const S32 x0 = box.mLeft + 10;
        const S32 x1 = box.mRight - 10;
        S32 ty = box.mTop - 8;

        // status row: the rate chip, and the pending operator on the right
        {
            const F32 rate = KVFloaterCalculator::rateUsd();
            const bool live = KVFloaterCalculator::rateIsLive();
            const std::string chip = llformat("L$ %.2f / US$", rate);
            const S32 dot = 10;
            const S32 w = sm->getWidth(chip) + 16 + dot;
            const LLRect r(x0, ty + 1, x0 + w, ty - lh - 3);
            dx_rect_2d(r, withAlpha(kAmber, 0.08f), true);
            dx_rect_2d(r, withAlpha(kAmber, 0.5f), false);
            // a filled dot when this session has the live rate, a hollow one for the saved rate
            const LLRect d(r.mLeft + 6, r.mTop - (r.getHeight() - 5) / 2, r.mLeft + 11, r.mTop - (r.getHeight() - 5) / 2 - 5);
            dx_rect_2d(d, live ? (kvpalette::light() ? kvpalette::tone(kvpalette::T_GOOD) : kGood) : withAlpha(kAmber, 0.8f), live);
            addText(mText, chip, sm, r.mLeft + 14 + 4, (r.mTop + r.mBottom) / 2, kAmber, DXFont::LEFT, DXFont::VCENTER);
            Hit h;
            h.rect = r;
            h.kind = HIT_RATE;
            mHits.push_back(h);

            if (calc->pendingOp() != 0)
            {
                const char op = calc->pendingOp();
                const std::string tag = op == '*' ? "\xc3\x97" : (op == '/' ? "\xc3\xb7" : std::string(1, op));
                addText(mText, tag, sm, x1, (r.mTop + r.mBottom) / 2, kCyan, DXFont::RIGHT, DXFont::VCENTER);
            }
        }
        ty -= lh + 6;

        // expression line
        addText(mText, fitText(sm, calc->exprLine(), inner_w), sm, x1, ty, kDim, DXFont::RIGHT);
        ty -= lh + 4;

        // result, with a soft glow made of faint copies around it
        const LLColor4 vfd = KVFloaterCalculator::vfdColor(calc->vfdColorIndex());
        const S32 ry = ty - (result_h - result_font->getLineHeight()) / 2;
        const LLColor4 glow = withAlpha(vfd, 0.20f);
        addText(mText, result_text, result_font, x1 - 1, ry, glow, DXFont::RIGHT);
        addText(mText, result_text, result_font, x1 + 1, ry, glow, DXFont::RIGHT);
        addText(mText, result_text, result_font, x1, ry - 1, glow, DXFont::RIGHT);
        addText(mText, result_text, result_font, x1, ry + 1, glow, DXFont::RIGHT);
        addText(mText, result_text, result_font, x1, ry, vfd, DXFont::RIGHT);
        ty -= result_h;

        addText(mText, fitText(sm, calc->noteText(), inner_w), sm, x1, ty, kvpalette::light() ? kvpalette::tone(kvpalette::T_GOOD) : kGood, DXFont::RIGHT);
        y -= disp_h + kGap;
    }

    // ---- conversion row
    mConvArea = LLRect();
    mConvContentW = 0;
    if (show_conv)
    {
        addText(mText, kvtr("SECOND LIFE CONVERSIONS"), sm, kPad + 2, y - 1, kMute);
        const S32 top = y - (lh + 6);
        const S32 chip_h = 30;
        mConvArea = LLRect(kPad, top, W - kPad, top - chip_h);

        // total width first, so the scroll position can be clamped
        std::vector<S32> widths;
        S32 total = 0;
        for (U32 i = 0; i < KVFloaterCalculator::convCount(); ++i)
        {
            std::string from, to;
            KVFloaterCalculator::convLabels(i, (mFlipMask >> i) & 1u, from, to);
            const S32 w = sm->getWidth(kvtr(from.c_str())) + sm->getWidth(kvtr(to.c_str())) + 22 + 20 + 24;
            widths.push_back(w);
            total += w + 6;
        }
        mConvContentW = total - 6;
        mConvScrollMax = std::max(0, mConvContentW - mConvArea.getWidth());
        mConvScroll = std::clamp(mConvScroll, 0, mConvScrollMax);
        if (mConvContentW > mConvArea.getWidth())
        {
            addText(mText, kvtr("scroll for more"), sm, W - kPad - 2, y - 1, kMute, DXFont::RIGHT);
        }

        LLLocalClipRect conv_clip(mConvArea);
        S32 x = mConvArea.mLeft - mConvScroll;
        for (U32 i = 0; i < KVFloaterCalculator::convCount(); ++i)
        {
            const S32 w = widths[i];
            const LLRect r(x, mConvArea.mTop - 1, x + w, mConvArea.mBottom + 1);
            const LLRect main_r(r.mLeft, r.mTop, r.mRight - 24, r.mBottom);
            const LLRect flip_r(r.mRight - 24, r.mTop, r.mRight, r.mBottom);
            const bool visible = r.mRight > mConvArea.mLeft && r.mLeft < mConvArea.mRight;
            if (visible)
            {
                const bool hover_main = mMouseInside && main_r.pointInRect(mMouseX, mMouseY) && mConvArea.pointInRect(mMouseX, mMouseY);
                const bool hover_flip = mMouseInside && flip_r.pointInRect(mMouseX, mMouseY) && mConvArea.pointInRect(mMouseX, mMouseY);
                fillChamfer(r, 4, withAlpha(kAmber, hover_main || hover_flip ? 0.26f : 0.14f), withAlpha(kAmber, 0.05f));
                outlineChamfer(r, 4, withAlpha(kAmber, hover_main || hover_flip ? 0.85f : 0.36f));
                dx_line_2d(flip_r.mLeft, r.mTop - 5, flip_r.mLeft, r.mBottom + 5, withAlpha(kAmber, 0.28f));
                if (hover_flip) { dx_rect_2d(LLRect(flip_r.mLeft + 1, flip_r.mTop - 2, flip_r.mRight - 2, flip_r.mBottom + 2), withAlpha(kAmber, 0.16f), true); }

                std::string from, to;
                KVFloaterCalculator::convLabels(i, (mFlipMask >> i) & 1u, from, to);
                const S32 mid_y = (r.mTop + r.mBottom) / 2;
                const S32 fw = sm->getWidth(kvtr(from.c_str()));
                addText(mConvText, kvtr(from.c_str()), sm, r.mLeft + 10, mid_y, kText, DXFont::LEFT, DXFont::VCENTER);
                // arrow from the first label to the second, drawn so it does not depend on a glyph
                const S32 ax = r.mLeft + 10 + fw + 5;
                dx_line_2d(ax, mid_y, ax + 12, mid_y, kAmber);
                dx_triangle_2d(ax + 13, mid_y, ax + 8, mid_y + 3, ax + 8, mid_y - 3, kAmber, true);
                addText(mConvText, kvtr(to.c_str()), sm, ax + 20, mid_y, kText, DXFont::LEFT, DXFont::VCENTER);
                // flip glyph: two opposed arrows
                const S32 fx = (flip_r.mLeft + flip_r.mRight) / 2;
                dx_line_2d(fx - 5, mid_y + 3, fx + 4, mid_y + 3, kAmber);
                dx_triangle_2d(fx + 6, mid_y + 3, fx + 2, mid_y + 6, fx + 2, mid_y, kAmber, true);
                dx_line_2d(fx - 4, mid_y - 3, fx + 5, mid_y - 3, kAmber);
                dx_triangle_2d(fx - 6, mid_y - 3, fx - 2, mid_y - 6, fx - 2, mid_y, kAmber, true);

                Hit hm;
                hm.rect = LLRect(std::max(main_r.mLeft, mConvArea.mLeft), main_r.mTop, std::min(main_r.mRight, mConvArea.mRight), main_r.mBottom);
                hm.kind = HIT_CONV;
                hm.arg = (S32)i;
                if (hm.rect.getWidth() > 0) { mHits.push_back(hm); }
                Hit hf;
                hf.rect = LLRect(std::max(flip_r.mLeft, mConvArea.mLeft), flip_r.mTop, std::min(flip_r.mRight, mConvArea.mRight), flip_r.mBottom);
                hf.kind = HIT_CONV_FLIP;
                hf.arg = (S32)i;
                if (hf.rect.getWidth() > 0) { mHits.push_back(hf); }
            }
            x += w + 6;
        }
        flushText(mConvText);
        y = mConvArea.mBottom - kGap;
    }

    // ---- keys
    const S32 kw = (W - 2 * kPad - 3 * kGap) / 4;
    auto key_row = [&](const KeyDef* defs, int n)
    {
        S32 x = kPad;
        for (int i = 0; i < n; ++i)
        {
            if (!defs[i].id || defs[i].span == 0) { break; }
            const S32 w = defs[i].span * kw + (defs[i].span - 1) * kGap;
            const LLRect r(x, y, x + w, y - key_h);
            const bool hover = mMouseInside && r.pointInRect(mMouseX, mMouseY);
            drawKey(r, defs[i], hover, calc->isKeyFlashing(defs[i].id), mText);
            Hit h;
            h.rect = r;
            h.kind = HIT_KEY;
            h.id = defs[i].id;
            mHits.push_back(h);
            x += w + kGap;
        }
        y -= key_h + kGap;
    };
    if (show_fn)
    {
        key_row(FN_ROW_1, 4);
        key_row(FN_ROW_2, 4);
        dx_line_2d(kPad, y + kGap / 2 - 1, W - kPad, y + kGap / 2 - 1, kvpalette::veil(0.08f));
        y -= 8;
    }
    for (int r = 0; r < 5; ++r) { key_row(MAIN_ROWS[r], 4); }

    // ---- tape, at the bottom
    mTapeArea = LLRect();
    if (tape_open)
    {
        const LLRect box(kPad, kPad + tape_h, W - kPad, kPad);
        dx_rect_2d(box, kvui::glassFill(kGlass), true);
        dx_rect_2d(box, withAlpha(kCyan, 0.22f), false);
        addText(mText, kvtr("TAPE"), sm, box.mLeft + 8, box.mTop - 5, kMute);
        {
            const S32 w = sm->getWidth(kvtr("Clear")) + 14;
            const LLRect r(box.mRight - 6 - w, box.mTop - 3, box.mRight - 6, box.mTop - lh - 7);
            dx_rect_2d(r, kvpalette::veil(0.05f), true);
            dx_rect_2d(r, kvpalette::veil(0.14f), false);
            addText(mText, kvtr("Clear"), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, kDim, DXFont::HCENTER, DXFont::VCENTER);
            Hit h;
            h.rect = r;
            h.kind = HIT_TAPE_CLEAR;
            mHits.push_back(h);
        }
        mTapeArea = LLRect(box.mLeft + 4, box.mTop - lh - 10, box.mRight - 4, box.mBottom + 4);
        const std::vector<KVFloaterCalculator::TapeLine>& tape = calc->tape();
        const S32 row_h = lh + 8;
        const S32 content_h = (S32)tape.size() * row_h;
        mTapeScrollMax = std::max(0, content_h - mTapeArea.getHeight());
        mTapeScroll = std::clamp(mTapeScroll, 0, mTapeScrollMax);

        LLLocalClipRect tape_clip(mTapeArea);
        if (tape.empty())
        {
            addText(mTapeText, kvtr("Finished calculations and conversions appear here"), sm, mTapeArea.mLeft + 4, mTapeArea.mTop - 4, kMute);
        }
        S32 ry = mTapeArea.mTop + mTapeScroll;
        for (size_t i = tape.size(); i-- > 0; )
        {
            const LLRect r(mTapeArea.mLeft, ry, mTapeArea.mRight, ry - row_h);
            ry -= row_h;
            if (r.mTop < mTapeArea.mBottom || r.mBottom > mTapeArea.mTop) { continue; }
            const bool hover = mMouseInside && r.pointInRect(mMouseX, mMouseY) && mTapeArea.pointInRect(mMouseX, mMouseY);
            if (hover) { dx_rect_2d(r, withAlpha(kCyan, 0.10f), true); }
            const std::string res = "= " + tape[i].result;
            const S32 rw = sm->getWidth(res);
            addText(mTapeText, fitText(sm, tape[i].expr, r.getWidth() - rw - 20), sm, r.mLeft + 6, (r.mTop + r.mBottom) / 2, hover ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
            addText(mTapeText, res, sm, r.mRight - 6, (r.mTop + r.mBottom) / 2, kCyan, DXFont::RIGHT, DXFont::VCENTER);
            Hit h;
            h.rect = LLRect(r.mLeft, std::min(r.mTop, mTapeArea.mTop), r.mRight, std::max(r.mBottom, mTapeArea.mBottom));
            h.kind = HIT_TAPE_LINE;
            h.arg = (S32)i;
            mHits.push_back(h);
        }
        flushText(mTapeText);
    }

    flushText(mText);
    LLView::draw();
}

// [S24] a click presses the key straight away, like a hardware calculator
bool KVCalcView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    KVFloaterCalculator* calc = getParentByType<KVFloaterCalculator>();
    const Hit* h = hitAt(x, y);
    if (!calc || !h)
    {
        return LLView::handleMouseDown(x, y, mask);
    }
    switch (h->kind)
    {
    case HIT_KEY:
        calc->pressKey(h->id);
        break;
    case HIT_RATE:
        calc->pressKey("rate");
        break;
    case HIT_CONV:
        calc->convert((U32)h->arg, (mFlipMask >> h->arg) & 1u);
        break;
    case HIT_CONV_FLIP:
        mFlipMask ^= (1u << h->arg);
        break;
    case HIT_TAPE_LINE:
        calc->useTapeLine((size_t)h->arg);
        break;
    case HIT_TAPE_CLEAR:
        calc->clearTape();
        mTapeScroll = 0;
        break;
    case HIT_TOGGLE_TAPE:
    {
        // the tape opens below the keypad: the window grows downward by its height and shrinks back on close
        const bool open = !gSavedSettings.getBOOL("KVCalcTapeOpen");
        gSavedSettings.setBOOL("KVCalcTapeOpen", open);
        calc->resizeBy(open ? mTapeRowsH : -mTapeRowsH);
        break;
    }
    case HIT_TOGGLE_COMPACT:
    {
        // compact hides the conversion and function rows: the window shrinks by what they took, and grows back
        const bool on = !gSavedSettings.getBOOL("KVCalcCompact");
        gSavedSettings.setBOOL("KVCalcCompact", on);
        if (!on || mRowsShown) { calc->resizeBy(on ? -mHiddenRowsH : mHiddenRowsH); }
        break;
    }
    }
    return true;
}

bool KVCalcView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVCalcView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// [S24] the wheel scrolls the conversion row sideways or the tape up and down, whichever the pointer is over
bool KVCalcView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mConvArea.getWidth() > 0 && mConvArea.pointInRect(x, y))
    {
        mConvScroll = std::clamp(mConvScroll + clicks * 48, 0, mConvScrollMax);
        return true;
    }
    if (mTapeArea.getWidth() > 0 && mTapeArea.pointInRect(x, y))
    {
        mTapeScroll = std::clamp(mTapeScroll + clicks * 32, 0, mTapeScrollMax);
        return true;
    }
    return false;
}
