#pragma once
#include <juce_core/juce_core.h>
#include <map>

namespace Aerion::Assistant
{
    /** Where API keys are kept, one per provider. Never in a project, the
        settings file or a log. */
    struct KeyStore
    {
        virtual ~KeyStore() = default;
        virtual bool save (const juce::String& name, const juce::String& key) = 0;
        virtual juce::String load (const juce::String& name) = 0;   // empty when there is none
        virtual void remove (const juce::String& name) = 0;
    };

    /** The system's own store for the signed-in user: Credential Manager on
        Windows, the Keychain on macOS. */
    std::unique_ptr<KeyStore> systemKeyStore();

    /** Forgets everything when Aerion closes (other systems, tests). */
    struct MemoryKeyStore : KeyStore
    {
        bool save (const juce::String& name, const juce::String& key) override   { keys[name] = key; return true; }
        juce::String load (const juce::String& name) override                    { return keys[name]; }
        void remove (const juce::String& name) override                          { keys.erase (name); }
        std::map<juce::String, juce::String> keys;
    };
}
