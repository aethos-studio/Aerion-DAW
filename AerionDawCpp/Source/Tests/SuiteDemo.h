#pragma once
#include "../Devices/Device.h"
#include "../Devices/Soundscapes.h"
#include "../Devices/Riffs.h"
#include <iostream>

// AerionBench --demo=<folder>: short pieces played by the Aetheris Suite's
// instruments, as WAV files to listen to, with their levels.
namespace SuiteDemo
{
struct Note { double beat; int note; float velocity; double length = 0.25; };

/** How loud each part of the sound is: below 120 Hz, to 500, to 2000, to 8000, and above, against the whole. */
inline juce::String tone (const juce::AudioBuffer<float>& b, int n, double rate)
{
    using F = Devices::Svf;
    static constexpr double kEdges[4] = { 120, 500, 2000, 8000 };
    double sums[5] {}, all = 1.0e-12;
    for (int band = 0; band < 5; ++band)
    {
        F low[2], high[2];
        const auto up = band < 4 ? F::Coefficients::make (F::Type::lowPass, rate, kEdges[band], 0.71) : F::Coefficients();
        const auto down = band > 0 ? F::Coefficients::make (F::Type::highPass, rate, kEdges[band - 1], 0.71) : F::Coefficients();
        for (int i = 0; i < n; ++i)
        {
            float x = 0.5f * (b.getSample (0, i) + b.getSample (1, i));
            if (band == 0) all += x * x;
            if (band < 4) for (auto& f : low) x = f.process (x, up);
            if (band > 0) for (auto& f : high) x = f.process (x, down);
            sums[band] += x * x;
        }
    }
    juce::String s;
    for (double v : sums) s << juce::String (10.0 * std::log10 (v / all + 1.0e-12), 1).paddedLeft (' ', 7);
    return s;
}

inline void render (const juce::File& dir, const juce::String& name, Devices::Device& device, double bpm, double beats, const std::vector<Note>& notes)
{
    auto* d = &device;
    constexpr double rate = 48000;
    d->setNonRealtime (true);
    d->setRateAndBufferSizeDetails (rate, 512);
    d->prepareToPlay (rate, 512);
    const double perBeat = 60.0 / bpm * rate;
    juce::MidiBuffer all;
    for (auto& n : notes)
    {
        all.addEvent (juce::MidiMessage::noteOn (1, n.note, juce::jlimit (0.01f, 1.0f, n.velocity)), (int) (n.beat * perBeat));
        all.addEvent (juce::MidiMessage::noteOff (1, n.note), (int) ((n.beat + n.length) * perBeat) - 1);
    }
    const int total = (int) (beats * perBeat + 2 * rate);
    juce::AudioBuffer<float> out (2, total); out.clear();
    for (int at = 0; at < total; at += 512)
    {
        const int n = juce::jmin (512, total - at);
        juce::AudioBuffer<float> b (out.getArrayOfWritePointers(), 2, at, n);
        juce::MidiBuffer m; m.addEvents (all, at, n, -at);
        d->processBlock (b, m);
    }
    const auto file = dir.getChildFile (name + ".wav"); dir.createDirectory(); file.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0));
    w->writeFromAudioSampleBuffer (out, 0, total);
    std::cout << name.paddedRight (' ', 26) << "peak " << juce::String (Devices::gainToDb (out.getMagnitude (0, total)), 1).paddedLeft (' ', 6)
              << "  left " << juce::String (Devices::gainToDb (out.getRMSLevel (0, 0, (int) (beats * perBeat))), 1).paddedLeft (' ', 6)
              << "  right " << juce::String (Devices::gainToDb (out.getRMSLevel (1, 0, (int) (beats * perBeat))), 1).paddedLeft (' ', 6)
              << "  tone" << tone (out, (int) (beats * perBeat), rate) << std::endl;
}

inline void render (const juce::File& dir, const juce::String& name, const char* id, const char* preset, double bpm, double beats, std::vector<Note> notes, std::vector<std::pair<const char*, float>> set = {})
{
    auto d = Devices::create (id);
    for (int i = 0; i < d->getNumPrograms(); ++i) if (d->getProgramName (i) == preset) d->setCurrentProgram (i);
    for (auto& [p, v] : set) if (auto* q = d->findParameter (p)) q->setValueNotifyingHost (q->convertTo0to1 (v));
    render (dir, name, *d, bpm, beats, notes);
}

/** --tails: what is left of each drum after the strike, by the settings that shape it. For every
    stretch of time: the level, the level above 1.5 kHz, and how much that flutters. */
inline int drumTails()
{
    using F = Devices::Svf;
    constexpr double rate = 48000;
    static constexpr int kPieces[] = { 45, 47, 50, 41, 60, 36, 38 };
    static constexpr const char* kSettings[][2] = { { "plain", "" }, { "attack 75", "attack" }, { "punch 60", "punch" }, { "hard 80", "hard" } };
    for (int kit = 0; kit < 2; ++kit)
        for (int note : kPieces)
            for (auto& s : kSettings)
            {
                auto d = Devices::create ("drums");
                auto set = [&] (const char* id, float v) { auto* q = d->findParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
                set ("kit", (float) kit); for (auto* id : { "room", "punch", "drive", "attack", "hard" }) set (id, 0);
                if (*s[1] != 0) set (s[1], juce::String (s[0]).getTrailingIntValue());
                d->setNonRealtime (true); d->setRateAndBufferSizeDetails (rate, 512); d->prepareToPlay (rate, 512);
                juce::AudioBuffer<float> out (2, 512 * 100); out.clear();
                for (int at = 0; at < out.getNumSamples(); at += 512)
                {
                    juce::AudioBuffer<float> b (out.getArrayOfWritePointers(), 2, at, 512); juce::MidiBuffer m;
                    if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0);
                    d->processBlock (b, m);
                }
                std::cout << "kit " << kit << " note " << note << "  " << juce::String (s[0]).paddedRight (' ', 10);
                F hp[2]; const auto c = F::Coefficients::make (F::Type::highPass, rate, 1500, 0.71);
                std::vector<float> low, high;   // every 2 ms
                for (int i = 0; i + 96 <= out.getNumSamples(); i += 96)
                {
                    float x2 = 0, h2 = 0;
                    for (int k = 0; k < 96; ++k) { const float x = 0.5f * (out.getSample (0, i + k) + out.getSample (1, i + k)); const float h = hp[1].process (hp[0].process (x, c), c); x2 += x * x; h2 += h * h; }
                    low.push_back (std::sqrt (x2 / 96)); high.push_back (std::sqrt (h2 / 96));
                }
                for (auto [from, to] : { std::pair (0, 25), std::pair (50, 100), std::pair (100, 200), std::pair (200, 400) })
                {
                    double l = 0, h = 0, jump = 0;
                    for (int i = from; i < to; ++i) { l += low[(size_t) i] * low[(size_t) i]; h += high[(size_t) i] * high[(size_t) i]; if (i > from) jump += std::abs (Devices::gainToDb (high[(size_t) i] + 1e-7f) - Devices::gainToDb (high[(size_t) i - 1] + 1e-7f)); }
                    std::cout << "  | " << juce::String (from * 2).paddedLeft (' ', 3) << " ms " << juce::String (10 * std::log10 (l / (to - from) + 1e-14), 0).paddedLeft (' ', 4)
                              << juce::String (10 * std::log10 (h / (to - from) + 1e-14), 0).paddedLeft (' ', 5) << juce::String (jump / (to - from), 1).paddedLeft (' ', 5);
                }
                std::cout << "  | every 25 ms";
                for (int i = 0; i + 12 <= 300; i += 12) { double l = 0; for (int k = 0; k < 12; ++k) l += low[(size_t) (i + k)] * low[(size_t) (i + k)]; std::cout << " " << juce::roundToInt (10 * std::log10 (l / 12 + 1e-14)); }
                std::cout << std::endl;
            }
    return 0;
}

/** --play-drums=<project>,<wav>: the drum tracks of a project with their settings, without anything after the plugin. */
inline int playDrums (const juce::File& project, const juce::File& wav)
{
    const auto xml = juce::parseXML (project);
    if (xml == nullptr) return 1;
    const auto edit = juce::ValueTree::fromXml (*xml);
    std::function<juce::ValueTree (juce::ValueTree)> find = [&] (juce::ValueTree t) -> juce::ValueTree
    {
        if (t.hasType ("TRACK")) for (auto c : t) if (c["filename"].toString() == "aerion:drums") return t;
        for (auto c : t) if (auto f = find (c); f.isValid()) return f;
        return {};
    };
    const auto track = find (edit);
    if (! track.isValid()) return 1;
    std::vector<Note> notes; double beats = 0, bpm = 120;
    std::function<void (juce::ValueTree)> tempo = [&] (juce::ValueTree t) { if (t.hasType ("TEMPO") && (double) t["startBeat"] == 0) bpm = t["bpm"]; for (auto c : t) tempo (c); };
    tempo (edit);
    juce::MemoryBlock state;
    for (auto c : track)
    {
        if (c["filename"].toString() == "aerion:drums")
        {
            if (auto* block = c["state"].getBinaryData()) state = *block; else state.fromBase64Encoding (c["state"].toString());
        }
        if (! c.hasType ("MIDICLIP")) continue;
        const double start = (double) c["start"] * bpm / 60;
        for (auto n : c.getChildWithName ("SEQUENCE"))
            if (n.hasType ("NOTE")) { notes.push_back ({ start + (double) n["b"], (int) n["p"], (float) (int) n["v"] / 127.0f, 0.2 }); beats = juce::jmax (beats, notes.back().beat + 2); }
    }
    auto d = Devices::create ("drums");
    d->setStateInformation (state.getData(), (int) state.getSize());
    std::cout << notes.size() << " notes, " << bpm << " BPM, preset " << d->getProgramName (d->getCurrentProgram()) << "\n";
    for (auto* p : d->getParameters()) if (auto* r = dynamic_cast<juce::AudioProcessorParameterWithID*> (p); r != nullptr && std::abs (p->getValue() - p->getDefaultValue()) > 1.0e-4f) std::cout << "  " << r->paramID << " = " << p->getCurrentValueAsText() << "\n";
    render (wav.getParentDirectory(), wav.getFileNameWithoutExtension(), *d, bpm, beats, notes);
    return 0;
}

/** Ravenstring: chords, a chugging riff and a melody; then Voidtide behind a few notes. */
inline int runGuitar (const juce::File& dir)
{
    std::vector<Note> chords, riff, lead;
    const int roots[4] = { 40, 48, 43, 45 };
    for (int bar = 0; bar < 4; ++bar)
    {
        const double b = bar * 4;
        for (int i = 0; i < 4; ++i) chords.push_back ({ b + i, roots[bar], i ? 0.75f : 0.95f, 0.95 });
        for (int i = 0; i < 16; ++i) if (i % 8 != 3 && i % 8 != 6) riff.push_back ({ b + i * 0.25, 40 + (i > 11 ? bar % 2 : 0), i % 8 == 0 ? 0.95f : 0.40f, i % 8 == 0 ? 0.45 : 0.2 });
        for (int i = 0; i < 4; ++i) lead.push_back ({ b + i, std::array { 64, 67, 71, 69 }[(size_t) i] + (bar == 2 ? -2 : 0), 0.85f, 1.05 });
    }
    const auto device = Devices::create ("guitar");
    for (auto& p : device->getPresets())
    {
        const juce::String name (p.name); const bool tight = name == "Thrash Engine" || name == "Black Feather" || name == "Drop C Hammer" || name == "Chug Machine";
        const bool song = name.contains ("Cry") || name.contains ("Twin") || name.contains ("Lighthouse") || name.contains ("Morning") || name.contains ("Storm");
        render (dir, name.toLowerCase().replaceCharacter (' ', '-').removeCharacters ("'"), "guitar", p.name, tight ? 140 : 110, 16, tight ? riff : song ? lead : chords);
    }
    return 0;
}

/** --demo-piano: every preset of Ivorygrave with the same piece, then every one of its patterns. */
inline int runPiano (const juce::File& dir)
{
    std::vector<Note> piece;
    const int chords[4][4] = { { 45, 60, 64, 69 }, { 41, 57, 60, 65 }, { 48, 55, 64, 67 }, { 43, 59, 62, 67 } };
    for (int bar = 0; bar < 8; ++bar)
        for (int i = 0; i < 8; ++i)   // soft to loud and back, a melody on top
        {
            const float v = 0.35f + 0.55f * (1.0f - std::abs ((float) bar - 4.0f) / 4.0f);
            if (i == 0) piece.push_back ({ bar * 4.0, chords[bar % 4][0], v, 3.9 });
            piece.push_back ({ bar * 4.0 + i * 0.5, chords[bar % 4][1 + i % 3], v * 0.85f, 0.9 });
            if (i % 4 == 0) piece.push_back ({ bar * 4.0 + i * 0.5, chords[bar % 4][1 + (bar + i / 4) % 3] + 12, juce::jmin (1.0f, v * 1.1f), 1.8 });
        }
    const auto device = Devices::create ("piano");
    auto file = [] (const juce::String& n) { return n.toLowerCase().replaceCharacter (' ', '-').removeCharacters ("'"); };
    for (auto& p : device->getPresets()) render (dir, file (p.name), "piano", p.name, 84, 32, piece);
    for (auto& r : Devices::Riffs::all())
        if (r.instrument == "piano")
        {
            std::vector<Note> notes;
            for (auto& n : r.notes) notes.push_back ({ n.beat, n.note, n.velocity, n.length });
            render (dir.getChildFile ("patterns"), file (r.title()), "piano", Devices::Riffs::presetFor ("piano", r.style).toRawUTF8(), r.bpm, r.beats(), notes);
        }
    return 0;
}

/** Every preset of Feywind: a tune, with a held chord under its second half. */
inline int runFolkTunes (const juce::File& dir)
{
    std::vector<Note> tune;
    for (int i = 0; i < 16; ++i) tune.push_back ({ i * 1.0, std::array { 62, 65, 69, 67, 65, 64, 62, 69, 74, 72, 69, 67, 65, 67, 64, 62 }[(size_t) i], 0.8f, 0.95 });
    for (int k : { 50, 57, 62 }) tune.push_back ({ 16, k, 0.8f, 7.5 });
    const auto device = Devices::create ("celtic");
    for (auto& p : device->getPresets()) render (dir, juce::String (p.name).toLowerCase().replaceCharacter (' ', '-').removeCharacters ("'"), "celtic", p.name, 96, 24, tune);
    return 0;
}

/** Every world of Soundscapes over a chord progression, then its layers one by one. */
inline int runWorlds (const juce::File& dir)
{
    dir.createDirectory();
    std::vector<Note> chords; int bar = 0;
    for (auto& c : { std::array { 50, 57, 65 }, std::array { 46, 53, 62 }, std::array { 53, 57, 60 }, std::array { 48, 55, 64 } }) { for (int k : c) chords.push_back ({ bar * 8.0, k, 0.8f, 7.9 }); ++bar; }
    const auto device = Devices::create ("soundscape");
    for (auto& p : device->getPresets()) render (dir, juce::String (p.name).toLowerCase().replaceCharacter (' ', '-'), "soundscape", p.name, 84, 40, chords);
    for (int w = 0; w < Devices::Soundscapes::kWorlds; ++w)
        for (int k = 0; k < Devices::Soundscapes::numLayers; ++k)
        {
            std::vector<std::pair<const char*, float>> values { { "world", (float) w }, { "int", 60.0f } };
            for (int o = 0; o < Devices::Soundscapes::numLayers; ++o) if (o != k) values.push_back ({ Devices::Soundscapes::kLayerIds[o], 0.0f });
            render (dir.getChildFile ("layers"), juce::String (w) + "-" + Devices::Soundscapes::kLayerIds[k], "soundscape", "Init", 84, 32, chords, values);
        }
    return 0;
}

/** The war drums' own patterns, a fill with more and more Tom Layers, and one chord of Soundscapes in every octave. */
inline int runWar (const juce::File& dir)
{
    for (auto& r : Devices::Riffs::all())
        if (r.instrument == "drums" && r.style == "War Drums")
        {
            std::vector<Note> notes; for (auto& n : r.notes) notes.push_back ({ n.beat, n.note, n.velocity, n.length });
            for (auto* preset : { "War Thunder", "Siege Engines", "Thunder Behind the Hills" })
                if (juce::String (preset) == "War Thunder" || r.name == "Siege") render (dir, "drums-" + r.name + (r.name == "Siege" ? " - " + juce::String (preset) : juce::String()), "drums", preset, r.bpm, r.beats(), notes);
        }
    std::vector<Note> fill; int i = 0;
    for (int n : { 50, 50, 47, 47, 45, 45, 41, 41 }) fill.push_back ({ 0.5 * i++, n, 0.95f });
    fill.push_back ({ 4, 36, 1.0f }); fill.push_back ({ 4, 49, 1.0f });
    for (float layers : { 0.0f, 50.0f, 100.0f }) render (dir, "toms-layers-" + juce::String ((int) layers), "drums", "Init", 100, 8, fill, { { "wlay", layers } });
    for (int world : { 0, 3, 6 })
        for (int octave = 0; octave < 8; ++octave)
        {
            std::vector<Note> chord; for (int k : { 0, 7, 15 }) chord.push_back ({ 0, 12 * octave + k, 0.8f, 15.5 });
            render (dir, "veilwalker-" + juce::String (Devices::Soundscapes::worlds()[(size_t) world].name) + " C" + juce::String (octave - 1), "soundscape", "Init", 84, 16, chord, { { "world", (float) world }, { "int", 60.0f } });
        }
    return 0;
}

inline int run (const juce::File& dir)
{
    dir.createDirectory();
    juce::Random random (3);
    auto human = [&] (float v) { return v * (0.92f + 0.12f * random.nextFloat()); };
    std::vector<Note> rock, metal, blast, bass, low;
    for (int bar = 0; bar < 4; ++bar)
    {
        const double b = bar * 4;
        for (int i = 0; i < 8; ++i) rock.push_back ({ b + i * 0.5, bar == 3 && i == 7 ? 46 : 42, human (i % 2 ? 0.45f : 0.75f) });
        for (double k : { 0.0, 1.5, 2.0 }) rock.push_back ({ b + k, 36, human (0.88f) });
        for (double s : { 1.0, 3.0 }) rock.push_back ({ b + s, 38, human (0.92f) });
        rock.push_back ({ b + 1.75, 38, human (0.22f) }); rock.push_back ({ b + 2.75, 38, human (0.18f) });
        if (bar == 0) rock.push_back ({ 0, 49, 0.9f });

        for (int i = 0; i < 4; ++i) metal.push_back ({ b + i, bar % 2 ? 51 : 52, human (0.85f) });
        for (int i = 0; i < 16; ++i) if (i % 4 != 2 || bar == 3) metal.push_back ({ b + i * 0.25, 36, human (0.92f) });
        metal.push_back ({ b + 2, 38, 1.0f }); if (bar % 2 == 0) metal.push_back ({ b, 49, 0.95f });
        for (int i = 0; i < 16; ++i) { blast.push_back ({ b + i * 0.25, 36, human (0.85f) }); if (i % 2) blast.push_back ({ b + i * 0.25, 38, human (0.85f) }); else blast.push_back ({ b + i * 0.25, 51, human (0.7f) }); }
        const int root = std::array { 28, 31, 33, 35 }[(size_t) bar];
        for (int i = 0; i < 8; ++i) bass.push_back ({ b + i * 0.5, i == 7 ? root + 7 : i == 6 ? root + 12 : root, human (i % 2 ? 0.6f : 0.85f), 0.42 });
        for (int i = 0; i < 16; ++i) if (i % 4 != 3) low.push_back ({ b + i * 0.25, 28 + (i > 11 ? 1 : 0), human (0.95f), 0.2 });
    }
    for (int i = 0; i < 12; ++i) rock.push_back ({ 16 + i / 3.0, std::array { 50, 47, 45, 38 }[(size_t) (i / 3)], human (0.6f + 0.03f * (float) i) });
    rock.push_back ({ 20, 49, 1.0f }); rock.push_back ({ 20, 36, 1.0f });
    render (dir, "drums-rock", "drums", "Init", 112, 22, rock);
    render (dir, "drums-arena", "drums", "Arena Rock", 112, 22, rock);
    render (dir, "drums-metal", "drums", "Metal", 150, 16, metal);
    render (dir, "drums-metalcore", "drums", "Metalcore", 150, 16, metal);
    for (auto* p : { "Snare Cannon", "Broken Glass", "Street Riot", "Whisper to War", "Stadium Lights" }) render (dir, "drums-" + juce::String (p).toLowerCase().replaceCharacter (' ', '-'), "drums", p, 112, 22, rock);
    for (auto* p : { "Giant Snare", "Arena Hybrid" }) render (dir, "drums-" + juce::String (p).toLowerCase().replaceCharacter (' ', '-'), "drums", p, 112, 22, rock);
    for (auto* p : { "Iron Fist", "Breakdown", "No Mercy", "Polished Steel" }) render (dir, "drums-" + juce::String (p).toLowerCase().replaceCharacter (' ', '-'), "drums", p, 150, 16, metal);
    render (dir, "drums-blast", "drums", "Blast Beats", 210, 16, blast);
    render (dir, "drums-electronic", "drums", "Electronic", 124, 22, rock);
    render (dir, "bass-clean", "bass", "Init", 112, 16, bass);
    render (dir, "bass-rock", "bass", "Classic Rock", 112, 16, bass);
    render (dir, "bass-mute", "bass", "Motown Mute", 112, 16, bass);
    render (dir, "bass-grind", "bass", "Metal Grind", 150, 16, low);
    render (dir, "bass-drop-c", "bass", "Metalcore Low (drop C)", 150, 16, low);
    std::vector<Note> chords;
    for (int bar = 0; bar < 4; ++bar) for (int k : std::array { std::array { 57, 60, 64 }, std::array { 53, 57, 60 }, std::array { 48, 55, 64 }, std::array { 55, 59, 62 } }[(size_t) bar]) chords.push_back ({ bar * 4.0, k, 0.8f, 3.8 });
    for (auto* p : { "Super Saw", "Warm Pad", "Pluck", "Soft Keys", "Rock Organ", "Dark Strings", "Horror Choir" }) render (dir, "synth-" + juce::String (p).toLowerCase().replaceCharacter (' ', '-'), "synth", p, 100, 16, chords);
    // Every drum by itself, to compare levels.
    for (int kit = 0; kit < 3; ++kit)
        for (int note : { 36, 38, 40, 37, 42, 46, 44, 50, 47, 45, 49, 51, 53, 52, 39, 35, 63, 41, 60, 61, 57, 55, 59, 58, 62 })
            render (dir.getChildFile ("single"), juce::String (kit) + "-" + juce::String (note), "drums", "Init", 120, 1, { { 0, note, 0.85f } }, { { "kit", (float) kit } });
    return 0;
}
}
