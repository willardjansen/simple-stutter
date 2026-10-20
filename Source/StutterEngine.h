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
/** Captures a slice of the incoming audio and repeats it.

    Engaging starts a slice. Its first pass (repeat 0) is the live input, recorded as it
    plays, so engaging is seamless and needs no latency. From repeat 1 on, the recording
    is played back. A slice may start in the past (samplesBack): the input since then has
    already been heard, and it is exactly what repeat 0 would have played, so snapping a
    late trigger back onto the grid line it missed costs nothing.

    Each repeat lasts Settings::sliceSamples, read at every repeat boundary, so changing
    the grid while repeating takes effect from the next repeat and keeps the rhythm. A
    repeat plays the recording once, at its pitch-shifted rate, within the gate; after
    that it is silent until the next repeat.

    Not thread-safe: everything runs on the audio thread. prepare() allocates; nothing
    else does.
*/
class StutterEngine
{
public:
    static constexpr int maxChannels = 2;

    enum class Direction { forward, reverse, alternate };

    struct Settings
    {
        double sliceSamples = 6000.0;   ///< length of one repeat
        float gate = 1.0f;              ///< share of each repeat that sounds, 0..1
        float decay = 0.0f;             ///< level lost per repeat, 0..1
        float pitchSemitones = 0.0f;    ///< pitch change per repeat
        Direction direction = Direction::forward;
        bool mix = false;               ///< dry keeps playing under the repeats
        int fadeSamples = 144;          ///< fade at each repeat's edges, and the release crossfade
    };

    /** maxSliceSamples bounds both a slice and how far back one can start. */
    void prepare (int numChannels, int maxSliceSamples);
    void reset();

    /** Starts a new slice that began samplesBack samples before the next one processed.
        Engaging while already sounding restarts, with a short declick. */
    void engage (int samplesBack, const Settings&);

    /** Crossfades back to the dry signal over the fade length. */
    void release();

    /** Goes straight back to dry with no crossfade, keeping the recorded history. For
        when the output isn't being heard anyway, such as while bypassed. */
    void stop() noexcept                      { state = State::idle; }

    /** Engaged and not released. */
    bool isEngaged() const noexcept           { return state == State::engaged; }

    /** Anything other than dry is coming out (engaged, or still crossfading out). */
    bool isSounding() const noexcept          { return state != State::idle; }

    /** Which pass of the slice is playing: 0 is the live first pass. */
    int getRepeat() const noexcept            { return repeat; }

    int getMaxSliceSamples() const noexcept   { return historySize - 1; }

    /** Processes in place. Settings are read per sample for levels and at repeat
        boundaries for the slice length. */
    void process (float* const* channels, int numChannels, int numSamples, const Settings&);

private:
    enum class State { idle, engaged, releasing };

    float readSlice (int channel, double position) const noexcept;
    void startRepeat (const Settings&);

    int channels = 0;
    int historySize = 1;

    juce::AudioBuffer<float> history;   // ring of the recent input
    int writePos = 0;

    juce::AudioBuffer<float> slice;     // the recording being repeated
    int captured = 0;                   // samples of it filled so far
    bool capturing = false;             // still in repeat 0

    State state = State::idle;
    long long elapsed = 0;              // samples since the slice began
    double repeatStart = 0.0;           // where the current repeat began, in elapsed time
    double repeatLength = 0.0;
    int repeat = 0;
    float repeatGain = 1.0f;
    double repeatRate = 1.0;
    bool repeatReversed = false;

    int releaseLength = 0;
    int releasePos = 0;

    // On a restart, the jump from the old output to the new one is spread over the fade.
    bool declickPending = false;
    bool declickFromDry = false;
    std::array<float, maxChannels> declickOffset {};
    int declickLength = 0;
    int declickPos = 0;

    std::array<float, maxChannels> lastOut {};
};
