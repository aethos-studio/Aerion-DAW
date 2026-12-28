// Macros: order, one undo step, stopping at a step that cannot run, and files.

#include <JuceHeader.h>
#include "../AudioEngine.h"

class MacroTests final : public juce::UnitTest
{
public:
    MacroTests() : juce::UnitTest ("Macros", "Aerion") {}

    void runTest() override
    {
        using namespace Aerion;

        AudioEngineManager engine;
        const auto before = engine.macros;   // whatever this computer has
        auto& um = engine.getUndoManager();

        beginTest ("steps run in order, as one undo step");
        {
            ActionRegistry r;
            juce::StringArray ran;
            r.add ("track.addAudio", [&] { ran.add ("audio"); engine.addAudioTrack(); });
            r.add ("track.addMidi",  [&] { ran.add ("midi");  engine.addMidiTrack(); });
            r.add ("transport.loop", [&] { ran.add ("loop"); });
            const auto tracks = [&] { return tracktion::getAudioTracks (engine.getEdit()).size(); };
            const int had = tracks();

            auto m = Macro::create ("Two tracks");
            m.steps = { "track.addMidi", "transport.loop", "track.addAudio" };
            expect (Macros::run (m, r, um).ok());
            expectEquals (ran.joinIntoString (" "), juce::String ("midi loop audio"));
            expectEquals (tracks(), had + 2);
            expectEquals (um.getUndoDescription(), m.name);
            engine.undo();
            expectEquals (tracks(), had, "one undo");
            engine.redo();
            expectEquals (tracks(), had + 2, "one redo");

            engine.addAudioTrack();
            engine.undo();
            expectEquals (tracks(), had + 2, "what follows is a step of its own");
        }

        beginTest ("stops at a step that cannot run, and says which");
        {
            ActionRegistry r;
            int ran = 0;
            r.add ("transport.loop",  [&] { ++ran; });
            r.add ("transport.punch", [&] { ++ran; }, [] { return false; });
            r.add ("edit.snap",       [&] { ++ran; return false; });
            auto m = Macro::create ("Stops");
            m.steps = { "transport.loop", "transport.punch", "transport.loop" };
            auto o = Macros::run (m, r, um);
            expect (o.failedStep == 1 && o.failedName == Macros::nameOf ("transport.punch") && ran == 1);
            m.steps = { "edit.snap", "transport.loop" };
            expectEquals (Macros::run (m, r, um).failedStep, 0, "a step with nothing to act on");
            m.steps = { "file.new" };
            expectEquals (Macros::run (m, r, um).failedStep, 0, "never, even from a changed settings file");
        }

        beginTest ("what may be a step");
        {
            for (auto* id : { "clip.duplicate", "track.mute", "pianoRoll.quantize", "view.fitProject", "clip.reverse" })
                expect (Macros::canBeStep (id), id);
            for (auto* id : { "file.open", "edit.undo", "clip.setGain", "clip.separateStems", "macro.0123456789ab", "gesture.addMarker", "", "nonsense", "help.about" })
                expect (! Macros::canBeStep (id), id);
        }

        beginTest ("files: kept whole; bad ones refused or cleaned");
        {
            MacroList list { Macro::create ("One & <two>"), Macro::create ("Empty") };
            list[0].steps = { "clip.reverse", "clip.normalise" };
            const auto back = Macros::fromXml (*Macros::toXml (list));
            expect (back && back->size() == 2 && (*back)[0].id == list[0].id && (*back)[0].name == list[0].name && (*back)[0].steps == list[0].steps);

            const auto bad = juce::parseXML ("<aerionMacros><macro id='file.new' name='X'><step action='file.new'/><step action='clip.mute'/></macro>"
                                             "<macro id='macro.0123456789ab'/><macro id='macro.0123456789ab' name='Twin'/></aerionMacros>");
            juce::StringArray dropped;
            const auto cleaned = Macros::fromXml (*bad, &dropped);
            expect (cleaned && cleaned->size() == 3);
            expect ((*cleaned)[0].id.startsWith ("macro.") && (*cleaned)[0].steps == juce::StringArray ("clip.mute") && dropped == juce::StringArray ("file.new"));
            expect ((*cleaned)[1].name.isNotEmpty() && (*cleaned)[1].id != (*cleaned)[2].id);
            expect (! Macros::fromXml (*juce::parseXML ("<keymap/>")));

            auto merged = list;
            auto changed = list[1];
            changed.name = "Changed";
            Macros::merge (merged, { changed, Macro::create ("New") });
            expect (merged.size() == 3 && merged[1].name == "Changed");
        }

        beginTest ("macros are actions: menus and shortcuts, kept across presets and saving");
        {
            const auto m = Macro::create ("Keyed");
            Macros::publish ({ m });
            expectEquals (ActionRegistry::actionForMenuId (ActionRegistry::menuIdFor (m.id)), m.id);
            AerionKeymap keys;
            const auto key = juce::KeyPress::createFromDescription ("command + shift + alt + M");
            keys.set (m.id, key);
            keys.applyPreset ("cubase");
            expect (keys.matches (m.id, key), "another preset keeps it");
            AerionKeymap loaded;
            loaded.restore (*keys.toXml());
            expect (loaded.matches (m.id, key), "saved");
            Macros::publish (before);
            expectEquals (ActionRegistry::menuIdFor (m.id), 0);
        }
    }
};

static MacroTests macroTests;
