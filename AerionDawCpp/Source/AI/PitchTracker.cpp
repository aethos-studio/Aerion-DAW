#include "PitchTracker.h"
#include "Job.h"

namespace Aerion::AI
{
    namespace
    {
        constexpr double lowestHz = 38.0, highestHz = 1100.0;
        constexpr double touching = 0.001;    // notes closer than this move together
        constexpr double slowReach = 0.09;    // vibrato is faster than this average, drift slower
        constexpr double joinFade = 0.010;    // between copied and rendered sound
        constexpr double noSource = 1.0e-6;   // seconds of recording: nothing to play

        double hzToMidi (double hz)   { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
        double midiToHz (double m)    { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

        bool stop (Progress* p)   { return p != nullptr && p->shouldCancel(); }

        std::vector<float> mixToMono (const juce::AudioBuffer<float>& in)
        {
            std::vector<float> mono ((size_t) in.getNumSamples(), 0.0f);
            for (int ch = 0; ch < in.getNumChannels(); ++ch)
                juce::FloatVectorOperations::addWithMultiply (mono.data(), in.getReadPointer (ch),
                                                              1.0f / (float) in.getNumChannels(), in.getNumSamples());
            return mono;
        }

        /** The average pitch around a place in a note, without its vibrato. */
        float slowPitch (const PitchCurve& c, const PitchNote& n, double t)
        {
            const int from = juce::jmax (0, (int) std::ceil (juce::jmax (n.start, t - slowReach) / c.step));
            const int to   = juce::jmin ((int) c.midi.size() - 1, (int) std::floor (juce::jmin (n.end, t + slowReach) / c.step));
            double sum = 0.0; int count = 0;
            for (int i = from; i <= to; ++i)
                if (const float m = c.midi[(size_t) i]; m > 0.0f) { sum += m; ++count; }
            return count > 0 ? (float) (sum / count) : n.centre;
        }

        /** Semitones to add at a place in the recording inside this note. */
        double offsetInside (const PitchCurve& c, const PitchNote& n, double t)
        {
            double offset = n.shift;
            const float now = c.at (t);
            if (now > 0.0f && (n.drift > 0.0f || n.vibrato != 1.0f))
            {
                const double slow = slowPitch (c, n, t);
                offset += n.drift * (n.centre - slow) + (n.vibrato - 1.0) * (now - slow);
            }
            return offset;
        }

        float centreOf (const PitchCurve& c, double start, double end)
        {
            const double edge = 0.1 * (end - start);
            std::vector<float> v;
            for (int i = juce::jmax (0, (int) std::ceil ((start + edge) / c.step)); i * c.step <= end - edge && i < (int) c.midi.size(); ++i)
                if (c.midi[(size_t) i] > 0.0f) v.push_back (c.midi[(size_t) i]);
            if (v.empty())
                return c.at ((start + end) / 2.0);
            std::sort (v.begin(), v.end());
            // The middle half: a slide into the note does not pull its centre.
            const size_t a = v.size() / 4, b = juce::jmax (a + 1, v.size() - v.size() / 4);
            return (float) (std::accumulate (v.begin() + (std::ptrdiff_t) a, v.begin() + (std::ptrdiff_t) b, 0.0) / (double) (b - a));
        }

        //== time ==============================================================
        struct TimeMap
        {
            struct Point { double from, to; };
            std::vector<Point> points;

            TimeMap (const PitchNotes& notes, double length)
            {
                auto add = [this] (double from, double to)
                {
                    if (! points.empty())
                    {
                        from = juce::jmax (from, points.back().from);
                        to   = juce::jmax (to, points.back().to);
                        if (from == points.back().from && to == points.back().to) return;
                    }
                    points.push_back ({ from, to });
                };
                // The pause between two notes takes up the difference, but only
                // near them: a long one keeps its middle as it is.
                constexpr double reach = 0.5;
                add (0.0, 0.0);
                double from = 0.0, to = 0.0;
                auto pause = [&] (double nextFrom, double nextTo)
                {
                    if (nextFrom - from > 2.0 * reach)
                    {
                        if (from != to && to < from + reach)               add (from + reach, from + reach);
                        if (nextFrom != nextTo && nextTo > nextFrom - reach) add (nextFrom - reach, nextFrom - reach);
                    }
                    add (nextFrom, nextTo);
                };
                for (auto& n : notes)
                {
                    pause (n.start, n.newStart);
                    add (n.end, n.newEnd);
                    from = n.end; to = n.newEnd;
                }
                pause (length, length);
            }

            double forward (double t) const   { return convert (t, &Point::from, &Point::to); }
            double back (double t) const      { return convert (t, &Point::to, &Point::from); }

            double convert (double t, double Point::* in, double Point::* out) const
            {
                auto it = std::upper_bound (points.begin(), points.end(), t, [in] (double v, const Point& p) { return v < p.*in; });
                if (it == points.begin()) return points.front().*out;
                if (it == points.end())   return points.back().*out + (t - points.back().*in);
                const auto& a = *(it - 1); const auto& b = *it;
                return a.*out + (t - a.*in) * (b.*out - a.*out) / (b.*in - a.*in);
            }
        };

        //== the marks that grains are cut at ===================================
        struct Mark { int pos; bool voiced; };

        /** One mark per period where there is a pitch, one every 5 ms elsewhere. */
        std::vector<Mark> findMarks (const std::vector<float>& x, double rate, const PitchCurve& curve, int from, int to)
        {
            const int size = (int) x.size();
            std::vector<Mark> marks;
            int pos = juce::jmax (0, from);
            to = juce::jmin (size, to);
            while (pos < to)
            {
                const float midi = curve.at (pos / rate);
                if (midi <= 0.0f)
                {
                    marks.push_back ({ pos, false });
                    pos += juce::jmax (1, (int) (0.005 * rate));
                    continue;
                }

                const int period = juce::jmax (2, (int) std::lround (rate / midiToHz (midi)));
                if (marks.empty() || ! marks.back().voiced)
                {
                    // Start a voiced stretch on its loudest sample within one period.
                    int best = pos;
                    for (int i = pos; i < juce::jmin (size, pos + period); ++i)
                        if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) best])) best = i;
                    marks.push_back ({ best, true });
                    pos = best + period;
                    continue;
                }

                // Next: where the wave looks most like it did around the last mark.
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
                marks.push_back ({ juce::jmax (best, last + 1), true });
                pos = marks.back().pos + period;
            }
            return marks;
        }
    }

    void PitchNote::reset() noexcept
    {
        PitchNote fresh;
        fresh.start = start; fresh.end = end; fresh.centre = centre;
        fresh.newStart = start; fresh.newEnd = end;
        *this = fresh;
    }

    //== the curve in a file ===================================================
    static constexpr int curveFormat = 0x31504541;   // "AEP1"

    bool PitchCurve::save (const juce::File& file) const
    {
        juce::TemporaryFile temp (file);
        {
            juce::FileOutputStream out (temp.getFile());
            if (! out.openedOk()) return false;
            out.writeInt (curveFormat);
            out.writeDouble (step);
            out.writeDouble (length);
            out.writeFloat (unpitched);
            out.writeInt ((int) midi.size());
            for (float m : midi) out.writeFloat (m);
            for (size_t i = 0; i < midi.size(); ++i) out.writeFloat (i < level.size() ? level[i] : 0.0f);
            out.flush();
            if (out.getStatus().failed()) return false;
        }
        return temp.overwriteTargetFileWithTemporary();
    }

    PitchCurve PitchCurve::load (const juce::File& file)
    {
        PitchCurve c;
        juce::FileInputStream in (file);
        if (! in.openedOk() || in.readInt() != curveFormat) return {};
        c.step = in.readDouble();
        c.length = in.readDouble();
        c.unpitched = in.readFloat();
        const int count = in.readInt();
        if (! (c.step > 0.0) || count <= 0 || in.getNumBytesRemaining() != (juce::int64) count * 8) return {};
        c.midi.resize ((size_t) count);
        for (auto& m : c.midi)
        {
            m = in.readFloat();
            if (! (m >= 0.0f && m < 200.0f)) return {};
        }
        c.level.resize ((size_t) count);
        for (auto& l : c.level) l = juce::jlimit (0.0f, 1.0f, in.readFloat());
        return c;
    }

    namespace PitchTracker
    {
        //== finding the pitch (YIN) ============================================
        PitchCurve track (const juce::AudioBuffer<float>& audio, double sampleRate, Progress* progress)
        {
            PitchCurve curve;
            if (audio.getNumSamples() == 0 || audio.getNumChannels() == 0 || sampleRate <= 0.0)
                return curve;
            curve.length = audio.getNumSamples() / sampleRate;

            auto x = mixToMono (audio);
            // High sample rates cost four times as much and find nothing more.
            const int factor = juce::jmax (1, (int) (sampleRate / 40000.0));
            const double rate = sampleRate / factor;
            if (factor > 1)
            {
                const size_t n = x.size() / (size_t) factor;
                for (size_t i = 0; i < n; ++i)
                {
                    float sum = 0.0f;
                    for (int f = 0; f < factor; ++f) sum += x[i * (size_t) factor + (size_t) f];
                    x[i] = sum / (float) factor;
                }
                x.resize (n);
            }

            const int maxLag = (int) (rate / lowestHz), minLag = juce::jmax (2, (int) (rate / highestHz)), window = maxLag;
            const int hop = juce::jmax (1, (int) std::lround (rate * 256.0 / 44100.0));
            // What is compared lies from `ahead` before a place to a lag after it: centred
            // for a pitch around 200 Hz. Centred for the lowest pitch, all others would
            // be read 10 ms early, and vibrato could not be taken out.
            const int ahead = window / 2 + (int) (rate / 400.0);
            const int pad = window + maxLag;
            const int size = (int) x.size();
            x.insert (x.begin(), (size_t) pad, 0.0f);
            x.insert (x.end(), (size_t) pad + 1, 0.0f);
            curve.step = hop / rate;

            float loudest = 0.0f;
            std::vector<float> energies;
            std::vector<float> d ((size_t) maxLag + 1);

            // How alike the sound is to itself a little later, for all lags at once.
            const int order = (int) std::ceil (std::log2 (window + maxLag + 1));
            const int fftSize = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> early ((size_t) fftSize * 2), both ((size_t) fftSize * 2);
            auto difference = [&] (const float* p, int lag)
            {
                float sum = 0.0f;
                for (int i = 0; i < window; ++i) { const float e = p[i] - p[i + lag]; sum += e * e; }
                return sum;
            };
            for (int centre = 0; centre < size; centre += hop)
            {
                if ((centre / hop) % 64 == 0)
                {
                    if (stop (progress)) return {};
                    if (progress != nullptr) progress->set ((double) centre / size, "Finding the pitch");
                }
                const float* p = x.data() + (centre + pad - ahead);
                float found = 0.0f, energy = 0.0f;
                for (int i = 0; i < window; ++i) energy += p[i] * p[i];
                energy /= (float) window;
                energies.push_back (energy);
                loudest = juce::jmax (loudest, energy);

                if (energy > 1.0e-6f)
                {
                    std::fill (early.begin(), early.end(), 0.0f);
                    std::fill (both.begin(), both.end(), 0.0f);
                    std::copy_n (p, window, early.begin());
                    std::copy_n (p, window + maxLag, both.begin());
                    fft.performRealOnlyForwardTransform (early.data());
                    fft.performRealOnlyForwardTransform (both.data());
                    for (size_t i = 0; i < (size_t) fftSize; ++i)
                    {
                        const std::complex<float> a (early[2 * i], early[2 * i + 1]), c (both[2 * i], both[2 * i + 1]);
                        const auto product = std::conj (a) * c;
                        both[2 * i] = product.real(); both[2 * i + 1] = product.imag();
                    }
                    fft.performRealOnlyInverseTransform (both.data());

                    double sum = 0.0;
                    const double here = (double) energy * window;
                    double later = here;
                    d[0] = 1.0f;
                    for (int lag = 1; lag <= maxLag; ++lag)
                    {
                        later += (double) p[window + lag - 1] * p[window + lag - 1] - (double) p[lag - 1] * p[lag - 1];
                        const double diff = juce::jmax (0.0, here + later - 2.0 * both[(size_t) lag]);
                        sum += diff;
                        d[(size_t) lag] = sum > 0.0 ? (float) (diff * lag / sum) : 1.0f;
                    }
                    for (int lag = minLag; lag < maxLag; ++lag)
                    {
                        if (d[(size_t) lag] >= 0.15f) continue;
                        while (lag + 1 < maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                        // The place between two samples needs the exact differences.
                        const float a = difference (p, lag - 1), b = difference (p, lag), c = difference (p, lag + 1);
                        const float bend = a - 2.0f * b + c;
                        found = (float) hzToMidi (rate / (lag + (bend > 0.0f ? juce::jlimit (-1.0f, 1.0f, 0.5f * (a - c) / bend) : 0.0f)));
                        break;
                    }
                }
                curve.midi.push_back (juce::jmax (0.0f, found));
            }

            // One wrong value among good ones is a slip of the tracker.
            const auto raw = curve.midi;
            for (size_t i = 1; i + 1 < raw.size(); ++i)
            {
                const float a = raw[i - 1], b = raw[i], c = raw[i + 1];
                if (a > 0.0f && c > 0.0f && std::abs (a - c) < 1.0f && (b <= 0.0f || std::abs (b - (a + c) / 2.0f) > 1.0f))
                    curve.midi[i] = (a + c) / 2.0f;
            }

            for (float e : energies) curve.level.push_back (juce::jmin (1.0f, std::sqrt (2.0f * e)));

            int loud = 0, without = 0;
            for (size_t i = 0; i < energies.size(); ++i)
                if (energies[i] > 1.0e-6f && energies[i] > loudest * 0.003f)   // within 25 dB of the loudest
                {
                    ++loud;
                    if (curve.midi[i] <= 0.0f) ++without;
                }
            curve.unpitched = loud > 0 ? (float) without / (float) loud : 0.0f;
            return curve;
        }

        PitchNotes findNotes (const PitchCurve& c)
        {
            PitchNotes notes;
            if (! c.isValid()) return notes;
            const int size = (int) c.midi.size();
            const int reach = juce::jmax (1, (int) std::lround (slowReach / c.step));
            const int hold  = juce::jmax (2, (int) std::lround (0.035 / c.step));

            auto add = [&] (int from, int to)   // [from, to)
            {
                PitchNote n;
                n.start = n.newStart = juce::jmax (0.0, (from - 0.5) * c.step);
                n.end   = n.newEnd   = juce::jmin (c.length, (to - 0.5) * c.step);
                n.centre = centreOf (c, n.start, n.end);
                notes.push_back (n);
            };

            for (int i = 0; i < size;)
            {
                if (c.midi[(size_t) i] <= 0.0f) { ++i; continue; }
                int end = i;
                while (end < size && c.midi[(size_t) end] > 0.0f) ++end;

                // The run without vibrato.
                std::vector<double> sum ((size_t) (end - i) + 1, 0.0);
                for (int k = i; k < end; ++k) sum[(size_t) (k - i) + 1] = sum[(size_t) (k - i)] + c.midi[(size_t) k];
                auto mean = [&] (int a, int b)   { a = juce::jmax (a, i); b = juce::jmin (b, end); return (sum[(size_t) (b - i)] - sum[(size_t) (a - i)]) / juce::jmax (1, b - a); };
                auto slow = [&] (int k)          { return mean (k - reach, k + reach + 1); };

                std::vector<int> cuts { i };
                int away = 0;
                for (int k = i; k < end; ++k)
                {
                    const int from = cuts.back();
                    const double centre = k - from > 2 * reach ? mean (from + reach / 2, k - reach) : mean (from, from + reach);
                    away = k - from > hold && std::abs (slow (k) - centre) > 0.5 ? away + 1 : 0;
                    if (away < hold) continue;

                    // The new note begins where the pitch itself is halfway there.
                    const double next = mean (k + 1, k + reach);
                    int cut = juce::jmin (end - 1, k + reach);
                    const double half = (centre + next) / 2.0;
                    while (cut > from + 1 && (c.midi[(size_t) cut - 1] > half) == (next > centre)) --cut;
                    if (std::abs (next - centre) > 0.5 && cut - from > 1)
                    {
                        cuts.push_back (cut);
                        k = juce::jmax (k, cut);
                    }
                    away = 0;
                }
                cuts.push_back (end);

                // A piece too short to be a note belongs to the neighbour it sounds like.
                const int shortest = juce::jmax (2, (int) std::lround (0.06 / c.step));
                for (size_t k = 0; cuts.size() > 2 && k + 1 < cuts.size();)
                {
                    if (cuts[k + 1] - cuts[k] >= shortest) { ++k; continue; }
                    const double here = mean (cuts[k], cuts[k + 1]);
                    const bool toLeft = k + 2 == cuts.size()
                        || (k > 0 && std::abs (mean (cuts[k - 1], cuts[k]) - here) < std::abs (mean (cuts[k + 1], cuts[k + 2]) - here));
                    cuts.erase (cuts.begin() + (std::ptrdiff_t) (toLeft ? k : k + 1));
                    k = 0;
                }
                if (cuts.back() - cuts.front() >= shortest)
                    for (size_t k = 0; k + 1 < cuts.size(); ++k)
                        add (cuts[k], cuts[k + 1]);
                i = end;
            }

            // A break too short to hear as a pause: the notes touch.
            for (size_t k = 1; k < notes.size(); ++k)
                if (auto& a = notes[k - 1]; notes[k].start - a.end < 0.03)
                    a.end = a.newEnd = notes[k].start = notes[k].newStart = 0.5 * (a.end + notes[k].start);
            return notes;
        }

        //== rendering ==========================================================
        juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& in, double rate, const PitchCurve& curve,
                                         const PitchNotes& notes, Progress* progress)
        {
            juce::AudioBuffer<float> out;
            out.makeCopyOf (in);
            const int size = in.getNumSamples(), channels = in.getNumChannels();
            if (size == 0 || channels == 0 || ! curve.isValid() || ! anyEdited (notes))
                return out;

            const double length = size / rate;
            const TimeMap map (notes, length);

            // Semitones to add, for every step of the recording.
            const int steps = (int) curve.midi.size();
            std::vector<float> offset ((size_t) steps, 0.0f);
            const auto clampedOffset = [&] (const PitchNote& n, double t)
            {
                return offsetInside (curve, n, juce::jlimit (n.start, n.end, t));
            };
            for (size_t k = 0; k < notes.size(); ++k)
            {
                const auto& n = notes[k];
                const auto* before = k > 0 && n.start - notes[k - 1].end < touching ? &notes[k - 1] : nullptr;
                const auto* after  = k + 1 < notes.size() && notes[k + 1].start - n.end < touching ? &notes[k + 1] : nullptr;
                // A voiced scrap just outside a note follows it.
                const double from = before != nullptr ? n.start : n.start - 0.03, to = after != nullptr ? n.end : n.end + 0.03;
                for (int i = juce::jmax (0, (int) std::ceil (from / curve.step)); i < steps && i * curve.step < to; ++i)
                {
                    const double t = i * curve.step;
                    double o = clampedOffset (n, t);
                    // Glide from one touching note to the next, half in each.
                    if (before != nullptr)
                        if (const double half = juce::jmin (0.5 * before->transition, 0.5 * (n.end - n.start), 0.5 * (before->end - before->start)); t < n.start + half)
                            o = juce::jmap (0.5 + 0.5 * (t - n.start) / half, clampedOffset (*before, t), o);
                    if (after != nullptr)
                        if (const double half = juce::jmin (0.5 * n.transition, 0.5 * (n.end - n.start), 0.5 * (after->end - after->start)); t > n.end - half)
                            o = juce::jmap (0.5 + 0.5 * (t - n.end) / half, o, clampedOffset (*after, t));
                    offset[(size_t) i] = (float) o;
                }
            }
            auto offsetAt = [&] (double t)
            {
                const double at = juce::jlimit (0.0, (double) (steps - 1), t / curve.step);
                const int i = juce::jmin (steps - 1, (int) at), j = juce::jmin (steps - 1, i + 1);
                return offset[(size_t) i] + (at - i) * (offset[(size_t) j] - offset[(size_t) i]);
            };

            // The stretches of the new sound that differ from the recording.
            struct Span { int from, to; };
            std::vector<Span> spans;
            auto mark = [&] (double a, double b)
            {
                const int from = juce::jlimit (0, size, (int) std::floor (a * rate)), to = juce::jlimit (0, size, (int) std::ceil (b * rate));
                if (to > from) spans.push_back ({ from, to });
            };
            for (size_t p = 1; p < map.points.size(); ++p)
            {
                const auto& a = map.points[p - 1]; const auto& b = map.points[p];
                if (std::abs (a.from - a.to) > 1.0e-6 || std::abs (b.from - b.to) > 1.0e-6) mark (a.to, b.to);
            }
            for (int i = 0; i < steps; ++i)
                if (std::abs (offset[(size_t) i]) > 1.0e-4f)
                    mark (map.forward ((i - 1) * curve.step), map.forward ((i + 1) * curve.step));
            std::sort (spans.begin(), spans.end(), [] (const Span& a, const Span& b) { return a.from < b.from; });
            const int fade = juce::jmax (1, (int) (joinFade * rate));
            std::vector<Span> merged;
            for (auto& s : spans)
            {
                if (! merged.empty() && s.from <= merged.back().to + 4 * fade) merged.back().to = juce::jmax (merged.back().to, s.to);
                else merged.push_back (s);
            }

            const auto mono = mixToMono (in);
            const int margin = (int) (2.5 * rate / lowestHz) + 2 * fade;
            int spanIndex = 0;
            for (auto& s : merged)
            {
                if (stop (progress)) return {};
                const int from = juce::jmax (0, s.from - fade), to = juce::jmin (size, s.to + fade);   // with the joins
                const int first = juce::jmax (0, from - margin), last = juce::jmin (size, to + margin);
                const int count = last - first;
                const auto marks = findMarks (mono, rate, curve,
                                              (int) (map.back (first / rate) * rate), (int) (map.back (last / rate) * rate) + margin);
                if (marks.size() < 3) continue;

                juce::AudioBuffer<float> made (channels, count);
                made.clear();
                std::vector<float> weight ((size_t) count, 0.0f);

                size_t k = 0, usedBefore = marks.size();
                bool flipped = false;
                double at = map.forward (marks.front().pos / rate) * rate;
                int rounds = 0;
                while (at < last)
                {
                    if ((++rounds & 1023) == 0)
                    {
                        if (stop (progress)) return {};
                        if (progress != nullptr)
                            progress->set ((spanIndex + juce::jlimit (0.0, 1.0, (at - first) / count)) / (double) merged.size(), "Rendering the notes");
                    }
                    const double source = map.back (at / rate) * rate;
                    while (k + 1 < marks.size() && std::abs (marks[k + 1].pos - source) <= std::abs (marks[k].pos - source)) ++k;

                    const int centre = marks[k].pos;
                    const int left  = juce::jmax (1, k > 0 ? centre - marks[k - 1].pos : marks[k + 1].pos - centre);
                    const int right = juce::jmax (1, k + 1 < marks.size() ? marks[k + 1].pos - centre : left);
                    // The same piece of noise again and again would hum: play every other one backwards.
                    flipped = ! marks[k].voiced && usedBefore == k && ! flipped;
                    usedBefore = k;

                    const int a = juce::jmax (first, (int) std::ceil (at - left)), b = juce::jmin (last, (int) std::ceil (at + right));
                    for (int o = a; o < b; ++o)
                    {
                        const double d = o - at;
                        const float w = (float) (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / (d < 0 ? left : right)));
                        weight[(size_t) (o - first)] += w;
                        const double pos = flipped ? centre - d : centre + d;
                        const int i = (int) std::floor (pos);
                        const float f = (float) (pos - i);
                        if (i < 1 || i + 2 >= size) continue;
                        for (int ch = 0; ch < channels; ++ch)
                        {
                            const float* x = in.getReadPointer (ch) + i;
                            const float v = f < 1.0e-6f ? x[0]
                                : x[0] + 0.5f * f * (x[1] - x[-1] + f * (2.0f * x[-1] - 5.0f * x[0] + 4.0f * x[1] - x[2]
                                                                         + f * (3.0f * (x[0] - x[1]) + x[2] - x[-1])));
                            made.getWritePointer (ch)[o - first] += w * v;
                        }
                    }

                    // Where nothing is edited, sit on the recording's own marks, so
                    // that the join to the copied sound cannot be heard.
                    const double semis = marks[k].voiced ? offsetAt (source / rate) : 0.0;
                    if (std::abs (at - source) < 1.0 && std::abs (semis) < 1.0e-4 && k + 1 < marks.size())
                    {
                        size_t next = k + 1;
                        while (next + 1 < marks.size() && marks[next].pos < at + 0.5 * right) ++next;
                        if (std::abs (map.forward (marks[next].pos / rate) * rate - marks[next].pos) < 1.0)
                        {
                            at = juce::jmax (at + 1.0, (double) marks[next].pos);
                            continue;
                        }
                    }
                    at += juce::jmax (8.0, right / std::pow (2.0, semis / 12.0));
                }

                for (int ch = 0; ch < channels; ++ch)
                {
                    const float* from1 = in.getReadPointer (ch);
                    float* to1 = out.getWritePointer (ch);
                    for (int o = from; o < to; ++o)
                    {
                        // Closer grains add up like separate sounds, so their power counts.
                        const float w = weight[(size_t) (o - first)];
                        const float v = made.getReadPointer (ch)[o - first] / (w > 1.0f ? std::sqrt (w) : juce::jmax (0.35f, w));
                        // No joins at the very start and end of the file.
                        const float inFade  = from == 0 ? 1.0f : juce::jlimit (0.0f, 1.0f, (float) (o - from) / (float) fade);
                        const float outFade = to == size ? 1.0f : juce::jlimit (0.0f, 1.0f, (float) (to - o) / (float) fade);
                        const float mix = juce::jmin (inFade, outFade);
                        to1[o] = mix >= 1.0f ? v : from1[o] + mix * (v - from1[o]);
                    }
                }
                ++spanIndex;
            }

            //== gain, and silence where a note moved away from its neighbour ====
            auto ramp = [&] (double a, double b, float g0, float g1)
            {
                const int i0 = juce::jlimit (0, size, (int) std::lround (a * rate)), i1 = juce::jlimit (0, size, (int) std::lround (b * rate));
                if (i1 <= i0 || (g0 == 1.0f && g1 == 1.0f)) return;
                for (int ch = 0; ch < channels; ++ch) out.applyGainRamp (ch, i0, i1 - i0, g0, g1);
            };
            for (size_t k = 0; k < notes.size(); ++k)
            {
                const auto& n = notes[k];
                const double len = n.newEnd - n.newStart, edge = juce::jmin (0.008, 0.25 * len);
                auto neighbour = [&] (bool earlier)
                {
                    if (earlier ? k == 0 : k + 1 == notes.size()) return 0.0f;
                    const auto& o = notes[earlier ? k - 1 : k + 1];
                    const double gap = earlier ? n.newStart - o.newEnd : o.newStart - n.newEnd;
                    return gap < touching ? 0.5f * (n.gainDb + o.gainDb) : 0.0f;
                };
                const float g = juce::Decibels::decibelsToGain (n.gainDb, -100.0f);
                ramp (n.newStart, n.newStart + edge, juce::Decibels::decibelsToGain (neighbour (true), -100.0f), g);
                ramp (n.newStart + edge, n.newEnd - edge, g, g);
                ramp (n.newEnd - edge, n.newEnd, g, juce::Decibels::decibelsToGain (neighbour (false), -100.0f));
            }
            for (size_t p = 1; p < map.points.size(); ++p)
            {
                const auto& a = map.points[p - 1]; const auto& b = map.points[p];
                if (b.from - a.from > noSource || b.to - a.to < touching) continue;
                const double edge = juce::jmin (0.004, 0.25 * (b.to - a.to));
                if (a.to > 0.0) ramp (a.to, a.to + edge, 1.0f, 0.0f); else ramp (0.0, edge, 0.0f, 0.0f);
                ramp (a.to + edge, b.to - edge, 0.0f, 0.0f);
                ramp (b.to - edge, b.to, 0.0f, 1.0f);
            }
            return out;
        }

        //== editing ============================================================
        bool anyEdited (const PitchNotes& notes)
        {
            return std::any_of (notes.begin(), notes.end(), [] (const auto& n) { return n.isEdited(); });
        }

        static bool touches (const PitchNotes& n, int left)
        {
            return left >= 0 && left + 1 < (int) n.size() && n[(size_t) left + 1].newStart - n[(size_t) left].newEnd < touching;
        }

        double moveInTime (PitchNotes& notes, const std::vector<int>& which, double seconds, double fileLength)
        {
            auto sorted = which;
            std::sort (sorted.begin(), sorted.end());
            sorted.erase (std::unique (sorted.begin(), sorted.end()), sorted.end());
            sorted.erase (std::remove_if (sorted.begin(), sorted.end(), [&] (int i) { return i < 0 || i >= (int) notes.size(); }), sorted.end());

            // Runs of neighbours move as one piece. The one in front goes first.
            std::vector<std::pair<int, int>> runs;
            for (int i : sorted)
                if (! runs.empty() && runs.back().second + 1 == i) runs.back().second = i;
                else runs.push_back ({ i, i });
            const double before = sorted.empty() ? 0.0 : notes[(size_t) sorted.front()].newStart;
            if (seconds > 0.0) std::reverse (runs.begin(), runs.end());

            for (auto [a, b] : runs)
            {
                const bool left = touches (notes, a - 1), right = touches (notes, b);
                const double low  = a == 0 ? 0.0 : left ? notes[(size_t) a - 1].newStart + minNote : notes[(size_t) a - 1].newEnd;
                const double high = b + 1 == (int) notes.size() ? fileLength
                                  : right ? notes[(size_t) b + 1].newEnd - minNote : notes[(size_t) b + 1].newStart;
                const double d = juce::jlimit (juce::jmin (0.0, low - notes[(size_t) a].newStart),
                                               juce::jmax (0.0, high - notes[(size_t) b].newEnd), seconds);
                for (int i = a; i <= b; ++i) { notes[(size_t) i].newStart += d; notes[(size_t) i].newEnd += d; }
                if (left)  notes[(size_t) a - 1].newEnd = notes[(size_t) a].newStart;
                if (right) notes[(size_t) b + 1].newStart = notes[(size_t) b].newEnd;
            }
            return sorted.empty() ? 0.0 : notes[(size_t) sorted.front()].newStart - before;
        }

        void moveEdge (PitchNotes& notes, int i, bool startEdge, double to, double fileLength)
        {
            if (i < 0 || i >= (int) notes.size()) return;
            auto& n = notes[(size_t) i];
            const int other = startEdge ? i - 1 : i + 1;
            const bool has = other >= 0 && other < (int) notes.size();
            const bool joined = touches (notes, startEdge ? i - 1 : i);
            if (startEdge)
            {
                const double low = ! has ? 0.0 : joined ? notes[(size_t) other].newStart + minNote : notes[(size_t) other].newEnd;
                n.newStart = juce::jlimit (juce::jmin (low, n.newStart), juce::jmax (low, n.newEnd - minNote), to);
                if (joined) notes[(size_t) other].newEnd = n.newStart;
            }
            else
            {
                const double high = ! has ? fileLength : joined ? notes[(size_t) other].newEnd - minNote : notes[(size_t) other].newStart;
                n.newEnd = juce::jlimit (juce::jmin (high, n.newStart + minNote), juce::jmax (high, n.newEnd), to);
                if (joined) notes[(size_t) other].newStart = n.newEnd;
            }
        }

        bool split (PitchNotes& notes, int i, double at, const PitchCurve& curve)
        {
            if (i < 0 || i >= (int) notes.size()) return false;
            auto a = notes[(size_t) i];
            if (at - a.newStart < minNote || a.newEnd - at < minNote) return false;
            auto b = a;
            const double cut = a.start + (at - a.newStart) * (a.end - a.start) / (a.newEnd - a.newStart);
            const float was = a.centre;
            a.end = b.start = cut;
            a.newEnd = b.newStart = at;
            a.centre = centreOf (curve, a.start, a.end);
            b.centre = centreOf (curve, b.start, b.end);
            // Taking out drift pulled both halves to the old centre: keep that sound.
            a.shift += a.drift * (was - a.centre);
            b.shift += b.drift * (was - b.centre);
            if (std::abs (a.shift) < 1.0e-4f) a.shift = 0.0f;
            if (std::abs (b.shift) < 1.0e-4f) b.shift = 0.0f;
            notes[(size_t) i] = a;
            notes.insert (notes.begin() + i + 1, b);
            return true;
        }

        bool join (PitchNotes& notes, int first, int last, const PitchCurve& curve)
        {
            if (first < 0 || last >= (int) notes.size() || last <= first) return false;
            auto& n = notes[(size_t) first];
            n.end = notes[(size_t) last].end;
            n.newEnd = notes[(size_t) last].newEnd;
            n.transition = notes[(size_t) last].transition;
            n.centre = centreOf (curve, n.start, n.end);
            notes.erase (notes.begin() + first + 1, notes.begin() + last + 1);
            return true;
        }

        void correct (PitchNotes& notes, const std::vector<int>& which, float strength, float speed,
                      const std::function<double (double, double)>& target)
        {
            for (int i : which)
            {
                if (i < 0 || i >= (int) notes.size()) continue;
                auto& n = notes[(size_t) i];
                n.shift = strength * (float) (target (n.centre, (n.newStart + n.newEnd) / 2.0) - n.centre);
                n.drift = strength * speed;
                n.transition = juce::jmap (speed, 0.2f, 0.01f);
            }
        }

        double toNewTime (const PitchNotes& n, double t, double length)      { return TimeMap (n, length).forward (t); }
        double toSourceTime (const PitchNotes& n, double t, double length)   { return TimeMap (n, length).back (t); }

        float editedPitchAt (const PitchCurve& c, const PitchNote& n, double t)
        {
            const float now = c.at (t);
            return now > 0.0f ? (float) (now + offsetInside (c, n, t)) : 0.0f;
        }
    }
}
