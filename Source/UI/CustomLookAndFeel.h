#pragma once

#include <JuceHeader.h>

namespace ai_ui
{
    namespace Colours
    {
        const juce::Colour bgDark      (0xff14171d);
        const juce::Colour panelBg     (0xff1c2029);
        const juce::Colour panelBorder (0xff2c3342);
        const juce::Colour textPrimary (0xffe8edf5);
        const juce::Colour textMuted   (0xff8e99ad);
        const juce::Colour accentCyan  (0xff38bdf8);
        const juce::Colour accentAmber (0xfff59e0b);
        const juce::Colour accentGreen (0xff10b981);
    }

    class StudioLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        StudioLookAndFeel()
        {
            setColour(juce::ResizableWindow::backgroundColourId, Colours::bgDark);
            setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff232834));
            setColour(juce::ComboBox::outlineColourId, Colours::panelBorder);
            setColour(juce::ComboBox::textColourId, Colours::textPrimary);
            setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff1e232e));
            setColour(juce::PopupMenu::textColourId, Colours::textPrimary);
            setColour(juce::PopupMenu::highlightedBackgroundColourId, Colours::accentCyan.withAlpha(0.25f));
            setColour(juce::TextButton::buttonColourId, juce::Colour(0xff232834));
            setColour(juce::TextButton::buttonOnColourId, Colours::accentCyan.withAlpha(0.30f));
            setColour(juce::TextButton::textColourOffId, Colours::textPrimary);
            setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        }

        void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                              float sliderPosProportional, float rotaryStartAngle,
                              float rotaryEndAngle, juce::Slider& slider) override
        {
            const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                       static_cast<float>(width), static_cast<float>(height)).reduced(6.0f);
            const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
            const auto centre = bounds.getCentre();
            const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

            const bool isWarm = slider.getProperties().getWithDefault("warm", false);
            const auto accent = isWarm ? Colours::accentAmber : Colours::accentCyan;

            // Outer track arc
            juce::Path bgArc;
            bgArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                                rotaryStartAngle, rotaryEndAngle, true);
            g.setColour(juce::Colour(0xff2a3140));
            g.strokePath(bgArc, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Active value arc
            const bool isBipolar = slider.getMinimum() < 0.0;
            const float zeroAngle = isBipolar ? (rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle)) : rotaryStartAngle;
            juce::Path valArc;
            valArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                                 std::min(zeroAngle, angle), std::max(zeroAngle, angle), true);
            g.setColour(accent);
            g.strokePath(valArc, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Metallic dark knob body
            const float knobR = radius * 0.72f;
            juce::ColourGradient grad(juce::Colour(0xff343c4d), centre.x, centre.y - knobR,
                                      juce::Colour(0xff191d26), centre.x, centre.y + knobR, false);
            g.setGradientFill(grad);
            g.fillEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);

            g.setColour(juce::Colour(0xff475266));
            g.drawEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.2f);

            // Indicator pointer
            juce::Path pointer;
            pointer.addRoundedRectangle(-1.8f, -knobR + 4.0f, 3.6f, knobR * 0.42f, 1.5f);
            g.setColour(accent);
            g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
        }
    };
}
