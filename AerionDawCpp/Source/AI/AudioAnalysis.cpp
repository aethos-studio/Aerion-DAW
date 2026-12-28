#include "AudioAnalysis.h"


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

    std::vector<float> analysisMono (const juce::AudioBuffer<float>& audio, int numSamples, double& rate)
    {
        numSamples = juce::jmin (numSamples, audio.getNumSamples());
        const int channels = juce::jmin (2, audio.getNumChannels());
        if (numSamples <= 0 || channels <= 0)
            return {};
        std::vector<float> mono ((size_t) numSamples);
        const float* l = audio.getReadPointer (0);
        const float* r = audio.getReadPointer (channels - 1);
        for (int i = 0; i < numSamples; ++i)
            mono[(size_t) i] = 0.5f * (l[i] + r[i]);

        while (rate >= 32000.0 && mono.size() > 16)
        {
            // Below the new Nyquist; one direction is enough here (the delay is
            // a fraction of a millisecond at the frequencies that matter).
            auto sections = juce::dsp::FilterDesign<float>::designIIRLowpassHighOrderButterworthMethod (
                (float) (0.22 * rate), rate, 6);
            for (auto* coeffs : sections)
            {
                juce::dsp::IIR::Filter<float> filter (coeffs);
                for (auto& x : mono)
                    x = filter.processSample (x);
            }
            const size_t half = mono.size() / 2;
            for (size_t i = 0; i < half; ++i)
                mono[i] = mono[2 * i];
            mono.resize (half);
            rate *= 0.5;
        }
        return mono;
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

        // Each FFT bin in range goes to its nearest note, weighted down the
        // further it is from the semitone's centre. Notes C2 (36) up.
        constexpr int firstNote = 36;
        const int numNotes = (int) std::round (69.0 + 12.0 * std::log2 (highestHz / 440.0)) - firstNote + 1;
        struct BinMap { int bin; int note; float weight; };
        std::vector<BinMap> map;
        for (int b = 1; b < size / 2; ++b)
        {
            const double hz = b * sampleRate / size;
            if (hz < lowestHz || hz > highestHz)
                continue;
            const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
            const double nearest = std::round (midi);
            const float weight = (float) (1.0 - 2.0 * std::abs (midi - nearest));
            const int note = juce::jlimit (0, numNotes - 1, (int) nearest - firstNote);
            map.push_back ({ b, note, weight * weight });
        }

        // Overtones of a note, as semitones above it and the share taken off
        // there: the octave, octave + fifth, two octaves, two octaves + third.
        // A real note at those places keeps what is left above the share.
        constexpr std::pair<int, float> overtones[] { { 12, 0.5f }, { 19, 0.35f }, { 24, 0.25f }, { 28, 0.2f } };
        // The bass is looked for from C2 to B3.
        constexpr int bassNotes = 24;

        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

        std::vector<float> energies, notes ((size_t) numNotes), clean ((size_t) numNotes);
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

            std::fill (notes.begin(), notes.end(), 0.0f);
            for (const auto& m : map)
                notes[(size_t) m.note] += m.weight * buffer[(size_t) m.bin];

            Chroma c {};
            for (int n = 0; n < numNotes; ++n)
                c[(size_t) ((firstNote + n) % 12)] += notes[(size_t) n];
            // Log compression, so one loud note does not drown the rest.
            for (auto& v : c)
                v = std::log1p (100.0f * v / (float) size);

            // Harmony: from the bottom up, each note's overtones come off the
            // notes above it.
            clean = notes;
            for (int n = 0; n < numNotes; ++n)
                for (const auto& [up, share] : overtones)
                    if (n + up < numNotes)
                        clean[(size_t) (n + up)] = juce::jmax (0.0f, clean[(size_t) (n + up)] - share * clean[(size_t) n]);
            Chroma h {};
            for (int n = 0; n < numNotes; ++n)
                h[(size_t) ((firstNote + n) % 12)] += clean[(size_t) n];

            // Bass: the lowest note that stands out from the notes just below
            // and above it (a kick drum, spread over several notes, does not)
            // and is a fair share of the loudest low note, if anything low is
            // loud enough to count. The note two above is not compared, so a
            // low C and D played together still give C.
            Chroma low {};
            {
                const float loudestNote = *std::max_element (notes.begin(), notes.end());
                const float loudestLow = *std::max_element (notes.begin(), notes.begin() + juce::jmin (bassNotes, numNotes));
                if (loudestLow > 0.15f * loudestNote && loudestLow > 0.0f)
                    for (int n = 0; n < bassNotes && n < numNotes; ++n)
                    {
                        const float v = notes[(size_t) n];
                        float around = 0.0f;
                        for (int d : { -2, -1, 1 })
                            if (n + d >= 0 && n + d < numNotes)
                                around = juce::jmax (around, notes[(size_t) (n + d)]);
                        if (v >= 0.25f * loudestLow && v >= 1.5f * around)
                        {
                            low[(size_t) ((firstNote + n) % 12)] = 1.0f;
                            break;
                        }
                    }
            }

            result.frames.push_back (c);
            result.harmony.push_back (h);
            result.bass.push_back (low);
            energies.push_back ((float) energy);
        }

        // Frames 60 dB below the loudest count as silence; the rest are
        // normalised so every moment of the music weighs the same.
        const float loudest = energies.empty() ? 0.0f : *std::max_element (energies.begin(), energies.end());
        for (size_t f = 0; f < result.frames.size(); ++f)
        {
            const bool silent = energies[f] < loudest * 1.0e-6f;
            for (auto* c : { &result.frames[f], &result.harmony[f] })
            {
                const float peak = *std::max_element (c->begin(), c->end());
                if (silent || peak <= 0.0f)
                    c->fill (0.0f);
                else
                    for (auto& v : *c)
                        v /= peak;
            }
            if (silent)
                result.bass[f].fill (0.0f);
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

        // Bass: the lowest note that sounds for at least half the frame, or
        // failing that the lowest that sounds in it at all.
        const auto numFrames = (int) result.frames.size();
        std::vector<int> lowestHalf ((size_t) numFrames, 1000), lowestAny ((size_t) numFrames, 1000);
        for (const auto& n : notes)
        {
            if (n.length <= 0.0)
                continue;
            const int first = juce::jmax (0, (int) std::floor (n.start / hopSeconds));
            const int last  = juce::jmin (numFrames - 1, (int) std::ceil ((n.start + n.length) / hopSeconds) - 1);
            for (int f = first; f <= last; ++f)
            {
                const double share = (juce::jmin (n.start + n.length, (f + 1) * hopSeconds) - juce::jmax (n.start, f * hopSeconds)) / hopSeconds;
                if (share <= 0.0)
                    continue;
                lowestAny[(size_t) f] = juce::jmin (lowestAny[(size_t) f], n.pitch);
                if (share >= 0.5)
                    lowestHalf[(size_t) f] = juce::jmin (lowestHalf[(size_t) f], n.pitch);
            }
        }
        result.bass.assign ((size_t) numFrames, Chroma {});
        for (int f = 0; f < numFrames; ++f)
        {
            const int low = lowestHalf[(size_t) f] < 1000 ? lowestHalf[(size_t) f] : lowestAny[(size_t) f];
            if (low < 1000)
                result.bass[(size_t) f][(size_t) (((low % 12) + 12) % 12)] = 1.0f;
        }
        return result;
    }

    //==============================================================================
    // Chord types. Bit n of a shape is the note n semitones above the root.
    namespace
    {
        constexpr int bits (std::initializer_list<int> semitones)
        {
            int m = 0;
            for (int s : semitones)
                m |= 1 << s;
            return m;
        }

        struct QualityInfo { const char* suffix; int required; int optional; };

        // In ChordQuality order. Sevenths and up may leave out the fifth, as
        // players often do; thirteenths may leave out the ninth too.
        const QualityInfo qualities[] {
            { "",        bits ({ 0, 4, 7 }),          0 },
            { "m",       bits ({ 0, 3, 7 }),          0 },
            { "dim",     bits ({ 0, 3, 6 }),          0 },
            { "aug",     bits ({ 0, 4, 8 }),          0 },
            { "sus2",    bits ({ 0, 2, 7 }),          0 },
            { "sus4",    bits ({ 0, 5, 7 }),          0 },
            { "5",       bits ({ 0, 7 }),             0 },
            { "6",       bits ({ 0, 4, 7, 9 }),       0 },
            { "m6",      bits ({ 0, 3, 7, 9 }),       0 },
            { "7",       bits ({ 0, 4, 10 }),         bits ({ 7 }) },
            { "maj7",    bits ({ 0, 4, 11 }),         bits ({ 7 }) },
            { "m7",      bits ({ 0, 3, 10 }),         bits ({ 7 }) },
            { "m(maj7)", bits ({ 0, 3, 11 }),         bits ({ 7 }) },
            { "dim7",    bits ({ 0, 3, 6, 9 }),       0 },
            { "m7b5",    bits ({ 0, 3, 6, 10 }),      0 },
            { "7sus4",   bits ({ 0, 5, 10 }),         bits ({ 7 }) },
            { "7#5",     bits ({ 0, 4, 8, 10 }),      0 },
            { "maj7#5",  bits ({ 0, 4, 8, 11 }),      0 },
            { "7b5",     bits ({ 0, 4, 6, 10 }),      0 },
            { "add9",    bits ({ 0, 2, 4, 7 }),       0 },
            { "madd9",   bits ({ 0, 2, 3, 7 }),       0 },
            { "6/9",     bits ({ 0, 2, 4, 9 }),       bits ({ 7 }) },
            { "m6/9",    bits ({ 0, 2, 3, 9 }),       bits ({ 7 }) },
            { "9",       bits ({ 0, 2, 4, 10 }),      bits ({ 7 }) },
            { "maj9",    bits ({ 0, 2, 4, 11 }),      bits ({ 7 }) },
            { "m9",      bits ({ 0, 2, 3, 10 }),      bits ({ 7 }) },
            { "9sus4",   bits ({ 0, 2, 5, 10 }),      bits ({ 7 }) },
            { "7b9",     bits ({ 0, 1, 4, 10 }),      bits ({ 7 }) },
            { "7#9",     bits ({ 0, 3, 4, 10 }),      bits ({ 7 }) },
            { "7#11",    bits ({ 0, 4, 6, 7, 10 }),   0 },
            { "maj7#11", bits ({ 0, 4, 6, 7, 11 }),   0 },
            { "m11",     bits ({ 0, 3, 5, 10 }),      bits ({ 2, 7 }) },
            { "13",      bits ({ 0, 4, 9, 10 }),      bits ({ 2, 7 }) },
            { "maj13",   bits ({ 0, 4, 9, 11 }),      bits ({ 2, 7 }) },
            { "m13",     bits ({ 0, 3, 9, 10 }),      bits ({ 2, 7 }) },
        };
        static_assert (std::size (qualities) == (size_t) ChordQuality::count);

        const char* const noteNames[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

        // nameChord: a pitch class counts as sounding above this share of a
        // typical chord note (in chordsFromChroma: of the time); each note past
        // three costs a little, so an extension has to sound about 70 % of the
        // chord to be named;
        // the root in the bass settles chords that share their notes (C6 and
        // Am7, the four roots of a dim7).
        constexpr float presentLevel = 0.6f;
        constexpr float extraNoteCost = 0.1f;
        constexpr float rootInBass = 0.3f;
        // A note that sounds but is not in the chord counts against it, so
        // F#dim does not win over D7/F# by having its root in the bass.
        constexpr float unexplainedNote = 0.5f;
        constexpr float sameRootAsFirstPass = 0.05f;
        // chordsFromChroma: the least share of a segment every required note
        // of its chord must sound for.
        constexpr float minShareOfChord = 0.45f;
    }

    juce::String chordSuffix (ChordQuality q)
    {
        const int i = (int) q;
        return i >= 0 && i < numChordQualities ? juce::String (qualities[i].suffix) : juce::String();
    }

    ChordShape chordShape (ChordQuality q)
    {
        const int i = (int) q;
        if (i < 0 || i >= numChordQualities)
            return {};
        return { qualities[i].required, qualities[i].optional };
    }

    bool isMinorQuality (ChordQuality q)
    {
        const auto shape = chordShape (q);
        const int all = shape.required | shape.optional;
        return (shape.required & (1 << 3)) != 0 && (all & (1 << 4)) == 0;
    }

    namespace
    {
        /** Each pitch class against a typical chord note, the third loudest
            (at least a quarter of the loudest, so faint noise is not lifted to
            a chord note when only one or two notes sound), capped at 1: a root
            doubled in the bass, or a melody note louder than the chord, is no
            more "in the chord" than the third. All 0 when nothing sounds. */
        Chroma capped (const Chroma& notes)
        {
            Chroma level {};
            const float peak = *std::max_element (notes.begin(), notes.end());
            if (peak <= 0.0f)
                return level;
            auto sorted = notes;
            std::sort (sorted.begin(), sorted.end(), std::greater<float>());
            const float reference = juce::jmax (sorted[2], 0.25f * peak);
            for (int i = 0; i < 12; ++i)
                level[(size_t) i] = juce::jlimit (0.0f, 1.0f, notes[(size_t) i] / reference);
            return level;
        }
    }

    ChordSegment nameChord (const Chroma& notes, int bassPitchClass, int preferredRoot)
    {
        ChordSegment best;
        const Chroma level = capped (notes);
        if (*std::max_element (level.begin(), level.end()) <= 0.0f)
            return best;

        float bestScore = -1.0e9f;
        int bestNotes = 99;
        for (int root = 0; root < 12; ++root)
            for (int q = 0; q < numChordQualities; ++q)
            {
                const auto& info = qualities[q];
                float score = 0.0f;
                int count = 0, chordNotes = 0;
                for (int i = 0; i < 12; ++i)
                {
                    const float v = level[(size_t) ((root + i) % 12)] - presentLevel;
                    if ((info.required >> i) & 1)
                    {
                        score += v;
                        ++count;
                        chordNotes |= 1 << ((root + i) % 12);
                    }
                    else if (((info.optional >> i) & 1) && v > 0.0f)
                    {
                        score += v;
                        ++count;
                        chordNotes |= 1 << ((root + i) % 12);
                    }
                    else if (v > 0.0f)
                    {
                        score -= unexplainedNote * v;
                    }
                }
                score -= extraNoteCost * (float) juce::jmax (0, count - 3);
                if (bassPitchClass == root)
                    score += rootInBass;
                if (preferredRoot == root)
                    score += sameRootAsFirstPass;

                // A near tie goes to the chord with fewer notes.
                if (score > bestScore + 1.0e-4f || (score > bestScore - 1.0e-4f && count < bestNotes))
                {
                    bestScore = score;
                    bestNotes = count;
                    best.root = root;
                    best.quality = (ChordQuality) q;
                    best.bass = bassPitchClass >= 0 && bassPitchClass != root && ((chordNotes >> bassPitchClass) & 1)
                                    ? bassPitchClass : -1;
                }
            }
        return best;
    }

    std::vector<ChordSegment> chordsFromChroma (const ChromaFrames& input, double minSeconds)
    {
        const int numFrames = (int) input.frames.size();
        if (numFrames == 0 || input.hopSeconds <= 0.0)
            return {};

        // First pass, where chords change. State = root * kinds + kind, and
        // the last state is no chord. Each kind's notes, fifth included.
        static const ChordQuality kinds[] { ChordQuality::major, ChordQuality::minor, ChordQuality::diminished,
                                            ChordQuality::augmented, ChordQuality::sus2, ChordQuality::sus4,
                                            ChordQuality::dominant7, ChordQuality::major7, ChordQuality::minor7 };
        constexpr int numKinds = (int) std::size (kinds);
        constexpr int numStates = 12 * numKinds + 1, noChord = numStates - 1;
        std::array<int, numKinds> kindNotes {};
        std::array<double, numKinds> kindNorm {};
        for (int k = 0; k < numKinds; ++k)
        {
            const auto shape = chordShape (kinds[k]);
            kindNotes[(size_t) k] = shape.required | shape.optional;
            kindNorm[(size_t) k] = std::sqrt ((double) juce::countNumberOfBits ((juce::uint32) kindNotes[(size_t) k]));
        }

        // A chord on the bass note scores a little more, so the same notes
        // over a new bass (C6, then Am7) are a change of chord.
        constexpr float onTheBass = 0.15f;
        const bool knowBass = input.bass.size() == input.frames.size();
        auto stateScore = [&] (int frame, int state) -> float
        {
            const auto& c = input.frames[(size_t) frame];
            double norm = 0.0;
            for (auto v : c)
                norm += (double) v * v;
            if (norm <= 0.0)
                return state == noChord ? 1.0f : 0.0f;   // silence
            if (state == noChord)
                return 0.5f;                              // what a chord has to beat
            const int root = state / numKinds, kind = state % numKinds;
            double dot = 0.0;
            for (int i = 0; i < 12; ++i)
                if ((kindNotes[(size_t) kind] >> i) & 1)
                    dot += c[(size_t) ((root + i) % 12)];
            const float bass = knowBass ? input.bass[(size_t) frame][(size_t) root] : 0.0f;
            return (float) (dot / (std::sqrt (norm) * kindNorm[(size_t) kind])) + onTheBass * bass;   // cosine with the chord
        };

        // Changing chord costs what about half a second of a clearly better
        // match (0.25 per frame higher) earns, whatever the frame rate.
        const float changeCost = (float) (0.25 * 0.5 / input.hopSeconds);

        std::vector<float> score ((size_t) numFrames * numStates);
        for (int f = 0; f < numFrames; ++f)
            for (int s = 0; s < numStates; ++s)
                score[(size_t) (f * numStates + s)] = stateScore (f, s);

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
        std::vector<std::pair<int, int>> spans;   // frames of each segment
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
            seg.root    = s == noChord ? -1 : s / numKinds;
            seg.quality = s == noChord ? ChordQuality::major : kinds[s % numKinds];
            seg.score   = s == noChord ? 0.0f : (float) (sum / (g - f));
            segments.push_back (seg);
            spans.push_back ({ f, g });
            f = g;
        }

        // Short segments go to the one before (or after, at the start); then
        // equal neighbours are joined.
        std::vector<ChordSegment> joined;
        std::vector<std::pair<int, int>> joinedSpans;
        for (size_t i = 0; i < segments.size(); ++i)
        {
            const auto& seg = segments[i];
            if (! joined.empty() && (seg.end - seg.start < minSeconds || joined.back().sameChord (seg)))
            {
                joined.back().end = seg.end;
                joinedSpans.back().second = spans[i].second;
            }
            else
            {
                joined.push_back (seg);
                joinedSpans.push_back (spans[i]);
            }
        }
        if (joined.size() > 1 && joined.front().end - joined.front().start < minSeconds)
        {
            joined[1].start = joined.front().start;
            joinedSpans[1].first = joinedSpans.front().first;
            joined.erase (joined.begin());
            joinedSpans.erase (joinedSpans.begin());
        }

        // A new bass note under the same chord (C, then C/E) that holds for at
        // least `minSeconds` splits the segment, so each part is named with
        // its own bass. Brief bass notes (a walking line) do not.
        if (input.bass.size() == input.frames.size())
        {
            const int minFrames = juce::jmax (1, (int) std::ceil (minSeconds / input.hopSeconds));
            auto bassAt = [&] (int f)
            {
                const auto& b = input.bass[(size_t) f];
                const int top = (int) (std::max_element (b.begin(), b.end()) - b.begin());
                return b[(size_t) top] > 0.0f ? top : -1;
            };
            std::vector<ChordSegment> split;
            std::vector<std::pair<int, int>> splitSpans;
            for (size_t i = 0; i < joined.size(); ++i)
            {
                const auto [first, last] = joinedSpans[i];
                std::vector<int> cuts;   // frames where a lasting new bass starts
                int current = -2;
                for (int f = first; f < last;)
                {
                    const int b = bassAt (f);
                    int g = f;
                    while (g < last && bassAt (g) == b)
                        ++g;
                    if (b >= 0 && g - f >= minFrames && b != current)
                    {
                        if (current != -2 && f - first >= minFrames)
                            cuts.push_back (f);
                        current = b;
                    }
                    f = g;
                }
                int from = first;
                cuts.push_back (last);
                for (int cut : cuts)
                {
                    auto part = joined[i];
                    part.start = from == first ? joined[i].start : boundary (from);
                    part.end   = cut == last ? joined[i].end : boundary (cut);
                    split.push_back (part);
                    splitSpans.push_back ({ from, cut });
                    from = cut;
                }
            }
            joined = std::move (split);
            joinedSpans = std::move (splitSpans);
        }

        // Second pass, what each chord is: its notes and bass over the whole
        // segment.
        const auto& harmony = input.harmony.size() == input.frames.size() ? input.harmony : input.frames;
        for (size_t i = 0; i < joined.size(); ++i)
        {
            auto& seg = joined[i];
            if (! seg.isChord())
                continue;
            Chroma notes {}, low {};
            // Capped per frame before adding up, so a note counts for how
            // long it sounds, not how loud: a melody note on one beat of four
            // adds a quarter however loud it is, a held chord note all of it.
            for (int f = joinedSpans[i].first; f < joinedSpans[i].second; ++f)
            {
                const auto level = capped (harmony[(size_t) f]);
                for (int k = 0; k < 12; ++k)
                {
                    notes[(size_t) k] += level[(size_t) k];
                    if (knowBass)
                        low[(size_t) k] += input.bass[(size_t) f][(size_t) k];
                }
            }
            const int frames = joinedSpans[i].second - joinedSpans[i].first;
            int bass = -1;
            if (knowBass && frames > 0)
            {
                const int top = (int) (std::max_element (low.begin(), low.end()) - low.begin());
                if (low[(size_t) top] >= 0.4f * (float) frames)   // the same bass at least 40 % of the time
                    bass = top;
            }
            const auto named = nameChord (notes, bass, seg.root);
            // A chord needs its notes together: each must sound for a fair
            // share of the segment. A lone melody, one note at a time, has no
            // note that does, so it is no chord.
            bool held = named.isChord() && frames > 0;
            if (held)
            {
                const int required = chordShape (named.quality).required;
                for (int k = 0; k < 12; ++k)
                    if (((required >> k) & 1) && notes[(size_t) ((named.root + k) % 12)] < minShareOfChord * (float) frames)
                        held = false;
            }
            if (! held)
            {
                seg.root = -1;
                seg.bass = -1;
                seg.quality = ChordQuality::major;
                seg.score = 0.0f;
                continue;
            }
            if (named.isChord())
            {
                seg.root = named.root;
                seg.quality = named.quality;
                seg.bass = named.bass;
            }
        }

        std::vector<ChordSegment> out;
        for (const auto& seg : joined)
        {
            if (! out.empty() && out.back().sameChord (seg))
                out.back().end = seg.end;
            else
                out.push_back (seg);
        }
        return out;
    }

    juce::String chordName (int root, bool minor)
    {
        return chordName (root, minor ? ChordQuality::minor : ChordQuality::major);
    }

    juce::String chordName (int root, ChordQuality quality, int bass)
    {
        if (root < 0 || root > 11)
            return "N.C.";
        juce::String name = juce::String (noteNames[root]) + chordSuffix (quality);
        if (bass >= 0 && bass <= 11 && bass != root)
            name << "/" << noteNames[bass];
        return name;
    }

    juce::String chordName (const ChordSegment& c)
    {
        return chordName (c.root, c.quality, c.bass);
    }

    namespace
    {
        /** One spelling for every way to write a chord type. */
        juce::String plainSuffix (juce::String s)
        {
            const auto sharp = juce::String::charToString (0x266f), flat = juce::String::charToString (0x266d);
            s = s.removeCharacters (" (),").replace (sharp, "#").replace (flat, "b");
            for (juce::juce_wchar delta : { (juce::juce_wchar) 0x0394, (juce::juce_wchar) 0x2206, (juce::juce_wchar) 0x25b3, (juce::juce_wchar) '^' })
                if (const int at = s.indexOfChar (delta); at >= 0)
                    s = s.substring (0, at) + (juce::CharacterFunctions::isDigit (s[at + 1]) ? "maj" : "maj7") + s.substring (at + 1);
            s = s.replace (juce::String::charToString (0x00b0), "o").replace (juce::String::charToString (0x00d8), "h")
                 .replace (juce::String::charToString (0x00f8), "h");

            // A capital M is major unless it begins "Maj" or "Min".
            juce::String t;
            for (int i = 0; i < s.length(); ++i)
            {
                const auto next = juce::CharacterFunctions::toLowerCase (s[i + 1]);
                if (s[i] == 'M' && next != 'a' && next != 'i')  t << "maj";
                else                                            t << juce::String::charToString (s[i]);
            }
            t = t.toLowerCase().replace ("major", "maj").replace ("minor", "m").replace ("min", "m").replace ("dom", "");
            if (t.startsWith ("mi"))
                t = "m" + t.substring (2);
            if (t.contains ("ma") && ! t.contains ("maj") && ! t.contains ("madd"))
                t = t.replace ("ma", "maj");
            if (t.startsWithChar ('-'))
                t = "m" + t.substring (1);
            return t.replace ("-", "b").replace ("add2", "add9");
        }

        int readNote (const juce::String& s, int& length)
        {
            static constexpr int fromA[] = { 9, 11, 0, 2, 4, 5, 7 };
            const auto letter = juce::CharacterFunctions::toUpperCase (s[0]);
            length = 0;
            if (letter < 'A' || letter > 'G')
                return -1;
            int note = fromA[(int) (letter - 'A')];
            length = 1;
            if (s[1] == '#' || s[1] == (juce::juce_wchar) 0x266f)  { note += 1;  length = 2; }
            if (s[1] == 'b' || s[1] == (juce::juce_wchar) 0x266d)  { note += 11; length = 2; }
            return note % 12;
        }

        const std::map<juce::String, ChordQuality>& suffixes()
        {
            static const auto table = []
            {
                using Q = ChordQuality;
                std::map<juce::String, Q> t {
                    { "maj", Q::major }, { "o", Q::diminished }, { "mb5", Q::diminished }, { "+", Q::augmented }, { "#5", Q::augmented },
                    { "sus", Q::sus4 }, { "maj6", Q::sixth }, { "o7", Q::diminished7 }, { "h", Q::halfDiminished7 }, { "h7", Q::halfDiminished7 },
                    { "7sus", Q::dominant7sus4 }, { "aug7", Q::augmented7 }, { "+7", Q::augmented7 }, { "7+", Q::augmented7 }, { "7aug", Q::augmented7 },
                    { "augmaj7", Q::augmentedMajor7 }, { "+maj7", Q::augmentedMajor7 }, { "maj7+", Q::augmentedMajor7 },
                    { "2", Q::add9 }, { "69", Q::sixNine }, { "6add9", Q::sixNine }, { "m69", Q::minorSixNine }, { "m6add9", Q::minorSixNine },
                    { "9sus", Q::dominant9sus4 }, { "7sus49", Q::dominant9sus4 } };
                for (int i = 0; i < numChordQualities; ++i)
                    t[plainSuffix (qualities[i].suffix)] = (Q) i;
                return t;
            }();
            return table;
        }
    }

    std::optional<ChordSegment> parseChord (const juce::String& name)
    {
        ChordSegment chord;
        auto text = name.trim();
        if (const auto t = text.removeCharacters (". ").toUpperCase(); t == "NC" || t == "NOCHORD")
            return chord;

        int length = 0;
        if (const int slash = text.lastIndexOfChar ('/'); slash > 0)
        {
            const auto bass = text.substring (slash + 1).trim();
            if (const int note = readNote (bass, length); note >= 0 && length == bass.length())
            {
                chord.bass = note;
                text = text.substring (0, slash).trim();
            }
        }
        chord.root = readNote (text, length);
        if (chord.root < 0)
            return {};
        const auto it = suffixes().find (plainSuffix (text.substring (length)));
        if (it == suffixes().end())
            return {};
        chord.quality = it->second;
        if (chord.bass == chord.root)
            chord.bass = -1;
        return chord;
    }

    std::vector<int> chordNotes (const ChordSegment& c)
    {
        if (! c.isChord())
            return {};
        const auto shape = chordShape (c.quality);
        const int all = shape.required | shape.optional;
        const bool third = (all & bits ({ 3, 4 })) != 0, seventh = (all & bits ({ 10, 11 })) != 0;
        const int base = c.root > 6 ? 48 + c.root : 60 + c.root;   // G below middle C to the F# above
        const int bass = c.bass >= 0 ? c.bass : c.root;
        std::vector<int> notes { bass < 4 ? 48 + bass : 36 + bass };   // from the E a bass guitar starts on
        for (int i = 0; i < 12; ++i)
        {
            if (((all >> i) & 1) == 0)
                continue;
            const bool above = ((i == 1 || i == 2 || i == 5) && third)
                            || (i == 3 && (all & bits ({ 4 })) != 0)
                            || (i == 6 && (all & bits ({ 7 })) != 0)
                            || (i == 9 && seventh);
            notes.push_back (base + i + (above ? 12 : 0));
        }
        std::sort (notes.begin(), notes.end());
        notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
        return notes;
    }

    std::vector<ChordSegment> chordsOfKey (int root, bool minor, bool sevenths)
    {
        using Q = ChordQuality;
        struct Degree { int step; Q triad, seventh; };
        static constexpr Degree inMajor[] { { 0, Q::major, Q::major7 }, { 2, Q::minor, Q::minor7 }, { 4, Q::minor, Q::minor7 }, { 5, Q::major, Q::major7 },
                                            { 7, Q::major, Q::dominant7 }, { 9, Q::minor, Q::minor7 }, { 11, Q::diminished, Q::halfDiminished7 } };
        static constexpr Degree inMinor[] { { 0, Q::minor, Q::minor7 }, { 2, Q::diminished, Q::halfDiminished7 }, { 3, Q::major, Q::major7 }, { 5, Q::minor, Q::minor7 },
                                            { 7, Q::major, Q::dominant7 }, { 8, Q::major, Q::major7 }, { 10, Q::major, Q::dominant7 } };
        std::vector<ChordSegment> out;
        for (const auto& d : minor ? inMinor : inMajor)
        {
            ChordSegment c;
            c.root = (root + d.step) % 12;
            c.quality = sevenths ? d.seventh : d.triad;
            out.push_back (c);
        }
        return out;
    }

    juce::String keyName (int root, bool minor)
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        if (root < 0 || root > 11)
            return "Unknown";
        return juce::String (names[root]) + (minor ? " minor" : " major");
    }

    //==============================================================================
    // Tempo: Aerion's own beat analysis.
    //
    // 1. Onset strength: the rise in energy of 24 log-spaced bands per frame
    //    (spectral flux, about 11 ms frames), with the local average taken off.
    // 2. Coarse: the onset curve's autocorrelation, scored for every tempo from
    //    50 to 220 BPM at its beat and at 2, 3 and 4 beats, weighted towards
    //    common tempos (log-normal around 120 BPM, one octave wide).
    // 3. Fine: around the best tempo, a beat grid is laid over the whole piece
    //    at every phase; the tempo whose grid lands on the most onset strength
    //    wins. Over a whole song that pins the tempo to a few hundredths of a BPM.
    namespace
    {
        constexpr double minBpm = 50.0, maxBpm = 220.0;

        struct OnsetCurve
        {
            std::vector<float> strength;
            double frameRate = 0.0;   // frames per second
        };

        OnsetCurve onsetCurve (const std::vector<float>& mono, double sampleRate, Progress* progress)
        {
            OnsetCurve curve;
            const int total = (int) mono.size();
            const int order = sampleRate > 30000.0 ? 11 : 10;   // about 46 ms windows, 11.6 ms hops
            const int size = 1 << order, hop = size / 4;
            curve.frameRate = sampleRate / hop;
            if (total < size)
                return curve;

            constexpr int numBands = 24;
            std::array<int, numBands + 1> edges {};
            for (int b = 0; b <= numBands; ++b)
            {
                const double hz = 30.0 * std::pow (juce::jmin (16000.0, 0.45 * sampleRate) / 30.0, (double) b / numBands);
                edges[(size_t) b] = juce::jlimit (1, size / 2, (int) std::round (hz * size / sampleRate));
            }

            juce::dsp::FFT fft (order);
            std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

            const int frames = 1 + (total - size) / hop;
            std::array<float, numBands> previous {};
            curve.strength.assign ((size_t) frames, 0.0f);
            for (int f = 0; f < frames; ++f)
            {
                if (progress != nullptr && (f & 255) == 0)
                {
                    if (progress->shouldCancel())
                        return {};
                    progress->set (0.8 * f / frames);
                }
                const int start = f * hop;
                const float* src = mono.data() + start;
                for (int i = 0; i < size; ++i)
                    buffer[(size_t) i] = src[i] * window[(size_t) i];
                std::fill (buffer.begin() + size, buffer.end(), 0.0f);
                fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

                float flux = 0.0f;
                for (int b = 0; b < numBands; ++b)
                {
                    float energy = 0.0f;
                    for (int k = edges[(size_t) b]; k < juce::jmax (edges[(size_t) b] + 1, edges[(size_t) b + 1]); ++k)
                        energy += buffer[(size_t) k];
                    const float level = std::log1p (1000.0f * energy / (float) size);
                    if (f > 0)
                        flux += juce::jmax (0.0f, level - previous[(size_t) b]);
                    previous[(size_t) b] = level;
                }
                curve.strength[(size_t) f] = flux;
            }

            // Take off the local average (about 0.4 s each side) so slow swells
            // and loudness changes do not count as beats.
            const int half = juce::jmax (1, (int) (0.4 * curve.frameRate));
            std::vector<double> prefix ((size_t) frames + 1, 0.0);
            for (int f = 0; f < frames; ++f)
                prefix[(size_t) f + 1] = prefix[(size_t) f] + curve.strength[(size_t) f];
            std::vector<float> detrended ((size_t) frames);
            for (int f = 0; f < frames; ++f)
            {
                const int a = juce::jmax (0, f - half), b = juce::jmin (frames, f + half + 1);
                const double mean = (prefix[(size_t) b] - prefix[(size_t) a]) / (b - a);
                detrended[(size_t) f] = juce::jmax (0.0f, curve.strength[(size_t) f] - (float) mean);
            }
            curve.strength = std::move (detrended);
            return curve;
        }

        float sampleAt (const std::vector<float>& v, double x)
        {
            if (x < 0.0)
                return 0.0f;
            const auto i = (size_t) x;
            if (i + 1 >= v.size())
                return i < v.size() ? v[i] : 0.0f;
            const float t = (float) (x - (double) i);
            return v[i] + t * (v[i + 1] - v[i]);
        }

        // Normalised autocorrelation of the mean-removed curve, lags 0..maxLag.
        std::vector<float> autocorrelation (const std::vector<float>& x, int maxLag)
        {
            const int n = (int) x.size();
            double mean = 0.0;
            for (auto v : x)
                mean += v;
            mean /= juce::jmax (1, n);
            std::vector<float> c ((size_t) n);
            for (int i = 0; i < n; ++i)
                c[(size_t) i] = (float) (x[(size_t) i] - mean);

            maxLag = juce::jmin (maxLag, n - 1);
            std::vector<float> ac ((size_t) juce::jmax (0, maxLag + 1), 0.0f);
            for (int lag = 0; lag <= maxLag; ++lag)
            {
                double sum = 0.0;
                for (int i = 0; i + lag < n; ++i)
                    sum += (double) c[(size_t) i] * c[(size_t) (i + lag)];
                ac[(size_t) lag] = (float) (sum / (n - lag));
            }
            if (! ac.empty() && ac[0] > 0.0f)
                for (auto& v : ac)
                    v /= ac[0];
            return ac;
        }

        // How much onset strength a beat grid of `period` frames collects, at its
        // best phase: the mean over the grid's beats.
        float gridScore (const std::vector<float>& strength, double period, double phaseStep)
        {
            const double n = (double) strength.size();
            float best = 0.0f;
            for (double phase = 0.0; phase < period; phase += phaseStep)
            {
                double sum = 0.0;
                int beats = 0;
                for (double t = phase; t < n - 1.0; t += period, ++beats)
                    sum += sampleAt (strength, t);
                if (beats > 0)
                    best = juce::jmax (best, (float) (sum / beats));
            }
            return best;
        }
    }

    TempoResult detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, Progress* progress)
    {
        TempoResult result;
        if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0 || sampleRate <= 0.0)
            return result;

        double rate = sampleRate;
        const auto mono = analysisMono (audio, audio.getNumSamples(), rate);
        const auto curve = onsetCurve (mono, rate, progress);
        const auto& strength = curve.strength;
        const double fps = curve.frameRate;
        const int n = (int) strength.size();
        if (n < (int) (2.0 * fps) || std::all_of (strength.begin(), strength.end(), [] (float v) { return v <= 0.0f; }))
            return result;   // under 2 s, or nothing that starts

        // Coarse.
        const int maxLag = (int) std::ceil (4.0 * 60.0 * fps / minBpm) + 2;
        const auto ac = autocorrelation (strength, maxLag);
        auto acAt = [&] (double lag) { return lag < (double) ac.size() - 1.0 ? sampleAt (ac, lag) : 0.0f; };

        double coarseBpm = 0.0;
        float coarseBest = -1.0f;
        for (double bpm = minBpm; bpm <= maxBpm; bpm += 0.1)
        {
            const double period = 60.0 * fps / bpm;
            float score = 0.0f, weights = 0.0f;
            for (int k = 1; k <= 4; ++k)
                if (k * period < 0.75 * n)
                {
                    score += acAt (k * period) / (float) k;
                    weights += 1.0f / (float) k;
                }
            if (weights <= 0.0f)
                continue;
            const double octaves = std::log2 (bpm / 120.0);
            const float prior = (float) std::exp (-0.5 * octaves * octaves);
            const float weighted = juce::jmax (0.0f, score / weights) * prior;
            if (weighted > coarseBest)
            {
                coarseBest = weighted;
                coarseBpm = bpm;
            }
        }
        if (coarseBpm <= 0.0 || coarseBest <= 0.0f)
            return result;
        if (progress != nullptr)
        {
            if (progress->shouldCancel())
                return {};
            progress->set (0.85);
        }

        // Fine: the beat grid over the whole piece, within 2 % of the coarse tempo.
        double bestBpm = coarseBpm;
        float bestGrid = -1.0f;
        for (double bpm = coarseBpm * 0.98; bpm <= coarseBpm * 1.02; bpm += 0.01)
        {
            const float g = gridScore (strength, 60.0 * fps / bpm, 0.5);
            if (g > bestGrid)
            {
                bestGrid = g;
                bestBpm = bpm;
            }
        }
        if (progress != nullptr && progress->shouldCancel())
            return {};

        double mean = 0.0;
        for (auto v : strength)
            mean += v;
        mean /= n;

        result.bpm  = std::abs (bestBpm - std::round (bestBpm)) < 0.2 ? std::round (bestBpm) : std::round (bestBpm * 100.0) / 100.0;
        // Sure when the grid lands clearly on the onsets, in the range most music uses.
        result.sure = bestGrid > 2.0 * mean && result.bpm >= 60.0 && result.bpm <= 200.0;
        return result;
    }
}
