#pragma once
#include <JuceHeader.h>

namespace Aerion::Assistant
{
    /** One line of a chat as the user sees it. */
    struct Entry
    {
        enum class Kind { user, assistant, step, problem };
        Kind kind;
        juce::String text;
    };

    struct ChatInfo
    {
        juce::String id, title;
        juce::String provider, model;   // that answered last
        juce::Time changed;
    };

    struct Chat
    {
        ChatInfo info;
        std::vector<Entry> entries;
        juce::Array<juce::var> history;   // in the provider's own format, see Conversation
    };

    /** The chats of the open project, one file each, in the user's own data folder:
        never in the project, which may be given to others. A folder per project,
        named by the id the project file carries. */
    class ChatStore
    {
    public:
        explicit ChatStore (juce::File rootFolder) : root (std::move (rootFolder)) {}

        static bool isId (const juce::String&);

        /** Turns to another project. `project` is its file, or none while it is untitled. */
        void open (const juce::String& projectId, const juce::File& project);
        /** The id under which chats about this file were kept, or nothing. For
            projects that have no id of their own yet. */
        juce::String findProject (const juce::File& project) const;
        /** The project got another file. With another id, it takes copies of its chats along. */
        void moveTo (const juce::String& projectId, const juce::File& project);
        /** Deletes the chats of a project that was never saved: nothing leads to them any more. */
        void forgetUntitled();

        /** The last one changed first. */
        const std::vector<ChatInfo>& getChats() const   { return chats; }
        std::unique_ptr<Chat> load (const juce::String& id) const;
        bool save (const Chat&);
        /** Moves the chat to the recycle bin. */
        void remove (const juce::String& id);

    private:
        juce::File fileFor (const juce::String& id) const   { return folder.getChildFile (id + ".chat"); }
        void notePlace() const;
        void refresh();

        juce::File root, folder, projectFile;
        std::vector<ChatInfo> chats;
    };
}
