#include "Assistant.h"
#include "../AudioEngine.h"

namespace Aerion::Assistant
{
    //==============================================================================
    namespace
    {
        struct WebTransport : Transport
        {
            HttpResponse send (const HttpRequest& request, const std::atomic<bool>& wanted) override
            {
                HttpResponse out;
                juce::URL url (request.url);
                if (request.body.isNotEmpty())
                    url = url.withPOSTData (request.body);

                juce::WebInputStream stream (url, false);
                stream.withExtraHeaders (request.headers)
                      .withConnectionTimeout (request.timeoutMs)
                      .withNumRedirectsToFollow (0);   // the key goes to this address only
                {
                    const juce::ScopedLock sl (lock);
                    if (! wanted)
                        return out;
                    active = &stream;
                }

                if (stream.connect (nullptr))
                {
                    juce::MemoryOutputStream body;
                    char buffer[16384];
                    for (int n; (n = stream.read (buffer, (int) sizeof (buffer))) > 0 && body.getDataSize() < 32 * 1024 * 1024;)
                        body.write (buffer, (size_t) n);
                    out.status = stream.getStatusCode();
                    out.body = body.toUTF8();
                    const auto headers = stream.getResponseHeaders();
                    out.retryAfterSeconds = headers.getValue ("retry-after", {}).getIntValue();
                }

                const juce::ScopedLock sl (lock);
                active = nullptr;
                return out;
            }

            void cancel() override
            {
                const juce::ScopedLock sl (lock);
                if (active != nullptr)
                    active->cancel();
            }

            juce::CriticalSection lock;
            juce::WebInputStream* active = nullptr;
        };

        constexpr const char* kProviderKey = "assistant.provider";
        constexpr const char* kModelKey    = "assistant.model";
        constexpr const char* kModelsKey   = "assistant.models";
        constexpr int kMaxRounds = 40;   // of tools for one message, so that nothing runs on unseen at the user's cost
    }

    std::unique_ptr<Transport> httpTransport()   { return std::make_unique<WebTransport>(); }

    //==============================================================================
    Session::Session (AudioEngineManager& e, juce::PropertiesFile* s, std::unique_ptr<KeyStore> k, std::unique_ptr<Transport> t)
        : juce::Thread ("Aerion assistant"), engine (e), settings (s), keys (std::move (k)), transport (std::move (t))
    {
        if (settings == nullptr)
            return;
        const auto saved = settings->getValue (kProviderKey);
        for (auto p : kProviders)
            if (saved == providerId (p))
            {
                ready = true;
                provider = p;
            }
        model = settings->getValue (kModelKey, defaultModel (provider));
        loadModels();
    }

    Session::~Session()
    {
        if (live != nullptr)
            *live = false;
        transport->cancel();
        waitForThreadToExit (-1);
        if (busy)
            saveChat();
        if (chats != nullptr)
            chats->forgetUntitled();
    }

    void Session::loadModels()
    {
        models.clear();
        for (auto& line : juce::StringArray::fromLines (settings->getValue (kModelsKey)))
            if (line.contains ("\t"))
                models.add ({ line.upToFirstOccurrenceOf ("\t", false, false), line.fromFirstOccurrenceOf ("\t", false, false) });
    }

    juce::String Session::getModelName() const
    {
        for (auto& m : models)
            if (m.id == model)
                return m.name;
        return model;
    }

    //==============================================================================
    void Session::start (std::function<void (Live)> newWork, const juce::String& firstActivity)
    {
        jassert (! busy);
        waitForThreadToExit (-1);   // the last one has nothing left to do
        busy = true;
        activity = firstActivity;
        live = std::make_shared<std::atomic<bool>> (true);
        work = std::move (newWork);
        startThread();
        sendChangeMessage();
    }

    void Session::run()
    {
        const auto turn = live;
        work (turn);
        onMessageThread ([] (Session& s) { s.finish(); });
    }

    void Session::finish()
    {
        busy = false;
        activity.clear();
        saveChat();
        if (const auto next = std::exchange (nextProject, std::nullopt))
            switchProject (*next);
        sendChangeMessage();
    }

    void Session::onMessageThread (std::function<void (Session&)> f)
    {
        juce::MessageManager::callAsync ([ref = self, f = std::move (f)]
        {
            if (auto* s = ref.get())
                f (*s);
        });
    }

    void Session::add (Entry::Kind kind, const juce::String& text)
    {
        entries.push_back ({ kind, text });
        sendChangeMessage();
    }

    HttpResponse Session::sendWithRetries (const HttpRequest& request, const Live& turn)
    {
        for (int attempt = 0;; ++attempt)
        {
            const auto r = transport->send (request, *turn);
            const bool passing = (r.status == 429 && ! r.body.contains ("insufficient_quota") && ! r.body.contains ("quota_exceeded")) || r.status == 500 || r.status == 503 || r.status == 529;
            if (! passing || attempt == 2 || r.retryAfterSeconds > 30)
                return r;

            const int waitMs = juce::jmax (r.retryAfterSeconds * 1000, attempt == 0 ? 2000 : 8000);
            for (int waited = 0; waited < waitMs && *turn; waited += 50)
                juce::Thread::sleep (50);
            if (! *turn)
                return r;
        }
    }

    //==============================================================================
    void Session::setUp (Provider p, const juce::String& typed)
    {
        if (busy)
            return;
        const auto key = typed.trim();
        setupProblem.clear();

        // It goes into a request header: nothing but plain characters.
        bool plain = key.isNotEmpty();
        for (auto c = key.getCharPointer(); ! c.isEmpty(); ++c)
            plain = plain && *c > ' ' && *c < 127;
        if (! plain)
        {
            setupProblem = key.isEmpty() ? "Paste your API key first." : "This does not look like an API key.";
            sendChangeMessage();
            return;
        }

        start ([this, p, key] (Live turn)
        {
            const auto r = transport->send (modelsRequest (p, key), *turn);
            if (! *turn)
                return;
            const auto found = r.status == 200 ? parseModels (p, juce::JSON::parse (r.body)) : juce::Array<Model>();
            const auto problem = r.status != 200 ? explain (p, r)
                               : found.isEmpty() ? "This key has no models Refract can use." : juce::String();

            onMessageThread ([p, key, found, problem] (Session& s)
            {
                s.setupProblem = problem;
                if (problem.isEmpty() && ! s.keys->save (providerId (p), key))
                    s.setupProblem = "The key works, but it could not be stored on this computer.";
                if (s.setupProblem.isNotEmpty())
                    return;

                bool keepModel = s.ready && s.provider == p;
                if (keepModel)
                {
                    keepModel = false;
                    for (auto& m : found)
                        keepModel = keepModel || m.id == s.model;
                }
                if (s.ready && s.provider != p)
                    s.keys->remove (providerId (s.provider));   // one key at a time: the one in use
                if (! keepModel)
                {
                    s.model = found.getReference (0).id;
                    s.closeChat();
                }
                s.provider = p;
                s.models = found;
                s.ready = true;

                if (s.settings != nullptr)
                {
                    juce::StringArray lines;
                    for (auto& m : found)
                        lines.add (m.id + "\t" + m.name);
                    s.settings->setValue (kProviderKey, providerId (p));
                    s.settings->setValue (kModelKey, s.model);
                    s.settings->setValue (kModelsKey, lines.joinIntoString ("\n"));
                    s.settings->saveIfNeeded();
                }
            });
        }, "Checking the key...");
    }

    void Session::removeKey()
    {
        if (busy)
            return;
        keys->remove (providerId (provider));
        ready = false;
        models.clear();
        setupProblem.clear();
        if (settings != nullptr)
        {
            for (auto* k : { kProviderKey, kModelKey, kModelsKey })
                settings->removeValue (k);
            settings->saveIfNeeded();
        }
        newChat();
    }

    void Session::setModel (const juce::String& id)
    {
        if (busy || id == model)
            return;
        model = id;
        if (settings != nullptr)
            settings->setValue (kModelKey, id);
        newChat();   // a model cannot always read what another one left in the history
    }

    void Session::newChat()
    {
        if (busy)
            return;
        closeChat();
        sendChangeMessage();
    }

    void Session::closeChat()
    {
        conversation = nullptr;
        entries.clear();
        knownProject = nullptr;
        chatId = juce::Uuid().toString();
        ++chatNumber;
    }

    //==============================================================================
    void Session::keepChatsIn (const juce::File& folder)
    {
        jassert (! busy);
        chats = std::make_unique<ChatStore> (folder);
        switchProject ({});
        sendChangeMessage();
    }

    void Session::projectOpened (const juce::File& file)
    {
        if (busy && conversation != nullptr)
        {
            nextProject = file;   // once the turn has ended and is saved with its own project
            stop();
            return;
        }
        switchProject (file);
        sendChangeMessage();
    }

    void Session::switchProject (const juce::File& file)
    {
        closeChat();
        if (chats == nullptr)
            return;
        chats->forgetUntitled();
        // A project from before chats were kept, or not saved since its first one.
        if (! engine.isProjectIdSaved() && file != juce::File())
            if (const auto id = chats->findProject (file); id.isNotEmpty())
                engine.setProjectId (id);
        chats->open (engine.getProjectId(), file);
    }

    void Session::projectSavedAs (const juce::File& file, const juce::File& previous)
    {
        if (previous != juce::File() && previous != file)
            engine.setProjectId (juce::Uuid().toString());
        if (chats != nullptr)
            chats->moveTo (engine.getProjectId(), file);
        sendChangeMessage();
    }

    const std::vector<ChatInfo>& Session::getChats() const
    {
        static const std::vector<ChatInfo> none;
        return chats != nullptr ? chats->getChats() : none;
    }

    juce::String Session::getChatTitle() const
    {
        for (auto& e : entries)
            if (e.kind == Entry::Kind::user)
            {
                const auto line = e.text.replaceCharacters ("\r\n\t", "   ").trim();
                return line.length() > 80 ? line.substring (0, 80).trimEnd() + "..." : line;
            }
        return {};
    }

    void Session::saveChat()
    {
        if (chats == nullptr || conversation == nullptr || entries.empty())
            return;
        Chat chat;
        chat.info = { chatId, getChatTitle(), providerId (conversation->getProvider()), conversation->getModel(), juce::Time::getCurrentTime() };
        chat.entries = entries;
        chat.history = withoutPictures (conversation->getHistory(), 0);   // they are large, and out of date by then
        if (! chats->save (chat))
            juce::Logger::writeToLog ("Refract: a chat could not be saved");
    }

    void Session::resume (const juce::String& id)
    {
        if (busy || ! ready || chats == nullptr || id == chatId)
            return;
        const auto chat = chats->load (id);
        if (chat == nullptr)
            return;

        closeChat();
        chatId = id;
        entries = chat->entries;

        bool same = false;   // the model that wrote it can still be used
        for (auto& m : models)
            same = same || (chat->info.provider == providerId (provider) && m.id == chat->info.model);
        if (same && ! chat->history.isEmpty())
        {
            model = chat->info.model;
            if (settings != nullptr)
                settings->setValue (kModelKey, model);
            conversation = std::make_unique<Conversation> (provider, model, chat->history);
        }
        else
        {
            // A model cannot always read what another one left: it gets the words.
            conversation = std::make_unique<Conversation> (provider, model);
            for (auto& e : entries)
            {
                if (e.kind == Entry::Kind::user)             conversation->addUser (e.text);
                else if (e.kind == Entry::Kind::assistant)   conversation->addAssistant (e.text);
            }
        }
        sendChangeMessage();
    }

    void Session::deleteChat (const juce::String& id)
    {
        if (busy)
            return;
        if (chats != nullptr)
            chats->remove (id);
        if (id == chatId)
            closeChat();
        sendChangeMessage();
    }

    //==============================================================================
    void Session::send (const juce::String& typed)
    {
        const auto text = typed.trim();
        if (busy || ! ready || text.isEmpty())
            return;

        const auto key = keys->load (providerId (provider));
        if (key.isEmpty())
        {
            ready = false;
            setupProblem = "The API key is no longer stored on this computer. Enter it again.";
            sendChangeMessage();
            return;
        }

        if (conversation == nullptr)
            conversation = std::make_unique<Conversation> (provider, model);
        conversation->addUser (text);
        entries.push_back ({ Entry::Kind::user, text });
        start ([this, key] (Live turn) { converse (key, turn); }, "Thinking...");
    }

    void Session::stop()
    {
        if (! busy || live == nullptr || ! *live)
            return;
        *live = false;
        activity = "Stopping...";
        transport->cancel();
        engine.activeMeasurement = nullptr;
        engine.activeWindowUse = nullptr;
        sendChangeMessage();
    }

    void Session::converse (const juce::String& key, const Live& turn)
    {
        auto say = [this] (Entry::Kind kind, const juce::String& text)
        {
            if (text.isNotEmpty())
                onMessageThread ([kind, text] (Session& s) { s.add (kind, text); });
        };

        for (int round = 0; round < kMaxRounds; ++round)
        {
            const auto response = sendWithRetries (conversation->request (key), turn);
            if (! *turn)
                return say (Entry::Kind::step, "Stopped");
            if (response.status != 200)
                return say (Entry::Kind::problem, explain (provider, response));

            const auto step = conversation->accept (juce::JSON::parse (response.body));
            say (Entry::Kind::step, step.note);
            say (Entry::Kind::assistant, step.text);
            say (Entry::Kind::problem, step.problem);
            if (step.calls.isEmpty())
                return;

            // Every call gets a result, also after Stop: the history must stay whole.
            std::vector<std::pair<ToolCall, ToolResult>> results;
            for (auto& call : step.calls)
                results.push_back ({ call, *turn ? callTool (call, turn) : ToolResult { "The user pressed Stop. This was not done.", true } });
            conversation->addResults (results);
            if (! *turn)
                return say (Entry::Kind::step, "Stopped");
            onMessageThread ([] (Session& s) { if (*s.live) { s.activity = "Thinking..."; s.sendChangeMessage(); } });
        }
        say (Entry::Kind::problem, "This took more steps than expected, so Refract paused. Say \"go on\" to continue.");
    }

    ToolResult Session::callTool (const ToolCall& call, const Live& turn)
    {
        struct Pending
        {
            juce::WaitableEvent finished { true };
            juce::CriticalSection lock;
            ToolResult result;
        };
        auto pending = std::make_shared<Pending>();
        const Reply reply = [pending] (ToolResult r)
        {
            {
                const juce::ScopedLock sl (pending->lock);
                pending->result = std::move (r);
            }
            pending->finished.signal();
        };

        onMessageThread ([call, turn, reply] (Session& s)
        {
            if (! *turn)
                return reply ({ "The user pressed Stop. This was not done.", true });

            const auto* tool = findTool (call.name);
            s.activity = (tool != nullptr ? tool->title : call.name) + "...";
            s.sendChangeMessage();

            // Ids are only good in the project they came from.
            auto* open = &s.engine.getEdit();
            if (call.name == "get_project")
                s.knownProject = open;
            else if (s.knownProject.get() != open)
                return reply ({ "Another project may be open now. Call get_project first, then use its ids.", true });

            // An answer given after Stop counts as no.
            const Confirm ask = [&s, turn] (const juce::String& title, const juce::String& message, const juce::String& yes, std::function<void (bool)> done)
            {
                if (s.confirm == nullptr)
                    return done (false);
                s.confirm (title, message, yes, [done, turn, ref = s.self, open = s.knownProject] (bool ok)
                {
                    done (ok && *turn && ref != nullptr && open.get() == &ref->engine.getEdit());
                });
            };

            runTool (s.engine, call.name, call.arguments, ask, [reply, tool, ref = s.self] (ToolResult r)
            {
                if (auto* session = ref.get())
                {
                    if (tool != nullptr && ! r.isError)
                        session->add (Entry::Kind::step, tool->title);
                    if (tool != nullptr && ! tool->readOnly && session->onProjectChanged != nullptr)
                        session->onProjectChanged();
                }
                reply (std::move (r));
            });
        });

        while (! pending->finished.wait (50))
            if (! *turn)
                return { "The user pressed Stop. This was not done.", true };

        const juce::ScopedLock sl (pending->lock);
        return pending->result;
    }
}
