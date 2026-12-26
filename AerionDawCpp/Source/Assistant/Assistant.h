#pragma once
#include <JuceHeader.h>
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
        /** Forgets the key and the chat. */
        void removeKey();
        /** Starts a new chat with another of getModels(). */
        void setModel (const juce::String& id);

        //==============================================================================
        struct Entry
        {
            enum class Kind { user, assistant, step, problem };
            Kind kind;
            juce::String text;
        };
        const std::vector<Entry>& getEntries() const        { return entries; }

        void send (const juce::String& text);
        void stop();
        void newChat();
        bool isBusy() const noexcept                        { return busy; }
        const juce::String& getActivity() const             { return activity; }

    private:
        using Live = std::shared_ptr<std::atomic<bool>>;

        void run() override;
        void start (std::function<void (Live)> work, const juce::String& firstActivity);
        void finish();
        void onMessageThread (std::function<void (Session&)>);
        void add (Entry::Kind, const juce::String&);
        void loadModels();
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
        std::function<void (Live)> work;
        Live live;                                    // false once the running turn is stopped
        tracktion::SafeSelectable<tracktion::Edit> knownProject;   // the one get_project last described

        JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
        juce::WeakReference<Session> self { this };   // made here, on the message thread, for the worker to copy
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
    };
}
