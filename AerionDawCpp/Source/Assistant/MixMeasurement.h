#pragma once
#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>

class AudioEngineManager;

// Measures how the project sounds, for the assistant: it cannot hear, so it
// mixes by numbers.
namespace Aerion::Assistant
{
    struct MixStats
    {
        bool silent = true;                 // nothing above -90 dBFS; the rest then means nothing
        double lufs = 0, loudestLufs = 0;   // integrated, and the loudest 3 seconds
        double truePeakDb = 0, crestDb = 0; // crest: peak above RMS
        double correlation = 1;             // -1 to 1; mono reads 1
        double widthDb = -100;              // side relative to mid
        static constexpr int kBands = 6;
        /** The energy of each band relative to the whole, in dB. */
        double bandDb[kBands] {};
        /** Edges in Hz: band i goes from [i] to [i + 1]. */
        static constexpr float kEdges[kBands + 1] = { 20, 60, 250, 500, 2000, 6000, 20000 };
    };
    MixStats measure (juce::AudioFormatReader&);

    /** Renders a part of the project in the background, silently and without
        touching it, once for each of the targets, and measures it. One at a
        time per engine; a new one ends the one before without an answer.
        Message thread. */
    struct Measured { juce::String error; std::vector<MixStats> stats; };
    /** Targets are indexes in te::getAllTracks, or -1 for the whole mix. */
    void measureMix (AudioEngineManager&, const std::vector<int>& targets, double startSeconds, double endSeconds,
                     std::function<void (const Measured&)> done);
}
