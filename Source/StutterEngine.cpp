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

#include "StutterEngine.h"

namespace
{
    constexpr double minSliceSamples = 16.0;
    constexpr int minCrossfade = 32;          // release and declick never snap
    constexpr float maxPitchSemitones = 48.0f;
}

//==============================================================================
void StutterEngine::prepare (int numChannels, int maxSliceSamples)
{
    channels = juce::jlimit (1, maxChannels, numChannels);
    historySize = juce::jmax (64, maxSliceSamples + 1);

    history.setSize (channels, historySize);
    slice.setSize (channels, historySize);
    reset();
}

void StutterEngine::reset()
{
    history.clear();
    slice.clear();
    writePos = 0;
    captured = 0;
    capturing = false;
    state = State::idle;
    elapsed = 0;
    repeat = 0;
    declickPending = false;
    declickLength = 0;
    declickPos = 0;
    lastOut.fill (0.0f);
}

//==============================================================================
void StutterEngine::engage (int samplesBack, const Settings& s)
{
    // Coming from dry, the old output at the first new sample is the input itself, so a
    // seamless start (full gate) gets a zero offset and stays bit-exact.
    declickFromDry = state == State::idle;
    declickPending = true;
    declickLength = juce::jmax (minCrossfade, s.fadeSamples);
    declickPos = 0;   // the offsets themselves are taken at the first new sample

    repeat = 0;
    repeatStart = 0.0;
    repeatLength = juce::jlimit (minSliceSamples, (double) getMaxSliceSamples(), s.sliceSamples);
    repeatGain = 1.0f;
    repeatRate = 1.0;
    repeatReversed = false;

    samplesBack = juce::jlimit (0, juce::jmax (0, (int) repeatLength - 1), samplesBack);

    // The part of the slice that has already gone by comes from the history ring.
    for (int ch = 0; ch < channels; ++ch)
    {
        const auto* h = history.getReadPointer (ch);
        auto* d = slice.getWritePointer (ch);

        for (int k = 0; k < samplesBack; ++k)
            d[k] = h[(writePos - samplesBack + k + historySize) % historySize];
    }

    captured = samplesBack;
    capturing = true;
    elapsed = samplesBack;
    state = State::engaged;
}

void StutterEngine::release()
{
    if (state != State::engaged)
        return;

    state = State::releasing;
    releasePos = 0;
}

void StutterEngine::startRepeat (const Settings& s)
{
    repeatLength = juce::jlimit (minSliceSamples, (double) getMaxSliceSamples(), s.sliceSamples);
    repeatGain = std::pow (1.0f - juce::jlimit (0.0f, 1.0f, s.decay), (float) repeat);

    const auto semitones = juce::jlimit (-maxPitchSemitones, maxPitchSemitones, s.pitchSemitones * (float) repeat);
    repeatRate = std::pow (2.0, semitones / 12.0);

    repeatReversed = s.direction == Direction::reverse
                     || (s.direction == Direction::alternate && (repeat % 2) == 1);
}

float StutterEngine::readSlice (int channel, double position) const noexcept
{
    // 4-point Hermite. At a whole-sample position it returns that sample exactly.
    const auto* d = slice.getReadPointer (channel);
    const auto last = captured - 1;

    const auto i = (int) std::floor (position);
    const auto t = (float) (position - i);

    const auto at = [d, last] (int index) { return d[juce::jlimit (0, last, index)]; };

    const auto x0 = at (i - 1), x1 = at (i), x2 = at (i + 1), x3 = at (i + 2);

    const auto c1 = 0.5f * (x2 - x0);
    const auto c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const auto c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);

    return ((c3 * t + c2) * t + c1) * t + x1;
}

//==============================================================================
void StutterEngine::process (float* const* data, int numChannels, int numSamples, const Settings& s)
{
    const auto numCh = juce::jmin (numChannels, channels);
    const auto fade = (double) juce::jmax (0, s.fadeSamples);
    releaseLength = juce::jmax (minCrossfade, s.fadeSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
            history.setSample (ch, writePos, data[ch][i]);

        writePos = (writePos + 1) % historySize;

        if (state == State::idle)
        {
            for (int ch = 0; ch < numCh; ++ch)
                lastOut[(size_t) ch] = data[ch][i];

            continue;
        }

        while ((double) elapsed >= repeatStart + repeatLength)
        {
            repeatStart += repeatLength;
            ++repeat;
            capturing = false;
            startRepeat (s);
        }

        if (capturing && captured < historySize)
        {
            for (int ch = 0; ch < numCh; ++ch)
                slice.setSample (ch, captured, data[ch][i]);

            ++captured;
        }

        const auto offset = (double) elapsed - repeatStart;
        const auto gateLength = repeatLength * juce::jlimit (0.0f, 1.0f, s.gate);

        // Envelope and read position for this sample, shared by every channel.
        auto envelope = 0.0;
        auto position = 0.0;

        if (repeat == 0)
        {
            // The live first pass: no fade in (it carries straight on from the dry
            // signal), but a fade out at the gate so the jump to repeat 1 doesn't click.
            if (offset < gateLength)
                envelope = fade > 0.0 ? juce::jmin (1.0, (gateLength - offset) / fade) : 1.0;

            position = (double) elapsed;
        }
        else
        {
            // Plays the recording once at this repeat's rate, then stays silent.
            const auto length = (double) captured;
            const auto sounding = juce::jmin (gateLength, length / repeatRate);

            if (offset < sounding)
                envelope = fade > 0.0 ? juce::jmin (1.0, offset / fade, (sounding - offset) / fade) : 1.0;

            const auto p = offset * repeatRate;
            position = repeatReversed ? length - 1.0 - p : p;
            envelope *= repeatGain;
        }

        const auto releaseMix = state == State::releasing ? (float) releasePos / (float) releaseLength : 0.0f;

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto dry = data[ch][i];
            const auto wet = envelope > 0.0 ? readSlice (ch, position) * (float) envelope : 0.0f;

            auto y = s.mix ? (repeat == 0 ? dry : dry + wet) : wet;

            if (state == State::releasing)
                y += (dry - y) * releaseMix;   // exact when the two already agree

            if (declickPending)
                declickOffset[(size_t) ch] = (declickFromDry ? dry : lastOut[(size_t) ch]) - y;

            if (declickPos < declickLength)
                y += declickOffset[(size_t) ch] * (1.0f - (float) declickPos / (float) declickLength);

            data[ch][i] = y;
            lastOut[(size_t) ch] = y;
        }

        declickPending = false;

        if (declickPos < declickLength)
            ++declickPos;

        ++elapsed;

        if (state == State::releasing && ++releasePos >= releaseLength)
            state = State::idle;
    }
}
