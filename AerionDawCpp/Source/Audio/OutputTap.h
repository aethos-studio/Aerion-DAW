#pragma once

#include <JuceHeader.h>
#include "LoudnessMeter.h"
#include "OutputAnalysers.h"

// Feeds the output analysers (loudness, spectrum, phase correlation, the
// master meter's peak) with the master bus: after the master inserts and the
// master fader. In the app a MasterTapNode calls measure() on the master
// chain, before Tracktion adds the metronome click, so the click is never
// measured. Only the first two channels are measured. Nothing is added to the
// Edit, so projects are unchanged.

namespace Aerion
{

class OutputTap : public juce::AudioProcessor
{
public:
    OutputTap (LoudnessAnalyser& l, SpectrumAnalyser& s, CorrelationMeter& c, OutputPeak* p = nullptr)
        : loudness (l), spectrum (s), correlation (c), peak (p) {}

    const juce::String getName() const override                     { return "Aerion Output Tap"; }

    void prepareToPlay (double sampleRate, int) override
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        preparedRate = sr;
        loudness.prepare (sr, 2);
        spectrum.prepare (sr);
        correlation.prepare (sr);
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        measure (buffer.getArrayOfReadPointers(), juce::jmin (buffer.getNumChannels(), 2), buffer.getNumSamples());
    }

    /** Prepares the analysers only when the rate changes: the master tap node
        is prepared on every graph rebuild, which must not reset the loudness. */
    void prepareIfRateChanged (double sampleRate)
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        if (std::abs (preparedRate.exchange (sr) - sr) > 0.5)
            prepareToPlay (sr, 0);
    }

    /** Audio thread: feeds the analysers (first two channels). */
    void measure (const float* const* channels, int numChannels, int numSamples) noexcept
    {
        loudness.process (channels, numChannels, numSamples);
        spectrum.process (channels, numChannels, numSamples);
        correlation.process (channels, numChannels, numSamples);
        if (peak != nullptr)
            peak->process (channels, numChannels, numSamples);
    }

    double getTailLengthSeconds() const override                    { return 0.0; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    juce::AudioProcessorEditor* createEditor() override             { return nullptr; }
    bool hasEditor() const override                                 { return false; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    LoudnessAnalyser& loudness;
    SpectrumAnalyser& spectrum;
    CorrelationMeter& correlation;
    OutputPeak* peak = nullptr;
    std::atomic<double> preparedRate { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OutputTap)
};

} // namespace Aerion
