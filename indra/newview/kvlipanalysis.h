/**
 * @file kvlipanalysis.h
 * @brief Turns stereo sound into mouth shapes for KVLipSync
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

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

// +-------------------------------------------------------------------------+
// | KVLipAnalysis - every 10 ms, the last 21 ms of sound become a mouth     |
// | shape. Standard C++ only, one thread.                                   |
// |                                                                         |
// | Isolation keeps the range speech sits in and discounts whatever differs |
// | between left and right, leaving what is mixed in the middle. The vowel  |
// | is judged from two resonances: the first for the jaw (low for "ee" and |
// | "oo", high for "ah"), the second for the lips (high for "ee", low for  |
// | "oo").                                                                 |
// +-------------------------------------------------------------------------+
class KVLipAnalysis
{
public:
    struct Shape
    {
        float level = 0.f;      // how loud, against the loudest of the last few seconds
        float open = 0.f;       // "ah": how much further the jaw drops than for "ee" or "oo"
        float round = 0.f;      // "oo", "oh"
        float spread = 0.f;     // "ee"
        float hiss = 0.f;       // "s", "sh": teeth nearly together
        float closed = 0.f;     // "m", "b", "p": lips shut
        float tuck = 0.f;       // "f", "v": lower lip to the upper teeth
    };

    static constexpr int RATE = 48000;
    static constexpr int SIZE = 1024;
    static constexpr int HOP = 480;
    static constexpr int BAND = 128;    // bins up to 6 kHz
    static constexpr int ORDER = 14;

    // interleaved left and right; isolation is 0 to 1. True when a new shape is ready.
    bool push(const float* stereo, size_t frames, float isolation)
    {
        bool fresh = false;
        for (size_t i = 0; i < frames; ++i)
        {
            mLeft[mAt] = stereo[i * 2];
            mRight[mAt] = stereo[i * 2 + 1];
            mAt = (mAt + 1) % SIZE;
            if (++mPending >= HOP)
            {
                mPending = 0;
                analyse(std::clamp(isolation, 0.f, 1.f));
                fresh = true;
            }
        }
        return fresh;
    }

    const Shape& shape() const { return mShape; }

    void reset() { *this = KVLipAnalysis(); }

private:
    typedef std::complex<float> cpx;

    static void transform(cpx* x)
    {
        for (int i = 1, j = 0; i < SIZE; ++i)
        {
            int bit = SIZE >> 1;
            for (; j & bit; bit >>= 1) { j ^= bit; }
            j ^= bit;
            if (i < j) { std::swap(x[i], x[j]); }
        }
        for (int len = 2; len <= SIZE; len <<= 1)
        {
            const float angle = -6.28318531f / (float)len;
            const cpx step(std::cos(angle), std::sin(angle));
            for (int i = 0; i < SIZE; i += len)
            {
                cpx w(1.f, 0.f);
                for (int k = 0; k < len / 2; ++k)
                {
                    const cpx u = x[i + k];
                    const cpx v = x[i + k + len / 2] * w;
                    x[i + k] = u + v;
                    x[i + k + len / 2] = u - v;
                    w *= step;
                }
            }
        }
    }

    static float unit(float v) { return std::clamp(v, 0.f, 1.f); }

    // Linear prediction: the smooth outline of the spectrum up to 6 kHz, whose peaks are the resonances of the mouth
    // whatever the pitch. Leaves the values alone when the outline has no such peak.
    static void resonances(const float* power, float& first, float& second)
    {
        double r[ORDER + 1] = {};
        for (int lag = 0; lag <= ORDER; ++lag)
        {
            for (int bin = 1; bin < BAND; ++bin) { r[lag] += power[bin] * std::cos(3.14159265358979 * bin * lag / BAND); }
        }
        if (r[0] <= 0.0) { return; }
        r[0] *= 1.0001;

        double a[ORDER + 1] = { 1.0 };
        double error = r[0];
        for (int i = 1; i <= ORDER; ++i)
        {   // Levinson-Durbin
            double k = r[i];
            for (int j = 1; j < i; ++j) { k += a[j] * r[i - j]; }
            k = -k / error;
            for (int j = 1; j <= i / 2; ++j)
            {
                const double low = a[j], high = a[i - j];
                a[j] = low + k * high;
                a[i - j] = high + k * low;
            }
            a[i] = k;
            error *= 1.0 - k * k;
            if (error <= 0.0) { return; }
        }

        double before = 0.0, last = 0.0;
        bool have_first = false;
        for (int hz = 150; hz <= 3600; hz += 25)
        {
            const std::complex<double> step = std::polar(1.0, -3.14159265358979 * hz / (BAND * RATE / SIZE));
            std::complex<double> z(1.0, 0.0), sum(0.0, 0.0);
            for (int j = 0; j <= ORDER; ++j, z *= step) { sum += a[j] * z; }
            const double here = 1.0 / (std::norm(sum) + 1e-30);
            if (hz >= 200 && last > before && last >= here)
            {
                const float peak = (float)(hz - 25);
                if (!have_first && peak <= 1100.f) { first = peak; have_first = true; }
                else if (peak >= 700.f && (!have_first || peak > first)) { second = peak; return; }
            }
            before = last;
            last = here;
        }
    }

    // Consonants are told by how the sound changes: the lips shutting for "b" and "p" leave a short gap, "m" hums on
    // with next to nothing above 600 Hz, and "f" is a hiss far fainter than "s".
    void consonants(float db, float body, float treble)
    {
        mRecent = std::max(db, mRecent - 0.15f);
        mFloor = std::max(std::min(db, mFloor + 0.05f), -90.f);     // steady noise in the room
        const bool above_room = db > mFloor + 12.f;

        const bool gap = mRecent > -45.f && db < mRecent - 18.f;
        mGap = gap ? mGap + 1 : 0;
        // a held or fading "oo" or "ee" measures much the same, so a hum only starts straight after an open vowel
        mSinceOpen = above_room && body > 0.2f ? 0 : mSinceOpen + 1;
        const bool hum = (mHum > 0 || mSinceOpen <= 25) && above_room && db > -55.f && body < 0.15f && treble < 0.06f && db < mRecent - 4.f;
        mHum = hum ? mHum + 1 : 0;
        const bool noise = treble > 0.35f && body > 0.5f;
        const bool stop = mGap > 0 && mGap <= 14 && !(noise && above_room);     // a longer gap is a pause

        if (noise && db > mPeak - 14.f) { mSibilant = 0; } else { ++mSibilant; }
        const bool faint = noise && above_room && db > -60.f && db < mPeak - 16.f && db > mPeak - 42.f;
        mFaint = faint && mSibilant > 12 ? mFaint + 1 : 0;          // not the tail of an "s"

        // a gap may as well be "t" or "k", which leave the lips parted, so it only mostly shuts them
        mClosed = std::max(mHum >= 2 ? 1.f : stop ? 0.7f : 0.f, mClosed - 0.34f);
        mTuck = mFaint >= 3 ? 1.f : std::max(mTuck - 0.25f, 0.f);
        if (mTuck >= 1.f) { mClosed = 0.f; }
        mShape.closed = mClosed;
        mShape.tuck = mTuck;
    }

    // the middle of the last five estimates, so that one stray reading never reaches the face
    float steady(float (&history)[5], float now)
    {
        for (int i = 4; i > 0; --i) { history[i] = history[i - 1]; }
        history[0] = now;
        float sorted[5];
        std::copy(history, history + 5, sorted);
        std::sort(sorted, sorted + 5);
        return sorted[2];
    }

    void analyse(float isolation)
    {
        cpx left[SIZE], right[SIZE];
        float window_power = 0.f;
        for (int i = 0; i < SIZE; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos(6.28318531f * (float)i / (float)(SIZE - 1));
            window_power += w * w;
            left[i] = mLeft[(mAt + i) % SIZE] * w;
            right[i] = mRight[(mAt + i) % SIZE] * w;
        }
        transform(left);
        transform(right);

        const float norm = 2.f / ((float)SIZE * window_power);  // the bins then add up to mean square
        float voice = 0.f, speaking = 1e-12f, hiss = 0.f, body = 0.f, treble = 0.f, total = 1e-12f;
        float emphasised[BAND] = {};
        for (int bin = 1; bin < SIZE / 2; ++bin)
        {
            const float hz = (float)bin * (float)RATE / (float)SIZE;
            if (hz > 8000.f) { break; }
            const float mid = std::norm((left[bin] + right[bin]) * 0.5f);
            const float side = std::norm((left[bin] - right[bin]) * 0.5f);
            const float power = std::max(mid - isolation * side, 0.f) * norm;
            const bool speech = hz >= 200.f && hz <= 3500.f;

            voice += speech ? power : power * (1.f - isolation);
            if (speech) { speaking += power; }
            if (speech && hz >= 600.f) { body += power; }
            if (hz >= 200.f) { total += power; }
            if (hz >= 1500.f) { treble += power; }
            if (hz >= 4000.f) { hiss += power; }
            if (bin < BAND)
            {   // treble lifted, to undo the natural fall of a voice
                emphasised[bin] = power * (1.9409f - 1.94f * std::cos(6.28318531f * (float)bin / (float)SIZE));
            }
        }

        const float db = 10.f * std::log10(voice + 1e-12f);
        mPeak = std::max({ db, mPeak - 0.06f, -40.f });     // falls 6 dB a second
        mShape = Shape();
        consonants(db, body / speaking, treble / total);
        if (db < -55.f) { return; }

        mShape.level = unit((db - (mPeak - 28.f)) / 28.f);
        float first = 500.f, second = 1400.f;
        resonances(emphasised, first, second);
        first = steady(mFirst, first);
        second = steady(mSecond, second);
        const float open = unit((first - 320.f) / 400.f);
        const float present = unit(2.f * speaking / (voice + 1e-12f));      // bass alone has no vowel to shape
        mShape.hiss = unit((hiss / speaking - 0.6f) / 1.4f);
        const float voiced = present * (1.f - mShape.hiss);
        mShape.open = open * voiced;
        mShape.spread = std::max(unit((second - 1500.f) / 600.f) * (1.f - 0.6f * open) * voiced, 0.5f * mShape.hiss);
        mShape.round = unit((1400.f - second) / 450.f) * (1.f - open) * voiced;
    }

    float mLeft[SIZE] = {};
    float mRight[SIZE] = {};
    int mAt = 0;
    int mPending = 0;
    float mPeak = -40.f;
    float mFirst[5] = { 500.f, 500.f, 500.f, 500.f, 500.f };
    float mSecond[5] = { 1400.f, 1400.f, 1400.f, 1400.f, 1400.f };
    float mRecent = -90.f;
    float mFloor = -90.f;
    float mClosed = 0.f;
    float mTuck = 0.f;
    int mGap = 0;
    int mHum = 0;
    int mSinceOpen = 100;
    int mFaint = 0;
    int mSibilant = 100;
    Shape mShape;
};
