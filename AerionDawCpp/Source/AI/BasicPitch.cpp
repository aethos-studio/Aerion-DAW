#include "BasicPitch.h"

#include <numeric>

namespace Aerion::AI::BasicPitch
{
    //==============================================================================
    // Cache file: "ABP1", frames (int32), then note, onset and contour as float32.
    static constexpr char magic[4] = { 'A', 'B', 'P', '1' };

    bool Activations::save (const juce::File& file) const
    {
        if (isEmpty() || ! file.getParentDirectory().createDirectory())
            return false;

        // Written to a temporary file and moved, so a crash never leaves half a file.
        juce::TemporaryFile temp (file);
        {
            juce::FileOutputStream out (temp.getFile());
            if (! out.openedOk())
                return false;
            out.write (magic, 4);
            out.writeInt (numFrames);
            for (auto* v : { &note, &onset, &contour })
                out.write (v->data(), v->size() * sizeof (float));
            out.flush();
            if (out.getStatus().failed())
                return false;
        }
        return temp.overwriteTargetFileWithTemporary();
    }

    Activations Activations::load (const juce::File& file)
    {
        juce::FileInputStream in (file);
        if (! in.openedOk())
            return {};

        char head[4] {};
        if (in.read (head, 4) != 4 || std::memcmp (head, magic, 4) != 0)
            return {};

        Activations a;
        a.numFrames = in.readInt();
        if (a.numFrames <= 0
            || in.getTotalLength() != 8 + (juce::int64) a.numFrames * (numPitches * 2 + contourBins) * (juce::int64) sizeof (float))
            return {};

        a.note.resize ((size_t) a.numFrames * numPitches);
        a.onset.resize ((size_t) a.numFrames * numPitches);
        a.contour.resize ((size_t) a.numFrames * contourBins);
        for (auto* v : { &a.note, &a.onset, &a.contour })
        {
            const auto bytes = (int) (v->size() * sizeof (float));
            if (in.read (v->data(), bytes) != bytes)
                return {};
        }
        return a;
    }

    //==============================================================================
    namespace
    {
        constexpr int energyTolerance = 11;   // frames below the threshold that still end a note

        // Basic Pitch's get_infered_onsets: onsets where the note activation jumps.
        void inferOnsets (std::vector<float>& onsets, const std::vector<float>& frames, int numFrames)
        {
            constexpr int nDiff = 2;
            std::vector<float> diff (frames.size(), 0.0f);
            float maxDiff = 0.0f;
            for (int t = nDiff; t < numFrames; ++t)
                for (int p = 0; p < numPitches; ++p)
                {
                    const auto here = frames[(size_t) (t * numPitches + p)];
                    float d = std::numeric_limits<float>::max();
                    for (int n = 1; n <= nDiff; ++n)
                        d = std::min (d, here - frames[(size_t) ((t - n) * numPitches + p)]);
                    d = std::max (d, 0.0f);
                    diff[(size_t) (t * numPitches + p)] = d;
                    maxDiff = std::max (maxDiff, d);
                }

            if (maxDiff <= 0.0f)
                return;
            const float maxOnset = *std::max_element (onsets.begin(), onsets.end());
            const float scale = maxOnset / maxDiff;   // the same maximum as the onsets
            for (size_t i = 0; i < onsets.size(); ++i)
                onsets[i] = std::max (onsets[i], diff[i] * scale);
        }

        // Basic Pitch's get_pitch_bends for one note: the contour peak near the
        // note's pitch, frame by frame, in thirds of a semitone.
        std::vector<int> pitchBends (const Activations& a, int startFrame, int endFrame, int pitch)
        {
            constexpr int tolerance = 25;
            constexpr int windowLength = tolerance * 2 + 1;
            static const auto gaussian = []
            {
                std::array<float, (size_t) windowLength> g {};
                for (int n = 0; n < windowLength; ++n)
                {
                    const double x = (n - tolerance) / 5.0;
                    g[(size_t) n] = (float) std::exp (-0.5 * x * x);
                }
                return g;
            }();

            const int bin   = 3 * (pitch - lowestPitch);
            const int first = std::max (bin - tolerance, 0);
            const int last  = std::min (contourBins, bin + tolerance + 1);
            const int gaussianFirst = std::max (0, tolerance - bin);
            const int shift = tolerance - std::max (0, tolerance - bin);

            std::vector<int> bends;
            bends.reserve ((size_t) std::max (0, endFrame - startFrame));
            for (int t = startFrame; t < endFrame; ++t)
            {
                const float* row = a.contour.data() + (size_t) t * contourBins;
                int best = 0;
                float bestValue = -1.0f;
                for (int b = first; b < last; ++b)
                {
                    const float v = row[b] * gaussian[(size_t) (gaussianFirst + b - first)];
                    if (v > bestValue)
                    {
                        bestValue = v;
                        best = b - first;
                    }
                }
                bends.push_back (best - shift);
            }
            return bends;
        }
    }

    std::vector<Note> extractNotes (const Activations& a, const Settings& s)
    {
        std::vector<Note> notes;
        const int n = a.numFrames;
        if (n < 3 || (int) a.note.size() != n * numPitches || (int) a.onset.size() != n * numPitches)
            return notes;

        auto frames = a.note;
        auto onsets = a.onset;
        const auto at = [] (int t, int p) { return (size_t) (t * numPitches + p); };

        // constrain_frequency
        const int lowIdx  = juce::jlimit (0, numPitches, s.lowestNote - lowestPitch);
        const int highIdx = juce::jlimit (-1, numPitches - 1, s.highestNote - lowestPitch);
        for (int t = 0; t < n; ++t)
            for (int p = 0; p < numPitches; ++p)
                if (p < lowIdx || p > highIdx)
                    frames[at (t, p)] = onsets[at (t, p)] = 0.0f;

        if (s.inferOnsets)
            inferOnsets (onsets, frames, n);

        const int minLength = juce::roundToInt (s.minNoteMs / 1000.0 * (sampleRate / hop));
        auto remaining = frames;

        auto addNote = [&] (int start, int end, int p)
        {
            Note note;
            note.startFrame = start;
            note.endFrame = end;
            note.pitch = p + lowestPitch;
            double sum = 0.0;
            for (int t = start; t < end; ++t)
                sum += frames[at (t, p)];
            note.amplitude = (float) (sum / (end - start));
            notes.push_back (std::move (note));
        };

        auto clearAround = [&] (int t, int p)
        {
            remaining[at (t, p)] = 0.0f;
            if (p < numPitches - 1) remaining[at (t, p + 1)] = 0.0f;
            if (p > 0)              remaining[at (t, p - 1)] = 0.0f;
        };

        // Onset peaks (a strict local maximum in time) at or above the threshold,
        // taken backwards in time as Basic Pitch does.
        for (int t = n - 2; t >= 1; --t)
            for (int p = numPitches - 1; p >= 0; --p)
            {
                const float o = onsets[at (t, p)];
                if (o < s.onsetThreshold || ! (o > onsets[at (t - 1, p)] && o > onsets[at (t + 1, p)]))
                    continue;

                int i = t + 1, k = 0;   // k: frames since the energy dropped
                while (i < n - 1 && k < energyTolerance)
                {
                    k = remaining[at (i, p)] < s.frameThreshold ? k + 1 : 0;
                    ++i;
                }
                i -= k;
                if (i - t <= minLength)
                    continue;

                for (int f = t; f < i; ++f)
                    clearAround (f, p);
                addNote (t, i, p);
            }

        // The "melodia trick": follow what energy is left from its loudest point,
        // in both directions. Values are only ever cleared, so the loudest left
        // is the first uncleared one in descending order (ties: earliest first).
        if (s.melodiaTrick)
        {
            std::vector<int> order;
            for (int i = 0; i < (int) remaining.size(); ++i)
                if (remaining[(size_t) i] > s.frameThreshold)
                    order.push_back (i);
            std::stable_sort (order.begin(), order.end(),
                              [&] (int x, int y) { return remaining[(size_t) x] > remaining[(size_t) y]; });

            for (int idx : order)
            {
                if (remaining[(size_t) idx] <= s.frameThreshold)
                    continue;
                const int mid = idx / numPitches, p = idx % numPitches;
                remaining[(size_t) idx] = 0.0f;

                int i = mid + 1, k = 0;
                while (i < n - 1 && k < energyTolerance)
                {
                    k = remaining[at (i, p)] < s.frameThreshold ? k + 1 : 0;
                    clearAround (i, p);
                    ++i;
                }
                const int end = i - 1 - k;

                i = mid - 1;
                k = 0;
                while (i > 0 && k < energyTolerance)
                {
                    k = remaining[at (i, p)] < s.frameThreshold ? k + 1 : 0;
                    clearAround (i, p);
                    --i;
                }
                const int start = i + 1 + k;

                if (end - start <= minLength)
                    continue;
                addNote (start, end, p);
            }
        }

        for (auto& note : notes)
        {
            note.start = Activations::frameTime (note.startFrame);
            note.end   = Activations::frameTime (note.endFrame);
            if (s.pitchBends && (int) a.contour.size() == n * contourBins)
                note.bends = pitchBends (a, note.startFrame, note.endFrame, note.pitch);
        }

        std::sort (notes.begin(), notes.end(), [] (const Note& x, const Note& y)
        {
            return x.startFrame != y.startFrame ? x.startFrame < y.startFrame : x.pitch < y.pitch;
        });
        return notes;
    }

    //==============================================================================
    std::vector<float> toModelRate (const juce::AudioBuffer<float>& audio, int numSamples, double rate)
    {
        numSamples = juce::jmin (numSamples, audio.getNumSamples());
        const int channels = audio.getNumChannels();
        if (numSamples <= 0 || channels <= 0 || rate <= 0.0)
            return {};

        std::vector<float> mono ((size_t) numSamples, 0.0f);
        for (int c = 0; c < channels; ++c)
        {
            const float* src = audio.getReadPointer (c);
            for (int i = 0; i < numSamples; ++i)
                mono[(size_t) i] += src[i] / (float) channels;
        }

        if (std::abs (rate - sampleRate) < 0.5)
            return mono;

        if (rate > sampleRate)
        {
            // Low-pass below the new Nyquist, forwards and backwards so nothing moves in time.
            auto sections = juce::dsp::FilterDesign<float>::designIIRLowpassHighOrderButterworthMethod (
                (float) (0.45 * sampleRate), rate, 8);
            for (int pass = 0; pass < 2; ++pass)
            {
                for (auto* coeffs : sections)
                {
                    juce::dsp::IIR::Filter<float> filter (coeffs);
                    for (auto& x : mono)
                        x = filter.processSample (x);
                }
                std::reverse (mono.begin(), mono.end());
            }
        }

        const double ratio = rate / sampleRate;
        const int outLength = (int) std::floor (numSamples / ratio);
        std::vector<float> out ((size_t) outLength, 0.0f);
        mono.resize (mono.size() + 8, 0.0f);   // room for the interpolator's look-ahead
        juce::LagrangeInterpolator interpolator;
        interpolator.process (ratio, mono.data(), out.data(), outLength);
        return out;
    }

    //==============================================================================
   #if AERION_LOCAL_AI
    Activations infer (const std::vector<float>& audio, const juce::File& modelFile, Progress& progress)
    {
        OnnxSession session (modelFile);

        // Half the overlap of silence in front, then windows a hop apart.
        const int pad = overlapFrames * hop / 2;
        const int total = (int) audio.size() + pad;
        const int windows = juce::jmax (1, (total + windowHop - 1) / windowHop);
        const int outFrames = (int) std::floor ((double) audio.size() * 86.0 / sampleRate);   // as Basic Pitch trims

        Activations a;
        a.numFrames = outFrames;
        a.note.assign ((size_t) outFrames * numPitches, 0.0f);
        a.onset.assign ((size_t) outFrames * numPitches, 0.0f);
        a.contour.assign ((size_t) outFrames * contourBins, 0.0f);
        if (outFrames <= 0)
            return {};

        const std::vector<const char*> inNames  { "serving_default_input_2:0" };
        const std::vector<const char*> outNames { "StatefulPartitionedCall:1",    // note
                                                  "StatefulPartitionedCall:2",    // onset
                                                  "StatefulPartitionedCall:0" };  // contour
        auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);

        constexpr int batch = 8;
        std::vector<float> input;
        for (int first = 0; first < windows; first += batch)
        {
            if (progress.shouldCancel())
                return {};
            progress.set ((double) first / windows, "Converting to MIDI");

            const int count = juce::jmin (batch, windows - first);
            input.assign ((size_t) count * windowSamples, 0.0f);
            for (int b = 0; b < count; ++b)
            {
                const int start = (first + b) * windowHop - pad;   // in `audio`
                for (int i = 0; i < windowSamples; ++i)
                {
                    const int s = start + i;
                    if (s >= 0 && s < (int) audio.size())
                        input[(size_t) (b * windowSamples + i)] = audio[(size_t) s];
                }
            }

            const std::array<int64_t, 3> dims { count, windowSamples, 1 };
            std::vector<Ort::Value> inputs;
            inputs.push_back (Ort::Value::CreateTensor<float> (memory, input.data(), input.size(), dims.data(), dims.size()));

            std::vector<Ort::Value> outputs;
            try
            {
                outputs = session.run (inNames, inputs, outNames, &progress);
            }
            catch (...)
            {
                if (progress.shouldCancel())
                    return {};
                throw;
            }

            if (outputs.size() != 3)
                throw std::runtime_error ("The Basic Pitch model returned an unexpected result.");
            for (size_t o = 0; o < 3; ++o)
            {
                const auto shape = outputs[o].GetTensorTypeAndShapeInfo().GetShape();
                const int bins = o == 2 ? contourBins : numPitches;
                if (shape.size() != 3 || shape[0] != count || shape[1] != windowFrames || shape[2] != bins)
                    throw std::runtime_error ("This is not a Basic Pitch model Aerion can run.");
            }

            // Keep the middle of each window: half the overlap off either side.
            for (int b = 0; b < count; ++b)
            {
                const int firstFrame = (first + b) * keptFrames;
                for (size_t o = 0; o < 3; ++o)
                {
                    const int bins = o == 2 ? contourBins : numPitches;
                    auto& dst = o == 0 ? a.note : o == 1 ? a.onset : a.contour;
                    const float* src = outputs[o].GetTensorData<float>()
                                     + ((size_t) b * windowFrames + overlapFrames / 2) * (size_t) bins;
                    const int frames = juce::jmin (keptFrames, outFrames - firstFrame);
                    if (frames > 0)
                        std::copy (src, src + (size_t) frames * bins, dst.begin() + (std::ptrdiff_t) ((size_t) firstFrame * bins));
                }
            }
        }

        progress.set (1.0, "Converting to MIDI");
        return a;
    }
   #endif
}
