// Detect Chords (Milestone 7, step 7): chords from synthesized audio and from
// notes, placing them on a clip, the cache format, and the undoable markers.

#include <JuceHeader.h>
#include "../AI/AudioAnalysis.h"
#include "../AI/ClipAnalysis.h"
#include "../AudioEngine.h"
#include "../ProjectData.h"

namespace
{
    namespace A = Aerion::AI::Analysis;

    // I–V–vi–IV in C: C, G, Am, F, two seconds each, as triads in two octaves.
    const std::vector<std::vector<int>> progression { { 48, 60, 64, 67 }, { 43, 59, 62, 67 },
                                                      { 45, 60, 64, 69 }, { 41, 60, 65, 69 } };
    const juce::StringArray progressionNames { "C", "G", "Am", "F" };

    std::vector<float> synthesize (double rate, double chordSeconds)
    {
        const int per = (int) (chordSeconds * rate);
        std::vector<float> out ((size_t) per * progression.size(), 0.0f);
        for (size_t k = 0; k < progression.size(); ++k)
            for (int pitch : progression[k])
            {
                const double hz = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
                for (int i = 0; i < per; ++i)
                {
                    const double t = i / rate;
                    const double env = std::exp (-t * 1.5) * juce::jmin (1.0, t * 200.0);
                    double v = 0.0;
                    for (int h = 1; h <= 4; ++h)   // a few harmonics, as a real instrument has
                        v += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / (h * h);
                    out[k * (size_t) per + (size_t) i] += (float) (0.08 * env * v);
                }
            }
        return out;
    }

    std::vector<A::TimedNote> progressionNotes (double chordSeconds)
    {
        std::vector<A::TimedNote> notes;
        for (size_t k = 0; k < progression.size(); ++k)
            for (int pitch : progression[k])
                notes.push_back ({ pitch, k * chordSeconds, chordSeconds * 0.95, 0.8f });
        return notes;
    }
}

class ChordDetectionTests final : public juce::UnitTest
{
public:
    ChordDetectionTests() : juce::UnitTest ("Detect Chords", "Aerion") {}

    void expectProgression (const std::vector<A::ChordSegment>& chords, double chordSeconds, double tolerance)
    {
        std::vector<A::ChordSegment> real;
        for (const auto& c : chords)
            if (c.isChord())
                real.push_back (c);
        juce::String found;
        for (const auto& c : chords)
            found << A::chordName (c.root, c.minor) << "@" << juce::String (c.start, 2) << " ";
        expectEquals ((int) real.size(), 4, found);
        for (int i = 0; i < juce::jmin (4, (int) real.size()); ++i)
        {
            expectEquals (A::chordName (real[(size_t) i].root, real[(size_t) i].minor), progressionNames[i], found);
            if (i > 0)
                expectWithinAbsoluteError (real[(size_t) i].start, i * chordSeconds, tolerance);
        }
    }

    void runTest() override
    {
        beginTest ("chord names");
        {
            expectEquals (A::chordName (9, true), juce::String ("Am"));
            expectEquals (A::chordName (6, false), juce::String ("F#"));
            expectEquals (A::chordName (10, false), juce::String ("Bb"));
            expectEquals (A::chordName (-1, false), juce::String ("N.C."));
        }

        beginTest ("I-V-vi-IV in synthesized audio reads C G Am F, changes within 0.35 s");
        {
            constexpr double rate = 44100.0;
            const auto audio = synthesize (rate, 2.0);
            const auto frames = A::chromaFrames (audio.data(), (int) audio.size(), rate);
            expectProgression (A::chordsFromChroma (frames), 2.0, 0.35);
        }

        beginTest ("the same progression from notes reads C G Am F, changes within 0.1 s");
        {
            expectProgression (A::chordsFromChroma (A::chromaFramesFromNotes (progressionNotes (2.0))), 2.0, 0.1);
        }

        beginTest ("a passing note shorter than the shortest chord does not make a chord");
        {
            auto notes = progressionNotes (2.0);
            notes.push_back ({ 66, 1.0, 0.15, 1.0f });   // F# for 150 ms over C major
            notes.push_back ({ 62, 1.0, 0.15, 1.0f });
            expectProgression (A::chordsFromChroma (A::chromaFramesFromNotes (notes)), 2.0, 0.1);
        }

        beginTest ("silence is no chord");
        {
            std::vector<A::TimedNote> notes { { 60, 0.0, 2.0, 1.0f }, { 64, 0.0, 2.0, 1.0f }, { 67, 0.0, 2.0, 1.0f },
                                              { 57, 4.0, 2.0, 1.0f }, { 60, 4.0, 2.0, 1.0f }, { 64, 4.0, 2.0, 1.0f } };
            const auto chords = A::chordsFromChroma (A::chromaFramesFromNotes (notes));
            juce::StringArray names;
            for (auto& c : chords)
                names.add (A::chordName (c.root, c.minor));
            expectEquals (names.joinIntoString (" "), juce::String ("C N.C. Am"));
        }

        beginTest ("placing chords: cut to the clip, transposed, no-chord edges dropped, reversed clips flip");
        {
            using Aerion::AI::ClipAnalysis;
            std::vector<A::ChordSegment> chords { { 0.0, 1.0, -1, false, 0.0f }, { 1.0, 3.0, 0, false, 0.9f },
                                                  { 3.0, 4.0, -1, false, 0.0f }, { 4.0, 6.0, 9, true, 0.9f },
                                                  { 6.0, 9.0, 7, false, 0.9f } };
            // File time 0 at clip time -0.5 (an offset of 0.5 s), clip 6 s long from 10 s, up 2 semitones.
            auto placed = ClipAnalysis::place (chords, [] (double t) { return t - 0.5; }, 10.0, 6.0, 2.0f);
            juce::StringArray names;
            for (auto& p : placed)
                names.add (p.name);
            expectEquals (names.joinIntoString (" "), juce::String ("D N.C. Bm A"));
            if (placed.size() == 4)
            {
                expectWithinAbsoluteError (placed[0].start, 10.5, 1.0e-9);
                expectWithinAbsoluteError (placed[3].end, 16.0, 1.0e-9);   // cut at the clip's end
            }

            // Reversed: clip time = 9 - file time.
            placed = ClipAnalysis::place (chords, [] (double t) { return 9.0 - t; }, 0.0, 9.0, 0.0f);
            names.clear();
            for (auto& p : placed)
                names.add (p.name);
            expectEquals (names.joinIntoString (" "), juce::String ("G Am N.C. C"));
        }

        beginTest ("chords survive the analysis cache");
        {
            using Aerion::AI::ClipAnalysis;
            std::vector<A::ChordSegment> chords { { 0.0, 2.0, 0, false, 0.9f }, { 2.0, 4.0, 9, true, 0.8f } };
            const auto back = ClipAnalysis::chordsFrom (juce::JSON::parse (juce::JSON::toString (ClipAnalysis::toVar (chords))));
            expect (back.has_value());
            if (back.has_value() && back->size() == 2)
            {
                expectEquals ((*back)[1].root, 9);
                expect ((*back)[1].minor);
                expectWithinAbsoluteError ((*back)[1].start, 2.0, 1.0e-9);
            }
            expect (! ClipAnalysis::chordsFrom (juce::var ("nonsense")).has_value());
        }

        engineTests();
    }

    void engineTests()
    {
        beginTest ("chord markers replace earlier chord markers in the range, keep the user's, snap to beats, undo in one step");

        AudioEngineManager engine;
        engine.setTempo (120.0);   // a beat every 0.5 s
        auto& edit = engine.getEdit();
        edit.ensureMarkerTrack();
        auto* mt = edit.getMarkerTrack();
        expect (mt != nullptr);
        if (mt == nullptr)
            return;
        mt->insertNewClip (tracktion::TrackItem::Type::marker, "Verse",
                           { tracktion::TimePosition::fromSeconds (2.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);

        auto chordMarkers = [&]
        {
            juce::StringArray names;
            for (auto* c : mt->getClips())
                if (auto* m = dynamic_cast<tracktion::MarkerClip*> (c); m != nullptr && (bool) m->state.getProperty (IDs::chordMarker, false))
                    names.add (m->getName() + "@" + juce::String (m->getPosition().getStart().inSeconds(), 2));
            names.sort (true);
            return names.joinIntoString (" ");
        };

        const auto range = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (0.0), tracktion::TimePosition::fromSeconds (8.0));
        const std::vector<AudioEngineManager::ChordMarker> first { { 0.0, 2.1, "C" }, { 2.1, 4.0, "G" },
                                                                   { 4.0, 6.3, "Am" }, { 6.3, 8.0, "F" } };
        expectEquals (engine.writeChordMarkers (range, first), 4);
        // 2.1 s is 0.2 beats from beat 4 (2.0 s): snapped. 6.3 s is 0.4 beats from 6.5 s: kept.
        expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 F@6.30 G@2.00"));
        expectEquals (mt->getClips().size(), 5);

        engine.getUndoManager().beginNewTransaction();
        const std::vector<AudioEngineManager::ChordMarker> second { { 0.0, 4.0, "Dm" }, { 4.0, 8.0, "E" } };
        expectEquals (engine.writeChordMarkers (range, second), 2);
        expectEquals (chordMarkers(), juce::String ("Dm@0.00 E@4.00"));
        expectEquals (mt->getClips().size(), 3, "the user's Verse marker stays");

        engine.getUndoManager().undo();
        expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 F@6.30 G@2.00"));
        engine.getUndoManager().undo();
        expectEquals (chordMarkers(), juce::String());
        expectEquals (mt->getClips().size(), 1);

        beginTest ("Detect Chords on a MIDI clip reads its notes where they play");
        {
            auto* track = engine.addMidiTrack();
            expect (track != nullptr);
            if (track == nullptr)
                return;
            const auto clipRange = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (4.0),
                                                         tracktion::TimeDuration::fromSeconds (8.0));
            auto clip = track->insertMIDIClip ("Chords", clipRange, nullptr);
            expect (clip != nullptr);
            if (clip == nullptr)
                return;
            for (const auto& n : progressionNotes (2.0))   // 2 s = 4 beats at 120 BPM
                clip->getSequence().addNote (n.pitch, tracktion::BeatPosition::fromBeats (n.start * 2.0),
                                             tracktion::BeatDuration::fromBeats (n.length * 2.0), 100, 0, nullptr);

            Aerion::AI::InferenceService service;
            Aerion::AI::AnalysisCache cache (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("AerionChordTest"));
            Aerion::AI::ClipAnalysis analysis (service, cache);
            juce::StringArray names;
            double firstStart = -1.0;
            const bool started = analysis.start (*clip, Aerion::AI::ClipAnalysisKind::chords,
                [&] (const Aerion::AI::ClipAnalysisResult& r)
                {
                    expect (r.error.isEmpty(), r.error);
                    for (auto& p : r.placedChords)
                        names.add (p.name);
                    if (! r.placedChords.empty())
                        firstStart = r.placedChords.front().start;
                });
            expect (started);
            expectEquals (names.joinIntoString (" "), juce::String ("C G Am F"));
            expectWithinAbsoluteError (firstStart, 4.0, 0.05);
        }
    }
};

static ChordDetectionTests chordDetectionTests;
