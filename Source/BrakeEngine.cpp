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

#include "BrakeEngine.h"

namespace
{
    constexpr double minBrakeSamples = 16.0;
    constexpr int minCrossfade = 32;   // the end fade, release and declick never snap
}

//==============================================================================
void BrakeEngine::prepare (int numChannels, int maxBrakeSamples)
{
    channels = juce::jlimit (1, maxChannels, numChannels);
    maxLength = juce::jmax (64, maxBrakeSamples);

    // At a standstill the read position is half the length behind; the rest is margin
    // for the interpolator.
    historySize = maxLength / 2 + 64;

    history.setSize (channels, historySize);
    reset();
}

void BrakeEngine::reset()
{
    history.clear();
    written = 0;
    state = State::idle;
    elapsed = 0;
    declickPending = false;
    declickPos = fade;
    lastOut.fill (0.0f);
}

//==============================================================================
void BrakeEngine::engage (double lengthSamples, int fadeSamples)
{
    // From dry the first new sample is the input itself, so there is nothing to declick.
    declickFromDry = state == State::idle;
    declickPending = true;
    declickPos = 0;

    length = juce::jlimit (minBrakeSamples, (double) maxLength, lengthSamples);
    fade = juce::jmax (minCrossfade, fadeSamples);
    readPos = (double) written;   // the next sample to be written
    elapsed = 0;
    state = State::braking;
}

void BrakeEngine::release()
{
    if (state != State::braking)
        return;

    state = State::releasing;
    releasePos = 0;
}

float BrakeEngine::read (int channel, double position) const noexcept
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
void BrakeEngine::process (float* const* data, int numChannels, int numSamples)
{
    const auto numCh = juce::jmin (numChannels, channels);

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
            history.setSample (ch, (int) (written % historySize), data[ch][i]);

        ++written;

        if (state == State::idle)
        {
            for (int ch = 0; ch < numCh; ++ch)
                lastOut[(size_t) ch] = data[ch][i];

            continue;
        }

        // Speed falls in a straight line from 1 to 0; the last fade's worth fades out.
        const auto remaining = length - (double) elapsed;
        const auto gain = (float) juce::jlimit (0.0, 1.0, remaining / fade);
        const auto releaseMix = state == State::releasing ? (float) releasePos / (float) fade : 0.0f;

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto dry = data[ch][i];
            auto y = gain > 0.0f ? read (ch, readPos) * gain : 0.0f;

            if (state == State::releasing)
                y += (dry - y) * releaseMix;

            if (declickPending)
                declickOffset[(size_t) ch] = declickFromDry ? 0.0f : lastOut[(size_t) ch] - y;

            if (declickPos < fade)
                y += declickOffset[(size_t) ch] * (1.0f - (float) declickPos / (float) fade);

            data[ch][i] = y;
            lastOut[(size_t) ch] = y;
        }

        declickPending = false;

        if (declickPos < fade)
            ++declickPos;

        readPos += juce::jmax (0.0, 1.0 - (double) elapsed / length);
        ++elapsed;

        if (state == State::releasing && ++releasePos >= fade)
            state = State::idle;
    }
}
