// Tempo and key detection and the analysis cache (Milestone 7, steps 3–4),
// on synthesized audio with a known answer.

#include <JuceHeader.h>
#include "../AI/AudioAnalysis.h"
#include "../AI/AnalysisCache.h"
#include "../AI/ClipAnalysis.h"
#include "../AudioEngine.h"

namespace
{
    using namespace Aerion::AI;

    constexpr double rate = 44100.0;

    // A tone with a few harmonics, like a real instrument.
    void addNote (juce::AudioBuffer<float>& b, int midi, double start, double length, float gain = 0.2f)
    {
        const double hz = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
        const int s0 = (int) (start * rate), n = (int) (length * rate);
        for (int i = 0; i < n && s0 + i < b.getNumSamples(); ++i)
        {
            const double t = i / rate;
            const double env = juce::jmin (1.0, t / 0.01) * juce::jmin (1.0, (length - t) / 0.05);
            double v = 0.0;
            for (int h = 1; h <= 4; ++h)
                v += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / h;
            for (int c = 0; c < b.getNumChannels(); ++c)
                b.addSample (c, s0 + i, (float) (gain * env * v));
        }
    }

    // One chord per entry, each `seconds` long, with the root an octave down.
    juce::AudioBuffer<float> progression (const std::vector<std::vector<int>>& chords, double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (chords.size() * seconds * rate));
        b.clear();
        for (size_t i = 0; i < chords.size(); ++i)
        {
            for (int note : chords[i])
                addNote (b, note, i * seconds, seconds, 0.12f);
            addNote (b, chords[i].front() - 12, i * seconds, seconds, 0.2f);
        }
        return b;
    }

    Analysis::KeyResult keyOf (const juce::AudioBuffer<float>& b)
    {
        return Analysis::keyFromChroma (Analysis::total (Analysis::chromaFrames (b.getReadPointer (0), b.getNumSamples(), rate)));
    }
}

class AudioAnalysisTests final : public juce::UnitTest
{
public:
    AudioAnalysisTests() : juce::UnitTest ("Audio analysis", "Aerion") {}

    void runTest() override
    {
        beginTest ("a C major cadence (C F G C) is C major");
        {
            const auto k = keyOf (progression ({ { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 60, 64, 67 } }, 2.0));
            expectEquals (Analysis::keyName (k.root, k.minor), juce::String ("C major"));
        }

        beginTest ("A minor (Am Dm E Am, harmonic minor) is A minor");
        {
            const auto k = keyOf (progression ({ { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 } }, 2.0));
            expectEquals (Analysis::keyName (k.root, k.minor), juce::String ("A minor"));
        }

        beginTest ("an A minor scale with the tonic held is A minor");
        {
            juce::AudioBuffer<float> b (2, (int) (12.0 * rate));
            b.clear();
            addNote (b, 45, 0.0, 12.0, 0.15f);                      // A2 drone
            const int scale[] = { 57, 59, 60, 62, 64, 65, 67, 69, 67, 65, 64, 62, 60, 59, 57, 57 };
            for (int i = 0; i < 16; ++i)
                addNote (b, scale[i], i * 0.75, 0.7);
            const auto k = keyOf (b);
            expectEquals (Analysis::keyName (k.root, k.minor), juce::String ("A minor"));
        }

        beginTest ("the key moves with transposed audio (D major cadence)");
        {
            const auto k = keyOf (progression ({ { 62, 66, 69 }, { 67, 71, 74 }, { 69, 73, 76 }, { 62, 66, 69 } }, 2.0));
            expectEquals (Analysis::keyName (k.root, k.minor), juce::String ("D major"));
        }

        beginTest ("MIDI notes: a G major melody with its tonic emphasised is G major");
        {
            std::vector<Analysis::Note> notes;
            for (int p : { 55, 59, 62, 67, 66, 64, 62, 60, 59, 57, 55, 62, 55 })
                notes.push_back ({ p, 1.0, 0.8f });
            notes.push_back ({ 43, 8.0, 0.8f });                    // G bass
            const auto k = Analysis::keyFromChroma (Analysis::chromaFromNotes (notes));
            expectEquals (Analysis::keyName (k.root, k.minor), juce::String ("G major"));
        }

        beginTest ("silence has no key");
        {
            juce::AudioBuffer<float> b (1, (int) rate);
            b.clear();
            expect (! keyOf (b).isValid());
            expect (! Analysis::keyFromChroma (Analysis::chromaFromNotes ({})).isValid());
        }

        beginTest ("relative keys are flagged as ambiguous only when they score alike");
        {
            Analysis::KeyResult k;
            k.root = 9;  k.minor = true;  k.score = 0.80f;
            k.altRoot = 0; k.altMinor = false; k.altScore = 0.75f;
            expect (k.isRelativeAmbiguous());
            k.altScore = 0.5f;
            expect (! k.isRelativeAmbiguous());
            k.altScore = 0.78f; k.altRoot = 4;                       // E major: not the relative key
            expect (! k.isRelativeAmbiguous());
        }

        for (double bpm : { 120.0, 95.0 })
        {
            beginTest ("a click at " + juce::String (bpm) + " BPM is detected within 0.05 BPM");
            juce::AudioBuffer<float> b (2, (int) (30.0 * rate));
            b.clear();
            juce::Random random (7);
            const double beat = 60.0 / bpm;
            for (int k = 0; k * beat < 30.0; ++k)
            {
                const int s0 = (int) (k * beat * rate);
                for (int i = 0; i < (int) (0.03 * rate) && s0 + i < b.getNumSamples(); ++i)
                {
                    const float env = std::exp (-(float) i / (float) (0.005 * rate));
                    const float v = env * ((k % 4 == 0 ? 0.9f : 0.6f) * (random.nextFloat() * 2.0f - 1.0f)
                                           + 0.5f * std::sin (juce::MathConstants<float>::twoPi * 1000.0f * (float) i / (float) rate));
                    b.setSample (0, s0 + i, v);
                    b.setSample (1, s0 + i, v);
                }
            }
            const auto t = Analysis::detectTempo (b, rate);
            expectWithinAbsoluteError (t.bpm, bpm, 0.05);
            expect (t.sure);
        }

        // Drum patterns as real music has them, with a quiet bass line under.
        struct Pattern { const char* name; double bpm; const char* kicks; const char* snares; bool swing; double alt; };
        // Steps are 16ths over one bar: 'x' plays.
        const Pattern patterns[] = {
            { "four-on-the-floor house", 128.0,  "x...x...x...x...", "....x.......x...", false, 0.0 },
            { "hip-hop with swung hats",  90.0,  "x.....x...x.....", "....x.......x...", true,  0.0 },
            { "drum and bass",           174.0,  "x.........x.....", "....x.......x...", false, 87.0 },
            { "an odd tempo, to the hundredth", 123.4, "x.......x.x.....", "....x.......x...", false, 0.0 },
        };
        for (const auto& p : patterns)
        {
            beginTest (juce::String ("tempo of ") + p.name + " (" + juce::String (p.bpm, 1) + " BPM)");
            const double seconds = 60.0;
            juce::AudioBuffer<float> b (2, (int) (seconds * rate));
            b.clear();
            juce::Random random (11);
            const double step = 60.0 / p.bpm / 4.0;
            auto add = [&] (double t, double len, auto&& voice)
            {
                const int s0 = (int) (t * rate);
                for (int i = 0; i < (int) (len * rate) && s0 + i < b.getNumSamples(); ++i)
                {
                    const float v = voice ((double) i / rate);
                    b.addSample (0, s0 + i, v);
                    b.addSample (1, s0 + i, v);
                }
            };
            for (int n = 0; n * step < seconds; ++n)
            {
                double t = n * step;
                const int s = n % 16;
                if (p.swing && (s % 4) == 2)
                    t += step * 0.33;
                if (p.kicks[s] == 'x')
                    add (t, 0.25, [] (double u) { return (float) (0.8 * std::exp (-u * 18.0)
                                                    * std::sin (juce::MathConstants<double>::twoPi * (50.0 * u + 60.0 * (1.0 - std::exp (-u * 30.0)) / 30.0 * 30.0 * 0.1))); });
                if (p.snares[s] == 'x')
                    add (t, 0.18, [&random] (double u) { return (float) (std::exp (-u * 25.0) * (0.5 * (random.nextFloat() * 2.0 - 1.0)
                                                    + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 190.0 * u))); });
                if ((s % 2) == 0)   // hats on 8ths
                    add (t, 0.05, [&random] (double u) { return (float) (0.15 * std::exp (-u * 90.0) * (random.nextFloat() * 2.0 - 1.0)); });
            }
            for (int i = 0; i < b.getNumSamples(); ++i)   // a held bass note
            {
                const float v = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / rate);
                b.addSample (0, i, v);
                b.addSample (1, i, v);
            }

            const auto t = Analysis::detectTempo (b, rate);
            const bool right = std::abs (t.bpm - p.bpm) <= 0.05 || (p.alt > 0.0 && std::abs (t.bpm - p.alt) <= 0.05);
            expect (right, "detected " + juce::String (t.bpm, 2) + " BPM");
            expect (t.sure);
        }

        beginTest ("tempo detection stops when cancelled");
        {
            juce::AudioBuffer<float> b (1, (int) (10.0 * rate));
            b.clear();
            Progress progress;
            progress.cancel();
            expectEquals (Analysis::detectTempo (b, rate, &progress).bpm, 0.0);
        }

        cacheTests();
        clipTests();
    }

    // Through the same code the clip menu uses, on a real Edit.
    void clipTests()
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getNonexistentChildFile ("AerionClipAnalysisTest", {});
        root.createDirectory();

        // 16 s at 120 BPM: a kick on every beat and Am Dm E Am, one chord per bar.
        auto groove = progression ({ { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 },
                                     { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 } }, 2.0);
        for (int beat = 0; beat < 32; ++beat)
        {
            const int s0 = (int) (beat * 0.5 * rate);
            for (int i = 0; i < (int) (0.15 * rate); ++i)
            {
                const double t = i / rate;
                const float v = (float) (0.8 * std::exp (-t * 25.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-t * 30.0)) * t));
                for (int c = 0; c < 2; ++c)
                    groove.addSample (c, s0 + i, v);
            }
        }
        groove.applyGain (0.5f / juce::jmax (0.01f, groove.getMagnitude (0, groove.getNumSamples())));
        const auto wav = root.getChildFile ("groove.wav");
        {
            juce::WavAudioFormat format;
            auto out = wav.createOutputStream();
            std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (out.get(), rate, 2, 24, {}, 0));
            expect (writer != nullptr);
            out.release();
            writer->writeFromAudioSampleBuffer (groove, 0, groove.getNumSamples());
        }

        AudioEngineManager engine;
        AnalysisCache cache (root.getChildFile ("cache"));
        InferenceService service;
        ClipAnalysis analysis (service, cache);

        auto* track = engine.addAudioTrack();
        auto* wave = engine.insertAudioClipOnTrack (track, wav, 0.0);
        expect (wave != nullptr);
        if (wave == nullptr)
            return;

        beginTest ("Detect Tempo on an audio clip finds 120 BPM and caches it");
        {
            Progress progress;
            ClipAnalysisResult r;
            juce::String key;
            ClipAnalysis::analyseAudioFile (wave->getOriginalFile(), ClipAnalysisKind::tempo, wave->getPitchChange(),
                                            cache, progress, r, &key);
            expect (r.error.isEmpty(), r.error);
            expectWithinAbsoluteError (r.tempo.bpm, 120.0, 1.0);
            expect (! r.fromCache);

            ClipAnalysisResult again;
            ClipAnalysis::analyseAudioFile (wave->getOriginalFile(), ClipAnalysisKind::tempo, 0.0f, cache, progress, again);
            expect (again.fromCache);
            expectEquals (again.tempo.bpm, r.tempo.bpm);
            expect (cache.load (key)["tempo"].isObject());
        }

        beginTest ("Detect Key on an audio clip finds A minor, and the clip's pitch moves it");
        {
            Progress progress;
            ClipAnalysisResult r;
            ClipAnalysis::analyseAudioFile (wave->getOriginalFile(), ClipAnalysisKind::key, 0.0f, cache, progress, r);
            expectEquals (Analysis::keyName (r.key.root, r.key.minor), juce::String ("A minor"));

            ClipAnalysisResult up;   // the same file played 2 semitones up: from the cache, moved
            ClipAnalysis::analyseAudioFile (wave->getOriginalFile(), ClipAnalysisKind::key, 2.0f, cache, progress, up);
            expect (up.fromCache);
            expectEquals (Analysis::keyName (up.key.root, up.key.minor), juce::String ("B minor"));
        }

        beginTest ("Detect Key on a MIDI clip reads its notes at once");
        {
            auto* midiTrack = engine.addMidiTrack();
            auto clip = midiTrack->insertMIDIClip ("Chords", tracktion::TimeRange (tracktion::TimePosition(),
                                                                                    tracktion::TimePosition::fromSeconds (8.0)), nullptr);
            expect (clip != nullptr);
            const int chords[][3] = { { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 60, 64, 67 } };
            for (int i = 0; i < 4; ++i)
                for (int n : chords[i])
                    clip->getSequence().addNote (n, tracktion::BeatPosition::fromBeats (i * 4.0),
                                                 tracktion::BeatDuration::fromBeats (4.0), 100, 0, nullptr);

            juce::String found;
            expect (analysis.start (*clip, ClipAnalysisKind::key,
                                    [&found] (const ClipAnalysisResult& r) { found = Analysis::keyName (r.key.root, r.key.minor); }));
            expectEquals (found, juce::String ("C major"));
            expect (! analysis.start (*clip, ClipAnalysisKind::tempo, [] (const ClipAnalysisResult&) {}),
                    "a MIDI clip has no tempo to detect");
        }

        beginTest ("applying a detected tempo is one undo step");
        {
            const double before = engine.getTempoBpm (0);
            engine.applyDetectedTempo (96.0);
            expectWithinAbsoluteError (engine.getTempoBpm (0), 96.0, 1.0e-6);
            engine.getUndoManager().undo();
            expectWithinAbsoluteError (engine.getTempoBpm (0), before, 1.0e-6);
        }

        beginTest ("a 96 BPM loop matched to a 120 BPM project plays its 4 beats in 2 s, and undo restores it");
        {
            engine.setTempo (120.0);
            juce::AudioBuffer<float> loop (2, (int) (2.5 * rate));   // 4 beats at 96 BPM
            loop.clear();
            addNote (loop, 57, 0.0, 2.5);
            const auto loopFile = root.getChildFile ("loop96.wav");
            {
                juce::WavAudioFormat format;
                auto out = loopFile.createOutputStream();
                std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (out.get(), rate, 2, 16, {}, 0));
                out.release();
                writer->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
            }
            auto* loopTrack = engine.addAudioTrack();
            auto* clip = engine.insertAudioClipOnTrack (loopTrack, loopFile, 4.0);
            expect (clip != nullptr);
            if (clip != nullptr)
            {
                expectWithinAbsoluteError (clip->getPosition().getLength().inSeconds(), 2.5, 0.01);

                engine.matchClipToProjectTempo (*clip, 96.0);
                expect (clip->getAutoTempo());
                expectWithinAbsoluteError (clip->getLoopInfo().getNumBeats(), 4.0, 1.0e-6);
                expectWithinAbsoluteError (clip->getPosition().getLength().inSeconds(), 2.0, 0.01);
                expectWithinAbsoluteError (clip->getPosition().getStart().inSeconds(), 4.0, 1.0e-6);

                engine.getUndoManager().undo();
                expect (! clip->getAutoTempo());
                expectWithinAbsoluteError (clip->getPosition().getLength().inSeconds(), 2.5, 0.01);
            }
        }

        root.deleteRecursively();
    }

    void cacheTests()
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getNonexistentChildFile ("AerionAnalysisCacheTest", {});
        root.createDirectory();
        const auto fallback = root.getChildFile ("fallback");
        const auto project  = root.getChildFile ("project");
        const auto audio    = root.getChildFile ("loop.wav");
        juce::MemoryBlock bytes ((size_t) 3 * 1024 * 1024);
        for (size_t i = 0; i < bytes.getSize(); ++i)
            bytes[i] = (char) (i * 31);
        audio.replaceWithData (bytes.getData(), bytes.getSize());

        beginTest ("the cache key follows the file's contents and time, not its path");
        {
            const auto key = AnalysisCache::keyFor (audio);
            expect (key.isNotEmpty());
            expectEquals (AnalysisCache::keyFor (audio), key);

            const auto moved = root.getChildFile ("moved.wav");
            audio.copyFileTo (moved);
            moved.setLastModificationTime (audio.getLastModificationTime());
            expectEquals (AnalysisCache::keyFor (moved), key);

            audio.setLastModificationTime (audio.getLastModificationTime() + juce::RelativeTime::seconds (5));
            expect (AnalysisCache::keyFor (audio) != key, "touching the file gives a new key");
            expect (AnalysisCache::keyFor (root.getChildFile ("missing.wav")).isEmpty());
        }

        beginTest ("results are stored per field and found again");
        {
            AnalysisCache cache (fallback);
            const auto key = AnalysisCache::keyFor (audio);
            expect (cache.load (key).isVoid());

            juce::DynamicObject::Ptr tempo = new juce::DynamicObject();
            tempo->setProperty ("bpm", 120.0);
            expect (cache.store (key, "tempo", juce::var (tempo.get())));
            expect (cache.store (key, "key", juce::var ("A minor")));
            const auto stored = cache.load (key);
            expectEquals ((double) stored["tempo"]["bpm"], 120.0);
            expectEquals (stored["key"].toString(), juce::String ("A minor"));
            expect (fallback.getChildFile (key).getChildFile ("analysis.json").existsAsFile());

            // Once the project is saved, new results go there and old ones are still found.
            cache.setProjectFolder (project);
            expect (cache.store (key, "chords", juce::var ("Am F C G")));
            const auto both = cache.load (key);
            expectEquals ((double) both["tempo"]["bpm"], 120.0);
            expectEquals (both["chords"].toString(), juce::String ("Am F C G"));
            expect (project.getChildFile ("Analysis").getChildFile (key).getChildFile ("analysis.json").existsAsFile());
            expect (cache.folderFor (key).isAChildOf (project));
        }

        root.deleteRecursively();
    }
};

static AudioAnalysisTests audioAnalysisTests;
