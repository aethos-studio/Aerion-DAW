// Which keys reach Aerion from a plugin's own window (UI/GlobalKeys.h).

#include <JuceHeader.h>
#include "../UI/GlobalKeys.h"
#include "../Keymap.h"
#include "../UI/KeyboardPlaying.h"
#include <set>

class GlobalKeysTests final : public juce::UnitTest
{
public:
    GlobalKeysTests() : juce::UnitTest ("Global keys", "Aerion") {}

    void runTest() override
    {
        using K = juce::KeyPress;
        using M = juce::ModifierKeys;
        using Aerion::GlobalKeys::isGlobalKey;

        beginTest ("transport and Ctrl shortcuts are global; typing and clipboard keys stay with the plugin");
        {
            expect (isGlobalKey (K (K::spaceKey)));
            expect (isGlobalKey (K (K::homeKey)));
            expect (isGlobalKey (K (K::endKey)));
            expect (isGlobalKey (K (K::F9Key)));
            expect (isGlobalKey (K ('S', M::commandModifier, 0)));
            expect (isGlobalKey (K ('Z', M::commandModifier, 0)));
            expect (isGlobalKey (K ('R', M::commandModifier, 0)));
            expect (isGlobalKey (K ('C', M::commandModifier | M::shiftModifier, 0)));   // not a clipboard key

            expect (! isGlobalKey (K ('C', M::commandModifier, 0)));
            expect (! isGlobalKey (K ('V', M::commandModifier, 0)));
            expect (! isGlobalKey (K ('X', M::commandModifier, 0)));
            expect (! isGlobalKey (K ('A', M::commandModifier, 0)));
            expect (! isGlobalKey (K ('L')));
            expect (! isGlobalKey (K ('5')));
            expect (! isGlobalKey (K (K::leftKey)));
            expect (! isGlobalKey (K (K::deleteKey)));
            expect (! isGlobalKey (K (K::returnKey)));
            expect (! isGlobalKey (K()));
        }

        beginTest ("the default keymap binds Home, End, Space and Ctrl+S to actions");
        {
            AerionKeymap km;
            km.resetToDefaults();
            expect (km.isBound (K (K::homeKey)));
            expect (km.isBound (K (K::endKey)));
            expect (km.isBound (K (K::spaceKey)));
            expect (km.isBound (K ('S', M::commandModifier, 0)));
            expect (! km.isBound (K (K::F12Key, M::commandModifier | M::altModifier | M::shiftModifier, 0)));
        }

        beginTest ("letters play notes: a held key once, every note ends, shortcuts with Ctrl stay");
        {
            Aerion::KeyboardPlaying keys;
            std::set<int> held;
            std::vector<int> started;
            std::multiset<int> sounding;
            float loud = 0;
            keys.isHeld  = [&] (int code) { return held.contains (code); };
            keys.noteOn  = [&] (int n, float v) { started.push_back (n); sounding.insert (n); loud = v; };
            keys.noteOff = [&] (int n) { expect (sounding.contains (n)); sounding.erase (sounding.find (n)); };
            auto press   = [&] (int code) { held.insert (code); return keys.keyPressed (K (code), nullptr); };
            auto let     = [&] (int code) { held.erase (code); keys.keyStateChanged (false, nullptr); };

            expect (! press ('A') && started.empty(), "off: the letters are shortcuts");
            held.clear();
            keys.setOn (true);
            expect (press ('A') && press ('A') && press ('D') && press ('G'));
            expect (started == std::vector<int> { 48, 52, 55 }, "a held key starts its note once");
            let ('D');
            expect (sounding == std::multiset<int> { 48, 55 });
            expect (! keys.keyPressed (K ('S', M::commandModifier, 0), nullptr), "Ctrl+S saves");
            expect (! keys.keyPressed (K (K::spaceKey), nullptr), "Space plays and stops");

            expect (press ('C') && sounding.empty(), "another octave ends the notes");
            held.clear(); started.clear();
            press ('Z'); let ('Z'); press ('Y');
            expect (started == std::vector<int> { 68, 68 }, "Y and Z: one place on two keyboards");
            const float before = loud;
            press ('V'); held.clear(); press ('K');
            expect (loud < before);
            keys.setOn (false);
            expect (sounding.empty(), "off ends the notes");
        }
    }
};

static GlobalKeysTests globalKeysTests;
