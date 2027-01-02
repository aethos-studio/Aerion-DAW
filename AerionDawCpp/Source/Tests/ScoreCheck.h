#pragma once
#include "../Views/PianoRoll.h"
#include "../Views/BendEditor.h"
#include "../Views/ChordFinder.h"
#include "../Views/NeckView.h"
#include "../Views/PracticePanel.h"
#include "MessagePump.h"
#include "../Score/Sheet.h"

/** The Score as a user works in it: typing, moving and undoing notes. Returns how
    many checks failed. Leaves the project as it was; `snapshot` is optional. */
inline int runScoreChecks (AudioEngineManager& engine, ProjectData& project, std::function<void (juce::Component&, const juce::String&)> snapshot, const juce::File& guitarPro = {})
{
    namespace te = tracktion;
    namespace S = Aerion::Score;
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << ("Score: " + name).paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };
    auto& edit = engine.getEdit();
    auto& undo = edit.getUndoManager();
    auto* settings = engine.getUserSettings();
    const bool shownBefore = settings != nullptr && settings->getBoolValue ("pianoRoll.score", false);

    struct Scene
    {
        Scene (AudioEngineManager& e, ProjectData& p, const juce::String& tuning, double seconds, int height) : engine (e)
        {
            track = e.addMidiTrack();
            if (tuning.isNotEmpty()) track->state.setProperty (IDs::scoreTuning, tuning, nullptr);
            clip = track->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (seconds) }, nullptr);
            open (p, height);
        }
        void open (ProjectData& p, int height)
        {
            roll = std::make_unique<PianoRollEditor> (*clip, engine.getEdit(), p, engine);
            roll->setBounds (0, 0, 1100, height);
            host.setBounds (0, 0, 1100, height);
            host.addAndMakeVisible (*roll);
            roll->showScore (true, false);
        }
        ~Scene()   { roll.reset(); clip = nullptr; if (track != nullptr) engine.deleteTrack (track); }

        /** Keys as they are typed: "5", "right", "ctrl + 2". */
        void type (const juce::String& keys)
        {
            for (auto& k : juce::StringArray::fromTokens (keys, " ", {}))
            {
                const auto name = k.replace ("ctrl+", "command + ").replace ("shift+", "shift + ").replace ("alt+", "alt + ")
                                   .replace ("right", "cursor right").replace ("left", "cursor left").replace ("up", "cursor up").replace ("down", "cursor down");
               #if JUCE_MAC
                auto key = juce::KeyPress::createFromDescription (name.replace ("delete", "backspace"));   // the key labelled Delete there
               #else
                auto key = juce::KeyPress::createFromDescription (name);
               #endif
                if (k.length() == 1) key = juce::KeyPress (juce::CharacterFunctions::toUpperCase (k[0]), {}, k[0]);
                roll->keyPressed (key);
            }
        }
        juce::String tab()        { return roll->getScore()->getTabText(); }
        juce::String lengths()
        {
            juce::StringArray out;
            for (auto* n : clip->getSequence().getNotes()) out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (n->getStartBeat().inBeats(), 2) + "+" + juce::String (n->getLengthBeats().inBeats(), 2));
            return out.joinIntoString (" ");
        }
        juce::MouseEvent at (juce::Point<int> p, juce::Point<int> from, bool dragged, int clicks = 1)
        {
            auto& s = *roll->getScore();
            return { juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &s, &s, juce::Time::getCurrentTime(), from.toFloat(), juce::Time::getCurrentTime(), clicks, dragged };
        }
        void drag (juce::Point<int> from, juce::Point<int> to)
        {
            auto& s = *roll->getScore();
            s.mouseDown (at (from, from, false));
            s.mouseDrag (at (from.translated (3, 6), from, true));
            s.mouseDrag (at (to, from, true));
            s.mouseUp (at (to, from, true));
        }

        AudioEngineManager& engine;
        te::AudioTrack* track = nullptr;
        te::MidiClip::Ptr clip;
        juce::Component host;
        std::unique_ptr<PianoRollEditor> roll;
    };
    auto shot = [&] (Scene& s, const juce::String& name) { if (snapshot) snapshot (*s.roll, name); };
    const double beat = 60.0 / engine.getTempoBpm (0), bar = beat * edit.tempoSequence.getTimeSig (0)->numerator;

    // Every note of a track: where, how long, pitch, string and techniques.
    auto notesOf = [&] (te::AudioTrack* t, bool techniques)
    {
        juce::StringArray out;
        for (auto* c : t->getClips())
            if (auto* m = dynamic_cast<te::MidiClip*> (c))
                for (auto* n : m->getSequence().getNotes())
                    out.add (juce::String (n->getStartBeat().inBeats(), 2) + "+" + juce::String (n->getLengthBeats().inBeats(), 2) + " " + juce::String (n->getNoteNumber()) + "/" + n->state[IDs::scoreString].toString()
                             + (techniques ? " " + n->state[IDs::scoreTechnique].toString() + n->state[IDs::scoreLyric].toString() : juce::String()));
        out.sort (false);
        return out;
    };
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionScore", "", false);
    struct Remove { juce::File f; ~Remove() { f.deleteRecursively(); } } removeScratch { scratch };
    scratch.createDirectory();

    if (guitarPro.existsAsFile())
    {
        const int before = te::getAudioTracks (edit).size();
        if (engine.importMidiFile (guitarPro, nullptr, 0.0) != nullptr)
        {
            auto tracks = te::getAudioTracks (edit);
            for (int i = before; i < tracks.size(); ++i)
                if (auto* clip = tracks[i]->getClips().isEmpty() ? nullptr : dynamic_cast<te::MidiClip*> (tracks[i]->getClips()[0]))
                {
                    juce::Component host;
                    PianoRollEditor roll (*clip, edit, project, engine);
                    roll.setBounds (0, 0, 1300, 900);
                    host.addAndMakeVisible (roll);
                    const auto start = juce::Time::getMillisecondCounterHiRes();
                    roll.showScore (true, false);
                    const int systems = roll.getScore()->getNumSystems();
                    std::cout << "  " << tracks[i]->getName() << ": " << clip->getSequence().getNumNotes() << " notes in " << systems << " lines, "
                              << juce::String (juce::Time::getMillisecondCounterHiRes() - start, 1) << " ms" << std::endl;
                    if (snapshot) snapshot (roll, "guitarpro_" + juce::String (i - before));
                    if (i == before && settings != nullptr)
                    {
                        const auto whole = juce::Time::getMillisecondCounterHiRes();
                        roll.getScore()->setAllTracks (true);
                        const int parts = roll.getScore()->getNumParts();
                        const double first = juce::Time::getMillisecondCounterHiRes() - whole;
                        roll.getScore()->refresh();
                        roll.getScore()->getNumSystems();
                        std::cout << "  all " << parts << " tracks, " << roll.getScore()->getNumBars() << " bars: " << juce::String (first, 1) << " ms, then " << juce::String (juce::Time::getMillisecondCounterHiRes() - whole - first, 1) << " ms" << std::endl;
                        if (snapshot) snapshot (roll, "guitarpro_all");
                        const auto files = juce::File::getCurrentWorkingDirectory().getChildFile ("gpfiles");
                        files.createDirectory();
                        for (auto* kind : { "pdf", "musicxml", "tab", "mid" })
                        {
                            const auto began = juce::Time::getMillisecondCounterHiRes();
                            const auto f = files.getChildFile (juce::String ("Demo.") + kind);
                            const bool wrote = roll.getScore()->writeFile (f);
                            check (juce::String ("writes .") + kind, wrote, juce::String (f.getSize() / 1024) + " KB, " + juce::String (juce::Time::getMillisecondCounterHiRes() - began, 0) + " ms");
                            if (juce::String (kind) == "pdf") continue;
                            const int had = te::getAudioTracks (edit).size();
                            const bool came = engine.importMidiFile (f, nullptr, 0.0) != nullptr;
                            check (juce::String ("reads .") + kind, came, juce::String (te::getAudioTracks (edit).size() - had) + " tracks");
                            if (juce::String (kind) == "musicxml")
                                for (int k = 0; k < parts && had + k < te::getAudioTracks (edit).size(); ++k)
                                {
                                    auto *was = te::getAudioTracks (edit)[before + k], *is = te::getAudioTracks (edit)[had + k];
                                    // A chord has one length in written music, and a drum none.
                                    int lengths = 0;
                                    auto places = [&] (te::AudioTrack* t) { auto n = notesOf (t, false); for (auto& x : n) x = x.upToFirstOccurrenceOf ("+", false, false) + x.fromFirstOccurrenceOf (" ", true, false); n.sort (false); return n; };
                                    { const auto one = notesOf (was, false), two = notesOf (is, false); for (auto& x : one) lengths += ! two.contains (x); }
                                    const auto a = places (was), b = places (is), at = notesOf (was, true), bt = notesOf (is, true);
                                    juce::StringArray lost, first;
                                    for (int q = 0; q < juce::jmin (at.size(), bt.size()); ++q) if (at[q] != bt[q]) lost.addIfNotAlreadyThere (at[q].fromFirstOccurrenceOf (" ", false, false) + " -> " + bt[q].fromFirstOccurrenceOf (" ", false, false));
                                    for (int q = 0; q < juce::jmax (a.size(), b.size()) && first.size() < 4; ++q) if (a[q] != b[q]) first.add (a[q] + " -> " + b[q]);
                                    check ("the same notes come back: " + was->getName(), a == b && (Aerion::Score::Instrument::of (was).drums || lengths * 20 < a.size()), juce::String (lengths) + " other lengths, " + juce::String (a.size()) + " and " + juce::String (b.size()) + " notes " + first.joinIntoString (", "));
                                    std::cout << "    techniques that differ: " << lost.size() << "  " << lost.joinIntoString (" | ").substring (0, 900) << std::endl;
                                }
                            undo.undo();
                        }
                        roll.getScore()->setAllTracks (false);
                    }
                }
        }
        undo.undo();
        return failures;
    }

    //== Typing tablature
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar, 420);
        shot (s, "score_empty");
        s.type ("down down down down down");            // to the lowest string
        s.type ("0 up 2 up 2 right");                   // a power chord
        check ("frets make a chord", s.tab() == "6:0 5:2 4:2", s.tab());
        s.type ("- 1 2 right");                         // an eighth at fret 12
        check ("two digits make one fret, + and - the length", s.tab() == "6:0 5:2 4:2 4:12" && s.lengths().endsWith ("62@1.00+0.50"), s.tab() + "  " + s.lengths());
        s.type ("3 right + 5 right right");
        const auto written = s.tab();
        const double end = s.clip->getPosition().getEnd().inSeconds();
        s.type ("ctrl+right 7");
        check ("writing past the end makes the clip longer", s.clip->getPosition().getEnd().inSeconds() > end + bar * 0.9, juce::String (s.clip->getPosition().getEnd().inSeconds(), 2) + " s, " + s.tab());
        undo.undo();
        check ("one Undo takes a note back, and the bar", s.tab() == written && std::abs (s.clip->getPosition().getEnd().inSeconds() - end) < 0.001, s.tab());

        s.type ("home");
        s.type ("alt+up");
        check ("a string that is taken stays so", s.tab() == written, s.tab());
        s.type ("shift+up");
        const auto semitone = s.tab();
        check ("Shift+Up raises a semitone on its string", semitone.contains ("4:3"), semitone);
        undo.undo();
        {
            const auto was = s.lengths();
            s.type ("home ctrl+up");
            const auto higher = s.lengths();
            undo.undo();
            check ("an octave is one step, and one Undo", higher != was && s.lengths() == was, higher);
        }
        s.type ("home / ");
        check ("a triplet shortens the chord", s.lengths().startsWith ("40@0.00+0.67") || s.lengths().contains ("@0.00+0.67"), s.lengths());
        undo.undo();
        s.type ("/ home delete");
        check ("Delete takes the note under the cursor", ! s.tab().startsWith ("6:0 5:2 4:2"), s.tab());
        undo.undo();
        check ("Undo brings it back", s.tab() == written, s.tab());

        s.type ("ctrl+A ctrl+C ctrl+right");
        s.type ("ctrl+V");
        check ("notes keep their strings when pasted", s.tab() == written + " " + written, s.tab());
        undo.undo();

        // The mouse: a note goes to another string with its pitch, then up a line on the staff.
        const auto from = s.roll->getScore()->getNoteBounds (3, true);
        const auto below = s.roll->getScore()->getNoteBounds (1, true).getCentreY() - s.roll->getScore()->getNoteBounds (2, true).getCentreY();
        const int pitch = s.clip->getSequence().getNote (3)->getNoteNumber();
        s.drag (from.getCentre(), from.getCentre().translated (0, -below));
        check ("dragging in the tab changes the string", s.tab().contains ("3:7") && s.clip->getSequence().getNote (3)->getNoteNumber() == pitch, s.tab());
        const auto head = s.roll->getScore()->getNoteBounds (3, false);
        s.drag (head.getCentre(), head.getCentre().translated (0, -8));
        check ("dragging on the staff changes the pitch", s.clip->getSequence().getNote (3)->getNoteNumber() > pitch, juce::String (s.clip->getSequence().getNote (3)->getNoteNumber()));
        undo.undo(); undo.undo();
        check ("two Undos put both back", s.tab() == written, s.tab());

        // The Piano Roll shows the same notes.
        s.type ("ctrl+A");
        const bool both = s.roll->hasSelectedNotes();
        s.roll->performAction ("pianoRoll.score");
        check ("the Piano Roll keeps the selection", both && s.roll->hasSelectedNotes() && ! s.roll->isScoreShown(), "both show the same notes");
        s.roll->performAction ("pianoRoll.score");
        s.type ("home");
        shot (s, "score_typed");
    }

    //== Notation without strings, letters, a second voice
    {
        Scene s (engine, project, "none", bar * 2, 420);
        s.type ("c right d right e right f right g");
        check ("letters write the nearest notes", s.lengths().startsWith ("60@0.00+1.00 62@1.00+1.00 64@2.00+1.00 65@3.00+1.00 67@4.00+1.00"), s.lengths());
        s.type ("home ctrl+2 + + down down down down down down down down return");
        const auto* low = s.clip->getSequence().getNotes().getFirst();
        for (auto* n : s.clip->getSequence().getNotes()) if (n->getNoteNumber() < low->getNoteNumber()) low = n;
        check ("the second voice leaves the first alone", s.clip->getSequence().getNumNotes() == 6 && low->getLengthBeats().inBeats() > 3.9 && (int) low->state.getProperty (IDs::scoreVoice, 0) == 1, s.lengths());
        s.type ("return");
        check ("Enter again takes the note out", s.clip->getSequence().getNumNotes() == 5, s.lengths());
        undo.undo();
        shot (s, "score_voices");
    }

    //== Room for another note, ties
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar * 2, 420);
        s.type ("5 right 7 right 8 home insert");
        check ("Insert moves the rest later", s.lengths().contains ("69@1.00") && s.lengths().contains ("71@2.00") && s.lengths().contains ("72@3.00"), s.lengths());
        s.type ("shift+delete");
        check ("Shift+Delete closes the gap", s.lengths().startsWith ("69@0.00"), s.lengths());
        s.type ("end right l");
        check ("L ties the note before to the next beat", s.lengths().contains ("72@2.00+2.00"), s.lengths());
    }

    //== Drums, and a clip that starts within a bar
    {
        Scene s (engine, project, "drums", bar * 2, 420);
        s.type ("- 4 2 3 6 right 4 2 right 4 2 3 8 right 4 6 right");
        juce::StringArray played;
        for (auto* n : s.clip->getSequence().getNotes()) played.add (juce::String (n->getNoteNumber()));
        played.sort (true);
        check ("drums by their numbers", played.joinIntoString (" ") == "36 38 42 42 42 46", played.joinIntoString (" "));
        shot (s, "score_drums");
        s.clip->setStart (te::TimePosition::fromSeconds (beat), false, true);
        check ("a clip in the middle of a bar", s.roll->getScore()->getNumSystems() >= 1 && std::abs (s.roll->getScore()->getCursorBeat()) < 100.0, "is drawn");
        shot (s, "score_midbar");
    }

    //== Playing techniques, as keys
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar * 2, 420);
        auto text = [&] { return s.roll->getScore()->getTechniqueText(); };
        s.type ("down down down 5 right 7 right 5 right 7 home");
        s.type ("h");
        check ("H hammers on to the next note", text() == "55[h]", text());
        s.type ("s");
        check ("S makes it a slide instead", text() == "55[sl:2]", text());
        s.type ("s p v");
        check ("techniques add up, and go again", text() == "55[pm vib:1]", text());
        undo.undo();
        check ("one Undo takes one back", text() == "55[pm]", text());
        s.type ("end h");
        check ("the last note has nowhere to go", text() == "55[pm]", text());
        s.type ("x o");
        check ("a dead and a ghost note", text() == "55[pm] 57[x gh]", text());
        s.type ("home ctrl+a i");
        check ("selected notes change together", text() == "55[pm lr] 57[lr] 55[lr] 57[x lr gh]", text());
        s.type ("ctrl+c end right ctrl+v");
        check ("copied notes keep their techniques", text().endsWith ("55[pm lr] 57[lr] 55[lr] 57[x lr gh]") && text().length() > 50, text());
        s.type ("home up n");
        check ("an empty place changes nothing", ! text().contains ("harm"), text());
    }
    //== The sustain pedal
    {
        Scene s (engine, project, "none", bar * 2, 520);
        for (int i = 0; i < 8; ++i) s.clip->getSequence().addNote (60 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
        s.roll->getScore()->refresh();
        auto& score = *s.roll->getScore();
        auto text = [&] { return score.getPedalText(); };
        auto choose = [&] (int from, int to)
        {
            juce::Array<te::MidiNote*> notes;
            for (auto* n : s.clip->getSequence().getNotes()) if (n->getNoteNumber() >= 60 + from && n->getNoteNumber() < 60 + to) notes.add (n);
            ((ScoreHost&) *s.roll).setScoreSelection (notes);   // a private base
        };
        choose (0, 2); score.togglePedal();
        check ("Shift+P presses the pedal under the notes", text() == "0-2", text());
        choose (2, 4); score.togglePedal();
        check ("the next one begins where it is lifted", text() == "0-2 2-4", text());
        choose (1, 3); score.togglePedal();
        check ("pressed anew across the change", text() == "0-1 1-3 3-4", text());
        undo.undo();
        check ("one Undo takes it back", text() == "0-2 2-4", text());
        score.movePedal (1, true, S::kQuarter * 7);
        check ("its end can be moved", text() == "0-2 2-7", text());
        shot (s, "score_pedal");
        score.movePedal (1, false, S::kQuarter * 3);
        check ("and its beginning", text() == "0-2 3-7", text());
        choose (4, 5); score.togglePedal();
        check ("pressing again takes it away", text() == "0-2", text());

        // The same controller in the Piano Roll's lane.
        s.roll->showScore (false, false);
        s.clip->state.setProperty (IDs::pianoRollCC, 64, nullptr);
        auto values = [&] { juce::StringArray out; for (auto* e : s.clip->getSequence().getControllerEvents()) if (e->getType() == 64) out.add (juce::String (e->getBeatPosition().inBeats(), 1) + ":" + juce::String (e->getControllerValue() >> 7)); return out.joinIntoString (" "); };
        check ("the lane holds the same pedal", values() == "0.0:127 2.0:0", values());
        const auto lane = s.roll->getControllerLane();
        auto mouse = [&] (float x, float y) { const juce::Point<float> p ((float) lane.getX() + x, (float) lane.getY() + y * (float) lane.getHeight());
                                              return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, s.roll.get(), s.roll.get(), juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false); };
        const int had = s.clip->getSequence().getNumControllerEvents();
        s.roll->mouseDown (mouse (400.0f, 0.02f)); s.roll->mouseDrag (mouse (600.0f, 0.02f)); s.roll->mouseUp (mouse (600.0f, 0.02f));
        check ("drawing in the lane adds points", s.clip->getSequence().getNumControllerEvents() == had + 2 && values().endsWith (":127"), values());
        undo.undo();
        check ("drawn in one step", s.clip->getSequence().getNumControllerEvents() == had, values());
    }

    // From note to note with the keyboard, as a screen reader says them.
    {
        Scene s (engine, project, "none", bar * 4, 760);
        s.roll->showScore (false, false);
        auto& list = s.clip->getSequence();
        list.clear (nullptr);
        for (auto [pitch, at] : { std::pair { 60, 0.0 }, { 64, 0.0 }, { 67, 0.0 }, { 65, 5.5 } })
            list.addNote (pitch, te::BeatPosition::fromBeats (at), te::BeatDuration::fromBeats (1.0), 90, 0, nullptr);
        auto after = [&] (const char* action) { s.roll->performAction (action); return s.roll->getLastAnnouncement(); };
        auto says = [&] (const char* name, const char* action, const juce::String& expected) { const auto said = after (action); check (name, said == expected, said); };
        says ("stepping starts at the first note", "pianoRoll.nextNote", "C4, bar 1 beat 1, 1 beat, velocity 90");
        says ("up through the chord",             "pianoRoll.chordUp",  "E4, bar 1 beat 1, 1 beat, velocity 90");
        says ("and up",                           "pianoRoll.chordUp",  "G4, bar 1 beat 1, 1 beat, velocity 90");
        says ("no further",                       "pianoRoll.chordUp",  "Highest note here");
        says ("on to the next note",              "pianoRoll.nextNote", "F4, bar 2 beat 2.5, 1 beat, velocity 90");
        says ("and no further",                   "pianoRoll.nextNote", "Last note");
        says ("a changed note is read again",     "pianoRoll.transposeUp", "F#4, bar 2 beat 2.5, 1 beat, velocity 90");
        says ("back to the nearest pitch",        "pianoRoll.addPrevious", "G4, bar 1 beat 1, 1 beat, velocity 90, 2 notes selected");
    }

    //== Every sign
    for (int how = 0; how < 3; ++how)
    {
        Scene s (engine, project, how == 2 ? "none" : "40 45 50 55 59 64", bar * 8, 760);
        s.track->state.setProperty (IDs::scoreDynamics, true, nullptr);
        if (how == 1) s.track->state.setProperty (IDs::scoreView, "tab", nullptr);
        auto put = [&] (double at, double length, int string, int fret, const char* technique, int velocity = 79, bool dead = false)
        {
            static constexpr int open[] { 64, 59, 55, 50, 45, 40 };
            auto* n = s.clip->getSequence().addNote (open[string - 1] + fret, te::BeatPosition::fromBeats (at), te::BeatDuration::fromBeats (length), velocity, 0, nullptr);
            n->state.setProperty (IDs::scoreString, string, nullptr);
            if (*technique) n->state.setProperty (IDs::scoreTechnique, technique, nullptr);
            if (dead) n->state.setProperty (IDs::scoreDead, true, nullptr);
        };
        put (0, 1, 3, 7, "bend:0/0,30/200,60/200"); put (1, 1, 3, 7, "bend:0/0,20/200,35/200,50/0,60/0"); put (2, 1, 2, 8, "bend:0/200,60/200"); put (3, 1, 2, 8, "bend:0/0,60/100 vib:1");
        put (4, 0.5, 3, 5, "h", 111); put (4.5, 0.5, 3, 7, "h", 111); put (5, 1, 3, 5, "", 111); put (6, 1, 4, 5, "sl:2", 111); put (7, 1, 4, 9, "sl:1", 111);
        put (8, 1, 4, 7, "", 111); put (9, 1, 4, 7, "si:1 so:1"); put (10, 1, 4, 7, "si:2 so:2"); put (11, 1, 2, 10, "vib:2");
        for (int i = 0; i < 8; ++i) { put (12 + i * 0.5, 0.5, 6, i % 4 == 3 ? 3 : 0, i == 6 ? "" : "pm", 95); if (i % 4 == 0) put (12 + i * 0.5, 0.5, 5, 2, "pm", 95); }
        put (16, 1, 6, 12, "harm:1"); put (17, 1, 3, 5, "harm:4"); put (18, 1, 3, 5, "gr:-2,3,0,0"); put (19, 1, 3, 7, "gr:-2,1,0,0 ac:1");
        for (int k = 0; k < 6; ++k) { static constexpr int e[] { 0, 0, 1, 2, 2, 0 }; put (20, 2, k + 1, e[k], "str:4 lr"); put (22, 2, k + 1, e[k], "str:-2 lr"); }
        put (24, 1, 4, 5, "tp:32"); put (25, 1, 4, 5, "tr:2,16"); put (26, 0.5, 5, 7, "gh"); put (26.5, 0.5, 5, 7, "", 79, true); put (27, 0.5, 5, 7, "st"); put (27.5, 0.5, 5, 7, "st ac:2");
        put (28, 1, 1, 12, "hand:1 pk:1"); put (29, 1, 6, 0, "hand:2 pk:-1"); put (30, 1, 1, 5, "hand:3 fade"); put (31, 1, 1, 7, "bar:0/0,30/-250,60/0");
        shot (s, how == 0 ? "score_techniques" : how == 1 ? "score_techniques_tab" : "score_techniques_staff");
    }
    if (snapshot)
    {
        BendEditor bend (Aerion::Score::Technique::fromText ("bend:0/0,20/200,35/200,50/0,60/0").bend, false, {});
        snapshot (bend, "score_bend");
        BendEditor whammy (Aerion::Score::Technique::fromText ("bar:0/0,30/-250,60/0").whammy, true, {});
        snapshot (whammy, "score_whammy");
    }

    //== Whole songs. Repeats move everything behind them, which Aerion does not do to audio.
    bool audioThere = false;
    for (auto* t : te::getAudioTracks (edit))
        for (auto* c : t->getClips()) audioThere = audioThere || dynamic_cast<te::MidiClip*> (c) == nullptr;
    if (audioThere)
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar * 4, 600);
        s.type ("home ctrl+right");
        const auto said = s.roll->getScore()->repeatBars (2);
        check ("bars with audio are not repeated", said.contains ("has audio there") && ! S::Form::of (edit), said);
    }
    else
    {
        const bool allBefore = settings != nullptr && settings->getBoolValue ("score.allTracks", false);
        if (settings != nullptr) settings->setValue ("score.allTracks", false);
        const auto chordsBefore = engine.getChords().size();
        Scene s (engine, project, "40 45 50 55 59 64", bar * 4, 760);
        for (int i = 0; i < 16; ++i) s.clip->getSequence().addNote (52 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
        auto& score = *s.roll->getScore();
        auto pitches = [&] { juce::StringArray out; std::vector<std::pair<double, int>> n; for (auto* x : s.clip->getSequence().getNotes()) n.push_back ({ x->getStartBeat().inBeats(), x->getNoteNumber() }); std::sort (n.begin(), n.end()); for (auto& x : n) out.add (juce::String (x.second)); return out.joinIntoString (" "); };
        auto pick = [&] (double at, int hidden = 0) { for (auto* x : s.clip->getSequence().getNotes()) if (std::abs (x->getStartBeat().inBeats() - at) < 0.01) { int i = -hidden; for (auto* y : s.clip->getSequence().getNotes()) if (y->getStartBeat() < x->getStartBeat()) ++i;
                                                 const auto p = score.getNoteBounds (i, true).getCentre(); score.mouseDown (s.at (p, p, false)); score.mouseUp (s.at (p, p, false)); } };
        s.type ("home ctrl+right shift+ctrl+right");                    // bars 2 and 3
        const auto problem = score.repeatBars (2);
        const auto twice = pitches();
        check ("two bars are repeated, and shown once", problem.isEmpty() && twice == "52 53 54 55 56 57 58 59 60 61 62 63 56 57 58 59 60 61 62 63 64 65 66 67" && score.getNumBars() == 4, problem + twice + ", " + juce::String (score.getNumBars()) + " bars");
        pick (4.0);
        s.type ("shift+up");
        check ("a change is made every time the bar is played", pitches() == juce::String (twice).replace (" 55 56 57", " 55 57 57").replace (" 63 56 57", " 63 57 57"), pitches());
        undo.undo();
        check ("and one Undo takes all of it back", pitches() == twice, pitches());
        s.type ("home ctrl+right ctrl+right");
        const auto ending = score.addEnding();
        check ("a second ending is a bar of its own", ending.isEmpty() && score.getNumBars() == 5 && pitches() == twice, ending + juce::String (score.getNumBars()) + " bars, " + pitches());
        pick (16.0, 4);
        s.type ("shift+up");
        const auto second = pitches();
        check ("and changes alone", second == juce::String (twice).replace (" 59 60 61 62 63 64", " 59 61 61 62 63 64"), second);
        s.type ("home");
        score.nameSection ("Verse");
        score.writeLyrics ("Hel-lo from the first bar, and on it goes a-gain with an-oth-er verse to sing all");
        const auto words = score.getLyrics();
        check ("lyrics go to the notes, one syllable each", words.startsWith ("Hel-lo from the first bar, and on") && words.endsWith ("verse to sing all"), words);
        s.type ("ctrl+right");
        score.setFeel (8, true);
        check ("triplet feel is the song's", S::feelAt (S::feelsOf (edit), 3.0) == 8, edit.state[IDs::scoreFeel].toString());
        undo.undo();
        check ("and can be undone", S::feelsOf (edit).empty(), "straight");
        undo.redo();
        const double b4 = beat * 4.0;
        engine.addChord (0.0, b4, "Em"); engine.addChord (b4, 2 * b4, "Cadd9"); engine.addChord (2 * b4, 3 * b4, "B7/F#");
        shot (s, "score_song");

        // Files, and back.
        for (auto* kind : { "pdf", "musicxml", "tab", "mid" })
        {
            const auto f = scratch.getChildFile (juce::String ("Song.") + kind);
            const bool wrote = score.writeFile (f);
            juce::String told = juce::String (f.getSize()) + " bytes";
            bool same = juce::String (kind) == "pdf";
            if (! same)
            {
                const int had = te::getAudioTracks (edit).size();
                if (engine.importMidiFile (f, nullptr, 0.0) != nullptr)
                {
                    auto pitchesOf = [&] (te::AudioTrack* t) { juce::StringArray p; for (auto& n : notesOf (t, false)) p.add (n.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf ("/", false, false)); p.sort (true); return p; };
                    same = te::getAudioTracks (edit).size() == had + 1 && pitchesOf (te::getAudioTracks (edit).getLast()) == pitchesOf (s.track);
                    told << ", " << te::getAudioTracks (edit).getLast()->getName() << ": " << pitchesOf (te::getAudioTracks (edit).getLast()).size() << " of " << pitchesOf (s.track).size() << " notes";
                    undo.undo();
                }
            }
            check (juce::String ("saved as .") + kind + (juce::String (kind) == "pdf" ? "" : " and read back"), wrote && same, told);
        }
        check ("saving changes nothing", pitches() == second, pitches());

        // Written again behind the end, everything on one step.
        s.type ("end");
        const int notes = s.clip->getSequence().getNumNotes();
        s.type ("ctrl+right");
        const auto chordShapes = S::findShapes (*Aerion::AI::Analysis::parseChord ("G"), { 40, 45, 50, 55, 59, 64 });
        score.writeChord (chordShapes.front());
        check ("a chord is written from its diagram", s.clip->getSequence().getNumNotes() == notes + 6 && s.tab().endsWith ("6:3 5:2 4:0 3:0 2:0 1:3"), chordShapes.front().toText() + " -> " + s.tab().getLastCharacters (30));
        undo.undo();
        check ("with one Undo", s.clip->getSequence().getNumNotes() == notes, juce::String (s.clip->getSequence().getNumNotes()) + " notes");

        // All tracks.
        auto* bass = engine.addMidiTrack();
        bass->setName ("Bass");
        bass->state.setProperty (IDs::scoreTuning, "28 33 38 43", nullptr);
        te::MidiClip::Ptr low = bass->insertMIDIClip ({ te::TimePosition(), s.clip->getPosition().getEnd() }, nullptr);
        for (int i = 0; i < 12; ++i) low->getSequence().addNote (28 + i, te::BeatPosition::fromBeats (i * 2), te::BeatDuration::fromBeats (2), 90, 0, nullptr);
        auto* kit = engine.addMidiTrack();
        kit->setName ("Kit");
        kit->state.setProperty (IDs::scoreTuning, "drums", nullptr);
        te::MidiClip::Ptr hits = kit->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (b4 * 2) }, nullptr);
        for (int i = 0; i < 16; ++i) hits->getSequence().addNote (i % 4 == 2 ? 38 : i % 4 == 0 ? 36 : 42, te::BeatPosition::fromBeats (i * 0.5), te::BeatDuration::fromBeats (0.5), 90, 0, nullptr);
        score.setAllTracks (true);
        check ("all tracks are in one score", score.getNumParts() >= 3 && score.getNumBars() >= 5, juce::String (score.getNumParts()) + " parts");
        shot (s, "score_all_tracks");
        te::MidiClip* opened = nullptr;
        s.roll->onOpenClip = [&] (te::MidiClip& c) { opened = &c; };
        const auto place = score.getNoteBounds (0, true).getCentre().translated (0, 0);
        for (int y = place.y; y < 740 && opened == nullptr; y += 12)
        {
            score.mouseDown (s.at ({ place.x, y }, { place.x, y }, false));
            score.mouseUp (s.at ({ place.x, y }, { place.x, y }, false));
            pumpMessages (15);
        }
        check ("a click on another part opens its clip", opened == low.get() || opened == hits.get(), opened != nullptr ? opened->getName() : juce::String ("nothing"));
        if (opened != nullptr)
        {
            juce::Component host;
            PianoRollEditor roll (*opened, edit, project, engine);
            host.setBounds (0, 0, 1100, 760); roll.setBounds (0, 0, 1100, 760);
            host.addAndMakeVisible (roll);
            roll.showScore (true, false);
            roll.setBounds (0, 0, 1100, 761);
            check ("where the click was", roll.getScore()->getNumParts() == score.getNumParts(), juce::String (roll.getScore()->getNumParts()) + " parts");
            if (snapshot) snapshot (roll, "score_other_part");
        }
        s.type ("0");                                                    // typing still works among the others
        score.setAllTracks (false);
        if (snapshot)
        {
            ChordFinder finder ({ 40, 45, 50, 55, 59, 64 }, *Aerion::AI::Analysis::parseChord ("Am7"));
            snapshot (finder, "score_chord_finder");
        }
        low = nullptr; hits = nullptr;
        engine.deleteTrack (bass); engine.deleteTrack (kit);
        const auto chords = engine.getChords();
        for (size_t i = 0; i < chords.size(); ++i) if (chords.size() > chordsBefore) chords[i]->removeFromParent();
        if (auto* mt = edit.getMarkerTrack())
            for (auto* c : juce::Array<te::Clip*> (mt->getClips())) if (c->getName() == "Verse") c->removeFromParent();
        edit.state.removeProperty (IDs::scoreForm, nullptr);
        edit.state.removeProperty (IDs::scoreFeel, nullptr);
        if (settings != nullptr) settings->setValue ("score.allTracks", allBefore);
    }

    if (! audioThere)
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar * 4, 600);
        for (int i = 0; i < 16; ++i) s.clip->getSequence().addNote (52 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
        auto& score = *s.roll->getScore();
        s.type ("home ctrl+right ctrl+right");
        const auto refused = score.toggleJump (5);
        s.type ("home ctrl+right");
        auto said = score.toggleSign (S::Form::segno) + score.toggleJump (12);
        s.type ("ctrl+right ctrl+right");
        said << score.toggleSign (0);
        s.type ("home ctrl+right ctrl+right");
        said << score.toggleJump (5);
        const auto form = S::Form::of (edit);
        const auto order = form ? form->order() : std::vector<int>();
        juce::String text; for (int b : order) text << b << " ";
        check ("Dal Segno al Coda is played, and shown once", refused.isNotEmpty() && said.isEmpty() && order == std::vector<int> { 0, 1, 2, 1, 3 } && s.clip->getSequence().getNumNotes() == 20 && score.getNumBars() == 4, text + said);
        score.updatePlayhead (beat * 13.5, true);
        shot (s, "score_segno");
        edit.state.removeProperty (IDs::scoreForm, nullptr);
    }

    //== Practising
    {
        const int neckBefore = settings != nullptr ? settings->getIntValue ("score.neck", 0) : 0;
        const auto scaleBefore = settings != nullptr ? settings->getValue ("score.scale") : juce::String();
        const auto keyBefore = engine.getProjectKey();
        auto& transport = edit.getTransport();
        const auto loopBefore = transport.getLoopRange();
        const bool loopedBefore = engine.isLooping();
        Scene s (engine, project, "40 45 50 55 59 64", bar * 4, 600);
        const int riff[] { 57, 60, 62, 64, 67, 69, 67, 64, 62, 60, 57, 55, 57, 60, 62, 57 };
        for (int i = 0; i < 16; ++i) s.clip->getSequence().addNote (riff[i], te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
        auto& score = *s.roll->getScore();
        score.showNeck (1);
        s.type ("home");
        auto marks = [&] { juce::String t; for (auto& m : score.getNeck()->getMarks()) t << m.string << ":" << m.pitch << " "; return t.trim(); };
        score.updatePlayhead (beat * 1.5, true);
        check ("the fretboard shows what sounds", marks().endsWith (":60") && ! marks().contains (" "), marks());
        score.updatePlayhead (0.0, false);
        const int before = s.clip->getSequence().getNumNotes();
        const auto place = score.getNeck()->boundsOf (0, 45).getCentre().toInt();
        auto click = [&] { score.getNeck()->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), place.toFloat(), juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, score.getNeck(), score.getNeck(), juce::Time::getCurrentTime(), place.toFloat(), juce::Time::getCurrentTime(), 1, false)); };
        click();
        const auto added = s.tab().upToFirstOccurrenceOf ("  ", false, false);
        const int with = s.clip->getSequence().getNumNotes();
        click();
        check ("a click on it writes a note, another takes it away", with == before + 1 && s.clip->getSequence().getNumNotes() == before && added.contains ("6:5"), added);

        const auto found = score.findScalesHere();
        const auto first = found.empty() ? S::RootedScale() : found.front().scale;
        check ("the riff's scale is found", first.root == 9 && juce::String (S::namedScales()[(size_t) juce::jmax (0, first.scale)].id) == "minorPentatonic", first.toText());
        score.showScale (first);
        shot (s, "score_fretboard");
        score.showNeck (2);
        score.updatePlayhead (beat * 5.5, true);
        shot (s, "score_keyboard");
        score.updatePlayhead (0.0, false);
        score.setKeyTo (first);
        const auto key = engine.getProjectKey();
        undo.undo();
        check ("it becomes the song's key, with one Undo", key.root == 9 && key.contains (0) && ! key.contains (11) && engine.getProjectKey() == keyBefore, AudioEngineManager::getKeyName (key));

        engine.setPracticeSpeed (80);
        const auto why = score.startTrainer ({ 60, 100, 10, 1 });
        const auto loop = transport.getLoopRange();
        const bool set = engine.getPracticeSpeed() == 60 && engine.isLooping() && std::abs (loop.getLength().inSeconds() - bar * 4) < 0.01;
        score.updatePlayhead (0.0, true);
        shot (s, "score_practice_speed");
        engine.stopSpeedTrainer();
        engine.stop();
        check ("the trainer loops the clip, and puts the loop and speed back", why.isEmpty() && set && engine.getPracticeSpeed() == 80 && engine.isLooping() == loopedBefore && transport.getLoopRange() == loopBefore, why + juce::String (loop.getLength().inSeconds()) + " s");
        engine.setPracticeSpeed (100);
        if (snapshot)
        {
            ScalePanel scales (found, first, "this clip");
            snapshot (scales, "score_scales");
            PracticePanel practice (engine, "Bars 5 to 8");
            snapshot (practice, "score_trainer");
        }
        score.showScale ({});
        score.showNeck (0);
        if (settings != nullptr) { settings->setValue ("score.neck", neckBefore); settings->setValue ("score.scale", scaleBefore); }
    }

    //== A played part, loose in time, with everything on it
    {
        Scene s (engine, project, "40 45 50 55 59 64", bar * 8, 760);
        juce::Random rng (3);
        auto play = [&] (int pitch, double at, double length) { s.clip->getSequence().addNote (pitch, te::BeatPosition::fromBeats (juce::jmax (0.0, at + rng.nextDouble() * 0.05 - 0.02)), te::BeatDuration::fromBeats (length * (0.85 + rng.nextDouble() * 0.1)), 90, 0, nullptr); };
        for (int b = 0; b < 8; ++b)
        {
            const double at = b * 4.0;
            if (b % 4 == 0) for (int p : { 40, 47, 52, 56, 59, 64 }) play (p, at, 2.0);
            else if (b % 4 == 1) for (int i = 0; i < 8; ++i) play (57 + (i * 5) % 12, at + i * 0.5, 0.5);
            else if (b % 4 == 2) for (int i = 0; i < 12; ++i) play (64 + (i * 2) % 9, at + i / 3.0, 1.0 / 3.0);
            else for (int i = 0; i < 16; ++i) play (52 + (i * 7) % 15, at + i * 0.25, 0.25);
            if (b % 4 == 0) { play (68, at + 2.0, 1.5); play (70, at + 3.5, 0.5); }
        }
        const auto before = s.lengths();
        shot (s, "score_played");
        check ("showing notes never changes them", s.lengths() == before, juce::String (s.clip->getSequence().getNumNotes()) + " notes");
        s.track->state.setProperty (IDs::scoreView, "tab", nullptr);
        shot (s, "score_tab_only");
        s.track->state.setProperty (IDs::scoreTuning, "none", nullptr);
        shot (s, "score_notation_only");
        s.roll->getScore()->updatePlayhead (beat * 5.5, true);
        shot (s, "score_playhead");
        s.track->state.setProperty (IDs::scoreClef, "grand", nullptr);
        shot (s, "score_grand");
    }

    //== Another clip on the same track, and any keys in any order
    {
        const bool allBefore = settings != nullptr && settings->getBoolValue ("score.allTracks", false);
        if (settings != nullptr) settings->setValue ("score.allTracks", false);
        {
            Scene s (engine, project, "40 45 50 55 59 64", bar * 2, 600);
            s.type ("home 1 2");
            const auto twelve = s.tab();
            undo.undo();
            check ("a fret of two digits is one step to undo", twelve.endsWith (":12") && s.clip->getSequence().getNumNotes() == 0, twelve + ", then " + juce::String (s.clip->getSequence().getNumNotes()) + " notes");

            for (int i = 0; i < 8; ++i) s.clip->getSequence().addNote (52 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
            te::MidiClip::Ptr next = s.track->insertMIDIClip ({ te::TimePosition::fromSeconds (bar * 2), te::TimePosition::fromSeconds (bar * 4) }, nullptr);
            for (int i = 0; i < 8; ++i) next->getSequence().addNote (60 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 90, 0, nullptr);
            auto textOf = [] (te::MidiClip& c)
            {
                juce::StringArray out;
                for (auto* n : c.getSequence().getNotes()) out.add (n->state.toXmlString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));
                out.sort (false);
                return juce::String (c.getPosition().getEnd().inSeconds(), 4) + out.joinIntoString ("");
            };
            auto& score = *s.roll->getScore();
            score.setAllTracks (true);
            const auto nextBefore = textOf (*next), ownBefore = textOf (*s.clip);
            s.type ("home ctrl+right ctrl+right 5 7 + - . h v p shift+up alt+up l insert ctrl+right 3");
            check ("typing leaves the track's next clip alone", textOf (*next) == nextBefore && textOf (*s.clip) == ownBefore, juce::String (next->getSequence().getNumNotes()) + " notes there");

            // Everything on the keyboard, in any order: nothing breaks, and Undo leads all the way back.
            const auto keys = juce::StringArray::fromTokens ("left right up down home end ctrl+left ctrl+right shift+left shift+right shift+up shift+down alt+up alt+down ctrl+up ctrl+down"
                                                             " 0 1 2 3 5 7 9 + - . / l a c e g h s v p b x t i o insert delete shift+delete return ctrl+1 ctrl+2", " ", {});
            for (const bool all : { false, true })
            {
                score.setAllTracks (all);
                undo.beginNewTransaction();
                juce::Random rng (all ? 21 : 20);
                juce::String wrong, last, earlier = textOf (*s.clip);
                int steps = 0;
                for (int i = 0; i < 700 && wrong.isEmpty(); ++i)
                {
                    const auto key = keys[rng.nextInt (keys.size())];
                    const auto before = textOf (*s.clip);
                    s.type (key);
                    const auto after = textOf (*s.clip);
                    const auto when = "after " + last + " " + key + " (" + juce::String (i) + ") ";
                    for (auto* n : s.clip->getSequence().getNotes())
                        if (n->getStartBeat().inBeats() < -1.0e-6 || n->getLengthBeats().inBeats() <= 0.0) wrong = when + "a note has no length or starts too early";
                    if (textOf (*next) != nextBefore) wrong = when + "the next clip changed";
                    if (after != before && wrong.isEmpty())
                    {
                        ++steps;
                        undo.undo();
                        const auto undone = textOf (*s.clip);
                        const bool twoDigits = last.containsOnly ("0123456789") && key.containsOnly ("0123456789") && undone == earlier;
                        if (undone != before && ! twoDigits) wrong = when + "Undo led to\n" + undone + "\ninstead of\n" + before;
                        undo.redo();
                        if (wrong.isEmpty() && textOf (*s.clip) != after) wrong = when + "Redo led elsewhere";
                    }
                    earlier = before;
                    last = key;
                }
                check (juce::String ("700 keys in any order") + (all ? ", all tracks shown" : ""), wrong.isEmpty() && steps > 50, wrong.isEmpty() ? juce::String (steps) + " changes, each undone and redone" : wrong);
            }
            score.setAllTracks (false);
            // Some keys open a small window, such as the bend editor.
            const int windows = juce::ModalComponentManager::getInstance()->getNumModalComponents();
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            check ("windows the keys opened close again", pumpMessagesUntil ([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }, 2000), juce::String (windows) + " open");

            // A narrow panel still says why nothing happened.
            auto yellow = [&]
            {
                const auto picture = s.roll->createComponentSnapshot (score.getBounds().withHeight (80));
                int n = 0;
                for (int y = 0; y < picture.getHeight(); ++y)
                    for (int x = 0; x < picture.getWidth(); ++x)
                        if (const auto c = picture.getPixelAt (x, y); c.getRed() > 140 && c.getGreen() > 110 && c.getBlue() < 110) ++n;
                return n;
            };
            for (const int width : { 640, 460, 790 })
            {
                s.roll->setBounds (0, 0, width, 500);
                pumpMessagesUntil ([&] { return yellow() == 0; }, 15000);   // what was said before goes after four seconds, later on a slow computer
                const int quiet = yellow();
                s.type ("ctrl+right ctrl+right ctrl+right 5");
                const int said = yellow();
                bool inside = true;
                for (auto* c : score.getChildren()) inside = inside && (! c->isVisible() || score.getLocalBounds().contains (c->getBounds()));
                shot (s, "score_narrow_" + juce::String (width));
                check ("every button and message fits in " + juce::String (width), said > quiet + 100 && inside, juce::String (quiet) + " -> " + juce::String (said) + " yellow pixels" + (inside ? "" : ", a button is cut off"));
            }
            next = nullptr;
        }
        if (settings != nullptr) settings->setValue ("score.allTracks", allBefore);
    }
    {
        // A clip in the middle of a beat, and a change to 3/4 inside it.
        auto& ts = edit.tempoSequence;
        Scene s (engine, project, {}, 1.0, 500);
        auto at = [&] (double b) { return ts.toTime (te::BeatPosition::fromBeats (b)); };
        engine.setTimeSigAtBeat (12.0, 3, 4);
        s.clip->setPosition ({ { at (9.5), at (24.5) } });
        s.roll->showScore (false, false);
        auto* note = s.clip->getSequence().addNote (60, te::BeatPosition::fromBeats (0.1), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        const auto lines = s.roll->getBeatLines();
        bool right = lines.size() > 8;
        juce::StringArray bars;
        for (auto& l : lines)
        {
            const auto song = ts.toBarsAndBeats (at (9.5 + l.clipBeat + 1.0e-4));
            right = right && song.bars + 1 == l.bar && (int) song.beats.inBeats() + 1 == l.beat;
            if (l.beat == 1) bars.add (juce::String (l.bar) + "@" + juce::String (l.clipBeat, 2));
        }
        check ("the Piano Roll counts the song's bars", right && lines.front().bar == 3 && lines.front().beat == 3 && bars[0] == "4@2.50" && bars[1] == "5@5.50", bars.joinIntoString (" "));
        shot (s, "roll_song_bars");
        const double step = s.roll->getSnapInterval();
        s.roll->performAction ("pianoRoll.selectAll");
        s.roll->performAction ("pianoRoll.quantize");
        const double line = 9.5 + note->getStartBeat().inBeats();
        check ("Q finds the song's lines", std::abs (line / step - std::round (line / step)) < 1.0e-6, juce::String (line, 3) + ", step " + juce::String (step, 3));
        engine.removeTimeSigAtIndex (engine.getNumTimeSigs() - 1);
    }
    if (settings != nullptr) settings->setValue ("pianoRoll.score", shownBefore);
    return failures;
}
