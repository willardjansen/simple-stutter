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

#include "BrakeEngine.h"
#include "WobbleEngine.h"
#include "StutterEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <limits>

//==============================================================================
/** A tempo-synced beat repeat for audio, in the spirit of Ableton's Beat Repeat.

    Four things can start a stutter, and it runs while any of them holds:
    - the Repeat parameter (draw it as automation),
    - Auto: a window at a set place in every interval, with a chance,
    - MIDI notes from C3 up, each picking a grid (hold to stutter),
    - the pads in the editor.

    A note or pad picks the grid while it's held; otherwise the Grid parameter does.

    Brake (the parameter, the BRAKE button or note B3) slows whatever comes out to a
    standstill, stutter included, and holds it there until let go.

    Wobble (the parameter, the WOBBLE button or note C4) makes the tape drag for a
    moment: everything sags slightly in pitch and warbles for the Wobble time, then
    comes back, with Dirt adding VHS character. It fires once per press and plays out
    its length.
*/
class SimpleStutterAudioProcessor final : public juce::AudioProcessor
{
public:
    static constexpr double maxSliceSeconds = 8.0;   // one 4/4 bar at 30 BPM
    static constexpr int firstTriggerNote = 60;       // C3 in Cubase and Live
    static constexpr int brakeNote = 71;              // B3, just above the grid notes
    static constexpr int wobbleNote = 72;             // C4, just above the brake

    static juce::StringArray getGridNames();
    static double quartersForGrid (int gridIndex, double barQuarters) noexcept;
    static juce::StringArray getIntervalNames();
    static double quartersForInterval (int intervalIndex) noexcept;
    static juce::StringArray getBrakeTimeNames();
    static double quartersForBrakeTime (int index, double barQuarters) noexcept;
    static juce::StringArray getWobbleTimeNames();
    static double secondsForWobbleTime (int index) noexcept;
    static juce::StringArray getWobbleSourceNames();
    static constexpr int numGrids = 11;               // getGridNames().size()

    //==============================================================================
    SimpleStutterAudioProcessor();
    ~SimpleStutterAudioProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                            { return true; }

    const juce::String getName() const override                { return JucePlugin_Name; }

    // MIDI in gives the plug-in an event input, so hosts offer it as a destination
    // for a MIDI track's output. Notes trigger; nothing is passed on.
    bool acceptsMidi() const override                          { return true; }
    bool producesMidi() const override                         { return false; }
    bool isMidiEffect() const override                         { return false; }
    double getTailLengthSeconds() const override               { return 0.0; }

    int getNumPrograms() override                              { return 1; }
    int getCurrentProgram() override                           { return 0; }
    void setCurrentProgram (int) override                      {}
    const juce::String getProgramName (int) override           { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    /** The editor's pads: a grid index while one is held, -1 when none is. */
    void setPad (int gridIndex) noexcept      { pad.store (gridIndex); }

    struct Status
    {
        bool sounding = false;
        int repeat = 0;
        int gridIndex = 0;    // the grid in use, which a note or pad may be overriding
        bool braking = false;   // the brake is held
        bool stopped = false;   // and has slowed all the way down
        bool wobbling = false;  // a wobble is playing out
        bool playing = false;
    };

    Status getStatus() const noexcept;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    struct Transport
    {
        bool playing = false;
        double ppq = 0.0;
        double samplesPerQuarter = 24000.0;
        double barQuarters = 4.0;
        double barStart = 0.0;
    };

    /** An Auto window opening or closing inside the block. */
    struct Edge
    {
        int sample = 0;
        bool opens = false;
        long long window = 0;
    };

    int activeGrid() const noexcept;
    StutterEngine::Settings makeSettings (const Transport&) const;
    int samplesSinceGridLine (const Transport&, int sampleInBlock) const;
    int findEdges (const Transport&, int numSamples, std::array<Edge, 16>&) const;
    void noteOn (int note);
    void noteOff (int note);
    void updateTrigger (const Transport&, int sampleInBlock, bool exact);
    void updateBrake (const Transport&);
    void triggerWobble();

    //==============================================================================
    std::atomic<float>* repeatParam    = nullptr;
    std::atomic<float>* gridParam      = nullptr;
    std::atomic<float>* gateParam      = nullptr;
    std::atomic<float>* tailParam      = nullptr;
    std::atomic<float>* pitchParam     = nullptr;
    std::atomic<float>* directionParam = nullptr;
    std::atomic<float>* mixParam       = nullptr;
    std::atomic<float>* fadeParam      = nullptr;
    std::atomic<float>* quantizeParam  = nullptr;
    std::atomic<float>* autoParam      = nullptr;
    std::atomic<float>* intervalParam  = nullptr;
    std::atomic<float>* offsetParam    = nullptr;
    std::atomic<float>* lengthParam    = nullptr;
    std::atomic<float>* chanceParam    = nullptr;
    std::atomic<float>* brakeParam     = nullptr;
    std::atomic<float>* brakeTimeParam = nullptr;
    std::atomic<float>* wobbleParam      = nullptr;
    std::atomic<float>* wobbleTimeParam  = nullptr;
    std::atomic<float>* wobbleDepthParam = nullptr;
    std::atomic<float>* wobbleDirtParam  = nullptr;
    std::atomic<float>* wobbleBendParam  = nullptr;
    std::atomic<float>* wobbleSourceParam = nullptr;

    StutterEngine engine;
    BrakeEngine brake;
    bool brakeHeld = false;   // note B3
    WobbleEngine wobble;
    bool wobbleWasOn = false;  // the Wobble parameter, to fire on its rising edge

    // Held trigger notes, newest last. The newest one picks the grid.
    std::array<int, 16> held {};
    int numHeld = 0;

    std::atomic<int> pad { -1 };
    int padInUse = -1;

    // Auto: the window currently open (if it won its roll), and the last one rolled so a
    // window landing on a block boundary isn't rolled twice.
    bool autoActive = false;
    long long autoWindow = -1;
    long long lastRolledWindow = std::numeric_limits<long long>::min();
    juce::Random random;

    bool wasPlaying = false;
    double expectedPpq = 0.0;

    std::atomic<bool> statusSounding { false };
    std::atomic<int> statusRepeat { 0 };
    std::atomic<int> statusGrid { 0 };
    std::atomic<bool> statusPlaying { false };
    std::atomic<bool> statusBraking { false };
    std::atomic<bool> statusStopped { false };
    std::atomic<bool> statusWobbling { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleStutterAudioProcessor)
};
