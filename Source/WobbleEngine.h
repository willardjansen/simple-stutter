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
/** A one-shot tape wobble: an old VCR whose tape drags for a moment.

    Triggering plays the input back slightly slower for the wobble length, with the
    speed wavering, so the sound sags a little in pitch and warbles, a touch duller and
    saturated, then comes back up to speed. Dirt adds VHS character on top for the same
    stretch: a narrower band, crunchy asymmetric saturation, hiss and brief dropouts. The sound keeps playing throughout; unlike
    Brake it never stops.

    Bend turns it around: towards +1 it jitters up instead, the tape running fast.

    Like Brake it reads from a history of the input and only ever behind it, so it needs
    no look-ahead. Running fast eats into the lag, so when there is almost none left the
    tape splices back 50 ms with a 10 ms crossfade, as a real tape edit would; sagging
    too far behind splices forward. The lag is still there when the wobble ends, so it
    crossfades back to the live input. Triggering
    again while it sounds carries on from where the tape is, without a jump.

    Not thread-safe: everything runs on the audio thread. prepare() allocates; nothing
    else does.
*/
class WobbleEngine
{
public:
    static constexpr int maxChannels = 2;

    /** The deepest dip, at Depth 100%: about two semitones down. */
    static constexpr double maxDrop = 0.11;

    void prepare (int numChannels, double sampleRate);
    void reset();

    /** Starts a wobble lasting lengthSamples. depth (how far it sags) and dirt (how much
        VHS character: narrow band, crunch, hiss, dropouts) are 0 to 1. */
    void trigger (double lengthSamples, float depth, float dirt);

    /** Which way it bends, -1 to 1, and can change at any time, mid-wobble too: -1 sags
        down, 0 wavers around the true pitch, +1 jitters up. */
    void setBend (float bend) noexcept;

    /** Straight back to dry with no crossfade, for when nobody is listening. */
    void stop() noexcept                      { state = State::idle; }

    bool isSounding() const noexcept          { return state != State::idle; }
    bool isWobbling() const noexcept          { return state == State::wobbling; }

    void process (float* const* channels, int numChannels, int numSamples);

private:
    enum class State { idle, wobbling, ending };

    float read (int channel, double position) const noexcept;
    double envelope() const noexcept;

    int channels = 0;
    double rate = 48000.0;
    int historySize = 1;
    double maxLag = 1.0;
    double minLag = 16.0;
    double spliceJump = 2400.0;
    int spliceLength = 480;

    juce::AudioBuffer<float> history;   // ring of the recent input
    long long written = 0;              // samples written so far; the newest is written - 1

    State state = State::idle;
    double length = 1.0;
    float amount = 0.0f;                // depth, 0 to 1
    float dirtAmount = 0.0f;            // VHS dirt, 0 to 1
    double readPos = 0.0;               // in written-sample time
    long long elapsed = 0;              // samples since triggering
    double wetGain = 0.0;               // crossfade from dry (0) to the tape (1)
    double fadeStep = 1.0;

    double phaseA = 0.0, phaseB = 0.0;  // the two wobble oscillators, in cycles
    juce::Random random { 0x5eed };   // fixed, so a render comes out the same every time

    std::array<float, maxChannels> lowpass {};
    std::array<float, maxChannels> lowcut {};   // a low-pass at 150 Hz, subtracted to cut the lows
    std::array<float, maxChannels> hiss {};
    std::array<float, maxChannels> level {};    // follows the sound, to set the hiss level
    double dropGain = 1.0;              // smoothed level during a dropout
    int dropLeft = 0;                   // samples left in the current dropout

    double oldPos = 0.0;                // the head being faded out during a splice
    int spliceLeft = 0;

    double bendTarget = -1.0, bendNow = -1.0;
    double jitter = 0.0, jitterTarget = 0.0;
    int jitterLeft = 0;
};
