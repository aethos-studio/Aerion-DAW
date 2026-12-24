// MIDI file import: a .mid file becomes MIDI clips (one per file track with
// notes), notes in beats, one undo step; files Aerion cannot read are refused
// instead of becoming empty clips.

#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../ProjectData.h"

namespace
{
    namespace te = tracktion;

    /** A Standard MIDI File: a tempo track, then one track per entry of
        `tracks` (name, then notes as pitch / start beat / length in beats). */
    juce::File writeMidi (const std::vector<std::pair<juce::String, std::vector<std::array<double, 3>>>>& tracks)
    {
        constexpr int ppq = 480;
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (ppq);
        juce::MidiMessageSequence tempo;
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);   // 120 BPM
        tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
        mf.addTrack (tempo);
        for (const auto& [name, notes] : tracks)
        {
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0.0);
            for (const auto& n : notes)
            {
                seq.addEvent (juce::MidiMessage::noteOn (1, (int) n[0], (juce::uint8) 100), n[1] * ppq);
                seq.addEvent (juce::MidiMessage::noteOff (1, (int) n[0]), (n[1] + n[2]) * ppq);
            }
            seq.updateMatchedPairs();
            mf.addTrack (seq);
        }
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionImport", ".mid");
        juce::FileOutputStream out (f);
        mf.writeTo (out, 1);
        return f;
    }

    int numTracks (te::Edit& edit)  { return te::getAudioTracks (edit).size(); }
}

class MidiImportTests final : public juce::UnitTest
{
public:
    MidiImportTests() : juce::UnitTest ("MIDI import", "Aerion") {}

    void runTest() override
    {
        AudioEngineManager engine;
        engine.setTempo (120.0);
        auto& edit = engine.getEdit();
        auto& um = edit.getUndoManager();

        beginTest ("a .mid file becomes a MIDI clip on a new MIDI track, notes in beats, one undo step");
        {
            const auto file = writeMidi ({ { "Chords", { { 60, 0.0, 3.8 }, { 64, 0.0, 3.8 }, { 67, 0.0, 3.8 }, { 62, 4.0, 3.8 } } } });
            expect (AudioEngineManager::isMidiFile (file));
            expect (! engine.canReadAudioFile (file));
            const int before = numTracks (edit);
            um.beginNewTransaction();
            auto* clip = engine.importMidiFile (file, nullptr, 2.0);
            expect (clip != nullptr);
            expectEquals (numTracks (edit), before + 1);
            if (clip != nullptr)
            {
                expectWithinAbsoluteError (clip->getPosition().getStart().inSeconds(), 2.0, 1.0e-6);
                expectWithinAbsoluteError (clip->getPosition().getLength().inSeconds(), 4.0, 1.0e-6);   // two bars at 120
                expectEquals (clip->getSequence().getNotes().size(), 4);
                if (clip->getSequence().getNotes().size() == 4)
                    expectWithinAbsoluteError (clip->getSequence().getNotes()[3]->getStartBeat().inBeats(), 4.0, 1.0e-6);
                auto* track = dynamic_cast<te::AudioTrack*> (clip->getTrack());
                expect (track != nullptr && (bool) track->state.getProperty (IDs::isMidiTrack, false));
                expectEquals (clip->getName(), file.getFileNameWithoutExtension());
            }
            expectEquals (um.getUndoDescription(), juce::String ("Import MIDI File"));
            um.undo();
            expectEquals (numTracks (edit), before);
            file.deleteFile();
        }

        beginTest ("the first clip goes on a MIDI target track; an audio target gets a new MIDI track below");
        {
            const auto file = writeMidi ({ { "Lead", { { 72, 0.0, 1.0 } } } });
            auto* midiTrack = engine.addMidiTrack();
            const int before = numTracks (edit);
            auto* clip = engine.importMidiFile (file, midiTrack, 0.0);
            expect (clip != nullptr && clip->getTrack() == midiTrack);
            expectEquals (numTracks (edit), before);

            auto* audioTrack = engine.addAudioTrack();
            clip = engine.importMidiFile (file, audioTrack, 0.0);
            expect (clip != nullptr && clip->getTrack() != audioTrack);
            expectEquals (numTracks (edit), before + 2);
            file.deleteFile();
        }

        beginTest ("a file with several tracks makes one MIDI track each, named after the file's tracks");
        {
            const auto file = writeMidi ({ { "Bass", { { 36, 0.0, 2.0 } } }, { "Keys", { { 60, 0.0, 2.0 }, { 64, 0.0, 2.0 } } } });
            const int before = numTracks (edit);
            auto* clip = engine.importMidiFile (file, nullptr, 0.0);
            expect (clip != nullptr);
            expectEquals (numTracks (edit), before + 2);
            const auto tracks = te::getAudioTracks (edit);
            if (tracks.size() == before + 2)
            {
                expectEquals (tracks[before]->getName(), juce::String ("Bass"));
                expectEquals (tracks[before + 1]->getName(), juce::String ("Keys"));
            }
            file.deleteFile();
        }

        beginTest ("a MIDI file without notes and a file that is not audio import nothing");
        {
            const auto empty = writeMidi ({});
            const int before = numTracks (edit);
            expect (engine.importMidiFile (empty, nullptr, 0.0) == nullptr);
            empty.deleteFile();

            auto fake = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionNotAudio", ".wav");
            fake.replaceWithText ("not audio");
            expect (! engine.canReadAudioFile (fake));
            expect (engine.importAudioFileAtPosition (fake, 0.0) == nullptr);
            if (auto* t = engine.addAudioTrack())
                expect (engine.insertAudioClipOnTrack (t, fake, 0.0) == nullptr);
            expectEquals (numTracks (edit), before + 1);   // only the track added here
            fake.deleteFile();
        }
    }
};

static MidiImportTests midiImportTests;
