// Convert to MIDI (Milestone 7, step 5): Basic Pitch's note extraction on
// activations with a known answer, the cache file, how notes are placed on a
// clip, the undoable MIDI track, and (when the model is downloaded) a real
// conversion of a synthesized melody.

#include <JuceHeader.h>
#include "../AI/BasicPitch.h"
#include "../AI/ClipToMidi.h"
#include "../AI/ModelRegistry.h"
#include "../AudioEngine.h"

namespace
{
    using namespace Aerion::AI;
    namespace BP = Aerion::AI::BasicPitch;

    BP::Activations blank (int frames)
    {
        BP::Activations a;
        a.numFrames = frames;
        a.note.assign ((size_t) frames * BP::numPitches, 0.0f);
        a.onset.assign ((size_t) frames * BP::numPitches, 0.0f);
        a.contour.assign ((size_t) frames * BP::contourBins, 0.0f);
        return a;
    }

    // A note held from frame `from` to `to` (exclusive), with an onset peak at `from`.
    void hold (BP::Activations& a, int pitch, int from, int to, float level = 0.8f, bool onset = true)
    {
        const int p = pitch - BP::lowestPitch;
        for (int t = from; t < to; ++t)
            a.note[(size_t) (t * BP::numPitches + p)] = level;
        if (onset)
            a.onset[(size_t) (from * BP::numPitches + p)] = 0.9f;
    }

    BP::Settings plain()
    {
        BP::Settings s;
        s.inferOnsets = false;
        s.melodiaTrick = false;
        return s;
    }
}

class ConvertToMidiTests final : public juce::UnitTest
{
public:
    ConvertToMidiTests() : juce::UnitTest ("Convert to MIDI", "Aerion") {}

    void runTest() override
    {
        beginTest ("a held note with an onset becomes one note at its pitch and frames");
        {
            auto a = blank (200);
            hold (a, 60, 20, 80);
            const auto notes = BP::extractNotes (a, plain());
            expectEquals ((int) notes.size(), 1);
            if (notes.size() == 1)
            {
                expectEquals (notes[0].pitch, 60);
                expectEquals (notes[0].startFrame, 20);
                expectEquals (notes[0].endFrame, 80);
                expectWithinAbsoluteError (notes[0].amplitude, 0.8f, 1.0e-5f);
                expectEquals (notes[0].velocity(), 102);
                expectWithinAbsoluteError (notes[0].start, 20 * 256 / 22050.0, 1.0e-9);
            }
        }

        beginTest ("notes shorter than the shortest length, or outside the note range, are dropped");
        {
            auto a = blank (200);
            hold (a, 60, 20, 26);     // 6 frames, about 70 ms
            hold (a, 72, 100, 160);
            auto s = plain();
            expectEquals ((int) BP::extractNotes (a, s).size(), 1);
            s.minNoteMs = 40.0;
            expectEquals ((int) BP::extractNotes (a, s).size(), 2);
            s.highestNote = 70;
            const auto low = BP::extractNotes (a, s);
            expectEquals ((int) low.size(), 1);
            if (! low.empty())
                expectEquals (low[0].pitch, 60);
        }

        beginTest ("a raised onset threshold drops a weak onset; the melodia trick still finds the note");
        {
            auto a = blank (200);
            hold (a, 64, 30, 90);
            auto s = plain();
            s.onsetThreshold = 0.95f;
            expect (BP::extractNotes (a, s).empty());
            s.melodiaTrick = true;
            const auto notes = BP::extractNotes (a, s);
            expectEquals ((int) notes.size(), 1);
            if (! notes.empty())
            {
                expectEquals (notes[0].pitch, 64);
                expectEquals (notes[0].startFrame, 30);
                expectEquals (notes[0].endFrame, 89);   // as Basic Pitch's own melodia pass ends it
            }
        }

        beginTest ("notes come out in time order, and a note's neighbours in pitch are not doubled");
        {
            auto a = blank (300);
            hold (a, 67, 150, 220);
            hold (a, 60, 20, 80);
            hold (a, 61, 20, 80, 0.5f, false);   // bleed one semitone up: cleared by the note below
            auto s = plain();
            s.melodiaTrick = true;
            const auto notes = BP::extractNotes (a, s);
            expectEquals ((int) notes.size(), 2);
            if (notes.size() == 2)
            {
                expectEquals (notes[0].pitch, 60);
                expectEquals (notes[1].pitch, 67);
            }
        }

        beginTest ("pitch bends follow the contour, in thirds of a semitone");
        {
            auto a = blank (120);
            hold (a, 60, 10, 70);
            const int centre = 3 * (60 - BP::lowestPitch);
            for (int t = 10; t < 70; ++t)
                a.contour[(size_t) (t * BP::contourBins + centre + (t < 40 ? 0 : 1))] = 0.9f;
            auto s = plain();
            s.pitchBends = true;
            const auto notes = BP::extractNotes (a, s);
            expectEquals ((int) notes.size(), 1);
            if (notes.size() == 1)
            {
                expectEquals ((int) notes[0].bends.size(), 60);
                expectEquals (notes[0].bends.front(), 0);
                expectEquals (notes[0].bends.back(), 1);
            }
        }

        beginTest ("activations survive the cache file; a damaged file reads as empty");
        {
            auto a = blank (50);
            hold (a, 69, 5, 40);
            a.contour[123] = 0.25f;
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionBasicPitchTest", {});
            const auto file = dir.getChildFile ("basic-pitch.bin");
            expect (a.save (file));
            const auto b = BP::Activations::load (file);
            expectEquals (b.numFrames, 50);
            expect (b.note == a.note && b.onset == a.onset && b.contour == a.contour);

            file.replaceWithText ("ABP1 not really");
            expect (BP::Activations::load (file).isEmpty());
            dir.deleteRecursively();
        }

        beginTest ("frame times follow the windows: 142 kept frames per 36164 samples");
        {
            expectWithinAbsoluteError (BP::Activations::frameTime (141), 141 * 256 / 22050.0, 1.0e-9);
            expectWithinAbsoluteError (BP::Activations::frameTime (142), 36164 / 22050.0, 1.0e-9);
        }

        timingTests();
        engineTests();
        modelTest();
    }

    void timingTests()
    {
        beginTest ("file times map through the clip's offset, speed, reverse and warp");
        {
            ClipTiming t;
            t.clipLength = 10.0;
            t.sourceLength = 20.0;
            expectWithinAbsoluteError (t.toClipTime (3.0), 3.0, 1.0e-9);

            t.offset = 1.0;            // the clip starts 1 s into the file
            expectWithinAbsoluteError (t.toClipTime (3.0), 2.0, 1.0e-9);

            t.speed = 2.0;             // plays the file twice as fast
            expectWithinAbsoluteError (t.toClipTime (6.0), 2.0, 1.0e-9);

            t = {};
            t.sourceLength = 20.0;
            t.reversed = true;
            expectWithinAbsoluteError (t.toClipTime (5.0), 15.0, 1.0e-9);

            t = {};
            t.warp = { { 0.0, 0.0 }, { 4.0, 2.0 }, { 8.0, 8.0 } };   // first 4 s squeezed into 2
            expectWithinAbsoluteError (t.toClipTime (2.0), 1.0, 1.0e-9);
            expectWithinAbsoluteError (t.toClipTime (6.0), 5.0, 1.0e-9);
            expectWithinAbsoluteError (t.toClipTime (10.0), 11.0, 1.0e-9);   // past the last marker
        }

        beginTest ("notes are cut to the clip, transposed by its pitch, and bends end centred");
        {
            auto a = blank (600);
            hold (a, 60, 20, 80);     // 0.23 .. 0.93 s
            hold (a, 62, 300, 400);   // past the clip
            const int centre = 3 * (60 - BP::lowestPitch);
            for (int t = 20; t < 80; ++t)
                a.contour[(size_t) (t * BP::contourBins + centre + 1)] = 0.9f;

            MidiConversion c;
            c.timing.clipLength = 2.0;
            c.timing.sourceLength = 10.0;
            c.timing.pitch = 12.0f;
            c.activations = std::make_shared<const BP::Activations> (a);
            auto s = plain();
            s.pitchBends = true;
            const auto notes = c.notes (s);
            expectEquals ((int) notes.size(), 1);
            if (notes.size() == 1)
            {
                expectEquals (notes[0].pitch, 72);
                expectWithinAbsoluteError (notes[0].start, 20 * 256 / 22050.0, 1.0e-6);
                expect (! notes[0].pitchWheel.empty());
                expectEquals (notes[0].pitchWheel.front().second, 8192 + 1365);
                expectEquals (notes[0].pitchWheel.back().second, 8192);
            }
        }
    }

    void engineTests()
    {
        beginTest ("Create MIDI Track adds the notes on a new track below the source, in one undo step");
        {
            AudioEngineManager engine;
            engine.setTempo (120.0);
            auto* source = engine.addAudioTrack();
            auto* after  = engine.addAudioTrack();
            expect (source != nullptr && after != nullptr);
            if (source == nullptr)
                return;

            std::vector<AudioEngineManager::ConvertedNote> notes (2);
            notes[0].start = 0.0;  notes[0].length = 0.5; notes[0].pitch = 57; notes[0].velocity = 90;
            notes[1].start = 1.0;  notes[1].length = 0.25; notes[1].pitch = 60;
            notes[1].pitchWheel = { { 1.1, 9000 }, { 1.25, 8192 } };

            const auto range = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (4.0),
                                                     tracktion::TimeDuration::fromSeconds (2.0));
            const int tracksBefore = (int) tracktion::getAudioTracks (engine.getEdit()).size();
            auto* midi = engine.createMidiTrackFromNotes (*source, range, "Melody (MIDI)", notes);
            expect (midi != nullptr);
            if (midi == nullptr)
                return;

            const auto tracks = tracktion::getAudioTracks (engine.getEdit());
            expectEquals ((int) tracks.size(), tracksBefore + 1);
            expect (tracks.indexOf (midi) == tracks.indexOf (source) + 1, "right below the source track");
            expectEquals (midi->getName(), juce::String ("Melody (MIDI)"));

            auto* clip = dynamic_cast<tracktion::MidiClip*> (midi->getClips().getFirst());
            expect (clip != nullptr);
            if (clip != nullptr)
            {
                expectWithinAbsoluteError (clip->getPosition().getStart().inSeconds(), 4.0, 1.0e-6);
                expectWithinAbsoluteError (clip->getPosition().getLength().inSeconds(), 2.0, 1.0e-6);
                const auto& seq = clip->getSequence();
                expectEquals (seq.getNotes().size(), 2);
                if (seq.getNotes().size() == 2)
                {
                    expectEquals (seq.getNotes()[0]->getNoteNumber(), 57);
                    expectEquals (seq.getNotes()[0]->getVelocity(), 90);
                    expectWithinAbsoluteError (seq.getNotes()[1]->getStartBeat().inBeats(), 2.0, 1.0e-6);   // 1 s at 120 BPM
                    expectWithinAbsoluteError (seq.getNotes()[1]->getLengthBeats().inBeats(), 0.5, 1.0e-6);
                }
                expectEquals (seq.getControllerEvents().size(), 2);
            }

            engine.getUndoManager().undo();
            expectEquals ((int) tracktion::getAudioTracks (engine.getEdit()).size(), tracksBefore);
        }
    }

    // The model, on a synthesized melody: A C D E D C A G, one note a beat at 120 BPM.
    void modelTest()
    {
        beginTest ("Basic Pitch finds every note of a melody within a semitone and 30 ms (if downloaded)");

        ModelRegistry registry;
        if (! registry.isReady ("basic-pitch") || ! OnnxRuntime::expectedLibrary().existsAsFile())
        {
            logMessage ("Basic Pitch is not downloaded; skipped.");
            return;
        }

       #if AERION_LOCAL_AI
        constexpr double rate = 44100.0;
        const int melody[] = { 57, 60, 62, 64, 62, 60, 57, 55 };
        juce::AudioBuffer<float> audio (2, (int) (5.0 * rate));
        audio.clear();
        for (int i = 0; i < 8; ++i)
        {
            const double hz = 440.0 * std::pow (2.0, (melody[i] - 69) / 12.0);
            const int s0 = (int) (i * 0.5 * rate);
            for (int n = 0; n < (int) (0.45 * rate); ++n)
            {
                const double t = n / rate;
                const double env = juce::jmin (1.0, t / 0.005) * std::exp (-t * 3.0);
                double v = 0.0;
                for (int h = 1; h <= 5; ++h)
                    v += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / (h * h);
                for (int c = 0; c < 2; ++c)
                    audio.setSample (c, s0 + n, (float) (0.4 * env * v));
            }
        }

        const auto mono = BP::toModelRate (audio, audio.getNumSamples(), rate);
        expectEquals ((int) mono.size(), (int) (5.0 * 22050.0));

        Progress progress;
        BP::Activations a;
        try
        {
            a = BP::infer (mono, registry.fileFor ("basic-pitch"), progress);
        }
        catch (const std::exception& e)
        {
            expect (false, juce::String ("Basic Pitch failed: ") + e.what());
            return;
        }
        expect (! a.isEmpty());

        const auto notes = BP::extractNotes (a, {});
        juce::StringArray found;
        for (const auto& n : notes)
            found.add (juce::String (n.pitch) + "@" + juce::String (n.start, 3));
        logMessage ("Basic Pitch notes: " + found.joinIntoString (" "));

        expectEquals ((int) notes.size(), 8);
        for (int i = 0; i < juce::jmin (8, (int) notes.size()); ++i)
        {
            expect (std::abs (notes[(size_t) i].pitch - melody[i]) <= 1,
                    "note " + juce::String (i + 1) + " is " + juce::String (notes[(size_t) i].pitch) + ", expected " + juce::String (melody[i]));
            expectWithinAbsoluteError (notes[(size_t) i].start, i * 0.5, 0.03);
        }
       #endif
    }
};

static ConvertToMidiTests convertToMidiTests;
