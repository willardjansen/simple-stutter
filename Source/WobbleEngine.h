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
    saturated, then comes back up to speed. The waver is not a steady LFO: its rates and
    a slow drift wander at random, as a worn transport does.

    Dirt adds the character of the playback Source for the same stretch: a "futz" band-pass
    with a small speaker's resonant bump, crunchy asymmetric saturation, hiss, ticks and
    brief dropouts, plus a VHS head-switching buzz or a wire recording's crackle. All the
    noise follows the level of the sound, so silence stays silent. The sound keeps playing
    throughout; unlike Brake it never stops.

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

    /** What the tape is played back on. Stored by index in projects: add only at the end. */
    enum Source { vhs = 0, camcorder, wire, numSources };

    void prepare (int numChannels, double sampleRate);
    void reset();

    /** Starts a wobble lasting lengthSamples. depth (how far it sags) and dirt (how much
        of the Source's character) are 0 to 1. */
    void trigger (double lengthSamples, float depth, float dirt, int source = vhs);

    /** Which way it bends, -1 to 1, and can change at any time, mid-wobble too: -1 sags
        down, 0 wavers around the true pitch, +1 jitters up. */
    void setBend (float bend) noexcept;

    /** Straight back to dry with no crossfade, for when nobody is listening. */
    void stop() noexcept                      { state = State::idle; }

    bool isSounding() const noexcept          { return state != State::idle; }
    bool isWobbling() const noexcept          { return state == State::wobbling; }

    void process (float* const* channels, int numChannels, int numSamples);

    /** One source's character at full Dirt. Public so the tests can read it. */
    struct Character
    {
        double lowCutHz, highCutHz;         // the futz band
        double bumpHz, bumpDb, bumpQ;       // the small speaker's resonance
        double crunch;                      // drive multiplier
        double hiss;                        // hiss multiplier
        double ticksPerSecond, tickHz, tickSize, tickDecaySeconds;
        double buzz;                        // VHS head-switching buzz
        double rumble;                      // motor rumble under the band
        double dropoutsPerSecond;
        double flutter;                     // extra flutter on top of the waver
    };

    static const Character& character (int source) noexcept;

private:
    enum class State { idle, wobbling, ending };

    /** A TPT state-variable filter (Zavalishin / Simper): stable under per-sample changes. */
    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;

        void clear() noexcept { ic1 = ic2 = 0.0f; }

        /** Returns band (v1) and low (v2); high is x - k * v1 - v2. */
        void tick (float x, float a1, float a2, float a3, float& v1, float& v2) noexcept
        {
            const auto v3 = x - ic2;
            v1 = a1 * ic1 + a2 * v3;
            v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
        }
    };

    struct Coeffs
    {
        float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.414f;
        void set (double hz, double q, double sampleRate) noexcept;
    };

    float read (int channel, double position) const noexcept;
    double envelope() const noexcept;
    void glideCharacter() noexcept;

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
    float dirtAmount = 0.0f;            // dirt, 0 to 1
    double readPos = 0.0;               // in written-sample time
    long long elapsed = 0;              // samples since triggering
    double wetGain = 0.0;               // crossfade from dry (0) to the tape (1)
    double fadeStep = 1.0;

    // The waver: wow and flutter whose rates wander, plus a slow random drift.
    double phaseA = 0.0, phaseB = 0.0;  // in cycles
    double wowRate = 4.3, wowTarget = 4.3;
    double flutterRate = 7.1, flutterTarget = 7.1;
    double drift = 0.0, driftTarget = 0.0;
    int rateLeft = 0, driftLeft = 0;
    juce::Random random { 0x5eed };   // fixed, so a render comes out the same every time

    // The source's character, gliding towards the chosen one so a change never steps.
    Character target {}, now {};
    bool characterSet = false;

    std::array<float, maxChannels> lowpass {};   // the dullness of the dip
    std::array<Svf, maxChannels> lowCut {}, highCutA {}, highCutB {}, bump {};
    std::array<float, maxChannels> hiss {};
    std::array<float, maxChannels> level {};    // follows the sound, to set the noise level
    double dropGain = 1.0;              // smoothed level during a dropout
    int dropLeft = 0;                   // samples left in the current dropout

    // Shared by both channels: a tick is one event on the tape, not one per side.
    double tickPhase = 0.0, tickEnv = 0.0, tickFreq = 1500.0, tickDecay = 0.99;
    double buzzPhase = 0.0;
    float rumble = 0.0f, rumble2 = 0.0f;

    double oldPos = 0.0;                // the head being faded out during a splice
    int spliceLeft = 0;

    double bendTarget = -1.0, bendNow = -1.0;
    double jitter = 0.0, jitterTarget = 0.0;
    int jitterLeft = 0;
};
