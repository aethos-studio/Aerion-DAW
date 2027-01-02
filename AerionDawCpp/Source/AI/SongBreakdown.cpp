#include "SongBreakdown.h"
#include "ClipAnalysis.h"
#include "ClipStems.h"
#include "StemSeparator.h"
#include "Worker.h"

#include <numeric>

namespace Aerion::AI
{
    namespace
    {
        constexpr int cacheVersion = 1;

        juce::String clock (double seconds)
        {
            const int s = juce::jmax (0, juce::roundToInt (seconds));
            return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
        }

        /** Reads audio that is already in memory. */
        class BufferReader final : public juce::AudioFormatReader
        {
        public:
            BufferReader (const juce::AudioBuffer<float>& b, double rate) : juce::AudioFormatReader (nullptr, "Memory"), buffer (b)
            {
                sampleRate = rate;
                bitsPerSample = 32;
                usesFloatingPointData = true;
                numChannels = (unsigned int) b.getNumChannels();
                lengthInSamples = b.getNumSamples();
            }

            bool readSamples (int* const* dest, int numDest, int destStart, juce::int64 start, int num) override
            {
                clearSamplesBeyondAvailableLength (dest, numDest, destStart, start, num, lengthInSamples);
                for (int c = 0; c < numDest && num > 0; ++c)
                    if (dest[c] != nullptr && c < buffer.getNumChannels())
                        juce::FloatVectorOperations::copy (reinterpret_cast<float*> (dest[c]) + destStart, buffer.getReadPointer (c, (int) start), num);
                return true;
            }

        private:
            const juce::AudioBuffer<float>& buffer;
        };

        juce::String clocks (const std::vector<Seconds>& spans, double length)
        {
            if (spans.size() == 1 && spans[0].getStart() < 6.0 && spans[0].getEnd() > length - 6.0)
                return "throughout";
            juce::StringArray out;
            for (const auto& s : spans)
                out.add (clock (s.getStart()) + "-" + clock (s.getEnd()));
            if (out.size() > 6)
            {
                const int more = out.size() - 5;
                out.removeRange (5, more);
                out.add ("and " + juce::String (more) + " more times");
            }
            return out.joinIntoString (", ");
        }

        juce::var toVar (const std::vector<Seconds>& spans)
        {
            juce::Array<juce::var> out;
            for (const auto& s : spans)
                out.add (juce::Array<juce::var> { s.getStart(), s.getEnd() });
            return out;
        }

        std::vector<Seconds> spansFrom (const juce::var& v)
        {
            std::vector<Seconds> out;
            if (auto* list = v.getArray())
                for (const auto& s : *list)
                    out.push_back ({ (double) s[0], (double) s[1] });
            return out;
        }

        juce::var toVar (const std::vector<HeardSound>& sounds)
        {
            juce::Array<juce::var> out;
            for (const auto& s : sounds)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("name", s.name);
                o->setProperty ("score", s.score);
                o->setProperty ("when", toVar (s.when));
                out.add (o);
            }
            return out;
        }

        std::vector<HeardSound> soundsFrom (const juce::var& v)
        {
            std::vector<HeardSound> out;
            if (auto* list = v.getArray())
                for (const auto& s : *list)
                    out.push_back ({ s["name"].toString(), (float) (double) s["score"], spansFrom (s["when"]) });
            return out;
        }

        juce::var toVar (const Assistant::MixStats& s)
        {
            juce::Array<juce::var> out { s.silent, s.lufs, s.loudestLufs, s.truePeakDb, s.crestDb, s.correlation, s.widthDb };
            for (auto b : s.bandDb)
                out.add (b);
            return out;
        }

        Assistant::MixStats statsFrom (const juce::var& v)
        {
            Assistant::MixStats s;
            s.silent = (bool) v[0];      s.lufs = v[1];     s.loudestLufs = v[2];  s.truePeakDb = v[3];
            s.crestDb = v[4];            s.correlation = v[5]; s.widthDb = v[6];
            for (int i = 0; i < Assistant::MixStats::kBands; ++i)
                s.bandDb[i] = v[7 + i];
            return s;
        }

        juce::String width (const Assistant::MixStats& s)
        {
            return s.widthDb < -25.0 ? "in the centre" : s.widthDb < -12.0 ? "slightly wide" : s.widthDb < -5.0 ? "wide" : "very wide";
        }

        juce::String dynamics (const Assistant::MixStats& s)
        {
            return s.crestDb < 10.0 ? "dense, little between its peaks and its average" : s.crestDb < 16.0 ? "moderately dynamic" : "very dynamic, with peaks far above its average";
        }

        /** Which bands carry the sound. */
        juce::String weight (const Assistant::MixStats& s)
        {
            static constexpr const char* names[] = { "sub (below 60 Hz)", "bass (60-250 Hz)", "low mids (250-500 Hz)",
                                                     "mids (500 Hz-2 kHz)", "upper mids (2-6 kHz)", "treble (above 6 kHz)" };
            std::vector<int> order { 0, 1, 2, 3, 4, 5 };
            std::sort (order.begin(), order.end(), [&] (int a, int b) { return s.bandDb[a] > s.bandDb[b]; });
            return juce::String (names[order[0]]) + (s.bandDb[order[1]] > s.bandDb[order[0]] - 4.0 ? ", " + juce::String (names[order[1]]) : juce::String());
        }
    }

    //==============================================================================
    namespace Listening
    {
        namespace
        {
            // AudioSet classes by their place in its list. `general`: only when
            // nothing more exact of the same group was heard.
            struct Known { int index; const char* name; int group = 0; bool general = false; };

            const std::vector<Known>& known (Kind kind)
            {
                static const std::vector<Known> drums {
                    { 162, "Drum kit" }, { 163, "Drum machine" }, { 165, "Snare drum" }, { 168, "Bass drum" }, { 172, "Hi-hat" },
                    { 171, "Cymbals" }, { 166, "Rimshot" }, { 174, "Tambourine" }, { 176, "Shaker or maracas" }, { 173, "Wood block" },
                    { 170, "Tabla" }, { 169, "Timpani" }, { 63, "Hand claps" }, { 62, "Finger snaps" }, { 218, "Beatboxing" }, { 177, "Gong" } };
                static const std::vector<Known> bass {
                    { 142, "Bass guitar" }, { 194, "Double bass" }, { 158, "Synth bass" } };
                static const std::vector<Known> vocals {
                    { 27, "Singing", 1, true }, { 32, "Male singing", 1 }, { 33, "Female singing", 1 }, { 34, "Child singing", 1 },
                    { 35, "Synthetic singing", 1 }, { 28, "Choir", 1 }, { 36, "Rapping" }, { 30, "Chanting" }, { 37, "Humming" },
                    { 0, "Speech" }, { 14, "Screaming" }, { 15, "Whispering" }, { 29, "Yodelling" } };
                static const std::vector<Known> other {
                    { 140, "Guitar", 1, true }, { 141, "Electric guitar", 1 }, { 143, "Acoustic guitar", 1 }, { 144, "Steel or slide guitar", 1 },
                    { 147, "Banjo" }, { 148, "Sitar" }, { 149, "Mandolin" }, { 150, "Zither" }, { 151, "Ukulele" },
                    { 152, "Keyboard", 2, true }, { 153, "Piano", 2 }, { 154, "Electric piano", 2 }, { 160, "Harpsichord", 2 },
                    { 155, "Organ", 2 }, { 157, "Hammond organ", 2 }, { 158, "Synthesizer", 2 }, { 159, "Sampler", 2 },
                    { 179, "Mallet percussion", 3, true }, { 180, "Marimba or xylophone", 3 }, { 181, "Glockenspiel", 3 }, { 182, "Vibraphone", 3 },
                    { 183, "Steel pan", 3 }, { 178, "Tubular bells", 3 }, { 205, "Chimes", 3 }, { 184, "Orchestra" },
                    { 185, "Brass", 4, true }, { 186, "French horn", 4 }, { 187, "Trumpet", 4 }, { 188, "Trombone", 4 },
                    { 189, "Bowed strings", 5, true }, { 190, "String section", 5 }, { 191, "Violin or fiddle", 5 }, { 193, "Cello", 5 }, { 192, "Pizzicato strings", 5 },
                    { 195, "Woodwind", 6, true }, { 196, "Flute", 6 }, { 197, "Saxophone", 6 }, { 198, "Clarinet", 6 },
                    { 199, "Harp" }, { 208, "Harmonica" }, { 209, "Accordion" }, { 210, "Bagpipes" }, { 211, "Didgeridoo" }, { 213, "Theremin" },
                    { 215, "Turntable scratching" } };
                static const std::vector<Known> mix {
                    { 216, "Pop" }, { 217, "Hip hop" }, { 219, "Rock", 1, true }, { 220, "Heavy metal", 1 }, { 221, "Punk rock", 1 }, { 222, "Grunge", 1 },
                    { 223, "Progressive rock", 1 }, { 224, "Rock and roll", 1 }, { 225, "Psychedelic rock", 1 }, { 226, "Rhythm and blues" },
                    { 227, "Soul" }, { 228, "Reggae" }, { 229, "Country" }, { 230, "Swing" }, { 231, "Bluegrass" }, { 232, "Funk" }, { 233, "Folk" },
                    { 235, "Jazz" }, { 236, "Disco" }, { 237, "Classical" }, { 238, "Opera" }, { 239, "Electronic", 2, true }, { 240, "House", 2 },
                    { 241, "Techno", 2 }, { 242, "Dubstep", 2 }, { 243, "Drum and bass", 2 }, { 246, "Ambient", 2 }, { 247, "Trance", 2 },
                    { 248, "Latin American" }, { 249, "Salsa" }, { 250, "Flamenco" }, { 251, "Blues" }, { 253, "New age" }, { 257, "Afrobeat" },
                    { 259, "Gospel" }, { 263, "Ska" }, { 234, "Middle Eastern" }, { 270, "Soundtrack" }, { 272, "Video game music" } };
                switch (kind)
                {
                    case Kind::drums:  return drums;
                    case Kind::bass:   return bass;
                    case Kind::vocals: return vocals;
                    case Kind::mix:    return mix;
                    case Kind::other:  break;
                }
                return other;
            }

            std::vector<Seconds> joined (std::vector<Seconds> spans, double gap, double shortest)
            {
                std::vector<Seconds> out;
                for (const auto& s : spans)
                    if (! out.empty() && s.getStart() - out.back().getEnd() <= gap)
                        out.back().setEnd (juce::jmax (out.back().getEnd(), s.getEnd()));
                    else
                        out.push_back (s);
                out.erase (std::remove_if (out.begin(), out.end(), [shortest] (const auto& s) { return s.getLength() < shortest; }), out.end());
                return out;
            }

            float loudLevel (std::vector<float> levels)
            {
                if (levels.empty())
                    return -100.0f;
                std::sort (levels.begin(), levels.end());
                return levels[(levels.size() - 1) * 9 / 10];
            }
        }

        std::vector<HeardSound> identify (const Scores& scores, Kind kind, const std::vector<Seconds>& plays)
        {
            constexpr float lowest = 0.15f;
            std::vector<HeardSound> out;
            std::vector<const Known*> from;
            if (scores.windows.empty())
                return out;

            for (const auto& k : known (kind))
            {
                std::vector<float> s;
                for (const auto& w : scores.windows)
                    s.push_back (w[(size_t) k.index]);

                // A part that comes in for one section counts as much as one that
                // plays throughout, but a single odd window in a long song does not.
                auto sorted = s;
                std::sort (sorted.begin(), sorted.end(), std::greater<>());
                const auto n = juce::jlimit ((size_t) 1, sorted.size(), juce::jmax ((size_t) 2, sorted.size() / 5));
                const float score = std::accumulate (sorted.begin(), sorted.begin() + (std::ptrdiff_t) n, 0.0f) / (float) n;
                if (score < lowest)
                    continue;

                HeardSound sound { k.name, score, {} };
                for (size_t i = 0; i < s.size(); ++i)
                    if (s[i] >= juce::jmax (lowest * 0.75f, score * 0.5f))
                    {
                        // A window says most about its middle: neighbours share the rest.
                        auto t = scores.times[i];
                        if (i > 0 && scores.times[i - 1].intersects (t))             t.setStart (t.getStart() + hop * 0.5);
                        if (i + 1 < s.size() && scores.times[i + 1].intersects (t))  t.setEnd (t.getEnd() - hop * 0.5);
                        if (plays.empty())
                            sound.when.push_back (t);
                        for (const auto& p : plays)
                            if (const auto both = p.getIntersectionWith (t); ! both.isEmpty())
                                sound.when.push_back (both);
                    }
                sound.when = joined (std::move (sound.when), hop * 0.5, 0.5);
                if (sound.when.empty())
                    continue;
                if (std::none_of (out.begin(), out.end(), [&] (const auto& h) { return h.name == sound.name; }))
                {
                    out.push_back (std::move (sound));
                    from.push_back (&k);
                }
            }

            // Left out: a general name where an exact one will do, a much weaker
            // one of a family (a piano always looks a little like a harpsichord),
            // and what is faint beside the surest.
            float best = 0.0f;
            for (const auto& h : out)
                best = juce::jmax (best, h.score);
            std::vector<HeardSound> kept;
            for (size_t i = 0; i < out.size(); ++i)
            {
                bool better = out[i].score < best * 0.3f;
                for (size_t j = 0; j < out.size(); ++j)
                    if (from[i]->group != 0 && from[i]->group == from[j]->group)
                        better = better || (from[i]->general ? ! from[j]->general && out[j].score >= out[i].score * 0.4f
                                                             : ! from[j]->general && out[i].score < out[j].score * 0.5f);
                if (! better)
                    kept.push_back (out[i]);
            }
            std::stable_sort (kept.begin(), kept.end(), [] (const auto& a, const auto& b) { return a.score > b.score; });
            const size_t most = kind == Kind::mix ? 3 : 6;
            if (kept.size() > most)
                kept.resize (most);
            return kept;
        }

        std::vector<float> levels (const juce::AudioBuffer<float>& audio, double rate)
        {
            std::vector<float> out;
            const int second = juce::jmax (1, juce::roundToInt (rate));
            for (int pos = 0; pos < audio.getNumSamples(); pos += second)
            {
                const int n = juce::jmin (second, audio.getNumSamples() - pos);
                if (n < second / 4 && pos > 0)
                    break;
                double sum = 0.0;
                for (int c = 0; c < audio.getNumChannels(); ++c)
                    sum += juce::square ((double) audio.getRMSLevel (c, pos, n));
                out.push_back (juce::Decibels::gainToDecibels ((float) std::sqrt (sum / juce::jmax (1, audio.getNumChannels())), -100.0f));
            }
            return out;
        }

        std::vector<Seconds> playing (const std::vector<float>& levels, float songDb)
        {
            const float loud = loudLevel (levels);
            if (loud < songDb - 32.0f || loud < -65.0f)
                return {};
            const float floor = juce::jmax (loud - 24.0f, songDb - 38.0f);
            std::vector<Seconds> spans;
            for (size_t i = 0; i < levels.size(); ++i)
                if (levels[i] >= floor)
                    spans.push_back ({ (double) i, (double) i + 1.0 });
            return joined (std::move (spans), 4.0, 2.0);
        }

        std::vector<SongSection> sections (const juce::StringArray& names, const std::vector<std::vector<float>>& partLevels,
                                           const std::vector<std::vector<Seconds>>& plays, const std::vector<float>& mixLevels)
        {
            const int seconds = (int) mixLevels.size();
            if (seconds == 0)
                return {};
            const float floor = loudLevel (mixLevels) - 36.0f;

            // How much each part's level differs between the 8 seconds after a
            // point and the 8 before it, added up: high where parts come or go.
            auto mean = [&] (const std::vector<float>& l, int from, int to)
            {
                float sum = 0.0f;
                for (int i = from; i < to; ++i)
                    sum += juce::jmax (floor, i < (int) l.size() ? l[(size_t) i] : floor);
                return sum / (float) juce::jmax (1, to - from);
            };
            constexpr int reach = 8, shortest = 6;
            std::vector<float> change ((size_t) seconds, 0.0f);
            for (int t = 3; t <= seconds - 3; ++t)
                for (const auto& l : partLevels)
                    change[(size_t) t] += std::abs (mean (l, t, juce::jmin (seconds, t + reach)) - mean (l, juce::jmax (0, t - reach), t));

            std::vector<int> cuts { 0 };
            for (int t = shortest; t <= seconds - shortest; ++t)
            {
                const auto here = change[(size_t) t];
                const auto from = change.begin() + juce::jmax (0, t - shortest), to = change.begin() + juce::jmin (seconds, t + shortest + 1);
                if (here >= 8.0f && here >= *std::max_element (from, to) && t - cuts.back() >= shortest)
                    cuts.push_back (t);
            }
            cuts.push_back (seconds);

            auto power = [&] (int from, int to)
            {
                double sum = 0.0;
                for (int i = from; i < to; ++i)
                    sum += std::pow (10.0, mixLevels[(size_t) i] / 10.0);
                return 10.0 * std::log10 (juce::jmax (1.0e-10, sum / juce::jmax (1, to - from)));
            };
            const double whole = power (0, seconds);

            std::vector<SongSection> out;
            for (size_t i = 0; i + 1 < cuts.size(); ++i)
            {
                SongSection s;
                s.time = { (double) cuts[i], (double) cuts[i + 1] };
                s.loudnessDb = power (cuts[i], cuts[i + 1]) - whole;
                for (int p = 0; p < names.size(); ++p)
                {
                    double covered = 0.0;
                    for (const auto& span : plays[(size_t) p])
                        covered += span.getIntersectionWith (s.time).getLength();
                    if (covered >= 0.5 * s.time.getLength())
                        s.parts.add (names[p]);
                }
                out.push_back (std::move (s));
            }
            return out;
        }

       #if AERION_LOCAL_AI
        Scores listen (OnnxSession& session, const juce::AudioBuffer<float>& audio, double rate, const std::vector<Seconds>& plays, Progress& progress)
        {
            Scores out;
            const int samples = audio.getNumSamples();
            if (samples == 0 || plays.empty())
                return out;

            juce::AudioBuffer<float> mono (1, samples);
            mono.clear();
            for (int c = 0; c < audio.getNumChannels(); ++c)
                mono.addFrom (0, 0, audio, c, 0, samples, 1.0f / (float) audio.getNumChannels());
            mono = StemSeparator::resample (mono, rate, sampleRate);

            const double length = mono.getNumSamples() / sampleRate;
            const int size = (int) (window * sampleRate);
            std::vector<double> starts;
            for (double t = 0.0; t == 0.0 || t + window <= length + 0.01; t += hop)
            {
                double covered = 0.0;
                for (const auto& p : plays)
                    covered += p.getIntersectionWith ({ t, t + window }).getLength();
                if (covered >= 3.0 || length < window)
                    starts.push_back (t);
            }

            const auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
            const std::array<int64_t, 2> shape { 1, size };
            std::vector<float> input ((size_t) size);
            for (auto t : starts)
            {
                if (progress.shouldCancel())
                    return {};
                const int from = juce::roundToInt (t * sampleRate);
                const int n = juce::jmin (size, mono.getNumSamples() - from);
                if (n <= 0)
                    break;
                std::fill (input.begin(), input.end(), 0.0f);
                const float peak = mono.getMagnitude (0, from, n);
                if (peak < 1.0e-4f)
                    continue;
                juce::FloatVectorOperations::copyWithMultiply (input.data(), mono.getReadPointer (0, from), 0.5f / peak, n);

                std::vector<Ort::Value> inputs;
                inputs.push_back (Ort::Value::CreateTensor<float> (memory, input.data(), input.size(), shape.data(), shape.size()));
                auto result = session.run ({ "audio" }, inputs, { "scores" }, &progress);
                if (result.empty() || result[0].GetTensorTypeAndShapeInfo().GetElementCount() != (size_t) numClasses)
                    throw std::runtime_error ("The instrument model gave an unexpected answer.");
                auto& scores = out.windows.emplace_back();
                std::copy_n (result[0].GetTensorData<float>(), numClasses, scores.begin());
                out.times.push_back ({ t, juce::jmin (length, t + window) });
            }
            return out;
        }
       #endif
    }

    //==============================================================================
    void SongListener::breakDown (const juce::File& file, const Models& models, AnalysisCache& cache, Progress& progress, SongBreakdown& out)
    {
        const auto keep = [&out, id = out.clipID, clip = out.clipName, timing = out.timing, name = file.getFileName()] (SongBreakdown found)
        {
            out = std::move (found);
            out.clipID = id;
            out.clipName = clip;
            out.timing = timing;
            out.fileName = name;
        };
        const auto cacheKey = AnalysisCache::keyFor (file);
        if (auto known = SongBreakdown::fromVar (cache.load (cacheKey)["breakdown"]))
        {
            keep (std::move (*known));
            out.fromCache = true;
            return;
        }

       #if AERION_LOCAL_AI
        // What needs no stems is found out beside the separation, which leaves
        // some of the CPU free while it reads the file and loads its model.
        struct Heard
        {
            Assistant::MixStats stats;
            std::vector<float> levels;
            std::vector<Seconds> plays;
            std::vector<HeardSound> sounds;
            double length = 0.0;
        };
        struct Failure
        {
            void run (const std::function<void()>& work)
            {
                try { work(); }
                catch (...) { exception = std::current_exception(); }
            }
            void rethrow() const   { if (exception != nullptr) std::rethrow_exception (exception); }
            std::exception_ptr exception;
        };

        // The stem's place among the kinds; the parts are judged against the mix.
        static constexpr Listening::Kind kinds[] = { Listening::Kind::mix, Listening::Kind::drums, Listening::Kind::bass,
                                                     Listening::Kind::other, Listening::Kind::vocals };
        std::unique_ptr<OnnxSession> session;
        const auto hear = [&session] (const juce::AudioBuffer<float>& audio, double rate, Listening::Kind kind,
                                      float songDb, Progress& p)
        {
            Heard h;
            h.length = audio.getNumSamples() / rate;
            BufferReader reader (audio, rate);
            h.stats = Assistant::measure (reader);
            h.levels = Listening::levels (audio, rate);
            if (kind == Listening::Kind::mix)
            {
                if (! h.stats.silent)
                    h.sounds = Listening::identify (Listening::listen (*session, audio, rate, { { 0.0, h.length } }, p), kind);
                return h;
            }
            h.plays = Listening::playing (h.levels, songDb);
            h.sounds = Listening::identify (Listening::listen (*session, audio, rate, h.plays, p), kind, h.plays);
            return h;
        };
        const auto read = [] (const juce::File& f, juce::AudioBuffer<float>& audio, double& rate)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
            if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
                return false;
            rate = reader->sampleRate;
            audio.setSize (juce::jlimit (1, 2, (int) reader->numChannels), (int) reader->lengthInSamples);
            return reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        };

        SongBreakdown found;
        Heard mix;
        juce::String mixError;
        StemResult stems;
        {
            Progress beside;   // its steps are not shown
            const Progress::ScopedCancelHook hook (&progress, [&beside] { beside.cancel(); });
            Failure besideFailed, separationFailed;
            {
                Worker worker ([&]
                {
                    besideFailed.run ([&]
                    {
                        juce::AudioBuffer<float> audio;
                        double rate = 0.0;
                        // separateForListening() says what is wrong with a file that is too long.
                        juce::AudioFormatManager formats;
                        formats.registerBasicFormats();
                        std::unique_ptr<juce::AudioFormatReader> info (formats.createReaderFor (file));
                        if (info == nullptr || info->sampleRate <= 0.0 || (double) info->lengthInSamples / info->sampleRate > ClipStems::maxSeconds)
                            return;
                        info.reset();

                        ClipAnalysisResult tempo, key;
                        ClipAnalysis::analyseAudioFile (file, ClipAnalysisKind::tempo, 0.0f, cache, beside, tempo);
                        if (beside.shouldCancel()) return;
                        ClipAnalysis::analyseAudioFile (file, ClipAnalysisKind::key, 0.0f, cache, beside, key);
                        if (beside.shouldCancel()) return;
                        if (tempo.tempo.sure)
                            found.bpm = tempo.tempo.bpm;
                        found.key = key.key;

                        if (! read (file, audio, rate))
                        {
                            mixError = "Aerion cannot read " + file.getFileName() + ".";
                            return;
                        }
                        session = std::make_unique<OnnxSession> (models.instruments);
                        mix = hear (audio, rate, Listening::Kind::mix, 0.0f, beside);
                        if (mix.stats.silent)
                            mixError = file.getFileName() + " is silent, so there is nothing to break down.";
                    });
                });
                separationFailed.run ([&] { ClipStems::separateForListening (file, models.stems, models.stemsVersion, cache, progress, stems); });
                if (separationFailed.exception != nullptr || stems.error.isNotEmpty())
                    beside.cancel();
            }   // waits for the worker
            if (progress.shouldCancel())
                return;
            separationFailed.rethrow();
            if (stems.error.isNotEmpty())
            {
                // That message is about Separate Stems.
                out.error = stems.error.replace ("Separate Stems", "Break Down Song");
                return;
            }
            besideFailed.rethrow();
            if (mixError.isNotEmpty())
            {
                out.error = mixError;
                return;
            }
        }
        found.length = mix.length;
        found.mix = mix.stats;
        found.styles = mix.sounds;
        const auto songDb = Listening::loudLevel (mix.levels);

        // The four parts at once.
        progress.set (0.99, "Listening to the parts");
        const auto count = (size_t) stems.names.size();
        std::vector<Heard> heard (count);
        std::vector<Failure> failed (count);
        std::vector<juce::String> unreadable (count);
        {
            std::vector<std::unique_ptr<Worker>> workers;
            for (size_t i = 0; i < count; ++i)
                workers.push_back (std::make_unique<Worker> ([&, i]
                {
                    failed[i].run ([&]
                    {
                        juce::AudioBuffer<float> audio;
                        double rate = StemSeparator::sampleRate;
                        if (i < stems.audio.size())
                            audio = std::move (stems.audio[i]);
                        else if (! read (stems.files[(int) i], audio, rate))
                        {
                            unreadable[i] = "Aerion cannot read " + stems.files[(int) i].getFileName() + ".";
                            return;
                        }
                        heard[i] = hear (audio, rate, kinds[i + 1], songDb, progress);
                    });
                }));
        }   // waits for them all
        if (progress.shouldCancel())
            return;

        std::vector<std::vector<float>> partLevels;
        std::vector<std::vector<Seconds>> plays;
        for (size_t i = 0; i < count; ++i)
        {
            failed[i].rethrow();
            if (unreadable[i].isNotEmpty())
            {
                out.error = unreadable[i];
                return;
            }
            partLevels.push_back (std::move (heard[i].levels));
            plays.push_back (heard[i].plays);
            found.parts.push_back ({ stems.names[(int) i], std::move (heard[i].plays), std::move (heard[i].sounds), heard[i].stats });
        }
        found.sections = Listening::sections (stems.names, partLevels, plays, mix.levels);
        cache.store (cacheKey, "breakdown", found.toVar());
        keep (std::move (found));
       #else
        out.error = "This build of Aerion has no Refract.";
       #endif
    }

    juce::String SongListener::start (tracktion::WaveAudioClip& clip, const Models& models, std::function<void (const SongBreakdown&)> done)
    {
        const auto file = clip.getOriginalFile();
        if (! file.existsAsFile())
            return "This clip's audio file is missing, so there is nothing to break down.";

        auto result = std::make_shared<SongBreakdown>();
        result->clipID   = clip.itemID;
        result->clipName = clip.getName();
        result->timing   = ClipTiming::of (clip);

        auto& cacheRef = cache;
        service.submit (Job::create ("Break Down Song",
            [result, file, models, &cacheRef] (Progress& progress)
            {
                breakDown (file, models, cacheRef, progress, *result);
                return juce::Result::ok();
            },
            [result, done = std::move (done)] (Job::State state, const juce::String& error)
            {
                if (state == Job::State::cancelled)
                    result->error = "cancelled";
                else if (state == Job::State::failed)
                    result->error = error.isNotEmpty() ? error : juce::String ("The song could not be broken down.");
                done (*result);
            }));
        return {};
    }

    //==============================================================================
    juce::var SongBreakdown::toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("version", cacheVersion);
        o->setProperty ("length", length);
        o->setProperty ("bpm", bpm);
        o->setProperty ("key", ClipAnalysis::toVar (key));
        o->setProperty ("styles", AI::toVar (styles));
        o->setProperty ("mix", AI::toVar (mix));
        juce::Array<juce::var> partList, sectionList;
        for (const auto& p : parts)
        {
            auto* v = new juce::DynamicObject();
            v->setProperty ("name", p.name);
            v->setProperty ("plays", AI::toVar (p.plays));
            v->setProperty ("sounds", AI::toVar (p.sounds));
            v->setProperty ("stats", AI::toVar (p.stats));
            partList.add (v);
        }
        for (const auto& s : sections)
            sectionList.add (juce::Array<juce::var> { s.time.getStart(), s.time.getEnd(), s.loudnessDb, s.parts.joinIntoString ("|") });
        o->setProperty ("parts", partList);
        o->setProperty ("sections", sectionList);
        return o;
    }

    std::optional<SongBreakdown> SongBreakdown::fromVar (const juce::var& v)
    {
        if ((int) v["version"] != cacheVersion || v["parts"].size() != 4)
            return std::nullopt;
        SongBreakdown b;
        b.length = v["length"];
        b.bpm = v["bpm"];
        b.key = ClipAnalysis::keyFrom (v["key"]).value_or (Analysis::KeyResult {});
        b.styles = soundsFrom (v["styles"]);
        b.mix = statsFrom (v["mix"]);
        for (const auto& p : *v["parts"].getArray())
            b.parts.push_back ({ p["name"].toString(), spansFrom (p["plays"]), soundsFrom (p["sounds"]), statsFrom (p["stats"]) });
        if (auto* list = v["sections"].getArray())
            for (const auto& s : *list)
                b.sections.push_back ({ { (double) s[0], (double) s[1] }, juce::StringArray::fromTokens (s[3].toString(), "|", ""), (double) s[2] });
        return b;
    }

    juce::String SongBreakdown::toText() const
    {
        juce::String t;
        juce::StringArray facts { clock (length) };
        if (bpm > 0.0)      facts.add (juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1) + " BPM");
        if (key.isValid())  facts.add (Analysis::keyName (key.root, key.minor)
                                        + (key.isRelativeAmbiguous() ? " or " + Analysis::keyName (key.altRoot, key.altMinor) : juce::String()));
        t << facts.joinIntoString (", ") << "\n";
        if (! styles.empty())
        {
            juce::StringArray names;
            for (const auto& s : styles) names.add (s.name);
            t << "Sounds like: " << names.joinIntoString (", ") << "\n";
        }
        t << "The mix: " << juce::String (mix.lufs, 1) << " LUFS, true peak " << juce::String (mix.truePeakDb, 1) << " dB, "
          << width (mix) << "; " << dynamics (mix) << ".\n\nHOW IT IS BUILT\n";

        for (const auto& s : sections)
            t << clock (s.time.getStart()) << "-" << clock (s.time.getEnd()) << "  "
              << (s.parts.isEmpty() ? juce::String ("nothing clear") : s.parts.joinIntoString (", ").replace ("Other", "Other instruments"))
              << "  (" << (s.loudnessDb >= 0.0 ? "+" : "") << juce::String (s.loudnessDb, 1) << " dB)\n";

        for (const auto& p : parts)
        {
            t << "\n" << (p.name == "Other" ? juce::String ("OTHER INSTRUMENTS") : p.name.toUpperCase()) << "\n";
            if (p.plays.empty())
            {
                t << "Not heard in this song.\n";
                continue;
            }
            t << "Plays " << clocks (p.plays, length) << ".\n";
            for (const auto& s : p.sounds)
                t << "- " << s.name << ", " << s.certainty() << (s.when.empty() ? juce::String() : ": " + clocks (s.when, length)) << "\n";
            if (p.sounds.empty())
                t << "- No instrument recognised with any certainty.\n";
            const double level = p.stats.lufs - mix.lufs;
            t << "Level " << juce::String (std::abs (level), 1) << (level < 0.0 ? " dB below" : " dB above") << " the mix, " << width (p.stats) << "; "
              << dynamics (p.stats) << "; strongest in the " << weight (p.stats) << ".\n";
        }
        return t;
    }

    juce::var SongBreakdown::forAssistant() const
    {
        auto tenth = [] (double v) { return std::round (v * 10.0) / 10.0; };
        // Times in the song, cut to what the clip plays.
        auto when = [&] (const std::vector<Seconds>& spans)
        {
            juce::Array<juce::var> out;
            for (const auto& s : spans)
            {
                double a = timing.toClipTime (s.getStart()), b = timing.toClipTime (s.getEnd());
                if (a > b) std::swap (a, b);
                a = juce::jmax (0.0, a);
                b = juce::jmin (timing.clipLength, b);
                if (b > a)
                    out.add (juce::Array<juce::var> { tenth (timing.clipStart + a), tenth (timing.clipStart + b) });
            }
            return juce::var (out);
        };
        auto sounds = [&] (const std::vector<HeardSound>& list)
        {
            juce::Array<juce::var> out;
            for (const auto& s : list)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("name", s.name);
                o->setProperty ("certainty", s.certainty());
                o->setProperty ("seconds", when (s.when));
                out.add (o);
            }
            return juce::var (out);
        };
        auto measured = [&] (const Assistant::MixStats& s)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("lufs", tenth (s.lufs));
            o->setProperty ("true_peak_db", tenth (s.truePeakDb));
            o->setProperty ("crest_db", tenth (s.crestDb));
            o->setProperty ("side_to_mid_db", tenth (s.widthDb));
            auto* bands = new juce::DynamicObject();
            for (int i = 0; i < Assistant::MixStats::kBands; ++i)
                bands->setProperty (juce::String ((int) Assistant::MixStats::kEdges[i]) + "-" + juce::String ((int) Assistant::MixStats::kEdges[i + 1]) + "Hz", tenth (s.bandDb[i]));
            o->setProperty ("bands_db", bands);
            return juce::var (o);
        };

        auto* o = new juce::DynamicObject();
        o->setProperty ("clip", clipName);
        if (bpm > 0.0)     o->setProperty ("file_bpm", tenth (bpm));
        if (key.isValid()) o->setProperty ("file_key", Analysis::keyName (key.root, key.minor));
        juce::Array<juce::var> styleNames, partList, sectionList;
        for (const auto& s : styles) styleNames.add (s.name + " (" + s.certainty() + ")");
        o->setProperty ("style", styleNames);
        o->setProperty ("mix", measured (mix));
        for (const auto& p : parts)
        {
            auto* v = new juce::DynamicObject();
            v->setProperty ("part", p.name);
            v->setProperty ("plays_seconds", when (p.plays));
            if (! p.plays.empty())
            {
                v->setProperty ("instruments", sounds (p.sounds));
                v->setProperty ("measured", measured (p.stats));
            }
            partList.add (v);
        }
        for (const auto& s : sections)
        {
            auto times = when ({ s.time });
            if (times.size() == 0)
                continue;
            auto* v = new juce::DynamicObject();
            v->setProperty ("seconds", times[0]);
            v->setProperty ("parts", s.parts.joinIntoString (", "));
            v->setProperty ("loudness_against_song_db", tenth (s.loudnessDb));
            sectionList.add (v);
        }
        o->setProperty ("parts", partList);
        o->setProperty ("sections", sectionList);
        o->setProperty ("note", "Found by separating the recording into four parts, a model that names sounds, and measurement. "
                                "Instrument names are guesses with the certainty given; times are to about 5 seconds. Plugins and settings cannot be known from it.");
        return o;
    }
}
