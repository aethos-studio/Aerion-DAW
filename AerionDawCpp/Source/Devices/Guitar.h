#pragma once
#include "Device.h"
#include "Capture.h"

// For guitar and bass: an amplifier with its pedals and cabinet, and a tuner.
namespace Devices
{
/** Boost and gate pedals, a preamp of up to four valve-like stages, tone
    controls, a power stage, and a speaker with a microphone you can move. */
class Amp final : public Device
{
public:
    static Info describeDevice()   { return { "amp", "Ironmaw", "Guitar Amp", "Amp", "Amps for guitar and bass, with boost, gate, cabinet and mic" }; }

    static constexpr int kCapture = 6;   // the amp that is a capture of a real one
    enum Slot { cabSlot, captureSlot };
    enum Cab { open1x12, vintage4x12, modern4x12, bass8x10, ownCab, noCab };

    Amp() : Device (describeDevice())
    {
        section ("Gate");
        gateOn  = &toggle ("gon", "Gate On", false);
        gateThr = &knob ("gthr", "Gate Threshold", -80, -20, -52, Unit::dB);
        section ("Boost");
        boostOn    = &toggle ("bon", "Boost On", false);
        boostDrive = &knob ("bdrv", "Boost Drive", 0, 10, 2, Unit::none);
        boostTone  = &knob ("btone", "Boost Tone", 0, 10, 6, Unit::none);
        boostLevel = &knob ("blev", "Boost Level", 0, 24, 10, Unit::dB);
        section ("Amp");
        model    = &choice ("model", "Amp", { "Clean", "Crunch", "Classic Rock", "High Gain", "Modern Metal", "Bass", "Capture" }, 2);
        gain     = &knob ("gain", "Gain", 0, 10, 5);
        bass     = &knob ("bass", "Bass", 0, 10, 5);
        middle   = &knob ("mid", "Middle", 0, 10, 5);
        treble   = &knob ("treb", "Treble", 0, 10, 5);
        presence = &knob ("pres", "Presence", 0, 10, 5);
        depth    = &knob ("depth", "Depth", 0, 10, 4);
        volume   = &knob ("vol", "Volume", -36, 12, -6, Unit::dB);
        section ("Cabinet");
        cab      = &choice ("cab", "Cabinet", { "Open 1x12", "Vintage 4x12", "Modern 4x12", "Bass 8x10", "Your Own", "None" }, 1);
        mic      = &knob ("mic", "Mic Position", 0, 100, 30, Unit::percent);
        distance = &knob ("dist", "Mic Distance", 0, 100, 10, Unit::percent);
        room     = &knob ("room", "Room", 0, 100, 0, Unit::percent);

        presets = {
            { "Sparkling Clean",    { { "model", 0 }, { "gain", 3 }, { "treb", 6 }, { "mid", 4 }, { "cab", 0 }, { "room", 15 } } },
            { "Edge of Breakup",    { { "model", 1 }, { "gain", 3.5f }, { "cab", 0 }, { "room", 10 } } },
            { "Indie Crunch",       { { "model", 1 }, { "gain", 6 }, { "treb", 6 }, { "cab", 1 } } },
            { "Classic Rock Rhythm", { { "model", 2 }, { "gain", 5.5f }, { "mid", 6 }, { "cab", 1 } } },
            { "Hard Rock Lead",     { { "model", 3 }, { "gain", 5.5f }, { "mid", 7 }, { "bon", 1 }, { "bdrv", 3 }, { "cab", 1 }, { "room", 12 } } },
            { "Punk Wall",          { { "model", 2 }, { "gain", 8 }, { "mid", 6 }, { "treb", 6 }, { "cab", 1 } } },
            { "Thrash Rhythm",      { { "model", 3 }, { "gain", 6 }, { "bass", 6 }, { "mid", 3 }, { "treb", 6.5f }, { "bon", 1 }, { "bdrv", 1 }, { "gon", 1 }, { "cab", 1 } } },
            { "Metalcore Rhythm",   { { "model", 4 }, { "gain", 5 }, { "bass", 5 }, { "mid", 5.5f }, { "treb", 5.5f }, { "pres", 6 }, { "bon", 1 }, { "bdrv", 1 }, { "btone", 7 }, { "gon", 1 }, { "gthr", -48 }, { "cab", 2 } } },
            { "Low-Tuned Chug",     { { "model", 4 }, { "gain", 4.5f }, { "bass", 4 }, { "mid", 6.5f }, { "treb", 6 }, { "depth", 6 }, { "bon", 1 }, { "bdrv", 0 }, { "blev", 14 }, { "btone", 7 }, { "gon", 1 }, { "gthr", -44 }, { "cab", 2 }, { "mic", 22 } } },
            { "Melodic Metal Lead", { { "model", 4 }, { "gain", 6 }, { "mid", 7 }, { "treb", 5 }, { "bon", 1 }, { "bdrv", 4 }, { "cab", 1 }, { "mic", 45 }, { "room", 20 } } },
            { "Doom Wall",          { { "model", 2 }, { "gain", 10 }, { "bass", 8 }, { "mid", 5 }, { "treb", 4 }, { "bon", 1 }, { "bdrv", 9 }, { "btone", 3 }, { "cab", 1 }, { "mic", 55 } } },
            { "Bass: Clean",        { { "model", 5 }, { "gain", 2.5f }, { "cab", 3 }, { "mic", 40 } } },
            { "Bass: Rock Grind",   { { "model", 5 }, { "gain", 7 }, { "mid", 6 }, { "treb", 6.5f }, { "cab", 3 } } }
        };
    }

    int getNumMediaSlots() const override                     { return 2; }
    juce::File getMediaFile (int slot = 0) const override     { return slot == captureSlot ? captureFile : ownFile; }
    juce::String getMediaSlotName (int slot) const override   { return slot == captureSlot ? "Capture of an amp or pedal (.nam file), heard when Amp is Capture" : "Cabinet impulse response, heard when Cabinet is Your Own"; }
    /** An impulse response of a cabinet for "Your Own", or a capture. */
    bool setMediaFile (const juce::File& f, int slot = 0) override
    {
        if (slot == captureSlot)
        {
            const bool another = f.getFileName() != captureFile.getFileName();
            if (! loadCapture (f)) return false;
            if (another && captureHasCab())   // two cabinets in a row sound like a blanket
                cab->setValueNotifyingHost (cab->convertTo0to1 ((float) noCab));
            updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
            return true;
        }
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
            return false;

        juce::AudioBuffer<float> ir ((int) juce::jmin (2u, reader->numChannels), (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 0.5)));
        reader->read (&ir, 0, ir.getNumSamples(), 0, true, true);
        if (ir.getMagnitude (0, ir.getNumSamples()) <= 0.0f)
            return false;
        const double irRate = reader->sampleRate;
        convolution.loadImpulseResponse (std::move (ir), irRate, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::yes, juce::dsp::Convolution::Normalise::yes);
        ownFile = f;
        ownLoaded.store (true);
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        return true;
    }
    bool hasOwnCab() const       { return ownLoaded.load(); }
    bool hasCapture() const      { return capture != nullptr; }
    bool captureHasCab() const   { return capture != nullptr && capture->hasCabinet; }
    /** Why the last file was refused. */
    juce::String captureError;

private:
    bool loadCapture (const juce::File& f)
    {
        auto next = Capture::load (f, captureError);
        if (next == nullptr) return false;
        next->prepare (rate, kRun);
        {
            const juce::SpinLock::ScopedLockType sl (captureLock);
            std::swap (capture, next);
        }
        captureFile = f;
        tellLatency();
        return true;   // the old one is freed here, not on the audio thread
    }
    /** The same whichever amp is on, so that the amps can be compared and automated. */
    void tellLatency()
    {
        const int own = oversampler != nullptr ? juce::roundToInt (oversampler->getLatencyInSamples()) : 0, other = capture != nullptr ? capture->getLatency() : 0;
        reported.store (juce::jmax (own, other)); ownLatency = own;
        setLatencySamples (reported.load());
    }

    /** Voicing. Gain is in dB at 0 and 10 on the knob. */
    struct Voice { int stages; float from, to, tight, bias, midHz, midDip, top, power, trim; };
    static const Voice& voice (int i)
    {
        static const Voice v[] = {
            //stages from  to  tight  bias  midHz  dip   top    power trim
            { 1,   -8,  18,  60,  0.15f, 500,  -5,  9000, 0.5f,   4.5f },
            { 2,    0,  36,  80,  0.25f, 700,  -2,  8000, 0.9f,  -3.0f },
            { 3,    8,  56, 110,  0.30f, 750,   0,  7500, 1.0f,  -8.0f },
            { 4,   20,  76, 140,  0.35f, 650,  -2,  7000, 0.9f,  -9.0f },
            { 4,   28,  84, 190,  0.20f, 800,  -3,  8000, 0.6f, -10.0f },
            { 2,   -6,  40,  25,  0.30f, 600,  -1,  5000, 0.7f,  -7.5f },
            { 0,    0,   0,  20,  0,     650,   0, 20000, 0,      5.0f } };   // a capture has its own
        return v[(size_t) juce::jlimit (0, kCapture, i)];
    }

    static float soft (float x) noexcept
    {
        x = juce::jlimit (-3.0f, 3.0f, x);   // close to tanh, and much cheaper
        return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
    }

    void saveExtra (juce::XmlElement& xml) const override
    {
        if (ownFile != juce::File()) xml.setAttribute ("file", ownFile.getFullPathName());
        if (captureFile != juce::File()) xml.setAttribute ("capture", captureFile.getFullPathName());
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        if (const auto name = xml.getStringAttribute ("capture"); name != captureFile.getFullPathName() || capture == nullptr)
            if (! juce::File::isAbsolutePath (name) || ! loadCapture (juce::File (name)))
            {
                std::unique_ptr<Capture> none;
                { const juce::SpinLock::ScopedLockType sl (captureLock); std::swap (capture, none); }
                captureFile = juce::File::isAbsolutePath (name) ? juce::File (name) : juce::File();
                tellLatency();
            }

        const auto path = xml.getStringAttribute ("file");
        if (path == ownFile.getFullPathName() && ownLoaded.load()) return;
        if (! juce::File::isAbsolutePath (path) || ! setMediaFile (juce::File (path)))
        {
            ownFile = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
            ownLoaded.store (false);
        }
    }

    static constexpr int kUp = 3;   // eight times the rate while it distorts
    void prepare() override
    {
        oversampler = std::make_unique<juce::dsp::Oversampling<float>> (1, kUp, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversampler->initProcessing ((size_t) kRun);
        if (capture != nullptr) capture->prepare (rate, kRun);
        tellLatency();
        late.prepare (1024);
        convolution.prepare ({ rate, (juce::uint32) kRun, 1 });
        speaker.prepare ((int) (0.004 * rate));
        walls.prepare ((int) (0.05 * rate));
    }

    void clear() override
    {
        if (oversampler != nullptr) oversampler->reset();
        convolution.reset(); speaker.clear(); walls.clear(); late.clear();
        for (auto* f : { &boostHigh, &boostLow, &tight, &low, &mid, &high, &voicing, &depthFilter, &presenceFilter, &cabHigh, &cabThump, &cabDip, &cabBite, &cabEdge, &cabTop1, &cabTop2, &dc, &air }) f->reset();
        for (auto& s : stage) s = {};
        gate = 0; follower = 0; gateOpen = false;
        level = dbToGain (volume->get() + voice (model->getIndex()).trim); push = 0;
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        if (oversampler == nullptr) return;
        using C = Svf::Coefficients; using T = Svf::Type;
        const auto& v = voice (model->getIndex());
        const float msGate = onePole (gateOpen ? 0.4f : 35.0f, rate);
        float x[kRun], g[kRun];

        for (int i = 0; i < n; ++i) x[i] = 0.5f * (l[i] + r[i]);

        // Gate: listens to the guitar itself, acts after the gain, where the hiss is.
        const bool gated = gateOn->get();
        const float open = dbToGain (gateThr->get()), shut = open * 0.5f, fall = onePole (18.0f, rate);
        for (int i = 0; i < n; ++i)
        {
            const float a = std::abs (x[i]);
            follower = a > follower ? a : follower - fall * follower;
            if (follower >= open) gateOpen = true; else if (follower < shut) gateOpen = false;
            gate += msGate * ((gateOpen || ! gated ? 1.0f : 0.0f) - gate);
            g[i] = gate;
        }

        // Boost: takes the lows out before the amp, which keeps palm mutes tight.
        if (boostOn->get())
        {
            const auto hp = C::make (T::highPass, rate, 420.0, 0.6), lp = C::make (T::lowPass, rate, 1200.0 + 700.0 * boostTone->get(), 0.7);
            const float drive = dbToGain (4.0f + 3.2f * boostDrive->get()), up = dbToGain (boostLevel->get());
            for (int i = 0; i < n; ++i)
                x[i] = up * boostLow.process (0.35f * x[i] + 0.75f * soft (drive * boostHigh.process (x[i], hp)) / std::sqrt (drive), lp);
        }

        const bool captured = model->getIndex() == kCapture;
        int behind = reported.load (std::memory_order_relaxed);
        if (captured)
        {
            // Gain is how hard the captured amp is driven, 0 dB in the middle.
            const float into = dbToGain ((gain->get() - 5.0f) * 4.0f);
            if (push <= 0) push = into;
            glide (push, into, n);
            const juce::SpinLock::ScopedTryLockType sl (captureLock);
            if (sl.isLocked() && capture != nullptr)
            {
                for (int i = 0; i < n; ++i) x[i] *= push;
                capture->process (x, n);
                const float trim = dbToGain (capture->trimDb);
                for (int i = 0; i < n; ++i) x[i] *= trim;
                behind -= capture->getLatency();
            }
        }
        else
        {
            behind -= ownLatency;
            preamp (x, n, v);
        }
        for (int i = 0; i < n; ++i) { late.push (x[i]); x[i] = late.read (juce::jlimit (0, 1000, behind)); }

        // A capture has been through the amp's own controls: these start from flat.
        const auto cLow  = C::make (T::lowShelf, rate, 130.0, 0.6, (bass->get() - 5.0) * 2.6);
        const auto cMid  = C::make (T::bell, rate, v.midHz, 0.55, (middle->get() - 5.0) * 2.4 + v.midDip);
        const auto cHigh = C::make (T::highShelf, rate, 2400.0, 0.6, (treble->get() - 5.0) * 2.4);
        const auto cDepth = C::make (T::bell, rate, 95.0, 0.9, (depth->get() - (captured ? 4.0 : 0.0)) * 0.9), cPres = C::make (T::highShelf, rate, 3600.0, 0.6, (presence->get() - (captured ? 5.0 : 4.0)) * 1.6);
        const auto cDc = C::make (T::highPass, rate, 25.0, 0.7);
        glide (level, dbToGain (volume->get() + v.trim), n);
        for (int i = 0; i < n; ++i)
        {
            float y = high.process (mid.process (low.process (x[i] * g[i], cLow), cMid), cHigh);
            if (! captured) y = soft (y * v.power) / v.power;
            y = presenceFilter.process (depthFilter.process (y, cDepth), cPres);
            x[i] = dc.process (y, cDc);
        }

        float* channels[] = { x };
        juce::dsp::AudioBlock<float> block (channels, 1, (size_t) n);
        const int box = cab->getIndex();
        if (box == ownCab && ownLoaded.load (std::memory_order_relaxed))
        {
            juce::dsp::ProcessContextReplacing<float> context (block);
            convolution.process (context);
        }
        else if (box != noCab)
            throughSpeaker (x, n, box == ownCab ? vintage4x12 : box);

        // The room is heard from the sides, a little later and darker.
        const float around = room->get() * 0.01f * 0.55f;
        const auto cAir = C::make (T::lowPass, rate, 4200.0, 0.6);
        const float ms = (float) rate * 0.001f;
        for (int i = 0; i < n; ++i)
        {
            walls.push (air.process (x[i], cAir));
            const float a = walls.read (7.3f * ms) + 0.7f * walls.read (17.9f * ms) - 0.5f * walls.read (31.1f * ms) + 0.35f * walls.read (43.7f * ms);
            const float b = walls.read (9.7f * ms) - 0.7f * walls.read (21.3f * ms) + 0.5f * walls.read (28.3f * ms) - 0.35f * walls.read (47.1f * ms);
            l[i] = level * (x[i] + around * a);
            r[i] = level * (x[i] + around * b);
        }
    }

    /** The calculated amps: valve stages at a higher rate. */
    void preamp (float* x, int n, const Voice& v)
    {
        using C = Svf::Coefficients; using T = Svf::Type;
        const auto cTight = C::make (T::highPass, rate, v.tight, 0.6);
        for (int i = 0; i < n; ++i) x[i] = tight.process (x[i], cTight);

        // The stages share the gain. Each clips a little unevenly, then loses
        // some lows and highs, as between two valves.
        const float total = dbToGain ((v.from + (v.to - v.from) * gain->get() * 0.1f) / (float) v.stages);
        if (push <= 0) push = total;
        glide (push, total, n);
        float* channels[] = { x };
        juce::dsp::AudioBlock<float> block (channels, 1, (size_t) n);
        auto up = oversampler->processSamplesUp (block);
        auto* u = up.getChannelPointer (0);
        const double fast = rate * (1 << kUp);
        const float couple = onePole (1000.0f / (juce::MathConstants<float>::twoPi * 45.0f), fast), miller = onePole (1000.0f / (juce::MathConstants<float>::twoPi * v.top), fast);
        const float rest = soft (v.bias);
        for (int s = 0; s < v.stages; ++s)
        {
            auto& st = stage[(size_t) s];
            const float bias = s % 2 == 0 ? v.bias : -v.bias, offset = s % 2 == 0 ? rest : -rest;
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                float y = soft (u[i] * push + bias) - offset;
                st.low += couple * (y - st.low);     y -= st.low;
                st.high += miller * (y - st.high);   u[i] = st.high;
            }
        }
        oversampler->processSamplesDown (block);
    }

    void throughSpeaker (float* x, int n, int box)
    {
        using C = Svf::Coefficients; using T = Svf::Type;
        struct Box { float cut, thumpHz, thump, dipHz, dip, biteHz, bite, edgeHz, edge, top, trim; };
        static constexpr Box boxes[] = { { 85, 125, 3.0f, 450, -3.0f, 2700, 5.0f, 4200, 2.0f, 5600, 0.0f },
                                         { 75, 112, 4.5f, 420, -4.5f, 2300, 5.0f, 3700, 3.5f, 5000, -1.0f },
                                         { 68,  98, 5.0f, 520, -5.5f, 1800, 2.5f, 3300, 6.0f, 5500, -1.0f },
                                         { 40,  78, 4.0f, 330, -3.0f, 1200, 2.5f, 2500, 3.5f, 4300, -1.0f } };
        const auto& b = boxes[(size_t) juce::jlimit (0, 3, box)];
        const float edge = mic->get() * 0.01f, far = distance->get() * 0.01f;   // bright over the cone, dull at its edge

        const auto c1 = C::make (T::highPass, rate, b.cut, 0.8), c2 = C::make (T::bell, rate, b.thumpHz, 1.1, b.thump * (1.2f - 0.9f * far) + 1.5f * edge),
                   c3 = C::make (T::bell, rate, b.dipHz, 0.7, b.dip), c4 = C::make (T::bell, rate, b.biteHz, 1.0, b.bite * (1.1f - 0.9f * edge)),
                   c5 = C::make (T::bell, rate, b.edgeHz, 1.8, b.edge * (1.3f - 1.6f * edge)),
                   c6 = C::make (T::lowPass, rate, b.top * (1.18f - 0.55f * edge), 0.54), c7 = C::make (T::lowPass, rate, b.top * (1.18f - 0.55f * edge), 1.31);
        const float ms = (float) rate * 0.001f, near = 1.0f - 0.35f * far, trim = dbToGain (b.trim);
        for (int i = 0; i < n; ++i)
        {
            // Short reflections inside the box and off its front.
            speaker.push (x[i]);
            float y = x[i] * near + 0.32f * speaker.read (0.21f * ms) - 0.22f * speaker.read (0.47f * ms)
                      + (0.12f + 0.25f * far) * speaker.read (0.93f * ms) - 0.10f * speaker.read (1.58f * ms) + (0.05f + 0.18f * far) * speaker.read (2.71f * ms);
            y = cabDip.process (cabThump.process (cabHigh.process (y, c1), c2), c3);
            y = cabEdge.process (cabBite.process (y, c4), c5);
            x[i] = trim * cabTop2.process (cabTop1.process (y, c6), c7);
        }
    }

    juce::AudioParameterBool *gateOn, *boostOn;
    juce::AudioParameterChoice *model, *cab;
    juce::AudioParameterFloat *gateThr, *boostDrive, *boostTone, *boostLevel, *gain, *bass, *middle, *treble, *presence, *depth, *volume, *mic, *distance, *room;

    struct Stage { float low = 0, high = 0; };
    std::array<Stage, 4> stage;
    Svf boostHigh, boostLow, tight, low, mid, high, voicing, depthFilter, presenceFilter, cabHigh, cabThump, cabDip, cabBite, cabEdge, cabTop1, cabTop2, dc, air;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    juce::SharedResourcePointer<juce::dsp::ConvolutionMessageQueue> queue;   // one background thread for all amps
    juce::dsp::Convolution convolution { juce::dsp::Convolution::NonUniform { 256 }, *queue };
    juce::File ownFile;
    std::atomic<bool> ownLoaded { false };
    juce::SpinLock captureLock;                // held only to swap the pointer, or to play
    std::unique_ptr<Capture> capture;
    juce::File captureFile;
    std::atomic<int> reported { 0 };
    int ownLatency = 0;
    DelayLine speaker, walls, late;
    float gate = 0, follower = 0, level = 1, push = 0;
    bool gateOpen = false;
};

//==============================================================================
class Tuner final : public Device
{
public:
    static Info describeDevice()   { return { "tuner", "Tuner", "Tuner", "Amp", "For guitar and bass, with drop tunings" }; }

    struct Tuning { const char* name; std::vector<int> strings; };
    static const std::vector<Tuning>& tunings()
    {
        static const std::vector<Tuning> list {
            { "Any Note", {} },
            { "Guitar: Standard E", { 40, 45, 50, 55, 59, 64 } }, { "Guitar: Drop D", { 38, 45, 50, 55, 59, 64 } },
            { "Guitar: Eb Standard", { 39, 44, 49, 54, 58, 63 } }, { "Guitar: D Standard", { 38, 43, 48, 53, 57, 62 } },
            { "Guitar: Drop C", { 36, 43, 48, 53, 57, 62 } },     { "Guitar: Drop B", { 35, 42, 47, 52, 56, 61 } },
            { "Guitar: Drop A", { 33, 40, 45, 50, 54, 59 } },     { "7-String: Standard B", { 35, 40, 45, 50, 55, 59, 64 } },
            { "7-String: Drop A", { 33, 40, 45, 50, 55, 59, 64 } }, { "8-String: Standard F#", { 30, 35, 40, 45, 50, 55, 59, 64 } },
            { "Bass: Standard E", { 28, 33, 38, 43 } }, { "Bass: Drop D", { 26, 33, 38, 43 } }, { "Bass: Drop C", { 24, 31, 36, 41 } },
            { "Bass: 5-String B", { 23, 28, 33, 38, 43 } } };
        return list;
    }

    Tuner() : Device (describeDevice())
    {
        scopeShowsInput = true;
        juce::StringArray names;
        for (auto& t : tunings()) names.add (t.name);
        section ("Tuner");
        tuning = &choice ("tun", "Tuning", names, 1);
        a4     = &knob ("a4", "A4", 430, 450, 440, Unit::slowHz);
        mute   = &toggle ("mute", "Mute", false);
        presets = { { "Drop C, Muted", { { "tun", 5 }, { "mute", 1 } } }, { "Bass, Muted", { { "tun", 11 }, { "mute", 1 } } } };
    }

    /** The pitch of a single note in Hz, or 0 if there is none (message thread).
        YIN: the shortest shift at which the sound best matches itself. */
    static float findPitch (const float* x, int length, double sampleRate)
    {
        const int half = length / 2, longest = juce::jmin (half - 2, (int) (sampleRate / 26.0)), shortest = juce::jmax (2, (int) (sampleRate / 1400.0));
        float power = 0;
        for (int i = 0; i < length; ++i) power += x[i] * x[i];
        if (power / (float) length < 1.0e-7f || longest <= shortest) return 0;   // below about -70 dB

        std::vector<float> d ((size_t) longest + 2, 1.0f);
        float sum = 0;
        for (int lag = 1; lag <= longest + 1; ++lag)
        {
            float e = 0;
            for (int i = 0; i < half; ++i) { const float v = x[i] - x[i + lag]; e += v * v; }
            sum += e;
            d[(size_t) lag] = sum > 0 ? e * (float) lag / sum : 1.0f;
        }
        for (int lag = shortest; lag <= longest; ++lag)
            if (d[(size_t) lag] < 0.15f)
            {
                while (lag < longest && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                const float a = d[(size_t) lag - 1], b = d[(size_t) lag], c = d[(size_t) lag + 1], bend = a - 2 * b + c;
                return (float) (sampleRate / ((double) lag + (bend > 0 ? 0.5f * (a - c) / bend : 0.0f)));
            }
        return 0;
    }

private:
    void clear() override   { level = mute->get() ? 0.0f : 1.0f; }
    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (level, mute->get() ? 0.0f : 1.0f, n);
        for (int i = 0; i < n; ++i) { l[i] *= level; r[i] *= level; }
    }

    juce::AudioParameterChoice* tuning;
    juce::AudioParameterFloat* a4;
    juce::AudioParameterBool* mute;
    float level = 1;
};
}
