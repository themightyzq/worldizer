#pragma once

#include <JuceHeader.h>
#include <zqsfx_ui/zqsfx_ui.h>
#include "../Plugin/PluginProcessor.h"

namespace Worldizer
{
/**
    Input and output level meters (audit N5), so Gain and Mix can be set by eye.

    Reads the processor's lock-free peak readings 30 times a second and draws them with
    zqsfx_ui PeakMeters: the bar jumps up at once and falls back at 24 dB a second. It is a
    display of live sound, so it rests (House "resting displays", zqsfx_ui RestClock): while
    hidden, or after 2 s below -80 dBFS on both input and output, its timer stops and it shows
    the dim ZQ SFX mark instead of two empty bars. The first loud block wakes it.
*/
class LevelMeters : public juce::Component,
                    private juce::Timer
{
public:
    explicit LevelMeters (WorldizerAudioProcessor& p)
        : processor (p),
          rest (*this, &p.activity, [this] (bool resting) { restingChanged (resting); })
    {
        setTitle ("Level meters");
        setDescription ("Input and output level.");
        for (auto* m : { &inMeter, &outMeter })
            addAndMakeVisible (*m);
        inMeter.setTooltip ("Input level, before the room.");
        inMeter.setTitle ("Input level");
        outMeter.setTooltip ("Output level, after the room and Output Gain.");
        outMeter.setTitle ("Output level");
        startTimerHz (30);
    }

    ~LevelMeters() override { stopTimer(); }

    bool isResting() const noexcept { return rest.isResting(); }

    /** Tests: one meter tick without waiting for the timer. */
    void tickForTesting() { timerCallback(); }
    float getInputDb() const noexcept  { return inDb; }
    float getOutputDb() const noexcept { return outDb; }

    void paint (juce::Graphics& g) override
    {
        if (rest.isResting())
        {
            zqsfx::ui::drawRestingMark (g, getLocalBounds().toFloat());
            return;
        }
        g.setColour (zqsfx::ui::colour::silkCaption);
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        g.drawText ("IN",  labelArea (inMeter),  juce::Justification::centred);
        g.drawText ("OUT", labelArea (outMeter), juce::Justification::centred);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        b.removeFromBottom (labelH);
        const int w = 12, gap = 14;
        auto pair = b.withSizeKeepingCentre (w * 2 + gap, b.getHeight());
        inMeter.setBounds (pair.removeFromLeft (w));
        pair.removeFromLeft (gap);
        outMeter.setBounds (pair.removeFromLeft (w));
    }

private:
    static constexpr int labelH = 12;
    static constexpr float floorDb = -60.0f, fallDbPerTick = 24.0f / 30.0f;

    juce::Rectangle<int> labelArea (const juce::Component& meter) const
    {
        return { meter.getX() - 8, getHeight() - labelH, meter.getWidth() + 16, labelH };
    }

    static float follow (float shown, float linearPeak)
    {
        const float db = juce::Decibels::gainToDecibels (linearPeak, floorDb);
        return db >= shown ? db : juce::jmax (db, shown - fallDbPerTick);
    }

    void timerCallback() override
    {
        inDb  = follow (inDb,  processor.getAndResetInputPeak());
        outDb = follow (outDb, processor.getAndResetOutputPeak());
        inMeter.setLevelDb (inDb);
        outMeter.setLevelDb (outDb);
    }

    void restingChanged (bool resting)
    {
        inMeter.setVisible (! resting);
        outMeter.setVisible (! resting);
        if (resting)
        {
            stopTimer();
            inDb = outDb = floorDb;
        }
        else
        {
            // Peaks kept piling up (max-hold) while resting: drop them, or waking would show the
            // loudest moment of the whole rest.
            processor.getAndResetInputPeak();
            processor.getAndResetOutputPeak();
            startTimerHz (30);
        }
        repaint();
    }

    WorldizerAudioProcessor& processor;
    zqsfx::ui::PeakMeter inMeter, outMeter;
    float inDb = floorDb, outDb = floorDb;
    zqsfx::ui::RestClock rest; // last: its callback touches the members above

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelMeters)
};
} // namespace Worldizer
