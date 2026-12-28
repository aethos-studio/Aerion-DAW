#pragma once

#include "../AudioEngine.h"

// Choosing a key, wherever Aerion offers one, and the question whether the
// chords should follow.
namespace Aerion::KeyMenu
{
    using Key = Scales::Key;
    inline constexpr int kFirstItem = 2000;

    inline void addTo (juce::PopupMenu& menu, std::optional<Key> current)
    {
        juce::PopupMenu modes, others;
        for (int s = 0; s < Scales::count; ++s)
        {
            juce::PopupMenu roots;
            for (int r = 0; r < 12; ++r)
                roots.addItem (kFirstItem + s * 12 + r, AudioEngineManager::getKeyName (Key (r, false)) + " " + Scales::all[s].name,
                               true, current && *current == Key::of (r, s));
            const juce::String id (Scales::all[s].id);
            auto& into = s < 2 ? menu : s >= 4 && s <= 8 ? modes : others;
            into.addSubMenu (Scales::all[s].name, roots, true, juce::Image(), current && current->scale == s);
        }
        menu.addSubMenu ("Modes", modes);
        menu.addSubMenu ("More Scales", others);
    }

    inline std::optional<Key> chosen (int result)
    {
        const int i = result - kFirstItem;
        if (i < 0 || i >= Scales::count * 12)
            return {};
        return Key::of (i % 12, i / 12);
    }

    /** After a change such as C major to D major, for the chords from `from` to
        `to` in seconds. Not from major to minor, where moving every chord by
        the same step would be wrong. */
    inline void offerToTransposeChords (juce::Component& owner, AudioEngineManager& engine, Key before, Key now, double from, double to)
    {
        std::vector<tracktion::EditItemID> ids;
        for (auto* c : engine.getChords())
            if (const double t = c->getPosition().getStart().inSeconds(); t > from - 0.001 && t < to - 0.001)
                ids.push_back (c->itemID);
        if (before.scale != now.scale || before.root == now.root || ids.empty())
            return;
        const int steps = (now.root - before.root + 18) % 12 - 6;
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Transpose the Chords Too?",
            "The key is now " + AudioEngineManager::getKeyName (now) + ". Move the chords in it "
                + (steps > 0 ? "up " : "down ") + juce::String (std::abs (steps)) + (std::abs (steps) == 1 ? " semitone" : " semitones") + " as well?",
            "Transpose Chords", "Leave Them", &owner,
            juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<juce::Component> (&owner), &engine, ids, steps] (int ok)
            {
                if (safe != nullptr && ok != 0)
                    engine.transposeChords (ids, steps);
            }));
    }
}
