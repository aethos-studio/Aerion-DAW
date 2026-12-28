#pragma once
#include "ActionRegistry.h"

// Macros: a few actions run one after the other from one key, menu item or
// Command Palette entry, as one undo step. They are the user's settings, never
// part of a project: a project from someone else brings in no commands.
namespace Aerion
{
    struct Macro
    {
        juce::String id;            // "macro.1f3a...", kept for good: shortcuts refer to it
        juce::String name;
        juce::StringArray steps;    // action ids, in order

        static Macro create (const juce::String& name);
    };

    using MacroList = std::vector<Macro>;

    namespace Macros
    {
        inline constexpr int maxMacros = 100, maxSteps = 50;

        /** Not for actions that open a dialog or a file, work in the background,
            quit, undo, or run another macro. */
        bool canBeStep (const juce::String& actionId);

        std::unique_ptr<juce::XmlElement> toXml (const MacroList&);
        /** Takes only what is sound; steps this Aerion does not know are left out
            and named in `dropped`. Empty optional: this is no macro file. */
        std::optional<MacroList> fromXml (const juce::XmlElement&, juce::StringArray* dropped = nullptr);

        /** Reads the user's macros and puts them in the action catalogue. Before
            the keymap is read, which has their keys. */
        MacroList load (juce::PropertiesFile*);
        void save (const MacroList&, juce::PropertiesFile*);
        /** Lists these in the catalogue, under "Macros". */
        void publish (const MacroList&);

        /** Adds macros from a file; one that is there already is replaced. */
        void merge (MacroList& into, const MacroList& from);

        struct Outcome
        {
            int failedStep = -1;     // counted from 0; -1: all ran
            juce::String failedName;
            bool ok() const noexcept   { return failedStep < 0; }
        };

        /** Runs the steps, all in one undo step, and stops at one that cannot run. */
        Outcome run (const Macro&, const ActionRegistry&, juce::UndoManager&);

        juce::String nameOf (const juce::String& actionId);
    }
}
