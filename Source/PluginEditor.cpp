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

#include "PluginEditor.h"

namespace
{
    const juce::Colour background { 0xff1e2226 };
    const juce::Colour panel      { 0xff2a3036 };
    const juce::Colour padIdle    { 0xff353c44 };
    const juce::Colour accent     { 0xffe8b04a };
    const juce::Colour knobFill   { 0xffd86a5a };
    const juce::Colour textDim    { 0xff9aa4ad };

    struct KnobSpec
    {
        const char* id;
        const char* name;
        const char* suffix;
        const char* tooltip;
    };

    // The shaping knobs, then the Auto knobs.
    const KnobSpec knobSpecs[] = {
        { "gate",   "Gate",   "%",   "How much of each repeat sounds. Lower values chop the repeats short." },
        { "tail",   "Tail",   "%",   "How long the repeats ring on. 100% keeps every repeat at full level; lower values fade them out sooner." },
        { "pitch",  "Pitch",  " st", "Pitch change per repeat, in semitones. Negative values give the classic dive." },
        { "fade",   "Fade",   " ms", "Fade at the edges of each repeat, against clicks. Also the release time." },
        { "offset", "Offset", "",    "Where in each interval the Auto window opens, in 16ths. 12 is the last beat of a bar." },
        { "length", "Length", "",    "How long the Auto window stays open, in 16ths." },
        { "chance", "Chance", "%",   "How likely each Auto window is to repeat at all." },
    };

    juce::String noteName (int note)
    {
        // Cubase and Live both call MIDI note 60 C3.
        return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }
}

//==============================================================================
void PadRow::setLit (int index, bool sounding)
{
    if (index == lit && sounding == litSounding)
        return;

    lit = index;
    litSounding = sounding;
    repaint();
}

int PadRow::padAt (juce::Point<float> p) const
{
    if (! getLocalBounds().toFloat().contains (p))
        return -1;

    const auto width = (float) getWidth() / (float) SimpleStutterAudioProcessor::numGrids;
    return juce::jlimit (0, SimpleStutterAudioProcessor::numGrids - 1, (int) (p.x / width));
}

void PadRow::press (int index)
{
    if (index == pressed)
        return;

    pressed = index;
    repaint();

    if (onPad)
        onPad (index);
}

void PadRow::mouseDown (const juce::MouseEvent& e)  { press (padAt (e.position)); }
void PadRow::mouseDrag (const juce::MouseEvent& e)  { press (padAt (e.position)); }
void PadRow::mouseUp (const juce::MouseEvent&)      { press (-1); }

void PadRow::paint (juce::Graphics& g)
{
    const auto names = SimpleStutterAudioProcessor::getGridNames();
    const auto width = (float) getWidth() / (float) names.size();

    for (int i = 0; i < names.size(); ++i)
    {
        const auto r = juce::Rectangle<float> (i * width, 0.0f, width, (float) getHeight()).reduced (3.0f);

        auto fill = padIdle;

        if (i == pressed)
            fill = accent;
        else if (i == lit && litSounding)
            fill = accent.withAlpha (0.55f);

        g.setColour (fill);
        g.fillRoundedRectangle (r, 5.0f);

        if (i == lit)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (r, 5.0f, 1.5f);
        }

        g.setColour (i == pressed ? juce::Colours::black : juce::Colours::white);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (names[i], r.withTrimmedBottom (r.getHeight() * 0.35f), juce::Justification::centredBottom);

        g.setColour (i == pressed ? juce::Colours::black.withAlpha (0.6f) : textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (noteName (SimpleStutterAudioProcessor::firstTriggerNote + i),
                    r.withTrimmedTop (r.getHeight() * 0.7f), juce::Justification::centredTop);
    }
}

//==============================================================================
SimpleStutterAudioProcessorEditor::SimpleStutterAudioProcessorEditor (SimpleStutterAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    for (int i = 0; i < numKnobs; ++i)
    {
        const auto& spec = knobSpecs[i];
        auto& knob = knobs[(size_t) i];

        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
        knob.setColour (juce::Slider::rotarySliderFillColourId, i < numShapeKnobs ? knobFill : accent);
        knob.setTooltip (spec.tooltip);
        addAndMakeVisible (knob);

        auto& label = knobLabels[(size_t) i];
        label.setText (spec.name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (label);

        knobAttachments[(size_t) i] = std::make_unique<SliderAttachment> (processor.apvts, spec.id, knob);
        knob.setTextValueSuffix (spec.suffix);
    }

    holdButton.setTooltip ("Hold to repeat at the Grid setting. This is the Repeat parameter: "
                           "draw it as automation for repeats on the timeline.");
    holdButton.setColour (juce::TextButton::buttonColourId, padIdle);
    holdButton.setColour (juce::TextButton::buttonOnColourId, accent);
    holdButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    holdButton.onStateChange = [this] { momentaryChanged (holdButton, holding, "repeat"); };
    addAndMakeVisible (holdButton);

    brakeButton.setTooltip ("Hold to slow everything to a stop, like a tape or turntable losing "
                            "power, over the Brake time. Let go to come back. This is the Brake "
                            "parameter, and note " + noteName (SimpleStutterAudioProcessor::brakeNote)
                            + " does the same.");
    brakeButton.setColour (juce::TextButton::buttonColourId, padIdle);
    brakeButton.setColour (juce::TextButton::buttonOnColourId, accent);
    brakeButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    brakeButton.onStateChange = [this] { momentaryChanged (brakeButton, braking, "brake"); };
    addAndMakeVisible (brakeButton);

    wobbleButton.setTooltip ("Press for a moment of worn-out tape: the sound keeps playing but sags "
                             "slightly in pitch and warbles for the Wobble time, then comes back. "
                             "This is the Wobble parameter, and note "
                             + noteName (SimpleStutterAudioProcessor::wobbleNote) + " does the same.");
    wobbleButton.setColour (juce::TextButton::buttonColourId, padIdle);
    wobbleButton.setColour (juce::TextButton::buttonOnColourId, accent);
    wobbleButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    wobbleButton.onStateChange = [this] { momentaryChanged (wobbleButton, wobbling, "wobble"); };
    addAndMakeVisible (wobbleButton);

    pads.setTooltip ("Hold a pad to repeat at that grid, and slide across them to change it. "
                     "MIDI notes do the same: route a MIDI track to Simple Stutter and play "
                     "the note shown on each pad.");
    pads.onPad = [this] (int index) { processor.setPad (index); };
    addAndMakeVisible (pads);

    setUpCaption (gridLabel, "Grid");
    setUpCombo (gridBox, SimpleStutterAudioProcessor::getGridNames(),
                "How long each repeat is. Changing it while repeating takes effect from the next "
                "repeat, so automating 1/4 down to 1/32 makes a roll.");

    setUpCaption (directionLabel, "Direction");
    setUpCombo (directionBox, { "Forward", "Reverse", "Alternate" },
                "Which way the repeats play. Alternate flips every other one.");

    setUpCaption (modeLabel, "Mode");
    setUpCombo (modeBox, { "Insert", "Mix" },
                "Insert replaces the track with the repeats. Mix plays them on top of it.");

    setUpCaption (brakeLabel, "Brake");
    setUpCombo (brakeBox, SimpleStutterAudioProcessor::getBrakeTimeNames(),
                "How long BRAKE takes to slow to a standstill.");

    setUpCaption (wobbleLabel, "Wobble");
    setUpCombo (wobbleBox, SimpleStutterAudioProcessor::getWobbleTimeNames(),
                "How long one WOBBLE lasts, from sagging down to back up to speed.");

    setUpCaption (depthLabel, "Depth");
    depthSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    depthSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
    depthSlider.setColour (juce::Slider::trackColourId, accent);
    depthSlider.setTooltip ("How far WOBBLE sags and how much it warbles. 100% is about two semitones down.");
    addAndMakeVisible (depthSlider);

    setUpCaption (dirtLabel, "Dirt");
    dirtSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    dirtSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
    dirtSlider.setColour (juce::Slider::trackColourId, accent);
    dirtSlider.setTooltip ("How much of the Source's character WOBBLE gets: a narrower band, crunchy "
                           "saturation, hiss, ticks and the odd dropout. 0% is a clean wobble.");
    addAndMakeVisible (dirtSlider);

    setUpCaption (sourceLabel, "Source");
    setUpCombo (sourceBox, SimpleStutterAudioProcessor::getWobbleSourceNames(),
                "What Dirt sounds like. VHS: a home VCR with its head-switching buzz. Camcorder: "
                "a tiny mic and speaker, narrow and honky, with motor rumble. Wire: a 1920s wire "
                "recording, very narrow and crackly but still clear.");

    setUpCaption (bendLabel, "Bend");
    bendSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    bendSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
    bendSlider.setColour (juce::Slider::trackColourId, accent);
    bendSlider.setTooltip ("Which way WOBBLE bends, live while it plays: left sags down, the middle "
                           "wavers around the pitch, right jitters up. Drag it or automate it.");
    bendSlider.setDoubleClickReturnValue (true, -100.0);
    addAndMakeVisible (bendSlider);

    quantizeButton.setTooltip ("Starts each slice on the grid line just passed, so a late "
                               "trigger still repeats in time. Off starts it exactly when triggered.");
    addAndMakeVisible (quantizeButton);

    autoButton.setTooltip ("Repeats by itself: a window opens at Offset in every Interval and "
                           "stays open for Length, if Chance allows. Needs the transport running.");
    addAndMakeVisible (autoButton);

    setUpCaption (intervalLabel, "Interval");
    setUpCombo (intervalBox, SimpleStutterAudioProcessor::getIntervalNames(),
                "How often an Auto window comes round.");

    status.setColour (juce::Label::textColourId, textDim);
    status.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (status);

    gridAttachment      = std::make_unique<ComboAttachment> (processor.apvts, "grid", gridBox);
    directionAttachment = std::make_unique<ComboAttachment> (processor.apvts, "direction", directionBox);
    modeAttachment      = std::make_unique<ComboAttachment> (processor.apvts, "mode", modeBox);
    brakeAttachment     = std::make_unique<ComboAttachment> (processor.apvts, "braketime", brakeBox);
    wobbleAttachment    = std::make_unique<ComboAttachment> (processor.apvts, "wobbletime", wobbleBox);
    depthAttachment     = std::make_unique<SliderAttachment> (processor.apvts, "wobbledepth", depthSlider);
    depthSlider.setTextValueSuffix ("%");
    depthSlider.setNumDecimalPlacesToDisplay (0);
    dirtAttachment      = std::make_unique<SliderAttachment> (processor.apvts, "wobbledirt", dirtSlider);
    dirtSlider.setTextValueSuffix ("%");
    dirtSlider.setNumDecimalPlacesToDisplay (0);
    bendAttachment      = std::make_unique<SliderAttachment> (processor.apvts, "wobblebend", bendSlider);
    sourceAttachment    = std::make_unique<ComboAttachment> (processor.apvts, "wobblesource", sourceBox);
    intervalAttachment  = std::make_unique<ComboAttachment> (processor.apvts, "interval", intervalBox);
    quantizeAttachment  = std::make_unique<ButtonAttachment> (processor.apvts, "quantize", quantizeButton);
    autoAttachment      = std::make_unique<ButtonAttachment> (processor.apvts, "auto", autoButton);

    setSize (940, 532);
    timerCallback();
    startTimerHz (30);
}

SimpleStutterAudioProcessorEditor::~SimpleStutterAudioProcessorEditor()
{
    // A pad or button held while the window closes must not stay stuck on.
    processor.setPad (-1);

    if (holding)
    {
        holdButton.setState (juce::Button::buttonNormal);
        momentaryChanged (holdButton, holding, "repeat");
    }

    if (braking)
    {
        brakeButton.setState (juce::Button::buttonNormal);
        momentaryChanged (brakeButton, braking, "brake");
    }

    if (wobbling)
    {
        wobbleButton.setState (juce::Button::buttonNormal);
        momentaryChanged (wobbleButton, wobbling, "wobble");
    }
}

void SimpleStutterAudioProcessorEditor::setUpCaption (juce::Label& label, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (label);
}

void SimpleStutterAudioProcessorEditor::setUpCombo (juce::ComboBox& box, const juce::StringArray& items,
                                                    const juce::String& tooltip)
{
    box.addItemList (items, 1);
    box.setTooltip (tooltip);
    addAndMakeVisible (box);
}

void SimpleStutterAudioProcessorEditor::momentaryChanged (juce::TextButton& button, bool& down,
                                                          const char* paramId)
{
    // Momentary: down sets the parameter, up clears it, each as one gesture so a host
    // recording automation writes the hold as it was played.
    const auto isDown = button.isDown();

    if (isDown == down)
        return;

    down = isDown;

    auto* param = processor.apvts.getParameter (paramId);
    param->beginChangeGesture();
    param->setValueNotifyingHost (isDown ? 1.0f : 0.0f);
    param->endChangeGesture();
}

void SimpleStutterAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (panel);
    g.fillRoundedRectangle (autoPanel.toFloat(), 6.0f);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("Simple Stutter", 16, 10, 300, 24, juce::Justification::centredLeft);
}

void SimpleStutterAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (34);

    status.setBounds (area.removeFromBottom (22));
    area.removeFromBottom (6);

    auto top = area.removeFromTop (96);
    holdButton.setBounds (top.removeFromLeft (110).reduced (3));
    top.removeFromLeft (8);
    wobbleButton.setBounds (top.removeFromRight (110).reduced (3));
    brakeButton.setBounds (top.removeFromRight (110).reduced (3));
    top.removeFromRight (8);
    pads.setBounds (top);

    area.removeFromTop (14);

    // Left: the slice settings.
    auto left = area.removeFromLeft (190);

    const auto row = [] (juce::Rectangle<int>& column, juce::Label& label, juce::Component& control)
    {
        auto r = column.removeFromTop (26);
        label.setBounds (r.removeFromLeft (64));
        control.setBounds (r);
        column.removeFromTop (6);
    };

    row (left, gridLabel, gridBox);
    row (left, directionLabel, directionBox);
    row (left, modeLabel, modeBox);
    row (left, brakeLabel, brakeBox);
    row (left, wobbleLabel, wobbleBox);
    row (left, depthLabel, depthSlider);
    row (left, dirtLabel, dirtSlider);
    row (left, sourceLabel, sourceBox);
    row (left, bendLabel, bendSlider);
    quantizeButton.setBounds (left.removeFromTop (26));

    area.removeFromLeft (12);

    // Right: Auto, on its own panel.
    autoPanel = area.removeFromRight (330);
    auto autoArea = autoPanel.reduced (8);

    auto autoHeader = autoArea.removeFromTop (26);
    autoButton.setBounds (autoHeader.removeFromLeft (80));
    autoHeader.removeFromLeft (16);
    intervalLabel.setBounds (autoHeader.removeFromLeft (60));
    intervalBox.setBounds (autoHeader.removeFromLeft (100));
    autoArea.removeFromTop (6);

    const auto layKnobs = [this] (juce::Rectangle<int> r, int first, int count)
    {
        const auto width = r.getWidth() / count;

        for (int i = first; i < first + count; ++i)
        {
            auto column = r.removeFromLeft (width);
            knobLabels[(size_t) i].setBounds (column.removeFromTop (20));
            knobs[(size_t) i].setBounds (column);
        }
    };

    layKnobs (autoArea, numShapeKnobs, numAutoKnobs);

    area.removeFromRight (12);
    layKnobs (area, 0, numShapeKnobs);
}

void SimpleStutterAudioProcessorEditor::timerCallback()
{
    const auto s = processor.getStatus();
    const auto repeatOn = processor.apvts.getRawParameterValue ("repeat")->load() > 0.5f;

    // Lit when Repeat is on from automation too, not only while clicked.
    holdButton.setToggleState (repeatOn || holding, juce::dontSendNotification);
    brakeButton.setToggleState (s.braking || braking, juce::dontSendNotification);
    wobbleButton.setToggleState (s.wobbling || wobbling, juce::dontSendNotification);
    pads.setLit (s.gridIndex, s.sounding);

    const auto autoOn = processor.apvts.getRawParameterValue ("auto")->load() > 0.5f;

    for (int i = numShapeKnobs; i < numKnobs; ++i)
        knobs[(size_t) i].setAlpha (autoOn ? 1.0f : 0.5f);

    intervalBox.setAlpha (autoOn ? 1.0f : 0.5f);

    juce::String text;
    const auto grid = SimpleStutterAudioProcessor::getGridNames()[s.gridIndex];

    if (s.stopped)
        text = "Stopped. Let go of BRAKE to come back.";
    else if (s.braking)
        text = "Braking";
    else if (s.wobbling)
        text = "Wobbling";
    else if (s.sounding)
        text = "Repeating " + grid + (s.repeat == 0 ? juce::String (", capturing the slice")
                                                    : ", repeat " + juce::String (s.repeat));
    else if (autoOn && ! s.playing)
        text = "Auto waits for the transport. HOLD, the pads and MIDI notes work any time.";
    else
        text = "Hold HOLD or a pad, automate Repeat, or play MIDI notes "
               + noteName (SimpleStutterAudioProcessor::firstTriggerNote) + " to "
               + noteName (SimpleStutterAudioProcessor::firstTriggerNote + SimpleStutterAudioProcessor::numGrids - 1)
               + ". " + noteName (SimpleStutterAudioProcessor::brakeNote) + " brakes, "
               + noteName (SimpleStutterAudioProcessor::wobbleNote) + " wobbles.";

    status.setText (text, juce::dontSendNotification);
}
