#include <JuceHeader.h>
#include "../Actions/ActionRegistry.h"
#include "../Actions/CommandSearch.h"

using Aerion::ActionRegistry;

class ActionTests final : public juce::UnitTest
{
public:
    ActionTests() : juce::UnitTest ("Actions", "Aerion") {}

    void runTest() override
    {
        using Scope = ActionRegistry::Scope;
        const auto key = [] (const char* text) { return juce::KeyPress::createFromDescription (text); };

        beginTest ("ids are unique, and every id released with v0.5.6 still exists");
        {
            juce::StringArray ids;
            for (auto& a : AerionActionCatalog::actions())
            {
                expect (! ids.contains (a.id), "listed twice: " + a.id);
                ids.add (a.id);
            }
            for (auto* id : {
                    "file.new", "file.open", "file.save", "edit.undo", "edit.redo", "edit.snap", "transport.playStop", 
                    "transport.record", "transport.goToStart", "transport.goToEnd", "transport.loop", 
                    "transport.metronome", "transport.follow", "tool.select", "tool.razor", "tool.comp", "tool.draw", 
                    "tool.erase", "tool.mute", "edit.ripple", "clip.copy", "clip.cut", "clip.paste", "clip.duplicate", "clip.selectAll",
                    "clip.split", "clip.nudgeLeft", "clip.nudgeRight", "clip.trimLeft", "clip.trimRight", 
                    "clip.delete", "clip.quantize", "clip.humanize", "transport.keyboardPlaying", "clip.detectTempo", "clip.detectKey", "clip.detectChords", 
                    "clip.convertToMidi", "clip.separateStems", "clip.breakDown", "audio.crossfade", "view.zoomIn", "view.zoomOut", 
                    "view.zoomInVertical", "view.zoomOutVertical", "view.fitProject", "view.fitTracks", 
                    "view.zoomToLoop", "view.automation", "view.nextPane", "app.settings", "track.mute", "track.solo", 
                    "track.arm", "pianoRoll.selectAll", "pianoRoll.copy", "pianoRoll.cut", "pianoRoll.paste", 
                    "pianoRoll.duplicate", "pianoRoll.delete", "pianoRoll.nudgeLeft", "pianoRoll.nudgeRight", 
                    "pianoRoll.transposeUp", "pianoRoll.transposeDown", "pianoRoll.previousNote", "pianoRoll.nextNote", "pianoRoll.chordUp", "pianoRoll.chordDown", "pianoRoll.quantize", "pianoRoll.clearSel", 
                    "gesture.loopRange", "gesture.addMarker", "gesture.addTempo", "gesture.delTempo"
                })
                expect (ids.contains (id), juce::String ("missing: ") + id);
        }

        beginTest ("a keymap saved by v0.5.6 loads unchanged, and new actions don't take its keys");
        {
            // As v0.5.6 wrote it: no entry for actions it did not have.
            juce::XmlElement saved ("keymap");
            saved.setAttribute ("version", 2);
            saved.setAttribute ("preset", "cubase");
            auto bind = [&] (const char* id, const char* k)
            {
                auto* e = saved.createNewChildElement ("binding");
                e->setAttribute ("id", id);
                e->setAttribute ("key", k);
            };
            bind ("transport.record", "numpad *");
            bind ("tool.mute", "command + shift + P");   // the Command Palette's key today

            const auto file = juce::File::createTempFile (".aerionkeys");
            saved.writeTo (file);
            AerionKeymap km;
            expect (km.importFromFile (file));
            file.deleteFile();
            expectEquals (km.getPresetId(), juce::String ("cubase"));
            expect (km.matches ("transport.record", key ("numpad *")));
            expect (km.matches ("tool.mute", key ("command + shift + P")));
            expect (! km.get ("app.commandPalette").isValid(), "the palette took a key the user had given away");
        }

        beginTest ("the Command Palette has a key in every preset, on both platforms");
        {
            for (auto& preset : AerionKeymapPreset::all())
                for (bool mac : { false, true })
                {
                    AerionKeymap km;
                    km.applyPreset (preset.id, mac);
                    expect (km.get ("app.commandPalette").isValid(), preset.id);
                }
        }

        beginTest ("a key runs its action; one with nothing to act on lets the key go on");
        {
            ActionRegistry r;
            AerionKeymap km;
            int saves = 0;
            bool hasTrack = false;
            r.add ("file.save", [&] { ++saves; });
            r.add ("track.mute", [&] { return hasTrack; });

            expect (r.performKey (km, key ("command + S"), Scope::main));
            expectEquals (saves, 1);
            expect (! r.performKey (km, key ("command + S"), Scope::pianoRoll), "wrong scope");
            expect (! r.performKey (km, key ("command + O"), Scope::main), "nothing registered");
            expect (! r.performKey (km, key ("M"), Scope::main), "no track: the key goes on");
            hasTrack = true;
            expect (r.performKey (km, key ("M"), Scope::main));

            km.set ("file.save", key ("F9"));
            expect (! r.performKey (km, key ("command + S"), Scope::main));
            expect (r.performKey (km, key ("F9"), Scope::main));
            expectEquals (saves, 2);
        }

        beginTest ("the same key works separately in the Piano Roll");
        {
            ActionRegistry r;
            AerionKeymap km;
            juce::String ran;
            r.add ("clip.copy",      [&] { ran = "clip"; });
            r.add ("pianoRoll.copy", [&] { ran = "notes"; });
            r.performKey (km, key ("command + C"), Scope::main);
            expectEquals (ran, juce::String ("clip"));
            r.performKey (km, key ("command + C"), Scope::pianoRoll);
            expectEquals (ran, juce::String ("notes"));
        }

        beginTest ("a disabled action does not run from a menu, and says so");
        {
            ActionRegistry r;
            bool can = false, on = false;
            r.add ("edit.snap", [&] { on = ! on; }, [&] { return can; }, [&] { return on; });
            expect (! r.isEnabled ("edit.snap"));
            expect (! r.perform ("edit.snap"));
            expect (! on);
            can = true;
            expect (r.perform ("edit.snap"));
            expect (r.isTicked ("edit.snap") && r.canBeTicked ("edit.snap"));
            expect (! r.perform ("no.such.action") && ! r.isEnabled ("no.such.action"));
            expect (r.getMissing().contains ("file.save") && ! r.getMissing().contains ("edit.snap"));
            expect (! r.getMissing().contains ("gesture.addMarker"), "mouse gestures need no code");
        }

        beginTest ("menu ids lead back to their action");
        {
            ActionRegistry r;
            for (auto& a : r.getActions())
                expectEquals (r.actionForMenuId (r.menuIdFor (a.id)), a.id);
            expectEquals (r.menuIdFor ("no.such.action"), 0);
            for (int id : { 0, 1, 299, 1500 })
                expect (r.actionForMenuId (id).isEmpty());
        }

        beginTest ("the Command Palette finds actions by any words, best match first");
        {
            const auto actions = AerionActionCatalog::actions();
            auto find = [&] (const char* query)
            {
                juce::StringArray ids;
                for (int i : CommandSearch::find (actions, query))
                    ids.add (actions[i].id);
                return ids;
            };
            expectEquals (find ("split")[0], juce::String ("clip.split"));
            expectEquals (find ("SAVE pro")[0], juce::String ("file.save"));
            expectEquals (find ("project save")[0], juce::String ("file.save"));   // any order
            expect (find ("piano copy").contains ("pianoRoll.copy") && ! find ("piano copy").contains ("clip.copy"));
            expect (find ("zzz").isEmpty());
            expect (! find ("").contains ("gesture.addMarker"));
            int rebindable = 0;
            for (auto& a : actions) rebindable += a.rebindable ? 1 : 0;
            expectEquals (find ("").size(), rebindable);
        }
    }
};

static ActionTests actionTests;
