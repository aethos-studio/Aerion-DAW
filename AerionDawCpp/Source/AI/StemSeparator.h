#pragma once
#include <JuceHeader.h>
#include "OnnxRuntime.h"

// Stem Separation with HTDemucs (MIT, Meta): drums, bass, other, vocals.
//
// The ONNX graph (Tools/LocalAI/export_htdemucs.py) holds the network only;
// the STFT before it and the iSTFT after it are done here, exactly as
// demucs's HTDemucs._spec / _ispec do them, and the song is cut into
// overlapping segments and joined again as demucs.apply.apply_model does
// (triangle weights, 25 % overlap).
namespace Aerion::AI
{
    class StemSeparator
    {
    public:
        static constexpr double sampleRate = 44100.0;   // the model's rate
        static constexpr int    fftSize    = 4096;
        static constexpr int    hopSize    = fftSize / 4;
        static constexpr int    bins       = fftSize / 2;  // the Nyquist bin is dropped

        /** Frames of one segment's spectrogram: ceil (length / hop). */
        static int framesFor (int length) noexcept   { return (length + hopSize - 1) / hopSize; }

        /** Spectrogram of one stereo segment, laid out as the graph's "mag" input:
            [channel 0 re, channel 0 im, channel 1 re, channel 1 im][bin][frame],
            4 * bins * framesFor (length) floats. */
        static void forward (const float* const* channels, int length, float* mag);

        /** One source's spectrogram (same layout) back to two channels of `length`
            samples, added to `out`. */
        static void inverseAdd (const float* spec, int length, float* const* out);

        /** Every channel of `audio` from `from` to `to` Hz, `outLength` samples
            long (0: the length the ratio gives). Low-passed below the lower of the
            two Nyquist frequencies, forwards and backwards so nothing moves in time. */
        static juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& audio,
                                                  double from, double to, int outLength = 0);

       #if AERION_LOCAL_AI
        /** Loads the model. Throws as OnnxSession does. */
        explicit StemSeparator (const juce::File& modelFile,
                                int threads = OnnxSession::defaultThreadCount());

        static juce::StringArray sourceNames()   { return { "Drums", "Bass", "Other", "Vocals" }; }
        int segmentLength() const noexcept       { return segment; }

        /** How much neighbouring segments overlap, cross-faded. Demucs uses 0.25. */
        static constexpr double defaultOverlap = 0.25;

        /** Enough to tell what plays when, with a fifth fewer segments to run. */
        static constexpr double quickOverlap = 0.05;

        /** How many segments to work on at once. Two are about a fifth faster than
            one on 8 cores and give the same stems, but need 2.2 GB more memory. */
        static int defaultLanes();

        /** Separates stereo audio at 44.1 kHz. Returns one stereo buffer per
            source, or nothing when `progress` was cancelled. Run it on a worker;
            with two lanes, `progress` is also set from a second thread, never from
            both at once. */
        std::vector<juce::AudioBuffer<float>> separate (const juce::AudioBuffer<float>& mix,
                                                        Progress* progress = nullptr,
                                                        double overlap = defaultOverlap,
                                                        int lanes = defaultLanes());

    private:
        OnnxSession session;
        int segment = 0, frames = 0, sources = 4;
       #endif
    };
}
