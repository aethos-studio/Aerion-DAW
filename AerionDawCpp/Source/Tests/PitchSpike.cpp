// AerionPitchSpike: compares pitch and time renderers for the Pitch + Timing
// Editor (Milestone 8, step 2). A tool to run and read, not a test.
//
//   AerionPitchSpike --out <folder> [--in <folder of dry WAV recordings>]
//                    [--only soundtouch|rubberband|aerion] [--seed N]
//
// Renders every recording, and three synthesized ones whose pitch is known,
// with each method. Prints pitch error, formant change, length error, speed and
// peak memory, and writes a blind listening set: <out>/listen/<case>/A.wav ...
// with the answers in <out>/answers.csv.
//
// Built only with -DAERION_BUILD_PITCH_SPIKE=ON.

#include <JuceHeader.h>
#include <SoundTouch.h>
#include <rubberband/RubberBandStretcher.h>
#include <random>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <psapi.h>
 #pragma comment (lib, "psapi.lib")
#else
 #include <sys/resource.h>
#endif

namespace
{
    constexpr double sr = 44100.0;
    using Samples = std::vector<float>;

    double peakMemoryMB()
    {
       #if JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS pmc {};
        if (GetProcessMemoryInfo (GetCurrentProcess(), &pmc, sizeof (pmc)))
            return (double) pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
        return 0.0;
       #else
        rusage usage {};
        getrusage (RUSAGE_SELF, &usage);
        return (double) usage.ru_maxrss / (1024.0 * 1024.0);
       #endif
    }

    //== Pitch tracking (YIN) ==================================================
    struct Track
    {
        static constexpr int hop = 256;
        std::vector<float> hz;   // 0 where there is no pitch

        float at (double sample) const
        {
            const int i = (int) std::lround (sample / hop);
            return i >= 0 && i < (int) hz.size() ? hz[(size_t) i] : 0.0f;
        }
    };

    Track trackPitch (const Samples& x)
    {
        constexpr int maxLag = 1150, minLag = 40, window = 1150;   // 38 Hz to 1.1 kHz
        Track track;
        std::vector<float> d ((size_t) maxLag + 1);

        for (int centre = 0; centre < (int) x.size(); centre += Track::hop)
        {
            const int start = centre - (window + maxLag) / 2;
            float found = 0.0f;
            if (start >= 0 && start + window + maxLag < (int) x.size())
            {
                const float* p = x.data() + start;
                float energy = 0.0f;
                for (int i = 0; i < window; ++i) energy += p[i] * p[i];

                if (energy / window > 1.0e-6f)
                {
                    float sum = 0.0f;
                    d[0] = 1.0f;
                    for (int lag = 1; lag <= maxLag; ++lag)
                    {
                        float diff = 0.0f;
                        for (int i = 0; i < window; ++i) { const float e = p[i] - p[i + lag]; diff += e * e; }
                        sum += diff;
                        d[(size_t) lag] = sum > 0.0f ? diff * (float) lag / sum : 1.0f;
                    }
                    for (int lag = minLag; lag < maxLag; ++lag)
                    {
                        if (d[(size_t) lag] >= 0.15f) continue;
                        while (lag + 1 < maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                        const float a = d[(size_t) lag - 1], b = d[(size_t) lag], c = d[(size_t) lag + 1];
                        const float curve = a - 2.0f * b + c;
                        found = (float) (sr / (lag + (curve > 0.0f ? 0.5f * (a - c) / curve : 0.0f)));
                        break;
                    }
                }
            }
            track.hz.push_back (found);
        }
        return track;
    }

    //== What to render ========================================================
    struct Edit
    {
        juce::String name;
        double length = 1.0;                       // output length / input length
        std::function<double (double)> semitones;  // by input time, in seconds
        bool changing = false;
    };

    double steppedCurve (double t)
    {
        static const double notes[] = { 0.0, 2.0, -1.0, 4.0, -3.0 };
        const double step = 0.6, glide = 0.03;
        const int i = (int) (t / step);
        const double into = t - i * step, now = notes[i % 5], before = notes[(i + 4) % 5];
        return i > 0 && into < glide ? before + (now - before) * into / glide : now;
    }

    std::vector<Edit> makeEdits()
    {
        std::vector<Edit> edits;
        for (int s : { 1, -1, 3, -3, 7, -7 })
            edits.push_back ({ juce::String (s > 0 ? "up" : "down") + juce::String (std::abs (s)), 1.0, [s] (double) { return (double) s; } });
        edits.push_back ({ "length80",  0.8,  [] (double) { return 0.0; } });
        edits.push_back ({ "length125", 1.25, [] (double) { return 0.0; } });
        edits.push_back ({ "changing",  1.0,  steppedCurve, true });
        return edits;
    }

    double ratioAt (const Edit& e, double sample)   { return std::pow (2.0, e.semitones (sample / sr) / 12.0); }

    //== SoundTouch, with Tracktion's better-quality settings ==================
    Samples renderSoundTouch (const Samples& x, const Edit& e)
    {
        soundtouch::SoundTouch st;
        st.setChannels (1);
        st.setSampleRate ((unsigned int) sr);
        st.setSetting (SETTING_USE_AA_FILTER, 1);
        st.setSetting (SETTING_AA_FILTER_LENGTH, 64);
        st.setSetting (SETTING_USE_QUICKSEEK, 0);
        st.setSetting (SETTING_SEQUENCE_MS, 60);
        st.setSetting (SETTING_SEEKWINDOW_MS, 25);
        st.setTempo (1.0 / e.length);

        Samples out;
        float block[512];
        auto drain = [&] { while (auto n = st.receiveSamples (block, 512)) out.insert (out.end(), block, block + n); };
        for (size_t pos = 0; pos < x.size(); pos += 256)
        {
            st.setPitch (ratioAt (e, (double) pos));
            st.putSamples (x.data() + pos, (unsigned int) std::min<size_t> (256, x.size() - pos));
            drain();
        }
        st.flush();
        drain();
        return out;
    }

    //== Rubber Band, finer engine =============================================
    Samples renderRubberBand (const Samples& x, const Edit& e, bool keepFormants)
    {
        using RB = RubberBand::RubberBandStretcher;
        int options = RB::OptionEngineFiner | RB::OptionThreadingNever
                    | (keepFormants ? RB::OptionFormantPreserved : RB::OptionFormantShifted);
        // Offline mode cannot change the pitch part-way, so that case uses real-time mode.
        options |= e.changing ? (RB::OptionProcessRealTime | RB::OptionPitchHighConsistency)
                              : (RB::OptionProcessOffline  | RB::OptionPitchHighQuality);
        RB rb ((size_t) sr, 1, options, e.length, ratioAt (e, 0.0));

        const size_t block = 256;
        Samples out;
        size_t skip = 0;
        auto drain = [&]
        {
            for (int n = rb.available(); n > 0; n = rb.available())
            {
                Samples got ((size_t) n);
                float* p[] = { got.data() };
                got.resize (rb.retrieve (p, (size_t) n));
                const size_t drop = std::min (skip, got.size());
                skip -= drop;
                out.insert (out.end(), got.begin() + (std::ptrdiff_t) drop, got.end());
            }
        };

        if (e.changing)
        {
            const Samples pad (rb.getPreferredStartPad(), 0.0f);
            skip = rb.getStartDelay();
            for (size_t pos = 0; pos < pad.size(); pos += block)
            {
                const float* p[] = { pad.data() + pos };
                rb.process (p, std::min (block, pad.size() - pos), false);
                drain();
            }
        }
        else
        {
            const float* p[] = { x.data() };
            rb.setExpectedInputDuration (x.size());
            rb.setMaxProcessSize (block);
            rb.study (p, x.size(), true);
        }

        for (size_t pos = 0; pos < x.size(); pos += block)
        {
            if (e.changing)
                rb.setPitchScale (ratioAt (e, (double) pos));
            const float* p[] = { x.data() + pos };
            rb.process (p, std::min (block, x.size() - pos), pos + block >= x.size());
            drain();
        }
        drain();
        if (e.changing)   // real-time mode keeps going past the end
            out.resize ((size_t) std::lround ((double) x.size() * e.length), 0.0f);
        return out;
    }

    //== Aerion's own: pitch-synchronous overlap-add ===========================
    struct Mark { int pos; bool voiced; };

    std::vector<Mark> findMarks (const Samples& x, const Track& track)
    {
        const int size = (int) x.size();
        std::vector<Mark> marks;
        int pos = 0;
        while (pos < size)
        {
            const float hz = track.at (pos);
            if (hz <= 0.0f)
            {
                marks.push_back ({ pos, false });
                pos += (int) (0.005 * sr);
                continue;
            }

            const int period = (int) std::lround (sr / hz);
            if (marks.empty() || ! marks.back().voiced)
            {
                // Start a voiced stretch on its loudest sample within one period.
                int best = pos;
                for (int i = pos; i < std::min (size, pos + period); ++i)
                    if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) best])) best = i;
                marks.push_back ({ best, true });
                pos = best + period;
                continue;
            }

            // Next mark: where the wave looks most like it did around the last one.
            const int last = marks.back().pos, half = period / 2;
            int best = last + period;
            double bestScore = -2.0;
            for (int c = last + (int) (period * 0.85); c <= last + (int) (period * 1.15); ++c)
            {
                if (last - half < 0 || c + half >= size) break;
                double ab = 0.0, aa = 1.0e-9, bb = 1.0e-9;
                for (int i = -half; i <= half; ++i)
                {
                    const double a = x[(size_t) (last + i)], b = x[(size_t) (c + i)];
                    ab += a * b; aa += a * a; bb += b * b;
                }
                const double score = ab / std::sqrt (aa * bb);
                if (score > bestScore) { bestScore = score; best = c; }
            }
            if (best >= size) break;
            marks.push_back ({ best, true });
            pos = best + period;
        }
        return marks;
    }

    Samples renderAerion (const Samples& x, const Edit& e)
    {
        const auto marks = findMarks (x, trackPitch (x));
        const int outSize = (int) std::lround ((double) x.size() * e.length);
        Samples out ((size_t) outSize, 0.0f), weight ((size_t) outSize, 0.0f);
        if (marks.size() < 3)
            return out;

        auto sample = [&x] (int i) { return i >= 0 && i < (int) x.size() ? x[(size_t) i] : 0.0f; };
        auto read = [&sample] (double pos)
        {
            const int i = (int) std::floor (pos);
            const float f = (float) (pos - i);
            if (f == 0.0f) return sample (i);
            const float a = sample (i - 1), b = sample (i), c = sample (i + 1), d = sample (i + 2);
            return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a)));
        };

        size_t k = 0;
        double to = marks.front().pos * e.length;
        while (to < outSize)
        {
            const double ti = to / e.length;
            while (k + 1 < marks.size() && std::abs (marks[k + 1].pos - ti) <= std::abs (marks[k].pos - ti)) ++k;

            const int centre = marks[k].pos;
            const int left   = k > 0                ? centre - marks[k - 1].pos : marks[k + 1].pos - centre;
            const int right  = k + 1 < marks.size() ? marks[k + 1].pos - centre : left;
            for (int o = (int) std::ceil (to - left); o < to + right; ++o)
            {
                if (o < 0 || o >= outSize) continue;
                const double d = o - to;
                const float w = (float) (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / (d < 0 ? left : right)));
                out[(size_t) o]    += w * read (centre + d);
                weight[(size_t) o] += w;
            }
            to += std::max (8.0, right / (marks[k].voiced ? ratioAt (e, ti) : 1.0));
        }
        for (size_t i = 0; i < out.size(); ++i)
            out[i] /= std::max (0.35f, weight[i]);
        return out;
    }

    //== Measuring =============================================================
    // The average spectral envelope of the voiced parts, in dB, up to 5 kHz.
    std::vector<float> envelope (const Samples& x, const Track& track)
    {
        constexpr int order = 12, size = 1 << order, bins = 464;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> hann ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> sum (bins, 0.0f), frame (size * 2);
        int count = 0;
        for (int start = 0; start + size < (int) x.size(); start += size / 2)
        {
            const float hz = track.at (start + size / 2);
            if (hz <= 0.0f) continue;
            std::fill (frame.begin(), frame.end(), 0.0f);
            std::copy_n (x.begin() + start, size, frame.begin());
            hann.multiplyWithWindowingTable (frame.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (frame.data());

            // Loudest partial within one harmonic spacing: follows the envelope, not the pitch.
            const int reach = std::max (2, (int) std::ceil (0.6 * hz * size / sr));
            for (int b = 0; b < bins; ++b)
            {
                float peak = 1.0e-6f;
                for (int i = std::max (1, b - reach); i <= b + reach; ++i) peak = std::max (peak, frame[(size_t) i]);
                sum[(size_t) b] += juce::Decibels::gainToDecibels (peak, -120.0f);
            }
            ++count;
        }
        float mean = 0.0f;
        for (auto& v : sum) { v /= (float) std::max (1, count); mean += v / bins; }
        for (auto& v : sum) v -= mean;
        return sum;
    }

    struct Result { double cents50 = 0, cents95 = 0, octave = 0, voicedKept = 0, formantDb = 0, lengthMs = 0, speed = 0; };

    Result measure (const Samples& in, const Track& inTrack, const Samples& out, const Edit& e, double seconds)
    {
        const auto outTrack = trackPitch (out);
        std::vector<double> errors;
        int expected = 0, octave = 0;
        for (size_t i = 0; i < outTrack.hz.size(); ++i)
        {
            const double from = (double) i * Track::hop / e.length;
            // Only where the pitch is steady, so a few ms of delay is not read as a pitch error.
            const float hz = inTrack.at (from), before = inTrack.at (from - 1024), after = inTrack.at (from + 1024);
            if (hz <= 0 || before <= 0 || after <= 0) continue;
            if (std::abs (e.semitones ((from - 2048) / sr) - e.semitones ((from + 2048) / sr)) > 0.01) continue;
            ++expected;
            if (outTrack.hz[i] <= 0) continue;
            const double cents = std::abs (1200.0 * std::log2 (outTrack.hz[i] / (hz * ratioAt (e, from))));
            // Read an octave or more away: often the tracker, not the render. Counted apart.
            if (cents > 600.0) ++octave;
            else               errors.push_back (cents);
        }

        Result r;
        if (! errors.empty())
        {
            std::sort (errors.begin(), errors.end());
            r.cents50 = errors[errors.size() / 2];
            r.cents95 = errors[errors.size() * 95 / 100];
            r.voicedKept = 100.0 * (double) (errors.size() + (size_t) octave) / expected;
            r.octave     = 100.0 * octave / expected;
        }
        const auto a = envelope (in, inTrack), b = envelope (out, outTrack);
        double sum = 0.0;
        for (size_t i = 0; i < a.size(); ++i) sum += juce::square (a[i] - b[i]);
        r.formantDb = std::sqrt (sum / (double) a.size());
        r.lengthMs  = 1000.0 * ((double) out.size() - (double) in.size() * e.length) / sr;
        r.speed     = (double) in.size() / sr / std::max (1.0e-6, seconds);
        return r;
    }

    //== Material ==============================================================
    // A sung line: glottal pulses with vibrato through moving vowel formants, with
    // breath and an "s" between notes.
    Samples synthVoice()
    {
        const double notes[] = { 220.0, 246.9, 277.2, 329.6, 293.7, 246.9 };
        const double vowels[3][3] = { { 730, 1090, 2440 }, { 270, 2290, 3010 }, { 570, 840, 2410 } };
        const double widths[] = { 80, 100, 140 };
        std::mt19937 rng (1);
        std::uniform_real_distribution<double> noise (-1.0, 1.0);
        Samples out;
        double phase = 0.0;
        double y1[3] {}, y2[3] {};
        for (int n = 0; n < 6; ++n)
        {
            const int length = (int) (0.75 * sr), consonant = (int) (0.09 * sr);
            double hiss = 0.0;
            for (int i = 0; i < length; ++i)
            {
                const double t = i / sr;
                if (i < consonant)
                {
                    const double v = noise (rng), high = v - hiss;
                    hiss = v;
                    out.push_back ((float) (0.06 * high * std::sin (juce::MathConstants<double>::pi * i / consonant)));
                    continue;
                }
                const double hz = notes[n] * std::pow (2.0, 0.35 / 12.0 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t));
                phase += hz / sr;
                phase -= std::floor (phase);
                const double open = phase < 0.6 ? std::sin (juce::MathConstants<double>::pi * phase / 0.6) : 0.0;
                const double closing = phase > 0.4 && phase < 0.6 ? -1.0 : 0.25;
                double v = (phase < 0.6 ? open * closing : 0.0) + 0.02 * noise (rng);
                double sum = 0.0;
                for (int f = 0; f < 3; ++f)
                {
                    const double r = std::exp (-juce::MathConstants<double>::pi * widths[f] / sr);
                    const double y = v * (1.0 - r) + 2.0 * r * std::cos (juce::MathConstants<double>::twoPi * vowels[n % 3][f] / sr) * y1[f] - r * r * y2[f];
                    y2[f] = y1[f]; y1[f] = y;
                    sum += y / (1.0 + f);
                }
                const double env = std::min (1.0, (i - consonant) / (0.03 * sr)) * std::min (1.0, (length - i) / (0.05 * sr));
                out.push_back ((float) (sum * env));
            }
        }
        return out;
    }

    // Plucked bass, or a held tone with slow vibrato and some air.
    Samples synthTone (const std::vector<double>& notes, bool bass)
    {
        std::mt19937 rng (2);
        std::uniform_real_distribution<double> noise (-1.0, 1.0);
        Samples out;
        for (double note : notes)
        {
            double phase = 0.0;
            const int length = (int) (0.75 * sr);
            for (int i = 0; i < length; ++i)
            {
                const double t = i / sr;
                phase += note * (bass ? 1.0 : std::pow (2.0, 0.2 / 12.0 * std::sin (juce::MathConstants<double>::twoPi * 5.0 * t))) / sr;
                double v = bass ? 0.0 : 0.02 * noise (rng);
                for (int h = 1; h <= (bass ? 14 : 8); ++h)
                    v += std::sin (juce::MathConstants<double>::twoPi * h * phase) / std::pow (h, bass ? 1.0 : 1.6)
                       * (bass ? std::exp (-t * (1.5 + h)) : 1.0);
                out.push_back ((float) (v * std::min (1.0, i / (0.004 * sr)) * std::min (1.0, (length - i) / (0.02 * sr))));
            }
        }
        return out;
    }

    void setLoudness (Samples& x, double rms = 0.1)
    {
        double sum = 0.0;
        float peak = 0.0f;
        for (auto v : x) { sum += v * v; peak = std::max (peak, std::abs (v)); }
        if (sum <= 0.0) return;
        const float gain = (float) std::min (rms / std::sqrt (sum / (double) x.size()), 0.98 / peak);
        for (auto& v : x) v *= gain;
    }

    bool readMono (const juce::File& file, Samples& out)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples < 8192) return false;
        const int length = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 20.0));
        juce::AudioBuffer<float> raw (2, length);
        reader->read (&raw, 0, length, 0, true, true);
        if (reader->numChannels > 1) { raw.addFrom (0, 0, raw, 1, 0, length); raw.applyGain (0.5f); }
        out.assign ((size_t) (length * sr / reader->sampleRate), 0.0f);
        juce::WindowedSincInterpolator interpolator;
        interpolator.process (reader->sampleRate / sr, raw.getReadPointer (0), out.data(), (int) out.size(), length, 0);
        return true;
    }

    bool writeWav (const juce::File& file, Samples x)
    {
        setLoudness (x);
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        auto stream = file.createOutputStream();
        if (stream == nullptr) return false;
        std::unique_ptr<juce::AudioFormatWriter> writer (juce::WavAudioFormat().createWriterFor (stream.get(), sr, 1, 24, {}, 0));
        if (writer == nullptr) return false;
        stream.release();
        const float* p[] = { x.data() };
        return writer->writeFromFloatArrays (p, 1, (int) x.size());
    }
}

int main (int argc, char* argv[])
{
    const juce::StringArray args (argv + 1, argc - 1);
    auto arg = [&args] (const char* name) { const int i = args.indexOf (name); return i >= 0 ? args[i + 1] : juce::String(); };
    if (arg ("--out").isEmpty())
    {
        std::printf ("AerionPitchSpike --out <folder> [--in <folder of dry WAVs>] [--only soundtouch|rubberband|aerion] [--seed N]\n");
        return 2;
    }
    const auto cwd  = juce::File::getCurrentWorkingDirectory();
    const auto out  = cwd.getChildFile (arg ("--out"));
    const auto only = arg ("--only");

    struct Method { juce::String name; std::function<Samples (const Samples&, const Edit&)> render; };
    const std::vector<Method> all {
        { "soundtouch",         renderSoundTouch },
        { "rubberband",         [] (const Samples& x, const Edit& e) { return renderRubberBand (x, e, true); } },
        { "rubberband-shifted", [] (const Samples& x, const Edit& e) { return renderRubberBand (x, e, false); } },
        { "aerion",             renderAerion } };
    std::vector<Method> methods;
    for (auto& m : all)
        if (only.isEmpty() || m.name == only)
            methods.push_back (m);

    std::vector<std::pair<juce::String, Samples>> material {
        { "synth-voice", synthVoice() },
        { "synth-bass",  synthTone ({ 41.2, 55.0, 61.7, 82.4, 73.4 }, true) },
        { "synth-solo",  synthTone ({ 440.0, 523.3, 587.3, 659.3, 493.9 }, false) } };
    if (arg ("--in").isNotEmpty())
        for (auto& f : cwd.getChildFile (arg ("--in")).findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac"))
        {
            Samples x;
            if (readMono (f, x)) material.push_back ({ f.getFileNameWithoutExtension(), std::move (x) });
            else                 std::printf ("could not read %s\n", f.getFullPathName().toRawUTF8());
        }

    std::mt19937 shuffle ((unsigned int) (arg ("--seed").isEmpty() ? 8 : arg ("--seed").getIntValue()));
    juce::String answers ("case,letter,method\n");
    std::printf ("%-24s %-10s %-19s %8s %8s %7s %7s %9s %9s %8s\n", "material", "edit", "method", "cents50", "cents95", "octave", "voiced", "formant", "length", "speed");

    for (auto& [name, x] : material)
    {
        setLoudness (x);
        const auto track = trackPitch (x);
        for (auto& e : makeEdits())
        {
            std::vector<std::pair<juce::String, Samples>> renders;
            for (auto& m : methods)
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                auto y = m.render (x, e);
                const auto r = measure (x, track, y, e, (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0);
                std::printf ("%-24s %-10s %-19s %8.1f %8.1f %6.1f%% %6.0f%% %6.1f dB %6.1f ms %7.0fx\n", name.substring (0, 24).toRawUTF8(),
                             e.name.toRawUTF8(), m.name.toRawUTF8(), r.cents50, r.cents95, r.octave, r.voicedKept, r.formantDb, r.lengthMs, r.speed);
                renders.push_back ({ m.name, std::move (y) });
            }

            const auto folder = out.getChildFile ("listen").getChildFile (name + "_" + e.name);
            std::shuffle (renders.begin(), renders.end(), shuffle);
            bool ok = writeWav (folder.getChildFile ("original.wav"), x);
            for (size_t i = 0; i < renders.size(); ++i)
            {
                const juce::String letter = juce::String::charToString ((juce::juce_wchar) ('A' + (int) i));
                ok = writeWav (folder.getChildFile (letter + ".wav"), renders[i].second) && ok;
                answers << folder.getFileName() << "," << letter << "," << renders[i].first << "\n";
            }
            if (! ok) { std::printf ("could not write to %s\n", folder.getFullPathName().toRawUTF8()); return 1; }
        }
    }
    out.getChildFile ("answers.csv").replaceWithText (answers);
    std::printf ("peak memory %.0f MB\n", peakMemoryMB());
    return 0;
}
