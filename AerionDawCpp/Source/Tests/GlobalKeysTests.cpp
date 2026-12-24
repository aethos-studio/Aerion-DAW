// Which keys reach Aerion from a plugin's own window (UI/GlobalKeys.h).

#include <JuceHeader.h>
#include "../UI/GlobalKeys.h"
#include "../Keymap.h"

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
    }
};

static GlobalKeysTests globalKeysTests;
