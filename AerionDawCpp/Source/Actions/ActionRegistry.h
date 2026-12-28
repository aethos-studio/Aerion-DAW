#pragma once
#include <JuceHeader.h>
#include "../Keymap.h"

#include <functional>
#include <map>
#include <type_traits>

// What each action does (Milestone 8, step 1). AerionActionCatalog lists the
// actions: their ids, names and default keys. The registry adds the code behind
// them, so a key, a menu item, a toolbar button and the Command Palette all run
// the same thing.
namespace Aerion
{
    class ActionRegistry
    {
    public:
        struct Handler
        {
            /** Runs the action. False: nothing to act on, so the key may go on
                to another action or component. */
            std::function<bool()> run;
            std::function<bool()> isEnabled;   // none = always
            std::function<bool()> isTicked;    // none = not an on / off action
        };

        ActionRegistry();

        void add (const juce::String& id, Handler handler);

        /** Adds an action from any callable; one that returns nothing always counts as run. */
        template <typename Fn>
        void add (const juce::String& id, Fn fn,
                  std::function<bool()> isEnabled = {}, std::function<bool()> isTicked = {})
        {
            Handler h;
            if constexpr (std::is_same_v<std::invoke_result_t<Fn&>, void>)
                h.run = [f = std::move (fn)]() mutable { f(); return true; };
            else
                h.run = std::move (fn);
            h.isEnabled = std::move (isEnabled);
            h.isTicked  = std::move (isTicked);
            add (id, std::move (h));
        }

        bool has (const juce::String& id) const         { return handlers.count (id) > 0; }
        bool isEnabled (const juce::String& id) const;
        bool isTicked (const juce::String& id) const;
        bool canBeTicked (const juce::String& id) const;

        /** Runs an action chosen from a menu, a button or the Command Palette.
            False when it is unknown, disabled or had nothing to act on. */
        bool perform (const juce::String& id) const;

        enum class Scope { main, pianoRoll };

        /** Runs the action in `scope` that `key` is bound to. False when there is
            none, or it had nothing to act on. A key runs its action even while the
            action is disabled: it then does nothing, but stays with Aerion. */
        bool performKey (const AerionKeymap& keymap, const juce::KeyPress& key, Scope scope) const;

        /** Every action of the catalogue, in its order. */
        const juce::Array<AerionAction>& getActions() const noexcept   { return actions; }

        /** Rebindable actions of the catalogue that nothing runs (for tests). */
        juce::StringArray getMissing() const;

        /** The user's macros changed: forgets the code of the old ones. The owner
            then adds the new ones. */
        void refreshMacros();
        /** AerionActionCatalog::macros() changed, for menu ids. */
        static void catalogueChanged();

        /** A menu item ID for an action; the same for the whole session, and
            above every ID the menus use for their own items. 0 when unknown. */
        static int menuIdFor (const juce::String& id);
        /** The action behind a menu item ID, or an empty string. */
        static juce::String actionForMenuId (int menuId);

    private:
        juce::Array<AerionAction> actions;
        std::map<juce::String, Handler> handlers;
        static constexpr int kFirstMenuId = 0x10000;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ActionRegistry)
    };
}
