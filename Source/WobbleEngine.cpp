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
    constexpr double lowCutHz = 150.0;       // VHS: the lows a linear audio track never had
    constexpr double dropoutsPerSecond = 2.5;
    constexpr double dropoutSmoothSeconds = 0.003;
    constexpr float hissBelowSignal = 0.01f;  // hiss sits about 40 dB under the sound...
    constexpr float hissCeiling = 0.006f;     // ...but never above about -45 dB
    constexpr double maxRise = 0.12;          // the highest jitter at Bend +100%: about two semitones up
    constexpr double spliceSeconds = 0.05;    // how far back the tape jumps to find room to run fast
    constexpr double spliceFadeSeconds = 0.01;
    constexpr double bendSmoothSeconds = 0.02;
}

//==============================================================================
void WobbleEngine::prepare (int numChannels, double sampleRate)
{
    channels = juce::jlimit (1, maxChannels, numChannels);
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    // The lag never exceeds maxLag: past it the speed stays at 1. Retriggering again and
    // again would otherwise keep falling further behind.
    maxLag = rate * maxLengthSeconds * maxDrop;
    spliceJump = rate * spliceSeconds;
    spliceLength = juce::jmax (32, (int) (rate * spliceFadeSeconds));

    // Running fast during a splice's crossfade eats into the lag; keep enough that neither
    // head ever reaches the input.
    minLag = spliceLength * (maxRise + maxDrop) + 16.0;
    historySize = (int) std::ceil (maxLag + spliceLength * 2.0) + 64;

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
    lowcut.fill (0.0f);
    hiss.fill (0.0f);
    level.fill (0.0f);
    dropGain = 1.0;
    dropLeft = 0;
    spliceLeft = 0;
    bendNow = bendTarget;
    jitter = jitterTarget = 0.0;
    jitterLeft = 0;
}

void WobbleEngine::setBend (float bend) noexcept
{
    bendTarget = juce::jlimit (-1.0, 1.0, (double) bend);
}

//==============================================================================
void WobbleEngine::trigger (double lengthSamples, float depth, float dirt)
{
    if (state == State::idle)
    {
        // From dry the tape starts on the sample just written, so the start is the input
        // itself and needs no crossfade.
        readPos = (double) written;
        wetGain = 1.0;
        spliceLeft = 0;
        bendNow = bendTarget;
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
    dirtAmount = juce::jlimit (0.0f, 1.0f, dirt);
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

        // The waver: two sines summed into 0..1.
        const auto waver = 0.5 + 0.5 * (0.7 * std::sin (juce::MathConstants<double>::twoPi * phaseA)
                                         + 0.3 * std::sin (juce::MathConstants<double>::twoPi * phaseB));

        // Bend, smoothed so dragging it never steps: -1 sags down, 0 wavers around the true
        // pitch, +1 jitters up.
        bendNow += (bendTarget - bendNow) / juce::jmax (1.0, rate * bendSmoothSeconds);
        const auto down = juce::jmax (0.0, -bendNow);
        const auto up = juce::jmax (0.0, bendNow);
        const auto centre = 1.0 - std::abs (bendNow);

        // The jitter: a random level held for 40 to 100 ms, smoothed over 4 ms.
        if (up > 0.0)
        {
            if (--jitterLeft <= 0)
            {
                jitterTarget = random.nextDouble();
                jitterLeft = (int) (rate * (0.04 + 0.06 * random.nextDouble()));
            }

            jitter += (jitterTarget - jitter) / juce::jmax (1.0, rate * 0.004);
        }

        const auto sag = down * maxDrop * (0.55 + 0.45 * waver);
        const auto rise = up * maxRise * (0.4 + 0.6 * (0.3 * waver + 0.7 * jitter));
        const auto sway = centre * maxDrop * 0.6 * (2.0 * waver - 1.0);
        const auto speed = 1.0 + shape * (rise - sag + sway);

        // The tape only ever reads behind the input. Running fast eats into the lag, so when
        // it is nearly gone the tape splices back to find room; sagging too far behind
        // splices forward. Either way the jump is crossfaded.
        const auto lag = (double) written - 1.0 - readPos;

        if (spliceLeft == 0 && ((lag < minLag && speed > 1.0) || lag > maxLag))
        {
            oldPos = readPos;
            readPos += lag > maxLag ? spliceJump : -spliceJump;
            spliceLeft = spliceLength;
        }

        // Dirt: the VHS character, following the same envelope so it is absent at the edges.
        const auto dirt = env * (double) dirtAmount;

        // Tone: duller and a little saturated at the bottom of the dip, duller still with dirt.
        const auto dullness = juce::jmax (shape, 0.8 * dirt);
        const auto cutoff = 20000.0 + (brightHz - 20000.0) * dullness;
        const auto coeff = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (cutoff, rate * 0.45) / rate));
        const auto lowCutCoeff = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * lowCutHz / rate));
        const auto saturation = 0.5f * (float) shape;
        const auto crunch = (float) dirt;
        const auto drive = 1.0f + 5.0f * crunch;
        const auto bias = 0.15f * crunch;                 // asymmetric, like a tired tape head
        const auto biasOffset = std::tanh (drive * bias);
        const auto levelAttack = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));
        const auto levelRelease = (float) (1.0 - std::exp (-1.0 / (0.15 * rate)));
        const auto mix = (float) wetGain;

        // Dropouts: now and then the tape lifts off the head and the level dips for a moment.
        if (dirt > 0.0 && dropLeft == 0 && random.nextDouble() < dirt * dropoutsPerSecond / rate)
            dropLeft = (int) (rate * (0.005 + 0.025 * random.nextDouble()));

        const auto dropTarget = dropLeft > 0 ? 1.0 - 0.6 * dirt : 1.0;

        if (dropLeft > 0)
            --dropLeft;

        dropGain += (dropTarget - dropGain) / juce::jmax (1.0, rate * dropoutSmoothSeconds);

        if (std::abs (dropGain - 1.0) < 1.0e-5)
            dropGain = 1.0;

        const auto active = shape > 0.0 || dirt > 0.0 || dropGain < 1.0;

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto dry = data[ch][i];
            auto y = read (ch, readPos);

            if (spliceLeft > 0)
            {
                // Equal power: the two heads play different moments, so they don't add up.
                const auto t = (float) spliceLeft / (float) spliceLength;
                y = y * std::sin (juce::MathConstants<float>::halfPi * (1.0f - t))
                    + read (ch, oldPos) * std::sin (juce::MathConstants<float>::halfPi * t);
            }

            auto& lp = lowpass[(size_t) ch];
            auto& lc = lowcut[(size_t) ch];

            lc += lowCutCoeff * (y - lc);   // tracks the lows always, so cutting them never jumps

            if (active)
            {
                lp += coeff * (y - lp);
                y = lp - lc * crunch;
                y += (std::tanh (y) - y) * saturation;

                if (crunch > 0.0f)
                {
                    const auto crunched = (std::tanh (drive * (y + bias)) - biasOffset) / drive;
                    y += (crunched - y) * crunch;

                    // The hiss follows how loud the sound is, so soft passages get soft hiss.
                    auto& l = level[(size_t) ch];
                    const auto a = std::abs (y);
                    l += (a > l ? levelAttack : levelRelease) * (a - l);

                    auto& h = hiss[(size_t) ch];
                    h += 0.35f * (random.nextFloat() * 2.0f - 1.0f - h);
                    y += juce::jmin (hissCeiling, hissBelowSignal * l) * crunch * h;
                }

                y *= (float) dropGain;
            }
            else
            {
                lp = y;   // untouched, so with no dip and no dirt the tape is the input exactly
            }

            data[ch][i] = dry + (y - dry) * mix;
        }


        readPos += speed;

        if (spliceLeft > 0)
        {
            oldPos += speed;
            --spliceLeft;
        }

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
