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

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

//==============================================================================
/** A tape stop: slows whatever passes through it down to a standstill.

    Engaging starts reading the input at full speed from the sample just written, so the
    start is seamless and adds no latency. The speed then falls in a straight line to
    zero over the brake length, which is how a tape or turntable slows when the motor
    cuts. The read position only ever falls behind the input, never ahead of it, so it
    needs no look-ahead: at a standstill it has fallen half the brake length behind.

    The last stretch fades out so the frozen sample doesn't sit there as a click or an
    offset, and it stays silent until released. Releasing crossfades back to dry.

    Not thread-safe: everything runs on the audio thread. prepare() allocates; nothing
    else does.
*/
class BrakeEngine
{
public:
    static constexpr int maxChannels = 2;

    /** maxBrakeSamples bounds the brake length. */
    void prepare (int numChannels, int maxBrakeSamples);
    void reset();

    /** Starts slowing from the next sample processed. Engaging while still sounding
        restarts, with a short declick. */
    void engage (double lengthSamples, int fadeSamples);

    /** Crossfades back to the dry signal over the fade length. */
    void release();

    /** Straight back to dry with no crossfade, for when nobody is listening. */
    void stop() noexcept                      { state = State::idle; }

    bool isEngaged() const noexcept           { return state == State::braking; }
    bool isSounding() const noexcept          { return state != State::idle; }

    /** Engaged and slowed all the way to a standstill. */
    bool isStopped() const noexcept           { return state == State::braking && (double) elapsed >= length; }

    int getMaxBrakeSamples() const noexcept   { return maxLength; }

    void process (float* const* channels, int numChannels, int numSamples);

private:
    enum class State { idle, braking, releasing };

    float read (int channel, double position) const noexcept;

    int channels = 0;
    int maxLength = 1;
    int historySize = 1;

    juce::AudioBuffer<float> history;   // ring of the recent input
    long long written = 0;              // samples written so far; the newest is written - 1

    State state = State::idle;
    double length = 1.0;
    double readPos = 0.0;               // in written-sample time
    long long elapsed = 0;              // samples since engaging
    int fade = 32;

    int releasePos = 0;

    bool declickPending = false;
    bool declickFromDry = false;
    std::array<float, maxChannels> declickOffset {};
    int declickPos = 0;

    std::array<float, maxChannels> lastOut {};
};
