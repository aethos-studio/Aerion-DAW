#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../Assistant/Assistant.h"
#include "../Assistant/MixMeasurement.h"
#include "../Assistant/PluginStates.h"
#include "../Assistant/PluginWindowUse.h"
#include "../Devices/UserPresets.h"

// The assistant without a provider: the two message formats, the tools, and the
// HTTP client against a server in this test. The chat itself needs a message
// loop and is checked by AerionBench (AssistantCheck.h).

class AssistantTests final : public juce::UnitTest
{
public:
    AssistantTests() : juce::UnitTest ("Assistant", "Aerion") {}

    void runTest() override
    {
        using namespace Aerion::Assistant;
        auto parse = [] (const juce::String& s) { return juce::JSON::parse (s); };

        beginTest ("every tool has a name, a title, a description and a schema");
        {
            expect (tools().size() >= 15);
            for (auto& t : tools())
            {
                expect (t.name.isNotEmpty() && t.title.isNotEmpty() && t.description.isNotEmpty(), t.name);
                expect (t.schema["type"].toString() == "object" && t.schema["properties"].isObject(), t.name);
            }
            expect (findTool ("get_project")->readOnly);
            expect (! findTool ("delete_tracks")->readOnly);
        }

        beginTest ("Claude: request, tool calls and results");
        {
            Conversation c (Provider::claude, "claude-opus-5-6");
            c.addUser ("Hello \"there\"\n\xc3\xa4");
            const auto r = c.request ("KEY");
            const auto body = parse (r.body);
            expectEquals (r.url, juce::String ("https://api.anthropic.com/v1/messages"));
            expect (r.headers.contains ("x-api-key: KEY") && r.headers.contains ("anthropic-version: 2026-10-21"));
            expect (! r.body.contains ("KEY"));
            expectEquals (body["model"].toString(), juce::String ("claude-opus-5-6"));
            expect (body["tools"].size() == tools().size() && body["tools"][0]["input_schema"].isObject());
            expect (! body.hasProperty ("thinking") && ! body.hasProperty ("temperature") && ! body.hasProperty ("tool_choice"));

            const auto step = c.accept (parse (R"({"stop_reason":"tool_use","content":[{"type":"thinking","thinking":"","signature":"abc=="},
                {"type":"text","text":"Looking."},{"type":"tool_use","id":"a","name":"get_project","input":{}},
                {"type":"tool_use","id":"b","name":"undo","input":{}}]})"));
            expectEquals (step.text, juce::String ("Looking."));
            expectEquals (step.calls.size(), 2);
            c.addResults ({ { step.calls[0], { "{}", false } }, { step.calls[1], { "no", true } } });

            const auto next = parse (c.request ("KEY").body)["messages"];
            expectEquals (next.size(), 3);
            expectEquals (next[1]["content"][0]["signature"].toString(), juce::String ("abc=="));   // thinking goes back as it came
            expect (next[1]["content"][2]["input"].isObject());
            expectEquals (next[2]["content"].size(), 2);                                          // both results in one message
            expect ((bool) next[2]["content"][1]["is_error"]);
        }

        beginTest ("Claude: an answer cut short runs no tools and is not kept");
        {
            for (auto* reason : { "refusal", "max_tokens", "schema_enforcement_failed" })
            {
                Conversation c (Provider::claude, "claude-opus-5-6");
                c.addUser ("x");
                const auto step = c.accept (parse (juce::String (R"({"stop_reason":")") + reason + R"(","content":[{"type":"tool_use","id":"a","name":"undo","input":{}}]})"));
                expect (step.calls.isEmpty() && step.problem.isNotEmpty(), reason);
                expectEquals (c.getHistory().size(), 1);
            }
            expect (Conversation (Provider::claude, "m").accept ({}).problem.isNotEmpty());
        }

        beginTest ("Claude: options only for models that take them");
        {
            const auto old = parse (Conversation (Provider::claude, "claude-haiku-4-5").request ("k").body);
            expect (! old.hasProperty ("output_config") && ! old.hasProperty ("fallbacks"));
            const auto haiku = parse (Conversation (Provider::claude, "claude-haiku-5-5").request ("k").body);
            expect (haiku.hasProperty ("output_config") && ! haiku.hasProperty ("fallbacks"));
        }

        beginTest ("OpenAI: request, tool calls and results");
        {
            Conversation c (Provider::openAI, "gpt-6.3-astra");
            c.addUser ("Hi");
            const auto r = c.request ("KEY");
            expect (r.headers.contains ("Authorization: Bearer KEY") && ! r.body.contains ("KEY"));
            const auto body = parse (r.body);
            expect (body.hasProperty ("store") && ! (bool) body["store"]);
            expect (body["tools"][0]["type"].toString() == "function" && body["tools"][0]["parameters"].isObject());

            const auto step = c.accept (parse (R"({"status":"completed","output":[{"type":"reasoning","id":"rs_1","summary":[],"encrypted_content":"zz"},
                {"type":"function_call","id":"fc_1","call_id":"call_1","name":"update_track","arguments":"{\"track_id\":\"7\",\"pan\":-0.5}"}]})"));
            expectEquals (step.calls.size(), 1);
            expectEquals ((double) step.calls[0].arguments["pan"], -0.5);
            c.addResults ({ { step.calls[0], { "ok", false } } });
            const auto input = parse (c.request ("KEY").body)["input"];
            expectEquals (input.size(), 4);
            expectEquals (input[1]["encrypted_content"].toString(), juce::String ("zz"));
            expectEquals (input[3]["type"].toString(), juce::String ("function_call_output"));
            expectEquals (input[3]["call_id"].toString(), juce::String ("call_1"));

            const auto said = c.accept (parse (R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Done."}]}]})"));
            expect (said.text == "Done." && said.calls.isEmpty() && said.problem.isEmpty());
            expect (c.accept (parse (R"({"status":"incomplete","incomplete_details":{"reason":"max_output_tokens"},"output":[]})")).problem.isNotEmpty());
        }

        beginTest ("Gemini: request, tool calls and results");
        {
            Conversation c (Provider::gemini, "gemini-helium");
            c.addUser ("Hi");
            const auto r = c.request ("KEY");
            expectEquals (r.url, juce::String ("https://generativelanguage.googleapis.com/v1beta/interactions"));
            expect (r.headers.contains ("x-goog-api-key: KEY") && ! r.body.contains ("KEY"));
            const auto body = parse (r.body);
            expect (body.hasProperty ("store") && ! (bool) body["store"]);
            expect (body["system_instruction"].toString().isNotEmpty() && body["tools"].size() == tools().size());
            expect (body["tools"][0]["type"].toString() == "function" && body["tools"][0]["parameters"].isObject());
            expectEquals (body["input"][0]["type"].toString(), juce::String ("user_input"));
            expect (! r.body.contains ("maxItems") && ! r.body.contains ("minItems"));
            expect (Conversation (Provider::claude, "m").request ("KEY").body.contains ("maxItems"), "the shared schema keeps its limits");

            const auto step = c.accept (parse (R"({"status":"requires_action","steps":[{"type":"thought","signature":"sig=="},
                {"type":"model_output","content":[{"type":"text","text":"Looking."}]},
                {"type":"function_call","id":"a","name":"get_project","arguments":{}},
                {"type":"function_call","id":"b","name":"update_track","arguments":{"track_id":"7","pan":-0.5}}]})"));
            expect (step.text == "Looking." && step.problem.isEmpty());
            expectEquals (step.calls.size(), 2);
            expectEquals ((double) step.calls[1].arguments["pan"], -0.5);
            c.addResults ({ { step.calls[0], { "{}", false } }, { step.calls[1], { "no", true } } });
            const auto input = parse (c.request ("KEY").body)["input"];
            expectEquals (input.size(), 7);
            expectEquals (input[1]["signature"].toString(), juce::String ("sig=="));
            expect (input[3]["arguments"].isObject());
            expectEquals (input[6]["type"].toString(), juce::String ("function_result"));
            expect (input[6]["call_id"].toString() == "b" && input[6]["name"].toString() == "update_track");
            expectEquals (input[6]["result"][0]["text"].toString(), juce::String ("Error: no"));

            const auto said = c.accept (parse (R"({"status":"completed","steps":[{"type":"model_output","content":[{"type":"text","text":"Done."}]}]})"));
            expect (said.text == "Done." && said.calls.isEmpty() && said.problem.isEmpty());
            const int kept = c.getHistory().size();
            for (auto* bad : { "{}", R"({"status":"incomplete","steps":[{"type":"function_call","id":"c","name":"undo","arguments":{}}]})",
                               R"({"status":"failed","errors":[{"code":"safety","message":"Blocked."}]})" })
            {
                const auto cut = c.accept (parse (bad));
                expect (cut.calls.isEmpty() && cut.problem.isNotEmpty(), bad);
            }
            expectEquals (c.getHistory().size(), kept);

            const auto models = parseModels (Provider::gemini, parse (R"({"models":[{"name":"models/gemini-4-carbon","displayName":"Gemini Carbon"},
                {"name":"models/gemini-embedding-2"},{"name":"models/gemini-live-1"},{"name":"models/gemma-4"},{"name":"models/gemini-3.8-flash-tts"},
                {"name":"models/gemini-helium","displayName":"Gemini Helium"}]})"));
            expectEquals (models.size(), 2);
            expect (models[0].id == "gemini-helium" && models[0].name == "Gemini Helium");
            expect (explain (Provider::gemini, { 400, R"([{"error":{"code":400,"message":"API key not valid. Please pass a valid API key."}}])" }).contains ("did not accept"));
            expect (explain (Provider::gemini, { 429, R"({"error":{"code":"quota_exceeded"}})" }).contains ("per day"));
        }

        beginTest ("model lists and error messages");
        {
            const auto models = parseModels (Provider::openAI, parse (R"({"data":[{"id":"whisper-1"},{"id":"gpt-6-luna"},{"id":"gpt-6.3-astra"},{"id":"gpt-image-2"}]})"));
            expectEquals (models.size(), 2);
            expectEquals (models[0].id, juce::String ("gpt-6.3-astra"));
            expect (explain (Provider::claude, {}).contains ("internet"));
            expect (explain (Provider::claude, { 401, "{}" }).contains ("API key"));
            expect (explain (Provider::openAI, { 429, R"({"error":{"code":"insufficient_quota"}})" }).contains ("credit"));
        }

        beginTest ("chats: kept per project, found again, damaged ones left out");
        {
            const auto root = juce::File::createTempFile ("chats");
            const auto a = juce::Uuid().toString(), b = juce::Uuid().toString();
            const auto song = root.getChildFile ("Song.aerion");
            ChatStore store (root);
            store.open (a, {});
            expect (store.getChats().empty() && ! root.exists());   // looking makes nothing

            Chat chat;
            chat.info = { juce::Uuid().toString(), "Title \"x\"", "anthropic", "m", juce::Time (1000) };
            chat.entries = { { Entry::Kind::user, juce::String (juce::CharPointer_UTF8 ("Gr\xc3\xbc\xc3\x9f\nline two")) }, { Entry::Kind::step, "Read" },
                             { Entry::Kind::assistant, "Hi" }, { Entry::Kind::problem, "Oh" } };
            chat.history.add (parse (R"({"role":"user","content":[{"type":"text","text":"a\nb"},{"n":0.1,"i":12345678901,"yes":true,"no":null}]})"));
            expect (store.save (chat));
            const auto back = store.load (chat.info.id);
            expect (back != nullptr && back->entries.size() == 4);
            if (back != nullptr)
            {
                for (size_t i = 0; i < 4; ++i)
                    expect (back->entries[i].kind == chat.entries[i].kind && back->entries[i].text == chat.entries[i].text);
                expectEquals (juce::JSON::toString (back->history), juce::JSON::toString (chat.history));
                expectEquals (back->info.title, chat.info.title);
            }

            auto newer = chat;
            newer.info.id = juce::Uuid().toString();
            newer.info.changed = juce::Time (2000);
            store.save (newer);
            root.getChildFile (a).getChildFile (juce::Uuid().toString() + ".chat").replaceWithText ("{ not a chat");
            store.moveTo (a, song);
            expect (store.getChats().size() == 2 && store.getChats()[0].id == newer.info.id);
            expectEquals (store.findProject (song), a);
            expect (store.findProject (root.getChildFile ("Other.aerion")).isEmpty());

            store.open (b, {});
            expect (store.getChats().empty() && store.load (chat.info.id) == nullptr);
            expect (store.load ("..\\" + a + "\\" + chat.info.id) == nullptr);
            chat.info.id = "../x";
            expect (! store.save (chat));
            store.open (a, {});          // as after a crash: it has a place, so its chats stay
            store.forgetUntitled();
            expect (store.getChats().size() == 2);
            root.deleteRecursively();
        }

        beginTest ("a project keeps its id in its file, a new one has another");
        {
            AudioEngineManager engine;
            const juce::TemporaryFile file (".aerion");
            const auto id = engine.getProjectId();
            expect (ChatStore::isId (id) && ! engine.isProjectIdSaved());
            engine.saveProject (file.getFile());
            engine.createNewProject();
            expect (engine.getProjectId() != id);
            engine.loadProject (file.getFile());
            expect (engine.getProjectId() == id && engine.isProjectIdSaved());

            file.getFile().replaceWithText (file.getFile().loadFileAsString().replace (id, "..\\..\\somewhere"));
            engine.loadProject (file.getFile());
            expect (ChatStore::isId (engine.getProjectId()) && ! engine.isProjectIdSaved());
        }

        beginTest ("words of another model go to each provider in its form");
        {
            for (auto p : kProviders)
            {
                Conversation c (p, "m");
                c.addUser ("Hello");
                c.addAssistant ("Hi there");
                c.addUser ("Go on");
                expect (c.getHistory().size() == 3 && juce::JSON::toString (c.getHistory()[1]).contains ("Hi there"));
                expect (Conversation (p, "m", c.getHistory()).request ("k").body == c.request ("k").body);
            }
        }

        beginTest ("tools change the project, check what they are given, and can be undone");
        {
            AudioEngineManager engine;
            ToolResult got;
            bool answer = false;
            const Confirm confirm = [&] (const juce::String&, const juce::String&, const juce::String&, std::function<void (bool)> done) { done (answer); };
            auto run = [&] (const char* name, const juce::String& args)
            {
                got = {};
                runTool (engine, name, parse (args), confirm, [&] (ToolResult r) { got = r; });
                return parse (got.text);
            };

            const auto id = run ("add_track", R"({"type":"midi","name":"Bass"})")["id"].toString();
            const auto folder = run ("add_track", R"({"type":"folder","name":"Low end"})")["id"].toString();
            expect (! got.isError, got.text);
            auto withId = [&] (const juce::String& rest) { return "{\"track_id\":\"" + id + "\"" + rest + "}"; };

            const auto changed = run ("update_track", withId (R"(,"volume_db":-6,"pan":0.25,"mute":true,"colour":"#3b8ad9")"))["track"];
            expectWithinAbsoluteError ((double) changed["volume_db"], -6.0, 0.05);
            expectWithinAbsoluteError ((double) changed["pan"], 0.25, 0.01);
            expect ((bool) changed["mute"] && changed["colour"].toString() == "#3b8ad9");

            run ("update_track", withId (R"(,"volume_db":30)"));
            expect (got.isError);
            run ("update_track", withId (R"(,"name":"Oops","volume_db":"loud")"));
            expect (got.isError && engine.findTrackById (id)->getName() == "Bass");   // nothing changed by halves

            expectEquals (run ("move_track_to_folder", withId (",\"folder_id\":\"" + folder + "\""))["folder_id"].toString(), folder);
            run ("move_track_to_folder", withId ({}));
            expect (! got.isError && engine.findTrackById (id)->getParentFolderTrack() == nullptr, got.text);

            const auto song = run ("set_song", R"({"tempo_bpm":98.5,"time_signature":"6/8","key":"F#m"})");
            expectWithinAbsoluteError ((double) song["tempo_bpm"], 98.5, 0.01);
            expectEquals (song["time_signature"].toString(), juce::String ("6/8"));
            run ("set_song", R"({"time_signature":"5/7"})");
            expect (got.isError);
            run ("transport", R"({"action":"record"})");
            expect (got.isError && ! engine.isRecording());
            run ("no_such_tool", "{}");
            expect (got.isError);

            run ("add_marker", R"({"name":"Chorus","seconds":12})");
            expect (! got.isError, got.text);
            expect (run ("get_project", "{}")["tracks"].size() >= 3, got.text);

            const auto copy = run ("duplicate_track", withId ({}));
            expect (! got.isError && copy["name"].toString() == "Bass 2" && copy["id"].toString() != id, got.text);
            run ("undo", "{}");
            expect (engine.findTrackById (copy["id"].toString()) == nullptr && engine.findTrackById (id) != nullptr);
            run ("duplicate_track", R"({"track_id":"master"})");
            expect (got.isError);

            const auto doomed = "{\"track_ids\":[\"" + id + "\"]}";
            run ("delete_tracks", doomed);
            expect (got.isError && engine.findTrackById (id) != nullptr);
            answer = true;
            run ("delete_tracks", doomed);
            expect (! got.isError && engine.findTrackById (id) == nullptr, got.text);
            run ("undo", "{}");
            expect (engine.findTrackById (id) != nullptr);
            run ("delete_tracks", R"({"track_ids":["master"]})");
            expect (got.isError);
        }

        beginTest ("tempo, time signature and key change within the song");
        {
            AudioEngineManager engine;
            ToolResult got;
            const Confirm confirm = [] (const juce::String&, const juce::String&, const juce::String&, std::function<void (bool)> done) { done (false); };
            auto run = [&] (const char* name, const juce::String& args)
            {
                got = {};
                runTool (engine, name, parse (args), confirm, [&] (ToolResult r) { got = r; });
                return parse (got.text);
            };
            auto changes = [&] (const char* kind) { return run ("get_project", "{}")["changes_within_song"][kind]; };
            auto secondsAt = [&] (double beat) { return engine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); };

            run ("set_song", R"({"tempo_bpm":74,"key":"Dm"})");
            const auto track = run ("add_track", R"({"type":"midi","name":"Whistle"})")["id"].toString();
            auto clip = [&] (int beat)
            {
                run ("create_midi_clip", "{\"track_id\":\"" + track + "\",\"start_beat\":" + juce::String (beat)
                                             + R"(,"length_beats":8,"notes":[{"pitch":62,"start_beat":0,"length_beats":1}]})");
                expect (! got.isError, got.text);
            };
            clip (0);
            clip (96);   // bar 25
            auto clipStart = [&] (int i)
            {
                return dynamic_cast<tracktion::engine::ClipTrack*> (engine.findTrackById (track))->getClips()[i]->getPosition().getStart().inSeconds();
            };
            const double bar24 = 92 * 60.0 / 74;

            run ("set_song_change", R"({"bar":24,"tempo_bpm":130})");
            expect (! got.isError, got.text);
            auto tempo = changes ("tempo");
            expect (tempo.size() == 1 && (int) tempo[0]["bar"] == 24 && (int) tempo[0]["beat"] == 1 && ! (bool) tempo[0]["gradual"], got.text);
            expectWithinAbsoluteError ((double) tempo[0]["tempo_bpm"], 130.0, 0.01);
            expectWithinAbsoluteError (secondsAt (92), bar24, 0.001);   // the bars before are as they were
            expectWithinAbsoluteError (secondsAt (46), bar24 / 2, 0.001);
            expectWithinAbsoluteError (secondsAt (96), bar24 + 4 * 60.0 / 130, 0.001);
            expectWithinAbsoluteError (clipStart (1), secondsAt (96), 0.002);

            // A second jump: steady up to it, too.
            run ("set_song_change", R"({"bar":34,"tempo_bpm":74})");
            expectWithinAbsoluteError (secondsAt (132), bar24 + 40 * 60.0 / 130, 0.001);
            run ("set_song_change", R"({"bar":24,"tempo_bpm":120})");   // replaces, and leaves the next one
            tempo = changes ("tempo");
            expect (tempo.size() == 2 && ! (bool) tempo[1]["gradual"], got.text);
            expectWithinAbsoluteError (secondsAt (132), bar24 + 40 * 60.0 / 120, 0.001);

            run ("set_song_change", R"({"bar":24,"tempo_bpm":120,"gradual":true})");
            expect ((bool) changes ("tempo")[0]["gradual"] && secondsAt (92) < bar24 - 5.0);
            run ("undo", "{}");
            expect (! (bool) changes ("tempo")[0]["gradual"]);
            expectWithinAbsoluteError (secondsAt (92), bar24, 0.001);

            run ("remove_song_change", R"({"bar":24,"what":"tempo"})");
            expect (! got.isError && changes ("tempo").size() == 1, got.text);
            expectWithinAbsoluteError (secondsAt (132), 132 * 60.0 / 74, 0.001);   // held, no glide to bar 34
            expectWithinAbsoluteError (clipStart (1), secondsAt (96), 0.002);
            run ("remove_song_change", R"({"bar":24,"what":"tempo"})");
            expect (got.isError);
            run ("remove_song_change", R"({"bar":1,"what":"all"})");
            expect (got.isError);

            // All three at once are one step, for undo as well.
            run ("set_song_change", R"({"bar":5,"tempo_bpm":100,"time_signature":"6/8","key":"F#m"})");
            expect (! got.isError, got.text);
            expect (changes ("tempo").size() == 2 && changes ("time_signature").size() == 1 && changes ("key").size() == 1, got.text);
            expectEquals (changes ("time_signature")[0]["time_signature"].toString(), juce::String ("6/8"));
            expect ((int) changes ("key")[0]["bar"] == 5 && (int) changes ("time_signature")[0]["bar"] == 5, got.text);
            expectWithinAbsoluteError (clipStart (1), secondsAt (96), 0.002);
            run ("undo", "{}");
            expect (changes ("tempo").size() == 1 && changes ("time_signature").size() == 0 && changes ("key").size() == 0, got.text);
            expectWithinAbsoluteError (clipStart (1), secondsAt (96), 0.002);

            // Nothing changes by halves.
            for (auto* bad : { R"({"bar":0,"tempo_bpm":100})", R"({"bar":2.5,"tempo_bpm":100})", R"({"bar":3})", R"({"bar":3,"beat":5,"tempo_bpm":100})",
                               R"({"bar":3,"tempo_bpm":5000})", R"({"bar":3,"tempo_bpm":100,"key":"H"})", R"({"bar":3,"beat":2,"key":"C"})",
                               R"({"bar":1,"tempo_bpm":100,"gradual":true})" })
            {
                run ("set_song_change", bad);
                expect (got.isError, bad);
            }
            expect (changes ("tempo").size() == 1 && changes ("key").size() == 0);
            run ("set_song_change", R"({"bar":3,"beat":3,"tempo_bpm":90})");
            expect ((int) changes ("tempo")[0]["bar"] == 3 && (int) changes ("tempo")[0]["beat"] == 3, got.text);
        }

        beginTest ("lists, loads and saves plugin presets");
        {
            const auto presetFolder = juce::File::createTempFile ("presets");
            const juce::ScopedValueSetter<juce::File> elsewhere (Devices::UserPresets::otherFolder, presetFolder);
            AudioEngineManager engine;
            ToolResult got;
            int asked = 0;
            bool answer = false;
            const Confirm confirm = [&] (const juce::String&, const juce::String&, const juce::String&, std::function<void (bool)> done) { ++asked; done (answer); };
            auto run = [&] (const char* name, const juce::String& args)
            {
                got = {};
                runTool (engine, name, parse (args), confirm, [&] (ToolResult r) { got = r; });
                return parse (got.text);
            };

            const auto track = run ("add_track", R"({"type":"audio","name":"Snare"})")["id"].toString();
            juce::String type;
            for (auto& info : Devices::all()) if (juce::String (info.id) == "eq") type = Devices::describe (info).createIdentifierString();
            const auto added = run ("add_plugin", "{\"track_id\":\"" + track + "\",\"plugin_id\":" + juce::JSON::toString (type) + "}");
            expect (! got.isError, got.text);
            const auto plugin = added["plugins"].isArray() ? added["plugins"][0]["id"].toString() : added["track"]["plugins"][0]["id"].toString();
            auto with = [&] (const juce::String& rest) { return "{\"plugin_id\":\"" + plugin + "\"" + rest + "}"; };
            auto lowCut = [&]
            {
                const auto p = run ("get_plugin_parameters", with (R"(,"text":"Low Cut Freq")"))["parameters"][0];
                return p["shows"].toString();
            };

            auto list = run ("get_plugin_presets", with ({}));
            expect (! got.isError && (bool) list["can_save"] && list["own"].size() == 0 && list["built_in"].size() > 5, got.text);
            const auto untouched = lowCut();

            const auto loaded = run ("load_plugin_preset", with (R"(,"preset":"vocal clarity")"));
            expect (! got.isError && loaded["loaded"].toString() == "Vocal Clarity" && (int) loaded["settings_changed"] > 3, got.text);
            const auto clear = lowCut();
            expect (clear != untouched, clear);
            run ("load_plugin_preset", with (R"(,"preset":"No such thing")"));
            expect (got.isError && lowCut() == clear);

            expectEquals (run ("save_plugin_preset", with (R"(,"name":"Whipcrack")"))["saved"].toString(), juce::String ("Whipcrack"));
            expect (! got.isError && asked == 0, got.text);
            list = run ("get_plugin_presets", with ({}));
            expect (list["own"].size() == 1 && list["current"].toString() == "Whipcrack", got.text);

            // Replacing one asks first, and no means no.
            run ("load_plugin_preset", with (R"(,"preset":"Default")"));
            expectEquals (lowCut(), untouched);
            run ("save_plugin_preset", with (R"(,"name":"WHIPCRACK")"));
            expect (got.isError && asked == 1);
            run ("load_plugin_preset", with (R"(,"preset":"Whipcrack")"));
            expectEquals (lowCut(), clear);
            run ("load_plugin_preset", with (R"(,"preset":"Default")"));
            answer = true;
            run ("save_plugin_preset", with (R"(,"name":"Whipcrack")"));
            expect (! got.isError && asked == 2, got.text);
            run ("load_plugin_preset", with (R"(,"preset":"Vocal Clarity")"));
            run ("load_plugin_preset", with (R"(,"preset":"Whipcrack")"));
            expectEquals (lowCut(), untouched);

            run ("save_plugin_preset", with (R"(,"name":"Vocal Clarity")"));
            expect (got.isError);
            run ("save_plugin_preset", with (R"(,"name":" ")"));
            expect (got.isError);
            presetFolder.deleteRecursively();
        }

        beginTest ("every control of every Aetheris plugin can be read, understood and set; sounds, beats and order too");
        {
            const auto presetFolder = juce::File::createTempFile ("presets");
            const juce::ScopedValueSetter<juce::File> elsewhere (Devices::UserPresets::otherFolder, presetFolder);
            AudioEngineManager engine;
            ToolResult got; int asked = 0; bool answer = true;
            const Confirm confirm = [&] (const juce::String&, const juce::String&, const juce::String&, std::function<void (bool)> done) { ++asked; done (answer); };
            auto run = [&] (const char* name, const juce::var& args)
            {
                got = {}; runTool (engine, name, args, confirm, [&] (ToolResult r) { got = r; }); return parse (got.text);
            };
            auto args = [] (std::initializer_list<std::pair<const char*, juce::var>> list) { auto* o = new juce::DynamicObject(); for (auto& [k, v] : list) o->setProperty (k, v); return juce::var (o); };
            const auto track = run ("add_track", args ({ { "type", "midi" }, { "name", "All" } }))["id"].toString();
            std::map<juce::String, juce::String> ids;
            for (auto& info : Devices::all())
            {
                const auto added = run ("add_plugin", args ({ { "track_id", track }, { "plugin_id", Devices::describe (info).createIdentifierString() } }));
                expect (! got.isError, juce::String (info.name) + ": " + got.text);
                auto list = added["plugins"].isArray() ? added["plugins"] : added["track"]["plugins"];
                for (int i = 0; i < list.size(); ++i) if (list[i]["name"].toString() == info.name) ids[info.id] = list[i]["id"].toString();
                const auto id = ids[info.id];
                expect (id.isNotEmpty(), info.name);

                const auto own = Devices::create (info.id);
                std::set<juce::String> wanted; for (auto& s : own->getSections()) for (auto* p : s.parameters) wanted.insert (p->getName (100));
                const auto read = run ("get_plugin_parameters", args ({ { "plugin_id", id } }))["parameters"];
                std::set<juce::String> seen; int explained = 0;
                for (int i = 0; i < read.size(); ++i)
                {
                    const auto name = read[i]["name"].toString(), where = juce::String (info.name) + " " + name;
                    seen.insert (name); explained += read[i].hasProperty ("does") ? 1 : 0;
                    if (wanted.count (name) == 0) continue;
                    const auto choices = read[i]["choices"];
                    for (auto* p : own->getParameters())
                        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p); c != nullptr && c->getName (100) == name)
                            expectEquals (choices.size(), c->choices.size(), where + " lists its choices");
                    for (int n = 0; n < choices.size(); ++n)
                    {
                        auto* c = new juce::DynamicObject(); c->setProperty ("parameter_index", read[i]["index"]); c->setProperty ("value", choices[n]);
                        const auto r = run ("set_plugin", args ({ { "plugin_id", id }, { "changes", juce::Array<juce::var> { juce::var (c) } } }));
                        expect (! got.isError && r["parameters"][0]["now"]["shows"].toString() == choices[n].toString(), where + " to " + choices[n].toString() + ": " + got.text);
                    }
                    // Both ends and a place between, by position; then back by the text it showed there.
                    juce::StringArray shows;
                    for (double at : { 0.0, 1.0, 0.4 })
                    {
                        auto* c = new juce::DynamicObject(); c->setProperty ("parameter_index", read[i]["index"]); c->setProperty ("position", at);
                        const auto r = run ("set_plugin", args ({ { "plugin_id", id }, { "changes", juce::Array<juce::var> { juce::var (c) } } }));
                        expect (! got.isError, where + ": " + got.text);
                        shows.add (r["parameters"][0]["now"]["shows"].toString());
                    }
                    expect (shows[0] != shows[1], where + " moves");
                    for (auto& s : shows)
                    {
                        auto* c = new juce::DynamicObject(); c->setProperty ("parameter_index", read[i]["index"]); c->setProperty ("value", s);
                        const auto r = run ("set_plugin", args ({ { "plugin_id", id }, { "changes", juce::Array<juce::var> { juce::var (c) } } }));
                        expect (! got.isError && r["parameters"][0]["now"]["shows"].toString() == s, where + " to " + s + ": " + got.text);
                    }
                }
                for (auto& n : wanted) expect (seen.count (n) == 1, juce::String (info.name) + " hides " + n);
                expect (explained > 0, juce::String (info.name) + " explains its controls");
                run ("load_plugin_preset", args ({ { "plugin_id", id }, { "preset", own->getProgramName (own->getNumPrograms() > 1 ? 1 : 0) } }));
                expect (! got.isError, got.text);
                run ("save_plugin_preset", args ({ { "plugin_id", id }, { "name", "By Refract" } }));
                expect (! got.isError, got.text);
            }

            // The user's own sounds: loaded, named without their folder, given back.
            const juce::TemporaryFile wav (".wav");
            {
                juce::AudioBuffer<float> b (1, 4410); for (int i = 0; i < 4410; ++i) b.setSample (0, i, std::sin ((float) i * 0.1f) * 0.5f);
                std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (wav.getFile()), 44100, 1, 16, {}, 0));
                w->writeFromAudioSampleBuffer (b, 0, 4410);
            }
            for (auto [device, slots] : { std::pair { "drums", (int) Devices::create ("drums")->getNumMediaSlots() }, { "sampler", 1 }, { "amp", 2 } })
            {
                const bool amp = juce::String (device) == "amp";   // its last place takes a capture, and no sound
                const auto file = amp ? juce::File (AERION_NAM_EXAMPLES).getChildFile ("wavenet.nam") : wav.getFile();
                const auto path = file.getFullPathName();
                expectEquals (run ("get_plugin_sounds", args ({ { "plugin_id", ids[device] } }))["sounds"].size(), slots);
                const auto r = run ("set_plugin_sound", args ({ { "plugin_id", ids[device] }, { "slot", slots - 1 }, { "file", path } }));
                expect (! got.isError && r["now"]["file"].toString() == file.getFileName(), got.text);
                expect (! got.text.contains (file.getParentDirectory().getFileName()), "the folder stays here");
                if (amp) { run ("set_plugin_sound", args ({ { "plugin_id", ids[device] }, { "slot", 1 }, { "file", wav.getFile().getFullPathName() } })); expect (got.isError, "a sound is no capture"); }
                run ("set_plugin_sound", args ({ { "plugin_id", ids[device] }, { "slot", 0 }, { "file", path + "x" } })); expect (got.isError);
                run ("set_plugin_sound", args ({ { "plugin_id", ids[device] }, { "slot", slots }, { "file", path } }));   expect (got.isError);
            }
            expect (run ("set_plugin_sound", args ({ { "plugin_id", ids["drums"] }, { "slot", Devices::create ("drums")->getNumMediaSlots() - 1 } }))["now"]["file"].isVoid() && ! got.isError, got.text);
            run ("get_plugin_sounds", args ({ { "plugin_id", ids["eq"] } })); expect (got.isError);

            // Beats and riffs.
            expect (run ("find_beats", args ({}))["styles"].size() > 20, got.text);
            const auto beats = run ("find_beats", args ({ { "text", "Big Kit" }, { "instrument", "drums" } }))["beats"];
            expect (beats.size() >= 8, got.text);
            const auto put = run ("add_beat", args ({ { "track_id", track }, { "beat_id", beats[0]["beat_id"] }, { "start_beat", 8 } }));
            expect (! got.isError && put["clip_id"].toString().isNotEmpty(), got.text);
            expect (run ("get_notes", args ({ { "clip_id", put["clip_id"] } }))["notes"].size() >= 4);
            run ("add_beat", args ({ { "track_id", track }, { "beat_id", beats[0]["beat_id"] }, { "start_beat", 0 }, { "key", "F#" } })); expect (got.isError, "drums have no key");
            const auto riffs = run ("find_beats", args ({ { "text", "Metal" }, { "instrument", "bass" } }))["beats"];
            run ("add_beat", args ({ { "track_id", track }, { "beat_id", riffs[0]["beat_id"] }, { "start_beat", 64 }, { "key", "Eb" } })); expect (! got.isError, got.text);
            run ("add_beat", args ({ { "track_id", track }, { "beat_id", "drums/None/None" }, { "start_beat", 0 } })); expect (got.isError);

            // Order, and taking one away.
            auto place = [&] (const char* device)
            {
                const auto project = run ("get_project", args ({}));
                for (int t = 0; t < project["tracks"].size(); ++t)
                    for (int i = 0; i < project["tracks"][t]["plugins"].size(); ++i) if (project["tracks"][t]["plugins"][i]["id"].toString() == ids[device]) return i;
                return -1;
            };
            const int count = (int) ids.size();
            run ("move_plugin", args ({ { "plugin_id", ids["limiter"] }, { "position", count - 1 } })); expect (! got.isError, got.text); expectEquals (place ("limiter"), count - 1);
            run ("move_plugin", args ({ { "plugin_id", ids["limiter"] }, { "position", 0 } }));         expect (! got.isError, got.text); expectEquals (place ("limiter"), 0);
            run ("move_plugin", args ({ { "plugin_id", ids["limiter"] }, { "position", count } }));     expect (got.isError);
            asked = 0; answer = false; run ("remove_plugin", args ({ { "plugin_id", ids["limiter"] } })); expect (got.isError && place ("limiter") == 0, "no means no");
            answer = true; run ("remove_plugin", args ({ { "plugin_id", ids["limiter"] } })); expect (! got.isError && place ("limiter") == -1, got.text); expectEquals (asked, 2);
            run ("undo", args ({})); expect (place ("limiter") >= 0, "undo brings it back");
            presetFolder.deleteRecursively();
        }

        beginTest ("pictures reach every provider in its form, and old ones are let go");
        for (auto provider : kProviders)
        {
            Conversation c (provider, "m");
            c.addUser ("Look");
            auto count = [&] (const juce::String& s) { int n = 0; for (int at = 0; (at = s.indexOf (at, "AQID")) >= 0; ++at) ++n; return n; };
            const char bytes[] = { 1, 2, 3 };
            for (int i = 0; i < 8; ++i) c.addResults ({ { { "id" + juce::String (i), "look_at_plugin", {} }, { "{}", false, { bytes, 3 } } } });
            auto body = c.request ("KEY").body;
            expectEquals (count (body), 8, providerName (provider));   // base64 of 1 2 3
            const auto last = parse (body)[provider == Provider::claude ? "messages" : "input"][8];
            const auto picture = provider == Provider::claude ? last["content"][0]["content"][1] : provider == Provider::openAI ? last["output"][1] : last["result"][1];
            if (provider == Provider::claude)        expect (picture["source"]["data"].toString() == "AQID" && picture["source"]["media_type"].toString() == "image/jpeg");
            else if (provider == Provider::openAI)   expect (picture["image_url"].toString() == "data:image/jpeg;base64,AQID" && picture["type"].toString() == "input_image");
            else                                     expect (picture["data"].toString() == "AQID" && picture["mime_type"].toString() == "image/jpeg");
            c.addResults ({ { { "x", "look_at_plugin", {} }, { "{}", false, { bytes, 3 } } } });
            body = c.request ("KEY").body;
            expectEquals (count (body), 3, "the last two and the new one");
            expect (body.contains ("an earlier picture"));
            expectEquals (count (juce::JSON::toString (withoutPictures (c.getHistory(), 0))), 0);
            expectEquals (count (c.request ("KEY").body), 3, "a saved copy leaves the chat as it is");
        }

        beginTest ("what is to be done in a plugin's window is checked first");
        {
            juce::String problem;
            const auto good = PluginWindow::readActions (parse (R"([{"do":"click","x":10,"y":20.4},{"do":"drag","x":1,"y":2,"to_x":3,"to_y":4},{"do":"scroll","x":1,"y":1,"amount":-3},{"do":"type","text":"Strings"},{"do":"key","text":"enter"},{"do":"wait","amount":500}])"), problem);
            expect (good.size() == 6 && problem.isEmpty() && good[0].at == juce::Point<int> (10, 20) && good[1].to == juce::Point<int> (3, 4) && good[3].text == "Strings", problem);
            for (auto* bad : { "[]", "{}", R"([{"do":"dance"}])", R"([{"do":"click","x":1}])", R"([{"do":"drag","x":1,"y":2}])", R"([{"do":"scroll","x":1,"y":1,"amount":99}])",
                               R"([{"do":"type","text":"a\nb"}])", R"([{"do":"type","text":""}])", R"([{"do":"key","text":"f4"}])", R"([{"do":"wait","amount":99999}])", R"([{"do":"click","x":"1","y":2}])" })
                expect (PluginWindow::readActions (parse (bad), problem).empty() && problem.isNotEmpty(), bad);
        }

        beginTest ("presets for plugins of other makers: the whole state, kept per plugin");
        {
            const auto presetFolder = juce::File::createTempFile ("states");
            const juce::ScopedValueSetter<juce::File> elsewhere (Devices::UserPresets::otherFolder, presetFolder);
            namespace States = Aerion::PluginStates;
            const auto eq = Devices::create ("eq"), limiter = Devices::create ("limiter");
            auto stateOf = [] (juce::AudioPluginInstance& p) { juce::MemoryBlock b; p.getStateInformation (b); return b; };
            eq->setCurrentProgram (3);
            const auto third = stateOf (*eq);
            expect (States::save (*eq, "Mine: loud?").wasOk() && States::save (*eq, " ").failed());
            eq->setCurrentProgram (1);
            expect (stateOf (*eq) != third);
            expect (States::load (*eq, "mine: LOUD?").wasOk() && stateOf (*eq) == third);
            expect (States::names (eq->getPluginDescription()) == juce::StringArray ("Mine: loud?") && States::names (limiter->getPluginDescription()).isEmpty());
            eq->setCurrentProgram (1);
            const auto first = stateOf (*eq);
            expect (States::save (*eq, "MINE: loud?").wasOk() && States::names (eq->getPluginDescription()).size() == 1, "replaced");
            eq->setCurrentProgram (3);
            expect (States::load (*eq, "Mine: loud?").wasOk() && stateOf (*eq) == first);
            const auto file = States::folderFor (eq->getPluginDescription()).findChildFiles (juce::File::findFiles, false)[0];
            juce::MemoryBlock whole; file.loadFileAsData (whole); file.replaceWithData (whole.getData(), whole.getSize() / 2);
            expect (States::load (*eq, "Mine: loud?").failed() && stateOf (*eq) == first, "a damaged one changes nothing");
            expect (States::load (*eq, "Other").failed());
            presetFolder.deleteRecursively();
        }

        beginTest ("writes, reads and changes MIDI notes");
        {
            AudioEngineManager engine;
            ToolResult got;
            auto run = [&] (const char* name, const juce::String& args)
            {
                got = {};
                runTool (engine, name, parse (args), nullptr, [&] (ToolResult r) { got = r; });
                return parse (got.text);
            };
            run ("set_song", R"({"tempo_bpm":90})");
            const auto added = run ("add_track", R"({"type":"midi","name":"Lead"})");
            expect (added.hasProperty ("has_instrument") && ! (bool) added["has_instrument"]);
            const auto id = added["id"].toString();
            auto create = [&] (const juce::String& rest) { return run ("create_midi_clip", "{\"track_id\":\"" + id + "\"," + rest + "}"); };

            const auto made = create (R"("name":"Hook","start_beat":4,"length_beats":8,"notes":[{"pitch":60,"start_beat":0,"length_beats":1},{"pitch":64,"start_beat":1.5,"length_beats":0.5,"velocity":80},{"pitch":67,"start_beat":7,"length_beats":4}])");
            expect (! got.isError, got.text);
            const auto clip = made["clip_id"].toString();
            expectWithinAbsoluteError ((double) made["track"]["clips"][0]["start_beat"], 4.0, 0.001);
            expectWithinAbsoluteError ((double) made["track"]["clips"][0]["length_beats"], 8.0, 0.001);

            auto notes = run ("get_notes", "{\"clip_id\":\"" + clip + "\"}")["notes"];
            expectEquals (notes.size(), 3);
            expectEquals ((int) notes[1]["pitch"], 64);
            expectEquals ((int) notes[1]["velocity"], 80);
            expectWithinAbsoluteError ((double) notes[1]["start_beat"], 1.5, 0.001);
            expectWithinAbsoluteError ((double) notes[2]["length_beats"], 1.0, 0.001);   // cut at the clip's end

            // Refused as a whole: over another clip, a bad note, no MIDI track.
            create (R"("start_beat":10,"length_beats":4,"notes":[])");
            expect (got.isError && got.text.contains (clip), got.text);
            create (R"("start_beat":20,"length_beats":4,"notes":[{"pitch":60,"start_beat":0,"length_beats":1},{"pitch":200,"start_beat":0,"length_beats":1}])");
            expect (got.isError && got.text.startsWith ("Note 2"), got.text);
            expectEquals (dynamic_cast<tracktion::ClipTrack*> (engine.findTrackById (id))->getClips().size(), 1);
            const auto audio = run ("add_track", R"({"type":"audio"})")["id"].toString();
            run ("create_midi_clip", "{\"track_id\":\"" + audio + "\",\"start_beat\":0,\"length_beats\":4,\"notes\":[]}");
            expect (got.isError);

            // Notes stay where they are read when the clip's left edge was trimmed.
            for (auto* c : dynamic_cast<tracktion::ClipTrack*> (engine.findTrackById (id))->getClips())
                c->setStart (c->getPosition().getStart() + tracktion::TimeDuration::fromSeconds (60.0 / 90.0), true, false);
            const auto one = "{\"clip_id\":\"" + clip + "\",\"mode\":\"add\",\"notes\":[{\"pitch\":72,\"start_beat\":2,\"length_beats\":1}]}";
            run ("edit_notes", one);
            expect (! got.isError, got.text);
            bool found = false;
            notes = run ("get_notes", "{\"clip_id\":\"" + clip + "\"}")["notes"];
            for (auto& n : *notes.getArray())
                found = found || ((int) n["pitch"] == 72 && std::abs ((double) n["start_beat"] - 2.0) < 0.001);
            expect (found && notes.size() == 3, got.text);   // the first note is before the new edge

            run ("edit_notes", one.replace ("\"add\"", "\"replace\""));
            expectEquals (run ("get_notes", "{\"clip_id\":\"" + clip + "\"}")["notes"].size(), 1);
            run ("undo", "{}");
            expectEquals (run ("get_notes", "{\"clip_id\":\"" + clip + "\"}")["notes"].size(), 3);
        }

        beginTest ("a parameter is set by the value it shows");
        {
            const auto gain = [] (float p) { return juce::String (-60.0f + 72.0f * p, 1) + " dB"; };
            auto r = findParameterValue (gain, "-18 dB");
            expect (r.matches && r.closest == "-18.0 dB", r.closest);
            expect (findParameterValue (gain, "-.5").closest == "-0.5 dB");
            r = findParameterValue (gain, "20 dB");
            expect (! r.matches && r.highest == "12.0 dB", r.closest);

            const auto hz = [] (float p)
            {
                const double f = 20.0 * std::pow (1000.0, (double) p);
                return f < 1000.0 ? juce::String (f, 1) + " Hz" : juce::String (f / 1000.0, 2) + " kHz";
            };
            expectEquals (findParameterValue (hz, "2.5 kHz").closest, juce::String ("2.50 kHz"));
            expectEquals (findParameterValue (hz, "2500 Hz").closest, juce::String ("2.50 kHz"));
            expectEquals (findParameterValue (hz, "80 Hz").closest, juce::String ("80.0 Hz"));

            const auto falling = [] (float p) { return juce::String (500.0f - 499.0f * p, 1) + " ms"; };
            expectEquals (findParameterValue (falling, "0.12 s").closest, juce::String ("120.0 ms"));

            const auto shape = [] (float p) { return juce::String (p < 0.33f ? "Low Shelf" : p < 0.67f ? "Bell" : "High Shelf"); };
            r = findParameterValue (shape, "bell");
            expect (r.matches && r.position > 0.4f && r.position < 0.6f);
            expect (findParameterValue (shape, "High Shelf").position == 1.0f);
            expect (! findParameterValue (shape, "Notch").matches);
        }

        beginTest ("measures level, bands and stereo");
        {
            auto stats = [] (float left, float right, double hz)
            {
                juce::MemoryBlock wav;
                {
                    juce::AudioBuffer<float> b (2, 48000 * 5);
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        const float s = (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0);
                        b.setSample (0, i, left * s);
                        b.setSample (1, i, right * s);
                    }
                    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::MemoryOutputStream (wav, false), 48000.0, 2, 32, {}, 0));
                    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
                std::unique_ptr<juce::AudioFormatReader> r (juce::WavAudioFormat().createReaderFor (new juce::MemoryInputStream (wav, false), true));
                return measure (*r);
            };
            const auto mono = stats (0.5f, 0.5f, 997.0);
            expect (! mono.silent);
            expectWithinAbsoluteError (mono.lufs, -6.0, 0.2);
            expectWithinAbsoluteError (mono.loudestLufs, -6.0, 0.2);
            expectWithinAbsoluteError (mono.truePeakDb, -6.0, 0.2);
            expectWithinAbsoluteError (mono.crestDb, 3.0, 0.1);
            expectWithinAbsoluteError (mono.correlation, 1.0, 0.001);
            expect (mono.bandDb[3] > -0.1 && mono.bandDb[0] < -40.0 && mono.bandDb[5] < -40.0);
            expectWithinAbsoluteError (stats (0.5f, -0.5f, 100.0).correlation, -1.0, 0.001);
            expect (stats (0.5f, 0.5f, 100.0).bandDb[1] > -0.1);
            expectWithinAbsoluteError (stats (2.0f, 2.0f, 997.0).truePeakDb, 6.0, 0.2);   // above full scale is not cut off
            expect (stats (0.0f, 0.0f, 100.0).silent);
        }

        beginTest ("HTTP: posts the body, reads errors, and can be stopped");
        {
            struct Server : juce::Thread
            {
                Server() : juce::Thread ("test server") { ok = listener.createListener (0, "127.0.0.1"); startThread(); }
                ~Server() override { signalThreadShouldExit(); listener.close(); stopThread (3000); }
                void run() override
                {
                    std::unique_ptr<juce::StreamingSocket> s (listener.waitForNextConnection());
                    char buffer[4096];
                    while (s != nullptr && ! threadShouldExit())
                    {
                        if (s->waitUntilReady (true, 50) != 1) continue;
                        const int n = s->read (buffer, sizeof (buffer), false);
                        if (n <= 0) return;
                        {
                            const juce::ScopedLock sl (lock);
                            got += juce::String::fromUTF8 (buffer, n);
                        }
                        if (silent || ! got.contains ("END")) continue;
                        const juce::String reply ("HTTP/1.1 429 Busy\r\nRetry-After: 7\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello");
                        s->write (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8());
                        return;
                    }
                }
                juce::String text() { const juce::ScopedLock sl (lock); return got; }
                juce::StreamingSocket listener;
                juce::CriticalSection lock;
                juce::String got;
                std::atomic<bool> silent { false };
                bool ok = false;
            };

            std::atomic<bool> wanted { true };
            {
                Server server;
                expect (server.ok);
                const auto r = httpTransport()->send ({ "http://127.0.0.1:" + juce::String (server.listener.getBoundPort()) + "/v1/x",
                                                        "X-Test: yes\r\nContent-Type: application/json", "{\"a\":\"END\"}", 5000 }, wanted);
                expectEquals (r.status, 429);
                expectEquals (r.body, juce::String ("hello"));
                expectEquals (r.retryAfterSeconds, 7);
                const auto sent = server.text();
                expect (sent.startsWith ("POST /v1/x") && sent.containsIgnoreCase ("Content-Type: application/json")
                            && ! sent.contains ("form-urlencoded") && sent.endsWith ("{\"a\":\"END\"}"), sent);
            }
            {
                Server server;
                server.silent = true;
                auto transport = httpTransport();
                const auto start = juce::Time::getMillisecondCounter();
                std::thread stopper ([&] { juce::Thread::sleep (300); wanted = false; transport->cancel(); });
                const auto r = transport->send ({ "http://127.0.0.1:" + juce::String (server.listener.getBoundPort()) + "/", {}, "x", 20000 }, wanted);
                stopper.join();
                expect (r.status == 0 && juce::Time::getMillisecondCounter() - start < 5000);
                expectEquals (transport->send ({ "http://127.0.0.1:1/", {}, {}, 20000 }, wanted).status, 0);   // stopped before it began
            }
        }

       #if JUCE_WINDOWS
        beginTest ("the system key store keeps, replaces and forgets a key");
        {
            auto store = systemKeyStore();
            const auto name = "test-" + juce::Uuid().toString();
            expect (store->load (name).isEmpty());
            expect (store->save (name, "first") && store->save (name, "second"));
            expectEquals (store->load (name), juce::String ("second"));
            store->remove (name);
            expect (store->load (name).isEmpty());
        }
       #endif
    }
};

static AssistantTests assistantTests;
