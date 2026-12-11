#include "PluginEditor.h"

AIAudioDSPEditor::AIAudioDSPEditor(AIAudioDSPProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    setSize(980, 560);
    setResizable(true, true);
    setResizeLimits(860, 500, 1440, 840);

    auto& apvts = processor.getAPVTS();

    // --- Top Bar ---
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        presetBox.addItem(processor.getProgramName(i), i + 1);
    presetBox.setSelectedId(processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]()
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0) processor.setCurrentProgram(idx);
    };
    addAndMakeVisible(presetBox);

    autoCalBtn.onClick = [this]()
    {
        if (processor.getAutoCalibrator().isLearning())
            processor.getAutoCalibrator().cancel();
        else
            processor.getAutoCalibrator().startLearning();
    };
    addAndMakeVisible(autoCalBtn);

    deltaBtn.setClickingTogglesState(true);
    addAndMakeVisible(deltaBtn);
    deltaAtt = std::make_unique<ButtonAtt>(apvts, "DELTA_LISTEN", deltaBtn);

    osBox.addItemList({ "4x OS", "8x OS" }, 1);
    addAndMakeVisible(osBox);
    osAtt = std::make_unique<ComboAtt>(apvts, "OVERSAMPLING", osBox);

    bypassBtn.setClickingTogglesState(true);
    addAndMakeVisible(bypassBtn);
    bypassAtt = std::make_unique<ButtonAtt>(apvts, "BYPASS", bypassBtn);

    // --- Spectrum ---
    addAndMakeVisible(spectrumDisplay);

    // --- Meters ---
    for (auto* lbl : { &lufsInLbl, &lufsOutLbl, &corrLbl })
    {
        lbl->setJustificationType(juce::Justification::centred);
        lbl->setColour(juce::Label::textColourId, ai_ui::Colours::textPrimary);
        lbl->setFont(juce::FontOptions(13.0f, juce::Font::bold));
        addAndMakeVisible(lbl);
    }

    // --- Module Controls ---
    setupKnob(hpfKnob,      hpfLbl,      "HPF CUTOFF");
    setupKnob(deharshKnob,  deharshLbl,  "DE-HARSH");
    setupKnob(sensKnob,     sensLbl,     "SENSITIVITY");
    setupKnob(transKnob,    transLbl,    "TRANSIENTS");
    setupKnob(midKnob,      midLbl,      "MID CONTOUR", true);
    setupKnob(lfKnob,       lfLbl,       "LF PUSH-PULL");
    setupKnob(subXoverKnob, subXoverLbl, "SUB XOVER");
    setupKnob(tubeKnob,     tubeLbl,     "TRIODE DRIVE", true);
    setupKnob(mixKnob,      mixLbl,      "DRY / WET");

    tubeModelBox.addItemList({ "300B", "12AU7", "12AX7", "6SN7" }, 1);
    addAndMakeVisible(tubeModelBox);

    autoGainBtn.setColour(juce::ToggleButton::textColourId, ai_ui::Colours::textPrimary);
    addAndMakeVisible(autoGainBtn);

    // Attachments
    hpfAtt       = std::make_unique<SliderAtt>(apvts, "HPF_CUTOFF",     hpfKnob);
    deharshAtt   = std::make_unique<SliderAtt>(apvts, "DEHARSH_AMOUNT", deharshKnob);
    sensAtt      = std::make_unique<SliderAtt>(apvts, "DEHARSH_SENS",   sensKnob);
    transAtt     = std::make_unique<SliderAtt>(apvts, "TRANSIENT_PROT", transKnob);
    midAtt       = std::make_unique<SliderAtt>(apvts, "MID_CONTOUR",    midKnob);
    lfAtt        = std::make_unique<SliderAtt>(apvts, "LF_PUSHPULL",    lfKnob);
    subXoverAtt  = std::make_unique<SliderAtt>(apvts, "SUB_CROSSOVER",  subXoverKnob);
    tubeAtt      = std::make_unique<SliderAtt>(apvts, "TUBE_DRIVE",     tubeKnob);
    tubeModelAtt = std::make_unique<ComboAtt> (apvts, "TUBE_MODEL",     tubeModelBox);
    mixAtt       = std::make_unique<SliderAtt>(apvts, "MIX",            mixKnob);
    autoGainAtt  = std::make_unique<ButtonAtt>(apvts, "AUTO_GAIN",      autoGainBtn);

    startTimerHz(25);
}

AIAudioDSPEditor::~AIAudioDSPEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void AIAudioDSPEditor::setupKnob(juce::Slider& s, juce::Label& l, const juce::String& title, bool warm)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
    s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.setColour(juce::Slider::textBoxTextColourId, ai_ui::Colours::textPrimary);
    s.getProperties().set("warm", warm);
    addAndMakeVisible(s);

    l.setText(title, juce::dontSendNotification);
    l.setJustificationType(juce::Justification::centred);
    l.setColour(juce::Label::textColourId, ai_ui::Colours::textMuted);
    l.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    addAndMakeVisible(l);
}

void AIAudioDSPEditor::paint(juce::Graphics& g)
{
    g.fillAll(ai_ui::Colours::bgDark);

    // Header bar
    auto topBar = getLocalBounds().removeFromTop(48);
    g.setColour(juce::Colour(0xff191d26));
    g.fillRect(topBar);
    g.setColour(ai_ui::Colours::panelBorder);
    g.drawHorizontalLine(topBar.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    g.setColour(ai_ui::Colours::textPrimary);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("AI-AUDIO-DSP", 16, 0, 170, 48, juce::Justification::centredLeft);

    // Module panels background
    auto area = getLocalBounds().reduced(14);
    area.removeFromTop(48);
    area.removeFromBottom(20);
    area.removeFromTop(area.getHeight() * 0.48f); // skip spectrum row

    auto moduleRow = area.reduced(0, 8);
    const int numCols = 6;
    const int colW = moduleRow.getWidth() / numCols;
    const char* titles[6] = { "INFRASONIC HPF", "SPECTRAL DE-HARSH", "MID CONTOUR", "LF PUSH-PULL", "TRIODE STAGE", "OUTPUT" };

    for (int i = 0; i < numCols; ++i)
    {
        auto box = moduleRow.removeFromLeft(colW).reduced(4, 0).toFloat();
        g.setColour(ai_ui::Colours::panelBg);
        g.fillRoundedRectangle(box, 8.0f);
        g.setColour(ai_ui::Colours::panelBorder);
        g.drawRoundedRectangle(box, 8.0f, 1.0f);

        g.setColour(ai_ui::Colours::textPrimary);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(titles[i], box.removeFromTop(24.0f), juce::Justification::centred);
    }

    // Footer status
    g.setColour(ai_ui::Colours::textMuted);
    g.setFont(11.0f);
    g.drawText("AI-Audio-DSP v1.0  •  64-BIT INTERNAL DSP  •  4x/8x OVERSAMPLING  •  SAMPLE-ACCURATE LATENCY COMPENSATION",
               14, getHeight() - 22, getWidth() - 28, 18, juce::Justification::centred);
}

void AIAudioDSPEditor::resized()
{
    auto bounds = getLocalBounds();

    // Top bar layout
    auto topBar = bounds.removeFromTop(48).reduced(12, 10);
    topBar.removeFromLeft(165); // title
    presetBox.setBounds(topBar.removeFromLeft(230));
    topBar.removeFromLeft(10);
    autoCalBtn.setBounds(topBar.removeFromLeft(135));
    topBar.removeFromLeft(10);
    deltaBtn.setBounds(topBar.removeFromLeft(74));

    bypassBtn.setBounds(topBar.removeFromRight(80));
    topBar.removeFromRight(8);
    osBox.setBounds(topBar.removeFromRight(86));

    // Main content
    auto content = bounds.reduced(14);
    content.removeFromBottom(20);

    // Spectrum + Meters row
    auto topRow = content.removeFromTop(static_cast<int>(content.getHeight() * 0.48f));
    auto meterCol = topRow.removeFromRight(130).reduced(6, 4);
    spectrumDisplay.setBounds(topRow.reduced(2, 4));

    lufsInLbl.setBounds(meterCol.removeFromTop(48));
    lufsOutLbl.setBounds(meterCol.removeFromTop(48));
    corrLbl.setBounds(meterCol.removeFromTop(48));

    // 6 Module columns
    auto modRow = content.reduced(0, 8);
    const int colW = modRow.getWidth() / 6;

    auto placeSingle = [](juce::Rectangle<int> col, juce::Slider& k, juce::Label& l)
    {
        col.removeFromTop(26);
        auto inner = col.reduced(10, 8);
        l.setBounds(inner.removeFromBottom(18));
        k.setBounds(inner.reduced(4));
    };

    // Col 1: HPF
    placeSingle(modRow.removeFromLeft(colW), hpfKnob, hpfLbl);

    // Col 2: Spectral De-Harsh (main knob + 2 small knobs)
    {
        auto col = modRow.removeFromLeft(colW);
        col.removeFromTop(26);
        auto topK = col.removeFromTop(static_cast<int>(col.getHeight() * 0.56f)).reduced(8, 2);
        deharshLbl.setBounds(topK.removeFromBottom(14));
        deharshKnob.setBounds(topK);

        auto subRow = col.reduced(4, 2);
        auto leftSub = subRow.removeFromLeft(subRow.getWidth() / 2);
        sensLbl.setBounds(leftSub.removeFromBottom(14));
        sensKnob.setBounds(leftSub);
        transLbl.setBounds(subRow.removeFromBottom(14));
        transKnob.setBounds(subRow);
    }

    // Col 3: Mid Contour
    placeSingle(modRow.removeFromLeft(colW), midKnob, midLbl);

    // Col 4: LF Push-Pull + Sub Xover
    {
        auto col = modRow.removeFromLeft(colW);
        col.removeFromTop(26);
        auto topK = col.removeFromTop(static_cast<int>(col.getHeight() * 0.56f)).reduced(8, 2);
        lfLbl.setBounds(topK.removeFromBottom(14));
        lfKnob.setBounds(topK);

        auto botK = col.reduced(16, 2);
        subXoverLbl.setBounds(botK.removeFromBottom(14));
        subXoverKnob.setBounds(botK);
    }

    // Col 5: Triode Tube Stage + Model dropdown
    {
        auto col = modRow.removeFromLeft(colW);
        col.removeFromTop(26);
        auto bot = col.removeFromBottom(36).reduced(12, 6);
        tubeModelBox.setBounds(bot);
        auto inner = col.reduced(10, 4);
        tubeLbl.setBounds(inner.removeFromBottom(16));
        tubeKnob.setBounds(inner);
    }

    // Col 6: Output (Mix + Auto LUFS Gain)
    {
        auto col = modRow;
        col.removeFromTop(26);
        auto bot = col.removeFromBottom(36).reduced(10, 4);
        autoGainBtn.setBounds(bot);
        auto inner = col.reduced(10, 4);
        mixLbl.setBounds(inner.removeFromBottom(16));
        mixKnob.setBounds(inner);
    }
}

void AIAudioDSPEditor::timerCallback()
{
    // Update live spectrum & Bark De-Harshing mask
    std::array<float, 128> specDb{}, grDb{};
    processor.getSpectralStage().copyVisualizerData(specDb, grDb);
    spectrumDisplay.updateData(specDb, grDb);

    // Update LUFS & Correlation meters
    const auto& m = processor.getLoudnessMeter();
    lufsInLbl.setText("LUFS IN\n" + juce::String(m.getLufsIn(), 1) + " dB", juce::dontSendNotification);
    lufsOutLbl.setText("LUFS OUT\n" + juce::String(m.getLufsOut(), 1) + " dB", juce::dontSendNotification);
    corrLbl.setText("PHASE CORR\n" + juce::String(m.getCorrelation(), 2), juce::dontSendNotification);

    // Auto-Calibrate Learn state
    auto& cal = processor.getAutoCalibrator();
    if (cal.isLearning())
    {
        const int pct = static_cast<int>(cal.getProgress() * 100.0f);
        autoCalBtn.setButtonText("LEARNING " + juce::String(pct) + "%");
    }
    else
    {
        autoCalBtn.setButtonText("AUTO CALIBRATE");
        ai_dsp::AutoCalibrator::SuggestedParams suggested;
        if (cal.fetchResult(suggested))
            processor.applyAutoCalibratedParams(suggested);
    }
}
