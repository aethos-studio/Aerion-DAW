#include "AnalysisCache.h"

namespace Aerion::AI
{
    AnalysisCache::AnalysisCache (juce::File root) : fallbackRoot (std::move (root)) {}

    juce::File AnalysisCache::defaultFallbackRoot()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AerionDAW").getChildFile ("Analysis");
    }

    void AnalysisCache::setProjectFolder (const juce::File& folder)
    {
        std::scoped_lock sl (mutex);
        projectFolder = folder;
    }

    juce::File AnalysisCache::getProjectFolder() const
    {
        std::scoped_lock sl (mutex);
        return projectFolder;
    }

    juce::String AnalysisCache::keyFor (const juce::File& source)
    {
        juce::FileInputStream in (source);
        if (! in.openedOk())
            return {};

        constexpr juce::int64 chunk = 1024 * 1024;
        const juce::int64 size = in.getTotalLength();

        juce::MemoryOutputStream data;
        data << "aerion-analysis-1|" << juce::String (size) << "|"
             << juce::String (source.getLastModificationTime().toMilliseconds()) << "|";
        data.writeFromInputStream (in, chunk);
        if (size > chunk)
        {
            in.setPosition (juce::jmax (chunk, size - chunk));
            data.writeFromInputStream (in, chunk);
        }
        return juce::SHA256 (data.getData(), data.getDataSize()).toHexString().substring (0, 32);
    }

    juce::File AnalysisCache::jsonIn (const juce::File& root, const juce::String& key) const
    {
        return root.getChildFile (key).getChildFile ("analysis.json");
    }

    juce::File AnalysisCache::folderFor (const juce::String& key) const
    {
        std::scoped_lock sl (mutex);
        return (projectFolder != juce::File() ? projectFolder.getChildFile ("Analysis") : fallbackRoot).getChildFile (key);
    }

    juce::File AnalysisCache::findFile (const juce::String& key, const juce::String& name) const
    {
        if (key.isEmpty() || name.isEmpty())
            return {};
        std::scoped_lock sl (mutex);
        juce::Array<juce::File> roots;
        if (projectFolder != juce::File())
            roots.add (projectFolder.getChildFile ("Analysis"));
        roots.add (fallbackRoot);
        for (auto& root : roots)
            if (auto f = root.getChildFile (key).getChildFile (name); f.existsAsFile())
                return f;
        return {};
    }

    juce::var AnalysisCache::load (const juce::String& key) const
    {
        if (key.isEmpty())
            return {};

        std::scoped_lock sl (mutex);
        juce::DynamicObject::Ptr merged = new juce::DynamicObject();
        bool found = false;

        // The fallback first, so a result in the project folder wins.
        juce::Array<juce::File> roots { fallbackRoot };
        if (projectFolder != juce::File())
            roots.add (projectFolder.getChildFile ("Analysis"));

        for (auto& root : roots)
        {
            const auto file = jsonIn (root, key);
            if (! file.existsAsFile())
                continue;
            const auto parsed = juce::JSON::parse (file);
            if (auto* obj = parsed.getDynamicObject())
            {
                for (auto& p : obj->getProperties())
                    merged->setProperty (p.name, p.value);
                found = true;
            }
        }
        return found ? juce::var (merged.get()) : juce::var();
    }

    bool AnalysisCache::store (const juce::String& key, const juce::String& field, const juce::var& value)
    {
        if (key.isEmpty() || field.isEmpty())
            return false;

        std::scoped_lock sl (mutex);
        const auto root = projectFolder != juce::File() ? projectFolder.getChildFile ("Analysis") : fallbackRoot;
        const auto file = jsonIn (root, key);

        const auto parsed = juce::JSON::parse (file);   // keeps the object alive
        juce::DynamicObject::Ptr obj = parsed.getDynamicObject();
        if (obj == nullptr)
            obj = new juce::DynamicObject();
        obj->setProperty (field, value);

        if (! file.getParentDirectory().createDirectory())
            return false;
        // Written to a temporary file and moved, so a crash never leaves half a file.
        juce::TemporaryFile temp (file);
        if (! temp.getFile().replaceWithText (juce::JSON::toString (juce::var (obj.get()))))
            return false;
        return temp.overwriteTargetFileWithTemporary();
    }
}
