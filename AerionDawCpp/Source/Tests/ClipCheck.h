#pragma once

#include "MessagePump.h"

/** Capture MIDI and Join Clips, which need the message loop. Returns how many
    checks failed. Leaves the project as it was. */
inline int runClipChecks (AudioEngineManager& engine)
{
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };
    using Clips = juce::Array<tracktion::Clip*>;
    auto secs = [] (double s) { return tracktion::TimePosition::fromSeconds (s); };
    auto& edit = engine.getEdit();
    auto& undo = edit.getUndoManager();
    const double playheadBefore = engine.getTransportPosition();

    //== Capture MIDI
    {
        auto& dm = engine.getEngine().getDeviceManager();
        const juce::String name ("Aerion check keys");
        dm.createVirtualMidiDevice (name);
        std::shared_ptr<tracktion::MidiInputDevice> keys;
        pumpMessagesUntil ([&]   // Tracktion adds it on a timer
        {
            for (auto& d : dm.getMidiInDevices())
                if (d->getName() == name) keys = d;
            return keys != nullptr;
        }, 5000);
        check ("Capture MIDI: a keyboard to play", keys != nullptr, name);
        if (keys != nullptr)
        {
            keys->setEnabled (true);
            dm.dispatchPendingUpdates();
            auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            auto* other = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            edit.getTransport().ensureContextAllocated();
            engine.setTransportPosition (8.0);
            auto play = [&] (int note)
            {
                keys->handleIncomingMidiMessage (juce::MidiMessage::noteOn (1, note, 0.8f), {});
                juce::Thread::sleep (60);
                keys->handleIncomingMidiMessage (juce::MidiMessage::noteOff (1, note), {});
            };
            Clips got;
            check ("Capture MIDI: nothing played, no clip", engine.captureMidi (track, got).isNotEmpty() && got.isEmpty(), "says so");
            // Tracktion times MIDI anew at the first audio block, and drops what was played before it.
            // Without an audio device no block comes, and nothing changes.
            pumpMessagesUntil ([&] { return keys->getAdjustSecs() != 0.0; }, 2000);
            play (60); play (64);
            const auto problem = engine.captureMidi (track, got);
            auto* clip = got.isEmpty() ? nullptr : dynamic_cast<tracktion::MidiClip*> (got[0]);
            const bool there = clip != nullptr && clip->getClipTrack() == track && clip->getSequence().getNumNotes() == 2;
            const double first = there ? clip->getSequence().getNote (0)->getEditStartTime (*clip).inSeconds() : -1.0;
            check ("Capture MIDI: the notes, at the playhead", there && std::abs (first - 8.0) < 0.01 && std::abs (clip->getPosition().getStart().inSeconds() - 8.0) < 0.001,
                   problem + " first note at " + juce::String (first, 3) + " s");
            undo.undo();
            check ("Capture MIDI: one Undo", track->getClips().isEmpty(), juce::String (track->getClips().size()) + " clips");

            engine.setTrackArmed (other, true);
            play (67);
            engine.captureMidi (track, got);
            check ("Capture MIDI: the armed track comes first", got.size() == 1 && got[0]->getTrack() == other, juce::String (got.size()) + " clips");
            check ("Capture MIDI: only once", engine.captureMidi (track, got).isNotEmpty(), "the notes were taken");
            engine.setTrackArmed (other, false);

            // The computer's keyboard goes the same way, without a device of its own.
            const auto inputs = engine.getMidiInputDeviceNames();
            engine.playKey (track, 72, 0.5f);
            juce::Thread::sleep (60);
            engine.releaseKey (72);
            engine.captureMidi (track, got);
            auto* typed = got.isEmpty() ? nullptr : dynamic_cast<tracktion::MidiClip*> (got[0]);
            check ("Computer keyboard: Capture MIDI has the note", typed != nullptr && typed->getSequence().getNumNotes() == 1 && typed->getSequence().getNote (0)->getNoteNumber() == 72,
                   juce::String (got.size()) + " clips");
            check ("Computer keyboard: the inputs stay as they were", inputs == engine.getMidiInputDeviceNames(), inputs.joinIntoString (", "));
            engine.deleteTrack (track); engine.deleteTrack (other);
            if (auto* v = dynamic_cast<tracktion::VirtualMidiInputDevice*> (keys.get()))
                dm.deleteVirtualMidiDevice (*v);
            keys.reset();
            dm.dispatchPendingUpdates();
        }
    }

    //== Join Clips
    const juce::TemporaryFile temp;
    const auto folder = temp.getFile();
    folder.createDirectory();
    auto tone = [&] (const char* name, float level)
    {
        const auto file = folder.getChildFile (name);
        juce::AudioBuffer<float> b (1, 48000);
        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, level * (float) std::sin (0.05 * i));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (file.createOutputStream().release(), 48000.0, 1, 24, {}, 0));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    };
    auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addAudioTrack());
    engine.setTrackVolumeDb (track, -30.0f);
    auto* a = engine.insertAudioClipOnTrack (track, tone ("Quiet.wav", 0.25f), 1.0);
    auto* b = engine.insertAudioClipOnTrack (track, tone ("Loud.wav", 0.5f), 3.0);
    auto* c = engine.insertAudioClipOnTrack (track, tone ("Not selected.wav", 0.9f), 2.0);
    auto midi = [&] (double from, int note)
    {
        auto m = track->insertMIDIClip (juce::String (note), { secs (from), secs (from + 1.0) }, nullptr);
        m->getSequence().addNote (note, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        return m.get();
    };
    auto* m1 = midi (6.0, 60);
    auto* m2 = midi (8.0, 62);
    check ("Join Clips: two of a kind on one track", engine.canJoinClips ({ a, b }) && engine.canJoinClips ({ m1, m2 }) && ! engine.canJoinClips ({ a, m1 }) && ! engine.canJoinClips ({ a }), "");

    Clips made;
    juce::String problem;
    bool finished = false;
    auto done = [&] (const Clips& clips, const juce::String& why) { made = clips; problem = why; finished = true; };

    engine.joinClips ({ m1, m2 }, folder, done);
    {
        auto* m = made.isEmpty() ? nullptr : dynamic_cast<tracktion::MidiClip*> (made[0]);
        const bool right = m != nullptr && m->getSequence().getNumNotes() == 2 && std::abs (m->getSequence().getNote (1)->getEditStartTime (*m).inSeconds() - 8.0) < 0.001
                            && std::abs (m->getPosition().getEnd().inSeconds() - 9.0) < 0.001;
        check ("Join Clips: MIDI, notes stay in place", finished && right && track->getClips().size() == 4, problem);
    }
    undo.undo();
    check ("Join Clips: one Undo brings them back", track->getClips().size() == 5, juce::String (track->getClips().size()) + " clips");

    finished = false; made.clear();
    engine.joinClips ({ b, a }, folder, done);
    const bool wrote = pumpMessagesUntil ([&] { return finished; }, 30000);
    {
        auto* w = made.isEmpty() ? nullptr : dynamic_cast<tracktion::WaveAudioClip*> (made[0]);
        juce::String levels;
        bool right = false;
        if (w != nullptr)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (w->getOriginalFile()) })
            {
                juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
                auto peak = [&] (double at) { return at + 0.4 > reader->lengthInSamples / reader->sampleRate ? -1.0f : audio.getMagnitude ((int) (at * reader->sampleRate), (int) (0.4 * reader->sampleRate)); };
                const float quiet = peak (0.3), gap = peak (1.3), loud = peak (2.3);
                levels << quiet << ", " << gap << ", " << loud << ", " << (int) reader->numChannels << " channel, " << reader->sampleRate << " Hz";
                right = std::abs (quiet - 0.25f) < 0.01f && gap >= 0.0f && gap < 0.001f && std::abs (loud - 0.5f) < 0.01f && reader->numChannels == 1 && reader->sampleRate == 48000.0;
            }
            right = right && std::abs (w->getPosition().getStart().inSeconds() - 1.0) < 0.001 && std::abs (w->getPosition().getEnd().inSeconds() - 4.0) < 0.01 && w->getName() == "Quiet";
        }
        check ("Join Clips: audio as before the fader, only those", wrote && right, problem + levels);
        const auto file = w != nullptr ? w->getOriginalFile() : juce::File();
        undo.undo();
        check ("Join Clips: Undo; every file is kept", track->getClips().size() == 5 && file.existsAsFile() && folder.getChildFile ("Loud.wav").existsAsFile(), juce::String (track->getClips().size()) + " clips");
    }

    // Edited while the file is being written: left alone, and no file stays behind.
    Clips again;
    for (auto* clip : track->getClips())
        if (clip->getName() == "Quiet" || clip->getName() == "Loud") again.add (clip);
    const int files = folder.getNumberOfChildFiles (juce::File::findFiles, "*.wav");
    finished = false; made.clear(); problem.clear();
    engine.joinClips (again, folder, done);
    if (! again.isEmpty()) again[0]->setStart (secs (1.25), false, true);
    pumpMessagesUntil ([&] { return finished; }, 30000);
    check ("Join Clips: clips edited meanwhile are left alone", finished && made.isEmpty() && problem.isNotEmpty() && track->getClips().size() == 5
             && folder.getNumberOfChildFiles (juce::File::findFiles, "*.wav") == files, problem);

    juce::ignoreUnused (c);
    engine.deleteTrack (track);
    engine.setTransportPosition (playheadBefore);
    undo.clearUndoHistory();
    folder.deleteRecursively();
    return failures;
}
