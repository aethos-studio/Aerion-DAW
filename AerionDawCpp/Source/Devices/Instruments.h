#pragma once
#include "Device.h"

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

//==============================================================================
class Synth final : public Device
{
public:
    static Info describeDevice()   { return { "synth", "Synth", "Synth", "Two oscillators, unison, filter and LFO", true }; }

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
        section ("Voice");
        glideMs  = &knob ("gl", "Glide", 0, 1000, 0, Unit::ms, 150);
        mono     = &toggle ("mono", "Mono", false);
        gain     = &knob ("gain", "Gain", -36, 12, -6, Unit::dB);

        presets = {
            { "Sub Bass",     { { "w1", 3 }, { "l2", 0 }, { "sub", 60 }, { "cut", 400 }, { "env", 0 }, { "as", 100 }, { "ar", 90 }, { "mono", 1 }, { "gl", 40 }, { "gain", -4 } } },
            { "Reese Bass",   { { "det", 30 }, { "uni", 3 }, { "f2", 18 }, { "l2", 100 }, { "cut", 700 }, { "res", 20 }, { "env", 10 }, { "sub", 40 }, { "mono", 1 }, { "gl", 60 } } },
            { "Acid",         { { "w1", 0 }, { "l2", 0 }, { "cut", 350 }, { "res", 78 }, { "env", 55 }, { "fd", 220 }, { "fs", 0 }, { "mono", 1 }, { "gl", 45 } } },
            { "Super Saw",    { { "uni", 7 }, { "det", 32 }, { "p2", 12 }, { "l2", 45 }, { "cut", 11000 }, { "ar", 350 }, { "gain", -9 } } },
            { "Warm Pad",     { { "uni", 3 }, { "det", 18 }, { "l2", 80 }, { "cut", 1400 }, { "env", 20 }, { "fa", 900 }, { "fs", 60 }, { "aa", 700 }, { "as", 90 }, { "ar", 1500 }, { "lc", 12 }, { "lr", 0.3f }, { "gain", -8 } } },
            { "Pluck",        { { "w1", 1 }, { "cut", 700 }, { "env", 60 }, { "fd", 180 }, { "fs", 0 }, { "ad", 350 }, { "as", 0 }, { "ar", 250 } } },
            { "Soft Keys",    { { "w1", 2 }, { "w2", 3 }, { "p2", 12 }, { "l2", 35 }, { "cut", 3000 }, { "ad", 1600 }, { "as", 25 }, { "ar", 350 } } },
            { "Lead",         { { "w1", 1 }, { "l2", 70 }, { "uni", 2 }, { "det", 10 }, { "cut", 5000 }, { "res", 25 }, { "lp", 12 }, { "mono", 1 }, { "gl", 70 } } } };
    }
    double getTailLengthSeconds() const override   { return 0.002 * ar->get() + 0.05; }

private:
    static constexpr int kMaxUnison = 7;
    struct Voice
    {
        int note = 60; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp, mod;
        float pitch = 60;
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

    void clear() override
    {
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
        const double q = kind == 1 ? 0.6 + 5.0 * resonance * resonance : 0.6 + 11.0 * resonance * resonance;

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            v.pitch += slide * ((float) v.note - v.pitch);
            const float pitch = v.pitch + voices.bend + vibrato;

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
                a = v.a[0].process (a + centre, c); b = v.a[1].process (b + centre, c);
                if (kind == 1) { a = v.b[0].process (a, c); b = v.b[1].process (b, c); }
                v.mod.next (modRates);
                const float g = loud * v.amp.next (ampRates);
                l[i] += a * g; r[i] += b * g;
            }
        }
    }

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
class Sampler final : public Device
{
public:
    static Info describeDevice()   { return { "sampler", "Sampler", "Sampler", "Drop in any sound and play it on the keys", true }; }

    struct Sample : juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<Sample>;
        juce::AudioBuffer<float> audio;   // stereo, two spare samples at the end
        int length = 0;
        double rate = 44100;
    };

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
        presets = { { "One Shot", { { "shot", 1 } } }, { "Looped Pad", { { "loop", 1 }, { "a", 400 }, { "r", 1200 } } } };
    }
    double getTailLengthSeconds() const override   { return 0.002 * release->get() + 0.05; }

    bool usesMediaFile() const override        { return true; }
    juce::File getMediaFile() const override   { return file; }

    /** Loads a sound (message thread). The one playing now stays until it is ready. */
    bool setMediaFile (const juce::File& f) override
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
            return false;

        Sample::Ptr s = new Sample();
        s->rate = reader->sampleRate;
        s->length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * kMaxSeconds));
        s->audio.setSize (2, s->length + 2);
        s->audio.clear();
        reader->read (&s->audio, 0, s->length, 0, true, true);
        if (reader->numChannels == 1)
            s->audio.copyFrom (1, 0, s->audio, 0, 0, s->length);

        file = f;
        use (s);
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        return true;
    }

    /** What is loaded now, for the waveform (message thread). */
    Sample::Ptr getSample() const              { return loaded; }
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

    void saveExtra (juce::XmlElement& xml) const override
    {
        if (file != juce::File())
            xml.setAttribute ("file", file.getFullPathName());
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        const auto path = xml.getStringAttribute ("file");
        if (path == file.getFullPathName() && loaded != nullptr)
            return;
        if (path.isEmpty() || ! juce::File::isAbsolutePath (path) || ! setMediaFile (juce::File (path)))
        {
            file = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();   // shown as missing
            use (nullptr);
        }
    }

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
            v.position = playing == nullptr ? 0.0 : (double) (reverse->get() ? b : a) * (playing->length - 1);
            v.amp.value = 0;
            v.filter[0].reset(); v.filter[1].reset();
        });
    }

    void takeNew()
    {
        const juce::SpinLock::ScopedTryLockType lock (swap);
        if (lock.isLocked() && changed)
        {
            playing = next;   // `retired` still holds the old one
            changed = false;
            for (auto& v : voices.list) { v.amp.stop(); v.held = false; }
        }
    }

    static float hermite (const float* d, int i, int length, float t) noexcept
    {
        const float y0 = d[juce::jmax (0, i - 1)], y1 = d[i], y2 = d[juce::jmin (length, i + 1)], y3 = d[juce::jmin (length, i + 2)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        takeNew();
        glide (level, dbToGain (gain->get()), n);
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
                float x = hermite (dl, at, playing->length, t), y = hermite (dr, at, playing->length, t);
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
    juce::File file;
    Sample::Ptr loaded, next, playing;
    juce::ReferenceCountedArray<Sample> retired;
    juce::SpinLock swap;
    bool changed = false;
    Voices<Voice, 24> voices;
    float level = 1;
};

//==============================================================================
/** Synthesised drums on the General MIDI notes. */
class Drums final : public Device
{
public:
    static Info describeDevice()   { return { "drums", "Drums", "Drums", "Eight drum sounds, ready to play", true }; }

    enum Piece { kick, snare, clap, closedHat, openHat, lowTom, highTom, crash, numPieces };

    Drums() : Device (describeDevice())
    {
        static const char* names[] = { "Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Low Tom", "High Tom", "Crash" };
        static const float decays[] = { 380, 190, 180, 45, 320, 340, 260, 1400 };
        for (int i = 0; i < numPieces; ++i)
        {
            const juce::String id ("d" + juce::String (i)), name (names[i]);
            section (name);
            level[i] = &knob ((id + "l").toRawUTF8(), (name + " Level").toRawUTF8(), -36, 6, i == crash ? -8.0f : i >= closedHat && i <= openHat ? -6.0f : 0.0f, Unit::dB, -8);
            tune[i]  = &knob ((id + "t").toRawUTF8(), (name + " Tune").toRawUTF8(), -12, 12, 0, Unit::semitones);
            decay[i] = &knob ((id + "d").toRawUTF8(), (name + " Decay").toRawUTF8(), 15, 4000, decays[i], Unit::ms, 350);
        }
        section ("Output");
        drive = &knob ("drive", "Drive", 0, 24, 3, Unit::dB);
        gain  = &knob ("gain", "Gain", -36, 12, -3, Unit::dB);
        presets = { { "Long 808", { { "d0d", 1800 }, { "d0t", -3 }, { "d1d", 150 }, { "drive", 8 } } },
                    { "Tight House", { { "d0d", 260 }, { "d0t", 1 }, { "d3d", 35 }, { "d4d", 220 }, { "drive", 5 } } },
                    { "Lo-Fi", { { "d0t", -2 }, { "d1t", -4 }, { "d2t", -3 }, { "d3t", -5 }, { "d4t", -5 }, { "drive", 14 }, { "gain", -8 } } } };
    }
    double getTailLengthSeconds() const override   { return 4.0; }

    static int pieceFor (int note)
    {
        switch (note)
        {
            case 35: case 36: return kick;
            case 37: case 38: case 40: return snare;
            case 39: return clap;
            case 42: case 44: return closedHat;
            case 46: return openHat;
            case 41: case 43: case 45: return lowTom;
            case 47: case 48: case 50: return highTom;
            case 49: case 51: case 52: case 53: case 55: case 57: case 59: return crash;
            default: return -1;
        }
    }

private:
    struct Hit { bool on = false; float velocity = 0, t = 0, phase = 0, phase2 = 0, choke = 1, metal[6] {}; bool choked = false; Svf a, b; };

    void clear() override   { for (auto& h : hits) h = {}; source = {}; push = dbToGain (drive->get()); out = dbToGain (gain->get()); }

    void handleMidi (const juce::MidiMessage& m) override
    {
        if (m.isAllSoundOff()) { for (auto& h : hits) h.choked = true; return; }
        if (! m.isNoteOn()) return;   // drums ring out
        const int p = pieceFor (m.getNoteNumber());
        if (p < 0) return;
        if (p == closedHat) hits[openHat].choked = true;
        auto& h = hits[(size_t) p];
        h = {};
        h.on = true; h.velocity = m.getFloatVelocity();
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        static constexpr float kMetal[6] = { 263.0f, 400.0f, 421.0f, 474.0f, 587.0f, 845.0f };
        static constexpr float kPan[numPieces] = { 0, 0, 0.1f, 0.25f, 0.25f, -0.35f, 0.35f, -0.4f };
        static constexpr float kPi2 = juce::MathConstants<float>::twoPi;
        glide (push, dbToGain (drive->get()), n);
        glide (out, dbToGain (gain->get()), n);
        const float dt = 1.0f / (float) rate, fade = onePole (4.0f, rate);
        float a[kRun] {}, b[kRun] {};

        for (int p = 0; p < numPieces; ++p)
        {
            auto& h = hits[(size_t) p];
            if (! h.on) continue;
            const float ratio = std::pow (2.0f, tune[p]->get() / 12.0f), tau = decay[p]->get() * 0.001f / 4.6f;   // time to -40 dB
            const float loud = dbToGain (level[p]->get()) * h.velocity * h.velocity;
            const float gl = loud * std::sqrt (0.5f * (1.0f - kPan[p])) * 1.414f, gr = loud * std::sqrt (0.5f * (1.0f + kPan[p])) * 1.414f;

            Svf::Coefficients c1, c2;
            if (p == snare)                             { c1 = Svf::Coefficients::make (Svf::Type::highPass, rate, 1400.0 * ratio, 0.7); }
            else if (p == clap)                         { c1 = Svf::Coefficients::make (Svf::Type::bandPass, rate, 1300.0 * ratio, 1.3); }
            else if (p >= closedHat && p != lowTom && p != highTom)
            {
                c1 = Svf::Coefficients::make (Svf::Type::highPass, rate, (p == crash ? 3800.0 : 7000.0) * ratio, 0.8);
                c2 = Svf::Coefficients::make (Svf::Type::bandPass, rate, (p == crash ? 6500.0 : 10000.0) * ratio, 0.7);
            }

            auto sine = [&] (float& phase, float hz) { phase += hz * dt; phase -= std::floor (phase); return std::sin (phase * kPi2); };

            for (int i = 0; i < n; ++i)
            {
                const float t = h.t, env = std::exp (-t / tau);
                float x = 0;
                switch (p)
                {
                    case kick:
                        x = sine (h.phase, ratio * (48.0f + 110.0f * std::exp (-t * 38.0f) + 260.0f * std::exp (-t * 190.0f))) * env
                            + 0.25f * source.next() * std::exp (-t * 900.0f);
                        break;
                    case snare:
                        x = 0.6f * (sine (h.phase, ratio * (185.0f + 60.0f * std::exp (-t * 60.0f))) + 0.5f * sine (h.phase2, ratio * 330.0f)) * std::exp (-t / (tau * 0.55f))
                            + 0.75f * h.a.process (source.next(), c1) * env;
                        break;
                    case clap:
                    {
                        // Three quick claps, then the room.
                        const float burst = t < 0.030f ? std::exp (-std::fmod (t, 0.010f) * 260.0f) : 0.75f * std::exp (-(t - 0.030f) / tau);
                        x = 2.0f * h.a.process (source.next(), c1) * burst;
                        break;
                    }
                    case lowTom: case highTom:
                        x = sine (h.phase, ratio * (p == lowTom ? 92.0f : 150.0f) * (1.0f + 0.7f * std::exp (-t * 28.0f))) * env
                            + 0.08f * source.next() * std::exp (-t * 120.0f);
                        break;
                    default:
                    {
                        float metal = 0;
                        for (int k = 0; k < 6; ++k)
                        {
                            h.metal[k] += kMetal[k] * ratio * (p == crash ? 1.31f : 1.0f) * dt; h.metal[k] -= std::floor (h.metal[k]);
                            metal += h.metal[k] < 0.5f ? 0.16f : -0.16f;
                        }
                        const float noisy = source.next() * (p == crash ? 0.8f : 0.35f);
                        x = 1.3f * h.b.process (h.a.process (metal + noisy, c1), c2) * env;
                        break;
                    }
                }
                if (h.choked) h.choke -= fade * h.choke;
                x *= h.choke * juce::jmin (1.0f, t * 4000.0f);
                a[i] += x * gl; b[i] += x * gr;
                h.t += dt;
            }
            if (h.t > 0.05f && (std::exp (-h.t / tau) < 1.0e-4f || h.choke < 1.0e-3f))
                h.on = false;
        }

        // Drive rounds the loud parts off and leaves the level of quiet ones.
        for (int i = 0; i < n; ++i)
        {
            l[i] += out * std::tanh (a[i] * push) * (1.0f / std::sqrt (push));
            r[i] += out * std::tanh (b[i] * push) * (1.0f / std::sqrt (push));
        }
    }

    juce::AudioParameterFloat *level[numPieces], *tune[numPieces], *decay[numPieces], *drive, *gain;
    std::array<Hit, numPieces> hits;
    Noise source;
    float push = 1, out = 1;
};
}
