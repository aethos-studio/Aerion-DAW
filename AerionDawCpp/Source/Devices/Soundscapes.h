#pragma once
#include "Instruments.h"

namespace Devices
{
/** Whole landscapes from a held chord: string sections, voices, horns, basses,
    a harp, a far melody, bells, war drums and the weather. Each world says what
    every layer does; the layers' levels are relative to that. What moves follows
    the song's beat, and is the same every time the song plays. */
class Soundscapes final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "soundscape", "Veilwalker", "Soundscapes", "Cinematic", "Celtic and cinematic worlds from a held chord: strings, voices, harp, drums, weather", true }; }

    enum Layer { strings, voices, horns, depths, harp, melody, bells, drums, nature, numLayers };
    static constexpr const char* kLayerIds[numLayers] = { "str", "voc", "horn", "deep", "harp", "mel", "bell", "drum", "nat" };
    static constexpr const char* kLayerNames[numLayers] = { "Strings", "Voices", "Horns", "Depths", "Harp", "Melody", "Bells", "War Drums", "Nature" };
    enum Sound { violins, violas, cellos, basses, men, hornSound, chimes, bowed, glass, bigDrum, harpSound, fiddle, whistle, lowWhistle, flute, frameDrum, numSounds };

    /** What a world is made of. */
    struct World
    {
        const char* name;
        std::array<float, numLayers> level;       // 1 = as a rule
        int lead, bell;
        std::array<int, 16> harpSteps;            // rungs of the chord's ladder, one per eighth; -1 rests
        const char* drums;                        // 32 sixteenths: O big, o soft big, f frame drum, . rest
        float wind, sea, rain, fire, thunder;
        float vowel;                              // 0 "oo" ... 1 "ah"
        float dark;                               // how much the strings are veiled
        float calm = 0;                           // dB quieter with every octave below the middle
    };
    static constexpr int kWorlds = 8;
    static const std::array<World, kWorlds>& worlds()
    {
        static const std::array<World, kWorlds> w { {
            { "Highland Dawn", { 1.0f, 0.7f, 0.6f, 0.8f, 0.9f, 1.0f, 0.5f, 0.0f, 0.5f }, lowWhistle, chimes, { 0, 2, 3, 4, 5, 4, 3, 2, 0, 2, 3, 5, 6, 5, 3, 2 }, "O.......o.......O.......o...o...", 0.8f, 0, 0, 0, 0, 0.5f, 0.35f },
            { "Sea Cliffs",    { 0.9f, 0.8f, 0.4f, 0.9f, 0.7f, 1.0f, 0.4f, 0.0f, 1.0f }, whistle, bowed, { 0, -1, 3, -1, 4, -1, 5, -1, 6, -1, 5, -1, 4, -1, 3, -1 }, "O...............o.......o.......", 0.4f, 1.0f, 0, 0, 0, 0.7f, 0.4f },
            { "Old Forest",    { 0.7f, 0.9f, 0.2f, 0.7f, 1.0f, 0.8f, 0.9f, 0.0f, 0.7f }, flute, glass, { 0, 3, 5, 3, 6, 5, 3, 5, 0, 3, 5, 6, 7, 6, 5, 3 }, "o.......f.......o.....f.f.......", 0.35f, 0, 0.55f, 0, 0, 0.15f, 0.6f },
            { "Stone Circle",  { 0.6f, 1.0f, 0.3f, 1.2f, 0.4f, 0.6f, 0.9f, 0.8f, 0.6f }, lowWhistle, bowed, { 0, -1, -1, 2, -1, -1, 3, -1, 0, -1, -1, 2, -1, -1, 5, -1 }, "O.....o.....o...O.....o...f.f.f.", 0.7f, 0, 0, 0.25f, 0, 0.35f, 0.7f },
            { "Winter Loch",   { 0.8f, 0.9f, 0.0f, 0.7f, 0.5f, 0.7f, 1.2f, 0.0f, 0.7f }, fiddle, glass, { 4, -1, 6, -1, 7, -1, 6, -1, 5, -1, 7, -1, 8, -1, 7, -1 }, "o...............................", 1.0f, 0, 0, 0, 0, 0.1f, 0.5f },
            { "Great Hall",    { 1.0f, 0.5f, 0.9f, 0.8f, 1.0f, 0.9f, 0.3f, 0.6f, 0.6f }, fiddle, chimes, { 0, 2, 4, 2, 3, 2, 4, 2, 0, 2, 5, 2, 4, 2, 3, 2 }, "O...f.f.o...f...O...f.f.o.f.f.f.", 0, 0, 0, 1.0f, 0, 0.8f, 0.25f },
            { "Storm Ridge",   { 1.1f, 0.9f, 1.2f, 1.2f, 0.3f, 0.5f, 0.3f, 1.2f, 0.9f }, fiddle, bowed, { 0, -1, 0, -1, 2, -1, 0, -1, 3, -1, 2, -1, 0, -1, 2, -1 }, "O..o..O.O..o..o.O..o..O.O.o.O.O.", 0.8f, 0, 0.8f, 0, 1.0f, 1.0f, 0.1f, 1.3f },
            { "Otherworld",    { 0.8f, 1.2f, 0.3f, 1.0f, 0.6f, 0.6f, 1.3f, 0.0f, 0.4f }, flute, glass, { 7, 5, 3, 5, 6, 4, 2, 4, 8, 6, 5, 3, 7, 5, 4, 2 }, "O...............................", 0.7f, 0.3f, 0, 0, 0, 0.3f, 0.55f },
        } };
        return w;
    }

    Soundscapes() : Device (describeDevice())
    {
        juce::StringArray names; for (auto& w : worlds()) names.add (w.name);
        section ("Scene");
        world     = &choice ("world", "World", names, 0);
        range     = &choice ("range", "Range", { "Follows the Keys", "Whole World" }, 0);
        finger    = &choice ("one", "One Key Plays", { "Open Chord", "Minor Chord", "Major Chord", "Only That Note" }, 0);
        pace      = &choice ("pace", "Pace", { "Slow", "Normal", "Fast" }, 1);
        lead      = &choice ("lead", "Melody Played By", { "World's Own", "Whistle", "Low Whistle", "Fiddle", "Flute" }, 0);
        intensity = &knob ("int", "Intensity", 0, 100, 45, Unit::percent);
        motion    = &knob ("mot", "Motion", 0, 100, 50, Unit::percent);
        attack    = &knob ("a", "Swell", 50, 8000, 900, Unit::ms, 1200);
        release   = &knob ("r", "Fade", 200, 12000, 3000, Unit::ms, 3000);
        section ("Layers");
        for (int i = 0; i < numLayers; ++i) level[i] = &knob (kLayerIds[i], kLayerNames[i], 0, 200, 100, Unit::percent);
        section ("Air");
        distance  = &knob ("dist", "Distance", 0, 100, 50, Unit::percent);
        warmth    = &knob ("warm", "Warmth", -12, 12, 0, Unit::dB);
        bright    = &knob ("bright", "Brightness", -12, 12, 0, Unit::dB);
        tune      = &knob ("tune", "Tune", -12, 12, 0, Unit::semitones);
        gain      = &knob ("gain", "Gain", -36, 12, -6, Unit::dB);
        presets = {
            { "First Light", { { "world", 0 }, { "int", 25 }, { "mot", 35 }, { "a", 2200 }, { "r", 4500 }, { "horn", 40 }, { "dist", 65 } } },
            { "Over the Glen", { { "world", 0 }, { "int", 55 }, { "mot", 60 } } },
            { "The Clans Arrive", { { "world", 0 }, { "int", 90 }, { "mot", 70 }, { "horn", 150 }, { "a", 400 }, { "lead", 3 }, { "voc", 130 } } },
            { "Gulls and Grey Water", { { "world", 1 }, { "int", 30 }, { "mot", 40 }, { "nat", 130 }, { "a", 2000 }, { "dist", 60 } } },
            { "Longships", { { "world", 1 }, { "int", 85 }, { "mot", 55 }, { "horn", 180 }, { "lead", 2 }, { "deep", 130 } } },
            { "Harbour Farewell", { { "world", 1 }, { "int", 40 }, { "mot", 60 }, { "lead", 3 }, { "nat", 50 }, { "harp", 140 } } },
            { "Rain on Fern", { { "world", 2 }, { "int", 25 }, { "mot", 50 }, { "nat", 140 }, { "str", 70 } } },
            { "The Green Door", { { "world", 2 }, { "int", 50 }, { "mot", 75 }, { "bell", 140 }, { "dist", 65 } } },
            { "Old Roots", { { "world", 2 }, { "int", 60 }, { "mot", 30 }, { "deep", 170 }, { "harp", 50 }, { "mel", 60 }, { "warm", 3 } } },
            { "Ring of Stones", { { "world", 3 }, { "int", 55 }, { "mot", 45 } } },
            { "Midsummer Rite", { { "world", 3 }, { "int", 85 }, { "mot", 80 }, { "drum", 150 }, { "voc", 140 } } },
            { "Under the Barrow", { { "world", 3 }, { "int", 20 }, { "mot", 15 }, { "deep", 170 }, { "mel", 0 }, { "harp", 0 }, { "bright", -4 }, { "dist", 75 }, { "a", 3000 } } },
            { "Frozen Water", { { "world", 4 }, { "int", 20 }, { "mot", 40 }, { "a", 2500 }, { "r", 6000 }, { "dist", 75 } } },
            { "Northern Lights", { { "world", 4 }, { "int", 60 }, { "mot", 70 }, { "voc", 140 }, { "bell", 130 }, { "bright", 2 } } },
            { "The Long Night", { { "world", 4 }, { "int", 45 }, { "mot", 20 }, { "deep", 160 }, { "nat", 130 }, { "harp", 0 } } },
            { "Fire and Mead", { { "world", 5 }, { "int", 45 }, { "mot", 70 }, { "dist", 30 }, { "a", 500 } } },
            { "Coronation", { { "world", 5 }, { "int", 100 }, { "mot", 50 }, { "horn", 150 }, { "voc", 170 }, { "nat", 30 }, { "dist", 60 } } },
            { "The Last Bard", { { "world", 5 }, { "int", 15 }, { "mot", 55 }, { "harp", 150 }, { "drum", 0 }, { "horn", 0 }, { "dist", 40 } } },
            { "Before the Battle", { { "world", 6 }, { "int", 45 }, { "mot", 40 }, { "drum", 70 }, { "a", 1500 } } },
            { "Shield Wall", { { "world", 6 }, { "int", 100 }, { "mot", 90 }, { "drum", 140 }, { "a", 250 }, { "r", 1500 }, { "dist", 40 } } },
            { "After the Battle", { { "world", 6 }, { "int", 25 }, { "mot", 35 }, { "drum", 0 }, { "horn", 30 }, { "mel", 160 }, { "dist", 70 } } },
            { "Through the Veil", { { "world", 7 }, { "int", 45 }, { "mot", 55 }, { "dist", 75 } } },
            { "Voices Below", { { "world", 7 }, { "int", 60 }, { "mot", 25 }, { "voc", 180 }, { "deep", 150 }, { "harp", 0 }, { "bell", 60 }, { "bright", -3 } } },
            { "Breakdown from Beyond", { { "world", 7 }, { "int", 90 }, { "mot", 60 }, { "drum", 0 }, { "deep", 150 }, { "horn", 200 }, { "one", 1 }, { "pace", 0 }, { "a", 300 } } } };
        startTimer (100);
    }
    ~Soundscapes() override   { stopTimer(); }
    double getTailLengthSeconds() const override   { return 0.003 * release->get() + 11.0; }

    /** For the window: how loud each layer is now, and whether something is still loading. */
    std::array<std::atomic<float>, numLayers> activity {};
    std::atomic<bool> loadingNow { false };

    //== the chord =========================================================
    struct Chord
    {
        int count = 0, root = 0;           // held keys; pitch class of the root
        int lowest = 48;
        int zone = 0;                      // how far below or above the middle it is held: see zoneOf
        float tilt = 0;                    // within the middle: -1 around C3, 1 around C4
        bool in[12] {};                    // pitch classes that belong to it
        int kind = 0;                      // 0 open, 1 minor, 2 major
        bool operator== (const Chord& o) const   { return root == o.root && kind == o.kind && count == o.count && lowest == o.lowest && zone == o.zone && tilt == o.tilt && std::equal (in, in + 12, o.in); }
    };
    /** The middle two octaves (C3 to B4) are 0. Each octave below or above is one
        more, up to 4 down and 3 up: C-1 is -4, C0 -3, C2 -1, C5 1, C7 3. */
    static constexpr int kZones = 3, kLow = 4;
    static int zoneOf (double middle)
    {
        return middle < 48 ? juce::jmax (-kLow, (int) std::floor ((middle - 48) / 12)) : middle >= 72 ? juce::jmin (kZones, 1 + (int) std::floor ((middle - 72) / 12)) : 0;
    }
    /** Finds the root of what is held. `one`: what a single key stands for. */
    static Chord chordOf (const bool (&held)[128], int one)
    {
        Chord c; c.lowest = 128; int sum = 0;
        for (int n = 0; n < 128; ++n) if (held[n]) { ++c.count; sum += n; c.in[n % 12] = true; c.lowest = juce::jmin (c.lowest, n); }
        if (c.count == 0) { c.lowest = 48; return c; }
        c.zone = zoneOf ((double) sum / c.count);
        c.tilt = c.zone == 0 ? juce::jlimit (-1.0f, 1.0f, ((float) sum / (float) c.count - 58.0f) / 6.0f) : 0.0f;
        const int classes = (int) std::count (c.in, c.in + 12, true), bass = c.lowest % 12;
        if (classes == 1)
        {
            c.root = bass;
            if (one != 3) c.in[(bass + 7) % 12] = true;
            if (one == 1) { c.in[(bass + 3) % 12] = true; c.kind = 1; }
            if (one == 2) { c.in[(bass + 4) % 12] = true; c.kind = 2; }
            return c;
        }
        float best = -1;
        for (int r = 0; r < 12; ++r)
        {
            const auto has = [&] (int i) { return c.in[(r + i) % 12]; };
            const float score = (has (0) ? 2.0f : 0) + (has (7) ? 2.0f : 0) + (has (4) || has (3) ? 1.5f : 0) + (r == bass ? 1.2f : 0) + (has (10) || has (11) ? 0.2f : 0) - (has (6) && ! has (7) ? 0.5f : 0);
            if (score > best) { best = score; c.root = r; }
        }
        c.kind = c.in[(c.root + 4) % 12] ? 2 : c.in[(c.root + 3) % 12] ? 1 : 0;
        return c;
    }
    /** The five notes a melody may use over a chord: they fit without knowing the key. */
    static int scaleNote (const Chord& c, int degree)
    {
        static constexpr int kSteps[3][5] = { { 0, 2, 5, 7, 7 }, { 0, 3, 5, 7, 10 }, { 0, 2, 4, 7, 9 } };
        const int octave = degree >= 0 ? degree / 5 : -((4 - degree) / 5);
        return 12 * octave + kSteps[c.kind][degree - 5 * octave];
    }
    /** The chord's notes upwards from `from`. */
    static int rung (const Chord& c, int from, int k)
    {
        for (int n = from; n < 127; ++n) if (c.in[n % 12] && k-- == 0) return n;
        return from;
    }

private:
    /** One sounding recording. */
    struct Tone
    {
        const Recording* sound = nullptr; Recording::Take take;
        int layer = strings, key = -1; juce::uint32 order = 0;
        double position = 0, step = 1;
        float gain = 0, left = 1, right = 1, value = 0, rise = 1, fall = 0; bool letGo = false;
        float drift = 0, driftStep = 0; Svf veil[2]; bool veiled = false;
    };
    struct Singer { float hz = 0, goal = 0, amp = 0, target = 0; std::array<float, 6> phase {}, wander {}; };
    struct Weather { Svf band[2], low[2], hiss[2]; float slow[4] {}, aim[4] {}; int left[4] {}; float swell = 0, crackle[2] {}, drop[2] {}, rumble = 0, rumbleFall = 0; Svf crack[2], drip[2], deep[2]; };

    /** Songs from before Range was there keep the sound they were made with. */
    void loadExtra (const juce::XmlElement& xml) override   { if (! xml.hasAttribute ("p_range")) *range = 1; }

    /** How much of each layer belongs to a zone: the depths are basses, men and drums, the heights violins, voices and bells. */
    static float shareOf (int layer, int zone) noexcept
    {
        // C-1 is the ground itself: one deep note, men in unison, a great bell; no harp, hardly a melody.
        static constexpr float k[numLayers][kLow + 1 + kZones] = {
            { 0.8f, 1.0f, 1.0f, 1.0f, 1, 1.0f, 1.0f, 1.0f },     { 1.5f, 1.1f, 1.1f, 1.0f, 1, 1.0f, 1.1f, 1.2f },     { 0.9f, 1.1f, 1.15f, 1.1f, 1, 0.7f, 0, 0 },
            { 1.6f, 1.6f, 1.45f, 1.2f, 1, 0.55f, 0.2f, 0 },      { 0, 0.6f, 0.75f, 0.9f, 1, 1.0f, 1.0f, 1.0f },       { 0.3f, 0.6f, 0.7f, 0.9f, 1, 1.0f, 1.0f, 0.9f },
            { 0.9f, 0.35f, 0.5f, 0.8f, 1, 1.2f, 1.35f, 1.5f },   { 1.1f, 1.1f, 1.1f, 1.05f, 1, 0.75f, 0.5f, 0.35f }, { 1, 1, 1, 1, 1, 1, 1, 1 } };
        return k[layer][zone + kLow];
    }
    /** The same, sliding between the two middle octaves: nothing comes in or drops out within one progression. */
    float share (int layer) const noexcept
    {
        static constexpr float kLean[numLayers] = { 0, 0, -0.5f, -0.9f, 0.4f, 0.3f, 0.7f, -0.6f, 0 };
        return shareOf (layer, zone) * std::exp2 (kLean[layer] * tilt);
    }

    void prepare() override
    {
        here = RecordingLibrary::installed();
        near_.prepare (rate, 2.6f, 1.0f); far_.prepare (rate, 9.0f, 1.9f);
        if (here) load();
    }
    void clear() override
    {
        for (auto& t : tones) t.sound = nullptr;
        for (auto& h : held) h = false;
        for (auto& p : down) p = false;
        for (auto& s : singers) s = {};
        for (auto& f : formant) f.reset(); for (auto& f : tone) f.reset(); for (auto& f : droneTone) f.reset();
        near_.clear(); far_.clear(); weather = {}; source = {}; chord = {}; zone = 0; tilt = 0; nextChord(); settle = -1; presence = 0; pedal = false; wheel = 0; bend = 0;
        lastStep = -1; freeBeat = 0; for (auto& p : dronePhase) p = 0;
        output = dbToGain (gain->get()); afar = distance->get() * 0.01f; force = intensity->get() * 0.01f; for (auto& a : meter) a = 0;
    }
    void timerCallback() override   { if (here) load(); }

    void load()
    {
        static const char* const kNames[numSounds] = { "land-violins", "land-violas", "land-cellos", "land-basses", "land-men", "land-horns", "land-chimes", "land-bowed", "land-glass", "land-drum", "celtic-harp", "celtic-fiddle", "celtic-whistle", "celtic-low-whistle", "celtic-flute", "celtic-drum" };
        const auto& w = worlds()[(size_t) world->getIndex()];
        const juce::ScopedLock sl (loading);
        bool waiting = false;
        for (int s = 0; s < numSounds; ++s)
        {
            // The leads and bells only when a world asks for them.
            if ((s == chimes || s == bowed || s == glass) && s != w.bell) continue;
            if ((s == fiddle || s == whistle || s == lowWhistle || s == flute) && s != leadFor (w, 0) && s != leadFor (w, -kZones) && s != leadFor (w, kZones)) continue;
            if (sounds[(size_t) s].load() == nullptr) { kept.add (library->get (kNames[s]).get()); sounds[(size_t) s].store (kept.getLast().get(), std::memory_order_release); }
            waiting = waiting || ! sounds[(size_t) s].load()->ready.load();
        }
        loadingNow = waiting;
    }
    bool follows() const   { return range->getIndex() == 0; }
    /** The world's own melody changes hands far down and far up, if Range follows the keys. */
    int leadFor (const World& w, int z) const
    {
        static constexpr int k[] = { 0, whistle, lowWhistle, fiddle, flute };
        const int i = lead->getIndex();
        if (i != 0) return k[i];
        return ! follows() ? w.lead : z <= -2 ? (int) fiddle : z >= 2 ? (int) whistle : w.lead;
    }
    void nextChord()   { heldRange = range->getIndex(); }
    const Recording* ready (int s)
    {
        if (! here) return nullptr;
        const auto* r = sounds[(size_t) s].load (std::memory_order_acquire);
        if (r == nullptr && isNonRealtime()) { load(); r = sounds[(size_t) s].load(); }
        if (r != nullptr && isNonRealtime()) RecordingLibrary::wait (*r);
        return r != nullptr && r->ready.load (std::memory_order_acquire) && r->found ? r : nullptr;
    }

    /** The same number for the same place in the song. */
    static float chance (juce::int64 step, int what) noexcept
    {
        auto x = (juce::uint32) (step * 2654435761LL) ^ ((juce::uint32) what * 0x9E3779B9u);
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
        return (float) (x >> 8) / 16777216.0f;
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        if (m.isNoteOn())                 { down[m.getNoteNumber()] = held[m.getNoteNumber()] = true; settle = (int) (0.045 * rate); }
        else if (m.isNoteOff())           { down[m.getNoteNumber()] = false; if (! pedal) { held[m.getNoteNumber()] = false; settle = (int) (pause() * rate); } }
        else if (m.isSustainPedalOn())    pedal = true;
        else if (m.isSustainPedalOff())   { pedal = false; for (int i = 0; i < 128; ++i) held[i] = down[i]; settle = (int) (pause() * rate); }
        else if (m.isPitchWheel())        bend = 2.0f * (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isController() && m.getControllerNumber() == 1) wheel = (float) m.getControllerValue() / 127.0f;
        else if (m.isAllNotesOff())       { pedal = false; for (int i = 0; i < 128; ++i) held[i] = down[i] = false; settle = 0; }
        else if (m.isAllSoundOff())       { for (int i = 0; i < 128; ++i) held[i] = down[i] = false; pedal = false; settle = 0; for (auto& t : tones) t.sound = nullptr; for (auto& s : singers) s.amp = s.target = 0; }
    }

    /** A short gap between two chords is not an end. */
    double pause() const   { return std::find (std::begin (held), std::end (held), true) != std::end (held) ? 0.045 : 0.22; }

    //== starting sounds ===================================================
    Tone* play (int soundId, int layer, float note, float velocity, float pan, float riseMs, float fallMs, bool veiled = false, int key = -1, int other = 0)
    {   // other: the recording of a neighbouring note, so that one singer sounds like several
        const auto* s = ready (soundId);
        if (s == nullptr || velocity <= 0) return nullptr;
        const Recording::Layer* pick = nullptr; const bool drum = soundId == bigDrum || soundId == frameDrum;
        const int wanted = drum ? (soundId == frameDrum ? 2 : 0) : juce::roundToInt (note) + other;
        int nearest = 1000, strengths = 0;
        for (auto& l : s->layers) if (std::abs (l.note - wanted) < std::abs (nearest - wanted)) nearest = l.note;
        for (auto& l : s->layers) if (l.note == nearest) ++strengths;
        int want = juce::jlimit (0, strengths - 1, (int) (velocity * (float) strengths));
        for (auto& l : s->layers) if (l.note == nearest && want-- == 0) pick = &l;
        Tone* t = nullptr;
        for (auto& x : tones) if (x.sound == nullptr) { t = &x; break; }
        if (t == nullptr) for (auto& x : tones) if (t == nullptr || (x.letGo && ! t->letGo) || (x.letGo == t->letGo && x.order < t->order)) t = &x;
        *t = {};
        t->sound = s; t->take = pick->takes[(size_t) (++turn % (int) pick->takes.size())]; t->layer = layer; t->key = key; t->order = ++count;
        t->step = s->rate / rate * std::pow (2.0, drum ? (double) note / 12.0 : ((double) note - nearest - t->take.cents * 0.01) / 12.0);
        const bool sung = t->take.loopEnd > 0;
        t->gain = velocity * (sung ? 1.0f : dbToGain (juce::jmin (18.0f, -pick->level)));
        t->left = std::sqrt (0.5f * (1 - pan)) * 1.414f; t->right = std::sqrt (0.5f * (1 + pan)) * 1.414f;
        t->rise = 1000.0f / (juce::jmax (1.0f, riseMs) * (float) rate); t->fall = onePole (juce::jmax (5.0f, fallMs) * 0.25f, rate);
        t->veiled = veiled; t->drift = chance (count, 3); t->driftStep = (0.07f + 0.09f * chance (count, 4)) / (float) rate;
        return t;
    }

    /** The held part of the picture: what stays is left alone, what is new swells in. */
    void setChord()
    {
        const auto before = chord;
        chord = chordOf (held, finger->getIndex());
        nextChord();
        if (chord.count > 0) { zone = follows() ? chord.zone : 0; tilt = follows() ? chord.tilt : 0.0f; }
        const int z = zone;
        if (chord.count == 0)
        {
            for (auto& t : tones) if (t.sound != nullptr && t.take.loopEnd > 0) t.letGo = true;
            for (auto& s : singers) s.target = 0;
            return;
        }
        if (before.count == 0 && ! songPlaying) { freeBeat = 0; lastStep = -1; }

        const float rise = attack->get(), fall = juce::jmin (release->get(), 0.6f * attack->get() + 500.0f);
        std::array<int, 14> wanted {}; int n = 0;
        auto add = [&] (int note) { for (int i = 0; i < n; ++i) if (wanted[(size_t) i] == note) return; if (n < (int) wanted.size() && note >= 28 && note <= 100) wanted[(size_t) n++] = note; };
        // The keys as played, what a single key stands for, the root below and the fifth and octave above.
        // Keys beyond the strings sound in the nearest octave they have.
        for (int i = 0; i < 128; ++i) if (held[i] && n < 7) { int note = i; if (follows()) { while (note < 28) note += 12; while (note > 100) note -= 12; } add (note); }
        const int base = 36 + (chord.root + 0) % 12, low = 28 + (chord.root + 8) % 12;
        if (z == 0)
        {
            add (base); add (base + 12);
            if (std::count (std::begin (held), std::end (held), true) < 3) { const int from = juce::jlimit (52, 64, chord.lowest); for (int k = 0; k < 3; ++k) add (rung (chord, from, k)); }
            add (rung (chord, 72, 0)); add (rung (chord, 72, 1));
        }
        else if (z < 0)   // cellos and basses, wide apart: close chords growl down here
        {
            add (low); if (z > -kLow) add (low + 12);
            if (z >= -2) add (rung (chord, low + 14, 0));
            if (z == -1) { add (rung (chord, 52, 0)); add (rung (chord, 52, 1)); }
        }
        else              // violins and violas, higher and higher, and nothing below
        {
            static constexpr int kFrom[kZones] = { 60, 67, 76 };
            for (int k = 0; k < 4; ++k) add (rung (chord, kFrom[z - 1], k));
            add (rung (chord, z == 1 ? 79 : z == 2 ? 84 : 91, 0));
        }
        for (auto& t : tones)
            if (t.sound != nullptr && t.layer == strings && ! t.letGo && std::find (wanted.begin(), wanted.begin() + n, t.key) == wanted.begin() + n) { t.letGo = true; t.fall = onePole (fall * 0.25f, rate); }
        for (int i = 0; i < n; ++i)
        {
            const int note = wanted[(size_t) i];
            bool there = false; for (auto& t : tones) there = there || (t.sound != nullptr && t.layer == strings && ! t.letGo && t.key == note);
            if (there) continue;
            const int s = note < 36 ? basses : note < 53 ? cellos : note < 65 ? violas : violins;
            // As an orchestra sits: violins on the left, cellos on the right.
            play (s, strings, (float) note, note >= 72 ? 0.55f : 0.8f, s == violins ? -0.45f : s == violas ? 0.1f : 0.4f, rise * (0.8f + 0.5f * chance (count, 5)), release->get(), true, note);
        }
        // A melody note that does not fit the new chord makes way.
        for (auto& t : tones)
            if (t.sound != nullptr && t.layer == melody && ! t.letGo)
            {
                bool fits = false; for (int k = 0; k < 5; ++k) fits = fits || (chord.root + scaleNote (chord, k)) % 12 == t.key % 12;
                if (! fits) t.letGo = true;
            }
        // Horns: root, fifth and octave. None far up.
        const int fifth = chord.in[(chord.root + 7) % 12] ? 7 : 12, horn = z < 0 ? base : base + 12;
        const int blow[2] = { horn, z > 0 ? horn + fifth - 12 : horn + fifth };
        for (auto& t : tones) if (t.sound != nullptr && t.layer == horns && ! t.letGo && (z >= 2 || ! chord.in[((t.key % 12) + 12) % 12] || (follows() && t.key != blow[0] && t.key != blow[1]))) { t.letGo = true; t.fall = onePole (fall * 0.25f, rate); }
        if (z < 2) for (int note : blow)
        {
            bool there = false; for (auto& t : tones) there = there || (t.sound != nullptr && t.layer == horns && ! t.letGo && t.key == note);
            if (! there) play (hornSound, horns, (float) note, 0.8f, 0.25f, rise * 1.3f, release->get(), true, note);
        }
        // The ground: the basses on the root.
        const int ground = 28 + (chord.root + 8) % 12;
        for (auto& t : tones) if (t.sound != nullptr && t.layer == depths && ! t.letGo && t.key != ground) { t.letGo = true; t.fall = onePole (fall * 0.25f, rate); }
        {
            bool there = false; for (auto& t : tones) there = there || (t.sound != nullptr && t.layer == depths && ! t.letGo);
            if (! there) { play (basses, depths, (float) ground, 0.52f, -0.2f, rise, release->get(), false, ground); play (basses, depths, (float) ground + 12, 0.32f, -0.1f, rise * 1.2f, release->get(), false, ground); }
        }
        singMen (rise, fall);
        // Voices: four parts close to where they were. Far down the men sing alone, far up the high voices do.
        const int lift = z == -1 ? -7 : z == 1 ? 5 : z >= 2 ? 12 + 5 * (z - 2) : juce::roundToInt (3 * tilt);
        for (int i = 0; i < kSingers; ++i)
        {
            const int from = 50 + 6 * i + lift;
            const auto note = (float) rung (chord, from, 0);
            auto& s = singers[(size_t) i];
            s.goal = note; if (s.amp < 0.01f) { s.hz = note; for (size_t k = 0; k < 6; ++k) s.phase[k] = chance (i, (int) k + 20); }
            s.target = z <= -2 && here ? 0.0f : 1.0f;
        }
    }

    /** Recorded men: three to a part, each from another recording and a hair off. */
    void singMen (float rise, float fall)
    {
        // Lower and closer together below, up to where men can sing above; none far up.
        static constexpr int kFrom[kLow + 1 + kZones][3] = { { 36, 36, 36 }, { 36, 36, 43 }, { 36, 40, 43 }, { 36, 41, 47 }, { 41, 47, 53 }, { 46, 50, 55 }, {}, {} };
        int parts[3]; for (int i = 0; i < 3; ++i) parts[i] = zone >= 2 ? -1 : rung (chord, kFrom[zone + kLow][i], 0);
        for (auto& t : tones) if (t.sound != nullptr && t.layer == voices && ! t.letGo && std::find (parts, parts + 3, t.key) == parts + 3) { t.letGo = true; t.fall = onePole (fall * 0.25f, rate); }
        for (int i = 0; i < 3; ++i)
        {
            bool there = i > 0 && parts[i] == parts[i - 1]; for (auto& t : tones) there = there || (t.sound != nullptr && t.layer == voices && ! t.letGo && t.key == parts[i]);
            if (there || parts[i] < 0) continue;
            static constexpr int kOther[3] = { 0, 2, -2 }; static constexpr float kOff[3] = { 0.0f, 0.07f, -0.08f }, kPan[3] = { 0.0f, 0.6f, -0.6f };
            for (int k = 0; k < 3; ++k)
                play (men, voices, (float) parts[i] + kOff[k], 0.20f - 0.02f * (float) i, kPan[k] + 0.15f * (float) (i - 1), rise * (1.0f + 0.35f * (float) k), release->get(), true, parts[i], kOther[k]);
        }
    }

    //== what moves ========================================================
    void onStep (juce::int64 step, const World& w, double beatsPerSecond)
    {
        if (chord.count == 0) return;
        const float busy = motion->get() * 0.01f;
        const int in32 = (int) (((step % 32) + 32) % 32);
        const auto amount = [&] (Layer l) { return w.level[l] * level[l]->get() * 0.01f * share (l); };
        const int z = zone;

        if (amount (harp) > 0 && in32 % 2 == 0)
            if (const int k = w.harpSteps[(size_t) ((in32 / 2 + 6 * (z + kZones + 1) + 8) % 16)]; k >= 0 && busy > 0 && (in32 % 8 == 0 || chance (step, 1) < 0.25f + 1.1f * busy))
                play (harpSound, harp, (float) rung (chord, z == 0 ? 50 + juce::roundToInt (6 * tilt) : z < 0 ? juce::jmax (36, 50 + 7 * z) : 50 + 12 * juce::jmin (2, z), k + (chance (step / 32, 2) > 0.7f ? 1 : 0)), (in32 % 8 == 0 ? 0.62f : 0.45f) + 0.2f * chance (step, 6) + 0.15f * force, 0.5f * (chance (step, 7) - 0.5f) - 0.25f, 2, 1400);

        if (amount (bells) > 0 && z == -kLow && in32 == 2 && busy > 0)   // a great bell, once every two bars
            play (w.bell, bells, (float) rung (chord, w.bell == chimes ? 55 : 48, 0), 0.8f, 0.1f, w.bell == chimes ? 2.0f : 500.0f, 5000);
        else if (amount (bells) > 0 && z > -kLow && in32 % 4 == 2 && chance (step, 8) < 0.10f + 0.35f * busy)
            play (w.bell, bells, (float) rung (chord, (w.bell == chimes ? 79 : 72) + (z < 0 ? juce::jmax (-14, 7 * z) : 4 * z) + juce::roundToInt (3 * tilt), (int) (4 * chance (step, 9))), 0.35f + 0.3f * chance (step, 10), 1.5f * (chance (step, 11) - 0.5f), w.bell == chimes ? 2.0f : 500.0f, 3000);

        if (amount (drums) > 0)
        {
            const char c = w.drums[in32];
            // A drum with nothing to say in its world still marks the bars when it is turned up.
            const float hard = 0.45f + 0.55f * force;
            const float pitch = z < 0 ? 1.5f * (float) z : 3.0f * (float) z;
            if (c == 'O') play (bigDrum, drums, -2.0f + pitch, hard, 0, 1, 2000);
            if (c == 'o' && busy > 0.2f) play (bigDrum, drums, pitch, 0.55f * hard, 0.15f, 1, 2000);
            // Down there more than one drummer stands ready.
            if (z < 0 && c == 'O') { play (bigDrum, drums, -5.0f + pitch, 0.75f * hard, -0.5f, 9, 2000); play (frameDrum, drums, -7.0f, 0.7f * hard, 0.5f, 5, 1500); }
            if (c == 'f' && busy > 0.35f) play (frameDrum, drums, -3.0f, 0.6f * hard, chance (step, 12) - 0.5f, 1, 1500);
        }

        // A melody: two bars of song, then room to breathe.
        if (amount (melody) > 0)
        {
            struct Beat { signed char degree, sixteenths; };
            static constexpr Beat kPhrases[10][7] = {
                { { 7, 8 }, { 6, 4 }, { 5, 4 }, { 7, 16 } },                       { { 5, 4 }, { 6, 4 }, { 7, 8 }, { 9, 12 }, { 7, 4 } },
                { { 9, 12 }, { 8, 4 }, { 7, 8 }, { 5, 8 } },                       { { 5, 12 }, { 7, 4 }, { 6, 4 }, { 5, 12 } },
                { { 10, 8 }, { 9, 4 }, { 7, 4 }, { 8, 4 }, { 7, 12 } },            { { 3, 4 }, { 5, 4 }, { 6, 2 }, { 7, 2 }, { 9, 20 } },
                { { 7, 6 }, { 8, 2 }, { 9, 8 }, { 7, 4 }, { 6, 4 }, { 5, 8 } },    { { 5, 16 }, { 8, 8 }, { 7, 8 } },
                { { 9, 4 }, { 10, 4 }, { 9, 4 }, { 7, 4 }, { 5, 16 } },            { { 6, 8 }, { 5, 8 }, { 3, 4 }, { 5, 12 } } };
            const auto bar2 = step >= 0 ? step / 32 : (step - 31) / 32;
            const bool sings = busy > 0.02f && (bar2 % 2 != 0 ? busy > 0.25f || chance (bar2, 13 + 40 * z) < 0.5f : chance (bar2, 13 + 40 * z) < 0.8f * (busy - 0.3f));
            if (sings)
            {
                const auto& phrase = kPhrases[juce::jmin (9, (int) (10 * chance (bar2, 14 + 40 * z)))];   // each range has tunes of its own
                int at = 0;
                for (auto& b : phrase)
                {
                    if (b.sixteenths == 0) break;
                    if (at == in32)
                    {
                        const int who = leadFor (w, z), low = (who == whistle ? 72 : who == lowWhistle || who == flute ? 62 : 57) + (z >= 1 && who != whistle ? 12 : z == -1 && who == whistle ? -5 : 0);
                        int root = chord.root; while (root < low - 5) root += 12;
                        const double seconds = b.sixteenths / (4.0 * juce::jmax (0.2, beatsPerSecond));
                        for (auto& t : tones) if (t.sound != nullptr && t.layer == melody) t.letGo = true;
                        const int note = root + scaleNote (chord, b.degree - 3);
                        if (auto* t = play (who, melody, (float) note, 0.62f + 0.2f * chance (step, 15), who == fiddle ? -0.3f : 0.2f, who == fiddle ? 120.0f : 60.0f, 500, false, note))
                            { melodyLeft = (int) (seconds * 0.96 * rate); t->driftStep *= 0.0f; }
                        break;
                    }
                    at += b.sixteenths;
                }
            }
        }
    }

    static float saw (float phase, float step) noexcept
    {
        float x = 2 * phase - 1;
        if (phase < step)          { const float t = phase / step; x -= t + t - t * t - 1; }
        else if (phase > 1 - step) { const float t = (phase - 1) / step; x -= t * t + t + t + 1; }
        return x;
    }
    static float advance (float& phase, float step) noexcept   { phase += step; if (phase >= 1) phase -= 1; return phase; }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        using T = Svf::Type;
        const auto& w = worlds()[(size_t) world->getIndex()];
        glide (output, dbToGain (gain->get()), n);
        glide (afar, distance->get() * 0.01f, n);
        glide (force, juce::jmin (1.0f, intensity->get() * 0.01f + 0.6f * wheel), n);
        if (heldRange != range->getIndex() && settle < 0) { settle = -1; setChord(); }   // Range was turned while a chord is held
        if (settle >= 0 && (settle -= n) < 0) { settle = -1; if (const auto next = chordOf (held, finger->getIndex()); ! (next == chord)) setChord(); }
        presence += (1.0f - std::exp (-(float) n / ((chord.count > 0 ? 0.25f : 0.35f) * 0.001f * (chord.count > 0 ? attack->get() + 800.0f : release->get() + 1500.0f) * (float) rate))) * ((chord.count > 0 ? 1.0f : 0.0f) - presence);

        // The beat: the song's while it plays, our own while it does not.
        static constexpr double kPace[] = { 0.5, 1.0, 2.0 };
        const double speed = songBpm / 60.0 * kPace[pace->getIndex()];
        const double beat = songPlaying ? songPpq * kPace[pace->getIndex()] : freeBeat;
        freeBeat += (double) n / rate * speed;
        if (const auto step = (juce::int64) std::floor (beat * 4 + 1.0e-6); step != lastStep) { lastStep = step; onStep (step, w, speed); }
        if (melodyLeft > 0 && (melodyLeft -= n) <= 0) for (auto& t : tones) if (t.sound != nullptr && t.layer == melody) t.letGo = true;

        float dryL[kRun] {}, dryR[kRun] {}, close[kRun] {}, far[kRun] {};
        // Dry, near room and far hall for each layer.
        static constexpr float kSend[numLayers][3] = { { 0.8f, 0.25f, 0.45f }, { 0.55f, 0.2f, 0.75f }, { 0.55f, 0.3f, 0.6f }, { 0.9f, 0.1f, 0.15f }, { 0.75f, 0.35f, 0.4f }, { 0.5f, 0.3f, 0.75f }, { 0.4f, 0.2f, 0.9f }, { 0.8f, 0.5f, 0.45f }, { 0.9f, 0.05f, 0.10f } };
        static constexpr float kMix[numLayers] = { 0.62f, 1, 0.75f, 1, 0.72f, 0.95f, 1, 0.85f, 5 };
        float amount[numLayers], peak[numLayers] {};
        for (int i = 0; i < numLayers; ++i)
        {
            const float world_ = i == drums ? juce::jmax (0.45f * (level[i]->get() > 100.5f ? 1.0f : 0.0f), w.level[(size_t) i]) : w.level[(size_t) i];
            const float bell = i != bells ? 1.0f : w.bell == chimes ? 1.3f : w.bell == bowed ? 0.36f : 0.2f;
            amount[i] = bell * kMix[i] * world_ * level[i]->get() * 0.01f * share (i) * (zone < 0 ? juce::Decibels::decibelsToGain (w.calm * (float) zone) : 1.0f);
        }
        amount[strings] *= 0.55f + 0.6f * force; amount[voices] *= 0.4f + 0.8f * force; amount[horns] *= juce::jmax (0.0f, 1.5f * force - 0.15f);
        for (int i = 0; i < numLayers; ++i) glide (now[i], amount[i], n);
        const float keepDry = 1.0f - 0.55f * afar, send = 0.25f + 1.5f * afar;

        auto place = [&] (int layer, int i, float x, float y)
        {
            dryL[i] += keepDry * kSend[layer][0] * x; dryR[i] += keepDry * kSend[layer][0] * y;
            const float m = 0.5f * send * (x + y); close[i] += kSend[layer][1] * m; far[i] += kSend[layer][2] * m;
            peak[layer] = juce::jmax (peak[layer], std::abs (x) + std::abs (y));
        };

        // Strings and horns open up as the intensity grows.
        const double open = 500.0 * std::pow (2.0, 4.6 * (0.25 + 0.75 * force) * (1.0 - 0.55 * w.dark) + 0.8);
        const auto veil = Svf::Coefficients::make (T::lowPass, rate, juce::jlimit (300.0, rate * 0.4, open), 0.6);
        const double shift = std::pow (2.0, (tune->get() + bend) / 12.0);
        const float breathe = 0.18f + 0.35f * motion->get() * 0.01f;
        for (auto& t : tones)
        {
            if (t.sound == nullptr) continue;
            const int end = t.take.loopEnd > 0 ? t.take.loopEnd : t.take.length - 1;
            const bool wide = t.sound->channels > 1;
            t.drift += t.driftStep * (float) n; if (t.drift > 1) t.drift -= 1;
            const bool pad = t.layer == strings || t.layer == horns || t.layer == voices || t.layer == depths;
            const float g = now[t.layer] * t.gain * (pad ? 1.0f - breathe * (0.5f + 0.5f * std::sin (t.drift * juce::MathConstants<float>::twoPi)) : 1.0f);
            for (int i = 0; i < n; ++i)
            {
                if (t.position >= end) { if (t.take.loopEnd == 0) { t.sound = nullptr; break; } t.position -= t.take.loopEnd - t.take.loopStart; }
                if (t.letGo) t.value -= t.fall * t.value; else if (t.value < 1) t.value = juce::jmin (1.0f, t.value + t.rise);
                const int at = (int) t.position; const float f = (float) (t.position - at);
                const float e = g * (pad ? t.value * t.value * (3 - 2 * t.value) : t.value);
                float x = t.sound->at (t.take, 0, at, f), y = wide ? t.sound->at (t.take, 1, at, f) : x;
                if (t.veiled) { x = t.veil[0].process (x, veil); y = t.veil[1].process (y, veil); }
                place (t.layer, i, e * t.left * x, e * t.right * y);
                t.position += t.step * shift;
                if (t.letGo && t.value < 1.0e-4f) { t.sound = nullptr; break; }
            }
        }

        if (! here) playPlainStrings (n, place);
        sing (w, n, (float) shift, place);
        playDepths (n, (float) shift, place);
        playWeather (w, n, place);

        const auto c1 = Svf::Coefficients::make (T::lowShelf, rate, 200, 0.7, warmth->get()), c2 = Svf::Coefficients::make (T::highShelf, rate, 3500, 0.7, bright->get());
        for (int i = 0; i < n; ++i)
        {
            float x = dryL[i], y = dryR[i];
            near_.process (close[i], x, y); far_.process (far[i], x, y);
            x = tone[2].process (tone[0].process (x, c1), c2) * output; y = tone[3].process (tone[1].process (y, c1), c2) * output;
            l[i] += limit (x); r[i] += limit (y);
        }
        for (int i = 0; i < numLayers; ++i)
        {
            meter[i] = juce::jmax (peak[i], meter[i] * std::exp (-(float) n / (0.35f * (float) rate)));
            activity[(size_t) i].store (meter[i], std::memory_order_relaxed);
        }
    }
    static float limit (float x) noexcept   { const float s = std::abs (x); return s < 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((s - 0.7f) / 0.3f), x); }

    /** Without the recordings: soft calculated strings on the chord. */
    template <typename Place> void playPlainStrings (int n, Place& place)
    {
        const auto veil = Svf::Coefficients::make (Svf::Type::lowPass, rate, 900 + 2200 * force, 0.6);
        for (int k = 0; k < 5; ++k)
        {
            if (chord.count > 0) plainNote[k] = (float) rung (chord, 48, k);
            const float step = noteHz (plainNote[k] + tune->get() + bend) / (float) rate;
            for (int i = 0; i < n; ++i) { const float x = 0.10f * now[strings] * presence * plain[k].process (saw (advance (plainPhase[k], step), step), veil), side = 0.25f * (float) (k - 2); place (strings, i, x * (1 - side), x * (1 + side)); }
        }
    }

    /** The high voices, calculated: six singers to a part, each a little off, through
        one mouth. With the recorded men below them they are only a veil on top. */
    template <typename Place> void sing (const World& w, int n, float shift, Place& place)
    {
        bool any = false; for (auto& s : singers) any = any || s.target > 0 || s.amp > 1.0e-4f;
        if (! any || now[voices] <= 0) return;
        const float up = 1000.0f / ((attack->get() * 1.2f + 60.0f) * (float) rate), away = onePole (release->get() * 0.3f, rate), slide = 1.0f - std::pow (1.0f - onePole (90, rate), (float) n);
        float a[kRun] {}, b[kRun] {};
        const bool real = here && sounds[men].load (std::memory_order_acquire) != nullptr, alone = zone >= 2;
        for (int p = real && ! alone && singers[0].amp < 1.0e-4f ? 2 : 0; p < kSingers; ++p)
        {
            auto& s = singers[(size_t) p];
            if (s.target <= 0 && s.amp < 1.0e-4f) continue;
            s.hz += slide * (s.goal - s.hz);
            float steps[6];
            for (size_t k = 0; k < 6; ++k)
            {
                s.wander[k] += (float) n / (float) rate * (4.6f + 0.33f * (float) k); if (s.wander[k] > 1) s.wander[k] -= 1;
                static constexpr float kOff[6] = { -0.13f, 0.09f, -0.05f, 0.14f, 0.03f, -0.09f };
                steps[k] = juce::jmin (0.4f, noteHz (s.hz + kOff[k] + 0.13f * std::sin (s.wander[k] * juce::MathConstants<float>::twoPi)) * shift / (float) rate);
            }
            if (real && ! alone && p < 2) s.target = 0;   // they make way for the men again
            const float part = real ? (alone ? 0.55f : 0.40f) : p == 0 ? 0.9f : p == 3 ? 0.65f : 0.8f;
            for (int i = 0; i < n; ++i)
            {
                if (s.target > 0) s.amp = juce::jmin (1.0f, s.amp + up); else s.amp -= away * s.amp;
                const float e = part * s.amp * s.amp;
                a[i] += e * (saw (advance (s.phase[0], steps[0]), steps[0]) + saw (advance (s.phase[1], steps[1]), steps[1]) + 0.6f * saw (advance (s.phase[2], steps[2]), steps[2]));
                b[i] += e * (saw (advance (s.phase[3], steps[3]), steps[3]) + saw (advance (s.phase[4], steps[4]), steps[4]) + 0.6f * saw (advance (s.phase[5], steps[5]), steps[5]));
            }
        }
        const float mouth = juce::jlimit (0.0f, 1.0f, w.vowel + 0.35f * (force - 0.4f));
        static constexpr float kOo[4] = { 330, 780, 2350, 3200 }, kAh[4] = { 720, 1150, 2650, 3400 }, kLoudOo[4] = { 1, 0.35f, 0.05f, 0.03f }, kLoudAh[4] = { 1, 0.65f, 0.28f, 0.18f };
        Svf::Coefficients c[4]; float g[4];
        for (int k = 0; k < 4; ++k) { c[k] = Svf::Coefficients::make (Svf::Type::bandPass, rate, juce::jmin (rate * 0.4, (double) (kOo[k] + mouth * (kAh[k] - kOo[k]))), k == 0 ? 2.2 : 5.0); g[k] = kLoudOo[k] + mouth * (kLoudAh[k] - kLoudOo[k]); }
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0;
            const float air = 0.10f * source.next();
            for (int k = 0; k < 4; ++k) { x += g[k] * formant[k].process (a[i] * (1 + air), c[k]); y += g[k] * formant[4 + k].process (b[i] * (1 + air), c[k]); }
            place (voices, i, 0.10f * now[voices] * x, 0.10f * now[voices] * y);
        }
    }

    /** The ground: a deep tone an octave below, and an open drone above it. */
    template <typename Place> void playDepths (int n, float shift, Place& place)
    {
        if (chord.count > 0) droneRoot = (float) (28 + (chord.root + 8) % 12);
        if (presence < 1.0e-4f || now[depths] <= 0) return;
        droneNote += (1.0f - std::pow (1.0f - onePole (60, rate), (float) n)) * (droneRoot - droneNote);
        const float base = noteHz (droneNote) * shift / (float) rate, steps[4] = { base, base * 2.004f, base * 2.997f, base * 1.996f };
        droneSway += (float) n / (float) rate * 0.07f; if (droneSway > 1) droneSway -= 1;
        const auto body = Svf::Coefficients::make (Svf::Type::lowPass, rate, (180 + 900 * force) * (1.0 + 0.4 * std::sin (droneSway * juce::MathConstants<double>::twoPi)), 0.9);
        for (int i = 0; i < n; ++i)
        {
            float x[4]; for (int k = 0; k < 4; ++k) x[k] = saw (advance (dronePhase[k], steps[k]), steps[k]);
            const float deep = std::sin (dronePhase[0] * juce::MathConstants<float>::twoPi);
            const float g = now[depths] * presence * (here ? 0.45f : 1.0f);   // under the recorded basses: the lowest octave and a little air
            place (depths, i, g * (0.16f * deep + 0.15f * droneTone[0].process (x[0] + 0.5f * x[1] + 0.25f * x[2], body)), g * (0.16f * deep + 0.15f * droneTone[1].process (x[0] + 0.5f * x[3] + 0.25f * x[2], body)));
        }
    }

    /** Wind, waves, rain, a fire and far thunder, all calculated. */
    template <typename Place> void playWeather (const World& w, int n, Place& place)
    {
        auto& s = weather;
        if (presence < 1.0e-4f || now[nature] <= 0) return;
        const float dt = (float) n / (float) rate;
        for (int k = 0; k < 4; ++k)   // slow wandering between -1 and 1
        {
            if ((s.left[k] -= n) <= 0) { s.left[k] = (int) ((1.2f + 2.6f * std::abs (source.next())) * (float) rate); s.aim[k] = source.next(); }
            s.slow[k] += dt * 0.9f * (s.aim[k] - s.slow[k]);
        }
        s.swell += dt / 8.5f; if (s.swell > 1) s.swell -= 1;
        const float wave = std::pow (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * std::pow (s.swell, 0.7f)), 2.2f);
        Svf::Coefficients gust[2], roll = Svf::Coefficients::make (Svf::Type::lowPass, rate, 350 + 1900 * wave, 0.6), sky = Svf::Coefficients::make (Svf::Type::highPass, rate, 3800, 0.7), spark = Svf::Coefficients::make (Svf::Type::bandPass, rate, 2600, 1.4), drip = Svf::Coefficients::make (Svf::Type::bandPass, rate, 4200, 5), deep = Svf::Coefficients::make (Svf::Type::lowPass, rate, 95, 0.8), ember = Svf::Coefficients::make (Svf::Type::lowPass, rate, 260, 0.7);
        float blow[2];
        for (int k = 0; k < 2; ++k) { const float t = s.slow[k]; gust[k] = Svf::Coefficients::make (Svf::Type::bandPass, rate, 420 * std::pow (2.0, 1.3 * t), 2.4); blow[k] = 0.35f + 0.65f * juce::jlimit (0.0f, 1.0f, 0.5f + 0.8f * t); }
        if (w.thunder > 0 && s.rumble < 0.02f && 0.5f + 0.5f * source.next() < dt / 9.0f) { s.rumble = 1.0f; }
        const float g = presence * now[nature];
        for (int i = 0; i < n; ++i)
        {
            float out[2];
            s.rumble *= 1.0f - 0.55f / (float) rate;
            for (int k = 0; k < 2; ++k)
            {
                const float x = source.next();
                float y = w.wind * 0.55f * blow[k] * s.band[k].process (x, gust[k]) + w.sea * 0.26f * (0.12f + 0.88f * wave) * s.low[k].process (x, roll);
                if (w.rain > 0)
                {
                    if (0.5f + 0.5f * source.next() < 38.0f / (float) rate) s.drop[k] = 0.5f + 0.5f * std::abs (source.next());
                    y += 2.2f * w.rain * (0.045f * s.hiss[k].process (x, sky) + 0.30f * s.drip[k].process (s.drop[k] * x, drip)); s.drop[k] *= 1.0f - 420.0f / (float) rate;
                }
                if (w.fire > 0)
                {
                    if (0.5f + 0.5f * source.next() < 9.0f / (float) rate) { const float c = std::abs (source.next()); s.crackle[k] = c * c * c; }
                    y += 2.2f * w.fire * (0.9f * s.crack[k].process (s.crackle[k] * x, spark) + 0.16f * (0.7f + 0.3f * s.slow[2]) * s.low[k].process (x, ember)); s.crackle[k] *= 1.0f - 900.0f / (float) rate;
                }
                if (w.thunder > 0) y += w.thunder * 2.6f * s.rumble * (0.6f + 0.4f * s.slow[3]) * s.deep[k].process (x, deep);
                out[k] = 0.42f * g * y;
            }
            place (nature, i, out[0], out[1]);
        }
    }

    static constexpr int kSingers = 4;
    juce::AudioParameterChoice *world, *range, *finger, *pace, *lead;
    juce::AudioParameterFloat *intensity, *motion, *attack, *release, *level[numLayers], *distance, *warmth, *bright, *tune, *gain;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::ReferenceCountedArray<Recording> kept;
    std::array<std::atomic<Recording*>, numSounds> sounds {};
    juce::CriticalSection loading;
    std::array<Tone, 64> tones;
    std::array<Singer, kSingers> singers;
    Weather weather;
    Space near_, far_;
    Svf formant[8], tone[4], droneTone[2], plain[5];
    Noise source;
    Chord chord;
    bool held[128] {}, down[128] {}, pedal = false, here = false;
    float plainPhase[5] {}, plainNote[5] { 48, 52, 55, 60, 64 }, dronePhase[4] {}, droneNote = 36, droneRoot = 36, droneSway = 0, now[numLayers] {}, meter[numLayers] {};
    float presence = 0, wheel = 0, bend = 0, output = 1, afar = 0, force = 0;
    int settle = -1, turn = 0, melodyLeft = 0;
    float tilt = 0; int zone = 0, heldRange = 0;   // of the chord that sounds; stays while it fades
    juce::uint32 count = 0;
    juce::int64 lastStep = -1;
    double freeBeat = 0;
};
}
