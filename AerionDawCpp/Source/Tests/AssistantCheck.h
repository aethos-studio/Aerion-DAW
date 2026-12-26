#pragma once

// The assistant from a typed message to a changed project, with made-up answers
// instead of a provider: AerionBench has the message loop this needs. With a
// folder, also renders the panel into it.

#include "../Views/AssistantPanel.h"
#include "MessagePump.h"
#include <deque>

inline int runAssistantChecks (AudioEngineManager& engine, const std::function<void (juce::Component&, const juce::String&)>& snapshot)
{
    using namespace Aerion::Assistant;
    using Kind = Session::Entry::Kind;
    int failures = 0;
    auto check = [&failures] (const juce::String& name, bool ok, const juce::String& detail = {})
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << (detail.isNotEmpty() ? " (" + detail + ")" : juce::String()) << std::endl;
        failures += ok ? 0 : 1;
    };

    struct Script : Aerion::Assistant::Transport
    {
        HttpResponse send (const HttpRequest& r, const std::atomic<bool>& wanted) override
        {
            const juce::ScopedLock sl (lock);
            sent.push_back (r);
            if (answers.empty())   // like a provider that takes its time
            {
                while (wanted) { const juce::ScopedUnlock ul (lock); juce::Thread::sleep (5); }
                return {};
            }
            auto a = answers.front();
            answers.pop_front();
            return a;
        }
        void cancel() override {}
        juce::CriticalSection lock;
        std::deque<HttpResponse> answers;
        std::vector<HttpRequest> sent;
    };

    auto ownedScript = std::make_unique<Script>();
    auto& script = *ownedScript;
    auto ownedKeys = std::make_unique<MemoryKeyStore>();
    auto& keys = *ownedKeys;

    const juce::TemporaryFile settingsFile;
    juce::PropertiesFile settings (settingsFile.getFile(), {});
    Session session (engine, &settings, std::move (ownedKeys), std::move (ownedScript));
    AssistantPanel panel (session);
    Browser browser (engine);
    browser.setBounds (0, 0, 270, 620);
    browser.setAssistant (&panel);
    browser.showAssistant();

    auto pump = [] (int ms = 20)
    {
        pumpMessages (ms);
    };
    auto settle = [&] { for (int i = 0; i < 250 && session.isBusy(); ++i) pump(); pump(); };
    auto claude = [] (const juce::String& content, const char* reason)
    {
        return HttpResponse { 200, "{\"content\":[" + content + "],\"stop_reason\":\"" + reason + "\"}" };
    };
    auto use = [] (const juce::String& id, const juce::String& name, const juce::String& input)
    {
        return "{\"type\":\"tool_use\",\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"input\":" + input + "}";
    };
    auto says = [] (const juce::String& t)   { return "{\"type\":\"text\",\"text\":\"" + t + "\"}"; };
    auto last = [&]   { return session.getEntries().empty() ? juce::String() : session.getEntries().back().text; };

    pump();
    check ("assistant: not set up at first", ! session.isSetUp() && script.sent.empty());
    if (snapshot) snapshot (browser, "assistant_setup");

    // Google's key: chosen, set up, there next time, and forgotten again.
    for (auto* child : panel.getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == "GEMINI" && b->onClick)
            b->onClick();
    pump();
    if (snapshot) snapshot (browser, "assistant_gemini");
    script.answers.push_back ({ 200, R"({"models":[{"name":"models/gemini-helium","displayName":"Gemini Helium"}]})" });
    session.setUp (Provider::gemini, "g-key");
    settle();
    {
        Session again (engine, &settings, std::make_unique<MemoryKeyStore>(), std::make_unique<Script>());
        check ("assistant: Gemini is set up and kept", session.isSetUp() && keys.load ("google") == "g-key"
                   && again.getProvider() == Provider::gemini && again.getModelName() == "Gemini Helium");
    }
    session.removeKey();
    for (auto* child : panel.getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == "CLAUDE" && b->onClick)
            b->onClick();
    pump();

    script.answers.push_back ({ 401, "{}" });
    session.setUp (Provider::claude, "wrong");
    settle();
    check ("assistant: a refused key is not kept", ! session.isSetUp() && keys.keys.empty() && session.getSetupProblem().isNotEmpty());
    if (snapshot) snapshot (browser, "assistant_refused");

    script.answers.push_back ({ 200, R"({"data":[{"id":"claude-haiku-5-5","display_name":"Claude Haiku 5.5"},{"id":"claude-opus-5-6","display_name":"Claude Opus 5.6"}]})" });
    session.setUp (Provider::claude, " test-key-123 ");
    settle();
    settings.saveIfNeeded();
    check ("assistant: set up, key only in the key store",
           session.isSetUp() && session.getModelName() == "Claude Opus 5.6" && keys.load ("anthropic") == "test-key-123"
               && ! settingsFile.getFile().loadFileAsString().contains ("test-key-123"));
    {
        Session again (engine, &settings, std::make_unique<MemoryKeyStore>(), std::make_unique<Script>());
        check ("assistant: the setup is there next time", again.isSetUp() && again.getModelName() == "Claude Opus 5.6");
    }
    if (snapshot) snapshot (browser, "assistant_empty");

    // Out into a window and back, twice, as DETACH and DOCK do.
    {
        bool ok = true;
        for (int i = 0; i < 2; ++i)
        {
            browser.setAssistant (nullptr);
            panel.setDetached (true);
            panel.setVisible (true);
            {
                Aerion::PanelWindow window ("Assistant - Aerion DAW", nullptr, {});
                window.setContentNonOwned (&panel, false);
                window.setSize (420, 520);
                ok = ok && window.getContentComponent() == &panel && panel.isVisible() && panel.getWidth() > 400;
                if (snapshot && i == 0) snapshot (window, "assistant_window");
                window.clearContentComponent();
            }
            panel.setDetached (false);
            browser.setAssistant (&panel);
            browser.showAssistant();
            ok = ok && panel.getParentComponent() == &browser && panel.isVisible() && panel.getWidth() < 270;
        }
        check ("assistant: detach and dock", ok);
    }

    // Read the project, rename a track, answer.
    auto* track = engine.addAudioTrack();
    const auto id = track->itemID.toString();
    int refreshed = 0;
    session.onProjectChanged = [&refreshed] { ++refreshed; };
    script.answers.push_back (claude (use ("t0", "update_track", "{\"track_id\":\"" + id + "\",\"name\":\"Too early\"}"), "tool_use"));
    script.answers.push_back (claude (use ("t1", "get_project", "{}"), "tool_use"));
    script.answers.push_back (claude (use ("t2", "update_track", "{\"track_id\":\"" + id + "\",\"name\":\"Snare\",\"colour\":\"#d94b4b\"}")
                                      + "," + use ("t3", "update_track", "{\"track_id\":\"nope\",\"name\":\"X\"}"), "tool_use"));
    script.answers.push_back (claude (says ("I named the track Snare and coloured it red."), "end_turn"));
    const auto before = script.sent.size();
    session.send ("Name the new track Snare and make it red");
    settle();
    check ("assistant: tools need the project read first", track->getName() != "Too early" && script.sent[before + 1].body.contains ("Call get_project first"));
    check ("assistant: a tool changes the project", track->getName() == "Snare" && refreshed >= 1, track->getName());
    check ("assistant: a wrong id is told to the model", script.sent.back().body.contains ("\"is_error\": true") || script.sent.back().body.contains ("\"is_error\":true"));
    check ("assistant: its answer is shown", last().startsWith ("I named") && ! session.isBusy(), last());

    // Deleting asks; no means no, yes deletes.
    juce::String asked;
    bool answer = false;
    session.confirm = [&] (const juce::String& title, const juce::String&, const juce::String&, std::function<void (bool)> done) { asked = title; done (answer); };
    for (bool yes : { false, true })
    {
        answer = yes;
        script.answers.push_back (claude (use (yes ? "d2" : "d1", "delete_tracks", "{\"track_ids\":[\"" + id + "\"]}"), "tool_use"));
        script.answers.push_back (claude (says ("Done."), "end_turn"));
        session.send ("Delete it");
        settle();
        check (yes ? "assistant: yes deletes" : "assistant: no keeps the track", (engine.findTrackById (id) == nullptr) == yes && asked == "Delete 1 track?", asked);
    }
    script.answers.push_back ({ 400, R"({"error":{"message":"bad"}})" });
    session.send ("Which tracks have no plugins?");
    settle();
    check ("assistant: an error is shown", session.getEntries().back().kind == Kind::problem && last().contains ("bad"), last());
    if (snapshot) snapshot (browser, "assistant_chat");

    // Stop while waiting, then go on.
    session.send ("Take your time");
    pump (60);
    const bool wasBusy = session.isBusy();
    if (snapshot) snapshot (browser, "assistant_busy");
    session.stop();
    settle();
    check ("assistant: Stop ends the wait", wasBusy && ! session.isBusy() && last() == "Stopped", last());

    // Stop while the delete question is open: a late yes counts for nothing.
    auto* kept = engine.addAudioTrack();
    const auto keptId = kept->itemID.toString();
    std::function<void (bool)> late;
    session.confirm = [&] (const juce::String&, const juce::String&, const juce::String&, std::function<void (bool)> done) { late = std::move (done); };
    script.answers.push_back (claude (use ("d3", "delete_tracks", "{\"track_ids\":[\"" + keptId + "\"]}"), "tool_use"));
    session.send ("Delete the other one");
    for (int i = 0; i < 100 && late == nullptr; ++i) pump();
    session.stop();
    settle();
    if (late) late (true);
    pump();
    check ("assistant: a yes after Stop deletes nothing", late != nullptr && engine.findTrackById (keptId) != nullptr);
    script.answers.push_back (claude (says ("Fine."), "end_turn"));
    session.send ("Never mind");
    settle();
    check ("assistant: goes on after Stop", last() == "Fine." && script.sent.back().body.contains ("The user pressed Stop"));

    // Measuring: a tone at -6 dBFS on a track in a folder, its fader at +12 dB
    // for a level above full scale, and Stop in the middle of a long one.
    {
        const juce::TemporaryFile toneFile (".wav");
        {
            juce::AudioBuffer<float> b (2, 48000 * 20);
            for (int i = 0; i < b.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 997.0 * i / 48000.0));
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (toneFile.getFile().createOutputStream().release(), 48000.0, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        auto* tone = engine.addAudioTrack();
        auto* folder = engine.addFolderTrack();
        engine.insertAudioClipOnTrack (tone, toneFile.getFile(), 0.0);
        engine.moveTrackAfter (tone, nullptr, folder);
        engine.syncFolderRouting();
        const auto toneId = tone->itemID.toString();
        auto* other = engine.addAudioTrack();   // soloed: measuring ignores it
        other->setSolo (true);

        auto levels = [&] (float fader)
        {
            engine.setTrackVolumeDb (tone, fader);
            juce::var got;
            bool finished = false;
            runTool (engine, "measure_mix", juce::JSON::parse ("{\"start_seconds\":1,\"end_seconds\":7,\"track_ids\":[\"" + toneId + "\"]}"), nullptr,
                     [&] (ToolResult r) { got = juce::JSON::parse (r.text); if (! got["tracks"][0].hasProperty ("lufs")) std::cout << "  measure_mix said: " << r.text << std::endl; finished = true; });
            for (int i = 0; i < 1000 && ! finished; ++i) pump();
            if (! finished) std::cout << "  measure_mix did not finish" << std::endl;
            return got;
        };
        const auto level = levels (0.0f);
        check ("assistant: measures a track in a folder", std::abs ((double) level["tracks"][0]["lufs"] + 6.0) < 0.3 && ! level["mix"]["silent"].isBool(),
               level["tracks"][0]["lufs"].toString() + " LUFS");
        const auto loud = levels (12.0f);
        check ("assistant: measures above full scale", std::abs ((double) loud["tracks"][0]["true_peak_db"] - 6.0) < 0.3, loud["tracks"][0]["true_peak_db"].toString() + " dB");
        check ("assistant: a measurement ends", engine.activeMeasurement == nullptr);

        // At once, while the render starts, and in the middle of it: the render
        // needs the message thread at times, which must not wait for it then.
        bool ran = true, ended = true;
        for (int wait : { 0, 3, 60, 700 })
        {
            script.answers.push_back (claude (use ("m0", "get_project", "{}"), "tool_use"));
            script.answers.push_back (claude (use ("m1", "measure_mix", "{\"start_seconds\":0,\"end_seconds\":60}"), "tool_use"));
            session.send ("Measure it");
            for (int i = 0; i < 400 && engine.activeMeasurement == nullptr; ++i) pump (1);
            pump (wait);
            ran = ran && engine.activeMeasurement != nullptr;
            session.stop();
            settle();
            ended = ended && engine.activeMeasurement == nullptr && ! session.isBusy();
        }
        check ("assistant: Stop ends a measurement", ran && ended);
        engine.deleteTracks ({ static_cast<tracktion::Track*> (folder), other });
    }

    // Refract as macOS offers it: off until it is turned on in its window.
    {
        Aerion::AI::ModelRegistry registry;
        ModelManagerWindow::Content models (registry);
        bool told = false;
        models.onChoice = [&] (bool on) { told = on; };
        const bool wasHere = std::exchange (ModelManagerWindow::chosenHere, true), wasOn = std::exchange (ModelManagerWindow::turnedOn, false);
        const bool installed = ModelManagerWindow::missing().isEmpty();
        const bool off = ModelManagerWindow::runtimeProblem().isNotEmpty();
        models.setBounds (0, 0, 580, 392);
        if (snapshot) snapshot (models, "refract_choice_off");
        if (installed)
            models.toggleChoice();
        if (snapshot) snapshot (models, "refract_choice_on");
        check ("Refract on macOS: off until turned on", off && told == installed && ModelManagerWindow::runtimeProblem().isEmpty() == installed,
               installed ? "" : "not installed here");
        ModelManagerWindow::chosenHere = wasHere;
        ModelManagerWindow::turnedOn = wasOn;
    }

    session.removeKey();
    pump();
    check ("assistant: removing the key forgets it", ! session.isSetUp() && keys.load ("anthropic").isEmpty() && session.getEntries().empty());

    browser.setAssistant (nullptr);
    engine.deleteTrack (engine.findTrackById (keptId));
    return failures;
}
