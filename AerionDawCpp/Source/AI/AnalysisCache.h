#pragma once
#include <JuceHeader.h>

// Results of analysing an audio file (tempo, key, later chords, notes and
// stems), so asking again is instant (Milestone 7, step 3).
//
// An entry is keyed by the file's contents, not its path: its size, its
// modification time and a SHA-256 of its first and last megabyte. A file
// that is changed (or touched) therefore gets a new key, and moving a project
// keeps its results.
//
// Entries are stored in <project folder>/Analysis/<key>/analysis.json once
// the project is saved, and under the user's Aerion folder before that.
// Lookups check both, so nothing has to move when a project is first saved.
// Every method reads or writes files and may be called from any thread.
namespace Aerion::AI
{
    class AnalysisCache
    {
    public:
        /** `fallbackRoot`: where results go while the project is unsaved. */
        explicit AnalysisCache (juce::File fallbackRoot = defaultFallbackRoot());

        static juce::File defaultFallbackRoot();

        /** The saved project's folder; an empty File while it is unsaved. */
        void setProjectFolder (const juce::File& folder);
        juce::File getProjectFolder() const;

        /** The key for a file, or empty when it cannot be read. Reads up to 2 MB. */
        static juce::String keyFor (const juce::File& source);

        /** Everything stored for the file (a JSON object), or void. */
        juce::var load (const juce::String& key) const;

        /** One result, e.g. store (key, "tempo", { bpm, sure }). Other fields are kept. */
        bool store (const juce::String& key, const juce::String& field, const juce::var& value);

        /** The entry's folder where new results are written (for stems). */
        juce::File folderFor (const juce::String& key) const;

        /** An existing file `name` in the entry, from the project folder or else
            the fallback; a nonexistent File when there is none. */
        juce::File findFile (const juce::String& key, const juce::String& name) const;

    private:
        juce::File fallbackRoot;
        juce::File projectFolder;
        mutable std::mutex mutex;

        juce::File jsonIn (const juce::File& root, const juce::String& key) const;
    };
}
