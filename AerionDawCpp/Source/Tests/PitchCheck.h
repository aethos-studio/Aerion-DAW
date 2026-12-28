#pragma once
#include "../AI/ClipPitch.h"
#include "../Views/MacroEditor.h"

/** Edit > Macros: making a macro step by step. */
inline int runMacroChecks (std::function<void (juce::Component&, const juce::String&)> snapshot)
{
    AerionKeymap keymap;
    Aerion::MacroList told;
    MacroEditor editor ({}, keymap, [&] (const Aerion::MacroList& l) { told = l; }, [] (const Aerion::Macro&) { return juce::String(); }, [] {});
    editor.addMacro();
    for (auto* action : { "duplicate clip", "reverse clip", "zoom to project", "toggle mute" })
    {
        editor.setSearch (action);
        editor.addStep();
    }
    editor.moveStep (-1);
    editor.removeStep();
    editor.setSearch ("clip");
    const auto steps = told.empty() ? juce::String() : told[0].steps.joinIntoString (" ");
    const bool ok = steps == "clip.duplicate clip.reverse view.fitProject";
    std::cout << "  " << juce::String ("Macro editor builds a macro").paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << steps << ")" << std::endl;
    if (snapshot) snapshot (editor, "macro_editor");
    return ok ? 0 : 1;
}

/** The Pitch Editor on a sung line: dragging, splitting, correcting, undo.
    Returns how many checks failed; `snapshot` is optional. */
inline int runPitchChecks (AudioEngineManager& engine, std::function<void (juce::Component&, const juce::String&)> snapshot)
{
    namespace AI = Aerion::AI;
    namespace te = tracktion;
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };
    auto shot = [&] (juce::Component& c, const juce::String& name) { if (snapshot) snapshot (c, name); };

    const auto folder = juce::File::createTempFile ("pitch-check");
    folder.createDirectory();
    const auto file = folder.getChildFile ("Lead Vocal.wav");
    {
        const double sr = 44100.0, notes[] = { 57.2, 59.0, 60.7, 64.2, 62.1, 59.3, 57.0 };
        juce::AudioBuffer<float> b (1, (int) (sr * 5.6));
        b.clear();
        double phase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const int n = (int) ((t - 0.2) / 0.7);
            const double into = t - 0.2 - n * 0.7;
            if (t < 0.2 || n >= 7 || (n % 3 == 2 && into > 0.55)) continue;
            const double m = notes[n] - 0.8 * std::exp (-into * 30.0) + 0.3 * juce::jlimit (0.0, 1.0, into * 3.0) * std::sin (juce::MathConstants<double>::twoPi * 5.5 * into);
            phase += 440.0 * std::pow (2.0, (m - 69.0) / 12.0) / sr;
            double v = 0.0;
            for (int h = 1; h < 8; ++h) v += std::sin (juce::MathConstants<double>::twoPi * phase * h) / h;
            b.setSample (0, i, (float) (0.22 * v * juce::jmin (1.0, into * 12.0) * std::exp (-into * 1.2)));
        }
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (file.createOutputStream().release(), sr, 1, 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    AI::AnalysisCache cache (folder.getChildFile ("cache"));
    AI::InferenceService service;
    AI::ClipPitch pitch (service, cache);
    pitch.getEdit = [&] { return &engine.getEdit(); };

    auto* track = engine.importAudioFileAtPosition (file, 0.0);
    auto* clip = track != nullptr && track->getClips().size() > 0 ? dynamic_cast<te::WaveAudioClip*> (track->getClips().getFirst()) : nullptr;
    if (clip == nullptr) { check ("Pitch Editor", false, "no clip"); return failures; }
    {
        PitchEditor editor (*clip, engine, pitch);
        editor.onDetachRequested = [] {};
        editor.setBounds (0, 0, 1000, 420);
        pumpMessagesUntil ([&] { return editor.isReady(); }, 15000);
        pumpMessages (50);
        check ("Pitch Editor finds the notes", editor.getNotes().size() == 7, juce::String (editor.getNotes().size()) + " of 7");
        if (editor.getNotes().size() != 7) return failures;

        auto mouse = [&] (juce::Point<float> at, juce::Point<float> from, juce::ModifierKeys mods, bool moved)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, mods, juce::MouseInputSource::defaultPressure,
                                     juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &editor, &editor, now, from, now, 1, moved);
        };
        const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
        auto dragBy = [&] (juce::Point<float> from, juce::Point<float> by, juce::ModifierKeys mods)
        {
            editor.mouseDown (mouse (from, from, mods, false));
            for (int i = 1; i <= 4; ++i) editor.mouseDrag (mouse (from + by * (i / 4.0f), from, mods, true));
            editor.mouseUp (mouse (from + by, from, mods, true));
            pumpMessages (20);
        };

        const auto n3 = editor.getNoteBounds (3);
        dragBy (n3.getCentre(), { 0.0f, -2.0f * n3.getHeight() / 0.86f }, left);
        const float now = editor.getNotes()[3].pitch();
        check ("Drag a note up: lands on a semitone", std::abs (now - std::round (now)) < 0.001f && now > 65.4f && now < 66.6f, juce::String (now, 3));

        const double start = editor.getNotes()[4].newStart;
        dragBy (editor.getNoteBounds (4).getCentre(), { 30.0f, 0.0f }, left);
        check ("Drag a note later: its neighbour follows", editor.getNotes()[4].newStart > start + 0.05
                && std::abs (editor.getNotes()[3].newEnd - editor.getNotes()[4].newStart) < 1.0e-6, juce::String (editor.getNotes()[4].newStart - start, 3) + " s");

        const auto n0 = editor.getNoteBounds (0);
        dragBy (n0.getCentre(), {}, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
        check ("Alt-click splits a note", editor.getNotes().size() == 8, juce::String (editor.getNotes().size()) + " notes");
        engine.undo();
        pumpMessages (50);
        check ("Undo joins it again", editor.getNotes().size() == 7, juce::String (editor.getNotes().size()) + " notes");

        editor.keyPressed (juce::KeyPress ('A', juce::ModifierKeys::commandModifier, 0));
        editor.correctPitch (1.0f, 0.5f, PitchEditor::key);
        bool inKey = true;
        for (auto& n : editor.getNotes())
            inKey = inKey && std::abs (n.pitch() - std::round (n.pitch())) < 0.001f && engine.getKeyAt (0.0).contains ((int) std::lround (n.pitch()));
        check ("Correct Pitch puts every note in the key", inKey, "7 notes");
        pumpMessagesUntil ([&] { return ! pitch.isUpdating(); }, 15000);
        check ("The clip plays the corrected sound", clip->getSourceFileReference().getFile() != file, clip->getSourceFileReference().getFile().getFileName());

        editor.mouseDown (mouse (editor.getNoteBounds (4).getCentre(), editor.getNoteBounds (4).getCentre(), left, false));
        editor.mouseUp (mouse (editor.getNoteBounds (4).getCentre(), editor.getNoteBounds (4).getCentre(), left, false));
        editor.updatePlayhead (2.4, false);
        shot (editor, "pitch_editor");
    }
    pitch.getEdit = [] { return nullptr; };
    engine.getEdit().deleteTrack (track);
    folder.deleteRecursively();
    return failures;
}
