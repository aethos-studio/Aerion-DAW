#pragma once
#include <JuceHeader.h>
#include "ChatStore.h"
#include "Conversation.h"
#include "KeyStore.h"

namespace Aerion::Assistant
{
    /** Sends one request at a time, off the message thread. */
    struct Transport
    {
        virtual ~Transport() = default;
        /** `wanted` turning false before the request starts keeps it from starting. */
        virtual HttpResponse send (const HttpRequest&, const std::atomic<bool>& wanted) = 0;
        /** Ends the request that is running, from another thread. Set `wanted` to false first. */
        virtual void cancel() = 0;
    };
    std::unique_ptr<Transport> httpTransport();

    /** The assistant: a chat with the user's own account at an AI provider,
        whose answers can act on the open project. Off, with no thread and no
        connection, until the user enters an API key. The setup belongs to the
        user, not to a project. Tells its listeners about every change.
        Message thread only. */
    class Session : public juce::ChangeBroadcaster, private juce::Thread
    {
    public:
        Session (AudioEngineManager&, juce::PropertiesFile* settings,
                 std::unique_ptr<KeyStore> = systemKeyStore(), std::unique_ptr<Transport> = httpTransport());
        ~Session() override;

        Confirm confirm;                          // asks before something is deleted; without it nothing is
        std::function<void()> onProjectChanged;   // after each tool that may have changed something

        //==============================================================================
        bool isSetUp() const noexcept                       { return ready; }
        Provider getProvider() const noexcept               { return provider; }
        const juce::String& getModel() const noexcept       { return model; }
        juce::String getModelName() const;
        const juce::Array<Model>& getModels() const         { return models; }

        /** Checks the key with the provider and keeps it when it is accepted. */
        void setUp (Provider, const juce::String& key);
        const juce::String& getSetupProblem() const         { return setupProblem; }
        /** Forgets the key and closes the chat. */
        void removeKey();
        /** Starts a new chat with another of getModels(). */
        void setModel (const juce::String& id);

        //==============================================================================
        using Entry = Assistant::Entry;
        const std::vector<Entry>& getEntries() const        { return entries; }

        void send (const juce::String& text);
        void stop();
        void newChat();
        bool isBusy() const noexcept                        { return busy; }
        const juce::String& getActivity() const             { return activity; }

        //==============================================================================
        /** Keeps chats in this folder from now on, those of the open project first.
            Until then, and in tests, a chat is gone when it is closed. */
        void keepChatsIn (const juce::File& folder);
        /** Another project is open; `file` is none for one without a name. The chat
            stays with the project it is about. */
        void projectOpened (const juce::File& file);
        /** Call before the project is saved as `file`. A second file made from
            `previous` gets copies of its chats. */
        void projectSavedAs (const juce::File& file, const juce::File& previous);

        /** The chats about the open project, the last one first. */
        const std::vector<ChatInfo>& getChats() const;
        const juce::String& getChatId() const noexcept      { return chatId; }
        juce::String getChatTitle() const;
        /** Changes whenever another chat is shown. */
        int getChatNumber() const noexcept                  { return chatNumber; }
        /** Goes on with one of getChats(). */
        void resume (const juce::String& id);
        void deleteChat (const juce::String& id);

    private:
        using Live = std::shared_ptr<std::atomic<bool>>;

        void run() override;
        void start (std::function<void (Live)> work, const juce::String& firstActivity);
        void finish();
        void onMessageThread (std::function<void (Session&)>);
        void add (Entry::Kind, const juce::String&);
        void loadModels();
        void closeChat();
        void saveChat();
        void switchProject (const juce::File&);
        HttpResponse sendWithRetries (const HttpRequest&, const Live&);
        void converse (const juce::String& key, const Live&);
        ToolResult callTool (const ToolCall&, const Live&);

        AudioEngineManager& engine;
        juce::PropertiesFile* settings;
        std::unique_ptr<KeyStore> keys;
        std::unique_ptr<Transport> transport;

        Provider provider = Provider::claude;
        juce::String model, setupProblem, activity;
        juce::Array<Model> models;
        bool ready = false, busy = false;
        std::vector<Entry> entries;

        std::unique_ptr<Conversation> conversation;   // the worker's while busy
        std::unique_ptr<ChatStore> chats;
        juce::String chatId = juce::Uuid().toString();
        int chatNumber = 0;
        std::optional<juce::File> nextProject;        // opened while the last turn was still ending
        std::function<void (Live)> work;
        Live live;                                    // false once the running turn is stopped
        tracktion::SafeSelectable<tracktion::Edit> knownProject;   // the one get_project last described

        JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
        juce::WeakReference<Session> self { this };   // made here, on the message thread, for the worker to copy
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
    };
}
