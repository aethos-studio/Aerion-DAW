// Scales, key changes along the song, and keeping both across undo and reload.

#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../ProjectData.h"

class ScaleTests final : public juce::UnitTest
{
public:
    ScaleTests() : juce::UnitTest ("Keys and scales", "Aerion") {}

    void runTest() override
    {
        namespace S = Aerion::Scales;
        using Key = S::Key;

        beginTest ("scales: notes, nearest note, steps, saved text");
        {
            const auto dDorian = Key::of (2, S::find ("dorian"));
            for (int n = 0; n < 128; ++n)
                expect (dDorian.contains (n) == Key (0, false).contains (n), "D dorian has C major's notes");
            expect (dDorian.minor && ! Key::of (0, S::find ("mixolydian")).minor && Key::of (0, S::find ("blues")).minor);

            const Key c (0, false);
            expectEquals (c.nearest (61), 60, "ties go down");
            expectEquals (c.nearest (66), 65);
            expectEquals (c.nearest (64), 64);
            expectEquals (Key::of (0, S::find ("majorPentatonic")).nearest (65), 64);
            expectEquals (Key::of (0, S::find ("majorPentatonic")).nearest (71), 72);
            expectEquals (c.step (64, 1), 65);
            expectEquals (c.step (61, -1), 60);
            expectEquals (c.step (127, 1), 127);

            for (int s = 0; s < S::count; ++s)
            {
                expect ((S::all[s].notes & 1) != 0 && S::find (S::all[s].id) == s, S::all[s].id);
                for (int r = 0; r < 12; ++r)
                    expect (Key::fromText (Key::of (r, s).toText()) == std::optional (Key::of (r, s)));
                for (int n = 0; n < 128; ++n)
                    expect (Key::of (5, s).contains (Key::of (5, s).nearest (n)));
            }
            for (auto* text : { "", "dorian", "12 dorian", "3 nonsense", "-1 major", "x major" })
                expect (! Key::fromText (text), text);
        }

        AudioEngineManager engine;
        engine.setTempo (120.0);
        auto list = [] (const AudioEngineManager& e)
        {
            juce::StringArray out;
            for (const auto& k : e.getKeyChanges())
                out.add (AudioEngineManager::getShortKeyName (k.key) + "@" + juce::String (k.beat, 1));
            return out.joinIntoString (" ");
        };

        beginTest ("key changes: add, edit, move, remove, set for a range; one undo each");
        {
            const auto undoGives = [&] (const juce::String& s) { engine.undo(); expectEquals (list (engine), s); engine.redo(); };
            expectEquals (list (engine), juce::String ("C@0.0"));
            engine.addKeyChange (16.0, { 9, true });
            expectEquals (list (engine), juce::String ("C@0.0 Am@16.0"));
            undoGives ("C@0.0");
            engine.addKeyChange (32.0, Key::of (2, S::find ("blues")));
            expectEquals (list (engine), juce::String ("C@0.0 Am@16.0 D blues@32.0"));
            undoGives ("C@0.0 Am@16.0");
            engine.addKeyChange (16.0, { 7, false });   // the same place: that key changes
            expectEquals (list (engine), juce::String ("C@0.0 G@16.0 D blues@32.0"));
            undoGives ("C@0.0 Am@16.0 D blues@32.0");
            engine.setKeyAtIndex (2, { 4, true });      // Tracktion's own scale again: ours goes
            expectEquals (list (engine), juce::String ("C@0.0 G@16.0 Em@32.0"));
            undoGives ("C@0.0 G@16.0 D blues@32.0");

            expect (engine.getKeyAt (7.9) == Key (0, false) && engine.getKeyAt (8.0) == Key (7, false) && engine.getKeyAt (99.0) == Key (4, true));

            engine.getUndoManager().beginNewTransaction ("Move");
            engine.moveKeyChange (1, 20.0);
            engine.moveKeyChange (1, 24.0);
            engine.moveKeyChange (1, 40.0);             // not past the next one
            engine.moveKeyChange (0, 8.0);              // the first key starts the song
            expectEquals (list (engine), juce::String ("C@0.0 G@24.0 Em@32.0"));
            undoGives ("C@0.0 G@16.0 Em@32.0");

            engine.setKeyForRange (10.0, 14.0, { 1, true });   // beats 20 to 28
            expectEquals (list (engine), juce::String ("C@0.0 C#m@20.0 G@28.0 Em@32.0"));
            undoGives ("C@0.0 G@24.0 Em@32.0");
            engine.setKeyForRange (0.0, 18.0, { 5, false });
            expectEquals (list (engine), juce::String ("F@0.0 Em@36.0"));
            undoGives ("C@0.0 C#m@20.0 G@28.0 Em@32.0");

            engine.removeKeyChange (0);
            engine.removeKeyChange (1);
            expectEquals (list (engine), juce::String ("F@0.0"));
            undoGives ("F@0.0 Em@36.0");
        }

        beginTest ("a change of key leaves clips as they are, stays on its bar, and survives saving");
        {
            auto* track = engine.addAudioTrack();
            const auto file = juce::File::createTempFile (".wav");
            {
                juce::WavAudioFormat format;
                if (std::unique_ptr<juce::AudioFormatWriter> writer { format.createWriterFor (new juce::FileOutputStream (file), 44100.0, 1, 16, {}, 0) })
                {
                    juce::AudioBuffer<float> silence (1, 44100);
                    silence.clear();
                    writer->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples());
                }
            }
            engine.insertAudioClipOnTrack (track, file, 0.0);
            auto* clip = track->getClips().isEmpty() ? nullptr : dynamic_cast<tracktion::WaveAudioClip*> (track->getClips().getFirst());
            expect (clip != nullptr);
            if (clip != nullptr)
            {
                const float before = clip->getPitchChange();
                expect (! clip->getAutoPitch());
                engine.setKeyAtIndex (0, { 11, true });
                expectEquals (clip->getPitchChange(), before);
            }

            engine.addKeyChange (8.0, Key::of (10, S::find ("minorPentatonic")));
            engine.setTempo (60.0);
            expectEquals (list (engine), juce::String ("Bm@0.0 Bbm pent@8.0"));
            expect (engine.getKeyAt (7.9) == Key (11, true) && engine.getKeyAt (8.1) == Key::of (10, S::find ("minorPentatonic")));

            const auto project = juce::File::createTempFile (".aerion");
            ProjectData data, again;
            engine.saveProject (project, &data);
            AudioEngineManager reloaded;
            reloaded.loadProject (project, &again);
            expectEquals (list (reloaded), juce::String ("Bm@0.0 Bbm pent@8.0"));
            project.deleteFile();
            file.deleteFile();
        }
    }
};

static ScaleTests scaleTests;
