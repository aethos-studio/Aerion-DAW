#include "ActionRegistry.h"

namespace Aerion
{
    ActionRegistry::ActionRegistry() : actions (AerionActionCatalog::actions()) {}

    void ActionRegistry::add (const juce::String& id, Handler handler)
    {
        jassert (menuIdFor (id) != 0);   // list it in AerionActionCatalog first
        jassert (handler.run != nullptr);
        handlers[id] = std::move (handler);
    }

    bool ActionRegistry::isEnabled (const juce::String& id) const
    {
        const auto it = handlers.find (id);
        return it != handlers.end() && (it->second.isEnabled == nullptr || it->second.isEnabled());
    }

    bool ActionRegistry::isTicked (const juce::String& id) const
    {
        const auto it = handlers.find (id);
        return it != handlers.end() && it->second.isTicked != nullptr && it->second.isTicked();
    }

    bool ActionRegistry::canBeTicked (const juce::String& id) const
    {
        const auto it = handlers.find (id);
        return it != handlers.end() && it->second.isTicked != nullptr;
    }

    bool ActionRegistry::perform (const juce::String& id) const
    {
        if (! isEnabled (id))
            return false;
        const auto run = handlers.find (id)->second.run;   // a copy: the action may outlive this registry
        return run();
    }

    bool ActionRegistry::performKey (const AerionKeymap& keymap, const juce::KeyPress& key, Scope scope) const
    {
        for (auto& a : actions)
        {
            if (! a.rebindable || a.id.startsWith ("pianoRoll.") != (scope == Scope::pianoRoll))
                continue;
            const auto it = handlers.find (a.id);
            if (it == handlers.end() || ! keymap.matches (a.id, key))
                continue;
            const auto run = it->second.run;
            if (run())
                return true;
        }
        return false;
    }

    juce::StringArray ActionRegistry::getMissing() const
    {
        juce::StringArray missing;
        for (auto& a : actions)
            if (a.rebindable && ! has (a.id))
                missing.add (a.id);
        return missing;
    }

    static juce::StringArray readCatalogue()
    {
        juce::StringArray all;
        for (auto& a : AerionActionCatalog::actions())
            all.add (a.id);
        return all;
    }

    static juce::StringArray& catalogueIds()
    {
        static auto ids = readCatalogue();
        return ids;
    }

    void ActionRegistry::catalogueChanged()   { catalogueIds() = readCatalogue(); }

    void ActionRegistry::refreshMacros()
    {
        actions = AerionActionCatalog::actions();
        for (auto it = handlers.begin(); it != handlers.end();)
            it = it->first.startsWith ("macro.") ? handlers.erase (it) : std::next (it);
    }

    int ActionRegistry::menuIdFor (const juce::String& id)
    {
        const int index = catalogueIds().indexOf (id);
        return index >= 0 ? kFirstMenuId + index : 0;
    }

    juce::String ActionRegistry::actionForMenuId (int menuId)
    {
        return catalogueIds()[menuId - kFirstMenuId];   // empty when out of range
    }
}
