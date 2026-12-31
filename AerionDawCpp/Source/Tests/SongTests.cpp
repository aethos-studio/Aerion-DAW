#include "../Score/ChordShapes.h"
#include "../Score/Form.h"
#include "../UndoStep.h"

// Whole songs: repeats folded and written out, triplet feel, chord shapes, lyrics.
using namespace Aerion::Score;
namespace te = tracktion;

class SongTests final : public juce::UnitTest
{
public:
    SongTests() : juce::UnitTest ("Score songs", "Aerion") {}

    void runTest() override
    {
        beginTest ("the form keeps its text");
        {
            Form f;
            f.start = 8.0;
            f.bars = { { 4, 4 }, { 3, 4, true }, { 6, 8, false, 2, 3 }, { 4, 4, false, 0, 4 } };
            f.signs[Form::segno] = 1; f.jumps[5] = 3;
            const auto again = Form::fromText (f.toText());
            expect (again.has_value() && again->bars == f.bars && again->signs == f.signs && again->jumps == f.jumps && again->start == 8.0, f.toText());
            juce::Random r (2);
            for (int i = 0; i < 3000; ++i)
            {
                juce::String t = r.nextBool() ? f.toText() : "0|";
                for (int k = 0; k < 6; ++k) { const int at = r.nextInt (juce::jmax (1, t.length())); t = t.substring (0, at) + juce::String::charToString ("()|e/ -0123456789"[r.nextInt (17)]) + t.substring (at + r.nextInt (2)); }
                if (const auto x = Form::fromText (t)) expect (x->order().size() <= 20000);
            }
        }

        beginTest ("chord shapes are the ones guitarists know");
        {
            const std::vector<int> open { 40, 45, 50, 55, 59, 64 };
            auto shapes = [&] (const char* name) { return findShapes (*Aerion::AI::Analysis::parseChord (name), open); };
            for (auto [name, frets] : std::initializer_list<std::pair<const char*, const char*>> { { "C", "x 3 2 0 1 0" }, { "G", "3 2 0 0 0 3" }, { "D", "x x 0 2 3 2" }, { "A", "x 0 2 2 2 0" }, { "E", "0 2 2 1 0 0" },
                                    { "Am", "x 0 2 2 1 0" }, { "Em", "0 2 2 0 0 0" }, { "Dm", "x x 0 2 3 1" }, { "F", "1 3 3 2 1 1" }, { "Bm", "x 2 4 4 3 2" }, { "E7", "0 2 0 1 0 0" }, { "D/F#", "2 0 0 2 3 2" } })
            {
                const auto list = shapes (name);
                const auto wanted = ChordFrets::fromText (frets);
                const auto at = std::find (list.begin(), list.end(), wanted) - list.begin();
                juce::String all;
                for (auto& c : list) all << c.toText() << ", ";
                expect (at < 3, juce::String (name) + ": " + all);
            }
            int none = 0;
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int root = 0; root < 12; ++root)
                for (int q = 0; q < Aerion::AI::Analysis::numChordQualities; ++q)
                {
                    Aerion::AI::Analysis::ChordSegment c; c.root = root; c.quality = (Aerion::AI::Analysis::ChordQuality) q;
                    const auto list = findShapes (c, open);
                    none += list.empty();
                    const auto notes = Aerion::AI::Analysis::chordShape (c.quality);
                    for (auto& f : list)
                    {
                        int have = 0; bool first = true;
                        for (int p : f.pitches (open)) if (p >= 0) { if (first) expectEquals (p % 12, root); first = false; have |= 1 << ((p - root + 120) % 12); }
                        expect ((have & ~(notes.required | notes.optional)) == 0, f.toText());
                    }
                }
            expectEquals (none, 0, "chords without a shape");
            const double ms = (juce::Time::getMillisecondCounterHiRes() - start) / (12.0 * Aerion::AI::Analysis::numChordQualities);
            logMessage ("one chord: " + juce::String (ms, 2) + " ms");
            expect (ms < 40.0);
        }

        beginTest ("lyrics become syllables");
        expectEquals (syllables ("Hel-lo my + friend [talk] a+b _ end").joinIntoString ("|"), juce::String ("Hel-|lo|my||friend|a b||end"));

        beginTest ("triplet feel: long and short");
        expectEquals (swing (kQuarter / 2, 8), kQuarter * 2 / 3);
        expectEquals (swing (kQuarter / 4, 8), kQuarter / 3);
        expectEquals (swing (kQuarter * 3, 8), kQuarter * 3);
        expectEquals (swing (kQuarter / 4, 16), kQuarter / 3);
        expectEquals (swing (kQuarter / 2, 16), kQuarter / 2);

        writeRepeats();
        fold();
    }

    struct Song
    {
        Song()
        {
            for (auto* t : te::getAudioTracks (engine.getEdit())) for (auto* c : juce::Array<te::Clip*> (t->getClips())) c->removeFromParent();
            um().clearUndoHistory();
        }
        juce::UndoManager& um()          { return engine.getEdit().getUndoManager(); }
        double seconds (double beat)     { return engine.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); }
        te::MidiClip::Ptr clip (te::AudioTrack& t, double from, double to)
        {
            return t.insertMIDIClip ({ te::TimePosition::fromSeconds (seconds (from)), te::TimePosition::fromSeconds (seconds (to)) }, nullptr);
        }
        /** Notes with their beats in the song: "60@0 62@4". */
        juce::String notes (te::AudioTrack& t)
        {
            std::vector<std::pair<double, int>> all;
            for (auto* c : t.getClips())
                if (auto* m = dynamic_cast<te::MidiClip*> (c))
                    for (auto* n : m->getSequence().getNotes()) all.push_back ({ m->getContentStartBeat().inBeats() + n->getStartBeat().inBeats(), n->getNoteNumber() });
            std::sort (all.begin(), all.end());
            juce::StringArray out;
            for (auto& [at, p] : all) out.add (juce::String (p) + "@" + juce::String (juce::roundToInt (at * 100.0) / 100.0));
            return out.joinIntoString (" ");
        }
        double end (te::Clip& c)         { return engine.getEdit().tempoSequence.toBeats (c.getPosition().getEnd()).inBeats(); }
        AudioEngineManager engine;
    };

    void writeRepeats()
    {
        beginTest ("repeats are written out on every track, and taken back");
        Song s;
        auto& edit = s.engine.getEdit();
        auto *a = s.engine.addMidiTrack(), *b = s.engine.addMidiTrack();
        auto one = s.clip (*a, 0, 16);                          // four bars in one clip
        for (int i = 0; i < 4; ++i) one->getSequence().addNote (60 + i, te::BeatPosition::fromBeats (i * 4.0), te::BeatDuration::fromBeats (2), 100, 0, nullptr);
        for (int i = 0; i < 4; ++i)                             // four clips
            s.clip (*b, i * 4.0, i * 4.0 + 4)->getSequence().addNote (40 + i, te::BeatPosition::fromBeats (1), te::BeatDuration::fromBeats (1), 100, 0, nullptr);
        s.engine.setTempoChange (8.0, 90.0, false);
        s.engine.addChord (s.seconds (4), s.seconds (8), "Am");
        const auto wasA = s.notes (*a), wasB = s.notes (*b);

        auto from = Form::plain (edit, 16.0);
        expectEquals ((int) from.bars.size(), 4);
        auto to = from;
        to.bars[1].opens = true; to.bars[2].repeats = 1;        // bars 2 and 3 twice
        std::vector<int> same { 0, 1, 2, 3 };
        Aerion::UndoStep::begin (s.um(), "Repeat");
        {
            const Aerion::UndoStep::Hold hold;
            expectEquals (applyForm (s.engine, from, to, same), juce::String());
        }
        expectEquals (s.notes (*a), juce::String ("60@0 61@4 62@8 61@12 62@16 63@20"));
        expectEquals (s.notes (*b), juce::String ("40@1 41@5 42@9 41@13 42@17 43@21"));
        expectEquals (a->getClips().size(), 1, "one clip stays one clip");
        expectWithinAbsoluteError (s.end (*one), 24.0, 1.0e-3);
        expectEquals (s.engine.getNumTempos(), 4, "the tempo change comes again, and the first tempo before it");
        expectWithinAbsoluteError (s.engine.getTempoStartBeat (1), 8.0, 1.0e-6);
        expectWithinAbsoluteError (s.engine.getTempoStartBeat (2), 12.0, 1.0e-6);
        expectEquals ((int) s.engine.getChords().size(), 2);
        const auto stored = Form::of (edit);
        expect (stored.has_value() && stored->order() == std::vector<int> { 0, 1, 2, 1, 2, 3 });

        // A second ending, from the bar that ends the repeat.
        auto ending = *stored;
        ending.bars[2].endings = 1;
        ending.insertBar (3, { 4, 4, false, 0, 2 });
        Aerion::UndoStep::begin (s.um(), "Ending");
        expectEquals (applyForm (s.engine, *stored, ending, { 0, 1, 2, 2, 3 }), juce::String());
        expectEquals (s.notes (*a), juce::String ("60@0 61@4 62@8 61@12 62@16 63@20"), "the second ending begins as a copy");
        expect (Form::of (edit)->order() == std::vector<int> { 0, 1, 2, 1, 3, 4 });
        s.um().undo();
        expect (Form::of (edit)->order() == std::vector<int> { 0, 1, 2, 1, 2, 3 });

        Aerion::UndoStep::begin (s.um(), "Once");
        {
            const Aerion::UndoStep::Hold hold;
            expectEquals (applyForm (s.engine, *Form::of (edit), from, same), juce::String());
        }
        expectEquals (s.notes (*a), wasA);
        expectEquals (s.notes (*b), wasB);
        expectEquals (s.engine.getNumTempos(), 2);
        expectEquals ((int) s.engine.getChords().size(), 1);
        expect (! edit.state.hasProperty (IDs::scoreForm), "a plain song has no form");
        s.um().undo();
        expectEquals (s.notes (*b), juce::String ("40@1 41@5 42@9 41@13 42@17 43@21"));
        s.um().undo();
        expectEquals (s.notes (*a), wasA);
        expectEquals (s.notes (*b), wasB);
        expectWithinAbsoluteError (s.end (*one), 16.0, 1.0e-3);

        // Da capo al fine, and a jump that would leave bars out.
        auto fine = from;
        fine.signs[Form::fine] = 1; fine.jumps[3] = 3;
        Aerion::UndoStep::begin (s.um(), "Fine");
        expectEquals (applyForm (s.engine, from, fine, same), juce::String());
        expectEquals (s.notes (*a), juce::String ("60@0 61@4 62@8 63@12 60@16 61@20"));
        s.um().undo();
        auto lost = from;
        lost.signs[Form::fine] = 0; lost.jumps[3] = 1;
        expect (applyForm (s.engine, from, lost, same).contains ("never be played"));
        expectEquals (s.notes (*a), wasA);

        // Loops are not cut up.
        s.clip (*b, 16, 20)->setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (4) });
        expect (applyForm (s.engine, from, to, same).contains ("loop"));
        expectEquals (s.notes (*a), wasA);
    }

    void fold()
    {
        beginTest ("folded time: a repeated bar has one place");
        Song s;
        auto& edit = s.engine.getEdit();
        s.engine.setTimeSigAtBeat (8.0, 6, 8);                  // 4/4 4/4 | 6/8 ...
        s.engine.setTimeSigAtBeat (14.0, 4, 4);
        Form f;
        f.bars = { { 4, 4, true }, { 4, 4, false, 0, 0 }, { 6, 8 }, { 4, 4 } };
        f.store (edit);
        expect (! edit.state.hasProperty (IDs::scoreForm));
        Song s2;
        auto& e2 = s2.engine.getEdit();
        Form g;
        g.bars = { { 4, 4 }, { 4, 4, false, 1, 0 }, { 4, 4 } };  // 0 1 0 1 2
        g.store (e2);
        const SongMap map (e2, true), plain (e2, false);
        expect (map.isFolded() && ! plain.isFolded());
        expectEquals ((int) map.bars (0, 5 * 4 * kQuarter).size(), 5, "three written bars, then the Timeline goes on");
        expectEquals (map.toTicks (9.0), kQuarter);
        expectEquals (map.passAt (9.0), 1);
        expectEquals (map.toTicks (17.0), 9 * kQuarter);
        expectEquals (map.toTicks (21.0), 13 * kQuarter);
        expectWithinAbsoluteError (map.toBeat (9 * kQuarter), 17.0, 1.0e-9);
        expectWithinAbsoluteError (map.toBeat (5 * kQuarter), 5.0, 1.0e-9);
        expectWithinAbsoluteError (map.beatsFor (7 * kQuarter, kQuarter), 1.0, 1.0e-9);
        expectWithinAbsoluteError (map.endOf (3.0, 5.0), 5.0 * kQuarter, 1.0, "over a bar line");
        expectWithinAbsoluteError (map.endOf (7.0, 9.0), 8.0 * kQuarter, 1.0, "but not over the jump");
        expect (map.timesOf (map.bars (0, kQuarter).front()) == std::vector<double> { 0.0, 8.0 });
        juce::Random r (5);
        for (int i = 0; i < 2000; ++i)
        {
            const Ticks t = r.nextInt (20 * (int) kQuarter);
            expectEquals (map.toTicks (map.toBeat (t)), t);
        }

        beginTest ("triplet feel is heard, on tracks of every kind");
        auto* t = s2.engine.addMidiTrack();
        auto clip = s2.clip (*t, 0, 8);
        for (int i = 0; i < 8; ++i) clip->getSequence().addNote (60, te::BeatPosition::fromBeats (i * 0.5), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
        storeFeels (e2, { { 0.0, 8 }, { 2.0, 0 }, { 2.0, 0 } });
        expectEquals (e2.state[IDs::scoreFeel].toString(), juce::String ("0.000000:8 2.000000:0"));
        const auto played = te::MidiList::createDefaultPlaybackMidiSequence (clip->getSequence(), *clip, te::MidiList::TimeBase::beatsRaw, false);
        auto swung = e2.engine.getEngineBehaviour().createPlaybackMidiSequence (clip->getSequence(), *clip, te::MidiList::TimeBase::beatsRaw, false);
        std::vector<double> starts;
        for (auto* e : swung) if (e->message.isNoteOn()) starts.push_back (e->message.getTimeStamp());
        expectEquals ((int) starts.size(), 8);
        expectEquals (played.getNumEvents(), swung.getNumEvents());
        if (starts.size() == 8)
        {
            expectWithinAbsoluteError (starts[1], 2.0 / 3.0, 1.0e-3);
            expectWithinAbsoluteError (starts[2], 1.0, 1.0e-3);
            expectWithinAbsoluteError (starts[5], 2.5, 1.0e-3, "straight again from the second half on");
        }
        auto seconds = e2.engine.getEngineBehaviour().createPlaybackMidiSequence (clip->getSequence(), *clip, te::MidiList::TimeBase::seconds, false);
        double second = -1.0; int count = 0;
        for (auto* e : seconds) if (e->message.isNoteOn() && ++count == 2) second = e->message.getTimeStamp();
        expectWithinAbsoluteError (second, s2.seconds (2.0 / 3.0), 1.0e-3);
    }
};

static SongTests songTests;
