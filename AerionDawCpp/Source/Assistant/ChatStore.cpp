#include "ChatStore.h"

namespace Aerion::Assistant
{
    // A chat file is two lines of JSON: what the list shows, then the chat itself,
    // so that listing the chats does not read them whole.
    namespace
    {
        constexpr const char* kPlaceFile = "project.txt";   // the path of the project's file
        constexpr const char* kKinds[] = { "user", "assistant", "step", "problem" };

        bool readInfo (const juce::var& v, ChatInfo& info)
        {
            info.id       = v["id"].toString();
            info.title    = v["title"].toString();
            info.provider = v["provider"].toString();
            info.model    = v["model"].toString();
            info.changed  = juce::Time ((juce::int64) v["changed"]);
            return (int) v["version"] == 1 && ChatStore::isId (info.id);
        }
    }

    bool ChatStore::isId (const juce::String& s)
    {
        return s.length() == 32 && s.containsOnly ("0123456789abcdef");   // it names a file or folder
    }

    void ChatStore::open (const juce::String& projectId, const juce::File& project)
    {
        jassert (isId (projectId));
        folder = root.getChildFile (projectId);
        projectFile = project;
        if (folder.isDirectory())
            notePlace();
        refresh();
    }

    void ChatStore::notePlace() const
    {
        const auto place = folder.getChildFile (kPlaceFile);
        if (projectFile != juce::File() && place.loadFileAsString() != projectFile.getFullPathName())
            place.replaceWithText (projectFile.getFullPathName());
    }

    juce::String ChatStore::findProject (const juce::File& project) const
    {
        for (auto& f : root.findChildFiles (juce::File::findDirectories, false))
            if (isId (f.getFileName()) && f.getChildFile (kPlaceFile).loadFileAsString() == project.getFullPathName())
                return f.getFileName();
        return {};
    }

    void ChatStore::moveTo (const juce::String& projectId, const juce::File& project)
    {
        const auto target = root.getChildFile (projectId);
        if (target != folder && folder.isDirectory())
            folder.copyDirectoryTo (target);
        open (projectId, project);
    }

    void ChatStore::forgetUntitled()
    {
        // One that was opened from a recovery copy has a place, and keeps its chats.
        if (projectFile == juce::File() && folder.isDirectory() && isId (folder.getFileName())
            && folder.getParentDirectory() == root && ! folder.getChildFile (kPlaceFile).existsAsFile())
            folder.deleteRecursively();
        refresh();
    }

    void ChatStore::refresh()
    {
        chats.clear();
        for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.chat"))
        {
            juce::FileInputStream in (f);
            ChatInfo info;
            if (in.openedOk() && readInfo (juce::JSON::parse (in.readNextLine()), info) && f == fileFor (info.id))
                chats.push_back (info);
        }
        std::stable_sort (chats.begin(), chats.end(), [] (auto& a, auto& b) { return a.changed > b.changed; });
    }

    std::unique_ptr<Chat> ChatStore::load (const juce::String& id) const
    {
        if (! isId (id))
            return {};
        const auto text = fileFor (id).loadFileAsString();
        auto chat = std::make_unique<Chat>();
        if (! readInfo (juce::JSON::parse (text.upToFirstOccurrenceOf ("\n", false, false)), chat->info))
            return {};

        const auto body = juce::JSON::parse (text.fromFirstOccurrenceOf ("\n", false, false));
        if (auto* lines = body["entries"].getArray())
            for (auto& line : *lines)
                for (int k = 0; k < 4; ++k)
                    if (line["kind"].toString() == kKinds[k])
                        chat->entries.push_back ({ (Entry::Kind) k, line["text"].toString() });
        if (auto* history = body["history"].getArray())
            chat->history = *history;
        if (chat->entries.empty())
            return {};
        return chat;
    }

    bool ChatStore::save (const Chat& chat)
    {
        if (! isId (chat.info.id) || ! folder.createDirectory())
            return false;
        notePlace();

        auto* info = new juce::DynamicObject();
        const juce::var infoVar (info);
        info->setProperty ("version",  1);
        info->setProperty ("id",       chat.info.id);
        info->setProperty ("title",    chat.info.title);
        info->setProperty ("provider", chat.info.provider);
        info->setProperty ("model",    chat.info.model);
        info->setProperty ("changed",  chat.info.changed.toMilliseconds());

        juce::Array<juce::var> lines;
        for (auto& e : chat.entries)
        {
            auto* line = new juce::DynamicObject();
            line->setProperty ("kind", kKinds[(int) e.kind]);
            line->setProperty ("text", e.text);
            lines.add (line);
        }
        auto* body = new juce::DynamicObject();
        const juce::var bodyVar (body);
        body->setProperty ("entries", lines);
        body->setProperty ("history", chat.history);

        // By way of a temporary file, so that a crash leaves the earlier one.
        const bool ok = fileFor (chat.info.id).replaceWithText (juce::JSON::toString (infoVar, true) + "\n" + juce::JSON::toString (bodyVar, true),
                                                                false, false, nullptr);
        refresh();
        return ok;
    }

    void ChatStore::remove (const juce::String& id)
    {
        if (isId (id) && ! fileFor (id).moveToTrash())
            fileFor (id).deleteFile();
        refresh();
    }
}
