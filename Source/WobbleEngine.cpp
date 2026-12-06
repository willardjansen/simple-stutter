/*
    Simple Stutter -- tempo-synced beat repeat and stutter for audio.
    Copyright (C) 2026 Willard Jansen

    This program is free software: you can redistribute it and/or modify it under the
    terms of the GNU Affero General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
    PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License along with
    this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "WobbleEngine.h"

namespace
{
    constexpr double maxLengthSeconds = 2.0;
    constexpr double fadeSeconds = 0.04;     // back to the live input once the tape is up to speed
    constexpr double attack = 0.15;          // share of the length spent sagging down
    constexpr double decay = 0.35;           // and coming back up to speed
    constexpr double wowHz = 4.3;            // the main waver
    constexpr double flutterHz = 7.1;        // a faster, smaller one on top
    constexpr double brightHz = 6000.0;      // the low-pass at the bottom of the dip
}

//==============================================================================
void WobbleEngine::prepare (int numChannels, double sampleRate)
{
    channels = juce::jlimit (1, maxChannels, numChannels);
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    // The lag never exceeds maxLag: past it the speed stays at 1. Retriggering again and
    // again would otherwise keep falling further behind.
    maxLag = rate * maxLengthSeconds * maxDrop;
    historySize = (int) std::ceil (maxLag) + 64;

    history.setSize (channels, historySize);
    fadeStep = 1.0 / juce::jmax (32.0, rate * fadeSeconds);
    reset();
}

void WobbleEngine::reset()
{
    history.clear();
    written = 0;
    state = State::idle;
    elapsed = 0;
    wetGain = 0.0;
    lowpass.fill (0.0f);
}

//==============================================================================
void WobbleEngine::trigger (double lengthSamples, float depth)
{
    if (state == State::idle)
    {
        // From dry the tape starts on the sample just written, so the start is the input
        // itself and needs no crossfade.
        readPos = (double) written;
        wetGain = 1.0;
    }

    const auto newLength = juce::jlimit (64.0, rate * maxLengthSeconds, lengthSamples);

    if (state == State::wobbling)
    {
        // Mid-wobble: carry on from the dip it is in now, so the pitch doesn't jump back
        // up. Pick the point in the new sag that has the same envelope.
        const auto e = juce::jlimit (0.0, 1.0, envelope());
        elapsed = (long long) (attack * std::acos (1.0 - 2.0 * e) / juce::MathConstants<double>::pi * newLength);
    }
    else
    {
        // From dry or while fading back, the tape stays where it is and fades back in.
        elapsed = 0;
        phaseA = random.nextDouble();
        phaseB = random.nextDouble();
    }

    length = newLength;
    amount = juce::jlimit (0.0f, 1.0f, depth);
    state = State::wobbling;
}

double WobbleEngine::envelope() const noexcept
{
    // Sags down, holds, then comes back up, each with a smooth half-cosine.
    const auto p = (double) elapsed / length;

    if (p >= 1.0)
        return 0.0;

    if (p < attack)
        return 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * p / attack);

    if (p > 1.0 - decay)
        return 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (p - (1.0 - decay)) / decay);

    return 1.0;
}

float WobbleEngine::read (int channel, double position) const noexcept
{
    // 4-point Hermite. At a whole-sample position it returns that sample exactly.
    const auto* d = history.getReadPointer (channel);
    const auto newest = written - 1;
    const auto oldest = juce::jmax (0LL, written - historySize);

    const auto i = (long long) std::floor (position);
    const auto t = (float) (position - (double) i);

    const auto at = [this, d, newest, oldest] (long long index)
    {
        return d[juce::jlimit (oldest, newest, index) % historySize];
    };

    const auto x0 = at (i - 1), x1 = at (i), x2 = at (i + 1), x3 = at (i + 2);

    const auto c1 = 0.5f * (x2 - x0);
    const auto c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const auto c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);

    return ((c3 * t + c2) * t + c1) * t + x1;
}

//==============================================================================
void WobbleEngine::process (float* const* data, int numChannels, int numSamples)
{
    const auto numCh = juce::jmin (numChannels, channels);

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
            history.setSample (ch, (int) (written % historySize), data[ch][i]);

        ++written;

        if (state == State::idle)
            continue;

        const auto env = state == State::wobbling ? envelope() : 0.0;
        const auto shape = env * (double) amount;

        // The waver: two sines summed into 0..1, so the dip moves between 55% and 100%
        // of its depth and the speed never goes above 1.
        const auto waver = 0.5 + 0.5 * (0.7 * std::sin (juce::MathConstants<double>::twoPi * phaseA)
                                         + 0.3 * std::sin (juce::MathConstants<double>::twoPi * phaseB));
        auto speed = 1.0 - maxDrop * shape * (0.55 + 0.45 * waver);

        // Tone: duller and a little saturated at the bottom of the dip.
        const auto cutoff = 20000.0 + (brightHz - 20000.0) * shape;
        const auto coeff = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (cutoff, rate * 0.45) / rate));
        const auto saturation = 0.5f * (float) shape;   // blends in with the dip, so none at its edges
        const auto mix = (float) wetGain;

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto dry = data[ch][i];
            auto y = read (ch, readPos);

            auto& lp = lowpass[(size_t) ch];

            if (shape > 0.0)
            {
                lp += coeff * (y - lp);
                y = lp + (std::tanh (lp) - lp) * saturation;
            }
            else
            {
                lp = y;   // untouched, so with no dip the tape is the input exactly
            }

            data[ch][i] = dry + (y - dry) * mix;
        }


        // The speed only falls, never rises past 1, so the read never passes the input.
        if ((double) written - 1.0 - readPos >= maxLag)
            speed = 1.0;

        readPos += speed;
        phaseA += wowHz / rate;
        phaseB += flutterHz / rate;
        ++elapsed;

        if (state == State::wobbling)
        {
            wetGain = juce::jmin (1.0, wetGain + fadeStep);

            if ((double) elapsed >= length)
                state = State::ending;
        }
        else if ((wetGain -= fadeStep) <= 0.0)
        {
            wetGain = 0.0;
            state = State::idle;
        }
    }
}
