// The Pitch + Timing Editor's sound: finding notes, moving them, and leaving
// everything else exactly as recorded.

#include <JuceHeader.h>
#include "../AI/ClipPitch.h"
#include "../AudioEngine.h"
#include "../ProjectData.h"
#include "MessagePump.h"

class PitchTrackerTests final : public juce::UnitTest
{
public:
    PitchTrackerTests() : juce::UnitTest ("Pitch notes and rendering", "Aerion") {}

    static constexpr double rate = 44100.0;
    struct Tone { double start, end, midi, vibrato = 0.0; };

    /** Six harmonics per tone, the phase running on through touching tones. */
    static juce::AudioBuffer<float> make (const std::vector<Tone>& tones, double seconds, double sampleRate = rate)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sampleRate));
        b.clear();
        double phase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sampleRate;
            for (auto& n : tones)
                if (t >= n.start && t < n.end)
                {
                    const double m = n.midi + n.vibrato * std::sin (juce::MathConstants<double>::twoPi * 5.5 * (t - n.start));
                    phase += 440.0 * std::pow (2.0, (m - 69.0) / 12.0) / sampleRate;
                    const double fade = juce::jlimit (0.0, 1.0, juce::jmin (t - n.start + 0.004, n.end - t) / 0.004);
                    double v = 0.0;
                    for (int h = 1; h <= 6; ++h) v += std::sin (juce::MathConstants<double>::twoPi * phase * h) / h;
                    b.setSample (0, i, (float) (0.2 * v * fade));
                    b.setSample (1, i, (float) (0.1 * v * fade));
                }
        }
        return b;
    }

    /** The middle pitch between two times. */
    static float pitchIn (const juce::AudioBuffer<float>& b, double from, double to)
    {
        const auto c = Aerion::AI::PitchTracker::track (b, rate);
        std::vector<float> v;
        for (size_t i = 0; i < c.midi.size(); ++i)
            if ((double) i * c.step >= from && (double) i * c.step <= to && c.midi[i] > 0.0f) v.push_back (c.midi[i]);
        if (v.empty()) return 0.0f;
        std::sort (v.begin(), v.end());
        return v[v.size() / 2];
    }

    static int firstDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double from, double to)
    {
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = (int) (from * rate); i < juce::jmin (a.getNumSamples(), (int) (to * rate)); ++i)
                if (a.getSample (ch, i) != b.getSample (ch, i)) return i;
        return -1;
    }

    void runTest() override
    {
        using namespace Aerion::AI;
        const auto line = make ({ { 0.2, 0.8, 57.0 }, { 0.8, 1.4, 59.3, 0.4 }, { 1.7, 2.3, 64.0 } }, 2.6);
        const auto curve = PitchTracker::track (line, rate);
        const auto notes = PitchTracker::findNotes (curve);

        beginTest ("notes: pitch, vibrato kept in one note, touching notes cut");
        {
            expectEquals ((int) notes.size(), 3);
            if (notes.size() != 3) return;
            const double starts[] = { 0.2, 0.8, 1.7 }, ends[] = { 0.8, 1.4, 2.3 }, pitches[] = { 57.0, 59.3, 64.0 };
            for (size_t i = 0; i < 3; ++i)
            {
                expectWithinAbsoluteError (notes[i].start, starts[i], 0.03);
                expectWithinAbsoluteError (notes[i].end, ends[i], 0.03);
                expectWithinAbsoluteError ((double) notes[i].centre, pitches[i], 0.06);
            }
            expect (! curve.looksPolyphonic());
            expectEquals (notes[0].end, notes[1].start, "they touch");
        }

        beginTest ("notes: other sample rates, low notes, chords and noise");
        {
            for (double r : { 22050.0, 48000.0, 96000.0 })
            {
                const auto n = PitchTracker::findNotes (PitchTracker::track (make ({ { 0.1, 0.7, 69.0 } }, 0.8, r), r));
                expect (n.size() == 1 && std::abs (n[0].centre - 69.0f) < 0.03f, juce::String (r));
            }
            const auto bass = PitchTracker::findNotes (PitchTracker::track (make ({ { 0.1, 0.9, 28.0 } }, 1.0), rate));
            expect (bass.size() == 1 && std::abs (bass[0].centre - 28.0f) < 0.05f, "a bass's low E");

            auto chord = make ({ { 0.0, 1.0, 60.0 } }, 1.0);
            for (double m : { 64.3, 67.1, 71.4 })
                chord.addFrom (0, 0, make ({ { 0.0, 1.0, m } }, 1.0), 0, 0, chord.getNumSamples());
            expect (PitchTracker::track (chord, rate).looksPolyphonic(), "a chord");
            juce::AudioBuffer<float> noise (1, (int) rate);
            juce::Random random (3);
            for (int i = 0; i < noise.getNumSamples(); ++i) noise.setSample (0, i, random.nextFloat() - 0.5f);
            expect (PitchTracker::track (noise, rate).looksPolyphonic(), "noise");
            juce::AudioBuffer<float> silence (1, (int) rate);
            silence.clear();
            const auto quiet = PitchTracker::track (silence, rate);
            expect (! quiet.looksPolyphonic() && PitchTracker::findNotes (quiet).empty(), "silence");
        }

        beginTest ("the curve survives saving; a damaged file is refused");
        {
            juce::TemporaryFile temp (".pitch");
            expect (curve.save (temp.getFile()));
            const auto back = PitchCurve::load (temp.getFile());
            expect (back.midi == curve.midi && back.step == curve.step && back.length == curve.length);
            temp.getFile().appendText ("x");
            expect (! PitchCurve::load (temp.getFile()).isValid());
        }

        beginTest ("no edits: the same samples");
        expectEquals (firstDifference (line, PitchTracker::render (line, rate, curve, notes), 0.0, 9.0), -1);

        beginTest ("pitch: moved notes land where asked, others stay bit-identical");
        for (float shift : { 0.4f, -3.0f, 7.0f })
        {
            auto n = notes;
            n[2].shift = shift;
            const auto out = PitchTracker::render (line, rate, curve, n);
            expectEquals (out.getNumSamples(), line.getNumSamples());
            expectWithinAbsoluteError (pitchIn (out, 1.8, 2.2), 64.0f + shift, 0.03f);
            expectEquals (firstDifference (line, out, 0.0, 1.6), -1);
            expectEquals (firstDifference (line, out, 2.4, 2.6), -1);
            expectWithinAbsoluteError (out.getRMSLevel (0, (int) (1.8 * rate), (int) (0.4 * rate))
                                         / line.getRMSLevel (0, (int) (1.8 * rate), (int) (0.4 * rate)), 1.0f, 0.2f);
            float sides = 0.0f;
            for (int i = 0; i < out.getNumSamples(); ++i) sides = juce::jmax (sides, std::abs (out.getSample (0, i) - 2.0f * out.getSample (1, i)));
            expect (sides < 0.001f, "both channels move together");
        }

        beginTest ("vibrato and gain");
        {
            auto n = notes;
            n[1].vibrato = 0.0f;
            n[1].transition = 0.01f;
            const auto flat = PitchTracker::track (PitchTracker::render (line, rate, curve, n), rate);
            float low = 200.0f, high = 0.0f;
            for (int i = (int) (0.95 / flat.step); i * flat.step < 1.25; ++i)
                { low = juce::jmin (low, flat.midi[(size_t) i]); high = juce::jmax (high, flat.midi[(size_t) i]); }
            expect (high - low < 0.15f, "vibrato left: " + juce::String (high - low, 3));

            n = notes;
            n[2].gainDb = 6.0f;
            const auto loud = PitchTracker::render (line, rate, curve, n);
            const int at = (int) (2.0 * rate);
            expectWithinAbsoluteError (loud.getSample (0, at), line.getSample (0, at) * juce::Decibels::decibelsToGain (6.0f), 1.0e-5f);
            expectEquals (firstDifference (line, loud, 0.0, 1.65), -1);
        }

        beginTest ("time: moved and stretched notes, pitch unchanged");
        {
            auto n = notes;
            expectWithinAbsoluteError (PitchTracker::moveInTime (n, { 2 }, 0.1, curve.length), 0.1, 1.0e-9);
            auto out = PitchTracker::render (line, rate, curve, n);
            const auto moved = PitchTracker::findNotes (PitchTracker::track (out, rate));
            expectEquals ((int) moved.size(), 3);
            expectWithinAbsoluteError (moved.back().start, 1.8, 0.03);
            expectWithinAbsoluteError (moved.back().end, 2.4, 0.03);
            expectWithinAbsoluteError (moved.back().centre, 64.0f, 0.03f);

            n = notes;
            PitchTracker::moveEdge (n, 1, true, 1.0, curve.length);
            expectWithinAbsoluteError (n[0].newEnd, 1.0, 1.0e-9, "the touching note follows");
            const auto longer = PitchTracker::findNotes (PitchTracker::track (PitchTracker::render (line, rate, curve, n), rate));
            expectEquals ((int) longer.size(), 3);
            expectWithinAbsoluteError (longer[0].end, 1.0, 0.03);
            expectWithinAbsoluteError (longer[0].centre, 57.0f, 0.03f);

            // Too far: stops at the neighbour and at the end of the file.
            n = notes;
            PitchTracker::moveInTime (n, { 2 }, -5.0, curve.length);
            expectEquals (n[2].newStart, n[1].newEnd);
            PitchTracker::moveInTime (n, { 0, 1, 2 }, 5.0, curve.length);
            expectWithinAbsoluteError (n[2].newEnd, curve.length, 1.0e-9);
            for (size_t i = 0; i < 3; ++i)
            {
                expect (n[i].newEnd - n[i].newStart >= PitchTracker::minNote - 1.0e-9);
                if (i > 0) expect (n[i].newStart >= n[i - 1].newEnd - 1.0e-9);
            }
            const double t = 1.234;
            expectWithinAbsoluteError (PitchTracker::toSourceTime (n, PitchTracker::toNewTime (n, t, curve.length), curve.length), t, 1.0e-6);
        }

        beginTest ("split, join and Correct Pitch");
        {
            auto n = notes;
            expect (! PitchTracker::split (n, 0, n[0].newStart + 0.01, curve), "too short");
            expect (PitchTracker::split (n, 0, 0.5, curve));
            expectEquals ((int) n.size(), 4);
            expectEquals (firstDifference (line, PitchTracker::render (line, rate, curve, n), 0.0, 9.0), -1);
            expect (PitchTracker::join (n, 0, 1, curve));
            expectWithinAbsoluteError (n[0].centre, notes[0].centre, 0.01f);
            expectEquals (n[0].end, notes[0].end);

            const auto nearest = [] (double p, double) { return std::round (p); };
            PitchTracker::correct (n, { 0, 1, 2 }, 1.0f, 1.0f, nearest);
            expectWithinAbsoluteError (n[1].pitch(), 59.0f, 1.0e-4f);
            PitchTracker::correct (n, { 1 }, 0.5f, 0.0f, nearest);
            expectWithinAbsoluteError (n[1].shift, 0.5f * (59.0f - n[1].centre), 1.0e-4f, "counted from the recording, not twice");
            expect (n[1].drift == 0.0f);
            PitchTracker::correct (n, { 1 }, 1.0f, 1.0f, nearest);
            expectWithinAbsoluteError (pitchIn (PitchTracker::render (line, rate, curve, n), 0.9, 1.3), 59.0f, 0.06f);
        }

        beginTest ("speed");
        {
            std::vector<Tone> tones;
            for (int i = 0; i < 40; ++i) tones.push_back ({ i * 0.5, i * 0.5 + 0.45, 55.0 + i % 7 });
            const auto longLine = make (tones, 20.0);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const auto c = PitchTracker::track (longLine, rate);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            auto n = PitchTracker::findNotes (c);
            for (auto& x : n) x.shift = 0.5f;
            PitchTracker::render (longLine, rate, c, n);
            const auto t2 = juce::Time::getMillisecondCounterHiRes();
            logMessage ("20 s of sound: pitch " + juce::String (t1 - t0, 0) + " ms, render " + juce::String (t2 - t1, 0) + " ms");
            expectEquals ((int) n.size(), 40);
        }
    }
};

static PitchTrackerTests pitchTrackerTests;

class ClipPitchTests final : public juce::UnitTest
{
public:
    ClipPitchTests() : juce::UnitTest ("Pitch edits on clips", "Aerion") {}

    void runTest() override
    {
        using namespace Aerion::AI;
        namespace te = tracktion;
        const auto folder = juce::File::createTempFile ("pitch-clips");
        folder.createDirectory();
        const auto recording = folder.getChildFile ("line.wav");
        {
            const auto audio = PitchTrackerTests::make ({ { 0.2, 0.8, 57.0 }, { 0.8, 1.4, 59.3 }, { 1.7, 2.3, 64.0 } }, 2.6);
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (recording.createOutputStream().release(), 44100.0, 2, 24, {}, 0));
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
        const auto untouched = juce::SHA256 (recording);

        AudioEngineManager engine;
        ProjectData data;
        AnalysisCache cache (folder.getChildFile ("cache"));
        InferenceService service;
        ClipPitch pitch (service, cache);
        pitch.getEdit = [&] { return &engine.getEdit(); };
        int told = 0;
        pitch.onSourceChanged = [&] (te::WaveAudioClip&) { ++told; };
        juce::String problem;
        pitch.onProblem = [&] (const juce::String& p) { problem = p; };
        auto settle = [&]
        {
            pitch.update();
            const auto until = juce::Time::getMillisecondCounter() + 20000;
            while (pitch.isUpdating() && juce::Time::getMillisecondCounter() < until)
                pumpMessages (10);
            expect (! pitch.isUpdating(), "renders finish");
        };
        auto theClip = [&] () -> te::WaveAudioClip*
        {
            for (auto* t : te::getAudioTracks (engine.getEdit()))
                for (auto* c : t->getClips())
                    if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) return w;
            return nullptr;
        };
        auto plays = [] (te::WaveAudioClip& c) { return c.getSourceFileReference().getFile(); };

        engine.importAudioFileAtPosition (recording, 0.0);
        auto* clip = theClip();
        if (clip == nullptr) { expect (false, "no clip"); return; }
        auto& um = engine.getUndoManager();
        PitchNotes notes;

        beginTest ("analysis: found once, then remembered");
        {
            ClipPitch::Curve curve;
            juce::String error = pitch.analyse (*clip, [&] (ClipPitch::Curve c, const juce::String& e) { curve = c; error = e; });
            for (int i = 0; i < 2000 && curve == nullptr && error.isEmpty(); ++i)
                pumpMessages (10);
            expect (curve != nullptr && error.isEmpty(), error);
            if (curve == nullptr) return;
            notes = PitchTracker::findNotes (*curve);
            expectEquals ((int) notes.size(), 3);
            expect (pitch.known (*clip) == curve);
        }

        juce::File first;
        beginTest ("an edit makes a new file; the recording and undo stay whole");
        {
            um.beginNewTransaction ("Pitch");
            ClipPitch::setNotes (*clip, notes, &um);
            settle();
            expect (plays (*clip) == recording, "no edit yet: the recording itself");

            um.beginNewTransaction ("Pitch");
            notes[2].shift = 2.0f;
            ClipPitch::setNotes (*clip, notes, &um);
            settle();
            first = plays (*clip);
            expect (first != recording && first.existsAsFile() && told == 1, problem);
            expect (ClipPitch::recordingOf (*clip) == recording);
            expect (juce::SHA256 (recording) == untouched, "the recording is never written to");
            te::AudioFile a (engine.getEngine(), recording), b (engine.getEngine(), first);
            expect (a.getLengthInSamples() == b.getLengthInSamples() && a.getSampleRate() == b.getSampleRate() && a.getNumChannels() == b.getNumChannels());

            engine.undo();
            settle();
            expect (plays (*clip) == recording, "undo");
            engine.redo();
            settle();
            expect (plays (*clip) == first, "redo finds the file made before");
        }

        beginTest ("off and on; a clip's copy has its own edits");
        {
            ClipPitch::setOn (*clip, false, &um);
            settle();
            expect (plays (*clip) == recording && ClipPitch::hasEdits (*clip));
            ClipPitch::setOn (*clip, true, &um);
            settle();
            expect (plays (*clip) == first);

            auto state = clip->state.createCopy();
            te::EditItemID::remapIDs (state, nullptr, engine.getEdit());
            auto* copy = dynamic_cast<te::WaveAudioClip*> (clip->getClipTrack()->insertClipWithState (state));
            auto other = notes;
            other[0].shift = -1.0f;
            ClipPitch::setNotes (*copy, other, &um);
            settle();
            expect (plays (*copy) != first && plays (*copy) != recording && plays (*clip) == first);
            ClipPitch::forget (state = copy->state);
            expect (! ClipPitch::hasEdits (*copy));
            copy->removeFromParent();
        }

        beginTest ("saving, loading, and a render that went missing");
        {
            const auto project = folder.getChildFile ("song.aerion");
            engine.saveProject (project, &data);
            first.deleteFile();
            engine.loadProject (project, &data);
            clip = theClip();
            if (clip == nullptr) { expect (false, "no clip after loading"); return; }
            settle();
            expect (plays (*clip) == first && first.existsAsFile(), "made again");
            expectWithinAbsoluteError (ClipPitch::notesOf (*clip)[2].shift, 2.0f, 1.0e-6f);
        }

        beginTest ("damaged notes are left out");
        {
            auto tree = clip->state.getChildWithName ("PITCHEDIT");
            tree.getChild (1).setProperty ("newEnd", -5.0, nullptr);
            expectEquals ((int) ClipPitch::notesOf (*clip).size(), 2);
        }

        beginTest ("the recording moves along when files are collected");
        {
            ClipPitch::setNotes (*clip, notes, nullptr);
            settle();
            const auto project = folder.getChildFile ("collected").getChildFile ("song.aerion");
            project.getParentDirectory().createDirectory();
            expect (engine.collectAndSave (project, &data).isEmpty());
            const auto media = project.getSiblingFile ("song Files");
            expect (ClipPitch::recordingOf (*clip).isAChildOf (media) && plays (*clip).isAChildOf (media));
            const auto name = plays (*clip);
            settle();
            expect (plays (*clip) == name, "same time stamp, so nothing is made again");
        }

        engine.createNewProject();
        folder.deleteRecursively();
    }
};

static ClipPitchTests clipPitchTests;
