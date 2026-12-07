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

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

//==============================================================================
/** One pad per grid. Hold a pad to stutter at that grid; slide across them to change
    it while holding. The grid in use is lit. */
class PadRow final : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    /** The pad under the mouse while it's held, -1 on release. */
    std::function<void (int)> onPad;

    void setLit (int index, bool sounding);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int padAt (juce::Point<float>) const;
    void press (int index);

    int pressed = -1;
    int lit = -1;
    bool litSounding = false;
};

//==============================================================================
class SimpleStutterAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                private juce::Timer
{
public:
    explicit SimpleStutterAudioProcessorEditor (SimpleStutterAudioProcessor&);
    ~SimpleStutterAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    static constexpr int numShapeKnobs = 4;
    static constexpr int numAutoKnobs = 3;
    static constexpr int numKnobs = numShapeKnobs + numAutoKnobs;

    void timerCallback() override;
    void setUpCaption (juce::Label&, const juce::String& text);
    void setUpCombo (juce::ComboBox&, const juce::StringArray& items, const juce::String& tooltip);
    void momentaryChanged (juce::TextButton&, bool& down, const char* paramId);

    SimpleStutterAudioProcessor& processor;

    std::array<juce::Slider, numKnobs> knobs;
    std::array<juce::Label, numKnobs> knobLabels;
    std::array<std::unique_ptr<SliderAttachment>, numKnobs> knobAttachments;

    juce::TextButton holdButton { "HOLD" };
    bool holding = false;
    juce::TextButton brakeButton { "BRAKE" };
    bool braking = false;
    juce::TextButton wobbleButton { "WOBBLE" };
    bool wobbling = false;
    PadRow pads;

    juce::Label gridLabel, directionLabel, modeLabel, brakeLabel, wobbleLabel, depthLabel, dirtLabel, bendLabel, sourceLabel, intervalLabel;
    juce::ComboBox gridBox, directionBox, modeBox, brakeBox, wobbleBox, sourceBox, intervalBox;
    juce::Slider depthSlider, dirtSlider, bendSlider;
    juce::ToggleButton quantizeButton { "Quantize start" };
    juce::ToggleButton autoButton { "Auto" };

    juce::Label status;
    juce::TooltipWindow tooltips { this };

    std::unique_ptr<ComboAttachment> gridAttachment, directionAttachment, modeAttachment, brakeAttachment, wobbleAttachment, sourceAttachment, intervalAttachment;
    std::unique_ptr<SliderAttachment> depthAttachment, dirtAttachment, bendAttachment;
    std::unique_ptr<ButtonAttachment> quantizeAttachment, autoAttachment;

    juce::Rectangle<int> autoPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleStutterAudioProcessorEditor)
};
