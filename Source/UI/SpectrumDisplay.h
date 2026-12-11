#pragma once

#include <JuceHeader.h>
#include <array>
#include "CustomLookAndFeel.h"

namespace ai_ui
{
    class SpectrumDisplay : public juce::Component
    {
    public:
        void updateData(const std::array<float, 128>& specDb, const std::array<float, 128>& grDb)
        {
            spectrum = specDb;
            gainReduction = grDb;
            repaint();
        }

        void paint(juce::Graphics& g) override
        {
            auto bounds = getLocalBounds().toFloat();
            g.setColour(juce::Colour(0xff101319));
            g.fillRoundedRectangle(bounds, 8.0f);
            g.setColour(Colours::panelBorder);
            g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);

            auto plot = bounds.reduced(34.0f, 18.0f);

            // Frequency & dB grid
            g.setColour(juce::Colour(0xff232a38));
            for (int db = -80; db <= 0; db += 20)
            {
                const float y = juce::jmap(static_cast<float>(db), -90.0f, 0.0f, plot.getBottom(), plot.getY());
                g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
                g.setColour(Colours::textMuted);
                g.setFont(10.5f);
                g.drawText(juce::String(db), 4, static_cast<int>(y) - 6, 26, 12, juce::Justification::centredRight);
                g.setColour(juce::Colour(0xff232a38));
            }

            const float freqLabels[] = { 30.0f, 100.0f, 300.0f, 1000.0f, 3000.0f, 5000.0f, 10000.0f, 20000.0f };
            const char* labelTxt[]   = { "30", "100", "300", "1k", "3k", "5k", "10k", "20k" };
            const float logMin = std::log(20.0f);
            const float logSpan = std::log(20000.0f / 20.0f);

            for (int i = 0; i < 8; ++i)
            {
                const float normX = (std::log(freqLabels[i]) - logMin) / logSpan;
                const float x = plot.getX() + normX * plot.getWidth();
                g.setColour(juce::Colour(0xff232a38));
                g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
                g.setColour(Colours::textMuted);
                g.setFont(10.5f);
                g.drawText(labelTxt[i], static_cast<int>(x) - 18, static_cast<int>(plot.getBottom()) + 2, 36, 12, juce::Justification::centred);
            }

            // Spectrum curve
            juce::Path specPath;
            juce::Path grPath;
            for (int i = 0; i < 128; ++i)
            {
                const float x = plot.getX() + (static_cast<float>(i) / 127.0f) * plot.getWidth();
                const float ySpec = juce::jmap(juce::jlimit(-90.0f, 0.0f, spectrum[i]), -90.0f, 0.0f, plot.getBottom(), plot.getY());
                const float yGr   = juce::jmap(juce::jlimit(0.0f, 12.0f, gainReduction[i]), 0.0f, 12.0f, plot.getY(), plot.getY() + plot.getHeight() * 0.45f);

                if (i == 0)
                {
                    specPath.startNewSubPath(x, ySpec);
                    grPath.startNewSubPath(x, plot.getY());
                    grPath.lineTo(x, yGr);
                }
                else
                {
                    specPath.lineTo(x, ySpec);
                    grPath.lineTo(x, yGr);
                }
            }

            // Fill Bark-Band De-Harshing Mask from top
            grPath.lineTo(plot.getRight(), plot.getY());
            grPath.closeSubPath();
            g.setColour(Colours::accentCyan.withAlpha(0.16f));
            g.fillPath(grPath);

            // Draw spectrum stroke + glow fill
            juce::Path specFill = specPath;
            specFill.lineTo(plot.getRight(), plot.getBottom());
            specFill.lineTo(plot.getX(), plot.getBottom());
            specFill.closeSubPath();

            juce::ColourGradient fillGrad(Colours::accentAmber.withAlpha(0.24f), 0.0f, plot.getY(),
                                          Colours::accentAmber.withAlpha(0.02f), 0.0f, plot.getBottom(), false);
            g.setGradientFill(fillGrad);
            g.fillPath(specFill);

            g.setColour(Colours::accentAmber);
            g.strokePath(specPath, juce::PathStrokeType(1.7f));

            // Title overlay
            g.setColour(Colours::accentCyan.withAlpha(0.85f));
            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText("BARK-BAND DE-HARSHING MASK & LIVE SPECTRUM",
                       static_cast<int>(plot.getX()) + 8, static_cast<int>(plot.getY()) + 4, 300, 16, juce::Justification::centredLeft);
        }

    private:
        std::array<float, 128> spectrum{};
        std::array<float, 128> gainReduction{};
    };
}
