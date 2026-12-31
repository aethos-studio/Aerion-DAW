#pragma once
#include "../Views/PianoRoll.h"
#include "../Views/BendEditor.h"

/** The Score as a user works in it: typing, moving and undoing notes. Returns how
    many checks failed. Leaves the project as it was; `snapshot` is optional. */
inline int runScoreChecks (AudioEngineManager& engine, ProjectData& project, std::function<void (juce::Component&, const juce::String&)> snapshot, const juce::File& guitarPro = {})
{
    namespace te = tracktion;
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
                auto key = juce::KeyPress::createFromDescription (name);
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
                }
        }
        undo.undo();
        return 0;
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
    if (settings != nullptr) settings->setValue ("pianoRoll.score", shownBefore);
    return failures;
}
