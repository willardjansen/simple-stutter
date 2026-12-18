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

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
juce::StringArray SimpleStutterAudioProcessor::getGridNames()
{
    // Stored by index in users' projects, and mapped to trigger notes in this order.
    // Add items only at the end.
    return { "1 bar", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T", "1/64" };
}

double SimpleStutterAudioProcessor::quartersForGrid (int gridIndex, double barQuarters) noexcept
{
    static constexpr double quarters[] = { 0.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0,
                                           0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625 };

    const auto index = juce::jlimit (0, (int) std::size (quarters) - 1, gridIndex);
    return index == 0 ? barQuarters : quarters[index];
}

juce::StringArray SimpleStutterAudioProcessor::getBrakeTimeNames()
{
    // Stored by index in users' projects. Add items only at the end.
    return { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars" };
}

double SimpleStutterAudioProcessor::quartersForBrakeTime (int index, double barQuarters) noexcept
{
    static constexpr double quarters[] = { 0.25, 0.5, 1.0, 2.0, 0.0, 0.0 };

    const auto i = juce::jlimit (0, (int) std::size (quarters) - 1, index);
    return i == 4 ? barQuarters : i == 5 ? 2.0 * barQuarters : quarters[i];
}

juce::StringArray SimpleStutterAudioProcessor::getWobbleTimeNames()
{
    // Stored by index in users' projects. Add items only at the end.
    return { "250 ms", "500 ms", "750 ms", "1 s", "1.5 s", "2 s" };
}

juce::StringArray SimpleStutterAudioProcessor::getWobbleSourceNames()
{
    // In WobbleEngine::Source order.
    return { "VHS", "Camcorder", "Wire" };
}

double SimpleStutterAudioProcessor::secondsForWobbleTime (int index) noexcept
{
    static constexpr double seconds[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
    return seconds[juce::jlimit (0, (int) std::size (seconds) - 1, index)];
}

juce::StringArray SimpleStutterAudioProcessor::getIntervalNames()
{
    return { "1/4", "1/2", "1 bar", "2 bars", "4 bars" };
}

double SimpleStutterAudioProcessor::quartersForInterval (int intervalIndex) noexcept
{
    static constexpr double quarters[] = { 1.0, 2.0, 4.0, 8.0, 16.0 };
    return quarters[juce::jlimit (0, (int) std::size (quarters) - 1, intervalIndex)];
}

juce::AudioProcessorValueTreeState::ParameterLayout SimpleStutterAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto percent = [] { return juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f); };

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "repeat", 1 }, "Repeat", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "grid", 1 }, "Grid", getGridNames(), 6));   // 1/16

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gate", 1 }, "Gate", percent(), 100.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tail", 1 }, "Tail", percent(), 100.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "pitch", 1 }, "Pitch",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "direction", 1 }, "Direction",
        juce::StringArray { "Forward", "Reverse", "Alternate" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "mode", 1 }, "Mode", juce::StringArray { "Insert", "Mix" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fade", 1 }, "Fade",
        juce::NormalisableRange<float> (0.0f, 20.0f, 0.1f), 3.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "quantize", 1 }, "Quantize", true));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "auto", 1 }, "Auto", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "interval", 1 }, "Interval", getIntervalNames(), 2));   // 1 bar

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "offset", 1 }, "Offset", 0, 63, 12));   // in 16ths: the last beat

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "length", 1 }, "Length", 1, 64, 4));    // in 16ths

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "chance", 1 }, "Chance", percent(), 100.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "brake", 1 }, "Brake", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "braketime", 1 }, "Brake Time", getBrakeTimeNames(), 3));   // 1/2

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "wobble", 1 }, "Wobble", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "wobbletime", 1 }, "Wobble Time", getWobbleTimeNames(), 2));   // 750 ms

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "wobbledepth", 1 }, "Wobble Depth", percent(), 40.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "wobbledirt", 1 }, "Wobble Dirt", percent(), 50.0f));

    // -100 sags down (the original wobble), 0 wavers around the pitch, +100 jitters up.
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "wobblebend", 1 }, "Wobble Bend",
        juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), -100.0f));

    // What Dirt sounds like. Stored by index: add sources only at the end.
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "wobblesource", 1 }, "Wobble Source", getWobbleSourceNames(), 0));   // VHS

    return layout;
}

//==============================================================================
SimpleStutterAudioProcessor::SimpleStutterAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    repeatParam    = apvts.getRawParameterValue ("repeat");
    gridParam      = apvts.getRawParameterValue ("grid");
    gateParam      = apvts.getRawParameterValue ("gate");
    tailParam      = apvts.getRawParameterValue ("tail");
    pitchParam     = apvts.getRawParameterValue ("pitch");
    directionParam = apvts.getRawParameterValue ("direction");
    mixParam       = apvts.getRawParameterValue ("mode");
    fadeParam      = apvts.getRawParameterValue ("fade");
    quantizeParam  = apvts.getRawParameterValue ("quantize");
    autoParam      = apvts.getRawParameterValue ("auto");
    intervalParam  = apvts.getRawParameterValue ("interval");
    offsetParam    = apvts.getRawParameterValue ("offset");
    lengthParam    = apvts.getRawParameterValue ("length");
    chanceParam    = apvts.getRawParameterValue ("chance");
    brakeParam     = apvts.getRawParameterValue ("brake");
    brakeTimeParam = apvts.getRawParameterValue ("braketime");
    wobbleParam      = apvts.getRawParameterValue ("wobble");
    wobbleTimeParam  = apvts.getRawParameterValue ("wobbletime");
    wobbleDepthParam = apvts.getRawParameterValue ("wobbledepth");
    wobbleDirtParam  = apvts.getRawParameterValue ("wobbledirt");
    wobbleBendParam  = apvts.getRawParameterValue ("wobblebend");
    wobbleSourceParam = apvts.getRawParameterValue ("wobblesource");
}

bool SimpleStutterAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
}

void SimpleStutterAudioProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (getTotalNumOutputChannels(), (int) std::ceil (sampleRate * maxSliceSeconds));
    brake.prepare (getTotalNumOutputChannels(), (int) std::ceil (sampleRate * maxSliceSeconds));
    wobble.prepare (getTotalNumOutputChannels(), sampleRate);
    reset();
}

void SimpleStutterAudioProcessor::reset()
{
    engine.reset();
    numHeld = 0;
    brake.reset();
    brakeHeld = false;
    wobble.reset();
    wobbleWasOn = false;
    autoActive = false;
    autoWindow = -1;
    lastRolledWindow = std::numeric_limits<long long>::min();
    wasPlaying = false;
}

//==============================================================================
int SimpleStutterAudioProcessor::activeGrid() const noexcept
{
    if (numHeld > 0)
        return held[(size_t) numHeld - 1] - firstTriggerNote;

    if (padInUse >= 0)
        return padInUse;

    return (int) gridParam->load();
}

StutterEngine::Settings SimpleStutterAudioProcessor::makeSettings (const Transport& t) const
{
    StutterEngine::Settings s;
    s.sliceSamples = quartersForGrid (activeGrid(), t.barQuarters) * t.samplesPerQuarter;
    s.gate = gateParam->load() / 100.0f;
    s.decay = 1.0f - tailParam->load() / 100.0f;   // Tail is the level kept per repeat
    // Back onto the 0.1 steps: on Apple Silicon the parameter's own snapping can leave 0
    // a hair off, and then the repeats are no longer exact copies.
    s.pitchSemitones = (float) juce::roundToInt (pitchParam->load() * 10.0f) / 10.0f;
    s.direction = (StutterEngine::Direction) juce::jlimit (0, 2, (int) directionParam->load());
    s.mix = mixParam->load() > 0.5f;
    s.fadeSamples = juce::roundToInt (fadeParam->load() / 1000.0 * getSampleRate());
    return s;
}

int SimpleStutterAudioProcessor::samplesSinceGridLine (const Transport& t, int sampleInBlock) const
{
    // Grid lines run from the bar start, so they stay on the beat in any metre.
    const auto grid = quartersForGrid (activeGrid(), t.barQuarters);
    const auto since = t.ppq + sampleInBlock / t.samplesPerQuarter - t.barStart;
    const auto intoStep = since - std::floor (since / grid) * grid;

    const auto back = juce::roundToInt (intoStep * t.samplesPerQuarter);
    return back >= juce::roundToInt (grid * t.samplesPerQuarter) ? 0 : back;
}

int SimpleStutterAudioProcessor::findEdges (const Transport& t, int numSamples, std::array<Edge, 16>& edges) const
{
    // Windows are counted from the song start in 4/4. A small tolerance at the block
    // start catches an edge the previous block's rounding put just behind us; the
    // window counter stops it firing twice.
    constexpr auto tolerance = 1.0e-7;

    const auto interval = quartersForInterval ((int) intervalParam->load());
    const auto offset = std::fmod (offsetParam->load() / 4.0, interval);
    const auto length = juce::jmin (lengthParam->load() / 4.0, interval);
    const auto end = t.ppq + numSamples / t.samplesPerQuarter;

    const auto toSample = [&t] (double ppq)
    {
        return juce::jmax (0, (int) std::ceil ((ppq - t.ppq) * t.samplesPerQuarter - 1.0e-6));
    };

    int count = 0;

    // The open window closing, before anything that opens in this block.
    if (autoActive)
    {
        const auto closes = autoWindow * interval + offset + length;

        if (closes < end)
            edges[(size_t) count++] = { toSample (closes), false, autoWindow };
    }

    for (auto k = (long long) std::ceil ((t.ppq - tolerance - offset) / interval);
         count < (int) edges.size() - 1; ++k)
    {
        const auto opens = k * interval + offset;

        if (opens >= end)
            break;

        edges[(size_t) count++] = { toSample (opens), true, k };

        if (const auto closes = opens + length; closes < end)
            edges[(size_t) count++] = { toSample (closes), false, k };
    }

    // Closings before openings at the same sample, so back-to-back windows retrigger.
    std::stable_sort (edges.begin(), edges.begin() + count, [] (const Edge& a, const Edge& b)
    {
        return a.sample != b.sample ? a.sample < b.sample : (! a.opens && b.opens);
    });

    return count;
}

void SimpleStutterAudioProcessor::noteOn (int note)
{
    if (note < firstTriggerNote || note >= firstTriggerNote + numGrids)
        return;

    noteOff (note);

    if (numHeld < (int) held.size())
        held[(size_t) numHeld++] = note;
}

void SimpleStutterAudioProcessor::noteOff (int note)
{
    const auto end = held.begin() + numHeld;
    const auto it = std::remove (held.begin(), end, note);
    numHeld = (int) (it - held.begin());
}

void SimpleStutterAudioProcessor::updateTrigger (const Transport& t, int sampleInBlock, bool exact)
{
    const auto wanted = repeatParam->load() > 0.5f || numHeld > 0 || padInUse >= 0 || autoActive;

    if (wanted && ! engine.isEngaged())
    {
        // Snapping back onto the grid line just passed costs nothing: the dry signal
        // since then is exactly the slice's live first pass. It also absorbs the
        // block-sized lateness of a parameter change.
        const auto back = (! exact && t.playing && quantizeParam->load() > 0.5f)
                              ? samplesSinceGridLine (t, sampleInBlock) : 0;

        engine.engage (back, makeSettings (t));
    }
    else if (! wanted && engine.isEngaged())
    {
        engine.release();
    }
}

void SimpleStutterAudioProcessor::updateBrake (const Transport& t)
{
    const auto wanted = brakeParam->load() > 0.5f || brakeHeld;

    if (wanted && ! brake.isEngaged())
    {
        const auto quarters = quartersForBrakeTime ((int) brakeTimeParam->load(), t.barQuarters);
        brake.engage (quarters * t.samplesPerQuarter, juce::roundToInt (fadeParam->load() / 1000.0 * getSampleRate()));
    }
    else if (! wanted && brake.isEngaged())
    {
        brake.release();
    }
}

void SimpleStutterAudioProcessor::triggerWobble()
{
    wobble.trigger (secondsForWobbleTime ((int) wobbleTimeParam->load()) * getSampleRate(),
                    wobbleDepthParam->load() / 100.0f, wobbleDirtParam->load() / 100.0f,
                    (int) wobbleSourceParam->load());
}

//==============================================================================
void SimpleStutterAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (buffer.getNumChannels(), StutterEngine::maxChannels);

    for (auto ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    Transport t;
    auto bpm = 120.0;

    if (auto* head = getPlayHead())
    {
        if (const auto pos = head->getPosition())
        {
            if (const auto b = pos->getBpm(); b.hasValue() && *b > 0.0)
                bpm = *b;

            if (const auto p = pos->getPpqPosition())
            {
                t.ppq = *p;
                t.playing = pos->getIsPlaying();
            }

            if (const auto bar = pos->getPpqPositionOfLastBarStart())
                t.barStart = *bar;

            if (const auto sig = pos->getTimeSignature(); sig.hasValue() && sig->denominator > 0)
                t.barQuarters = sig->numerator * 4.0 / sig->denominator;
        }
    }

    t.samplesPerQuarter = getSampleRate() * 60.0 / bpm;

    // Any stop, jump or loop wrap closes the Auto window: its timing no longer applies.
    if (wasPlaying && (! t.playing || std::abs (t.ppq - expectedPpq) > 0.005))
        autoActive = false;

    if (autoParam->load() < 0.5f || ! t.playing)
        autoActive = false;

    padInUse = pad.load();

    std::array<Edge, 16> edges;
    const auto numEdges = (autoParam->load() > 0.5f && t.playing) ? findEdges (t, numSamples, edges) : 0;

    std::array<float*, StutterEngine::maxChannels> channels {};
    auto done = 0;

    const auto processTo = [&] (int sample)
    {
        if (sample <= done)
            return;

        for (int ch = 0; ch < numChannels; ++ch)
            channels[(size_t) ch] = buffer.getWritePointer (ch) + done;

        engine.process (channels.data(), numChannels, sample - done, makeSettings (t));
        brake.process (channels.data(), numChannels, sample - done);
        wobble.process (channels.data(), numChannels, sample - done);
        done = sample;
    };

    updateTrigger (t, 0, false);
    updateBrake (t);

    // The Wobble parameter fires once each time it switches on; it plays out its length
    // whether or not it is still on.
    const auto wobbleOn = wobbleParam->load() > 0.5f;

    // Bend applies live, mid-wobble too, so it can be dragged or automated while it plays.
    wobble.setBend (wobbleBendParam->load() / 100.0f);

    if (wobbleOn && ! wobbleWasOn)
        triggerWobble();

    wobbleWasOn = wobbleOn;

    auto edge = 0;
    auto event = midi.begin();

    while (edge < numEdges || event != midi.end())
    {
        const auto edgeFirst = event == midi.end()
                               || (edge < numEdges && edges[(size_t) edge].sample <= (*event).samplePosition);

        if (edgeFirst)
        {
            const auto& e = edges[(size_t) edge++];
            processTo (juce::jmin (e.sample, numSamples));

            if (e.opens)
            {
                if (e.window != lastRolledWindow)
                {
                    lastRolledWindow = e.window;
                    autoActive = random.nextFloat() * 100.0f < chanceParam->load();
                    autoWindow = e.window;
                }
            }
            else if (e.window == autoWindow)
            {
                autoActive = false;
            }

            updateTrigger (t, done, true);
        }
        else
        {
            const auto meta = *event;
            ++event;

            const auto m = meta.getMessage();
            processTo (juce::jlimit (0, numSamples, meta.samplePosition));

            if (m.isNoteOnOrOff() && m.getNoteNumber() == wobbleNote)
            {
                if (m.isNoteOn())
                    triggerWobble();

                continue;
            }

            if (m.isNoteOnOrOff() && m.getNoteNumber() == brakeNote)
            {
                brakeHeld = m.isNoteOn();
                updateBrake (t);
                continue;
            }

            if (m.isNoteOn())
                noteOn (m.getNoteNumber());
            else if (m.isNoteOff())
                noteOff (m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                numHeld = 0;
                brakeHeld = false;
                updateBrake (t);
            }
            else
                continue;

            updateTrigger (t, done, false);
        }
    }

    processTo (numSamples);
    midi.clear();

    expectedPpq = t.ppq + numSamples / t.samplesPerQuarter;
    wasPlaying = t.playing;

    statusSounding.store (engine.isSounding());
    statusRepeat.store (engine.getRepeat());
    statusGrid.store (activeGrid());
    statusPlaying.store (t.playing);
    statusBraking.store (brake.isEngaged());
    statusStopped.store (brake.isStopped());
    statusWobbling.store (wobble.isSounding());
}

void SimpleStutterAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Audio passes through untouched. Whatever was repeating is dropped, so coming back
    // from bypass doesn't resume a stale slice.
    engine.stop();
    numHeld = 0;
    brake.stop();
    brakeHeld = false;
    wobble.stop();
    wobbleWasOn = wobbleParam->load() > 0.5f;
    autoActive = false;
    wasPlaying = false;
    midi.clear();

    for (auto ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    statusSounding.store (false);
    statusBraking.store (false);
    statusStopped.store (false);
    statusWobbling.store (false);
}

//==============================================================================
SimpleStutterAudioProcessor::Status SimpleStutterAudioProcessor::getStatus() const noexcept
{
    Status s;
    s.sounding = statusSounding.load();
    s.repeat = statusRepeat.load();
    s.gridIndex = statusGrid.load();
    s.playing = statusPlaying.load();
    s.braking = statusBraking.load();
    s.stopped = statusStopped.load();
    s.wobbling = statusWobbling.load();
    return s;
}

juce::AudioProcessorEditor* SimpleStutterAudioProcessor::createEditor()
{
    return new SimpleStutterAudioProcessorEditor (*this);
}

void SimpleStutterAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SimpleStutterAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            // Projects saved before Decay became Tail: Tail keeps what Decay took away.
            if (auto* decay = xml->getChildByAttribute ("id", "decay"))
            {
                decay->setAttribute ("id", "tail");
                decay->setAttribute ("value", 100.0 - decay->getDoubleAttribute ("value"));
            }

            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SimpleStutterAudioProcessor();
}
