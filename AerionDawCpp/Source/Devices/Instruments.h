#pragma once
#include "Device.h"
#include "Recordings.h"
#include "../Score/Touch.h"

// Aerion's own instruments: a synth, a sampler and a drum machine.
namespace Devices
{
/** Attack, decay, sustain and release; starts from where it is, so a voice
    that is taken over does not click. */
struct Envelope
{
    enum class Stage { off, attack, decay, sustain, release };
    struct Rates { float attack = 1, decay = 1, sustain = 1, release = 1; };

    static Rates rates (float attackMs, float decayMs, float sustain, float releaseMs, double rate) noexcept
    {
        return { 1000.0f / (juce::jmax (0.5f, attackMs) * (float) rate), onePole (juce::jmax (1.0f, decayMs) * 0.25f, rate),
                 sustain, onePole (juce::jmax (2.0f, releaseMs) * 0.2f, rate) };
    }

    float next (const Rates& r) noexcept
    {
        switch (stage)
        {
            case Stage::attack:   value += r.attack; if (value >= 1.0f) { value = 1.0f; stage = Stage::decay; } break;
            case Stage::decay:
            case Stage::sustain:  value += r.decay * (r.sustain - value); break;
            case Stage::release:  value -= r.release * value; if (value < 1.0e-4f) { value = 0; stage = Stage::off; } break;
            case Stage::off:      break;
        }
        return value;
    }
    void start() noexcept     { stage = Stage::attack; }
    void release() noexcept   { if (stage != Stage::off) stage = Stage::release; }
    void stop() noexcept      { stage = Stage::off; value = 0; }
    bool active() const noexcept   { return stage != Stage::off; }

    Stage stage = Stage::off;
    float value = 0;
};

/** Fast noise that is the same every time a project is rendered. */
struct Noise
{
    float next() noexcept
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return (float) (juce::int32) state * 4.6566129e-10f;
    }
    juce::uint32 state = 0x9E3779B9u;
};

inline float noteHz (float note) noexcept   { return 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f); }

/** Notes, sustain pedal and pitch wheel for instruments with voices. Voice
    needs: note, order, held, pedal, amp (an Envelope). */
template <typename Voice, int kVoices>
struct Voices
{
    template <typename Start>
    void handle (const juce::MidiMessage& m, Start&& start)
    {
        if (m.isNoteOn())
        {
            Voice* pick = nullptr;
            for (auto& v : list) if (v.amp.active() && v.note == m.getNoteNumber()) { pick = &v; break; }
            if (pick == nullptr) for (auto& v : list) if (! v.amp.active()) { pick = &v; break; }
            if (pick == nullptr)   // none free: the oldest released one, else the oldest
            {
                for (auto& v : list) if (! v.held && (pick == nullptr || v.order < pick->order)) pick = &v;
                if (pick == nullptr) for (auto& v : list) if (pick == nullptr || v.order < pick->order) pick = &v;
            }
            begin (*pick, m, start);
        }
        else if (m.isNoteOff())
        {
            for (auto& v : list)
                if (v.held && v.note == m.getNoteNumber()) { v.held = false; if (! pedal) v.amp.release(); }
        }
        else if (m.isSustainPedalOn())    pedal = true;
        else if (m.isSustainPedalOff())   { pedal = false; for (auto& v : list) if (! v.held) v.amp.release(); }
        else if (m.isPitchWheel())        bend = 2.0f * (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isController() && m.getControllerNumber() == 1)   modWheel = (float) m.getControllerValue() / 127.0f;
        else if (m.isAllNotesOff())       { pedal = false; for (auto& v : list) { v.held = false; v.amp.release(); } }
        else if (m.isAllSoundOff())       stop();
    }

    template <typename Start>
    void begin (Voice& v, const juce::MidiMessage& m, Start&& start)
    {
        const bool fresh = ! v.amp.active();
        v.note = m.getNoteNumber(); v.velocity = m.getFloatVelocity(); v.order = ++counter; v.held = true;
        v.amp.start();
        start (v, fresh);
    }

    void stop()
    {
        for (auto& v : list) { v.amp.stop(); v.held = false; }
        pedal = false; bend = modWheel = 0;
    }

    std::array<Voice, (size_t) kVoices> list;
    juce::uint32 counter = 0;
    bool pedal = false;
    float bend = 0, modWheel = 0;
};

/** How the string of one voice is played (Score/Touch.h): slides and bends, the
    fretting hand, harmonics and mutes. Part of the voices of Ravenstring and Grimroot. */
struct Touched
{
    void begin (const Aerion::Touch::Note& t) noexcept   { touch = t; lean = t.pitch; choke = 1; choked = false; high = 0; }

    /** Once per run. Semitones to add to the note. */
    float move (int n, double rate, float time) noexcept
    {
        using namespace Aerion::Touch;
        lean += (1.0f - std::exp ((float) -n / (0.0025f * (float) rate))) * (touch.pitch - lean);
        const float deep = touch.has (wide) ? 0.75f : touch.has (vibrato) ? 0.32f : 0.0f;
        return lean + deep * juce::jlimit (0.0f, 1.0f, (time - 0.08f) * 6.0f) * std::sin (time * 36.0f);
    }
    /** What the hand leaves of the sound, by sample. */
    float gain (float time, double rate) noexcept
    {
        using namespace Aerion::Touch;
        float g = 1.0f;
        if (choked) { choke *= 1.0f - 1.0f / (0.004f * (float) rate); g = choke; }
        if (touch.flags == 0) return g;
        if (touch.has (dead)) g *= std::exp (-time * 45.0f);
        if (touch.has (soft)) g *= juce::jmin (1.0f, time * 250.0f);
        if (touch.has (swell)) { const float r = juce::jmin (1.0f, time * 2.5f); g *= r * std::sqrt (r); }
        return g;
    }
    /** Harmonics: one clear tone, or a squeal over the note. */
    float colour (float x, float hz, double rate) noexcept
    {
        using namespace Aerion::Touch;
        if (! touch.has (pure | squeal)) return x;
        const float open = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (hz * 2.2f, 0.4f * (float) rate) / (float) rate);
        high += open * (x - high);
        return touch.has (pure) ? 1.35f * high : x + 1.2f * (x - high);
    }
    void silence() noexcept   { choked = true; }
    bool gone() const noexcept   { return choked && choke < 0.002f; }

    Aerion::Touch::Note touch;
    float lean = 0, choke = 1, high = 0;
    bool choked = false;
};

/** Takes the messages of Score/Touch.h, and the notes that go on without a new
    sound. True when nothing else is left to do. */
template <typename VoiceList>
bool followTouch (Aerion::Touch::Pending& pending, Aerion::Touch::Note& now, VoiceList& voices, const juce::MidiMessage& m)
{
    using namespace Aerion::Touch;
    if (m.isSysEx())
        return pending.receive (m, [&] (int note, float pitch)
        {
            for (auto& v : voices.list) if (v.held && v.amp.active() && v.note == note) { v.hand.touch.pitch = pitch; return true; }
            return false;
        });
    if (m.isAllNotesOff() || m.isAllSoundOff()) pending.clear();
    if (! m.isNoteOn()) return false;

    now = pending.take (m.getNoteNumber());
    if (now.from < 0) return false;
    decltype (&voices.list[0]) before = nullptr;
    for (auto& v : voices.list)
        if (v.amp.active() && v.note == now.from && ! v.hand.choked && (before == nullptr || v.order > before->order)) before = &v;
    if (before == nullptr || before->amp.value < 0.2f) return false;    // it has died away: this one starts anew
    if (! now.has (carry)) { before->hand.silence(); before->held = false; return false; }

    auto& v = *before;
    v.hand.lean += v.pitch - (float) m.getNoteNumber();
    v.hand.touch = now;
    v.note = m.getNoteNumber();
    v.pitch = (float) v.note;
    v.order = ++voices.counter;
    v.held = true;
    v.amp.start();
    return true;
}

/** The room around an instrument: eight echoes that feed each other. */
struct Space
{
    void prepare (double sampleRate, float decaySeconds, float size)
    {
        static constexpr float kMs[8] = { 21.3f, 26.9f, 31.1f, 37.7f, 43.9f, 51.1f, 58.7f, 67.3f };
        for (int k = 0; k < 8; ++k)
        {
            length[k] = juce::roundToInt (kMs[k] * size * 0.001 * sampleRate);
            keep[k] = std::pow (10.0f, -3.0f * kMs[k] * size * 0.001f / decaySeconds);
            lines[k].prepare (length[k] + 4);
        }
        for (int k = 0; k < 2; ++k) { spread[k] = juce::roundToInt ((k == 0 ? 0.0047 : 0.0031) * sampleRate); smear[k].prepare (spread[k] + 4); }
        soft = onePole (0.035f, sampleRate);
        clear();
    }
    void clear()
    {
        for (auto& l : lines) l.clear();
        for (auto& s : smear) s.clear();
        for (auto& d : dull) d = 0;
    }
    /** Adds the room's answer to `x` to l and r. */
    void process (float x, float& l, float& r) noexcept
    {
        for (int k = 0; k < 2; ++k)
        {
            const float old = smear[k].read (spread[k] - 1), in = x + 0.6f * old;
            smear[k].push (in); x = old - 0.6f * in;
        }
        float e[8], sum = 0;
        for (int k = 0; k < 8; ++k)
        {
            dull[k] += soft * (lines[k].read (length[k] - 1) - dull[k]);
            e[k] = dull[k] * keep[k]; sum += e[k];
        }
        sum *= 0.25f;
        for (int k = 0; k < 8; ++k) lines[k].push (x + e[k] - sum + 1.0e-18f);
        l += 0.35f * (e[0] - e[2] + e[4] - e[6]);
        r += 0.35f * (e[1] - e[3] + e[5] - e[7]);
    }
    DelayLine lines[8], smear[2];
    int length[8] {}, spread[2] {};
    float keep[8] {}, dull[8] {}, soft = 1;
};

//==============================================================================
class Synth final : public Device
{
public:
    static Info describeDevice()   { return { "synth", "Nightspire", "Synth", "Synth", "Two oscillators, unison, filter and LFO", true }; }

    Synth() : Device (describeDevice())
    {
        const juce::StringArray waves { "Saw", "Square", "Triangle", "Sine" };
        section ("Oscillator 1");
        wave1   = &choice ("w1", "Wave 1", waves, 0);
        unison  = &knob ("uni", "Unison", 1, 7, 1, Unit::count);
        detune  = &knob ("det", "Detune", 0, 100, 20, Unit::cents);
        section ("Oscillator 2");
        wave2   = &choice ("w2", "Wave 2", waves, 0);
        pitch2  = &knob ("p2", "Pitch 2", -24, 24, 0, Unit::semitones);
        fine2   = &knob ("f2", "Fine 2", -50, 50, 6, Unit::cents);
        level2  = &knob ("l2", "Level 2", 0, 100, 50, Unit::percent);
        section ("Mix");
        sub     = &knob ("sub", "Sub", 0, 100, 0, Unit::percent);
        noise   = &knob ("noise", "Noise", 0, 100, 0, Unit::percent);
        section ("Filter");
        filter  = &choice ("ft", "Filter", { "Low 12", "Low 24", "Band", "High" }, 1);
        cutoff  = &knob ("cut", "Cutoff", 20, 20000, 6000, Unit::Hz, 900);
        reso    = &knob ("res", "Resonance", 0, 100, 15, Unit::percent);
        envAmt  = &knob ("env", "Envelope", -100, 100, 30, Unit::percent);
        track   = &knob ("key", "Key Track", 0, 100, 30, Unit::percent);
        section ("Filter Envelope");
        fa = &knob ("fa", "F Attack", 0.5f, 5000, 1, Unit::ms, 200);    fd = &knob ("fd", "F Decay", 5, 8000, 400, Unit::ms, 500);
        fs = &knob ("fs", "F Sustain", 0, 100, 30, Unit::percent);     fr = &knob ("fr", "F Release", 5, 8000, 300, Unit::ms, 500);
        section ("Amp Envelope");
        aa = &knob ("aa", "Attack", 0.5f, 5000, 2, Unit::ms, 200);      ad = &knob ("ad", "Decay", 5, 8000, 500, Unit::ms, 500);
        as = &knob ("as", "Sustain", 0, 100, 80, Unit::percent);       ar = &knob ("ar", "Release", 5, 8000, 200, Unit::ms, 500);
        section ("LFO");
        lfoRate  = &knob ("lr", "LFO Rate", 0.05f, 20, 5, Unit::slowHz, 3);
        lfoPitch = &knob ("lp", "To Pitch", 0, 100, 0, Unit::cents);
        lfoCut   = &knob ("lc", "To Filter", 0, 100, 0, Unit::percent);
        section ("Effects");
        drive    = &knob ("drv", "Drive", 0, 100, 10, Unit::percent);
        chorus   = &knob ("cho", "Chorus", 0, 100, 0, Unit::percent);
        delay    = &knob ("dly", "Delay", 0, 100, 0, Unit::percent);
        reverb   = &knob ("rev", "Reverb", 0, 100, 8, Unit::percent);
        section ("Voice");
        glideMs  = &knob ("gl", "Glide", 0, 1000, 0, Unit::ms, 150);
        mono     = &toggle ("mono", "Mono", false);
        gain     = &knob ("gain", "Gain", -36, 12, -6, Unit::dB);

        presets = {
            { "Sub Bass",     { { "w1", 3 }, { "l2", 0 }, { "sub", 60 }, { "cut", 400 }, { "env", 0 }, { "as", 100 }, { "ar", 90 }, { "mono", 1 }, { "gl", 40 }, { "gain", -4 }, { "rev", 0 } } },
            { "Reese Bass",   { { "det", 30 }, { "uni", 3 }, { "f2", 18 }, { "l2", 100 }, { "cut", 700 }, { "res", 20 }, { "env", 10 }, { "sub", 40 }, { "mono", 1 }, { "gl", 60 }, { "drv", 35 }, { "rev", 0 } } },
            { "Acid",         { { "w1", 0 }, { "l2", 0 }, { "cut", 350 }, { "res", 78 }, { "env", 55 }, { "fd", 220 }, { "fs", 0 }, { "mono", 1 }, { "gl", 45 }, { "drv", 60 }, { "dly", 18 } } },
            { "Super Saw",    { { "uni", 7 }, { "det", 32 }, { "p2", 12 }, { "l2", 45 }, { "cut", 11000 }, { "ar", 350 }, { "gain", -9 }, { "cho", 25 }, { "dly", 15 }, { "rev", 25 } } },
            { "Warm Pad",     { { "uni", 3 }, { "det", 18 }, { "l2", 80 }, { "cut", 1400 }, { "env", 20 }, { "fa", 900 }, { "fs", 60 }, { "aa", 700 }, { "as", 90 }, { "ar", 1500 }, { "lc", 12 }, { "lr", 0.3f }, { "gain", -8 }, { "cho", 45 }, { "rev", 45 } } },
            { "Pluck",        { { "w1", 1 }, { "cut", 700 }, { "env", 60 }, { "fd", 180 }, { "fs", 0 }, { "ad", 350 }, { "as", 0 }, { "ar", 250 }, { "dly", 28 }, { "rev", 22 } } },
            { "Soft Keys",    { { "w1", 2 }, { "w2", 3 }, { "p2", 12 }, { "l2", 35 }, { "cut", 3000 }, { "ad", 1600 }, { "as", 25 }, { "ar", 350 }, { "cho", 40 }, { "rev", 20 } } },
            { "Rock Organ",   { { "w1", 3 }, { "w2", 3 }, { "p2", 12 }, { "l2", 80 }, { "sub", 60 }, { "cut", 9000 }, { "env", 0 }, { "as", 100 }, { "ar", 60 }, { "lp", 6 }, { "lr", 6 }, { "gain", -8 }, { "drv", 45 }, { "cho", 55 }, { "rev", 18 } } },
            { "Dark Strings", { { "uni", 5 }, { "det", 14 }, { "p2", -12 }, { "l2", 60 }, { "cut", 1900 }, { "env", 12 }, { "aa", 260 }, { "as", 95 }, { "ar", 900 }, { "gain", -9 }, { "cho", 40 }, { "rev", 40 } } },
            { "Horror Choir", { { "w1", 2 }, { "uni", 5 }, { "det", 26 }, { "p2", 7 }, { "l2", 25 }, { "noise", 10 }, { "ft", 2 }, { "cut", 1100 }, { "res", 20 }, { "env", 0 }, { "aa", 500 }, { "as", 100 }, { "ar", 1800 }, { "lp", 9 }, { "lr", 4.5f }, { "cho", 50 }, { "rev", 60 } } },
            { "Breakdown Sub Drop", { { "w1", 3 }, { "l2", 0 }, { "sub", 90 }, { "cut", 260 }, { "env", 0 }, { "ad", 3500 }, { "as", 0 }, { "ar", 900 }, { "gain", -2 } } },
            { "Bass Under Guitars", { { "w1", 0 }, { "w2", 1 }, { "p2", -12 }, { "l2", 70 }, { "cut", 950 }, { "res", 10 }, { "env", 25 }, { "fd", 250 }, { "as", 90 }, { "ar", 90 }, { "mono", 1 }, { "gain", -5 } } },
            { "Lead",         { { "w1", 1 }, { "l2", 70 }, { "uni", 2 }, { "det", 10 }, { "cut", 5000 }, { "res", 25 }, { "lp", 12 }, { "mono", 1 }, { "gl", 70 }, { "drv", 30 }, { "dly", 25 }, { "rev", 15 } } } };
    }
    double getTailLengthSeconds() const override   { return 0.002 * ar->get() + 0.05 + (reverb->get() > 0 ? 2.5 : 0.0) + (delay->get() > 0 ? 3.0 : 0.0); }

private:
    static constexpr int kMaxUnison = 7;
    struct Voice
    {
        int note = 60; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp, mod;
        float pitch = 60, drift = 0, wander = 0;
        float phase1[kMaxUnison] {}, phase2 = 0, phaseSub = 0;
        Svf a[2], b[2];
    };

    /** Smooths a waveform's jump over two samples, against aliasing. */
    static float blep (float t, float dt) noexcept
    {
        if (t < dt)          { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt)   { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }

    static float oscillator (int wave, float& phase, float dt) noexcept
    {
        phase += dt; if (phase >= 1.0f) phase -= 1.0f;
        switch (wave)
        {
            case 0:  return 2.0f * phase - 1.0f - blep (phase, dt);
            case 1:  { float half = phase + 0.5f; if (half >= 1) half -= 1;
                       return ((phase < 0.5f ? 1.0f : -1.0f) + blep (phase, dt) - blep (half, dt)) * 0.8f; }
            case 2:  return 4.0f * std::abs (phase - 0.5f) - 1.0f;
            default: return std::sin (phase * juce::MathConstants<float>::twoPi);
        }
    }

    void prepare() override
    {
        space.prepare (rate, 2.2f, 1.25f);
        for (int c = 0; c < 2; ++c) { thick[c].prepare ((int) (0.04 * rate)); echo[c].prepare ((int) (2.1 * rate)); }
    }
    void clear() override
    {
        space.clear(); swirl = 0;
        for (int c = 0; c < 2; ++c) { thick[c].clear(); echo[c].clear(); dark[c] = 0; }
        voices.stop(); stack.clear(); lfoPhase = 0; level = dbToGain (gain->get());
        for (auto& v : voices.list) { v.mod.stop(); for (int c = 0; c < 2; ++c) { v.a[c].reset(); v.b[c].reset(); } }
        source = {};
    }

    void begin (Voice& v, bool fresh)
    {
        v.mod.start();
        if (fresh)
        {
            v.mod.value = 0;
            v.pitch = glideMs->get() > 0.5f && lastNote >= 0 ? (float) lastNote : (float) v.note;
            for (int i = 0; i < kMaxUnison; ++i) v.phase1[i] = 0.5f + 0.5f * source.next();
            v.phase1[0] = 0; v.phase2 = 0.25f; v.phaseSub = 0;
            for (int c = 0; c < 2; ++c) { v.a[c].reset(); v.b[c].reset(); }
        }
        lastNote = v.note;
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        auto start = [this] (Voice& v, bool fresh) { begin (v, fresh); };
        if (! mono->get() || ! (m.isNoteOn() || m.isNoteOff()))
        {
            if (m.isAllNotesOff() || m.isAllSoundOff() || ! mono->get()) stack.clear();
            voices.handle (m, start);
            return;
        }

        // One voice: the last key still down plays, without a new attack.
        auto& v = voices.list[0];
        stack.remove (m.getNoteNumber());
        if (m.isNoteOn())
        {
            stack.add (m.getNoteNumber());
            for (size_t i = 1; i < voices.list.size(); ++i) { voices.list[i].held = false; voices.list[i].amp.release(); }
            if (stack.size() > 1 && v.amp.active() && v.held) { v.note = m.getNoteNumber(); lastNote = v.note; }
            else                                              voices.begin (v, m, start);
        }
        else if (! stack.isEmpty())   { v.note = lastNote = stack.last(); }
        else                          { v.held = false; if (! voices.pedal) v.amp.release(); }
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (level, dbToGain (gain->get()), n);
        lfoPhase += (float) (lfoRate->get() * n / rate); lfoPhase -= std::floor (lfoPhase);
        const float lfo = std::sin (lfoPhase * juce::MathConstants<float>::twoPi);
        const float vibrato = lfo * (lfoPitch->get() + 40.0f * voices.modWheel) * 0.01f;
        const auto ampRates = Envelope::rates (aa->get(), ad->get(), as->get() * 0.01f, ar->get(), rate);
        const auto modRates = Envelope::rates (fa->get(), fd->get(), fs->get() * 0.01f, fr->get(), rate);
        const int count = juce::jlimit (1, kMaxUnison, juce::roundToInt (unison->get()));
        const float spreadNorm = 0.55f / std::sqrt ((float) count);
        const float two = level2->get() * 0.01f, low = sub->get() * 0.01f, hiss = noise->get() * 0.01f * 0.5f;
        const float slide = glideMs->get() > 0.5f ? 1.0f - std::pow (1.0f - onePole (glideMs->get() * 0.33f, rate), (float) n) : 1.0f;
        const int w1 = wave1->getIndex(), w2 = wave2->getIndex(), kind = filter->getIndex();
        const float resonance = reso->get() * 0.01f;
        const float push = drive->get() < 0.5f ? 1.0f : 1.0f + 0.06f * drive->get(), back = 1.0f / std::pow (push, 0.7f);
        const double q = kind == 1 ? 0.6 + 5.0 * resonance * resonance : 0.6 + 11.0 * resonance * resonance;

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            v.pitch += slide * ((float) v.note - v.pitch);
            // Analogue oscillators are never quite still.
            v.wander += 0.002f * (float) n * (source.next() - 0.02f * v.wander); v.drift += 0.01f * (v.wander - v.drift);
            const float pitch = v.pitch + voices.bend + vibrato + juce::jlimit (-0.018f, 0.018f, 0.015f * v.drift);

            float dt[kMaxUnison], gl[kMaxUnison], gr[kMaxUnison];
            for (int u = 0; u < count; ++u)
            {
                const float place = count == 1 ? 0.0f : 2.0f * (float) u / (float) (count - 1) - 1.0f;
                dt[u] = juce::jmin (0.45f, noteHz (pitch + place * detune->get() * 0.01f) / (float) rate);
                gl[u] = spreadNorm * std::sqrt (1.0f - 0.7f * place);
                gr[u] = spreadNorm * std::sqrt (1.0f + 0.7f * place);
            }
            const float dt2 = juce::jmin (0.45f, noteHz (pitch + pitch2->get() + fine2->get() * 0.01f) / (float) rate);
            const float dtSub = juce::jmin (0.45f, noteHz (pitch - 12.0f) / (float) rate);

            const float octaves = envAmt->get() * 0.01f * 7.0f * v.mod.value + track->get() * 0.01f * (pitch - 60.0f) / 12.0f
                                  + lfoCut->get() * 0.01f * 3.0f * lfo;
            const auto c = Svf::Coefficients::make (kind <= 1 ? Svf::Type::lowPass : kind == 2 ? Svf::Type::bandPass : Svf::Type::highPass,
                                                    rate, juce::jlimit (20.0, 20000.0, (double) cutoff->get() * std::pow (2.0, (double) octaves)), q);
            const float loud = level * (0.3f + 0.7f * v.velocity);

            for (int i = 0; i < n; ++i)
            {
                float a = 0, b = 0;
                for (int u = 0; u < count; ++u)
                {
                    const float x = oscillator (w1, v.phase1[u], dt[u]);
                    a += x * gl[u]; b += x * gr[u];
                }
                float centre = 0;
                if (two > 0)  centre += 0.5f * two * oscillator (w2, v.phase2, dt2);
                if (low > 0)  centre += 0.6f * low * oscillator (3, v.phaseSub, dtSub);
                if (hiss > 0) centre += hiss * source.next();
                a += centre; b += centre;
                if (push > 1.0f) { a = soften (a * push) * back; b = soften (b * push) * back; }
                a = v.a[0].process (a, c); b = v.a[1].process (b, c);
                if (kind == 1) { a = v.b[0].process (a, c); b = v.b[1].process (b, c); }
                v.mod.next (modRates);
                const float g = loud * v.amp.next (ampRates);
                l[i] += a * g; r[i] += b * g;
            }
        }
        effects (l, r, n);
    }

    /** Close to tanh, and much faster. */
    static float soften (float x) noexcept
    {
        x = juce::jlimit (-3.0f, 3.0f, x);
        return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
    }

    void effects (float* l, float* r, int n) noexcept
    {
        const float wide = chorus->get() * 0.007f, repeat = delay->get() * 0.01f, wet = reverb->get() * 0.01f;
        const float beat = juce::jlimit (0.05f, 2.0f, (float) (0.75 * 60.0 / juce::jmax (30.0, songBpm))) * (float) rate;   // dotted eighths
        for (int i = 0; i < n; ++i)
        {
            float a = l[i], b = r[i];
            thick[0].push (a); thick[1].push (b);
            if (wide > 0)
            {
                swirl += (float) (0.6 / rate); if (swirl >= 1) swirl -= 1;
                const float s = std::sin (swirl * juce::MathConstants<float>::twoPi), t = 0.001f * (float) rate;
                const float x = thick[0].read ((11.0f + 3.5f * s) * t), y = thick[1].read ((14.0f - 3.5f * s) * t);
                a += wide * (x - 0.3f * y); b += wide * (y - 0.3f * x);
            }
            // Left and right take turns, a little darker every time.
            const float el = echo[0].read (beat), er = echo[1].read (beat);
            dark[0] += 0.35f * (er - dark[0]); dark[1] += 0.35f * (el - dark[1]);
            echo[0].push (0.5f * (a + b) * (repeat > 0 ? 1.0f : 0.0f) + 0.42f * dark[0]); echo[1].push (0.55f * dark[1]);
            a += repeat * el; b += repeat * er * 1.4f;
            if (wet > 0 || spaceLeft > 0)
            {
                float x = 0, y = 0;
                space.process (0.5f * (a + b), x, y);
                a += wet * 1.3f * x; b += wet * 1.3f * y;
            }
            l[i] = a; r[i] = b;
        }
        spaceLeft = wet > 0 ? (int) rate * 3 : juce::jmax (0, spaceLeft - n);
    }

    Space space;
    DelayLine thick[2], echo[2];
    float dark[2] {}, swirl = 0;
    int spaceLeft = 0;
    juce::AudioParameterFloat *drive, *chorus, *delay, *reverb;
    juce::AudioParameterChoice *wave1, *wave2, *filter;
    juce::AudioParameterFloat *unison, *detune, *pitch2, *fine2, *level2, *sub, *noise, *cutoff, *reso, *envAmt, *track,
                              *fa, *fd, *fs, *fr, *aa, *ad, *as, *ar, *lfoRate, *lfoPitch, *lfoCut, *glideMs, *gain;
    juce::AudioParameterBool* mono;
    Voices<Voice, 16> voices;
    /** Keys that are down, oldest first. Fixed size: used on the audio thread. */
    struct Keys
    {
        void clear() noexcept             { count = 0; }
        bool isEmpty() const noexcept     { return count == 0; }
        int  size() const noexcept        { return count; }
        int  last() const noexcept        { return notes[(size_t) count - 1]; }
        void remove (int note) noexcept
        {
            int kept = 0;
            for (int i = 0; i < count; ++i) if (notes[(size_t) i] != note) notes[(size_t) kept++] = notes[(size_t) i];
            count = kept;
        }
        void add (int note) noexcept      { remove (note); notes[(size_t) count++] = note; }   // at most 128 different notes
        std::array<int, 128> notes {};
        int count = 0;
    } stack;
    Noise source;
    int lastNote = -1;
    float lfoPhase = 0, level = 1;
};

//==============================================================================
struct Sample : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Sample>;
    juce::AudioBuffer<float> audio;   // stereo, two spare samples at the end
    int length = 0;
    double rate = 44100;

    /** Null if the file cannot be read. */
    static Ptr read (const juce::File& f, double maxSeconds)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
            return {};

        Ptr s = new Sample();
        s->rate = reader->sampleRate;
        s->length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * maxSeconds));
        s->audio.setSize (2, s->length + 2);
        s->audio.clear();
        reader->read (&s->audio, 0, s->length, 0, true, true);
        if (reader->numChannels == 1)
            s->audio.copyFrom (1, 0, s->audio, 0, 0, s->length);
        return s;
    }

    static float hermite (const float* d, int i, int length, float t) noexcept
    {
        const float y0 = d[juce::jmax (0, i - 1)], y1 = d[i], y2 = d[juce::jmin (length, i + 1)], y3 = d[juce::jmin (length, i + 2)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
};

/** A sound the user loads while the audio runs. */
struct SampleSlot
{
    juce::File file;
    Sample::Ptr loaded;    // message thread
    Sample::Ptr playing;   // audio thread

    /** Message thread. An empty file empties the slot. The sound playing now
        stays until the new one is ready. */
    bool load (const juce::File& f, double maxSeconds)
    {
        Sample::Ptr s;
        if (f != juce::File() && (s = Sample::read (f, maxSeconds)) == nullptr)
            return false;
        file = f;
        use (s);
        return true;
    }

    /** From a project: a file that is gone is kept by name and shown as missing. */
    void restore (const juce::String& path, double maxSeconds)
    {
        if (path == file.getFullPathName() && (loaded != nullptr || path.isEmpty()))
            return;
        const auto f = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
        if (! load (f, maxSeconds)) { file = f; use (nullptr); }
    }

    /** Audio thread: true when a new sound has just come in. */
    bool takeNew()
    {
        const juce::SpinLock::ScopedTryLockType lock (swap);
        if (! lock.isLocked() || ! changed) return false;
        playing = next;   // `retired` still holds the old one
        changed = false;
        return true;
    }

private:
    void use (Sample::Ptr s)
    {
        // The audio thread must never free a sample: ones it may still hold
        // are kept here until nobody else does.
        if (s != nullptr) retired.add (s);
        loaded = s;
        {
            const juce::SpinLock::ScopedLockType lock (swap);
            std::swap (next, s);
            changed = true;
        }
        s = nullptr;
        for (int i = retired.size(); --i >= 0;)
            if (retired.getObjectPointer (i)->getReferenceCount() == 1)
                retired.remove (i);
    }

    Sample::Ptr next;
    juce::ReferenceCountedArray<Sample> retired;
    juce::SpinLock swap;
    bool changed = false;
};

//==============================================================================
class Sampler final : public Device
{
public:
    static Info describeDevice()   { return { "sampler", "Shardkeeper", "Sampler", "Sampler", "Drop in any sound and play it on the keys", true }; }

    Sampler() : Device (describeDevice())
    {
        section ("Sample");
        root    = &knob ("root", "Root Note", 0, 127, 60, Unit::note);
        tune    = &knob ("tune", "Tune", -100, 100, 0, Unit::cents);
        start   = &knob ("start", "Start", 0, 100, 0, Unit::percent);
        finish  = &knob ("end", "End", 0, 100, 100, Unit::percent);
        section ("Play");
        loop    = &toggle ("loop", "Loop", false);
        oneShot = &toggle ("shot", "One Shot", false);
        reverse = &toggle ("rev", "Reverse", false);
        section ("Envelope");
        attack  = &knob ("a", "Attack", 0.5f, 5000, 1, Unit::ms, 200);   decay   = &knob ("d", "Decay", 5, 8000, 500, Unit::ms, 500);
        sustain = &knob ("s", "Sustain", 0, 100, 100, Unit::percent);   release = &knob ("r", "Release", 5, 8000, 120, Unit::ms, 500);
        section ("Output");
        cutoff  = &knob ("cut", "Cutoff", 40, 20000, 20000, Unit::Hz, 1500);
        gain    = &knob ("gain", "Gain", -36, 12, -3, Unit::dB);
        presets = { { "One Shot", { { "shot", 1 } } }, { "Breakdown Drop (reversed)", { { "shot", 1 }, { "rev", 1 } } }, { "Looped Pad", { { "loop", 1 }, { "a", 400 }, { "r", 1200 } } } };
    }
    double getTailLengthSeconds() const override   { return 0.002 * release->get() + 0.05; }

    int getNumMediaSlots() const override               { return 1; }
    juce::File getMediaFile (int = 0) const override    { return slot.file; }
    bool setMediaFile (const juce::File& f, int = 0) override
    {
        if (f == juce::File() || ! slot.load (f, kMaxSeconds)) return false;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        return true;
    }

    /** What is loaded now, for the waveform (message thread). */
    Sample::Ptr getSample() const              { return slot.loaded; }
    static constexpr double kMaxSeconds = 600;

    /** The parts of the sample that play, 0 to 1. */
    std::pair<float, float> getRange() const
    {
        const float a = start->get() * 0.01f, b = finish->get() * 0.01f;
        return { juce::jmin (a, b), juce::jmax (a, b) };
    }

private:
    struct Voice
    {
        int note = 60; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp;
        double position = 0;
        Svf filter[2];
    };

    void saveExtra (juce::XmlElement& xml) const override
    {
        if (slot.file != juce::File()) xml.setAttribute ("file", slot.file.getFullPathName());
    }
    void loadExtra (const juce::XmlElement& xml) override   { slot.restore (xml.getStringAttribute ("file"), kMaxSeconds); }

    void clear() override
    {
        voices.stop(); level = dbToGain (gain->get());
        for (auto& v : voices.list) { v.filter[0].reset(); v.filter[1].reset(); }
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        takeNew();
        if (oneShot->get() && m.isNoteOff())
            return;
        voices.handle (m, [this] (Voice& v, bool)
        {
            const auto [a, b] = getRange();
            v.position = slot.playing == nullptr ? 0.0 : (double) (reverse->get() ? b : a) * (slot.playing->length - 1);
            v.amp.value = 0;
            v.filter[0].reset(); v.filter[1].reset();
        });
    }

    void takeNew()
    {
        if (slot.takeNew())
            for (auto& v : voices.list) { v.amp.stop(); v.held = false; }
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        takeNew();
        glide (level, dbToGain (gain->get()), n);
        const auto* playing = slot.playing.get();
        if (playing == nullptr) return;

        const auto rates = Envelope::rates (attack->get(), decay->get(), sustain->get() * 0.01f, release->get(), rate);
        const auto [a, b] = getRange();
        const double from = (double) a * (playing->length - 1), to = (double) b * (playing->length - 1), span = to - from;
        const bool back = reverse->get(), round = loop->get() && span > 32;
        const bool filtered = cutoff->get() < 19900.0f;
        const auto c = Svf::Coefficients::make (Svf::Type::lowPass, rate, cutoff->get(), 0.7071);
        const float* dl = playing->audio.getReadPointer (0);
        const float* dr = playing->audio.getReadPointer (1);
        const double edge = juce::jmin (0.002 * playing->rate, span * 0.5);   // fades the cut ends, so they do not click

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            const double step = playing->rate / rate * std::pow (2.0, ((double) v.note - std::round (root->get()) + tune->get() * 0.01 + voices.bend) / 12.0) * (back ? -1.0 : 1.0);
            const float loud = level * (0.2f + 0.8f * v.velocity);
            for (int i = 0; i < n; ++i)
            {
                if (v.position < from || v.position > to)
                {
                    if (! round) { v.amp.stop(); v.held = false; break; }
                    v.position = back ? to - std::fmod (juce::jmax (0.0, from - v.position), span) : from + std::fmod (juce::jmax (0.0, v.position - to), span);
                }
                const int at = (int) v.position;
                const float t = (float) (v.position - at);
                float x = Sample::hermite (dl, at, playing->length, t), y = Sample::hermite (dr, at, playing->length, t);
                if (filtered) { x = v.filter[0].process (x, c); y = v.filter[1].process (y, c); }
                float g = loud * v.amp.next (rates);
                if (! round)
                    if (const double left = back ? v.position - from : to - v.position; left < edge)
                        g *= (float) (left / juce::jmax (1.0, edge));
                l[i] += x * g; r[i] += y * g;
                v.position += step;
                if (! v.amp.active()) break;
            }
        }
    }

    juce::AudioParameterFloat *root, *tune, *start, *finish, *attack, *decay, *sustain, *release, *cutoff, *gain;
    juce::AudioParameterBool *loop, *oneShot, *reverse;
    SampleSlot slot;
    Voices<Voice, 24> voices;
    float level = 1;
};

//==============================================================================
/** Drums on the General MIDI notes: recorded kits, a calculated electronic one,
    or your own sounds. */
/** Keeps two channels under a ceiling without distorting them: it sees a peak coming and
    turns it down in time. Loud peaks still come out a little louder than less loud ones. */
class PeakGuard
{
public:
    static int windowFor (double rate)   { return juce::jmax (8, (int) (0.0013 * rate)); }   // how much later the sound comes out
    void prepare (double rate, float top, float releaseMs)
    {
        ceiling = top; release = onePole (releaseMs, rate);
        gains.resize ((size_t) windowFor (rate)); left.resize (gains.size()); right.resize (gains.size());
        clear();
    }
    void clear()
    {
        std::fill (gains.begin(), gains.end(), 1.0f); std::fill (left.begin(), left.end(), 0.0f); std::fill (right.begin(), right.end(), 0.0f);
        sum = (double) gains.size(); at = 0; hold = 0; held = 1;
    }
    void process (float* l, float* r, int n) noexcept
    {
        const int size = (int) gains.size(); const float knee = 0.5f * ceiling;
        for (int i = 0; i < n; ++i)
        {
            const float peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            const float need = peak > knee ? (knee + (ceiling - knee) * (1.0f - std::exp ((knee - peak) / (ceiling - knee)))) / peak : 1.0f;
            if (need <= held)    { held = need; hold = size; }
            else if (hold > 0)   --hold;
            else                 held += release * (need - held);
            // The mean of a whole window: the gain has arrived when the peak does.
            auto& g = gains[(size_t) at]; sum += (double) held - (double) g; g = held;
            const float x = std::exchange (left[(size_t) at], l[i]), y = std::exchange (right[(size_t) at], r[i]), now = (float) (sum / size);
            l[i] = x * now; r[i] = y * now;
            if (++at == size) at = 0;
        }
    }
private:
    std::vector<float> gains, left, right;
    double sum = 1; float ceiling = 1, release = 0, held = 1; int at = 0, hold = 0;
};

class Drums final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "drums", "Thunderhide", "Drums", "Drums", "Recorded rock and metal kits, an electronic one, and your own sounds", true }; }

    enum Piece { kick, snare, clap, closedHat, openHat, lowTom, highTom, crash, ride, china,
                 midTom, rideBell, sideStick, footHat, rimshot,
                 kick2, sideSnare, floorTom, smallTom, looseHat, crash2, stack, sizzleRide, sizzleCrash, rideEdge,
                 warLow, warMid, warHigh, warRim, thunder, numPieces };   // the order is saved in projects
    enum Kit { rock, metal, electronic };
    static constexpr const char* kNames[numPieces] = { "Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Low Tom", "High Tom", "Crash", "Ride", "China",
                                                        "Mid Tom", "Ride Bell", "Side Stick", "Foot Hat", "Rimshot",
                                                        "Kick 2", "Side Snare", "Floor Tom", "Small Tom", "Loose Hat", "Crash 2", "Stack", "Sizzle Ride", "Sizzle Crash", "Ride Edge",
                                                        "War Low", "War Mid", "War High", "War Rim", "Thunder" };
    static constexpr int kNotes[numPieces] = { 36, 38, 39, 42, 46, 45, 50, 49, 51, 52, 47, 53, 37, 44, 40, 35, 63, 41, 60, 61, 57, 55, 59, 58, 62, 24, 26, 28, 29, 31 };
    static bool isMetal (int p)   { return p == closedHat || p == openHat || p == footHat || p == crash || p == ride || p == rideBell || p == china
                                             || p == looseHat || p == crash2 || p == stack || p == sizzleRide || p == sizzleCrash || p == rideEdge; }
    static bool isKick (int p)    { return p == kick || p == kick2; }
    /** Many drums struck as one, by several drummers. */
    static bool isWar (int p)     { return p >= warLow && p <= thunder; }
    static bool isTom (int p)     { return p == lowTom || p == midTom || p == highTom || p == floorTom || p == smallTom; }
    /** The piece it is calculated like, and is at the same stand as. */
    static int kinOf (int p)
    {
        switch (p)
        {
            case kick2: return kick;
            case sideSnare: case sideStick: case rimshot: case warRim: return snare;
            case floorTom: return lowTom;
            case smallTom: case midTom: return highTom;
            case warLow: case warMid: case warHigh: case thunder: return lowTom;
            case looseHat: return openHat;
            case footHat: return closedHat;
            case crash2: case sizzleCrash: return crash;
            case stack: return china;
            case sizzleRide: case rideEdge: case rideBell: return ride;
            default: return p;
        }
    }

    Drums() : Device (describeDevice())
    {
        section ("Kit");
        kit  = &choice ("kit", "Kit", { "Rock", "Metal", "Electronic" }, 0);
        kickModel   = &choice ("mk", "Kick Drum", { "Kit's own", "24 in, felt", "24 in, open", "20 in, tight", "20 in, rattling" }, 0);
        snareModel  = &choice ("ms", "Snare Drum", { "Kit's own", "14 in, rock", "13 in, metal", "14 in, bright", "22 in, huge" }, 0);
        tomModel    = &choice ("mt", "Toms", { "Kit's own", "Open", "Tight" }, 0);
        cymbalModel = &choice ("mc", "Cymbals", { "Kit's own", "Rock", "Metal" }, 0);
        closeMics = &knob ("close", "Close Mics", -36, 6, 0, Unit::dB, -8);
        overheads = &knob ("over", "Overheads", -36, 6, 0, Unit::dB, -8);
        room  = &knob ("room", "Room", 0, 100, 25, Unit::percent);
        roomSize = &knob ("size", "Room Size", 0, 100, 35, Unit::percent);
        attack = &knob ("attack", "Attack", 0, 100, 45, Unit::percent);
        punch = &knob ("punch", "Punch", 0, 100, 30, Unit::percent);
        bright = &knob ("bright", "Brightness", -12, 12, 0, Unit::dB);
        snareBite  = &knob ("sbite", "Snare Bite", 0, 100, 0, Unit::percent);
        cymbalBite = &knob ("cbite", "Cymbal Bite", 0, 100, 0, Unit::percent);
        dynamics   = &knob ("dyn", "Dynamics", 0, 200, 100, Unit::percent);
        hardness   = &knob ("hard", "Hit Hardness", 0, 100, 0, Unit::percent);
        section ("War Drums");
        warToms    = &knob ("wlay", "Tom Layers", 0, 100, 0, Unit::percent);
        warDepth   = &knob ("wdep", "War Depth", 0, 100, 50, Unit::percent);
        warPlayers = &knob ("wply", "Drummers", 0, 100, 50, Unit::percent);
        for (int i = 0; i < numPieces; ++i)
        {
            const juce::String id ("d" + juce::String (i)), name (kNames[i]);
            section (name);
            level[i] = &knob ((id + "l").toRawUTF8(), (name + " Level").toRawUTF8(), -36, 6, 0, Unit::dB, -8);
            tune[i]  = &knob ((id + "t").toRawUTF8(), (name + " Tune").toRawUTF8(), -12, 12, 0, Unit::semitones);
            decay[i] = &knob ((id + "d").toRawUTF8(), (name + " Length").toRawUTF8(), 10, 400, 100, Unit::percent, 100);
        }
        section ("Output");
        drive = &knob ("drive", "Drive", 0, 24, 2, Unit::dB);
        gain  = &knob ("gain", "Gain", -36, 12, -3, Unit::dB);
        view  = &choice ("view", "Stereo View", { "Drummer", "Audience" }, 0);
        presets = { { "Arena Rock",  { { "room", 60 }, { "d0d", 130 }, { "d1d", 140 }, { "d1t", -1 }, { "d5d", 130 }, { "d6d", 130 }, { "d10d", 130 }, { "over", 1 }, { "punch", 45 }, { "drive", 4 } } },
                    { "Jazz Club", { { "room", 45 }, { "close", -7 }, { "over", 3 }, { "punch", 0 }, { "drive", 0 }, { "d0t", 2 }, { "d1t", 2 } } },
                    { "Dry Garage",  { { "room", 8 }, { "d1t", 2 }, { "d1d", 70 }, { "d0d", 70 }, { "punch", 60 }, { "drive", 8 } } },
                    { "Metal",       { { "kit", 1 }, { "room", 18 }, { "punch", 45 }, { "drive", 4 } } },
                    { "Metalcore",   { { "kit", 1 }, { "room", 30 }, { "d1t", 2 }, { "d1d", 120 }, { "d0d", 80 }, { "d9l", 3 }, { "punch", 65 }, { "drive", 7 }, { "gain", -4 } } },
                    { "Blast Beats", { { "kit", 1 }, { "room", 12 }, { "d0d", 55 }, { "d0t", 1 }, { "d1d", 65 }, { "d1t", 3 }, { "drive", 6 } } },
                    { "Sludge / Doom", { { "kit", 0 }, { "room", 55 }, { "d0t", -3 }, { "d10t", -4 }, { "d0d", 160 }, { "d1t", -4 }, { "d1d", 150 }, { "d5t", -4 }, { "d6t", -4 }, { "drive", 12 }, { "gain", -6 } } },
                    { "Electronic",  { { "kit", 2 }, { "room", 0 } } },
                    { "Long 808",    { { "kit", 2 }, { "room", 0 }, { "d0d", 400 }, { "d0t", -3 }, { "d1d", 80 }, { "drive", 8 } } },
                    { "Tight House", { { "kit", 2 }, { "room", 0 }, { "d0d", 70 }, { "d0t", 1 }, { "d3d", 80 }, { "d4d", 70 }, { "drive", 5 } } },
                    { "Stadium Lights", { { "room", 70 }, { "size", 90 }, { "attack", 65 }, { "punch", 55 }, { "bright", 2 }, { "d1d", 150 }, { "d1t", -1 }, { "drive", 5 }, { "gain", -4 } } },
                    { "Polished Steel", { { "kit", 1 }, { "room", 22 }, { "size", 45 }, { "attack", 85 }, { "punch", 60 }, { "bright", 3 }, { "over", -2 }, { "d0d", 75 }, { "drive", 6 }, { "gain", -4 } } },
                    { "Crushed Room",   { { "room", 85 }, { "size", 55 }, { "close", -4 }, { "attack", 30 }, { "punch", 100 }, { "drive", 12 }, { "gain", -7 } } },
                    { "Tight and Snappy", { { "room", 10 }, { "size", 10 }, { "attack", 75 }, { "punch", 40 }, { "bright", 2 }, { "d0d", 65 }, { "d1d", 65 }, { "d1t", 1 }, { "d5d", 65 }, { "d6d", 65 }, { "d10d", 65 }, { "drive", 4 } } },
                    // Snare, cymbals and the way the drummer hits, all forward.
                    { "Snare Cannon",   { { "ms", 3 }, { "sbite", 85 }, { "hard", 60 }, { "attack", 80 }, { "d1l", 2 }, { "d1d", 150 }, { "d1t", -1 }, { "room", 50 }, { "size", 50 }, { "punch", 60 }, { "drive", 6 }, { "gain", -3 } } },
                    { "Broken Glass",   { { "cbite", 90 }, { "sbite", 40 }, { "hard", 50 }, { "attack", 70 }, { "over", 2 }, { "bright", 2 }, { "d9l", 2 }, { "room", 25 }, { "drive", 5 }, { "gain", -2.5f } } },
                    { "Iron Fist",      { { "kit", 1 }, { "sbite", 75 }, { "cbite", 60 }, { "hard", 80 }, { "attack", 90 }, { "punch", 75 }, { "bright", 2 }, { "d0d", 75 }, { "d1l", 1.5f }, { "room", 25 }, { "size", 40 }, { "drive", 8 }, { "gain", -3 } } },
                    { "Breakdown",      { { "kit", 1 }, { "mc", 1 }, { "sbite", 90 }, { "cbite", 80 }, { "hard", 100 }, { "dyn", 60 }, { "attack", 80 }, { "punch", 85 }, { "d1t", -2 }, { "d1d", 170 }, { "d9l", 3 }, { "room", 45 }, { "size", 65 }, { "drive", 9 }, { "gain", -2 } } },
                    { "Street Riot",    { { "sbite", 65 }, { "cbite", 75 }, { "hard", 70 }, { "attack", 60 }, { "punch", 90 }, { "d1t", 2 }, { "d1d", 75 }, { "room", 40 }, { "size", 15 }, { "drive", 14 }, { "gain", -2 } } },
                    { "Whisper to War", { { "dyn", 170 }, { "sbite", 50 }, { "cbite", 40 }, { "attack", 75 }, { "punch", 15 }, { "room", 35 }, { "size", 45 }, { "drive", 3 }, { "gain", -3 } } },
                    { "No Mercy",       { { "kit", 1 }, { "dyn", 15 }, { "hard", 100 }, { "sbite", 60 }, { "cbite", 45 }, { "attack", 95 }, { "punch", 70 }, { "d0d", 60 }, { "d1d", 80 }, { "d1t", 1 }, { "bright", 2 }, { "room", 15 }, { "size", 20 }, { "drive", 7 }, { "gain", -2 } } },
                    { "Giant Snare",    { { "ms", 4 }, { "sbite", 55 }, { "hard", 60 }, { "attack", 70 }, { "mk", 2 }, { "punch", 60 }, { "room", 45 }, { "size", 60 }, { "drive", 5 }, { "gain", -3 } } },
                    { "Arena Hybrid",   { { "kit", 2 }, { "ms", 3 }, { "mt", 1 }, { "mc", 1 }, { "sbite", 45 }, { "cbite", 25 }, { "room", 30 }, { "size", 60 }, { "attack", 55 }, { "drive", 5 }, { "gain", -3 } } },
                    // Layered toms: the war drums under every tom, and on pads of their own.
                    { "War Thunder",    { { "wlay", 100 }, { "wdep", 65 }, { "wply", 70 }, { "hard", 60 }, { "attack", 60 }, { "punch", 50 }, { "d5d", 160 }, { "d6d", 150 }, { "d10d", 150 }, { "d17d", 160 }, { "room", 60 }, { "size", 90 }, { "drive", 4 }, { "gain", -3 } } },
                    { "Siege Engines",  { { "kit", 1 }, { "mt", 1 }, { "wlay", 85 }, { "wdep", 85 }, { "wply", 35 }, { "hard", 100 }, { "attack", 85 }, { "punch", 80 }, { "room", 40 }, { "size", 60 }, { "drive", 8 }, { "gain", -4 } } },
                    { "Thunder Behind the Hills", { { "wlay", 100 }, { "wdep", 75 }, { "wply", 100 }, { "close", -10 }, { "over", -3 }, { "attack", 15 }, { "bright", -5 }, { "room", 90 }, { "size", 100 }, { "drive", 0 }, { "gain", 0 } } } };
    }
    double getTailLengthSeconds() const override   { return 5.0; }

    static int pieceFor (int note)
    {
        switch (note)
        {
            case 24: return warLow;
            case 26: return warMid;
            case 28: return warHigh;
            case 29: return warRim;
            case 31: return thunder;
            case 36: return kick;
            case 35: return kick2;
            case 63: return sideSnare;
            case 41: return floorTom;
            case 60: return smallTom;
            case 61: return looseHat;
            case 57: return crash2;
            case 55: return stack;
            case 59: return sizzleRide;
            case 58: return sizzleCrash;
            case 62: return rideEdge;
            case 38: return snare;
            case 37: return sideStick;
            case 40: return rimshot;
            case 39: return clap;
            case 42: return closedHat;
            case 44: return footHat;
            case 46: return openHat;
            case 43: case 45: return lowTom;
            case 47: case 48: return midTom;
            case 50: return highTom;
            case 49: return crash;
            case 51: return ride;
            case 53: return rideBell;
            case 52: return china;
            default: return -1;
        }
    }

    int getNumMediaSlots() const override                { return numPieces; }
    juce::File getMediaFile (int s = 0) const override   { return juce::isPositiveAndBelow (s, (int) numPieces) ? slots[(size_t) s].file : juce::File(); }
    juce::String getMediaSlotName (int s) const override   { return juce::isPositiveAndBelow (s, (int) numPieces) ? kNames[s] : ""; }
    /** An empty file gives the pad its own sound back. */
    bool setMediaFile (const juce::File& f, int s = 0) override
    {
        if (! juce::isPositiveAndBelow (s, (int) numPieces) || ! slots[(size_t) s].load (f, 20.0)) return false;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        return true;
    }
    /** The recorded kits are not on this computer: the calculated ones play. */
    static bool hasRecordings()   { return RecordingLibrary::installed(); }
    ~Drums() override   { stopTimer(); }
    bool isMissing (int s) const   { return slots[(size_t) s].file != juce::File() && slots[(size_t) s].loaded == nullptr; }

private:
    struct Hit
    {
        bool on = false, choked = false;
        float velocity = 0, t = 0, choke = 1, phase[6] {};
        double position = 0;
        Svf a, b, c, bite[4];
    };

    void saveExtra (juce::XmlElement& xml) const override
    {
        for (int i = 0; i < numPieces; ++i)
            if (slots[(size_t) i].file != juce::File()) xml.setAttribute ("file" + juce::String (i), slots[(size_t) i].file.getFullPathName());
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        for (int i = 0; i < numPieces; ++i) slots[(size_t) i].restore (xml.getStringAttribute ("file" + juce::String (i)), 20.0);
    }

    /** A recorded hit that is ringing. */
    struct Ring
    {
        const Recording* sound = nullptr;   // null: free
        Recording::Take take;
        int piece = 0;
        double position = 0;
        float close = 0, over = 0, choke = 1, t = 0;
        bool choked = false;
        juce::uint32 order = 0;
        int wait = 0, mic = -1;               // a drummer who is a little late; -1: the microphone of the piece
        float place = 0, pitch = 1, send = 1; bool floor = false;  // of a layer: to the side of its piece, how it is tuned, how much of the room
        Svf shape[4], left[2], right[2], tick, bite[6];
        float fast = 0, slow = 0;   // how loud it is now, and was a moment ago: apart at each strike
    };

    /** What an engineer does to each microphone first: weight, less cardboard, stick and air. */
    void designMicrophones()
    {
        struct Band { float hz, db, q; };
        struct Mic { float cut; Band body, box; float stick, air; };   // Hz and dB; stick is a bell, air a shelf
        static constexpr Mic kDrumMics[2][4] = {   // kick, snare, toms, metal
            { {  28, {  62, 4.0f, 0.9f }, { 330, -8.0f, 0.8f },  9.0f, 14.0f }, {  85, { 195, 1.0f, 1.0f }, { 480, -6.0f, 0.8f }, 9.0f, 14.0f },
              {  50, {  98, 2.5f, 0.9f }, { 420, -8.0f, 0.8f }, 11.0f, 16.0f }, { 260, { 900, 0.0f, 0.7f }, { 600, -3.0f, 0.8f }, 1.0f,  4.0f } },
            { {  32, {  66, 4.0f, 1.0f }, { 380, -9.0f, 0.7f }, 12.0f, 11.0f }, {  95, { 205, 1.5f, 1.0f }, { 480, -6.0f, 0.8f }, 9.0f, 14.0f },
              {  55, { 104, 2.5f, 0.9f }, { 450, -9.0f, 0.8f }, 13.0f, 16.0f }, { 300, { 900, 0.0f, 0.7f }, { 600, -3.0f, 0.8f }, 1.0f,  4.0f } } };
        static constexpr float kStickHz[2][4] = { { 3200, 4200, 3600, 5000 }, { 5000, 5200, 4400, 5000 } };
        using T = Svf::Type;
        auto make = [this] (T t, double hz, double q, double db) { return Svf::Coefficients::make (t, rate, hz, q, db); };
        for (int k = 0; k < 2; ++k)
        {
            for (int d = 0; d < 4; ++d)
            {
                const auto& m = kDrumMics[k][d];
                auto& c = closeTone[k][d];
                c[0] = make (T::highPass, m.cut, 0.71, 0);
                c[1] = make (T::bell, m.body.hz, m.body.q, m.body.db);
                c[2] = make (T::bell, m.box.hz, m.box.q, m.box.db);
                c[3] = make (T::highShelf, kStickHz[k][d] * 0.8, 0.6, 0.5f * (m.stick + m.air));
                tickTone[k][d] = make (T::bandPass, kStickHz[k][d] * 1.25, 0.55, 0);
            }
            overTone[k][0] = make (T::bell, 420, 0.7, -3.5);
            overTone[k][1] = make (T::highShelf, 7000, 0.6, k == rock ? 6.0 : 5.0);
        }
    }
    /** Bite: the crack of a snare or the clang of a cymbal lifted, then overdriven, so that
        what rings after the strike comes forward. `drive` is 1 for none. */
    struct Teeth { Svf::Coefficients crack, edge; float drive = 1, level = 1; };
    static bool isSnare (int p)   { return p == snare || p == rimshot || p == sideStick || p == clap || p == sideSnare; }
    void sharpen()
    {
        using T = Svf::Type;
        for (int k = 0; k < 2; ++k)
        {
            const float b = bite[k];
            teeth[k].crack = Svf::Coefficients::make (T::bell, rate, k == 0 ? 2300 : 3400, 0.7, (k == 0 ? 6.0 : 5.0) * b);
            teeth[k].edge  = Svf::Coefficients::make (T::highShelf, rate, k == 0 ? 6000 : 8500, 0.6, (k == 0 ? 4.0 : 2.5) * b);
            teeth[k].drive = 1.0f + (k == 0 ? 7.0f : 6.0f) * b;
            teeth[k].level = std::pow (teeth[k].drive, k == 0 ? -0.45f : -0.68f);
        }
    }
    /** Which bite a piece gets, or null for none. */
    const Teeth* teethFor (int p) const noexcept
    {
        const int k = isMetal (p) ? 1 : 0;
        return (k == 1 || isSnare (p)) && bite[k] > 0.001f ? &teeth[k] : nullptr;
    }
    static float chew (float x, const Teeth& t, Svf& one, Svf& two) noexcept
    {
        return t.level * std::tanh (t.drive * two.process (one.process (x, t.crack), t.edge));
    }
    static constexpr float kHot = 0.3f;   // calculated hits and the user's own files are this much hotter than recordings

    /** How strong a hit is, in dB below the loudest. Dynamics turns about a firm stroke:
        more of it makes accents louder and ghost notes quieter. */
    float strengthOf (float velocity) const noexcept
    {
        static constexpr float kFirm = -4.0f;
        const float db = 40.0f * std::log10 (juce::jmax (0.01f, velocity));
        return juce::jlimit (-46.0f, 6.0f, kFirm + (db - kFirm) * dynamics->get() * 0.01f);
    }

    static int microphoneFor (int p)   { return isKick (p) ? 0 : isTom (p) || (isWar (p) && p != warRim) ? 2 : isMetal (p) ? 3 : 1; }

    void prepare() override   { skinsGuard.prepare (rate, 0.8f, 70.0f); cymbalsGuard.prepare (rate, 0.6f, 120.0f); setLatencySamples (PeakGuard::windowFor (rate)); hasRecordingsHere = hasRecordings(); space.prepare (rate, 0.45f, 0.55f); hall.prepare (rate, 1.5f, 1.35f); designMicrophones(); if (hasRecordingsHere) loadKit(); if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) startTimer (150); }
    void timerCallback() override   { if (hasRecordingsHere) loadKit(); }

    /** Every recording there is; soundFor() names them by place. */
    static constexpr const char* kSounds[] = {
        "rock-kick", "rock-snare", "rock-hat", "rock-hat-open", "rock-tom-low", "rock-tom-high", "rock-crash", "rock-ride", "rock-china", "rock-tom-mid", "rock-bell", "rock-stick", "rock-hat-foot", "rock-rim",
        "metal-kick", "metal-snare", "metal-hat", "metal-hat-open", "metal-tom-low", "metal-tom-high", "metal-crash", "metal-ride", "metal-tom-mid", "metal-bell", "metal-stick", "metal-hat-foot", "metal-snare-2",
        "rock-kick-open", "metal-kick-loose", "metal-snare-14", "metal-snare-14-rim", "metal-snare-22", "metal-snare-22-edge", "rock-tom-floor", "metal-tom-floor", "rock-tom-small", "metal-tom-small",
        "rock-hat-loose", "metal-hat-loose", "metal-ride-edge", "rock-ride-sizzle", "rock-crash-sizzle", "rock-stack", "land-drum" };
    static constexpr int kNumSounds = (int) std::size (kSounds);
    static constexpr int soundNamed (std::string_view name)   { for (int i = 0; i < kNumSounds; ++i) if (name == kSounds[i]) return i; return -1; }

    /** Which recording a piece plays with this kit and these drums in it, or -1: it is calculated. */
    int soundFor (int style, int p) const noexcept
    {
        #define AERION_SOUND(name) []{ constexpr int s = soundNamed (name); static_assert (s >= 0); return s; }()
        if (isKick (p))
        {
            static const int kKicks[] = { AERION_SOUND ("rock-kick"), AERION_SOUND ("rock-kick-open"), AERION_SOUND ("metal-kick"), AERION_SOUND ("metal-kick-loose") };
            const int m = kickModel->getIndex();
            if (p == kick) return m > 0 ? kKicks[m - 1] : style == rock ? kKicks[0] : style == metal ? kKicks[2] : -1;
            return style == electronic ? (m > 0 ? kKicks[m - 1] : -1) : kKicks[style == rock ? 1 : 3];
        }
        if (p == sideSnare) return style == electronic ? -1 : style == rock ? AERION_SOUND ("metal-snare-14") : AERION_SOUND ("rock-snare");
        if (isSnare (p) && p != clap)
        {
            static const int kSnares[4][3] = { { AERION_SOUND ("rock-snare"), AERION_SOUND ("rock-rim"), AERION_SOUND ("rock-stick") }, { AERION_SOUND ("metal-snare"), AERION_SOUND ("metal-snare-2"), AERION_SOUND ("metal-stick") },
                                               { AERION_SOUND ("metal-snare-14"), AERION_SOUND ("metal-snare-14-rim"), AERION_SOUND ("metal-stick") }, { AERION_SOUND ("metal-snare-22"), AERION_SOUND ("metal-snare-22-edge"), AERION_SOUND ("metal-stick") } };
            int m = snareModel->getIndex() - 1;
            if (m < 0) m = style == electronic ? -1 : style;
            return m < 0 ? -1 : kSnares[m][p == snare ? 0 : p == rimshot ? 1 : 2];
        }
        const int model = (isTom (p) ? tomModel : cymbalModel)->getIndex(), set = model > 0 ? model - 1 : style;
        if (p == clap || set == electronic) return -1;
        #define AERION_PAIR(a, b) (set == rock ? AERION_SOUND (a) : AERION_SOUND (b))
        switch (p)
        {
            case lowTom:      return AERION_PAIR ("rock-tom-low", "metal-tom-low");
            case midTom:      return AERION_PAIR ("rock-tom-mid", "metal-tom-mid");
            case highTom:     return AERION_PAIR ("rock-tom-high", "metal-tom-high");
            case floorTom:    return AERION_PAIR ("rock-tom-floor", "metal-tom-floor");
            case smallTom:    return AERION_PAIR ("rock-tom-small", "metal-tom-small");
            case closedHat:   return AERION_PAIR ("rock-hat", "metal-hat");
            case openHat:     return AERION_PAIR ("rock-hat-open", "metal-hat-open");
            case footHat:     return AERION_PAIR ("rock-hat-foot", "metal-hat-foot");
            case looseHat:    return AERION_PAIR ("rock-hat-loose", "metal-hat-loose");
            case crash:       return AERION_PAIR ("rock-crash", "metal-crash");
            case crash2:      return AERION_PAIR ("metal-crash", "rock-crash");
            case ride:        return AERION_PAIR ("rock-ride", "metal-ride");
            case rideBell:    return AERION_PAIR ("rock-bell", "metal-bell");
            case rideEdge:    return AERION_SOUND ("metal-ride-edge");
            case china:       return AERION_SOUND ("rock-china");
            case stack:       return AERION_SOUND ("rock-stack");
            case sizzleRide:  return AERION_SOUND ("rock-ride-sizzle");
            case sizzleCrash: return AERION_SOUND ("rock-crash-sizzle");
            default:          return -1;
        }
        #undef AERION_PAIR
        #undef AERION_SOUND
    }

    /** One drum of a layered hit. */
    struct Layer { int sound; float semitones, db, lateMs, place; int mic; bool deep; };
    /** What a war drum is made of, the first one on the beat. A tom's layers are these
        too: a low tom's are War Low's, and so on. */
    static const std::array<Layer, 7>& layersOf (int p)
    {
        static constexpr int none = -1;
        static constexpr int floorA = soundNamed ("rock-tom-floor"), floorB = soundNamed ("metal-tom-floor"), lowA = soundNamed ("rock-tom-low"), lowB = soundNamed ("metal-tom-low"),
                             midA = soundNamed ("rock-tom-mid"), midB = soundNamed ("metal-tom-mid"), boom = soundNamed ("land-drum"), open = soundNamed ("rock-kick-open"),
                             stickA = soundNamed ("rock-stick"), stickB = soundNamed ("metal-stick"), rim = soundNamed ("rock-rim"), edge = soundNamed ("metal-snare-22-edge");
        static_assert (floorA >= 0 && floorB >= 0 && lowA >= 0 && lowB >= 0 && midA >= 0 && midB >= 0 && boom >= 0 && open >= 0 && stickA >= 0 && stickB >= 0 && rim >= 0 && edge >= 0);
        static const std::array<Layer, 7> low  { { { floorA, -4, 0, 0, 0, 2, false },   { boom, -2, -1, 0, 0, 0, true },     { lowA, -7, -3, 9, -0.55f, 2, false },  { floorB, -5, -3, 14, 0.55f, 2, false }, { open, -3, -5, 3, 0, 0, true },     { lowB, -5, -6, 21, -0.8f, 2, false },  { floorA, -7, -6, 28, 0.8f, 2, false } } },
                                          mid  { { { lowA, -2, 0, 0, 0, 2, false },     { boom, 2, -3, 0, 0, 0, true },      { floorA, 1, -3, 8, 0.55f, 2, false },  { lowB, -3, -3, 13, -0.55f, 2, false },  { open, 1, -8, 3, 0, 0, true },      { midA, -5, -6, 20, 0.8f, 2, false },   { floorB, 0, -6, 27, -0.8f, 2, false } } },
                                          high { { { midA, -1, 0, 0, 0, 2, false },     { boom, 6, -7, 0, 0, 0, true },      { lowA, 3, -3, 8, -0.55f, 2, false },   { midB, -2, -3, 12, 0.55f, 2, false },   { lowB, 2, -6, 19, -0.8f, 2, false },  { floorA, 6, -6, 25, 0.8f, 2, false },  { none, 0, 0, 0, 0, 2, false } } },
                                          rims { { { stickA, -3, 0, 0, 0, 1, false },   { stickB, -5, -2, 7, -0.6f, 1, false }, { edge, -2, -8, 3, 0.3f, 1, false },  { stickA, -6, -3, 13, 0.6f, 1, false },  { rim, -7, -9, 5, -0.2f, 1, false },   { stickB, -1, -6, 21, 0.85f, 1, false }, { stickA, -1, -7, 27, -0.85f, 1, false } } },
                                          all  { { { floorA, -7, 0, 0, 0, 2, false },   { boom, -6, 1, 0, 0, 0, true },      { floorB, -9, -1, 8, 0.6f, 2, false },  { lowA, -9, -1, 13, -0.6f, 2, false },   { boom, -9, -2, 17, 0.35f, 0, true },  { open, -5, -3, 2, 0, 0, true },        { lowB, -4, -4, 24, -0.85f, 2, false } } };
        switch (p)
        {
            case warMid: case midTom:                 return mid;
            case warHigh: case highTom: case smallTom: return high;
            case warRim:                              return rims;
            case thunder:                             return all;
            default:                                  return low;
        }
    }

    /** Not on the audio thread, except when a song is exported. */
    void loadKit()
    {
        const int style = kit->getIndex();
        for (int p = 0; p < numPieces; ++p)
        {
            if (isWar (p)) for (auto& l : layersOf (p)) loadSound (l.sound);
            else loadSound (soundFor (style, p));
        }
    }
    void loadSound (int s)
    {
        if (s < 0 || sounds[(size_t) s].load() != nullptr) return;
        const juce::ScopedLock sl (loading);
        if (sounds[(size_t) s].load() != nullptr) return;
        held.add (library->get (kSounds[s]).get());
        sounds[(size_t) s].store (held.getLast().get(), std::memory_order_release);
    }

    /** Null: this piece is calculated, or its recording is not asked for yet. */
    const Recording* recorded (int s)
    {
        if (isNonRealtime()) loadKit();
        const Recording* r = sounds[(size_t) s].load (std::memory_order_acquire);
        if (r != nullptr && isNonRealtime()) RecordingLibrary::wait (*r);
        return r;
    }

    Ring& freeRing()
    {
        Ring* pick = nullptr;
        for (auto& v : rings) if (v.sound == nullptr) { pick = &v; break; }
        if (pick == nullptr) for (auto& v : rings) if (pick == nullptr || v.order < pick->order) pick = &v;
        *pick = {}; pick->order = ++count;
        return *pick;
    }

    /** The drums of a layered hit, each by its own drummer. `amount` below 1 is for the layers under a tom.
        What piece `p` still had ringing from before number `before` ends. */
    void startLayers (int p, float velocity, float amount, juce::uint32 before)
    {
        for (auto& v : rings) if (v.sound != nullptr && v.piece == p && v.order <= before) v.choked = true;
        const float db = strengthOf (velocity), depth = warDepth->get() * 0.01f, players = warPlayers->get() * 0.01f;
        const auto& layers = layersOf (p);
        const int most = 3 + juce::roundToInt (4.0f * players);
        for (int i = isWar (p) ? 0 : 1; i < most; ++i)
        {
            const auto& l = layers[(size_t) i];
            if (l.sound < 0 || (l.deep && depth <= 0.005f)) continue;
            const auto* sound = recorded (l.sound);
            const float early = source.next(), off = source.next();   // always both: the next drummer does not depend on this one
            if (sound == nullptr || ! sound->ready.load (std::memory_order_acquire) || ! sound->found) continue;
            const auto* layer = sound->layerFor (0, db + 0.24f * hardness->get());
            auto& v = freeRing();
            v.sound = sound; v.take = layer->takes[(size_t) ((count + (juce::uint32) i) % layer->takes.size())]; v.piece = p; v.mic = l.mic;
            v.wait = (int) (0.001 * rate * l.lateMs * (0.3f + 1.4f * players) * (1.0f + 0.25f * early));
            v.pitch = std::pow (2.0f, (l.semitones + (i > 0 ? 0.12f * off : 0.0f)) / 12.0f);
            v.place = l.place * (0.35f + 0.65f * players); v.send = 1.8f;
            v.floor = sound->name.endsWith ("tom-floor");
            v.close = v.over = dbToGain (db - layer->level + l.db + (l.deep ? 14.0f * (depth - 0.5f) - (isWar (p) ? 10.0f : 7.0f) : isWar (p) ? 2.5f : -1.0f)) * amount;
        }
    }
    /** What is felt more than heard: a falling tone below the lowest drum. */
    struct Thump { float t = 0, phase = 0, gain = 0, hz = 40, tau = 0.4f, fade = 1; bool on = false, ending = false; };
    void startThump (int p, float velocity, float amount)
    {
        const float depth = warDepth->get() * 0.01f;
        if (p == warRim || depth <= 0.005f) return;
        Thump* pick = &thumps[0];
        for (auto& t : thumps) { t.ending = true; if (! t.on) pick = &t; else if (pick->on && t.t > pick->t) pick = &t; }
        *pick = {}; pick->on = true;
        const float deepest = p == thunder ? 34.0f : p == warLow ? 41.0f : p == warMid ? 52.0f : p == warHigh ? 63.0f : p == lowTom || p == floorTom ? 46.0f : p == midTom ? 56.0f : 66.0f;
        pick->hz = deepest * std::pow (2.0f, tune[p]->get() / 12.0f);
        pick->tau = (p == thunder ? 0.55f : 0.34f) * (0.6f + 0.8f * depth) * decay[p]->get() * 0.01f;
        pick->gain = 0.27f * depth * amount * dbToGain (strengthOf (velocity) + level[p]->get());
    }
    void playThumps (float* a, float* b, int n) noexcept
    {
        const float dt = 1.0f / (float) rate, away_ = onePole (18.0f, rate);
        for (auto& t : thumps)
            for (int i = 0; i < n && t.on; ++i)
            {
                t.phase += t.hz * (1.0f + 1.1f * std::exp (-t.t * 34.0f)) * dt; t.phase -= std::floor (t.phase);
                if (t.ending) t.fade -= away_ * t.fade;
                const float env = std::exp (-t.t / t.tau) * juce::jmin (1.0f, t.t * 500.0f) * t.fade, knock = 0.40f * std::exp (-t.t * 12), twice = 2 * t.phase - (t.phase >= 0.5f ? 1.0f : 0.0f),
                            x = t.gain * env * (sine (t.phase) + knock * sine (twice));   // the octave is what a small speaker lets through
                a[i] += x; b[i] += x; t.t += dt;
                if (t.t > 0.01f && env < 3.0e-5f) t.on = false;
            }
    }

    bool startRecorded (int p, float velocity)
    {
        const int s = hasRecordingsHere ? soundFor (kit->getIndex(), p) : -1;
        if (s < 0) return false;
        const auto* sound = recorded (s);
        if (sound == nullptr) return true;
        if (! sound->ready.load (std::memory_order_acquire)) return true;   // still loading: better silent than another drum
        if (! sound->found) return false;

        const float db = strengthOf (velocity);
        const auto* layer = sound->layerFor (0, db + 0.24f * hardness->get());   // a harder stroke, as loud as before
        auto& turn = turns[(size_t) p];
        const int takes = (int) layer->takes.size();
        turn = (turn + 1 + (takes > 2 && source.next() > 0.3f ? 1 : 0)) % takes;   // never the same one twice running

        int ringing = 0;
        for (auto& v : rings) if (v.sound != nullptr && v.piece == p) { if (! isMetal (p)) v.choked = true; else if (++ringing > 3) v.choked = true; }
        Ring* const pick = &freeRing();
        pick->sound = sound; pick->take = layer->takes[(size_t) turn]; pick->piece = p;
        pick->close = pick->over = dbToGain (db - layer->level);
        if (p == closedHat && cymbalModel->getIndex() > 0)   // the metal kit's hats are mixed much louder: swapped, they fit in
            if (const bool loud = sound->name.startsWithChar ('m'); loud != (kit->getIndex() == metal))
                pick->close = pick->over = pick->close * (loud ? 0.5f : 1.8f);
        return true;
    }

    void playRecorded (float* skinsLeft, float* skinsRight, float* cymbalsLeft, float* cymbalsRight, float* send, int n) noexcept
    {
        // Balance of the microphones, kit by kit, and where each drum stands.
        static constexpr float kClose[2][numPieces] = { { 0.80f, 0.75f, 0, 0.12f, 0.34f, 0.62f, 0.62f, 0.16f, 0.22f, 0.18f, 0.62f, 0.22f, 0.42f, 0.14f, 0.78f, 0.80f, 0.72f, 0.64f, 0.60f, 0.14f, 0.16f, 0.24f, 0.22f, 0.16f, 0.18f, 0.66f, 0.66f, 0.66f, 0.50f, 0.70f },
                                                        { 0.92f, 0.82f, 0, 0.10f, 0.12f, 0.68f, 0.68f, 0.16f, 0.22f, 0.18f, 0.68f, 0.22f, 0.42f, 0.12f, 0.75f, 0.88f, 0.78f, 0.70f, 0.66f, 0.14f, 0.16f, 0.24f, 0.22f, 0.16f, 0.18f, 0.66f, 0.66f, 0.66f, 0.50f, 0.70f } };
        static constexpr float kOver[2][numPieces]  = { { 0.35f, 0.72f, 0, 0.42f, 0.60f, 0.62f, 0.52f, 1.15f, 0.70f, 1.15f, 0.52f, 0.70f, 0.72f, 0.45f, 0.60f, 0.35f, 0.60f, 0.62f, 0.45f, 0.62f, 1.10f, 1.00f, 0.75f, 1.10f, 0.85f, 0.60f, 0.60f, 0.55f, 0.70f, 0.60f },
                                                        { 0.14f, 0.58f, 0, 0.32f, 0.95f, 0.40f, 0.32f, 1.05f, 0.42f, 1.10f, 0.32f, 0.38f, 0.72f, 0.35f, 0.48f, 0.16f, 0.55f, 0.40f, 0.30f, 0.62f, 1.05f, 1.00f, 0.70f, 1.05f, 0.75f, 0.60f, 0.60f, 0.55f, 0.70f, 0.60f } };
        static constexpr float kPlace[numPieces] = { 0, 0.05f, 0, 0.4f, 0.4f, -0.45f, 0.05f, 0.45f, -0.5f, -0.65f, -0.22f, -0.5f, 0.05f, 0.4f, 0.05f, 0, 0.6f, -0.62f, 0.28f, 0.4f, -0.35f, 0.55f, -0.12f, 0.15f, -0.5f, -0.2f, 0, 0.2f, 0.1f, 0 };
        static constexpr float kRing[numPieces] = { 0.45f, 0.4f, 1, 0.2f, 1.0f, 1.1f, 0.9f, 2.6f, 2.6f, 1.6f, 1.0f, 2.2f, 0.2f, 0.2f, 0.4f, 0.6f, 0.4f, 1.3f, 0.7f, 0.8f, 2.4f, 0.6f, 2.4f, 2.6f, 2.4f, 1.5f, 1.3f, 1.1f, 0.3f, 1.8f };   // seconds
        // How much stick each microphone gets from Attack: the strike itself, and a click on top.
        static constexpr float kSnap[4] = { 1.5f, 1.3f, 1.4f, 0.3f }, kTick[2][4] = { { 1.6f, 0.7f, 1.5f, 0 }, { 2.8f, 0.9f, 2.0f, 0 } };
        const float nearby = dbToGain (closeMics->get()), above = dbToGain (overheads->get()), hit = attack->get() * 0.01f;
        const float dt = 1.0f / (float) rate, fade = onePole (22.0f, rate);
        const float letGo = onePole (9.0f, rate), follow = onePole (11.0f, rate);

        for (auto& v : rings)
        {
            if (v.sound == nullptr) continue;
            const int p = v.piece, style = v.sound->name.startsWithChar ('m') ? 1 : 0;
            const double step = v.sound->rate / rate * std::pow (2.0, tune[p]->get() / 12.0) * v.pitch;
            const float loud = dbToGain (level[p]->get());
            float* const a = isMetal (p) ? cymbalsLeft : skinsLeft; float* const b = isMetal (p) ? cymbalsRight : skinsRight;
            const float c = v.close * loud * nearby * kClose[style][p], o = v.over * loud * above * kOver[style][p];
            const bool other = p == crash2 || p == stack;   // recorded on the side where another cymbal stands
            const float stands = juce::jlimit (-0.95f, 0.95f, kPlace[p] + v.place);
            const float cl = c * std::sqrt (1.0f - stands), cr = c * std::sqrt (1.0f + stands);
            const float ol = o * std::sqrt (1.0f - v.place), oright = o * std::sqrt (1.0f + v.place);
            const int above1 = v.sound->channels > 2 ? (other ? 2 : 1) : 0, above2 = v.sound->channels > 2 ? (other ? 1 : 2) : v.sound->channels - 1;   // two channels: no microphone of its own
            // Shorter fades sooner. Longer lifts the end up, within reason.
            const float bend = (1.0f - 100.0f / juce::jmax (10.0f, decay[p]->get())) * 4.6f / kRing[p];
            // The two heads of the recorded floor tom ring slightly apart, so that it swells up again and again: damped, unless it is made longer.
            const float damping = p == floorTom || v.floor ? (isWar (p) ? 4.0f : 9.0f) * juce::jlimit (0.0f, 1.0f, 1.0f - (decay[p]->get() - 100.0f) / 150.0f) : 0.0f;
            const int mic = v.mic >= 0 ? v.mic : microphoneFor (p);
            const auto& tone = closeTone[style][mic];
            const auto& tickBand = tickTone[style][mic];
            const auto& air = overTone[style];
            const float snap = hit * kSnap[mic], click = hit * kTick[style][mic];
            const auto* bites = teethFor (p);
            const float clang = bites != nullptr && isMetal (p) ? 1.6f * bite[1] : 0.0f;
            const int first = juce::jmin (n, v.wait); v.wait -= first;
            for (int i = first; i < n; ++i)
            {
                const int at = (int) v.position;
                if (at >= v.take.length - 1) { v.sound = nullptr; break; }
                const float f = (float) (v.position - at);
                if (v.choked) v.choke -= fade * v.choke;
                const float g = v.choke * (bend == 0.0f ? 1.0f : juce::jmin (3.0f, std::exp (v.t * bend)))
                              * (damping > 0 && v.t > 0.15f ? std::exp ((0.15f - v.t) * damping) : 1.0f);
                const float raw = v.sound->at (v.take, 0, at, f), size = std::abs (raw);
                v.fast = size > v.fast ? size : v.fast + letGo * (size - v.fast);
                v.slow += follow * (v.fast - v.slow);
                // Only the hit itself: a low drum swings so slowly that every swing would count as another one, and its tail would flap.
                const float strike = v.t < 0.045f ? juce::jmax (0.0f, v.fast - v.slow) * (v.t < 0.02f ? 1.0f : 1.0f - (v.t - 0.02f) * 40.0f) : 0.0f;
                float x = raw;
                for (int k = 0; k < 4; ++k) x = v.shape[k].process (x, tone[(size_t) k]);
                const float onset = strike / (v.fast + 1.0e-6f);
                if (bites != nullptr) x = chew (x * v.close, *bites, v.bite[0], v.bite[1]) / v.close;
                x *= 1.0f + snap * onset;
                if (click > 0) x += click * strike * v.tick.process (grit.next(), tickBand);
                x *= g;
                float y = v.sound->at (v.take, above1, at, f), z = v.sound->at (v.take, above2, at, f);
                for (int k = 0; k < 2; ++k) { y = v.left[k].process (y, air[k]); z = v.right[k].process (z, air[k]); }
                if (bites != nullptr)
                {
                    const float more = (1.0f + clang * onset) / v.over;
                    y = more * chew (y * v.over, *bites, v.bite[2], v.bite[3]); z = more * chew (z * v.over, *bites, v.bite[4], v.bite[5]);
                }
                y *= g * ol; z *= g * oright;
                a[i] += x * cl + y; b[i] += x * cr + z;
                send[i] += v.send * (0.7f * (y + z) + 0.30f * x * c);
                v.position += step; v.t += dt;
            }
            if (v.sound != nullptr && (v.choke < 1.0e-3f || (bend < 0 && v.t * bend < -9.0f))) v.sound = nullptr;
        }
    }

    void clear() override
    {
        for (auto& h : hits) h = {};
        for (auto& v : rings) v = {};
        for (auto& t : thumps) t = {};
        turns.fill (0); count = 0; squeeze = 0;
        space.clear(); hall.clear(); roomCrush = 0;
        for (auto* f : { &roomLeft, &roomRight, &skyLeft, &skyRight, &skyLeftCymbals, &skyRightCymbals }) *f = {};
        skinsGuard.clear(); cymbalsGuard.clear();
        bite[0] = snareBite->get() * 0.01f; bite[1] = cymbalBite->get() * 0.01f; sharpen();
        grit = {}; away = roomSize->get() * 0.01f; sky = bright->get(); skyTone = Svf::Coefficients::make (Svf::Type::highShelf, rate, 5500, 0.6, sky);
        roomTone = Svf::Coefficients::make (Svf::Type::highPass, rate, 140, 0.71);
        source = {}; push = dbToGain (drive->get()); out = dbToGain (gain->get()); wet = room->get() * 0.01f;
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        if (m.isAllSoundOff()) { for (auto& h : hits) h.choked = true; for (auto& v : rings) v.choked = true; for (auto& t : thumps) t.ending = true; return; }
        if (! m.isNoteOn()) return;   // drums ring out
        const int p = pieceFor (m.getNoteNumber());
        if (p < 0) return;
        slots[(size_t) p].takeNew();   // or process() would find it and stop this hit
        for (int open : { openHat, looseHat })   // one pair of hats: a tighter stroke ends a looser one
            if (p == closedHat || p == footHat || (p == looseHat && open == openHat) || (p == openHat && open == looseHat))
            {
                hits[(size_t) open].choked = true;
                for (auto& v : rings) if (v.piece == open) v.choked = true;
            }
        const bool own = slots[(size_t) p].playing != nullptr;
        const float velocity = m.getFloatVelocity(), layered = isWar (p) ? (own ? 0.0f : 1.0f) : isTom (p) ? warToms->get() * 0.01f : 0.0f;
        const auto before = count;
        if (own || ! (isWar (p) ? hasRecordingsHere : startRecorded (p, velocity)))
        {
            auto& h = hits[(size_t) p];
            h = {};
            h.on = true; h.velocity = std::pow (10.0f, strengthOf (velocity) / 40.0f);
        }
        if (layered <= 0) return;
        if (hasRecordingsHere) startLayers (p, velocity, layered, before);
        startThump (p, velocity, layered);
    }

    static float sine (float x) noexcept   { return std::sin (x * juce::MathConstants<float>::twoPi); }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        static constexpr float kPan[numPieces] = { 0, 0, 0.1f, 0.35f, 0.35f, -0.45f, 0.05f, 0.45f, -0.5f, -0.65f, -0.2f, -0.5f, 0, 0.35f, 0, 0, 0.55f, -0.6f, 0.25f, 0.35f, -0.35f, 0.55f, -0.12f, 0.15f, -0.5f, -0.2f, 0, 0.2f, 0.1f, 0 };
        static constexpr float kTrim[numPieces] = { 1, 1, 1, 0.5f, 0.5f, 1, 1, 0.4f, 0.4f, 0.4f, 1, 0.4f, 0.6f, 0.4f, 1, 1, 1, 1, 1, 0.5f, 0.4f, 0.45f, 0.4f, 0.4f, 0.4f, 1, 1, 1, 0.8f, 1 };
        // Seconds to -40 dB for each kit at 100 % length.
        static constexpr float kLength[3][numPieces] = { { 0.34f, 0.30f, 0.20f, 0.07f, 0.55f, 0.75f, 0.55f, 2.6f, 2.8f, 1.7f, 0.65f, 2.4f, 0.10f, 0.06f, 0.30f, 0.45f, 0.26f, 0.95f, 0.45f, 0.30f, 2.2f, 0.45f, 2.6f, 2.6f, 2.4f, 1.3f, 1.0f, 0.8f, 0.10f, 1.6f },
                                                         { 0.20f, 0.26f, 0.20f, 0.05f, 0.45f, 0.65f, 0.48f, 2.2f, 2.4f, 1.3f, 0.56f, 2.1f, 0.10f, 0.05f, 0.26f, 0.26f, 0.24f, 0.80f, 0.40f, 0.26f, 1.9f, 0.40f, 2.2f, 2.2f, 2.0f, 1.1f, 0.9f, 0.7f, 0.10f, 1.4f },
                                                         { 0.38f, 0.19f, 0.18f, 0.045f, 0.32f, 0.34f, 0.26f, 1.4f, 1.1f, 0.9f, 0.30f, 1.0f, 0.06f, 0.04f, 0.19f, 0.60f, 0.12f, 0.45f, 0.20f, 0.16f, 1.1f, 0.25f, 0.9f, 1.8f, 0.8f, 0.9f, 0.7f, 0.5f, 0.06f, 1.2f } };
        glide (push, dbToGain (drive->get()), n);
        glide (out, dbToGain (gain->get()), n);
        glide (wet, room->get() * 0.01f, n);
        glide (away, roomSize->get() * 0.01f, n);
        if (const float was = sky; glide (sky, bright->get(), n), sky != was) skyTone = Svf::Coefficients::make (Svf::Type::highShelf, rate, 5500, 0.6, sky);
        if (const float s = bite[0], c = bite[1]; glide (bite[0], snareBite->get() * 0.01f, n), glide (bite[1], cymbalBite->get() * 0.01f, n), s != bite[0] || c != bite[1]) sharpen();
        const float hit = attack->get() * 0.01f;
        const int style = kit->getIndex();
        const float dt = 1.0f / (float) rate, fade = onePole (4.0f, rate);
        // Everything is placed as the audience hears it and turned round at the end; the user's own sounds keep their sides.
        const bool turned = view->getIndex() == 0;
        float a[kRun] {}, b[kRun] {}, send[kRun] {};
        float c[kRun] {}, d[kRun] {};   // the cymbals, so that no kick turns them down

        for (int p = 0; p < numPieces; ++p)
        {
            auto& slot = slots[(size_t) p];
            auto& h = hits[(size_t) p];
            if (slot.takeNew()) h.on = false;
            if (! h.on) continue;

            const float ratio = std::pow (2.0f, tune[p]->get() / 12.0f), length = decay[p]->get() * 0.01f;
            const float loud = dbToGain (level[p]->get()) * kTrim[p] * h.velocity * h.velocity;
            static constexpr float kPitch[numPieces] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0.82f, 1.3f, 1.9f, 1, 1.12f, 0.86f, 1.18f, 0.78f, 1.22f, 1, 1.14f, 1.35f, 0.92f, 0.88f, 0.94f, 0.62f, 0.80f, 1.0f, 1.6f, 0.52f };
            const int like = kinOf (p);
            const float pitch = ratio * kPitch[p];
            const float gl = loud * std::sqrt (0.5f * (1.0f - kPan[p])) * 1.414f, gr = loud * std::sqrt (0.5f * (1.0f + kPan[p])) * 1.414f;
            const float tau = kLength[style][p] * length / 4.6f;
            const auto* bites = teethFor (p);

            float* const first = isMetal (p) ? c : a; float* const second = isMetal (p) ? d : b;

            if (auto* s = slot.playing.get())   // the user's own sound
            {
                const double step = s->rate / rate * ratio;
                const float* dl = s->audio.getReadPointer (0);
                const float* dr = s->audio.getReadPointer (1);
                const float shorter = length >= 0.995f ? 0.0f : 4.6f / (length * (float) (s->length / s->rate));
                for (int i = 0; i < n && h.on; ++i)
                {
                    if (h.position >= s->length - 1) { h.on = false; break; }
                    const int at = (int) h.position;
                    const float t = (float) (h.position - at);
                    if (h.choked) h.choke -= fade * h.choke;
                    const float g = loud * h.choke * std::exp (-h.t * shorter) * (1.0f + hit * std::exp (-h.t * 110.0f));
                    float x = Sample::hermite (dl, at, s->length, t), y = Sample::hermite (dr, at, s->length, t);
                    if (bites != nullptr) { x = chew (x * kHot, *bites, h.bite[0], h.bite[1]) / kHot; y = chew (y * kHot, *bites, h.bite[2], h.bite[3]) / kHot; }
                    x *= g; y *= g;
                    first[i] += turned ? y : x; second[i] += turned ? x : y; send[i] += 0.5f * (x + y);
                    h.position += step; h.t += dt;
                    if (h.choke < 1.0e-3f) h.on = false;
                }
                continue;
            }

            Svf::Coefficients c1, c2, c3;
            design (style, like, pitch, c1, c2, c3);
            for (int i = 0; i < n; ++i)
            {
                float x = style == electronic ? electronicHit (like, h, pitch, tau, dt, c1, c2) : acousticHit (style == metal, like, h, pitch, tau, dt, c1, c2, c3);
                if (bites != nullptr) x = chew (x * kHot, *bites, h.bite[0], h.bite[1]) / kHot;
                if (h.choked) h.choke -= fade * h.choke;
                x *= h.choke * juce::jmin (1.0f, h.t * 5000.0f) * (1.0f + 0.8f * hit * std::exp (-h.t * 110.0f));
                first[i] += x * gl; second[i] += x * gr;
                send[i] += x * loud * (isKick (p) ? 0.35f : isMetal (p) ? 0.5f : 1.0f);
                h.t += dt;
            }
            if (h.t > 0.05f && (std::exp (-h.t / tau) < 3.0e-5f || h.choke < 1.0e-3f))
                h.on = false;
        }

        playRecorded (a, b, c, d, send, n);
        playThumps (a, b, n);

        // The room: a small one and a hall, blended, through microphones that are squeezed hard so that it breathes.
        const float close = std::cos (away * juce::MathConstants<float>::halfPi), wide = std::sin (away * juce::MathConstants<float>::halfPi);
        const float grab = onePole (3.0f, rate), breathe = onePole (180.0f, rate);
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0, u = 0, w = 0;
            space.process (send[i] * close, x, y);
            hall.process (send[i] * wide, u, w);
            x = roomLeft.process (x + 0.8f * u, roomTone); y = roomRight.process (y + 0.8f * w, roomTone);
            const float over = juce::jmax (0.0f, gainToDb (juce::jmax (std::abs (x), std::abs (y)) + 1.0e-6f) + 26.0f) * 0.7f;
            roomCrush += (over > roomCrush ? grab : breathe) * (over - roomCrush);
            const float g = wet * 1.6f * dbToGain (7.0f - roomCrush);
            a[i] += g * x; b[i] += g * y;
        }

        // Punch: a compressor that lets the stick through, mixed in under the kit.
        if (const float amount = punch->get() * 0.01f; amount > 0)
        {
            const float up = onePole (6.0f, rate), down = onePole (110.0f, rate);
            for (int i = 0; i < n; ++i)
            {
                const float over = juce::jmax (0.0f, gainToDb (juce::jmax (std::abs (a[i] + c[i]), std::abs (b[i] + d[i]))) + 24.0f) * 0.75f;
                squeeze += (over > squeeze ? up : down) * (over - squeeze);
                const float g = 1.0f + amount * (dbToGain (9.0f - squeeze) - 0.45f);
                a[i] *= g; b[i] *= g; c[i] *= g; d[i] *= g;
            }
        }

        if (std::abs (sky) > 0.01f)
            for (int i = 0; i < n; ++i) 
            {
                a[i] = skyLeft.process (a[i], skyTone); b[i] = skyRight.process (b[i], skyTone);
                c[i] = skyLeftCymbals.process (c[i], skyTone); d[i] = skyRightCymbals.process (d[i], skyTone);
            }

        // However hard everything is hit, it stays clean: only Drive distorts, and it leaves the level of quiet parts.
        skinsGuard.process (a, b, n); cymbalsGuard.process (c, d, n);
        const float lift = std::sqrt (push), dirt = 1.0f - 1.0f / push;
        auto shape = [&] (float x) { return lift * (x + dirt * (std::tanh (push * x) / push - x)); };
        for (int i = 0; i < n; ++i)
        {
            (turned ? r : l)[i] += out * (shape (a[i]) + shape (c[i]));
            (turned ? l : r)[i] += out * (shape (b[i]) + shape (d[i]));
        }
    }

    void design (int style, int p, float ratio, Svf::Coefficients& c1, Svf::Coefficients& c2, Svf::Coefficients& c3) const
    {
        using T = Svf::Type;
        auto make = [this, ratio] (T t, double f, double q) { return Svf::Coefficients::make (t, rate, f * ratio, q); };
        if (style == electronic)
        {
            if (p == snare)       c1 = make (T::highPass, 1400, 0.7);
            else if (p == clap)   c1 = make (T::bandPass, 1300, 1.3);
            else if (p != kick && p != lowTom && p != highTom)
            {
                c1 = make (T::highPass, p >= crash ? 3800 : 7000, 0.8);
                c2 = make (T::bandPass, p >= crash ? 6500 : 10000, 0.7);
            }
            return;
        }
        const bool heavy = style == metal;
        switch (p)
        {
            case kick:       c1 = make (T::bandPass, heavy ? 4600 : 2600, 0.9); break;
            case snare:      c1 = make (T::highPass, heavy ? 2200 : 1700, 0.7); c2 = make (T::bandPass, heavy ? 5200 : 4200, 0.6); c3 = make (T::bandPass, 1100, 0.7); break;
            case clap:       c1 = make (T::bandPass, 1300, 1.3); break;
            case lowTom:
            case highTom:    c1 = make (T::bandPass, heavy ? 3400 : 2200, 0.8); break;
            case closedHat:
            case openHat:    c1 = make (T::highPass, 5200, 0.7); c2 = make (T::bandPass, 8600, 0.8); c3 = make (T::bandPass, 3600, 2.0); break;
            case ride:       c1 = make (T::highPass, 4200, 0.7); c2 = make (T::bandPass, 7200, 0.7); c3 = make (T::bandPass, 3100, 3.0); break;
            case china:      c1 = make (T::highPass, 1300, 0.7); c2 = make (T::bandPass, 3600, 0.6); c3 = make (T::bandPass, 1700, 2.0); break;
            default:         c1 = make (T::highPass, 2400, 0.7); c2 = make (T::bandPass, 5600, 0.5); c3 = make (T::bandPass, 3000, 1.5); break;
        }
    }

    /** Skins ring at several pitches that are not harmonics, high ones shorter;
        sticks and snare wires are short, filtered noise. */
    float acousticHit (bool heavy, int p, Hit& h, float ratio, float tau, float dt,
                       const Svf::Coefficients& c1, const Svf::Coefficients& c2, const Svf::Coefficients& c3) noexcept
    {
        static constexpr float kSkin[5] = { 1.0f, 1.593f, 2.136f, 2.296f, 2.653f };
        const float t = h.t, env = std::exp (-t / tau), white = source.next();
        auto partial = [&] (int k, float hz) { h.phase[k] += hz * ratio * dt; h.phase[k] -= std::floor (h.phase[k]); return sine (h.phase[k]); };
        const float hard = 0.4f + 0.6f * juce::jmin (1.2f, h.velocity + 0.006f * hardness->get());   // hit harder, it is also brighter

        switch (p)
        {
            case kick:
            {
                const float body = partial (0, (heavy ? 56.0f : 54.0f) * (1.0f + (heavy ? 1.6f : 1.1f) * std::exp (-t * 55.0f)));
                const float shell = partial (1, 104.0f) * std::exp (-t / (tau * 0.35f));
                const float beater = h.a.process (white, c1) * std::exp (-t * (heavy ? 260.0f : 190.0f));
                const float knock = partial (2, (heavy ? 3400.0f : 1500.0f)) * std::exp (-t * 420.0f);
                return 1.05f * body * env + 0.28f * shell + hard * ((heavy ? 2.4f : 1.3f) * beater + (heavy ? 0.5f : 0.25f) * knock);
            }
            case snare:
            {
                const float f = (heavy ? 214.0f : 186.0f) * (1.0f + 0.25f * std::exp (-t * 90.0f));
                float skin = 0;
                for (int k = 0; k < 5; ++k)
                    skin += partial (k, f * kSkin[k]) * (k == 0 ? 0.55f : 0.24f) * std::exp (-t * (1.0f + 0.9f * (float) k) / (tau * 0.42f));
                const float wires = (0.55f * h.a.process (white, c1) + 0.9f * h.b.process (white, c2)) * (0.75f * env + 0.5f * std::exp (-t * 45.0f));
                const float crack = h.c.process (white, c3) * std::exp (-t * 210.0f);
                return 0.95f * skin + 0.8f * wires + hard * 1.6f * crack;
            }
            case clap:
            {
                const float burst = t < 0.030f ? std::exp (-std::fmod (t, 0.010f) * 260.0f) : 0.75f * std::exp (-(t - 0.030f) / tau);
                return 2.0f * h.a.process (white, c1) * burst;
            }
            case lowTom: case highTom:
            {
                const float f = (p == lowTom ? 88.0f : 142.0f) * (1.0f + 0.22f * std::exp (-t * 22.0f));
                float skin = 0;
                for (int k = 0; k < 4; ++k)
                    skin += partial (k, f * kSkin[k]) * (k == 0 ? 0.85f : 0.26f) * std::exp (-t * (1.0f + 1.4f * (float) k) / tau);
                return skin + hard * (heavy ? 1.3f : 0.8f) * h.a.process (white, c1) * std::exp (-t * 170.0f);
            }
            default:
            {
                // Metal: a cloud of clashing tones, shimmer that fades first
                // and a body that stays.
                static constexpr float kPlate[6] = { 317.0f, 469.0f, 623.0f, 817.0f, 1103.0f, 1499.0f };
                const float size = p == crash ? 0.93f : p == china ? 0.71f : p == ride ? 1.22f : 1.45f;
                float plate = 0;
                for (int k = 0; k < 6; ++k)
                {
                    h.phase[k] += kPlate[k] * size * ratio * dt * (1.0f + 0.35f * plate); h.phase[k] -= std::floor (h.phase[k]);
                    plate += h.phase[k] < 0.5f ? 0.17f : -0.17f;
                }
                const float rough = plate * (0.55f + 0.9f * white) + 0.45f * white;
                const float shimmer = h.a.process (rough, c1) * std::exp (-t * 2.2f / tau);
                const float wash = h.b.process (rough, c2) * env;
                const float ring = h.c.process (plate, c3) * std::exp (-t * 1.3f / tau);
                const float strike = white * std::exp (-t * 320.0f) * hard;
                if (p == ride)  return 0.35f * shimmer + 0.45f * wash + 1.5f * ring + 0.35f * strike;
                if (p == china) return 0.55f * shimmer + 1.5f * wash + 0.8f * ring + 0.4f * strike;
                if (p == crash) return 0.7f * shimmer + 1.25f * wash + 0.45f * ring + 0.3f * strike;
                return 0.9f * shimmer + 1.2f * wash + 0.35f * ring + 0.25f * strike;
            }
        }
    }

    float electronicHit (int p, Hit& h, float ratio, float tau, float dt, const Svf::Coefficients& c1, const Svf::Coefficients& c2) noexcept
    {
        static constexpr float kMetal[6] = { 263.0f, 400.0f, 421.0f, 474.0f, 587.0f, 845.0f };
        const float t = h.t, env = std::exp (-t / tau);
        auto tone = [&] (int k, float hz) { h.phase[k] += hz * dt; h.phase[k] -= std::floor (h.phase[k]); return sine (h.phase[k]); };
        switch (p)
        {
            case kick:
                return tone (0, ratio * (48.0f + 110.0f * std::exp (-t * 38.0f) + 260.0f * std::exp (-t * 190.0f))) * env
                       + 0.25f * source.next() * std::exp (-t * 900.0f);
            case snare:
                return 0.6f * (tone (0, ratio * (185.0f + 60.0f * std::exp (-t * 60.0f))) + 0.5f * tone (1, ratio * 330.0f)) * std::exp (-t / (tau * 0.55f))
                       + 0.75f * h.a.process (source.next(), c1) * env;
            case clap:
            {
                // Three quick claps, then the room.
                const float burst = t < 0.030f ? std::exp (-std::fmod (t, 0.010f) * 260.0f) : 0.75f * std::exp (-(t - 0.030f) / tau);
                return 2.0f * h.a.process (source.next(), c1) * burst;
            }
            case lowTom: case highTom:
                return tone (0, ratio * (p == lowTom ? 92.0f : 150.0f) * (1.0f + 0.7f * std::exp (-t * 28.0f))) * env
                       + 0.08f * source.next() * std::exp (-t * 120.0f);
            default:
            {
                float plate = 0;
                for (int k = 0; k < 6; ++k)
                {
                    h.phase[k] += kMetal[k] * ratio * (p >= crash ? 1.31f : 1.0f) * dt; h.phase[k] -= std::floor (h.phase[k]);
                    plate += h.phase[k] < 0.5f ? 0.16f : -0.16f;
                }
                const float noisy = source.next() * (p >= crash ? 0.8f : 0.35f);
                return 1.3f * h.b.process (h.a.process (plate + noisy, c1), c2) * env;
            }
        }
    }

    juce::AudioParameterChoice* kit;
    juce::AudioParameterFloat *level[numPieces], *tune[numPieces], *decay[numPieces], *drive, *gain, *room;
    juce::AudioParameterChoice *kickModel, *snareModel, *tomModel, *cymbalModel, *view;
    std::array<Hit, numPieces> hits;
    std::array<SampleSlot, numPieces> slots;
    juce::AudioParameterFloat *closeMics, *overheads, *punch, *attack, *bright, *roomSize, *snareBite, *cymbalBite, *dynamics, *hardness, *warToms, *warDepth, *warPlayers;
    Space space, hall;
    std::array<Svf::Coefficients, 4> closeTone[2][4];
    Svf::Coefficients tickTone[2][4], overTone[2][2], skyTone, roomTone;
    Svf roomLeft, roomRight, skyLeft, skyRight, skyLeftCymbals, skyRightCymbals;
    PeakGuard skinsGuard, cymbalsGuard;
    Teeth teeth[2];   // snare, cymbals
    float bite[2] {}, away = 0, sky = 0, roomCrush = 0;
    Noise grit;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::CriticalSection loading;
    juce::ReferenceCountedArray<Recording> held;   // until the plugin goes: the audio thread may be playing them
    std::array<std::atomic<Recording*>, (size_t) kNumSounds> sounds {};
    std::array<Ring, 72> rings;
    std::array<Thump, 4> thumps;
    std::array<int, numPieces> turns {};
    juce::uint32 count = 0;
    bool hasRecordingsHere = false;
    Noise source;
    float push = 1, out = 1, wet = 0, squeeze = 0;
};

//==============================================================================
/** A recorded fingered bass guitar with an amp. */
class Bass final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "bass", "Grimroot", "Bass", "Bass", "Recorded bass guitars, from soft flatwounds to a metal grind", true }; }
    static constexpr int kStrings[4] = { 28, 33, 38, 43 };   // E A D G

    Bass() : Device (describeDevice())
    {
        section ("Strings");
        kind    = &choice ("strs", "Strings", { "Roundwound", "Flatwound" }, 0);
        mute    = &knob ("mute", "Palm Mute", 0, 100, 0, Unit::percent);
        finger  = &knob ("fing", "Finger", 0, 100, 40, Unit::percent);
        slide   = &knob ("gl", "Slide", 0, 400, 0, Unit::ms, 80);
        release = &knob ("r", "Release", 10, 1000, 70, Unit::ms, 150);
        tune    = &knob ("tune", "Tune", -12, 12, 0, Unit::semitones);
        mono    = &toggle ("mono", "One String", true);
        section ("Amp");
        grit    = &knob ("grit", "Grit", 0, 100, 10, Unit::percent);
        low     = &knob ("bass", "Bass", -12, 12, 0, Unit::dB);
        middle  = &knob ("mid", "Middle", -12, 12, 0, Unit::dB);
        treble  = &knob ("treb", "Treble", -12, 12, 0, Unit::dB);
        squash  = &knob ("comp", "Compress", 0, 100, 35, Unit::percent);
        gain    = &knob ("gain", "Gain", -36, 12, -3, Unit::dB);
        presets = { { "Classic Rock",  { { "grit", 25 }, { "mid", 2 }, { "comp", 45 } } },
                    { "Metal Grind",   { { "grit", 75 }, { "fing", 75 }, { "bass", 2 }, { "mid", -3 }, { "treb", 5 }, { "comp", 70 }, { "gain", -10 } } },
                    { "Metalcore Low (drop C)", { { "tune", -4 }, { "grit", 65 }, { "fing", 85 }, { "bass", 3 }, { "mid", -4 }, { "treb", 6 }, { "comp", 80 }, { "gain", -10 } } },
                    { "Punk Drive",    { { "grit", 50 }, { "fing", 90 }, { "mid", 4 }, { "treb", 4 }, { "comp", 60 }, { "gain", -7 } } },
                    { "Motown Mute",   { { "mute", 55 }, { "fing", 15 }, { "treb", -6 }, { "bass", 2 }, { "grit", 12 } } },
                    { "Velvet",        { { "strs", 1 }, { "fing", 10 }, { "comp", 40 } } },
                    { "Old Flats",     { { "strs", 1 }, { "fing", 30 }, { "mute", 25 }, { "mid", 2 }, { "grit", 8 }, { "comp", 45 } } },
                    { "Under the Ballad", { { "strs", 1 }, { "fing", 0 }, { "bass", 2 }, { "treb", -4 }, { "r", 180 }, { "comp", 55 } } },
                    { "Soft Slides",   { { "strs", 1 }, { "fing", 10 }, { "gl", 90 }, { "mid", 3 }, { "r", 140 } } },
                    { "Round and Deep", { { "fing", 5 }, { "treb", -10 }, { "bass", 4 }, { "grit", 0 }, { "comp", 50 } } },
                    { "Fretless Slide", { { "gl", 90 }, { "fing", 20 }, { "mid", 3 }, { "treb", -2 } } } };
        startTimer (100);
    }
    ~Bass() override   { stopTimer(); }
    double getTailLengthSeconds() const override   { return 0.006 * release->get() + 0.1; }

private:
    struct Voice
    {
        int note = 40; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp;
        const Recording* sound = nullptr;
        const Recording::Layer* layer = nullptr;
        Recording::Take take;
        double position = 0;
        float pitch = 40, loud = 1, t = 0, dull = 0, damp = 0;
        Touched hand;
        DelayLine string;    // when the recordings are not here
        float last = 0;
        int pluck = 0;
    };

    void prepare() override
    {
        here = RecordingLibrary::installed();
        if (here) load();
        for (auto& v : voices.list) v.string.prepare ((int) (rate / 15.0));
    }
    void clear() override
    {
        voices.stop(); lastPitch = -1; turn = 0; source = {}; squeeze = 0; level = dbToGain (gain->get());
        for (auto& f : tone) f.reset();
        for (auto& v : voices.list) { v.layer = nullptr; v.string.clear(); v.hand = {}; }
        touches.clear(); told = {};
    }

    void timerCallback() override   { if (here) load(); }
    void load()
    {
        const auto k = (size_t) kind->getIndex();
        const juce::ScopedLock sl (loading);
        if (sounds[k].load() != nullptr) return;
        kept.add (library->get (k == 0 ? "bass-fingered" : "bass-soft").get());
        sounds[k].store (kept.getLast().get(), std::memory_order_release);
    }
    const Recording* ready()
    {
        if (! here) return nullptr;
        if (isNonRealtime()) load();
        const auto* s = sounds[(size_t) kind->getIndex()].load (std::memory_order_acquire);
        if (s != nullptr && isNonRealtime()) RecordingLibrary::wait (*s);
        return s != nullptr && s->ready.load (std::memory_order_acquire) && s->found ? s : nullptr;
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        if (followTouch (touches, told, voices, m)) return;
        if (m.isNoteOn() && mono->get())
            for (auto& v : voices.list) if (v.amp.active() && v.held) { v.held = false; v.amp.release(); }
        voices.handle (m, [this] (Voice& v, bool) { begin (v); });
    }

    void begin (Voice& v)
    {
        using namespace Aerion;
        v.hand.begin (std::exchange (told, {}));
        const int note = juce::jmin (120, v.note + v.hand.touch.lift);
        v.damp = juce::jmax (mute->get() * 0.01f, v.hand.touch.has (Touch::dead) ? 0.9f : v.hand.touch.has (Touch::palm) ? 0.6f : 0.0f);
        v.pitch = slide->get() > 0.5f && lastPitch >= 0 ? lastPitch : (float) v.note;
        lastPitch = (float) v.note;
        v.t = 0; v.position = 0; v.layer = nullptr; v.pluck = 0; v.dull = 0; v.last = 0;
        v.amp.value = 0;
        const auto* sound = ready(); v.sound = sound;
        if (sound != nullptr)
        {
            // The recorded note nearest to this one, as hard as it is played.
            int nearest = 1000, strengths = 0;
            for (auto& l : sound->layers) nearest = std::abs (l.note - note) < std::abs (nearest - note) ? l.note : nearest;
            for (auto& l : sound->layers) if (l.note == nearest) ++strengths;
            int want = juce::jlimit (0, strengths - 1, (int) (v.velocity * (float) strengths));
            for (auto& l : sound->layers) if (l.note == nearest && want-- == 0) v.layer = &l;
            v.take = v.layer->takes[(size_t) (++turn % (int) v.layer->takes.size())];
            v.loud = dbToGain (-v.layer->level) * (0.25f + 0.75f * v.velocity) * 0.9f;
            if (v.hand.touch.has (Touch::soft)) v.position = 0.02 * sound->rate;   // the finger's own sound is left out
        }
        else if (! here)
        {
            v.string.clear();
            v.pluck = (int) (rate / noteHz ((float) note + tune->get()));
            v.loud = 0.25f + 0.75f * v.velocity;
        }
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (level, dbToGain (gain->get()), n);
        const auto rates = Envelope::rates (0.5f, 1, 1, release->get(), rate);
        const float move = slide->get() > 0.5f ? 1.0f - std::pow (1.0f - onePole (slide->get() * 0.33f, rate), (float) n) : 1.0f;
        const float dt = 1.0f / (float) rate, click = finger->get() * 0.01f;
        float x[kRun] {};

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            v.pitch += move * ((float) v.note - v.pitch);
            using namespace Aerion;
            const float damp = juce::jmax (v.damp, mute->get() * 0.01f);
            const float open = damp > 0 ? 1.0f - std::exp (-juce::MathConstants<float>::twoPi * (3500.0f * std::pow (0.08f, damp)) / (float) rate) : 1.0f;
            const float pitch = v.pitch + (float) v.hand.touch.lift + v.hand.move (n, rate, v.t) + tune->get() + voices.bend + voices.modWheel * 0.25f * std::sin (v.t * 34.0f);
            const float snap = v.hand.touch.has (Touch::pop) ? 2.6f : v.hand.touch.has (Touch::slap) ? 1.6f : v.hand.touch.has (Touch::soft | Touch::pure) ? -0.4f : 0.0f;
            if (v.hand.gone()) { v.amp.stop(); v.held = false; continue; }
            const auto* sound = v.sound;
            const double step = v.layer != nullptr ? sound->rate / rate * std::pow (2.0, ((double) pitch - v.layer->note - v.take.cents * 0.01) / 12.0) : 0.0;
            const float period = (float) rate / noteHz (pitch);
            for (int i = 0; i < n; ++i)
            {
                float s = 0;
                if (v.layer != nullptr)
                {
                    const int at = (int) v.position;
                    if (at >= v.take.length - 1) { v.amp.stop(); v.held = false; break; }
                    s = sound->at (v.take, 0, at, (float) (v.position - at));
                    v.position += step;
                }
                else if (! here)
                {
                    const float back = v.string.read (juce::jmin (period, (float) v.string.mask - 2.0f) - 1.5f);
                    v.last += 0.55f * (back - v.last);
                    s = 0.996f * v.last;
                    if (v.pluck > 0) { --v.pluck; s += 0.5f * source.next(); }
                    v.string.push (s);
                }
                // A muted string is darker and shorter. The finger is the bright first instant.
                v.dull += open * (s - v.dull);
                const float quick = std::exp (-v.t * 55.0f);
                s = v.dull * std::exp (-v.t * 9.0f * damp) + (s - v.dull) * quick * damp * click;
                s = v.hand.colour (s, (float) rate / period, rate) * v.hand.gain (v.t, rate);
                x[i] += s * v.loud * juce::jmax (0.0f, 1.0f + (0.9f * (click - 0.4f) + snap) * quick) * v.amp.next (rates);
                v.t += dt;
                if (! v.amp.active()) break;
            }
        }

        // The amp: the lows stay clean under the distortion, as with a real bass rig.
        const float dirt = grit->get() * 0.01f, push = 1.0f + 45.0f * dirt * dirt, hold = squash->get() * 0.01f;
        using T = Svf::Type;
        const auto split = Svf::Coefficients::make (T::highPass, rate, 180, 0.7), cab = Svf::Coefficients::make (T::lowPass, rate, 4800, 0.8);
        const auto c1 = Svf::Coefficients::make (T::lowShelf, rate, 110, 0.7, low->get()), c2 = Svf::Coefficients::make (T::bell, rate, 700, 0.7, middle->get()),
                   c3 = Svf::Coefficients::make (T::highShelf, rate, 2200, 0.7, treble->get() + 12.0 * (click - 0.4));
        const float up = onePole (4.0f, rate), down = onePole (160.0f, rate);
        for (int i = 0; i < n; ++i)
        {
            float s = x[i];
            const float over = juce::jmax (0.0f, gainToDb (std::abs (s)) + 26.0f) * 0.7f;
            squeeze += (over > squeeze ? up : down) * (over - squeeze);
            s *= dbToGain (hold * (10.0f - squeeze));
            const float top = tone[0].process (s, split);
            const float dirty = tone[1].process (std::tanh (top * push + 0.15f * dirt) - std::tanh (0.15f * dirt), cab);
            s = s * (1.0f - 0.45f * dirt) + dirty * dirt * 0.55f;
            s = tone[4].process (tone[3].process (tone[2].process (s, c1), c2), c3);
            s = std::tanh (s * level * 1.15f);
            l[i] += s; r[i] += s;
        }
    }

    juce::AudioParameterFloat *mute, *finger, *slide, *release, *tune, *grit, *low, *middle, *treble, *squash, *gain;
    juce::AudioParameterBool* mono;
    juce::AudioParameterChoice* kind;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::ReferenceCountedArray<Recording> kept;
    std::array<std::atomic<Recording*>, 2> sounds {};
    juce::CriticalSection loading;
    Voices<Voice, 6> voices;
    Aerion::Touch::Pending touches;
    Aerion::Touch::Note told;       // of the note that is starting
    Svf tone[5];
    Noise source;
    int turn = 0;
    float lastPitch = -1, squeeze = 0, level = 1;
    bool here = false;
};
}
