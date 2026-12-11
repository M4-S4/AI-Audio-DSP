#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/CustomLookAndFeel.h"
#include "UI/SpectrumDisplay.h"

class AIAudioDSPEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit AIAudioDSPEditor(AIAudioDSPProcessor&);
    ~AIAudioDSPEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setupKnob(juce::Slider& s, juce::Label& l, const juce::String& title, bool warm = false);

    AIAudioDSPProcessor& processor;
    ai_ui::StudioLookAndFeel lookAndFeel;
    ai_ui::SpectrumDisplay spectrumDisplay;

    // Top Bar
    juce::ComboBox   presetBox;
    juce::TextButton autoCalBtn { "AUTO CALIBRATE" };
    juce::TextButton deltaBtn   { "DELTA" };
    juce::ComboBox   osBox;
    juce::TextButton bypassBtn  { "BYPASS" };

    // 5 Module Knobs + Sub-controls
    juce::Slider hpfKnob, deharshKnob, sensKnob, transKnob, midKnob, lfKnob, subXoverKnob, tubeKnob, mixKnob;
    juce::Label  hpfLbl,  deharshLbl,  sensLbl,  transLbl,  midLbl,  lfLbl,  subXoverLbl,  tubeLbl,  mixLbl;

    juce::ComboBox   tubeModelBox;
    juce::ToggleButton autoGainBtn { "AUTO LUFS GAIN" };

    // Live metering labels
    juce::Label lufsInLbl, lufsOutLbl, corrLbl;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAtt> hpfAtt, deharshAtt, sensAtt, transAtt, midAtt, lfAtt, subXoverAtt, tubeAtt, mixAtt;
    std::unique_ptr<ComboAtt>  tubeModelAtt, osAtt;
    std::unique_ptr<ButtonAtt> autoGainAtt, deltaAtt, bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AIAudioDSPEditor)
};
