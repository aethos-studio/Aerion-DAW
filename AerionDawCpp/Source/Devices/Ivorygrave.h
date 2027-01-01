#pragma once
#include "Instruments.h"

namespace Devices
{
/** Pianos: a recorded concert grand and an old upright, and a calculated electric one
    with tines and pickups. Three pedals, strings that answer each other, and the
    sounds of the keys and the pedal. */
class Ivorygrave final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "piano", "Ivorygrave", "Piano", "Keys", "Concert grand, old upright and electric piano", true }; }
    enum Kind { grand, upright, electric };
    static constexpr int kLowest = 21, kHighest = 108, kNotes = 64;

    Ivorygrave() : Device (describeDevice())
    {
        section ("Piano");
        kind    = &choice ("kind", "Piano", { "Concert Grand", "Old Upright", "Electric" }, grand);
        touch   = &knob ("touch", "Touch", 0, 100, 50, Unit::percent);
        felt    = &knob ("felt", "Felt", 0, 100, 0, Unit::percent);
        release = &knob ("r", "Release", 30, 3000, 130, Unit::ms, 400);
        tune    = &knob ("tune", "Tune", -12, 12, 0, Unit::semitones);
        section ("Tone");
        warmth  = &knob ("warm", "Warmth", -12, 12, 0, Unit::dB);
        bright  = &knob ("bright", "Brightness", -12, 12, 0, Unit::dB);
        width   = &knob ("width", "Width", 0, 150, 100, Unit::percent);
        section ("Inside");
        reso    = &knob ("reso", "Resonance", 0, 100, 35, Unit::percent);
        mech    = &knob ("mech", "Mechanics", 0, 100, 35, Unit::percent);
        section ("Electric");
        drive   = &knob ("drv", "Drive", 0, 100, 15, Unit::percent);
        tremolo = &knob ("trem", "Tremolo", 0, 100, 0, Unit::percent);
        speed   = &knob ("rate", "Tremolo Rate", 0.5f, 10, 5, Unit::slowHz, 4);
        section ("Air");
        room    = &knob ("room", "Room", 0, 100, 18, Unit::percent);
        size    = &knob ("size", "Room Size", 0, 100, 45, Unit::percent);
        section ("Output");
        gain    = &knob ("gain", "Gain", -36, 12, -6, Unit::dB);
        presets = { { "Concert Hall",     { { "room", 32 }, { "size", 85 }, { "reso", 45 } } },
                    { "Close Grand",      { { "room", 6 }, { "size", 15 }, { "mech", 55 }, { "width", 120 } } },
                    { "Ballad",           { { "touch", 42 }, { "warm", 2 }, { "bright", -2 }, { "room", 28 }, { "size", 70 }, { "reso", 50 } } },
                    { "Cut Through the Band", { { "touch", 72 }, { "warm", -4 }, { "bright", 5 }, { "reso", 15 }, { "mech", 10 }, { "room", 10 }, { "size", 30 }, { "gain", -7 } } },
                    { "Felt at Midnight", { { "kind", upright }, { "felt", 75 }, { "mech", 85 }, { "warm", 3 }, { "room", 20 }, { "size", 40 }, { "width", 80 }, { "r", 220 }, { "gain", -3 } } },
                    { "Old Parlour",      { { "kind", upright }, { "mech", 60 }, { "room", 15 }, { "size", 20 } } },
                    { "Tavern Upright",   { { "kind", upright }, { "touch", 75 }, { "warm", -3 }, { "bright", 5 }, { "width", 60 }, { "room", 12 }, { "size", 12 } } },
                    { "Ivory Grave",      { { "felt", 45 }, { "reso", 90 }, { "warm", 4 }, { "bright", -5 }, { "r", 900 }, { "room", 65 }, { "size", 100 }, { "gain", -5 } } },
                    { "Ashes of a Waltz", { { "kind", upright }, { "felt", 35 }, { "tune", -2 }, { "reso", 80 }, { "warm", 3 }, { "bright", -4 }, { "room", 55 }, { "size", 90 }, { "r", 600 } } },
                    { "Breakdown Keys",   { { "touch", 60 }, { "warm", -2 }, { "bright", 2 }, { "reso", 60 }, { "room", 48 }, { "size", 95 } } },
                    { "Tines",            { { "kind", electric }, { "drv", 12 }, { "room", 10 }, { "size", 30 } } },
                    { "Suitcase",         { { "kind", electric }, { "drv", 28 }, { "trem", 55 }, { "rate", 4.6f }, { "warm", 2 }, { "room", 14 }, { "size", 30 } } },
                    { "Barking Tines",    { { "kind", electric }, { "drv", 75 }, { "touch", 65 }, { "bright", 2 }, { "room", 8 }, { "size", 20 } } },
                    { "Drowned Tines",    { { "kind", electric }, { "felt", 55 }, { "trem", 30 }, { "rate", 1.4f }, { "r", 800 }, { "room", 60 }, { "size", 100 } } } };
        startTimer (100);
    }
    ~Ivorygrave() override   { stopTimer(); }
    double getTailLengthSeconds() const override   { return 0.006 * release->get() + (room->get() > 0 ? 6.0 : 1.0); }

    /** For the picture: how far the three pedals are down, 0 to 1. */
    std::atomic<float> pedalNow { 0 }, softNow { 0 }, keepNow { 0 };

private:
    enum Sound : size_t { grandKeys, uprightKeys, grandOff, uprightOff, pedals, numSounds };
    struct Voice
    {
        int note = 60, kind = grand; float velocity = 0; juce::uint32 order = 0;
        bool on = false, held = false, kept = false, struckAgain = false, ending = false;
        const Recording* sound = nullptr; const Recording::Take* take = nullptr;
        double position = 0; float base = 60;
        int age = 0;
        float loud = 0, damp = 1, again = 1, end = 1, heard = 0;
        bool dull = false; Svf::Coefficients cut, tilt; Svf low[2], shelf[2];
        float phase[6] {};
    };
    struct Rattle { const Recording* sound = nullptr; const Recording::Take* take = nullptr; double position = 0, by = 1; float loud = 0; };

    void prepare() override
    {
        here = RecordingLibrary::installed();
        small.prepare (rate, 0.9f, 0.8f); hall.prepare (rate, 4.5f, 1.6f);
        for (int k = 0; k < kStrings; ++k)
        {
            period[k] = (float) (rate / noteHz (36.0f + (float) k));
            strings[k].prepare ((int) period[k] + 8);
        }
        if (here) loadKind();
    }
    void clear() override
    {
        for (auto& v : voices) v = {};
        for (auto& x : noises) x = {};
        for (auto& s : strings) s.clear();
        for (auto& d : stringDull) d = 0;
        for (auto& f : tone) f.reset();
        small.clear(); hall.clear();
        pedal = bend = 0; soft = keep = false; answering = 0; wave = 0; turn = 0; counter = 0;
        level = dbToGain (gain->get()); wet = room->get() * 0.01f; away = size->get() * 0.01f;
        pedalNow = 0; softNow = 0; keepNow = 0;
    }
    void timerCallback() override   { if (here) loadKind(); }

    void loadKind()
    {
        const int k = kind->getIndex();
        if (k == electric) return;
        fetch (k == grand ? grandKeys : uprightKeys); fetch (k == grand ? grandOff : uprightOff); fetch (pedals);
    }
    void fetch (size_t k)
    {
        static const char* const kNames[numSounds] = { "piano-grand", "piano-upright", "piano-grand-off", "piano-upright-off", "piano-pedal" };
        if (sounds[k].load() != nullptr) return;
        const juce::ScopedLock sl (loading);
        if (sounds[k].load() != nullptr) return;
        kept.add (library->get (kNames[k]).get());
        sounds[k].store (kept.getLast().get(), std::memory_order_release);
    }
    const Recording* ready (size_t k)
    {
        if (! here) return nullptr;
        if (isNonRealtime()) loadKind();
        const auto* s = sounds[k].load (std::memory_order_acquire);
        if (s != nullptr && isNonRealtime()) RecordingLibrary::wait (*s);
        return s != nullptr && s->ready.load (std::memory_order_acquire) && s->found ? s : nullptr;
    }

    bool missing (size_t k) const
    {
        const auto* s = sounds[k].load (std::memory_order_acquire);
        return s != nullptr && s->ready.load (std::memory_order_acquire) && ! s->found;
    }

    //== Playing ===============================================================
    void handleMidi (const juce::MidiMessage& m) override
    {
        if (m.isNoteOn())            strikeKey (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())      letGo (m.getNoteNumber());
        else if (m.isPitchWheel())   bend = 2.0f * (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isAllNotesOff())  { pedal = 0; keep = false; for (auto& v : voices) v.held = v.kept = false; }
        else if (m.isAllSoundOff())  clear();
        else if (m.isController())
        {
            const float value = (float) m.getControllerValue() / 127.0f;
            if (m.getControllerNumber() == 64)        // the right pedal: all the way, or part of it
            {
                if (value >= 0.5f && pedal < 0.5f)      noise (pedals, 0, 0.5f, 0);
                else if (value < 0.5f && pedal >= 0.5f) noise (pedals, 1, 0.5f, 0);
                pedal = value; pedalNow = value;
            }
            else if (m.getControllerNumber() == 66)   // the middle one keeps the notes that are held now
            {
                const bool down = value >= 0.5f;
                if (down != keep) for (auto& v : voices) v.kept = down && v.on && v.held;
                keep = down; keepNow = down ? 1.0f : 0.0f;
            }
            else if (m.getControllerNumber() == 67)   { soft = value >= 0.5f; softNow = soft ? 1.0f : 0.0f; }
        }
    }

    void strikeKey (int note, float velocity)
    {
        const int k = kind->getIndex();
        int sounding = 0;
        for (auto& v : voices)
            if (v.on)
            {
                ++sounding;
                if (v.note == note) { v.held = v.kept = false; if (v.struckAgain) v.ending = true; v.struckAgain = true; }   // the hammer stops most of what the string still did
            }
        Voice* pick = nullptr;
        for (auto& v : voices) if (! v.on) { pick = &v; break; }
        if (sounding >= kNotes || pick == nullptr)
        {
            Voice* quiet = nullptr;
            for (auto& v : voices)
                if (v.on && ! v.ending && (quiet == nullptr || std::pair (v.held, v.heard) < std::pair (quiet->held, quiet->heard))) quiet = &v;
            if (quiet != nullptr) quiet->ending = true;      // fades within milliseconds in a place of its own
        }
        if (pick == nullptr) return;

        auto& v = *pick;
        v = {};
        v.note = note; v.kind = k; v.order = ++counter; v.held = true;
        // Touch: at 50 % as the keyboard sends it; more makes soft playing louder.
        v.velocity = std::pow (juce::jlimit (0.0f, 1.0f, velocity), std::pow (2.0f, (50.0f - touch->get()) * 0.03f));
        v.loud = dbToGain (-28.0f * (1.0f - v.velocity)) * (soft ? 0.78f : 1.0f);

        const auto* s = k == electric ? nullptr : ready (k == grand ? grandKeys : uprightKeys);
        // Still loading: silent, as the other recorded instruments. A piano that is not among
        // the recordings, as with an older Aerion beside the VST3, gets calculated strings.
        if (s == nullptr && k != electric && here && ! missing (k == grand ? grandKeys : uprightKeys)) return;
        float darker = juce::jmin (1.0f, felt->get() * 0.01f + (soft ? 0.25f : 0.0f)), lean = 0;
        if (s != nullptr)
        {
            int nearest = 1000, strengths = 0;
            for (auto& l : s->layers) if (std::abs (l.note - note) < std::abs (nearest - note)) nearest = l.note;
            for (auto& l : s->layers) if (l.note == nearest) ++strengths;
            const int which = juce::jlimit (0, strengths - 1, (int) (v.velocity * (float) strengths));
            int want = which;
            for (auto& l : s->layers) if (l.note == nearest && want-- == 0) v.take = &l.takes[(size_t) (turn++ % (juce::uint32) l.takes.size())];
            v.sound = s; v.base = (float) nearest;
            // Between two recorded strengths the tone follows the touch.
            lean = (v.velocity - ((float) which + 0.5f) / (float) strengths) * (float) strengths * 5.0f;
        }
        else v.base = (float) note;
        const double hz = noteHz ((float) note);
        v.tilt = Svf::Coefficients::make (Svf::Type::highShelf, rate, juce::jlimit (900.0, 5000.0, hz * 4.0), 0.6, lean);
        v.dull = darker > 0.01f;
        const double open = juce::jmin (rate * 0.45, 18000.0), closed = juce::jlimit (500.0, 5000.0, 420.0 + hz * 2.2);
        v.cut = Svf::Coefficients::make (Svf::Type::lowPass, rate, open * std::pow (closed / open, std::sqrt ((double) darker)), 0.6);
        v.on = true;
    }

    void letGo (int note)
    {
        for (auto& v : voices)
            if (v.on && v.held && v.note == note)
            {
                v.held = false;
                if (v.kind != electric && ! v.kept && pedal < 0.5f && v.note < kUndamped)
                    noise (v.kind == grand ? grandOff : uprightOff, note, juce::jmin (1.0f, 0.25f + 6.0f * v.heard), note);
            }
    }

    /** The sounds of the keys and the pedal. `piece` is the note, or which way the pedal goes. */
    void noise (size_t which, int piece, float loud, int note)
    {
        if (mech->get() <= 0 || kind->getIndex() == electric) return;
        const auto* s = ready (which);
        if (s == nullptr) return;
        const Recording::Layer* best = nullptr;
        for (auto& l : s->layers) if (best == nullptr || std::abs (l.note - piece) < std::abs (best->note - piece)) best = &l;
        auto& x = noises[(size_t) (nextNoise++ % noises.size())];
        x.sound = s; x.take = &best->takes[(size_t) (turn++ % (juce::uint32) best->takes.size())]; x.position = 0; x.loud = loud;
        x.by = s->rate / rate * (note > 0 ? std::pow (2.0, (note - best->note) / 12.0) : 1.0);
    }

    //== Sound =================================================================
    void process (float* l, float* r, const float*, const float*, int n) override
    {
        using T = Svf::Type;
        glide (level, dbToGain (gain->get()), n);
        glide (wet, room->get() * 0.01f, n);
        glide (away, size->get() * 0.01f, n);
        float a[kRun] {}, b[kRun] {};
        bool any = false;

        // Dampers come down slowly when the pedal is only half up.
        const float lifted = juce::jlimit (0.0f, 1.0f, (pedal - 0.2f) / 0.45f);
        for (auto& v : voices)
        {
            if (! v.on) continue;
            any = true;
            const bool free = v.held || v.kept || lifted >= 1.0f || (v.kind != electric && v.note >= kUndamped);
            const float tau = release->get() * (v.note < 60 ? 1.0f + 0.02f * (float) (60 - v.note) : 1.0f) * 0.35f * (1.0f + 30.0f * lifted * lifted);
            const float fall = free ? 1.0f : 1.0f - onePole (tau, rate), dim = v.struckAgain ? onePole (30.0f, rate) : 0.0f, stop = v.ending ? 1.0f - onePole (1.5f, rate) : 1.0f;
            const float pitch = (float) v.note + tune->get() + bend;
            const float hush = v.kind == electric || ! v.dull ? 0.0f : 1.0f;
            float x[kRun] {}, y[kRun] {};
            if (v.kind == electric)     tines (v, pitch, x, y, n);
            else if (v.take != nullptr) recorded (v, pitch, x, y, n);
            else                        plain (v, pitch, x, y, n);
            float top = 0;
            for (int i = 0; i < n; ++i)
            {
                v.damp *= fall; v.again += dim * (0.25f - v.again); v.end *= stop;
                // Felt reaches the string a little later and softer than wood.
                const float in = hush > 0 ? juce::jmin (1.0f, (float) (v.age + i) / (0.004f * (float) rate)) : 1.0f;
                const float g = v.loud * v.damp * v.again * v.end * in;
                float p = v.shelf[0].process (x[i], v.tilt), q = v.shelf[1].process (y[i], v.tilt);
                if (v.dull) { p = v.low[0].process (p, v.cut); q = v.low[1].process (q, v.cut); }
                a[i] += p * g; b[i] += q * g;
                top = juce::jmax (top, std::abs (p * g), std::abs (q * g));
            }
            v.heard += (top > v.heard ? 1.0f : 0.05f) * (top - v.heard);
            v.age += n;
            if (v.end < 1.0e-3f || (v.age > (int) (0.25 * rate) && v.heard < 1.0e-5f)) v.on = false;
        }

        answer (a, b, n, any);
        playNoises (a, b, n);

        const auto c1 = Svf::Coefficients::make (T::lowShelf, rate, 200, 0.7, warmth->get()), c2 = Svf::Coefficients::make (T::highShelf, rate, 3000, 0.7, bright->get());
        const bool plugged = kind->getIndex() == electric;
        const float sides = width->get() * 0.01f * (plugged ? 0.6f : 1.0f), deep = plugged ? tremolo->get() * 0.01f : 0.0f, push = plugged ? drive->get() * 0.01f : 0.0f;
        const float loud = plugged ? 0.5f * kLoud : kLoud;   // it holds its level, where strings fade
        const float step = speed->get() / (float) rate, close = std::cos (away * juce::MathConstants<float>::halfPi), far = std::sin (away * juce::MathConstants<float>::halfPi);
        for (int i = 0; i < n; ++i)
        {
            float p = tone[2].process (tone[0].process (a[i], c1), c2), q = tone[3].process (tone[1].process (b[i], c1), c2);
            if (push > 0)
            {
                const float k = 1.0f + 9.0f * push, back = 1.0f / (1.0f + 2.6f * push);
                p = std::tanh (p * k) * back; q = std::tanh (q * k) * back;
            }
            const float mid = 0.5f * (p + q), side = 0.5f * (p - q) * sides;
            p = mid + side; q = mid - side;
            if (deep > 0)   // from side to side, as the big one with its own speakers does
            {
                wave += step; if (wave >= 1) wave -= 1;
                const float s = 0.5f * deep * std::sin (wave * juce::MathConstants<float>::twoPi);
                p *= 1.0f - 0.5f * deep + s; q *= 1.0f - 0.5f * deep - s;
            }
            float c = 0, d = 0, e = 0, f = 0; const float send = 0.5f * (p + q);
            small.process (send * close, c, d);
            hall.process (send * far, e, f);
            p += wet * 1.4f * (c + e); q += wet * 1.4f * (d + f);
            l[i] += limit (p * level * loud); r[i] += limit (q * level * loud);
        }
    }
    static float limit (float x) noexcept   { const float s = std::abs (x); return s < 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((s - 0.7f) / 0.3f), x); }

    void recorded (Voice& v, float pitch, float* x, float* y, int n) noexcept
    {
        const double by = v.sound->rate / rate * std::pow (2.0, ((double) pitch - v.base - v.take->cents * 0.01) / 12.0);
        for (int i = 0; i < n; ++i)
        {
            if (v.position >= v.take->length - 1) { v.ending = true; break; }
            const int at = (int) v.position; const float f = (float) (v.position - at);
            x[i] = v.sound->at (*v.take, 0, at, f); y[i] = v.sound->at (*v.take, 1, at, f);
            v.position += by;
        }
    }

    /** Without the recordings: a few partials of a stiff string. */
    void plain (Voice& v, float pitch, float* x, float* y, int n) noexcept
    {
        const float hz = noteHz (pitch), slow = 0.5f * std::pow (2.0f, ((float) v.note - 60.0f) / 14.0f), t = (float) v.age / (float) rate;
        for (int k = 0; k < 6; ++k)
        {
            const float order = (float) (k + 1), f = hz * order * std::sqrt (1.0f + 0.0004f * order * order), step = f / (float) rate;
            if (step > 0.45f) break;
            const float g = 0.16f / order * std::pow (v.velocity + 0.05f, 0.25f * (float) k) * std::exp (-t * slow * (0.7f + 0.5f * order));
            for (int i = 0; i < n; ++i)
            {
                v.phase[k] += step; if (v.phase[k] >= 1) v.phase[k] -= 1;
                const float s = g * juce::jmin (1.0f, (float) (v.age + i) * 0.01f) * std::sin (v.phase[k] * juce::MathConstants<float>::twoPi);
                x[i] += s; y[i] += s;
            }
        }
    }

    /** A hammer on a tine in front of a pickup. The harder it swings, the more the
        pickup bends the tone: that is the bark. */
    void tines (Voice& v, float pitch, float* x, float* y, int n) noexcept
    {
        const float hz = noteHz (pitch), dt = 1.0f / (float) rate, t = (float) v.age * dt;
        const float up = ((float) v.note - 60.0f) / 12.0f;
        const float body = std::exp (-t * 0.42f * std::pow (1.7f, up)), ring = std::exp (-t * 7.0f * std::pow (1.35f, up)), knock = std::exp (-t * 90.0f);
        const float body2 = body * std::exp (-(float) n * dt * 0.42f * std::pow (1.7f, up)), swing = (0.25f + 1.55f * v.velocity) * std::pow (0.86f, juce::jmax (0.0f, up));
        const float steps[3] { hz * dt, juce::jmin (0.45f, hz * 7.11f * dt), juce::jmin (0.45f, hz * 2.76f * dt) };
        const float high = hz * 7.11f < 0.4f * (float) rate ? 0.16f * v.velocity * ring : 0.0f;
        const float place = juce::jlimit (-0.35f, 0.35f, up * 0.11f), still = kOff / std::sqrt (1.0f + kOff * kOff);
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < 3; ++k) { v.phase[k] += steps[k]; if (v.phase[k] >= 1) v.phase[k] -= 1; }
            const float env = body + (body2 - body) * (float) i / (float) n, in = juce::jmin (1.0f, (float) (v.age + i) * 0.012f);
            const float u = swing * env * std::sin (v.phase[0] * juce::MathConstants<float>::twoPi) + high * std::sin (v.phase[1] * juce::MathConstants<float>::twoPi) + kOff;
            const float s = in * (0.34f / (0.55f + 0.45f * swing) * (u / std::sqrt (1.0f + u * u) - still) + 0.05f * knock * std::sin (v.phase[2] * juce::MathConstants<float>::twoPi));
            x[i] = s * (1.0f - place); y[i] = s * (1.0f + place);
        }
    }

    /** With the pedal down every string is free, and answers what the others play. */
    void answer (float* a, float* b, int n, bool any) noexcept
    {
        const float open = kind->getIndex() == electric ? 0.0f : juce::jlimit (0.0f, 1.0f, (pedal - 0.2f) / 0.45f), amount = reso->get() * 0.01f;
        if (answering < 1.0e-6f && (open <= 0 || amount <= 0 || ! any)) return;
        const float in = 0.11f * open * amount, back = open > 0 ? 0.9965f - 0.012f * (1.0f - open) : 0.93f;
        float top = 0;
        for (int i = 0; i < n; ++i)
        {
            const float x = in * 0.5f * (a[i] + b[i]) + 1.0e-18f;
            float left = 0, right = 0;
            for (int k = 0; k < kStrings; ++k)
            {
                const float old = strings[k].read (period[k] - 1.0f);
                stringDull[k] += 0.55f * (old - stringDull[k]);
                strings[k].push (x + back * stringDull[k]);
                (k % 2 == 0 ? left : right) += old;
                (k % 2 == 0 ? right : left) += 0.35f * old;
            }
            a[i] += 0.5f * left; b[i] += 0.5f * right;
            top = juce::jmax (top, std::abs (left), std::abs (right));
        }
        answering = top;
    }

    void playNoises (float* a, float* b, int n) noexcept
    {
        const float much = mech->get() * 0.01f;
        for (auto& x : noises)
        {
            if (x.take == nullptr) continue;
            const float g = x.loud * much * (x.sound->layers.size() <= 2 ? 0.10f : 0.5f);
            for (int i = 0; i < n; ++i)
            {
                if (x.position >= x.take->length - 1) { x.take = nullptr; break; }
                const int at = (int) x.position; const float f = (float) (x.position - at);
                a[i] += g * x.sound->at (*x.take, 0, at, f); b[i] += g * x.sound->at (*x.take, 1, at, f);
                x.position += x.by;
            }
        }
    }

    static constexpr int kUndamped = 90, kStrings = 12;      // the highest strings have no dampers
    static constexpr float kOff = 0.45f, kLoud = 2.2f;       // where the pickup stands; the whole instrument

    juce::AudioParameterChoice* kind;
    juce::AudioParameterFloat *touch, *felt, *release, *tune, *warmth, *bright, *width, *reso, *mech, *drive, *tremolo, *speed, *room, *size, *gain;

    std::array<Voice, (size_t) kNotes + 16> voices;
    std::array<Rattle, 16> noises; juce::uint32 nextNoise = 0, turn = 0, counter = 0;
    float pedal = 0, bend = 0; bool soft = false, keep = false;
    DelayLine strings[kStrings]; float period[kStrings] {}, stringDull[kStrings] {}, answering = 0;
    Space small, hall; Svf tone[4];
    float level = 1, wet = 0, away = 0, wave = 0;

    bool here = false;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::CriticalSection loading;
    juce::ReferenceCountedArray<Recording> kept;
    std::array<std::atomic<Recording*>, numSounds> sounds {};
};
}
