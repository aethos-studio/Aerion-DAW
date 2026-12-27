#pragma once
#include <JuceHeader.h>
#include "../Keymap.h"

#include <algorithm>
#include <vector>

/** How well an action matches what was typed, for the Command Palette. */
namespace CommandSearch
{
    /** 0 = no match; higher is better. Every typed word must be found in the
        name or the section; matches at the start of the name count most. */
    inline int score (const juce::String& name, const juce::String& section, const juce::String& query)
    {
        const auto words = juce::StringArray::fromTokens (query.toLowerCase(), " ", "");
        const auto n = name.toLowerCase(), s = section.toLowerCase();

        auto startsWord = [] (const juce::String& text, const juce::String& word)
        {
            for (int at = text.indexOf (word); at >= 0; at = text.indexOf (at + 1, word))
                if (at == 0 || ! juce::CharacterFunctions::isLetterOrDigit (text[at - 1]))
                    return true;
            return false;
        };

        int total = 1;
        for (auto& word : words)
        {
            if (word.isEmpty())              continue;
            if (n.startsWith (word))         total += 100;
            else if (startsWord (n, word))   total += 60;
            else if (startsWord (s, word))   total += 30;
            else if (n.contains (word))      total += 20;
            else                             return 0;
        }
        return total;
    }

    /** The indices of the matching actions, best first; equal ones keep their order. */
    inline std::vector<int> find (const juce::Array<AerionAction>& actions, const juce::String& query)
    {
        std::vector<std::pair<int, int>> found;   // score, index
        for (int i = 0; i < actions.size(); ++i)
        {
            const auto& a = actions.getReference (i);
            if (a.rebindable)
                if (const int s = score (a.name, a.section, query); s > 0)
                    found.push_back ({ s, i });
        }
        std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first > b.first; });

        std::vector<int> indices;
        for (auto& f : found)
            indices.push_back (f.second);
        return indices;
    }
}
