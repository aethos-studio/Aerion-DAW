#include "AudioAnalysis.h"

// Not part of tracktion_engine.h; the engine includes it in its own build.
// SoundTouch's BPMDetect is always compiled into the engine
// (tracktion_engine_timestretch.cpp), so this only declares it.
#include <tracktion_engine/timestretch/tracktion_TempoDetect.h>

namespace Aerion::AI::Analysis
{
    namespace
    {
        // Krumhansl & Kessler (1982) probe-tone profiles, tonic first.
        constexpr std::array<float, 12> majorProfile { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f,
                                                       2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
        constexpr std::array<float, 12> minorProfile { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f,
                                                       2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

        constexpr double lowestHz  = 65.0;    // C2
        constexpr double highestHz = 2100.0;  // about C7

        float pearson (const Chroma& x, const std::array<float, 12>& profile, int rotation)
        {
            double mx = 0.0, my = 0.0;
            for (int i = 0; i < 12; ++i)
            {
                mx += x[(size_t) i];
                my += profile[(size_t) i];
            }
            mx /= 12.0;
            my /= 12.0;

            double sxy = 0.0, sxx = 0.0, syy = 0.0;
            for (int i = 0; i < 12; ++i)
            {
                const double dx = x[(size_t) ((i + rotation) % 12)] - mx;
                const double dy = profile[(size_t) i] - my;
                sxy += dx * dy;
                sxx += dx * dx;
                syy += dy * dy;
            }
            return sxx > 0.0 && syy > 0.0 ? (float) (sxy / std::sqrt (sxx * syy)) : 0.0f;
        }
    }

    ChromaFrames chromaFrames (const float* mono, int numSamples, double sampleRate, Progress* progress)
    {
        ChromaFrames result;
        if (mono == nullptr || numSamples <= 0 || sampleRate <= 0.0)
            return result;

        // About 0.37 s windows: 16384 samples at 44.1 / 48 kHz, enough to tell
        // semitones apart at the bottom of the range (2.7 Hz per bin).
        const int order = juce::jlimit (10, 16, (int) std::round (std::log2 (sampleRate * 0.37)));
        const int size  = 1 << order;
        const int hop   = size / 4;
        result.hopSeconds = hop / sampleRate;
        result.firstCentre = 0.5 * size / sampleRate;

        // Each FFT bin in range goes to its nearest pitch class, weighted down
        // the further it is from the semitone's centre.
        struct BinMap { int bin; int pitchClass; float weight; };
        std::vector<BinMap> map;
        for (int b = 1; b < size / 2; ++b)
        {
            const double hz = b * sampleRate / size;
            if (hz < lowestHz || hz > highestHz)
                continue;
            const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
            const double nearest = std::round (midi);
            const float weight = (float) (1.0 - 2.0 * std::abs (midi - nearest));
            map.push_back ({ b, (((int) nearest % 12) + 12) % 12, weight * weight });
        }

        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

        std::vector<float> energies;
        const int frames = numSamples <= size ? 1 : 1 + (numSamples - size + hop - 1) / hop;
        for (int f = 0; f < frames; ++f)
        {
            if (progress != nullptr)
            {
                if (progress->shouldCancel())
                    return {};
                if ((f & 63) == 0)
                    progress->set ((double) f / frames);
            }

            const int start = f * hop;
            double energy = 0.0;
            for (int i = 0; i < size; ++i)
            {
                const float s = start + i < numSamples ? mono[start + i] : 0.0f;
                buffer[(size_t) i] = s * window[(size_t) i];
                energy += (double) s * s;
            }
            std::fill (buffer.begin() + size, buffer.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

            Chroma c {};
            for (const auto& m : map)
                c[(size_t) m.pitchClass] += m.weight * buffer[(size_t) m.bin];

            // Log compression, so one loud note does not drown the rest.
            for (auto& v : c)
                v = std::log1p (100.0f * v / (float) size);

            result.frames.push_back (c);
            energies.push_back ((float) energy);
        }

        // Frames 60 dB below the loudest count as silence; the rest are
        // normalised so every moment of the music weighs the same.
        const float loudest = energies.empty() ? 0.0f : *std::max_element (energies.begin(), energies.end());
        for (size_t f = 0; f < result.frames.size(); ++f)
        {
            auto& c = result.frames[f];
            const float peak = *std::max_element (c.begin(), c.end());
            if (energies[f] < loudest * 1.0e-6f || peak <= 0.0f)
                c.fill (0.0f);
            else
                for (auto& v : c)
                    v /= peak;
        }
        return result;
    }

    Chroma total (const ChromaFrames& frames)
    {
        Chroma sum {};
        for (const auto& c : frames.frames)
            for (int i = 0; i < 12; ++i)
                sum[(size_t) i] += c[(size_t) i];
        return sum;
    }

    Chroma chromaFromNotes (const std::vector<Note>& notes)
    {
        Chroma c {};
        for (const auto& n : notes)
            c[(size_t) (((n.pitch % 12) + 12) % 12)] += (float) n.length * juce::jlimit (0.05f, 1.0f, n.velocity);
        return c;
    }

    bool KeyResult::isRelativeAmbiguous() const noexcept
    {
        if (! isValid() || altRoot < 0 || minor == altMinor)
            return false;
        // The relative minor's tonic is 3 semitones below the major's.
        const int majorRoot = minor ? altRoot : root;
        const int minorRoot = minor ? root : altRoot;
        return (majorRoot + 9) % 12 == minorRoot && score - altScore < 0.1f;
    }

    KeyResult keyFromChroma (const Chroma& chroma)
    {
        KeyResult r;
        if (*std::max_element (chroma.begin(), chroma.end()) <= 0.0f)
            return r;

        struct Candidate { int root; bool minor; float score; };
        std::vector<Candidate> all;
        for (int root = 0; root < 12; ++root)
        {
            all.push_back ({ root, false, pearson (chroma, majorProfile, root) });
            all.push_back ({ root, true,  pearson (chroma, minorProfile, root) });
        }
        std::sort (all.begin(), all.end(), [] (const Candidate& a, const Candidate& b) { return a.score > b.score; });

        r.root = all[0].root;     r.minor = all[0].minor;     r.score = all[0].score;
        r.altRoot = all[1].root;  r.altMinor = all[1].minor;  r.altScore = all[1].score;
        return r;
    }

    ChromaFrames chromaFramesFromNotes (const std::vector<TimedNote>& notes, double hopSeconds)
    {
        ChromaFrames result;
        result.hopSeconds = hopSeconds;
        result.firstCentre = 0.5 * hopSeconds;
        double end = 0.0;
        for (const auto& n : notes)
            end = juce::jmax (end, n.start + n.length);
        if (hopSeconds <= 0.0 || end <= 0.0)
            return result;

        result.frames.assign ((size_t) std::ceil (end / hopSeconds), Chroma {});
        for (const auto& n : notes)
        {
            if (n.length <= 0.0)
                continue;
            const int pc = ((n.pitch % 12) + 12) % 12;
            const int first = juce::jmax (0, (int) std::floor (n.start / hopSeconds));
            const int last  = juce::jmin ((int) result.frames.size() - 1, (int) std::ceil ((n.start + n.length) / hopSeconds) - 1);
            for (int f = first; f <= last; ++f)
            {
                // The part of the frame the note sounds in.
                const double from = juce::jmax (n.start, f * hopSeconds);
                const double to   = juce::jmin (n.start + n.length, (f + 1) * hopSeconds);
                if (to > from)
                    result.frames[(size_t) f][(size_t) pc] += (float) ((to - from) / hopSeconds) * juce::jmax (0.05f, n.velocity);
            }
        }
        for (auto& c : result.frames)
        {
            const float peak = *std::max_element (c.begin(), c.end());
            if (peak > 0.0f)
                for (auto& v : c)
                    v /= peak;
        }
        return result;
    }

    std::vector<ChordSegment> chordsFromChroma (const ChromaFrames& input, double minSeconds)
    {
        const int numFrames = (int) input.frames.size();
        if (numFrames == 0 || input.hopSeconds <= 0.0)
            return {};

        // States 0..11 major on that root, 12..23 minor, 24 no chord.
        constexpr int numStates = 25, noChord = 24;
        auto stateScore = [] (const Chroma& c, int state) -> float
        {
            double norm = 0.0;
            for (auto v : c)
                norm += (double) v * v;
            if (norm <= 0.0)
                return state == noChord ? 1.0f : 0.0f;   // silence
            if (state == noChord)
                return 0.5f;                              // what a chord has to beat
            const int root = state % 12;
            const int third = root + (state < 12 ? 4 : 3);
            const int fifth = root + 7;
            const double dot = c[(size_t) root] + c[(size_t) (third % 12)] + c[(size_t) (fifth % 12)];
            return (float) (dot / (std::sqrt (norm) * std::sqrt (3.0)));   // cosine with the triad
        };

        // Changing chord costs what about half a second of a clearly better
        // match (0.25 per frame higher) earns, whatever the frame rate.
        const float changeCost = (float) (0.25 * 0.5 / input.hopSeconds);

        std::vector<float> score ((size_t) numFrames * numStates);
        for (int f = 0; f < numFrames; ++f)
            for (int s = 0; s < numStates; ++s)
                score[(size_t) (f * numStates + s)] = stateScore (input.frames[(size_t) f], s);

        std::vector<float> best (numStates), next (numStates);
        std::vector<int> from ((size_t) numFrames * numStates, 0);
        for (int s = 0; s < numStates; ++s)
            best[(size_t) s] = score[(size_t) s];
        for (int f = 1; f < numFrames; ++f)
        {
            const int top = (int) (std::max_element (best.begin(), best.end()) - best.begin());
            for (int s = 0; s < numStates; ++s)
            {
                const float stay = best[(size_t) s], change = best[(size_t) top] - changeCost;
                // On a tie (a rest between chords) the change comes as late as
                // possible: a chord holds through a rest until the next one plays.
                const bool keep = stay > change;
                next[(size_t) s] = (keep ? stay : change) + score[(size_t) (f * numStates + s)];
                from[(size_t) (f * numStates + s)] = keep ? s : top;
            }
            std::swap (best, next);
        }

        std::vector<int> path ((size_t) numFrames);
        path.back() = (int) (std::max_element (best.begin(), best.end()) - best.begin());
        for (int f = numFrames - 1; f > 0; --f)
            path[(size_t) (f - 1)] = from[(size_t) (f * numStates + path[(size_t) f])];

        // Frame f stands for the time between the middles of its neighbours.
        auto boundary = [&] (int f) { return f <= 0 ? 0.0 : input.firstCentre + (f - 0.5) * input.hopSeconds; };

        std::vector<ChordSegment> segments;
        for (int f = 0; f < numFrames;)
        {
            int g = f;
            double sum = 0.0;
            while (g < numFrames && path[(size_t) g] == path[(size_t) f])
                sum += score[(size_t) (g * numStates + path[(size_t) g])], ++g;
            ChordSegment seg;
            seg.start = boundary (f);
            seg.end   = boundary (g == numFrames ? numFrames : g);
            if (g == numFrames)
                seg.end = input.firstCentre + (numFrames - 0.5) * input.hopSeconds;
            const int s = path[(size_t) f];
            seg.root  = s == noChord ? -1 : s % 12;
            seg.minor = s >= 12 && s < noChord;
            seg.score = s == noChord ? 0.0f : (float) (sum / (g - f));
            segments.push_back (seg);
            f = g;
        }

        // Short segments go to the one before (or after, at the start); then
        // equal neighbours are joined.
        std::vector<ChordSegment> joined;
        for (const auto& seg : segments)
        {
            if (! joined.empty() && seg.end - seg.start < minSeconds)
                joined.back().end = seg.end;
            else
                joined.push_back (seg);
        }
        if (joined.size() > 1 && joined.front().end - joined.front().start < minSeconds)
        {
            joined[1].start = joined.front().start;
            joined.erase (joined.begin());
        }
        std::vector<ChordSegment> out;
        for (const auto& seg : joined)
        {
            if (! out.empty() && out.back().root == seg.root && out.back().minor == seg.minor)
                out.back().end = seg.end;
            else
                out.push_back (seg);
        }
        return out;
    }

    juce::String chordName (int root, bool minor)
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        if (root < 0 || root > 11)
            return "N.C.";
        return juce::String (names[root]) + (minor ? "m" : "");
    }

    juce::String keyName (int root, bool minor)
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        if (root < 0 || root > 11)
            return "Unknown";
        return juce::String (names[root]) + (minor ? " minor" : " major");
    }

    TempoResult detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, Progress* progress)
    {
        TempoResult result;
        const int channels = juce::jmin (2, audio.getNumChannels());
        if (channels == 0 || audio.getNumSamples() == 0 || sampleRate <= 0.0)
            return result;

        tracktion::TempoDetect detector (channels, sampleRate);
        constexpr int block = 65536;
        const int total = audio.getNumSamples();
        for (int start = 0; start < total; start += block)
        {
            if (progress != nullptr)
            {
                if (progress->shouldCancel())
                    return {};
                progress->set ((double) start / total);
            }
            const int n = juce::jmin (block, total - start);
            const float* channelPointers[2] = { audio.getReadPointer (0, start),
                                                audio.getReadPointer (channels - 1, start) };
            detector.processSection (channelPointers, n);
        }

        const double bpm = detector.finishAndDetect();
        if (bpm <= 0.0)
            return result;
        result.bpm  = std::abs (bpm - std::round (bpm)) < 0.3 ? std::round (bpm) : bpm;
        result.sure = detector.isBpmSensible();
        return result;
    }
}
