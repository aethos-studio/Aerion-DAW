#pragma once
#include "Instruments.h"

namespace Devices
{
/** Folk instruments of the north, all recorded: strings, winds, pipes with their
    drones and a frame drum, a mist of string sections, and a big room. */
class Celtic final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "celtic", "Feywind", "Celtic", "Folk", "Harp, fiddle, whistles, pipes and frame drum, with drone and mist", true }; }
    enum Kind { harp, fiddle, whistle, lowWhistle, flute, pipes, dulcimer, zither, drum, numKinds };

    Celtic() : Device (describeDevice())
    {
        section ("Playing");
        kind     = &choice ("kind", "Instrument", { "Harp", "Fiddle", "Whistle", "Low Whistle", "Flute", "Pipes", "Dulcimer", "Zither", "Frame Drum" }, harp);
        ornament = &choice ("orn", "Ornament", { "None", "Cut", "Double Cut", "Roll" }, 0);
        attack   = &knob ("a", "Attack", 1, 2000, 4, Unit::ms, 80);
        release  = &knob ("r", "Release", 20, 5000, 350, Unit::ms, 500);
        slide    = &knob ("gl", "Slide", 0, 400, 0, Unit::ms, 80);
        vibrato  = &knob ("vib", "Vibrato", 0, 100, 0, Unit::percent);
        air      = &knob ("air", "Breath", 0, 100, 0, Unit::percent);
        tune     = &knob ("tune", "Tune", -12, 12, 0, Unit::semitones);
        single   = &toggle ("mono", "One Note at a Time", true);
        section ("Tone");
        warmth   = &knob ("warm", "Warmth", -12, 12, 0, Unit::dB);
        bright   = &knob ("bright", "Brightness", -12, 12, 0, Unit::dB);
        section ("Drone");
        drone    = &knob ("drone", "Drone", 0, 100, 0, Unit::percent);
        key      = &choice ("key", "Drone Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 2);
        fifth    = &toggle ("fifth", "Drone Fifth", true);
        section ("Air");
        mist     = &knob ("mist", "Mist", 0, 100, 0, Unit::percent);
        room     = &knob ("room", "Room", 0, 100, 25, Unit::percent);
        size     = &knob ("size", "Room Size", 0, 100, 60, Unit::percent);
        section ("Output");
        gain     = &knob ("gain", "Gain", -36, 12, -6, Unit::dB);
        presets = { { "Hearthside Harp", { { "kind", harp }, { "warm", 2 }, { "room", 18 }, { "size", 25 } } },
                    { "Harp in the Mist", { { "kind", harp }, { "mist", 55 }, { "room", 55 }, { "size", 95 }, { "r", 1800 } } },
                    { "Village Reel", { { "kind", fiddle }, { "orn", 1 }, { "a", 10 }, { "r", 90 }, { "bright", 2 }, { "room", 15 }, { "size", 20 } } },
                    { "Widow's Lament", { { "kind", fiddle }, { "a", 160 }, { "r", 700 }, { "gl", 70 }, { "vib", 25 }, { "drone", 25 }, { "key", 9 }, { "room", 50 }, { "size", 90 }, { "warm", 2 } } },
                    { "Shepherd's Whistle", { { "kind", whistle }, { "orn", 1 }, { "a", 8 }, { "r", 90 }, { "air", 20 }, { "room", 35 }, { "size", 70 } } },
                    { "Cliffs at Dawn", { { "kind", lowWhistle }, { "a", 45 }, { "r", 500 }, { "gl", 45 }, { "vib", 20 }, { "air", 35 }, { "mist", 40 }, { "room", 60 }, { "size", 100 } } },
                    { "Silver Flute", { { "kind", flute }, { "a", 20 }, { "r", 200 }, { "air", 15 }, { "room", 30 }, { "size", 60 } } },
                    { "Clan Gathering", { { "kind", pipes }, { "orn", 1 }, { "a", 4 }, { "r", 60 }, { "drone", 60 }, { "key", 9 }, { "room", 20 }, { "size", 70 } } },
                    { "Pipes over the Loch", { { "kind", pipes }, { "orn", 3 }, { "a", 12 }, { "r", 250 }, { "gl", 25 }, { "drone", 40 }, { "key", 2 }, { "mist", 35 }, { "warm", 3 }, { "bright", -4 }, { "room", 60 }, { "size", 100 } } },
                    { "Tavern Strings", { { "kind", dulcimer }, { "orn", 1 }, { "bright", 2 }, { "room", 12 }, { "size", 15 } } },
                    { "Runes of Frost", { { "kind", zither }, { "mist", 45 }, { "room", 50 }, { "size", 100 }, { "r", 2500 }, { "bright", 3 } } },
                    { "War Council", { { "kind", drum }, { "tune", -3 }, { "warm", 5 }, { "bright", -2 }, { "room", 45 }, { "size", 85 }, { "gain", -5 } } },
                    { "Before the Breakdown", { { "kind", lowWhistle }, { "a", 60 }, { "r", 1200 }, { "gl", 60 }, { "vib", 30 }, { "air", 45 }, { "drone", 45 }, { "key", 0 }, { "mist", 65 }, { "warm", 3 }, { "room", 70 }, { "size", 100 } } } };
        startTimer (100);
    }
    ~Celtic() override   { stopTimer(); }
    double getTailLengthSeconds() const override   { return 0.006 * release->get() + (mist->get() > 0 ? 4.0 : 0.1) + (room->get() > 0 ? 6.0 : 0.0); }

    /** Which sound of the frame drum a key plays: the big one low (open, damped, by hand), then the small one. */
    static int drumPiece (int note) noexcept   { static constexpr int kPiece[12] = { 0, 2, 1, 2, 2, 3, 4, 3, 5, 4, 5, 3 }; return kPiece[note % 12]; }
    static bool isHeld (int k) noexcept        { return k == fiddle || k == whistle || k == lowWhistle || k == flute || k == pipes; }

private:
    struct Voice
    {
        int note = 60; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp;
        const Recording* sound = nullptr;
        const Recording::Layer* layer = nullptr;
        Recording::Take take;
        int kind = harp, age = 0, base = 60;
        double position = 0;
        float pitch = 60, target = 60, loud = 1, wobble = 0, phase[2] {}, reedLow = 0;
        Svf formant[4], hiss;
    };
    struct Pad
    {
        int note = 60; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp;
        float phase[4] {};
        Svf left[2], right[2];
        const Recording* sound[2] {}; Recording::Take take[2]; double at[2] {}; int base[2] {}, now = -1;   // the section at the note, and one below
    };

    void prepare() override
    {
        here = RecordingLibrary::installed();
        small.prepare (rate, 1.1f, 0.8f); hall.prepare (rate, 6.0f, 1.7f);
        if (here) loadKind();
    }
    void clear() override
    {
        voices.stop(); pads.stop(); lastPitch = -1; turn = 0; source = {}; small.clear(); hall.clear();
        level = dbToGain (gain->get()); wet = room->get() * 0.01f; away = size->get() * 0.01f; droning = 0; mistiness = mist->get() * 0.01f;
        for (auto& f : droneTone) f.reset();
        for (auto& f : tone) f.reset();
        for (auto& p : dronePhase) p = 0;
        for (auto& v : voices.list) { v.sound = nullptr; v.layer = nullptr; }
        for (auto& p : pads.list) p.sound[0] = p.sound[1] = nullptr;
        for (auto& p : dronePlace) p = 0;
    }
    void timerCallback() override   { if (here) loadKind(); }

    void loadKind()
    {
        static const char* const kNames[numSounds] = { "celtic-harp", "celtic-fiddle", "celtic-whistle", "celtic-low-whistle", "celtic-flute", "celtic-pipes", "celtic-dulcimer", "celtic-zither", "celtic-drum", "celtic-drone", "land-violins", "land-violas", "land-cellos" };
        fetch (kNames, (size_t) kind->getIndex());
        if (drone->get() > 0) fetch (kNames, dronePipes);
        if (mist->get() > 0) for (size_t k : { mistHigh, mistMiddle, mistLow }) fetch (kNames, k);
    }
    void fetch (const char* const* kNames, size_t k)
    {
        if (sounds[k].load() != nullptr) return;
        const juce::ScopedLock sl (loading);
        if (sounds[k].load() != nullptr) return;
        kept.add (library->get (kNames[k]).get());
        sounds[k].store (kept.getLast().get(), std::memory_order_release);
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        const int k = kind->getIndex();
        bool tied = false;
        if (m.isNoteOn() && isHeld (k) && single->get())
            for (auto& v : voices.list) if (v.amp.active() && v.held) { tied = true; v.held = false; v.amp.release(); }
        voices.handle (m, [&] (Voice& v, bool) { begin (v, k, tied); });
        if (k != drum) pads.handle (m, [this] (Pad& p, bool fresh) { if (fresh || p.now != p.note) gather (p); if (fresh) { for (int i = 0; i < 4; ++i) p.phase[i] = 0.23f * (float) (i + 1); for (auto* f : { &p.left[0], &p.left[1], &p.right[0], &p.right[1] }) f->reset(); } });
    }

    const Recording* ready (size_t k)
    {
        if (! here) return nullptr;
        if (isNonRealtime()) loadKind();
        const auto* s = sounds[k].load (std::memory_order_acquire);
        if (s != nullptr && isNonRealtime()) RecordingLibrary::wait (*s);
        return s != nullptr && s->ready.load (std::memory_order_acquire) && s->found ? s : nullptr;
    }

    /** The sections that play the mist behind a note: as an orchestra would share it out. */
    void gather (Pad& p)
    {
        p.sound[0] = p.sound[1] = nullptr; p.now = p.note;
        if (mist->get() <= 0) return;
        for (int i = 0; i < 2; ++i)
        {
            const int note = p.note - (i == 1 && p.note >= 48 ? 12 : 0);
            const auto* s = ready (note < 53 ? mistLow : note < 65 ? mistMiddle : mistHigh);
            if (s == nullptr) continue;
            const Recording::Layer* best = nullptr;
            for (auto& l : s->layers) if (best == nullptr || std::abs (l.note - note) < std::abs (best->note - note)) best = &l;
            p.take[i] = best->takes[(size_t) (turn % (int) best->takes.size())]; p.at[i] = 0; p.base[i] = best->note + (p.note - note); p.sound[i] = s;
        }
    }

    void begin (Voice& v, int k, bool tied)
    {
        v.kind = k; v.age = 0; v.base = v.note; v.wobble = 0; v.sound = nullptr; v.layer = nullptr; v.position = 0; v.reedLow = 0;
        v.target = (float) v.note;
        v.pitch = slide->get() > 0.5f && lastPitch >= 0 && k != drum ? lastPitch : v.target;
        lastPitch = v.target;
        v.amp.value = 0;
        v.hiss.reset(); for (auto& f : v.formant) f.reset();
        if (k == pipes && ! here) { v.loud = 0.8f + 0.2f * v.velocity; v.phase[0] = 0; v.phase[1] = 0.4f; return; }
        if (! here) { v.loud = 0.25f + 0.75f * v.velocity; v.phase[0] = v.phase[1] = 0; return; }

        const auto* s = ready ((size_t) k);
        if (s == nullptr) { v.amp.stop(); v.held = false; return; }

        const int piece = k == drum ? drumPiece (v.note) : 0;
        const bool byHand = k == drum && piece % 3 == 2;   // a damped stroke, soft and a little higher
        const int wanted = k == drum ? piece / 3 * 2 + juce::jmin (1, piece % 3) : v.note;
        int nearest = 1000, strengths = 0;
        for (auto& l : s->layers) nearest = std::abs (l.note - wanted) < std::abs (nearest - wanted) ? l.note : nearest;
        for (auto& l : s->layers) if (l.note == nearest) ++strengths;
        int want = byHand ? 0 : juce::jlimit (0, strengths - 1, (int) (v.velocity * (float) strengths));
        for (auto& l : s->layers) if (l.note == nearest && want-- == 0) v.layer = &l;
        v.sound = s;
        v.take = v.layer->takes[(size_t) (++turn % (int) v.layer->takes.size())];
        if (k == drum) { v.base = 0; v.target = v.pitch = 3.0f * (float) (v.note / 12 - 4) + (byHand ? 2.5f : 0.0f); } else v.base = nearest;
        // A bag blows as hard as it blows, however the key is struck.
        const float strength = k == pipes ? 0.40f + 0.07f * v.velocity : (k == fiddle ? 1.18f : 1.0f) * (0.2f + 0.8f * v.velocity * v.velocity);
        // Long notes are all as loud as each other; plucked ones are as loud as they were played.
        v.loud = strength * (isHeld (k) ? 2.6f : dbToGain (juce::jmin (20.0f, -v.layer->level)) * (byHand ? 0.7f : k == drum ? 1.1f : k == dulcimer ? 1.4f : 0.9f));
        if (tied && v.take.loopEnd > 0) v.position = 0.07 * s->rate;   // no new breath or bow within a line
    }

    /** Quick neighbours before or within a note, as pipers and fiddlers play them. */
    float graceAt (float t) const noexcept
    {
        constexpr float g = 0.042f;
        switch (ornament->getIndex())
        {
            case 1:  return t < g ? 2.0f : 0.0f;
            case 2:  return t < g ? 2.0f : t < 2 * g ? 0.0f : t < 3 * g ? 2.0f : 0.0f;
            case 3:  return t < 0.13f ? 0.0f : t < 0.13f + g ? 2.0f : t < 0.29f ? 0.0f : t < 0.29f + g ? -2.0f : 0.0f;
            default: return 0;
        }
    }

    /** A saw without the harsh corner. */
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
        glide (level, dbToGain (gain->get()), n);
        glide (wet, room->get() * 0.01f, n);
        glide (away, size->get() * 0.01f, n);
        glide (mistiness, mist->get() * 0.01f, n);
        const float dt = 1.0f / (float) rate;
        const float move = slide->get() > 0.5f ? 1.0f - std::pow (1.0f - onePole (slide->get() * 0.33f, rate), (float) n) : 1.0f;
        const auto rates = Envelope::rates (attack->get(), 1, 1, release->get(), rate), grown = Envelope::rates (900, 1, 1, 3200, rate), let = Envelope::rates (1, 1, 1, juce::jmax (3000.0f, release->get()), rate);
        const float breath = air->get() * 0.01f, wave = vibrato->get() * 0.01f;
        float a[kRun] {}, b[kRun] {}, send[kRun] {};
        bool playing = false;

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            playing = playing || v.held || voices.pedal;
            v.pitch += move * (v.target - v.pitch);
            const float t = (float) v.age * dt;
            const bool sung = isHeld (v.kind);
            // Vibrato comes in after the note has begun, as a player's does.
            const float depth = juce::jmin (1.0f, juce::jmax (0.0f, t - 0.18f) * 2.5f) * (0.45f * wave + 0.35f * voices.modWheel);
            v.wobble += (float) n * dt * 5.4f; if (v.wobble > 1) v.wobble -= 1;
            const float pitch = v.pitch + tune->get() + voices.bend + (v.kind == drum ? 0.0f : graceAt (t)) + depth * std::sin (v.wobble * juce::MathConstants<float>::twoPi);
            const auto& ring = v.kind == drum ? let : rates;   // a drum rings out, however short the note
            const float hz = noteHz (pitch), step = juce::jlimit (1.0e-5f, 0.45f, hz * dt);
            const auto whisper = Svf::Coefficients::make (T::bandPass, rate, juce::jlimit (200.0, rate * 0.4, (double) hz * 2.0), 1.6);

            if (v.kind == pipes && ! here)
            {
                const auto f1 = Svf::Coefficients::make (T::bandPass, rate, 850, 1.6), f2 = Svf::Coefficients::make (T::bandPass, rate, 1750, 2.4), f3 = Svf::Coefficients::make (T::bandPass, rate, 3300, 2.6),
                           soft = Svf::Coefficients::make (T::lowPass, rate, juce::jmin (rate * 0.4, 6500.0), 0.7);
                for (int i = 0; i < n; ++i)
                {
                    // A reed: a narrow pulse, heard through a conical bore.
                    const float p = advance (v.phase[0], step), q = p + 0.16f < 1 ? p + 0.16f : p - 0.84f;
                    const float reed = 0.5f * (saw (p, step) - saw (q, step));
                    const float x = v.formant[3].process (0.30f * reed + 0.85f * v.formant[0].process (reed, f1) + 0.75f * v.formant[1].process (reed, f2) + 0.45f * v.formant[2].process (reed, f3), soft)
                                    + 0.05f * breath * source.next();
                    const float y = x * 0.62f * v.loud * v.amp.next (rates);
                    a[i] += y; b[i] += y; send[i] += y;
                }
            }
            else if (v.layer != nullptr)
            {
                const double by = v.sound->rate / rate * std::pow (2.0, ((double) pitch - v.base - v.take.cents * 0.01) / 12.0);
                const int end = v.take.loopEnd > 0 ? v.take.loopEnd : v.take.length - 1;
                const bool wide = v.sound->channels > 1;
                for (int i = 0; i < n; ++i)
                {
                    if (v.position >= end)
                    {
                        if (v.take.loopEnd == 0) { v.amp.stop(); v.held = false; break; }
                        v.position -= v.take.loopEnd - v.take.loopStart;
                    }
                    const int at = (int) v.position; const float f = (float) (v.position - at);
                    const float g = v.loud * v.amp.next (ring);
                    const float hiss = sung && breath > 0 ? 0.22f * breath * v.hiss.process (source.next(), whisper) : 0.0f;
                    const float x = g * (v.sound->at (v.take, 0, at, f) + hiss), y = g * ((wide ? v.sound->at (v.take, 1, at, f) : v.sound->at (v.take, 0, at, f)) + hiss);
                    a[i] += x; b[i] += y; send[i] += 0.5f * (x + y);
                    v.position += by;
                    if (! v.amp.active()) break;
                }
            }
            else if (! here)   // without the recordings: a plain tone in its place
            {
                const float fall = sung ? 0.0f : 2.2f;
                for (int i = 0; i < n; ++i)
                {
                    const float p = advance (v.phase[0], step);
                    const float x = 0.35f * v.loud * v.amp.next (rates) * std::exp (-(t + (float) i * dt) * fall) * (std::sin (p * juce::MathConstants<float>::twoPi) + 0.3f * std::sin (p * 2 * juce::MathConstants<float>::twoPi));
                    a[i] += x; b[i] += x; send[i] += x;
                }
                if (fall > 0 && t > 4) { v.amp.stop(); v.held = false; }
            }
            v.age += n;
        }

        playDrone (a, b, send, n, playing && kind->getIndex() != drum);

        const auto c1 = Svf::Coefficients::make (T::lowShelf, rate, 220, 0.7, warmth->get()), c2 = Svf::Coefficients::make (T::highShelf, rate, 3200, 0.7, bright->get());
        for (int i = 0; i < n; ++i)
        {
            a[i] = tone[2].process (tone[0].process (a[i], c1), c2);
            b[i] = tone[3].process (tone[1].process (b[i], c1), c2);
        }

        playMist (a, b, send, n, grown);

        const float close = std::cos (away * juce::MathConstants<float>::halfPi), wide = std::sin (away * juce::MathConstants<float>::halfPi);
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0, u = 0, w = 0;
            small.process (send[i] * close, x, y);
            hall.process (send[i] * wide, u, w);
            a[i] += wet * 1.5f * (x + u); b[i] += wet * 1.5f * (y + w);
            // Only what is too loud is rounded off.
            l[i] += limit (a[i] * level); r[i] += limit (b[i] * level);
        }
    }
    static float limit (float x) noexcept   { const float s = std::abs (x); return s < 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((s - 0.7f) / 0.3f), x); }

    /** Two pipes an octave apart and a fifth between them, for as long as there are notes. */
    void playDrone (float* a, float* b, float* send, int n, bool on)
    {
        const float goal = on ? drone->get() * 0.01f : 0.0f;
        if (goal == 0 && droning < 1.0e-5f) { droning = 0; return; }
        const float follow = onePole (goal > droning ? 260.0f : 700.0f, rate);
        const float low = 38.0f + (float) ((key->getIndex() + 10) % 12) + tune->get();   // from D2 up
        const float third = fifth->get() ? 1.0f : 0.0f;
        const float steps[3] = { noteHz (low) / (float) rate, noteHz (low + 12.04f) / (float) rate, noteHz (low + 7.02f) / (float) rate };
        if (const auto* s = drone->get() > 0 || droning > 0 ? ready (dronePipes) : nullptr; s != nullptr && s->layers.size() > 1)
        {
            // The two pipes of a real set, tuned to the key; the higher one also plays the fifth.
            const Recording::Take* t[3] = { &s->layers.front().takes.front(), &s->layers.back().takes.front(), &s->layers.back().takes.front() };
            const float at[3] = { low - (float) s->layers.front().note, low + 12 - (float) s->layers.back().note, low + 7 - (float) s->layers.back().note };
            double by[3]; for (int k = 0; k < 3; ++k) by[k] = s->rate / rate * std::pow (2.0, (at[k] - t[k]->cents * 0.01) / 12.0);
            static constexpr float kLeft[3] = { 0.75f, 0.60f, 0.22f }, kRight[3] = { 0.75f, 0.30f, 0.50f };
            for (int i = 0; i < n; ++i)
            {
                droning += follow * (goal - droning);
                float y = 0, z = 0;
                for (int k = 0; k < 3; ++k)
                {
                    if (dronePlace[k] >= t[k]->loopEnd) dronePlace[k] -= t[k]->loopEnd - t[k]->loopStart;
                    const int p = (int) dronePlace[k]; const float x = s->at (*t[k], 0, p, (float) (dronePlace[k] - p)) * (k == 2 ? third : 1.0f);
                    y += kLeft[k] * x; z += kRight[k] * x; dronePlace[k] += by[k];
                }
                y *= 0.9f * droning; z *= 0.9f * droning;
                a[i] += y; b[i] += z; send[i] += 0.5f * (y + z);
            }
            return;
        }
        if (here) return;   // still loading
        const auto body = Svf::Coefficients::make (Svf::Type::lowPass, rate, 1400, 0.8), nose = Svf::Coefficients::make (Svf::Type::bandPass, rate, 620, 1.2);
        for (int i = 0; i < n; ++i)
        {
            droning += follow * (goal - droning);
            float x[3];
            for (int k = 0; k < 3; ++k) { const float p = advance (dronePhase[k], steps[k]), q = p + 0.3f < 1 ? p + 0.3f : p - 0.7f; x[k] = saw (p, steps[k]) - saw (q, steps[k]); }
            const float left = 0.6f * x[0] + 0.45f * x[1] + 0.12f * third * x[2], right = 0.6f * x[0] + 0.15f * x[1] + 0.40f * third * x[2];
            const float y = 0.16f * droning * (droneTone[0].process (left, body) + 0.8f * droneTone[2].process (left, nose)), z = 0.16f * droning * (droneTone[1].process (right, body) + 0.8f * droneTone[3].process (right, nose));
            a[i] += y; b[i] += z; send[i] += 0.5f * (y + z);
        }
    }

    /** Soft strings that grow behind every note. */
    void playMist (float* a, float* b, float* send, int n, const Envelope::Rates& grown)
    {
        static constexpr float kDetune[4] = { -0.09f, 0.07f, -0.03f, 0.11f };
        for (auto& p : pads.list)
        {
            if (! p.amp.active()) continue;
            const float note = (float) p.note + tune->get() + pads.bend;
            float steps[4]; for (int k = 0; k < 4; ++k) steps[k] = juce::jmin (0.45f, noteHz (note + kDetune[k] - (k == 2 ? 12.0f : 0.0f)) / (float) rate);
            const double open = juce::jlimit (300.0, 4200.0, 500.0 + 1.6 * noteHz (note)) * (0.6 + 0.4 * p.amp.value);
            const auto veil = Svf::Coefficients::make (Svf::Type::lowPass, rate, open, 0.7);
            const float g = 0.085f * mistiness * (0.5f + 0.5f * p.velocity);
            if (p.sound[0] != nullptr || p.sound[1] != nullptr)
            {
                double by[2] {}; for (int k = 0; k < 2; ++k) if (p.sound[k] != nullptr) by[k] = p.sound[k]->rate / rate * std::pow (2.0, (note - p.base[k] - p.take[k].cents * 0.01) / 12.0);
                for (int i = 0; i < n; ++i)
                {
                    float x = 0, w = 0;
                    for (int k = 0; k < 2; ++k)
                    {
                        if (p.sound[k] == nullptr) continue;
                        if (p.at[k] >= p.take[k].loopEnd) p.at[k] -= juce::jmax (1, p.take[k].loopEnd - p.take[k].loopStart);
                        const int at = (int) p.at[k]; const float f = (float) (p.at[k] - at), part = k == 0 ? 1.0f : 0.8f;
                        x += part * p.sound[k]->at (p.take[k], 0, at, f); w += part * p.sound[k]->at (p.take[k], 1, at, f); p.at[k] += by[k];
                    }
                    const float e = 5.0f * g * p.amp.next (grown);
                    const float y = e * p.left[0].process (x, veil), z = e * p.right[0].process (w, veil);
                    a[i] += y; b[i] += z; send[i] += 0.8f * (y + z);
                }
                continue;
            }
            if (here) { for (int i = 0; i < n; ++i) p.amp.next (grown); continue; }   // still loading
            for (int i = 0; i < n; ++i)
            {
                float x[4]; for (int k = 0; k < 4; ++k) x[k] = saw (advance (p.phase[k], steps[k]), steps[k]);
                const float e = g * p.amp.next (grown);
                const float y = e * p.left[1].process (p.left[0].process (x[0] + 0.6f * x[2] + 0.4f * x[3], veil), veil), z = e * p.right[1].process (p.right[0].process (x[1] + 0.6f * x[2] + 0.4f * x[3], veil), veil);
                a[i] += y; b[i] += z; send[i] += 0.8f * (y + z);
            }
        }
    }

    juce::AudioParameterChoice *kind, *ornament, *key;
    juce::AudioParameterFloat *attack, *release, *slide, *vibrato, *air, *tune, *warmth, *bright, *drone, *mist, *room, *size, *gain;
    juce::AudioParameterBool *single, *fifth;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::ReferenceCountedArray<Recording> kept;
    static constexpr size_t dronePipes = numKinds, mistHigh = numKinds + 1, mistMiddle = numKinds + 2, mistLow = numKinds + 3, numSounds = numKinds + 4;
    std::array<std::atomic<Recording*>, numSounds> sounds {};
    juce::CriticalSection loading;
    Voices<Voice, 16> voices;
    Voices<Pad, 6> pads;
    Space small, hall;
    Svf tone[4], droneTone[4];
    Noise source;
    double dronePlace[3] {};
    float dronePhase[3] {}, droning = 0, lastPitch = -1, level = 1, wet = 0, away = 0, mistiness = 0;
    int turn = 0;
    bool here = false;
};
}
