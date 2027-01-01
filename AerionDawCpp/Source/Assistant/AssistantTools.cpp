#include "AssistantTools.h"
#include "../AudioEngine.h"
#include "../ProjectData.h"
#include "MixMeasurement.h"
#include "PluginStates.h"
#include "PluginWindowUse.h"
#include "../Devices/UserPresets.h"
#include "../Devices/Help.h"
#include "../Devices/Riffs.h"
#include <set>

namespace te = tracktion;

namespace Aerion::Assistant
{
    namespace
    {
        juce::var object (std::initializer_list<std::pair<const char*, juce::var>> members)
        {
            auto* o = new juce::DynamicObject();
            for (auto& [name, value] : members)
                o->setProperty (name, value);
            return o;
        }

        // JSON rather than C++ objects: this is what the AI reads, so it should be easy to read here too.
        constexpr const char* kTools = R"JSON([
{"name":"get_project","title":"Read the project","description":"The open project: tempo, time signature, key, playback, loop, and every track with its id, type, colour, level, pan, mute, solo, clips and plugins. The master has the id \"master\".","readOnly":true,
 "properties":{}},
{"name":"add_track","title":"Add a track","description":"Adds a track at the end of the project and returns its id.",
 "properties":{"type":{"type":"string","enum":["audio","midi","folder"]},"name":{"type":"string"}},"required":["type"]},
{"name":"update_track","title":"Change a track","description":"Changes the given settings of one track and leaves the rest. Only volume_db and pan apply to the master.",
 "properties":{"track_id":{"type":"string"},"name":{"type":"string"},"colour":{"type":"string","description":"Hex RGB, e.g. #3b8ad9"},"volume_db":{"type":"number","description":"0 is unity gain, 6 the highest you may set"},"pan":{"type":"number","minimum":-1,"maximum":1},"mute":{"type":"boolean"},"solo":{"type":"boolean"}},"required":["track_id"]},
{"name":"move_track_to_folder","title":"Move a track into a folder","description":"Moves a track to the end of a folder track, or out to the top level when folder_id is left out.",
 "properties":{"track_id":{"type":"string"},"folder_id":{"type":"string"}},"required":["track_id"]},
{"name":"duplicate_track","title":"Duplicate a track","description":"Copies a track to right below it, with its clips, plugins and their settings, automation and sends; a folder with the tracks in it. Not for the master or frozen tracks. Returns the copy with its new ids.",
 "properties":{"track_id":{"type":"string"}},"required":["track_id"]},
{"name":"delete_tracks","title":"Delete tracks","description":"Deletes tracks with their clips and plugins; a folder takes the tracks in it along. The user is asked first.","destructive":true,
 "properties":{"track_ids":{"type":"array","items":{"type":"string"},"minItems":1}},"required":["track_ids"]},
{"name":"update_clip","title":"Change a clip","description":"Renames, mutes or moves one clip.",
 "properties":{"clip_id":{"type":"string"},"name":{"type":"string"},"mute":{"type":"boolean"},"start_seconds":{"type":"number","minimum":0}},"required":["clip_id"]},
{"name":"delete_clips","title":"Delete clips","description":"Deletes clips from the timeline; audio files stay on disk. The user is asked first.","destructive":true,
 "properties":{"clip_ids":{"type":"array","items":{"type":"string"},"minItems":1}},"required":["clip_ids"]},
{"name":"create_midi_clip","title":"Write a MIDI clip","description":"Adds a clip with the given notes to a MIDI track: a melody, bassline, chords, drums. A beat is one note of the time signature's lower number, counted from 0; get_project gives beats_per_bar.",
 "properties":{"track_id":{"type":"string"},"name":{"type":"string"},"start_beat":{"type":"number","minimum":0,"description":"Where the clip starts in the song"},"length_beats":{"type":"number"},"notes":{"type":"array","maxItems":2000,"items":{"type":"object","properties":{"pitch":{"type":"integer","minimum":0,"maximum":127,"description":"60 is middle C"},"start_beat":{"type":"number","minimum":0,"description":"From the start of the clip"},"length_beats":{"type":"number"},"velocity":{"type":"integer","minimum":1,"maximum":127,"description":"100 when left out"}},"required":["pitch","start_beat","length_beats"],"additionalProperties":false}}},"required":["track_id","start_beat","length_beats","notes"]},
{"name":"get_notes","title":"Read the notes of a clip","description":"The notes of a MIDI clip, in the form create_midi_clip takes.","readOnly":true,
 "properties":{"clip_id":{"type":"string"}},"required":["clip_id"]},
{"name":"edit_notes","title":"Change the notes of a clip","description":"Adds notes to a MIDI clip, or replaces all of its notes with the given ones.",
 "properties":{"clip_id":{"type":"string"},"mode":{"type":"string","enum":["add","replace"]},"notes":{"type":"array","maxItems":2000,"items":{"type":"object","properties":{"pitch":{"type":"integer","minimum":0,"maximum":127,"description":"60 is middle C"},"start_beat":{"type":"number","minimum":0,"description":"From the start of the clip"},"length_beats":{"type":"number"},"velocity":{"type":"integer","minimum":1,"maximum":127,"description":"100 when left out"}},"required":["pitch","start_beat","length_beats"],"additionalProperties":false}}},"required":["clip_id","mode","notes"]},
{"name":"set_song","title":"Set tempo, time signature or key","description":"Changes the given ones and leaves the rest. These are the ones at the start of the song; set_song_change changes them from a later bar on.",
 "properties":{"tempo_bpm":{"type":"number","minimum":20,"maximum":999},"time_signature":{"type":"string","description":"e.g. 6/8"},"key":{"type":"string","description":"e.g. C, F#m, Bb"}}},
{"name":"set_song_change","title":"Change tempo, time signature or key within the song","description":"From the given bar on, the song has the given tempo, time signature or key, up to the next change of that kind; what comes before stays. A change already at that place is replaced. Clips keep their bars and beats, so MIDI plays faster or slower with the tempo, and everything later moves in seconds. get_project lists the changes.",
 "properties":{"bar":{"type":"integer","minimum":1,"description":"As in the ruler; the song starts at bar 1"},"beat":{"type":"number","minimum":1,"description":"Beat within the bar, 1 when left out. Only a tempo can change within a bar"},"tempo_bpm":{"type":"number","minimum":20,"maximum":999},"gradual":{"type":"boolean","description":"true: the tempo glides here from the tempo change before (or the start), for an accelerando or ritardando. Left out: it jumps here, and is steady before"},"time_signature":{"type":"string","description":"e.g. 6/8"},"key":{"type":"string","description":"e.g. C, F#m, Bb"}},"required":["bar"]},
{"name":"remove_song_change","title":"Remove a tempo, time signature or key change","description":"Removes changes at that place, so that what was before goes on. Those at the start of the song stay; set_song sets them.",
 "properties":{"bar":{"type":"integer","minimum":1},"beat":{"type":"number","minimum":1,"description":"1 when left out"},"what":{"type":"string","enum":["tempo","time_signature","key","all"]}},"required":["bar","what"]},
{"name":"transport","title":"Play, stop or move the playhead","description":"Never records. start_seconds and end_seconds set the loop with action \"loop\".",
 "properties":{"action":{"type":"string","enum":["play","stop","locate","loop","loop_off"]},"seconds":{"type":"number","minimum":0,"description":"For locate"},"start_seconds":{"type":"number","minimum":0},"end_seconds":{"type":"number","minimum":0}},"required":["action"]},
{"name":"add_marker","title":"Add a marker","description":"Adds a named marker to the timeline, such as Verse or Chorus.",
 "properties":{"name":{"type":"string"},"seconds":{"type":"number","minimum":0}},"required":["name","seconds"]},
{"name":"find_plugins","title":"Find installed plugins","description":"The installed plugins whose name, kind, maker or category contains the text. The Aetheris Suite has names of its own; full_name says what each is, as in Thunderhide (Drums), and both words find it; all of them for an empty text. At most 100.","readOnly":true,
 "properties":{"text":{"type":"string"}}},
{"name":"add_plugin","title":"Add a plugin","description":"Adds an installed plugin after the ones on the track, before its fader. Give the plugin_id from find_plugins.",
 "properties":{"track_id":{"type":"string"},"plugin_id":{"type":"string"}},"required":["track_id","plugin_id"]},
{"name":"get_plugin_parameters","title":"Read a plugin's parameters","description":"The parameters of a plugin on a track with their index, name, shown value, and position from 0 to 1. Large plugins have hundreds: narrow them with text. automated means the song moves it, so a setting will not last. does explains a control of the Aetheris Suite; controls of the same kind have it once. choices are the values a control can have.","readOnly":true,
 "properties":{"plugin_id":{"type":"string","description":"The id from get_project"},"text":{"type":"string","description":"Only parameters whose name contains this"}},"required":["plugin_id"]},
{"name":"set_plugin","title":"Set a plugin","description":"Sets one or more parameters of a plugin together, or bypasses it. Give each parameter either value, as the plugin shows it (\"-18 dB\", \"2.5 kHz\", \"4:1\", \"Bell\"), or position from 0 to 1. Nothing changes if one of them cannot be set. Returns each one before and after.",
 "properties":{"plugin_id":{"type":"string"},"changes":{"type":"array","maxItems":64,"items":{"type":"object","properties":{"parameter_index":{"type":"integer","minimum":0},"value":{"type":"string"},"position":{"type":"number","minimum":0,"maximum":1}},"required":["parameter_index"],"additionalProperties":false}},"bypass":{"type":"boolean"}},"required":["plugin_id"]},
{"name":"get_plugin_presets","title":"List a plugin's presets","description":"The presets a plugin on a track offers, and the current one. own are the user's, saved with save_plugin_preset. Many plugins of other makers keep the presets they came with to their own window and list none of them here.","readOnly":true,
 "properties":{"plugin_id":{"type":"string","description":"The id from get_project"}},"required":["plugin_id"]},
{"name":"load_plugin_preset","title":"Load a plugin preset","description":"Loads a preset by its name from get_plugin_presets. It replaces all settings of the plugin and undo does not take it back, so the settings it changed are returned with their values before.",
 "properties":{"plugin_id":{"type":"string"},"preset":{"type":"string"}},"required":["plugin_id","preset"]},
{"name":"save_plugin_preset","title":"Save a plugin preset","description":"Saves the present settings of a plugin, by any maker, as a preset of the user's own, for all projects. For a sampler this includes the instrument that is loaded. If they already have one with this name, the user is asked before it is replaced. Names of built-in presets are taken.",
 "properties":{"plugin_id":{"type":"string"},"name":{"type":"string","description":"At most 60 characters"}},"required":["plugin_id","name"]},
{"name":"look_at_plugin","title":"Look at a plugin's window","description":"Opens the window of another maker's plugin and gives a picture of it, with any menus it has open. The user is asked once for each plugin. Use it for what the plugin's parameters do not reach. Aerion's own plugins (Aetheris Suite) need none of this: all of their controls are parameters.","window":true,"readOnly":true,
 "properties":{"plugin_id":{"type":"string"}},"required":["plugin_id"]},
{"name":"use_plugin_window","title":"Work in a plugin's window","description":"Uses the mouse and keyboard in the window of another maker's plugin, one action after another, and gives a new picture. Positions are pixels of the last picture of this plugin, from its top left. do: click, double_click, right_click, drag (from x, y to to_x, to_y; most knobs turn up when dragged up), scroll (amount in notches, up is positive), type (text, into a field clicked before), key (text: enter, escape, tab, backspace, delete, up, down, left, right, home, end, page_up, page_down, select_all), wait (amount in milliseconds, for loading). Give several only when none depends on what an earlier one shows. Undo does not take this back; save_plugin_preset before larger changes keeps a way back, if the user agrees to it. It stops when the user moves the mouse.","window":true,
 "properties":{"plugin_id":{"type":"string"},"actions":{"type":"array","minItems":1,"maxItems":16,"items":{"type":"object","properties":{"do":{"type":"string","enum":["click","double_click","right_click","drag","scroll","type","key","wait"]},"x":{"type":"number"},"y":{"type":"number"},"to_x":{"type":"number"},"to_y":{"type":"number"},"amount":{"type":"number"},"text":{"type":"string"}},"required":["do"],"additionalProperties":false}}},"required":["plugin_id","actions"]},
{"name":"remove_plugin","title":"Remove a plugin","description":"Takes a plugin off its track. The user is asked first.","destructive":true,
 "properties":{"plugin_id":{"type":"string"}},"required":["plugin_id"]},
{"name":"move_plugin","title":"Move a plugin","description":"Changes the order of the plugins on a track. The sound runs through them from the first, position 0, to the last.",
 "properties":{"plugin_id":{"type":"string"},"position":{"type":"integer","minimum":0}},"required":["plugin_id","position"]},
{"name":"get_plugin_sounds","title":"List a plugin's sound files","description":"The places of an Aetheris Suite plugin that take the user's own sound file, with the file's name: every drum of Drums, the sample of the Sampler, the cabinet of the Guitar Amp.","readOnly":true,
 "properties":{"plugin_id":{"type":"string"}},"required":["plugin_id"]},
{"name":"set_plugin_sound","title":"Load a sound file into a plugin","description":"Loads a sound file from the user's computer into a place from get_plugin_sounds. Use only a path the user gave you. Without file, a drum gets the kit's own sound back. Undo does not take it back.",
 "properties":{"plugin_id":{"type":"string"},"slot":{"type":"integer","minimum":0},"file":{"type":"string","description":"Full path of a WAV, AIFF, FLAC, OGG or MP3 file, or of a .nam file for an amp capture"}},"required":["plugin_id","slot"]},
{"name":"find_beats","title":"Find beats and riffs","description":"Aerion's ready-made MIDI patterns for Drums, Bass, Guitar, Synth, Celtic and Soundscapes whose style or name contains the text. Without text: the styles and how many each has.","readOnly":true,
 "properties":{"text":{"type":"string"},"instrument":{"type":"string","enum":["drums","bass","guitar","piano","synth","celtic","soundscape"]}}},
{"name":"add_beat","title":"Add a beat or riff","description":"Puts a pattern from find_beats on a MIDI track as a clip.",
 "properties":{"track_id":{"type":"string"},"beat_id":{"type":"string","description":"From find_beats"},"start_beat":{"type":"number","minimum":0,"description":"Where the clip starts in the song"},"key":{"type":"string","description":"The root to play it from, e.g. F#. Not for drums."}},"required":["track_id","beat_id","start_beat"]},
{"name":"measure_mix","title":"Measure the sound","description":"Renders a part of the song in the background, unheard, and measures the whole mix: loudness (LUFS), true peak, crest factor, stereo, and how the energy is spread over the frequency bands, in dB relative to the whole. With track_ids also each of those tracks alone, after its plugins and fader but before folder and master. Muted tracks are silent; solo is ignored. Pick a part where everything that matters plays, such as a chorus.","readOnly":true,
 "properties":{"start_seconds":{"type":"number","minimum":0},"end_seconds":{"type":"number","description":"At most 60 seconds after the start"},"track_ids":{"type":"array","maxItems":24,"items":{"type":"string"},"description":"Audio and MIDI tracks"}},"required":["start_seconds","end_seconds"]},
{"name":"break_down_song","title":"Listen to a recording","description":"Listens to the recording in an audio clip, such as a finished song the user wants to learn from: splits it into drums, bass, vocals and other instruments and gives the instruments heard in each with the times, where the arrangement changes, style, tempo, key, and the loudness, dynamics, width and tone of each part. Runs on the user's computer; the first time it can take several minutes, after that it is instant. For audio clips only, up to 10 minutes long; for the project's own mix use measure_mix.","readOnly":true,
 "properties":{"clip_id":{"type":"string"}},"required":["clip_id"]},
{"name":"undo","title":"Undo","description":"Takes back the last edit in Aerion, whoever made it.",
 "properties":{}}
])JSON";

        double rounded (double v)   { return std::round (v * 1000.0) / 1000.0; }

        juce::String toJson (const juce::var& v)
        {
            return juce::JSON::toString (v, juce::JSON::FormatOptions().withSpacing (juce::JSON::Spacing::singleLine).withMaxDecimalPlaces (5));
        }

        struct Problem { juce::String text; };

        /** The tools' work. A Problem thrown here is the answer the AI gets. */
        struct Runner
        {
            AudioEngineManager& engine;
            const juce::var& args;

            bool has (const char* name) const           { return ! args[name].isVoid() && ! args[name].isUndefined(); }
            juce::String text (const char* name) const   { return args[name].toString().trim(); }

            double number (const char* name) const
            {
                const auto v = args[name];
                if (! (v.isDouble() || v.isInt() || v.isInt64()) || ! std::isfinite ((double) v))
                    throw Problem { juce::String (name) + " must be a number." };
                return v;
            }

            bool flag (const char* name) const
            {
                if (! args[name].isBool())
                    throw Problem { juce::String (name) + " must be true or false." };
                return args[name];
            }

            void begin (const juce::String& what) const   { Aerion::UndoStep::begin (engine.getUndoManager(), "Refract: " + what); }

            te::Track& track (const juce::String& id) const
            {
                auto* t = id == "master" ? static_cast<te::Track*> (engine.getMasterTrack()) : engine.findTrackById (id);
                if (t == nullptr)
                    throw Problem { "There is no track with the id " + id + ". get_project lists them." };
                return *t;
            }

            te::Clip& clip (const juce::String& id) const
            {
                for (auto* t : engine.getAudioTracks())
                    for (auto* c : t->getClips())
                        if (c->itemID.toString() == id)
                        {
                            if (engine.isTrackFrozen (t) || engine.isTrackFreezing (t))
                                throw Problem { "The track of this clip is frozen. It has to be unfrozen in Aerion first." };
                            return *c;
                        }
                throw Problem { "There is no clip with the id " + id + ". get_project lists them." };
            }

            te::Plugin& plugin() const
            {
                auto tracks = engine.getMixerTracks();
                tracks.add (engine.getMasterTrack());
                for (auto* t : tracks)
                    for (auto* p : AudioEngineManager::getInsertDevices (t))
                        if (p->itemID.toString() == text ("plugin_id"))
                            return *p;
                throw Problem { "There is no plugin with this id on a track. get_project lists them." };
            }

            juce::StringArray ids (const char* name) const
            {
                juce::StringArray out;
                if (auto* list = args[name].getArray())
                    for (auto& v : *list)
                        out.addIfNotAlreadyThere (v.toString());
                if (out.isEmpty())
                    throw Problem { juce::String (name) + " must list at least one id." };
                return out;
            }

            juce::var describe (te::Track& t) const
            {
                const bool master = &t == engine.getMasterTrack();
                auto* folder = dynamic_cast<te::FolderTrack*> (&t);
                auto* audio = dynamic_cast<te::AudioTrack*> (&t);

                juce::Array<juce::var> plugins;
                for (auto* p : AudioEngineManager::getInsertDevices (&t))
                    plugins.add (object ({ { "id", p->itemID.toString() }, { "name", p->getName() }, { "bypassed", ! p->isEnabled() } }));

                auto out = object ({ { "id", master ? juce::String ("master") : t.itemID.toString() },
                                     { "name", master ? juce::String ("Master") : t.getName() },
                                     { "type", master ? "master" : folder != nullptr ? "folder"
                                                     : (bool) t.state[IDs::isMidiTrack] ? "midi" : "audio" },
                                     { "volume_db", rounded (engine.getTrackVolumeDb (&t)) },
                                     { "pan", rounded (engine.getTrackPan (&t)) },
                                     { "plugins", plugins } });
                auto* o = out.getDynamicObject();
                if (master)
                    return out;

                o->setProperty ("colour", "#" + engine.getTrackColour (&t).toDisplayString (false).toLowerCase());
                o->setProperty ("mute", t.isMuted (false));
                o->setProperty ("solo", t.isSolo (false));
                if (auto* parent = t.getParentFolderTrack())
                    o->setProperty ("folder_id", parent->itemID.toString());
                if (audio != nullptr)
                {
                    if (engine.isTrackFrozen (audio))
                        o->setProperty ("frozen", true);
                    juce::Array<juce::var> clips;
                    for (auto* c : audio->getClips())
                        clips.add (object ({ { "id", c->itemID.toString() }, { "name", c->getName() },
                                             { "type", dynamic_cast<te::MidiClip*> (c) != nullptr ? "midi" : "audio" },
                                             { "start_seconds", rounded (c->getPosition().getStart().inSeconds()) },
                                             { "end_seconds", rounded (c->getPosition().getEnd().inSeconds()) },
                                             { "start_beat", rounded (c->getStartBeat().inBeats()) },
                                             { "length_beats", rounded (c->getLengthInBeats().inBeats()) },
                                             { "mute", c->isMuted() } }));
                    o->setProperty ("clips", clips);
                    if ((bool) t.state[IDs::isMidiTrack])
                    {
                        bool instrument = false;
                        for (auto* p : AudioEngineManager::getInsertDevices (&t))
                            instrument = instrument || p->isSynth();
                        o->setProperty ("has_instrument", instrument);   // silent without one
                    }
                }
                return out;
            }

            juce::var project() const
            {
                juce::Array<juce::var> tracks;
                for (auto* t : engine.getMixerTracks())
                    tracks.add (describe (*t));
                if (auto* master = engine.getMasterTrack())
                    tracks.add (describe (*master));

                const auto loop = engine.getEdit().getTransport().getLoopRange();
                return object ({ { "tempo_bpm", rounded (engine.getTempoBpm (0)) },
                                 { "time_signature", engine.getTimeSigAtIndex (0) },
                                 { "beats_per_bar", engine.getTimeSigAtIndex (0).getIntValue() },
                                 { "key", AudioEngineManager::getKeyName (engine.getProjectKey()) },
                                 { "changes_within_song", songChanges() },
                                 { "length_seconds", rounded (engine.getEdit().getLength().inSeconds()) },
                                 { "playing", engine.isPlaying() }, { "recording", engine.isRecording() },
                                 { "playhead_seconds", rounded (engine.getTransportPosition()) },
                                 { "loop", object ({ { "on", engine.isLooping() }, { "start_seconds", rounded (loop.getStart().inSeconds()) },
                                                     { "end_seconds", rounded (loop.getEnd().inSeconds()) } }) },
                                 { "tracks", tracks } });
            }

            juce::var addTrack() const
            {
                const auto type = text ("type");
                if (type != "audio" && type != "midi" && type != "folder")
                    throw Problem { "type must be audio, midi or folder." };
                begin ("Add Track");
                te::Track* t = type == "audio" ? static_cast<te::Track*> (engine.addAudioTrack())
                             : type == "midi"  ? static_cast<te::Track*> (engine.addMidiTrack())
                                               : static_cast<te::Track*> (engine.addFolderTrack());
                if (t == nullptr)
                    throw Problem { "The track could not be added." };
                if (text ("name").isNotEmpty())
                    t->setName (text ("name"));
                return describe (*t);
            }

            juce::var updateTrack() const
            {
                auto& t = track (text ("track_id"));
                const bool master = &t == engine.getMasterTrack();
                if (master && (has ("name") || has ("colour") || has ("mute") || has ("solo")))
                    throw Problem { "Only volume_db and pan can be changed on the master." };

                // Everything is checked before anything changes.
                const auto hex = text ("colour").trimCharactersAtStart ("#");
                if (has ("colour") && (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdefABCDEF")))
                    throw Problem { "colour must be a hex colour such as #3b8ad9." };
                const double volume = has ("volume_db") ? number ("volume_db") : 0.0, pan = has ("pan") ? number ("pan") : 0.0;
                if (volume > 6.0)   // the faders go to +30 dB, which nobody should get without their own hand on them
                    throw Problem { "volume_db can be 6 at most." };
                const bool mute = has ("mute") && flag ("mute"), solo = has ("solo") && flag ("solo");

                const auto before = object ({ { "volume_db", rounded (engine.getTrackVolumeDb (&t)) }, { "pan", rounded (engine.getTrackPan (&t)) } });
                begin ("Change Track");
                if (text ("name").isNotEmpty())                    t.setName (text ("name"));
                if (has ("colour"))                                engine.setTrackColour ({ &t }, juce::Colour::fromString ("ff" + hex), false);
                if (has ("mute") && mute != t.isMuted (false))     engine.toggleTrackMute (&t);
                if (has ("solo") && solo != t.isSolo (false))      engine.toggleTrackSolo (&t);
                if (has ("volume_db"))                             engine.setTrackVolumeDb (&t, (float) volume);
                if (has ("pan"))                                   engine.setTrackPan (&t, (float) pan);
                return object ({ { "before", before }, { "track", describe (t) } });
            }

            juce::var duplicateTrack() const
            {
                auto& t = track (text ("track_id"));
                if (! engine.canDuplicateTrack (&t))
                    throw Problem { "The master and frozen tracks can't be duplicated." };
                begin ("Duplicate Track");
                const Aerion::UndoStep::Hold oneStep;
                const auto copies = engine.duplicateTracks ({ &t });
                if (copies.isEmpty())
                    throw Problem { "The track could not be duplicated." };
                return describe (*copies.getFirst());
            }

            juce::var moveTrack() const
            {
                auto& t = track (text ("track_id"));
                te::FolderTrack* folder = nullptr;
                if (has ("folder_id") && (folder = dynamic_cast<te::FolderTrack*> (&track (text ("folder_id")))) == nullptr)
                    throw Problem { "folder_id is not a folder track." };
                if (&t == engine.getMasterTrack() || &t == folder || (folder != nullptr && folder->isAChildOf (t)))
                    throw Problem { "This track cannot go there." };

                te::Track* last = folder == nullptr ? t.getParentFolderTrack() : nullptr;
                if (folder != nullptr)
                    for (auto* child : folder->getAllAudioSubTracks (false))
                        if (child != &t)
                            last = child;
                if (folder == nullptr && last == nullptr)
                    return describe (t);   // at the top level already
                begin ("Move Track");
                engine.moveTrackAfter (&t, last, folder);
                engine.syncFolderRouting();
                return describe (t);
            }

            juce::var updateClip() const
            {
                auto& c = clip (text ("clip_id"));
                const bool mute = has ("mute") && flag ("mute");
                const double start = has ("start_seconds") ? juce::jmax (0.0, number ("start_seconds")) : 0.0;
                begin ("Change Clip");
                if (text ("name").isNotEmpty())  c.setName (text ("name"));
                if (has ("mute"))                c.setMuted (mute);
                if (has ("start_seconds"))       c.setStart (te::TimePosition::fromSeconds (start), false, true);
                return object ({ { "name", c.getName() }, { "mute", c.isMuted() },
                                 { "start_seconds", rounded (c.getPosition().getStart().inSeconds()) },
                                 { "end_seconds", rounded (c.getPosition().getEnd().inSeconds()) } });
            }

            //==================================================================
            struct Note { int pitch, velocity; double start, length; };

            /** The notes given, checked before anything changes; ends are cut at the clip's. */
            std::vector<Note> notes (double clipLength) const
            {
                const auto* list = args["notes"].getArray();
                if (list == nullptr || list->size() > 2000)
                    throw Problem { "notes must be a list of at most 2000 notes." };

                std::vector<Note> out;
                for (auto& v : *list)
                {
                    const Runner note { engine, v };
                    const double pitch = note.number ("pitch"), start = note.number ("start_beat"), length = note.number ("length_beats");
                    const double velocity = note.has ("velocity") ? note.number ("velocity") : 100.0;
                    const auto which = "Note " + juce::String ((int) out.size() + 1) + ": ";
                    if (pitch < 0 || pitch > 127 || velocity < 1 || velocity > 127)
                        throw Problem { which + "pitch must be from 0 to 127 and velocity from 1 to 127." };
                    if (length <= 0.0 || start < 0.0 || start >= clipLength)
                        throw Problem { which + "it must start inside the clip, which is " + juce::String (clipLength) + " beats long, and have a length." };
                    out.push_back ({ juce::roundToInt (pitch), juce::roundToInt (velocity), start, juce::jmin (length, clipLength - start) });
                }
                return out;
            }

            te::MidiClip& midiClip() const
            {
                if (auto* m = dynamic_cast<te::MidiClip*> (&clip (text ("clip_id"))))
                    return *m;
                throw Problem { "This is an audio clip. It has no notes." };
            }

            /** Note times are kept from where the clip's content starts, which trimming its left edge moves. */
            static double contentOffset (te::MidiClip& c)   { return c.getOffsetInBeats().inBeats(); }

            void write (te::MidiClip& c, const std::vector<Note>& list) const
            {
                const double offset = contentOffset (c);
                for (auto& n : list)
                    c.getSequence().addNote (n.pitch, te::BeatPosition::fromBeats (n.start + offset), te::BeatDuration::fromBeats (n.length),
                                             n.velocity, 0, &engine.getUndoManager());
            }

            juce::var createMidiClip() const
            {
                auto* t = dynamic_cast<te::AudioTrack*> (&track (text ("track_id")));
                if (t == nullptr || ! (bool) t->state[IDs::isMidiTrack])
                    throw Problem { "Notes need a MIDI track. add_track can add one." };
                if (engine.isTrackFrozen (t) || engine.isTrackFreezing (t))
                    throw Problem { "This track is frozen. It has to be unfrozen in Aerion first." };

                const double start = number ("start_beat"), length = number ("length_beats");
                if (start < 0.0 || length <= 0.0 || start + length > 20000.0)
                    throw Problem { "The clip needs a start_beat from 0 and a length_beats above 0." };
                const auto list = notes (length);

                for (auto* c : t->getClips())
                    if (c->getStartBeat().inBeats() < start + length - 0.001 && c->getEndBeat().inBeats() > start + 0.001)
                        throw Problem { "The clip " + c->getName() + " (id " + c->itemID.toString() + ") is already there. "
                                        "Use another place or track, or change that clip with edit_notes." };

                auto& tempo = engine.getEdit().tempoSequence;
                begin ("Write MIDI Clip");
                const auto name = text ("name").isNotEmpty() ? text ("name") : t->getName();
                auto c = t->insertMIDIClip (name, { tempo.toTime (te::BeatPosition::fromBeats (start)),
                                                    tempo.toTime (te::BeatPosition::fromBeats (start + length)) }, nullptr);
                if (c == nullptr)
                    throw Problem { "The clip could not be added." };
                write (*c, list);
                return object ({ { "clip_id", c->itemID.toString() }, { "notes", (int) list.size() }, { "track", describe (*t) } });
            }

            juce::var getNotes() const
            {
                auto& c = midiClip();
                const double offset = contentOffset (c), length = c.getLengthInBeats().inBeats();
                juce::Array<juce::var> out;
                int hidden = 0;
                for (auto* n : c.getSequence().getNotes())
                {
                    const double start = n->getStartBeat().inBeats() - offset;
                    if (start < -0.001 || start >= length || out.size() >= 2000)
                        ++hidden;
                    else
                        out.add (object ({ { "pitch", n->getNoteNumber() }, { "start_beat", rounded (start) },
                                           { "length_beats", rounded (n->getLengthBeats().inBeats()) }, { "velocity", n->getVelocity() } }));
                }
                return object ({ { "name", c.getName() }, { "length_beats", rounded (length) }, { "notes", out }, { "notes_not_listed", hidden } });
            }

            juce::var editNotes() const
            {
                auto& c = midiClip();
                const auto mode = text ("mode");
                if (mode != "add" && mode != "replace")
                    throw Problem { "mode must be add or replace." };
                const auto list = notes (c.getLengthInBeats().inBeats());
                begin ("Change Notes");
                if (mode == "replace")
                    c.getSequence().removeAllNotes (&engine.getUndoManager());
                write (c, list);
                return object ({ { "clip", c.getName() }, { "notes_now", c.getSequence().getNumNotes() } });
            }

            /** The tempo, time signature and key in the arguments, checked. */
            struct SongValues { double bpm = 0.0; int beats = 4, unit = 4; AudioEngineManager::ProjectKey key; };

            SongValues songValues() const
            {
                const double bpm = has ("tempo_bpm") ? number ("tempo_bpm") : 0.0;
                if (has ("tempo_bpm") && (bpm < 20.0 || bpm > 999.0))
                    throw Problem { "tempo_bpm must be from 20 to 999." };

                const auto sig = juce::StringArray::fromTokens (text ("time_signature"), "/", {});
                const int beats = sig[0].getIntValue(), unit = sig[1].getIntValue();
                if (has ("time_signature") && (sig.size() != 2 || beats < 1 || beats > 32 || ! juce::isPowerOfTwo (unit) || unit < 1 || unit > 32))
                    throw Problem { "time_signature must look like 4/4 or 6/8." };

                AudioEngineManager::ProjectKey key;
                if (has ("key"))
                {
                    auto name = text ("key");
                    key.minor = name.endsWith ("m") || name.endsWithIgnoreCase (" minor");
                    static constexpr int roots[] = { 9, 11, 0, 2, 4, 5, 7 };   // A to G
                    const int letter = (int) juce::CharacterFunctions::toUpperCase (name[0]) - 'A';
                    if (letter < 0 || letter > 6)
                        throw Problem { "key must look like C, F#m or Bb." };
                    key.root = (roots[letter] + (name[1] == '#' ? 1 : name[1] == 'b' ? 11 : 0)) % 12;
                }
                return { bpm, beats, unit, key };
            }

            juce::var place (double beat) const
            {
                auto& ts = engine.getEdit().tempoSequence;
                const auto time = ts.toTime (te::BeatPosition::fromBeats (beat));
                const auto at = ts.toBarsAndBeats (time + te::TimeDuration::fromSeconds (1.0e-6));   // not the end of the bar before
                return object ({ { "bar", at.bars + 1 }, { "beat", rounded (at.beats.inBeats() + 1.0) }, { "seconds", rounded (time.inSeconds()) } });
            }

            /** Every change after the start of the song. */
            juce::var songChanges() const
            {
                constexpr int kMost = 100;   // of each kind; a song's tempo map can have very many
                juce::Array<juce::var> tempos, sigs, keys;
                auto add = [this] (juce::Array<juce::var>& list, double beat, const char* name, const juce::var& value)
                {
                    auto v = place (beat);
                    v.getDynamicObject()->setProperty (name, value);
                    list.add (v);
                };
                for (int i = 1; i < juce::jmin (engine.getNumTempos(), kMost + 1); ++i)
                {
                    add (tempos, engine.getTempoStartBeat (i), "tempo_bpm", rounded (engine.getTempoBpm (i)));
                    tempos.getReference (tempos.size() - 1).getDynamicObject()->setProperty ("gradual", engine.isTempoGradual (i));
                }
                for (int i = 1; i < juce::jmin (engine.getNumTimeSigs(), kMost + 1); ++i)
                    add (sigs, engine.getTimeSigStartBeat (i), "time_signature", engine.getTimeSigAtIndex (i));
                const auto all = engine.getKeyChanges();
                for (int i = 1; i < juce::jmin ((int) all.size(), kMost + 1); ++i)
                    add (keys, all[(size_t) i].beat, "key", AudioEngineManager::getKeyName (all[(size_t) i].key));
                return object ({ { "tempo", tempos }, { "time_signature", sigs }, { "key", keys },
                                 { "all_listed", engine.getNumTempos() <= kMost + 1 && engine.getNumTimeSigs() <= kMost + 1 && (int) all.size() <= kMost + 1 } });
            }

            /** The bar and beat in the arguments, as a beat of the song. */
            double songBeat() const
            {
                const double bar = number ("bar"), beat = has ("beat") ? number ("beat") : 1.0;
                if (bar < 1.0 || bar > 100000.0 || bar != std::floor (bar))
                    throw Problem { "bar must be a whole number, from 1." };
                auto& ts = engine.getEdit().tempoSequence;
                auto beatOf = [&ts] (int bars)
                {
                    const double b = ts.toBeats (ts.toTime (te::tempo::BarsAndBeats { bars, {} })).inBeats();
                    return std::round (b * 1000.0) / 1000.0;
                };
                const double start = beatOf ((int) bar - 1), length = beatOf ((int) bar) - start;
                if (beat < 1.0 || beat >= length + 1.0)
                    throw Problem { "Bar " + juce::String ((int) bar) + " has the beats 1 to " + juce::String (juce::roundToInt (length)) + "." };
                return start + beat - 1.0;
            }

            juce::var setSongChange() const
            {
                const auto values = songValues();
                const double beat = songBeat();
                const bool gradual = has ("gradual") && flag ("gradual");
                if (! has ("tempo_bpm") && ! has ("time_signature") && ! has ("key"))
                    throw Problem { "Give tempo_bpm, time_signature or key." };
                if (gradual && (! has ("tempo_bpm") || beat < 0.0001))
                    throw Problem { "gradual needs a tempo_bpm, and a place after the start of the song." };
                if ((has ("time_signature") || has ("key")) && has ("beat") && number ("beat") != 1.0)
                    throw Problem { "Time signature and key change at the start of a bar: leave out beat." };

                begin ("Change Song");
                const Aerion::UndoStep::Hold oneStep;
                if (has ("time_signature"))
                    keepingBeats ([&] { engine.setTimeSigAtBeat (beat, values.beats, values.unit); });
                if (has ("tempo_bpm"))  engine.setTempoChange (beat, values.bpm, gradual);
                if (has ("key"))        engine.addKeyChange (beat, values.key);
                return object ({ { "changed_at", place (beat) }, { "changes_within_song", songChanges() } });
            }

            juce::var removeSongChange() const
            {
                const auto what = text ("what");
                if (what != "tempo" && what != "time_signature" && what != "key" && what != "all")
                    throw Problem { "what must be tempo, time_signature, key or all." };
                const double beat = songBeat();
                if (beat < 0.0001)
                    throw Problem { "The start of the song always has a tempo, a time signature and a key. set_song changes them." };

                auto wanted = [&] (const char* kind) { return what == "all" || what == kind; };
                auto find = [beat] (int count, auto beatAt)
                {
                    for (int i = 1; i < count; ++i)
                        if (std::abs (beatAt (i) - beat) < 0.001)
                            return i;
                    return 0;
                };
                const auto all = engine.getKeyChanges();
                const int tempo = wanted ("tempo") ? find (engine.getNumTempos(), [this] (int i) { return engine.getTempoStartBeat (i); }) : 0;
                const int sig = wanted ("time_signature") ? find (engine.getNumTimeSigs(), [this] (int i) { return engine.getTimeSigStartBeat (i); }) : 0;
                const int key = wanted ("key") ? find ((int) all.size(), [&all] (int i) { return all[(size_t) i].beat; }) : 0;
                if (tempo + sig + key == 0)
                    throw Problem { "There is no such change at that place. get_project lists them." };

                begin ("Remove Song Change");
                const Aerion::UndoStep::Hold oneStep;
                engine.removeTempoAtIndex (tempo);   // 0, the start, is left alone
                engine.removeKeyChange (key);
                if (sig > 0)
                    keepingBeats ([&] { engine.removeTimeSigAtIndex (sig); });
                return object ({ { "changes_within_song", songChanges() } });
            }

            /** A new lower number changes how long a beat lasts: clips stay on theirs. */
            template <typename Change>
            void keepingBeats (Change&& change) const
            {
                te::EditTimecodeRemapperSnapshot clips;
                clips.savePreChangeState (engine.getEdit());
                change();
                clips.remapEdit (engine.getEdit());
            }

            juce::var setSong() const
            {
                const auto values = songValues();
                begin ("Set Song");
                const Aerion::UndoStep::Hold oneStep;
                if (has ("tempo_bpm"))       engine.setTempo (values.bpm);
                if (has ("time_signature"))  engine.setTimeSig (values.beats, values.unit);
                if (has ("key"))             engine.setProjectKey (values.key);
                return object ({ { "tempo_bpm", rounded (engine.getTempoBpm (0)) }, { "time_signature", engine.getTimeSigAtIndex (0) },
                                 { "key", AudioEngineManager::getKeyName (engine.getProjectKey()) } });
            }

            juce::var transport() const
            {
                if (engine.isRecording())
                    throw Problem { "Aerion is recording, so the transport is left alone." };
                const auto action = text ("action");
                if (action == "play")         engine.play();
                else if (action == "stop")    engine.stop();
                else if (action == "locate")  engine.setTransportPosition (juce::jmax (0.0, number ("seconds")));
                else if (action == "loop")
                {
                    if (has ("start_seconds") || has ("end_seconds"))
                    {
                        const double start = juce::jmax (0.0, number ("start_seconds")), end = number ("end_seconds");
                        if (end < start + 0.05)
                            throw Problem { "end_seconds must be after start_seconds." };
                        engine.getEdit().getTransport().setLoopRange ({ te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (end) });
                    }
                    if (! engine.isLooping())
                        engine.toggleLoop();
                }
                else if (action == "loop_off")
                {
                    if (engine.isLooping())
                        engine.toggleLoop();
                }
                else
                    throw Problem { "action must be play, stop, locate, loop or loop_off." };
                return object ({ { "playing", engine.isPlaying() }, { "playhead_seconds", rounded (engine.getTransportPosition()) },
                                 { "loop", engine.isLooping() } });
            }

            juce::var addMarker() const
            {
                const double at = juce::jmax (0.0, number ("seconds"));
                if (text ("name").isEmpty())
                    throw Problem { "The marker needs a name." };
                auto* markers = engine.getEdit().getMarkerTrack();
                if (markers == nullptr)
                    throw Problem { "This project has no marker track." };
                begin ("Add Marker");
                markers->insertNewClip (te::TrackItem::Type::marker, text ("name"),
                                        { te::TimePosition::fromSeconds (at), te::TimePosition::fromSeconds (at + 1.0) }, nullptr);
                return object ({ { "added", text ("name") }, { "seconds", rounded (at) } });
            }

            juce::var findPlugins() const
            {
                juce::Array<juce::var> found;
                int total = 0;
                for (auto& d : engine.getEngine().getPluginManager().knownPluginList.getTypes())
                    if (text ("text").isEmpty() || (d.name + " " + d.descriptiveName + " " + d.manufacturerName + " " + d.category).containsIgnoreCase (text ("text")))
                        if (++total <= 100)
                            found.add (object ({ { "plugin_id", d.createIdentifierString() }, { "name", d.name }, { "full_name", d.descriptiveName }, { "maker", d.manufacturerName },
                                                 { "category", d.category }, { "format", d.pluginFormatName }, { "instrument", d.isInstrument } }));
                return object ({ { "found", total }, { "plugins", found } });
            }

            juce::var addPlugin() const
            {
                auto& t = track (text ("track_id"));
                if (auto* at = dynamic_cast<te::AudioTrack*> (&t); at != nullptr && (engine.isTrackFrozen (at) || engine.isTrackFreezing (at)))
                    throw Problem { "This track is frozen. It has to be unfrozen in Aerion first." };
                for (auto& d : engine.getEngine().getPluginManager().knownPluginList.getTypes())
                    if (d.createIdentifierString() == text ("plugin_id"))
                    {
                        begin ("Add Plugin");
                        if (engine.addPluginToTrack (&t, d) == nullptr)
                            throw Problem { d.name + " could not be loaded." };
                        return describe (t);
                    }
                throw Problem { "No installed plugin has this id. find_plugins lists them." };
            }

            static juce::var shown (te::AutomatableParameter& p)
            {
                return object ({ { "shows", p.getCurrentValueAsStringWithLabel() },
                                 { "position", std::round (p.getCurrentNormalisedValue() * 1.0e5) / 1.0e5 } });
            }

            juce::var parameters() const
            {
                juce::Array<juce::var> out;
                int index = 0, matches = 0;
                auto* device = aerions (plugin());
                std::set<juce::String> explained;
                for (auto* p : plugin().getAutomatableParameters())
                {
                    if ((text ("text").isEmpty() || p->getParameterName().containsIgnoreCase (text ("text"))) && ++matches <= 300)
                    {
                        auto v = shown (*p);
                        v.getDynamicObject()->setProperty ("index", index);
                        v.getDynamicObject()->setProperty ("name", p->getParameterName());
                        if (p->hasAutomationPoints())
                            v.getDynamicObject()->setProperty ("automated", true);
                        if (device != nullptr)
                            if (const auto does = Devices::helpFor (device->info.id, p->paramID); does.isNotEmpty() && explained.insert (does).second)
                                v.getDynamicObject()->setProperty ("does", does);
                        if (device != nullptr)
                            for (auto* own : device->getParameters())
                                if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (own); c != nullptr && c->paramID == p->paramID)
                                    v.getDynamicObject()->setProperty ("choices", juce::var (c->choices));
                        out.add (v);
                    }
                    ++index;
                }
                return object ({ { "matching", matches }, { "parameters", out } });
            }

            juce::var setPlugin() const
            {
                auto& p = plugin();
                if (auto* t = dynamic_cast<te::AudioTrack*> (p.getOwnerTrack()); t != nullptr && (engine.isTrackFrozen (t) || engine.isTrackFreezing (t)))
                    throw Problem { "This track is frozen. It has to be unfrozen in Aerion first." };

                struct Change { te::AutomatableParameter* parameter; float position; };
                std::vector<Change> changes;
                const auto all = p.getAutomatableParameters();
                const auto& wanted = args["changes"];
                if (has ("changes") && ! wanted.isArray())
                    throw Problem { "changes must be a list." };
                for (int i = 0; i < juce::jmin (64, wanted.size()); ++i)
                {
                    const Runner one { engine, wanted[i] };
                    const double index = one.number ("parameter_index");
                    if (index < 0 || index >= all.size())
                        throw Problem { "There is no parameter " + juce::String (index) + ". get_plugin_parameters lists them." };
                    auto& param = *all[(int) index];
                    if (one.has ("value") == one.has ("position"))
                        throw Problem { param.getParameterName() + ": give either value or position." };

                    if (one.has ("value"))
                    {
                        const auto found = findParameterValue ([&param] (float at)
                        {
                            const auto t = param.valueToString (param.valueRange.convertFrom0to1 (at)), label = param.getLabel();
                            return label.isEmpty() || t.endsWith (label) ? t : t + " " + label;
                        }, one.text ("value"));
                        if (! found.matches)
                            throw Problem { param.getParameterName() + " cannot be set to \"" + one.text ("value") + "\". "
                                            + (found.closest.isNotEmpty() ? "The closest it shows is \"" + found.closest + "\"; it goes " : juce::String ("It goes "))
                                            + "from \"" + found.lowest + "\" to \"" + found.highest + "\". Nothing was changed." };
                        changes.push_back ({ &param, found.position });
                    }
                    else
                    {
                        const double position = one.number ("position");
                        if (position < 0.0 || position > 1.0)
                            throw Problem { param.getParameterName() + ": position must be from 0 to 1." };
                        changes.push_back ({ &param, (float) position });
                    }
                }
                if (changes.empty() && ! has ("bypass"))
                    throw Problem { "Give changes or bypass." };
                const bool bypass = has ("bypass") && flag ("bypass");

                auto out = object ({ { "plugin", p.getName() } });
                if (has ("bypass"))
                {
                    begin ("Bypass Plugin");
                    engine.setPluginBypassed (&p, bypass);
                }
                out.getDynamicObject()->setProperty ("bypassed", ! p.isEnabled());

                juce::Array<juce::var> before, report;
                for (auto& c : changes)
                    before.add (shown (*c.parameter));
                for (auto& c : changes)
                    c.parameter->setNormalisedParameter (c.position, juce::sendNotification);
                for (size_t i = 0; i < changes.size(); ++i)   // read last: one parameter can move another
                {
                    auto& param = *changes[i].parameter;
                    auto v = object ({ { "name", param.getParameterName() }, { "before", before[(int) i] }, { "now", shown (param) } });
                    if (param.hasAutomationPoints())
                        v.getDynamicObject()->setProperty ("automated", true);
                    report.add (v);
                }
                out.getDynamicObject()->setProperty ("parameters", report);
                return out;
            }

            void refuseIfFrozen (te::Plugin& p) const
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (p.getOwnerTrack()); t != nullptr && (engine.isTrackFrozen (t) || engine.isTrackFreezing (t)))
                    throw Problem { "This track is frozen. It has to be unfrozen in Aerion first." };
            }

            static Devices::Device* aerions (te::Plugin& p)
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
                return ext != nullptr ? dynamic_cast<Devices::Device*> (ext->getAudioPluginInstance()) : nullptr;
            }

            Devices::Device& deviceWithSounds() const
            {
                auto* d = aerions (plugin());
                if (d == nullptr || ! d->usesMediaFile()) throw Problem { plugin().getName() + " takes no sound files here." };
                return *d;
            }

            /** Names only: where the user keeps their files is not the model's business. */
            static juce::var sound (const Devices::Device& d, int slot)
            {
                const auto f = d.getMediaFile (slot);
                return object ({ { "slot", slot }, { "name", d.getMediaSlotName (slot) }, { "file", f == juce::File() ? juce::var() : juce::var (f.getFileName()) },
                                 { "missing", f != juce::File() && ! f.existsAsFile() } });
            }
            juce::var sounds() const
            {
                auto& d = deviceWithSounds();
                juce::Array<juce::var> out;
                for (int i = 0; i < d.getNumMediaSlots(); ++i) out.add (sound (d, i));
                return object ({ { "plugin", plugin().getName() }, { "sounds", out } });
            }
            juce::var setSound() const
            {
                auto& d = deviceWithSounds();
                refuseIfFrozen (plugin());
                const double wanted = number ("slot");
                const int slot = (int) wanted;
                if (wanted != slot || ! juce::isPositiveAndBelow (slot, d.getNumMediaSlots())) throw Problem { "There is no slot " + text ("slot") + ". get_plugin_sounds lists them." };
                const auto path = text ("file").trim();
                if (path.isNotEmpty() && ! juce::File::isAbsolutePath (path)) throw Problem { "Give the full path of the file, as the user wrote it." };
                const auto file = path.isEmpty() ? juce::File() : juce::File (path);
                if (path.isNotEmpty() && (! file.existsAsFile() || ! file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;nam"))) throw Problem { "There is no sound file at this path. Nothing was changed." };
                const auto before = sound (d, slot);
                if (! d.setMediaFile (file, slot)) throw Problem { path.isEmpty() ? "This place has no sound of its own to go back to." : "This place cannot use the file " + file.getFileName() + ". Nothing was changed." };
                engine.getEdit().pluginChanged (plugin());
                return object ({ { "before", before }, { "now", sound (d, slot) } });
            }

            juce::var movePlugin() const
            {
                auto& p = plugin();
                refuseIfFrozen (p);
                auto* t = p.getOwnerTrack();
                const int last = AudioEngineManager::getInsertDevices (t).size() - 1;
                const double wanted = number ("position");
                if (wanted < 0 || wanted > last) throw Problem { "position must be from 0 to " + juce::String (last) + "." };
                begin ("Move Plugin");
                engine.moveInsertDevice (t, &p, (int) wanted);
                return describe (*t);
            }

            static juce::String beatId (const Devices::Riffs::Riff& r)   { return r.instrument + "/" + r.style + "/" + r.name; }
            juce::var findBeats() const
            {
                const auto wanted = text ("text").trim(), instrument = text ("instrument");
                juce::Array<juce::var> found;
                std::map<juce::String, int> styles;
                for (auto& r : Devices::Riffs::all())
                {
                    if (instrument.isNotEmpty() && r.instrument != instrument) continue;
                    ++styles[r.instrument + "/" + r.style];
                    if (wanted.isEmpty() || ! (r.style + " " + r.name).containsIgnoreCase (wanted) || found.size() >= 100) continue;
                    auto v = object ({ { "beat_id", beatId (r) }, { "bpm", r.bpm }, { "bars", r.bars }, { "length_beats", r.beats() } });
                    if (r.root >= 0) v.getDynamicObject()->setProperty ("root", juce::MidiMessage::getMidiNoteName (r.root, true, false, 4));
                    found.add (v);
                }
                if (wanted.isNotEmpty()) return object ({ { "beats", found } });
                juce::Array<juce::var> list;
                for (auto& [name, n] : styles) list.add (object ({ { "style", name }, { "patterns", n } }));
                return object ({ { "styles", list } });
            }
            juce::var addBeat() const
            {
                auto* t = dynamic_cast<te::AudioTrack*> (&track (text ("track_id")));
                if (t == nullptr || ! (bool) t->state[IDs::isMidiTrack]) throw Problem { "A pattern needs a MIDI track. add_track makes one." };
                if (engine.isTrackFrozen (t) || engine.isTrackFreezing (t)) throw Problem { "This track is frozen. It has to be unfrozen in Aerion first." };
                const double start = number ("start_beat");
                if (start < 0) throw Problem { "start_beat must not be negative." };
                for (auto& r : Devices::Riffs::all())
                {
                    if (! beatId (r).equalsIgnoreCase (text ("beat_id"))) continue;
                    auto riff = r;
                    if (const auto key = text ("key").trim(); key.isNotEmpty())
                    {
                        static const juce::StringArray sharp { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, flat { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
                        const int root = juce::jmax (sharp.indexOf (key, true), flat.indexOf (key, true));
                        if (root < 0) throw Problem { "key must be a note, such as F# or Bb." };
                        if (r.root < 0) throw Problem { "A drum pattern has no key." };
                        riff = r.inKey (root);
                    }
                    begin ("Add Beat");
                    auto* c = engine.importMidiFile (Devices::Riffs::fileFor (riff), t, engine.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (start)).inSeconds());
                    if (c == nullptr) throw Problem { "The pattern could not be added." };
                    return object ({ { "clip_id", c->itemID.toString() }, { "written_for_bpm", r.bpm }, { "suits_preset", Devices::Riffs::presetFor (r.instrument, r.style) }, { "track", describe (*t) } });
                }
                throw Problem { "There is no pattern with this id. find_beats lists them." };
            }

            static juce::AudioPluginInstance* instanceOf (te::Plugin& p)
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
                return ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
            }

            static int currentPreset (te::Plugin& p)
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
                auto* pi = ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
                return pi != nullptr ? pi->getCurrentProgram() : -1;
            }

            juce::var presets() const
            {
                auto& p = plugin();
                auto* device = aerions (p);
                if (device != nullptr) Devices::UserPresets::refresh (device->info.id);
                const int count = engine.getPluginNumPrograms (&p);
                const int builtIn = device != nullptr ? 1 + (int) device->getPresets().size() : count;
                juce::Array<juce::var> ready, own;
                for (int i = 0; i < juce::jmin (count, 512); ++i)
                    if (const auto n = engine.getPluginProgramName (&p, i); n.isNotEmpty())
                        (i < builtIn ? ready : own).add (n);
                auto* other = device == nullptr ? instanceOf (p) : nullptr;
                if (other != nullptr)
                    for (auto& n : Aerion::PluginStates::names (other->getPluginDescription())) own.add (n);
                return object ({ { "plugin", p.getName() }, { "current", engine.getPluginProgramName (&p, currentPreset (p)) },
                                 { "built_in", ready }, { "own", own }, { "can_save", device != nullptr || other != nullptr } });
            }

            juce::var loadPreset() const
            {
                auto& p = plugin();
                refuseIfFrozen (p);
                if (auto* device = aerions (p)) Devices::UserPresets::refresh (device->info.id);
                int found = -1;
                for (int i = 0; i < engine.getPluginNumPrograms (&p) && found < 0; ++i)
                    if (engine.getPluginProgramName (&p, i).trim().equalsIgnoreCase (text ("preset"))) found = i;
                auto* other = aerions (p) == nullptr ? instanceOf (p) : nullptr;
                const bool kept = other != nullptr && Aerion::PluginStates::names (other->getPluginDescription()).contains (text ("preset"), true);
                if (text ("preset").isEmpty() || (found < 0 && ! kept))
                    throw Problem { p.getName() + " has no preset \"" + text ("preset") + "\". get_plugin_presets lists them." };

                const auto was = engine.getPluginProgramName (&p, currentPreset (p));
                const auto all = p.getAutomatableParameters();
                juce::StringArray before;
                for (auto* a : all) before.add (a->getCurrentValueAsStringWithLabel());   // read from the plugin; positions follow later
                if (! kept)
                    engine.setPluginProgram (&p, found);
                else
                {
                    if (const auto r = Aerion::PluginStates::load (*other, text ("preset")); r.failed())
                        throw Problem { r.getErrorMessage() };
                    other->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withParameterInfoChanged (true));   // so that its parameters are read again
                    engine.getEdit().pluginChanged (p);
                }

                juce::Array<juce::var> changed;
                int count = 0;
                for (int i = 0; i < all.size(); ++i)
                    if (all[i]->getCurrentValueAsStringWithLabel() != before[i] && ++count <= 64)
                        changed.add (object ({ { "index", i }, { "name", all[i]->getParameterName() }, { "before", before[i] },
                                               { "now", all[i]->getCurrentValueAsStringWithLabel() } }));
                return object ({ { "plugin", p.getName() }, { "loaded", kept ? text ("preset") : engine.getPluginProgramName (&p, found) }, { "preset_before", was },
                                 { "settings_changed", count }, { "changes", changed } });
            }

            /** A plugin of another maker: all it keeps in a project. */
            void saveOther (const Confirm& confirm, const Reply& done) const
            {
                auto* instance = instanceOf (plugin());
                if (instance == nullptr) throw Problem { plugin().getName() + " cannot save presets: it is not loaded." };
                const auto name = text ("name");
                for (int i = 0; i < juce::jmin (512, engine.getPluginNumPrograms (&plugin())); ++i)
                    if (engine.getPluginProgramName (&plugin(), i).trim().equalsIgnoreCase (name)) throw Problem { "The plugin itself has a preset with this name. Choose another." };
                auto save = [&e = engine, id = text ("plugin_id"), name]
                {
                    const auto a = object ({ { "plugin_id", id } });
                    auto& p = Runner { e, a }.plugin();
                    auto* i = instanceOf (p);
                    if (i == nullptr) throw Problem { "The plugin is gone. Nothing was saved." };
                    if (const auto r = Aerion::PluginStates::save (*i, name); r.failed()) throw Problem { r.getErrorMessage() };
                    return ToolResult { toJson (object ({ { "saved", name }, { "plugin", p.getName() } })), false };
                };
                if (! Aerion::PluginStates::names (instance->getPluginDescription()).contains (name, true))
                    return done (save());
                confirm ("Replace \"" + name + "\"?", "Refract wants to replace your " + plugin().getName() + " preset \"" + name
                             + "\" with the plugin's present settings.\n\nThis cannot be undone.", "Replace",
                         [save, done] (bool yes)
                {
                    if (! yes) return done ({ "The user said no. The preset was not replaced.", true });
                    try                         { done (save()); }
                    catch (const Problem& p)    { done ({ p.text, true }); }
                });
            }

            /** For plugins of other makers: a picture of the window, after the actions if there are any. */
            void useWindow (const Confirm& confirm, const Reply& done, bool act) const
            {
                auto& p = plugin();
                if (aerions (p) != nullptr) throw Problem { "This is one of Aerion's own plugins. set_plugin reaches all of its controls." };
                std::vector<PluginWindow::Action> actions;
                if (act)
                {
                    refuseIfFrozen (p);
                    juce::String problem;
                    actions = PluginWindow::readActions (args["actions"], problem);
                    if (problem.isNotEmpty()) throw Problem { problem };
                }
                PluginWindow::use (engine, p, std::move (actions), confirm, done);
            }

            /** May ask first, so it answers through `done`. */
            void savePreset (const Confirm& confirm, const Reply& done) const
            {
                auto* device = aerions (plugin());
                if (device == nullptr)
                    return saveOther (confirm, done);

                // Looked up again after a question: the project may have changed.
                auto save = [&e = engine, id = text ("plugin_id"), name = text ("name")]
                {
                    const auto a = object ({ { "plugin_id", id } });
                    auto& p = Runner { e, a }.plugin();
                    auto* d = aerions (p);
                    if (d == nullptr) throw Problem { "The plugin is gone. Nothing was saved." };
                    if (const auto r = Devices::UserPresets::save (*d, name); r.failed()) throw Problem { r.getErrorMessage() };
                    d->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
                    e.getEdit().pluginChanged (p);
                    return ToolResult { toJson (object ({ { "saved", d->getProgramName (d->getCurrentProgram()) }, { "plugin", p.getName() } })), false };
                };

                Devices::UserPresets::refresh (device->info.id);
                const int existing = Devices::UserPresets::indexOf (device->info.id, text ("name"));
                if (existing < 0)
                    return done (save());

                const auto old = Devices::UserPresets::nameOf (device->info.id, existing);
                confirm ("Replace \"" + old + "\"?", "Refract wants to replace your " + juce::String (device->info.name) + " preset \"" + old
                             + "\" with the plugin's present settings.\n\nThis cannot be undone.", "Replace",
                         [save, done] (bool yes)
                {
                    if (! yes) return done ({ "The user said no. The preset was not replaced.", true });
                    try                         { done (save()); }
                    catch (const Problem& p)    { done ({ p.text, true }); }
                });
            }

            //==================================================================
            static juce::var describe (const MixStats& s)
            {
                if (s.silent)
                    return object ({ { "silent", true } });
                auto db = [] (double v)   { return std::round (v * 10.0) / 10.0; };
                static constexpr const char* names[] = { "sub_20_60", "bass_60_250", "low_mid_250_500", "mid_500_2k", "high_mid_2k_6k", "high_6k_20k" };
                auto* bands = new juce::DynamicObject();
                for (int b = 0; b < MixStats::kBands; ++b)
                    bands->setProperty (names[b], db (s.bandDb[b]));
                return object ({ { "lufs", db (s.lufs) }, { "loudest_3s_lufs", db (s.loudestLufs) }, { "true_peak_db", db (s.truePeakDb) },
                                 { "crest_db", db (s.crestDb) }, { "stereo_correlation", std::round (s.correlation * 100.0) / 100.0 },
                                 { "side_to_mid_db", db (s.widthDb) }, { "bands_db", juce::var (bands) } });
            }

            void measure (Reply done) const
            {
                const double start = number ("start_seconds"), end = number ("end_seconds");
                if (start < 0.0 || end < start + 0.5 || end > start + 60.5)
                    throw Problem { "The part must be from half a second to 60 seconds long." };
                if (engine.isRecording())
                    throw Problem { "Aerion is recording. Measure when that is done." };

                std::vector<int> targets { -1 };
                juce::StringArray trackIds, names;
                if (has ("track_ids") && args["track_ids"].size() > 0)
                {
                    const auto all = te::getAllTracks (engine.getEdit());
                    trackIds = ids ("track_ids");
                    if (trackIds.size() > 24)
                        throw Problem { "At most 24 tracks at once." };
                    for (auto& id : trackIds)
                    {
                        auto* t = dynamic_cast<te::AudioTrack*> (&track (id));
                        if (t == nullptr || ! all.contains (t))
                            throw Problem { "Only audio and MIDI tracks can be measured alone. " + id + " is neither." };
                        targets.push_back (all.indexOf (t));
                        names.add (t->getName());
                    }
                }

                measureMix (engine, targets, start, end, [trackIds, names, done] (const Measured& m)
                {
                    if (m.error.isNotEmpty() || m.stats.empty())
                        return done ({ "The measurement failed: " + m.error, true });
                    juce::Array<juce::var> tracks;
                    for (int i = 0; i < trackIds.size(); ++i)
                    {
                        auto v = describe (m.stats[(size_t) i + 1]);
                        v.getDynamicObject()->setProperty ("track_id", trackIds[i]);
                        v.getDynamicObject()->setProperty ("name", names[i]);
                        tracks.add (v);
                    }
                    done ({ toJson (object ({ { "mix", describe (m.stats[0]) }, { "tracks", tracks } })), false });
                });
            }

            juce::var undo() const
            {
                auto& um = engine.getUndoManager();
                if (! um.canUndo())
                    throw Problem { "There is nothing to undo." };
                const auto what = um.getUndoDescription();
                engine.undo();
                return object ({ { "undone", what.isEmpty() ? juce::String ("the last edit") : what } });
            }
        };
    }

    namespace
    {
        /** "2.5 kHz" is 2500, "1.2 s" is 1200 (ms), "4:1" is 4; empty without a number. */
        std::optional<double> numberIn (const juce::String& shown)
        {
            const auto t = shown.trim().replaceCharacter (0x2212, '-').replaceCharacter (',', '.').toLowerCase();
            auto start = t.indexOfAnyOf ("0123456789");
            if (start < 0)
                return {};
            if (start > 0 && t[start - 1] == '.')   // ".5"
                --start;
            const auto digits = t.substring (start).initialSectionContainingOnly ("0123456789.");
            const auto lead = t.substring (0, start).trimEnd();
            double v = digits.getDoubleValue();
            if (lead.endsWithChar ('-'))
                v = -v;
            const auto unit = t.substring (start + digits.length()).trim();
            if (unit.startsWith ("k"))                                                      v *= 1000.0;
            else if (unit == "s" || unit.startsWith ("s ") || unit.startsWith ("sec"))      v *= 1000.0;
            return v;
        }
    }

    ValueSearch findParameterValue (const std::function<juce::String (float)>& show, const juce::String& wantedText)
    {
        constexpr int steps = 200;
        ValueSearch out;
        const auto wanted = wantedText.trim();
        const auto target = numberIn (wanted);
        juce::StringArray texts;
        for (int i = 0; i <= steps; ++i)
            texts.add (show ((float) i / steps).trim());
        out.lowest = texts[0];
        out.highest = texts[steps];

        // As written: "Bell", "On", "-inf dB". In the middle of the positions that show it.
        for (int i = 0; i <= steps; ++i)
            if (texts[i].equalsIgnoreCase (wanted))
            {
                int last = i;
                while (last < steps && texts[last + 1] == texts[i])
                    ++last;
                // At an end of the range, the end itself.
                out.position = i == 0 ? 0.0f : last == steps ? 1.0f : (float) (i + last) / (2.0f * steps);
                out.closest = texts[i];
                out.matches = true;
                return out;
            }
        if (! target)
            return out;

        double best = std::numeric_limits<double>::max();
        auto consider = [&] (float at, const juce::String& t)
        {
            if (const auto v = numberIn (t); v && std::abs (*v - *target) < best)
            {
                best = std::abs (*v - *target);
                out.position = at;
                out.closest = t;
            }
        };
        for (int i = 0; i <= steps; ++i)
            consider ((float) i / steps, texts[i]);

        // Between the two steps around it, halving.
        for (int i = 0; i < steps; ++i)
        {
            const auto a = numberIn (texts[i]), b = numberIn (texts[i + 1]);
            if (! a || ! b || (*a - *target) * (*b - *target) > 0.0)
                continue;
            float low = (float) i / steps, high = (float) (i + 1) / steps;
            const bool rising = *b >= *a;
            for (int n = 0; n < 16; ++n)
            {
                const float middle = (low + high) * 0.5f;
                const auto t = show (middle).trim();
                const auto v = numberIn (t);
                if (! v)
                    break;
                consider (middle, t);
                ((*v < *target) == rising ? low : high) = middle;
            }
            break;
        }
        out.matches = best <= juce::jmax (0.011, std::abs (*target) * 0.02);
        return out;
    }

    static SongListener& songListener()
    {
        static SongListener listener;
        return listener;
    }
    void setSongListener (SongListener l)   { songListener() = std::move (l); }

    const juce::Array<Tool>& tools()
    {
        static const auto list = []
        {
            juce::Array<Tool> out;
            const auto parsed = juce::JSON::parse (kTools);
            jassert (parsed.isArray());
            if (auto* all = parsed.getArray())
                for (auto& t : *all)
                {
                    if ((bool) t.getProperty ("window", false) && ! PluginWindow::isSupported())
                        continue;
                    auto schema = object ({ { "type", "object" }, { "properties", t["properties"] }, { "additionalProperties", false } });
                    if (t.hasProperty ("required"))
                        schema.getDynamicObject()->setProperty ("required", t["required"]);
                    out.add ({ t["name"], t["title"], t["description"], schema, (bool) t.getProperty ("readOnly", false) });
                }
            return out;
        }();
        return list;
    }

    const Tool* findTool (const juce::String& name)
    {
        for (auto& t : tools())
            if (t.name == name)
                return &t;
        return nullptr;
    }

    void runTool (AudioEngineManager& engine, const juce::String& name, const juce::var& arguments, const Confirm& confirm, Reply done)
    {
        const Runner run { engine, arguments };
        auto answer = [] (const juce::var& v) { return ToolResult { toJson (v), false }; };

        try
        {
            if (const auto* tool = findTool (name); tool != nullptr && ! tool->readOnly && engine.isRecording())
                throw Problem { "Aerion is recording, so the project is left alone until that is done." };

            if (name == "delete_tracks" || name == "delete_clips")
            {
                const bool tracks = name == "delete_tracks";
                const auto ids = run.ids (tracks ? "track_ids" : "clip_ids");
                juce::StringArray names;
                for (auto& id : ids)
                {
                    if (id == "master")
                        throw Problem { "The master cannot be deleted." };
                    names.add (tracks ? run.track (id).getName() : run.clip (id).getName());
                }

                auto list = names;
                if (list.size() > 12)
                {
                    list.removeRange (12, list.size());
                    list.add ("and " + juce::String (names.size() - 12) + " more");
                }
                const auto what = juce::String (names.size()) + (tracks ? " track" : " clip") + (names.size() == 1 ? "" : "s");
                confirm ("Delete " + what + "?", "Refract wants to delete:\n\n" + list.joinIntoString ("\n") + "\n\nYou can undo this.", "Delete",
                         [&engine, ids, tracks, answer, done, what] (bool yes)
                {
                    if (! yes)
                        return done ({ "The user said no. Nothing was deleted.", true });
                    try
                    {
                        // Looked up again: the project may have changed while the question was open.
                        const juce::var none;
                        const Runner again { engine, none };
                        if (tracks)
                        {
                            juce::Array<te::Track*> doomed;
                            for (auto& id : ids)
                                doomed.add (&again.track (id));
                            engine.deleteTracks (doomed);
                        }
                        else
                        {
                            juce::Array<te::Clip*> doomed;
                            for (auto& id : ids)
                                doomed.add (&again.clip (id));
                            again.begin ("Delete Clips");
                            for (auto* c : doomed)
                                c->removeFromParent();
                        }
                        done (answer (object ({ { "deleted", what } })));
                    }
                    catch (const Problem& p) { done ({ p.text, true }); }
                });
                return;
            }

            if (name == "remove_plugin")
            {
                auto& p = run.plugin();
                run.refuseIfFrozen (p);
                const auto what = p.getName() + " from " + p.getOwnerTrack()->getName().quoted();
                confirm ("Remove " + p.getName() + "?", "Refract wants to remove " + what + ".", "Remove",
                         [&engine, id = run.text ("plugin_id"), what, answer, done] (bool yes)
                {
                    if (! yes) return done ({ "The user said no. Nothing was removed.", true });
                    try
                    {
                        const auto a = object ({ { "plugin_id", id } });
                        const Runner again { engine, a };
                        auto& found = again.plugin();
                        again.begin ("Remove Plugin");
                        engine.removePlugin (&found);
                        done (answer (object ({ { "removed", what } })));
                    }
                    catch (const Problem& problem) { done ({ problem.text, true }); }
                });
                return;
            }
            if (name == "break_down_song")
            {
                auto& clip = run.clip (run.text ("clip_id"));
                if (dynamic_cast<te::WaveAudioClip*> (&clip) == nullptr)
                    throw Problem { "That is not an audio clip. Read a MIDI clip with get_notes." };
                if (songListener() == nullptr)
                    throw Problem { "Listening to recordings is not available in this copy of Aerion." };
                return songListener() (clip.itemID, [answer, done] (const juce::var& found, const juce::String& error)
                {
                    done (error == "cancelled" ? ToolResult { "The user stopped it.", true }
                          : error.isNotEmpty() ? ToolResult { error, true } : answer (found));
                });
            }
            if (name == "measure_mix")
                return run.measure (done);   // a copy: a Problem is answered below
            if (name == "save_plugin_preset")
                return run.savePreset (confirm, done);
            if ((name == "look_at_plugin" || name == "use_plugin_window") && PluginWindow::isSupported())
                return run.useWindow (confirm, done, name == "use_plugin_window");

            juce::var result;
            if (name == "get_project")                 result = run.project();
            else if (name == "add_track")              result = run.addTrack();
            else if (name == "duplicate_track")        result = run.duplicateTrack();
            else if (name == "update_track")           result = run.updateTrack();
            else if (name == "move_track_to_folder")   result = run.moveTrack();
            else if (name == "update_clip")            result = run.updateClip();
            else if (name == "create_midi_clip")       result = run.createMidiClip();
            else if (name == "get_notes")              result = run.getNotes();
            else if (name == "edit_notes")             result = run.editNotes();
            else if (name == "set_song")               result = run.setSong();
            else if (name == "set_song_change")        result = run.setSongChange();
            else if (name == "remove_song_change")     result = run.removeSongChange();
            else if (name == "transport")              result = run.transport();
            else if (name == "add_marker")             result = run.addMarker();
            else if (name == "find_plugins")           result = run.findPlugins();
            else if (name == "add_plugin")             result = run.addPlugin();
            else if (name == "get_plugin_parameters")  result = run.parameters();
            else if (name == "set_plugin")             result = run.setPlugin();
            else if (name == "get_plugin_presets")     result = run.presets();
            else if (name == "load_plugin_preset")     result = run.loadPreset();
            else if (name == "move_plugin")            result = run.movePlugin();
            else if (name == "get_plugin_sounds")      result = run.sounds();
            else if (name == "set_plugin_sound")       result = run.setSound();
            else if (name == "find_beats")             result = run.findBeats();
            else if (name == "add_beat")               result = run.addBeat();
            else if (name == "undo")                   result = run.undo();
            else throw Problem { "Unknown tool: " + name };
            done (answer (result));
        }
        catch (const Problem& p)
        {
            done ({ p.text, true });
        }
    }
}
