#include "UserPresets.h"

namespace Devices::UserPresets
{
namespace
{
    constexpr const char* kExtension = ".aerionpreset";
    constexpr const char* kTag = "AERIONPRESET";

    struct Item { juce::String name; juce::File file; std::shared_ptr<const juce::XmlElement> settings; };

    juce::CriticalSection lock;   // a project can be loaded or exported on another thread
    std::map<juce::String, std::vector<Item>> known;   // by the device's folder

    std::vector<Item> read (const juce::String& id)
    {
        std::vector<Item> items;
        for (auto& f : folderFor (id).findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension))
        {
            if (f.getSize() > 1024 * 1024) continue;
            const auto xml = juce::parseXML (f);
            if (xml == nullptr || ! xml->hasTagName (kTag)) continue;
            auto* settings = xml->getFirstChildElement();
            const auto name = xml->getStringAttribute ("name").trim().substring (0, 60);
            if (settings == nullptr || settings->getStringAttribute ("id") != id || name.isEmpty()) continue;
            items.push_back ({ name, f, std::make_shared<juce::XmlElement> (*settings) });
        }
        std::sort (items.begin(), items.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
        return items;
    }

    std::vector<Item>& list (const juce::String& id)
    {
        const auto key = folderFor (id).getFullPathName();
        const auto found = known.find (key);
        return found != known.end() ? found->second : known[key] = read (id);
    }
}

juce::File folderFor (const juce::String& id)
{
    juce::String name (id);
    for (auto& i : all()) if (id == i.id) name = i.name;
    auto root = otherFolder;
    if (root == juce::File())
        root = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            #if JUCE_MAC
                .getChildFile ("Application Support")
            #endif
                .getChildFile ("AerionDAW").getChildFile ("Presets");
    return root.getChildFile (name);
}

int count (const juce::String& id)   { const juce::ScopedLock sl (lock); return (int) list (id).size(); }

juce::String nameOf (const juce::String& id, int i)
{
    const juce::ScopedLock sl (lock);
    auto& l = list (id);
    return juce::isPositiveAndBelow (i, (int) l.size()) ? l[(size_t) i].name : juce::String();
}

int indexOf (const juce::String& id, const juce::String& name)
{
    const juce::ScopedLock sl (lock);
    auto& l = list (id);
    for (size_t i = 0; i < l.size(); ++i) if (l[i].name.equalsIgnoreCase (name)) return (int) i;
    return -1;
}

std::shared_ptr<const juce::XmlElement> settingsOf (const juce::String& id, int i)
{
    const juce::ScopedLock sl (lock);
    auto& l = list (id);
    return juce::isPositiveAndBelow (i, (int) l.size()) ? l[(size_t) i].settings : nullptr;
}

void refresh (const juce::String& id)
{
    const juce::ScopedLock sl (lock);
    known[folderFor (id).getFullPathName()] = read (id);
}

juce::Result save (Device& device, const juce::String& wanted)
{
    const auto name = wanted.trim().substring (0, 60).trim();
    if (name.isEmpty()) return juce::Result::fail ("Type a name for the preset.");
    if (name.equalsIgnoreCase ("Default")) return juce::Result::fail ("\"Default\" is built in. Choose another name.");
    for (auto& p : device.getPresets())
        if (name.equalsIgnoreCase (p.name)) return juce::Result::fail ("\"" + juce::String (p.name) + "\" is built in. Choose another name.");

    const juce::String id (device.info.id);
    const juce::ScopedLock sl (lock);
    const auto folder = folderFor (id);
    if (! folder.isDirectory() && folder.createDirectory().failed()) return juce::Result::fail ("The preset folder could not be made.");

    juce::File file;
    if (const int i = indexOf (id, name); i >= 0) file = list (id)[(size_t) i].file;
    else
    {
        auto legal = juce::File::createLegalFileName (name).trim();
        if (legal.isEmpty() || legal.containsOnly (".")) legal = "Preset";
        file = folder.getNonexistentChildFile (legal, kExtension, true);
    }

    juce::XmlElement xml (kTag);
    xml.setAttribute ("version", 1);
    xml.setAttribute ("name", name);
    xml.addChildElement (device.getSettings().release());
    if (! xml.writeTo (file)) return juce::Result::fail ("The preset could not be written to disk.");   // through a temporary file
    refresh (id);
    device.setPresetName (name);
    return juce::Result::ok();
}

bool remove (const juce::String& id, const juce::String& name)
{
    const juce::ScopedLock sl (lock);
    const int i = indexOf (id, name);
    if (i < 0) return false;
    const auto file = list (id)[(size_t) i].file;
    const bool gone = (otherFolder == juce::File() && file.moveToTrash()) || file.deleteFile();
    refresh (id);
    return gone;
}
}
