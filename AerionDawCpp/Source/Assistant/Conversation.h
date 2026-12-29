#pragma once
#include <JuceHeader.h>
#include "AssistantTools.h"

namespace Aerion::Assistant
{
    enum class Provider { claude, openAI, gemini };
    inline constexpr Provider kProviders[] = { Provider::claude, Provider::openAI, Provider::gemini };

    juce::String providerId (Provider);         // for the settings and the key store
    juce::String providerName (Provider);       // "Anthropic", "OpenAI", "Google"
    juce::String defaultModel (Provider);

    struct Model
    {
        juce::String id, name;
        bool operator== (const Model& o) const   { return id == o.id && name == o.name; }
    };

    struct ToolCall
    {
        juce::String id, name;
        juce::var arguments;
    };

    struct HttpRequest
    {
        juce::String url, headers;
        juce::String body;        // POST when not empty, else GET
        int timeoutMs = 300000;   // an answer that takes thought can take minutes
    };

    struct HttpResponse
    {
        int status = 0;           // 0: no answer
        juce::String body;
        int retryAfterSeconds = 0;
    };

    HttpRequest modelsRequest (Provider, const juce::String& key);
    /** The models of the list that can chat and use tools, the default first. */
    juce::Array<Model> parseModels (Provider, const juce::var& response);
    /** What went wrong, for the user. */
    juce::String explain (Provider, const HttpResponse&);

    /** The history with only its last `keep` pictures; the others become a few words. */
    juce::Array<juce::var> withoutPictures (const juce::Array<juce::var>& history, int keep);

    /** One chat in the provider's own format: what is sent, and what an answer
        means. The history only ever grows: the providers check that earlier
        parts come back as they were. */
    class Conversation
    {
    public:
        /** `past` is the getHistory() of an earlier chat with the same provider and model. */
        Conversation (Provider p, juce::String modelId, juce::Array<juce::var> past = {})
            : provider (p), model (std::move (modelId)), history (std::move (past)) {}

        Provider getProvider() const noexcept             { return provider; }
        const juce::String& getModel() const noexcept     { return model; }

        void addUser (const juce::String& text);
        /** What another model said earlier: its words only. */
        void addAssistant (const juce::String& text);
        HttpRequest request (const juce::String& key) const;

        struct Step
        {
            juce::String text;              // what the assistant says
            juce::Array<ToolCall> calls;    // tools to run before asking again
            juce::String problem;           // why it stopped short, for the user
            juce::String note;
        };
        /** Takes in the body of a successful answer. */
        Step accept (const juce::var& response);
        /** One result for every call of the last step, in any order. */
        void addResults (const std::vector<std::pair<ToolCall, ToolResult>>& results);

        const juce::Array<juce::var>& getHistory() const   { return history; }

    private:
        Step acceptClaude (const juce::var&);
        Step acceptOpenAI (const juce::var&);
        Step acceptGemini (const juce::var&);

        Provider provider;
        juce::String model;
        juce::Array<juce::var> history;
    };
}
