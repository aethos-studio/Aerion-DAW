#pragma once
#include "Device.h"

// Aerion's own effects. Settings are read once per run of up to 32 samples.
namespace Devices
{
//==============================================================================
class Equaliser final : public Device
{
public:
    static Info describeDevice()   { return { "eq", "EQ", "EQ", "EQ", "Seven bands with a live spectrum" }; }

    /** A band you can drag in the curve. */
    struct Band
    {
        juce::AudioParameterFloat* freq = nullptr;
        juce::AudioParameterFloat* gain = nullptr;    // null for the cuts
        juce::AudioParameterFloat* q    = nullptr;    // null for cuts and shelves
        juce::AudioParameterBool*  on   = nullptr;    // cuts only
        juce::AudioParameterChoice* slope = nullptr;  // cuts only
        Svf::Type type = Svf::Type::bell;
        float f = 0, g = 0, w = 0;                    // where the sound is now
        float lastF = -1, lastG = 0, lastW = 0;
        int   lastSlope = -1;
        std::array<Svf::Coefficients, 2> c;
        std::array<std::array<Svf, 2>, 2> filter;     // stage, channel
    };

    Equaliser() : Device (describeDevice())
    {
        section ("Low Cut");    cut (0, "lc", "Low Cut", Svf::Type::highPass, 30.0f);
        section ("Low");        shelf (1, "ls", "Low", Svf::Type::lowShelf, 100.0f);
        section ("Low Mid");    bell (2, "b1", "Low Mid", 250.0f);
        section ("Mid");        bell (3, "b2", "Mid", 1000.0f);
        section ("High Mid");   bell (4, "b3", "High Mid", 3500.0f);
        section ("High");       shelf (5, "hs", "High", Svf::Type::highShelf, 9000.0f);
        section ("High Cut");   cut (6, "hc", "High Cut", Svf::Type::lowPass, 18000.0f);
        section ("Output");     output = &knob ("out", "Output", -24, 24, 0, Unit::dB);

        presets = {
            { "Vocal Clarity", { { "lc_on", 1 }, { "lc_f", 90 }, { "b1_f", 300 }, { "b1_g", -2.5f }, { "b1_q", 1.2f }, { "b3_f", 4000 }, { "b3_g", 2.5f }, { "hs_f", 11000 }, { "hs_g", 2 } } },
            { "Kick Punch",    { { "ls_f", 65 }, { "ls_g", 3 }, { "b1_f", 350 }, { "b1_g", -4 }, { "b1_q", 1.2f }, { "b3_f", 4000 }, { "b3_g", 3 } } },
            { "Clear the Low End", { { "lc_on", 1 }, { "lc_f", 120 }, { "lc_s", 1 } } },
            { "Air",           { { "hs_f", 12000 }, { "hs_g", 3.5f } } },
            { "Heavy Rhythm Guitar", { { "lc_on", 1 }, { "lc_f", 85 }, { "lc_s", 1 }, { "b1_f", 320 }, { "b1_g", -2.5f }, { "b2_f", 750 }, { "b2_g", 1.5f }, { "b3_f", 4200 }, { "b3_g", -2 }, { "b3_q", 3 }, { "hc_on", 1 }, { "hc_f", 9500 } } },
            { "Lead Guitar",   { { "lc_on", 1 }, { "lc_f", 120 }, { "b2_f", 1400 }, { "b2_g", 3 }, { "b2_q", 0.8f }, { "hc_on", 1 }, { "hc_f", 9000 } } },
            { "Metal Kick",    { { "ls_f", 60 }, { "ls_g", 4 }, { "b1_f", 380 }, { "b1_g", -8 }, { "b1_q", 0.8f }, { "b3_f", 4500 }, { "b3_g", 7 }, { "b3_q", 1.2f }, { "hs_g", 2 } } },
            { "Rock Snare",    { { "lc_on", 1 }, { "lc_f", 90 }, { "ls_f", 200 }, { "ls_g", 3 }, { "b1_f", 500 }, { "b1_g", -3 }, { "b3_f", 5000 }, { "b3_g", 4 } } },
            { "Bass Grind",    { { "lc_on", 1 }, { "lc_f", 38 }, { "b1_f", 280 }, { "b1_g", -4 }, { "b2_f", 900 }, { "b2_g", 3 }, { "b3_f", 2600 }, { "b3_g", 3 } } },
            { "Screamed Vocal", { { "lc_on", 1 }, { "lc_f", 130 }, { "lc_s", 1 }, { "b1_f", 450 }, { "b1_g", -3 }, { "b3_f", 3000 }, { "b3_g", 2 }, { "hs_f", 9000 }, { "hs_g", 2 } } },
            { "Telephone",     { { "lc_on", 1 }, { "lc_f", 450 }, { "lc_s", 1 }, { "hc_on", 1 }, { "hc_f", 3200 }, { "hc_s", 1 }, { "b2_g", 5 } } }
        };
    }

    std::array<Band, 7>& getBands() noexcept   { return bands; }

    /** Gain at `freq` with the present settings, in dB. */
    float responseDb (double freq) const
    {
        double gain = 1.0;
        for (auto& b : bands)
            if (isActive (b))
            {
                std::array<Svf::Coefficients, 2> c;
                const int stages = design (b, b.freq->get(), b.gain ? b.gain->get() : 0, b.q ? b.q->get() : 0.7f, c);
                for (int s = 0; s < stages; ++s)
                    gain *= c[(size_t) s].magnitudeAt (freq, rate);
            }
        return (float) (20.0 * std::log10 (juce::jmax (1.0e-6, gain))) + output->get();
    }

private:
    void cut (int i, const juce::String& id, const juce::String& name, Svf::Type type, float f)
    {
        auto& b = bands[(size_t) i];
        b.type  = type;
        b.on    = &toggle ((id + "_on").toRawUTF8(), (name + " On").toRawUTF8(), false);
        b.freq  = &knob ((id + "_f").toRawUTF8(), (name + " Freq").toRawUTF8(), 20, 20000, f, Unit::Hz, 640);
        b.slope = &choice ((id + "_s").toRawUTF8(), (name + " Slope").toRawUTF8(), { "12 dB", "24 dB" }, 0);
    }
    void shelf (int i, const juce::String& id, const juce::String& name, Svf::Type type, float f)
    {
        auto& b = bands[(size_t) i];
        b.type = type;
        b.freq = &knob ((id + "_f").toRawUTF8(), (name + " Freq").toRawUTF8(), 20, 20000, f, Unit::Hz, 640);
        b.gain = &knob ((id + "_g").toRawUTF8(), (name + " Gain").toRawUTF8(), -18, 18, 0, Unit::dB);
    }
    void bell (int i, const juce::String& id, const juce::String& name, float f)
    {
        shelf (i, id, name, Svf::Type::bell, f);
        bands[(size_t) i].q = &knob ((id + "_q").toRawUTF8(), (name + " Q").toRawUTF8(), 0.2f, 12, 1, Unit::none, 1.5f);
    }

    static bool isActive (const Band& b)   { return b.on == nullptr || b.on->get(); }

    int design (const Band& b, float f, float g, float q, std::array<Svf::Coefficients, 2>& c) const
    {
        if (b.slope != nullptr && b.slope->getIndex() == 1)
        {
            c[0] = Svf::Coefficients::make (b.type, rate, f, 0.5412);
            c[1] = Svf::Coefficients::make (b.type, rate, f, 1.3066);
            return 2;
        }
        c[0] = Svf::Coefficients::make (b.type, rate, f, b.q != nullptr ? q : 0.7071, g);
        return 1;
    }

    void clear() override
    {
        for (auto& b : bands)
        {
            b.f = b.freq->get();  b.g = b.gain ? b.gain->get() : 0;  b.w = b.q ? b.q->get() : 0.7f;
            b.lastF = -1;
            for (auto& s : b.filter) for (auto& c : s) c.reset();
        }
        level = dbToGain (output->get());
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        for (auto& b : bands)
        {
            if (! isActive (b))
            {
                b.lastF = -1;
                for (auto& s : b.filter) for (auto& c : s) c.reset();
                continue;
            }
            glide (b.f, b.freq->get(), n);
            if (b.gain) glide (b.g, b.gain->get(), n);
            if (b.q)    glide (b.w, b.q->get(), n);
            const int slope = b.slope ? b.slope->getIndex() : 0;
            if (b.f != b.lastF || b.g != b.lastG || b.w != b.lastW || slope != b.lastSlope)
            {
                design (b, b.f, b.g, b.w, b.c);
                b.lastF = b.f; b.lastG = b.g; b.lastW = b.w; b.lastSlope = slope;
            }
            for (int s = 0; s <= slope; ++s)
                for (int i = 0; i < n; ++i)
                {
                    l[i] = b.filter[(size_t) s][0].process (l[i], b.c[(size_t) s]);
                    r[i] = b.filter[(size_t) s][1].process (r[i], b.c[(size_t) s]);
                }
        }
        glide (level, dbToGain (output->get()), n);
        for (int i = 0; i < n; ++i) { l[i] *= level; r[i] *= level; }
    }

    std::array<Band, 7> bands;
    juce::AudioParameterFloat* output;
    float level = 1;
};

//==============================================================================
class Compressor final : public Device
{
public:
    static Info describeDevice()   { return { "compressor", "Compressor", "Compressor", "Dynamics", "Smooth or punchy, with a sidechain", false, true }; }

    Compressor() : Device (describeDevice())
    {
        showsGainReduction = true;
        section ("Level");
        threshold = &knob ("thr", "Threshold", -60, 0, -18, Unit::dB);
        ratio     = &knob ("ratio", "Ratio", 1, 20, 4, Unit::ratio, 4);
        knee      = &knob ("knee", "Knee", 0, 24, 6, Unit::dB);
        section ("Time");
        attack    = &knob ("att", "Attack", 0.1f, 200, 10, Unit::ms, 10);
        release   = &knob ("rel", "Release", 5, 2000, 120, Unit::ms, 150);
        section ("Detector");
        detector  = &choice ("det", "Detector", { "Peak", "RMS" }, 0);
        lowCut    = &knob ("scf", "Low Cut", 20, 1000, 20, Unit::Hz, 140);
        side      = &toggle ("sc", "Sidechain", false);
        section ("Output");
        makeup    = &knob ("gain", "Makeup", -12, 24, 0, Unit::dB);
        mix       = &knob ("mix", "Mix", 0, 100, 100, Unit::percent);

        presets = {
            { "Vocal Level",     { { "thr", -22 }, { "ratio", 3 }, { "att", 8 }, { "rel", 120 }, { "gain", 4 } } },
            { "Drum Punch",      { { "thr", -16 }, { "ratio", 4 }, { "knee", 2 }, { "att", 30 }, { "rel", 90 }, { "gain", 3 } } },
            { "Rock Vocal",      { { "thr", -26 }, { "ratio", 6 }, { "knee", 4 }, { "att", 3 }, { "rel", 80 }, { "gain", 7 } } },
            { "Screams, Even",   { { "thr", -30 }, { "ratio", 10 }, { "knee", 3 }, { "att", 1 }, { "rel", 60 }, { "gain", 9 } } },
            { "Bass Guitar",     { { "thr", -24 }, { "ratio", 5 }, { "att", 12 }, { "rel", 110 }, { "gain", 6 } } },
            { "Snare Crack",     { { "thr", -20 }, { "ratio", 5 }, { "knee", 1 }, { "att", 18 }, { "rel", 70 }, { "gain", 5 } } },
            { "Bus Glue",        { { "thr", -14 }, { "ratio", 2 }, { "att", 30 }, { "rel", 200 }, { "det", 1 }, { "scf", 90 }, { "gain", 1.5f } } },
            { "Parallel Smash",  { { "thr", -40 }, { "ratio", 12 }, { "att", 1 }, { "rel", 80 }, { "gain", 12 }, { "mix", 35 } } },
            { "Duck to Sidechain", { { "thr", -32 }, { "ratio", 8 }, { "att", 1 }, { "rel", 160 }, { "sc", 1 } } }
        };
    }

    /** Gain taken away `over` dB above the threshold. */
    static float reductionFor (float over, float slope, float knee) noexcept
    {
        return over <= -0.5f * knee ? 0.0f
             : over < 0.5f * knee   ? slope * (over + 0.5f * knee) * (over + 0.5f * knee) / (2.0f * knee)
                                    : slope * over;
    }

private:
    void clear() override
    {
        reduction = 0; power = 0; gain = dbToGain (makeup->get()); wet = mix->get() * 0.01f;
        cut[0].reset(); cut[1].reset();
        gainReductionDb = 0;
    }

    void process (float* l, float* r, const float* sl, const float* sr, int n) override
    {
        const float thr = threshold->get(), slope = 1.0f - 1.0f / ratio->get(), w = knee->get();
        const float att = onePole (attack->get(), rate), rel = onePole (release->get(), rate), rmsCoef = onePole (10.0f, rate);
        const bool rms = detector->getIndex() == 1, external = side->get();
        const bool filtered = lowCut->get() > 20.5f;
        const auto c = Svf::Coefficients::make (Svf::Type::highPass, rate, lowCut->get(), 0.7071);
        glide (gain, dbToGain (makeup->get()), n);
        glide (wet, mix->get() * 0.01f, n);

        for (int i = 0; i < n; ++i)
        {
            float a = external ? sl[i] : l[i], b = external ? sr[i] : r[i];
            if (filtered) { a = cut[0].process (a, c); b = cut[1].process (b, c); }

            float level;
            if (rms)
            {
                power += rmsCoef * (0.5f * (a * a + b * b) - power);
                level = 10.0f * std::log10 (power + 1.0e-12f);
            }
            else
                level = gainToDb (juce::jmax (std::abs (a), std::abs (b)));

            const float target = reductionFor (level - thr, slope, w);
            reduction += (target > reduction ? att : rel) * (target - reduction);
            const float g = (1.0f - wet) + wet * gain * dbToGain (-reduction);
            l[i] *= g; r[i] *= g;
        }
        gainReductionDb.store (reduction, std::memory_order_relaxed);
    }

    juce::AudioParameterFloat *threshold, *ratio, *knee, *attack, *release, *lowCut, *makeup, *mix;
    juce::AudioParameterChoice* detector;
    juce::AudioParameterBool* side;
    float reduction = 0, power = 0, gain = 1, wet = 1;
    Svf cut[2];
};

//==============================================================================
class Gate final : public Device
{
public:
    static Info describeDevice()   { return { "gate", "Gate", "Gate", "Dynamics", "Silences what is below the threshold", false, true }; }

    Gate() : Device (describeDevice())
    {
        showsGainReduction = true;
        section ("Level");
        threshold = &knob ("thr", "Threshold", -80, 0, -40, Unit::dB);
        range     = &knob ("range", "Range", 0, 80, 60, Unit::dB);
        section ("Time");
        attack    = &knob ("att", "Attack", 0.1f, 100, 1, Unit::ms, 5);
        hold      = &knob ("hold", "Hold", 0, 500, 40, Unit::ms, 80);
        release   = &knob ("rel", "Release", 5, 2000, 120, Unit::ms, 150);
        section ("Detector");
        side      = &toggle ("sc", "Sidechain", false);
        presets = { { "High-Gain Guitar", { { "thr", -46 }, { "range", 70 }, { "att", 0.3f }, { "hold", 20 }, { "rel", 45 } } },
                    { "Metal Kick", { { "thr", -26 }, { "range", 60 }, { "att", 0.1f }, { "hold", 40 }, { "rel", 50 } } },
                    { "Toms", { { "thr", -32 }, { "range", 40 }, { "att", 0.5f }, { "hold", 120 }, { "rel", 220 } } },
                    { "Tight Drums", { { "thr", -30 }, { "att", 0.2f }, { "hold", 25 }, { "rel", 60 } } },
                    { "Gentle Noise Gate", { { "thr", -52 }, { "range", 18 }, { "att", 4 }, { "hold", 120 }, { "rel", 350 } } } };
    }

private:
    void clear() override   { open = false; held = 0; reduction = range->get(); gainReductionDb = 0; }

    void process (float* l, float* r, const float* sl, const float* sr, int n) override
    {
        const float on = dbToGain (threshold->get()), off = on * 0.708f;   // closes 3 dB lower, so it does not chatter
        const float att = onePole (attack->get(), rate), rel = onePole (release->get(), rate), closed = range->get();
        const int holdSamples = (int) (hold->get() * 0.001 * rate);
        const bool external = side->get();
        for (int i = 0; i < n; ++i)
        {
            const float level = external ? juce::jmax (std::abs (sl[i]), std::abs (sr[i])) : juce::jmax (std::abs (l[i]), std::abs (r[i]));
            if (level >= on || (open && level >= off)) { open = true; held = holdSamples; }
            else if (held > 0)                         --held;
            else                                       open = false;
            const float target = open ? 0.0f : closed;
            reduction += (target < reduction ? att : rel) * (target - reduction);
            const float g = dbToGain (-reduction);
            l[i] *= g; r[i] *= g;
        }
        gainReductionDb.store (reduction, std::memory_order_relaxed);
    }

    juce::AudioParameterFloat *threshold, *range, *attack, *hold, *release;
    juce::AudioParameterBool* side;
    bool open = false;
    int held = 0;
    float reduction = 0;
};

//==============================================================================
class DeEsser final : public Device
{
public:
    static Info describeDevice()   { return { "deesser", "De-Esser", "De-Esser", "Dynamics", "Tames sharp S sounds" }; }

    DeEsser() : Device (describeDevice())
    {
        showsGainReduction = true;
        section ("Sibilance");
        freq      = &knob ("f", "Frequency", 2000, 12000, 6000, Unit::Hz, 5500);
        threshold = &knob ("thr", "Threshold", -60, 0, -30, Unit::dB);
        range     = &knob ("range", "Range", 0, 24, 8, Unit::dB);
        listen    = &toggle ("listen", "Listen", false);
        presets = { { "Gentle", { { "thr", -28 }, { "range", 4 } } }, { "Strong", { { "thr", -36 }, { "range", 14 }, { "f", 5000 } } },
                    { "Harsh Cymbals", { { "thr", -34 }, { "range", 7 }, { "f", 4200 } } }, { "Guitar Fizz", { { "thr", -38 }, { "range", 6 }, { "f", 7000 } } } };
    }

private:
    void clear() override   { reduction = 0; for (auto& s : split) s.reset(); gainReductionDb = 0; }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        // What the low pass leaves out is the top; together they are the input.
        const auto c = Svf::Coefficients::make (Svf::Type::lowPass, rate, freq->get(), 0.7071);
        const float thr = threshold->get(), most = range->get();
        const float att = onePole (0.5f, rate), rel = onePole (50.0f, rate);
        const bool only = listen->get();
        for (int i = 0; i < n; ++i)
        {
            const float lowL = split[0].process (l[i], c), lowR = split[1].process (r[i], c);
            const float highL = l[i] - lowL, highR = r[i] - lowR;
            const float over = gainToDb (juce::jmax (std::abs (highL), std::abs (highR))) - thr;
            const float target = juce::jlimit (0.0f, most, over * 0.75f);
            reduction += (target > reduction ? att : rel) * (target - reduction);
            const float g = dbToGain (-reduction);
            l[i] = (only ? 0.0f : lowL) + highL * g;
            r[i] = (only ? 0.0f : lowR) + highR * g;
        }
        gainReductionDb.store (reduction, std::memory_order_relaxed);
    }

    juce::AudioParameterFloat *freq, *threshold, *range;
    juce::AudioParameterBool* listen;
    Svf split[2];
    float reduction = 0;
};

//==============================================================================
/** Look-ahead limiter. No sample leaves it above the ceiling: the gain is the
    lowest any sample in the window needs, released slowly, then averaged over
    the same window, so it has reached that value when the sample comes out. */
class Limiter final : public Device
{
public:
    static Info describeDevice()   { return { "limiter", "Limiter", "Limiter", "Dynamics", "Louder, and never over the ceiling" }; }

    Limiter() : Device (describeDevice())
    {
        showsGainReduction = true;
        section ("Limit");
        input   = &knob ("in", "Gain", 0, 24, 0, Unit::dB);
        ceiling = &knob ("ceil", "Ceiling", -12, 0, -1, Unit::dB);
        release = &knob ("rel", "Release", 10, 1000, 120, Unit::ms, 120);
        presets = { { "Streaming Master", { { "in", 4 }, { "ceil", -1 }, { "rel", 150 } } },
                    { "Rock Master", { { "in", 6 }, { "ceil", -1 }, { "rel", 100 } } },
                    { "Metal Master", { { "in", 10 }, { "ceil", -0.8f }, { "rel", 45 } } },
                    { "Loud", { { "in", 9 }, { "ceil", -0.5f }, { "rel", 60 } } },
                    { "Safety Net", { { "in", 0 }, { "ceil", -0.3f } } } };
    }

private:
    void prepare() override
    {
        window = juce::jmax (8, (int) (0.004 * rate));
        delay[0].prepare (window + 1); delay[1].prepare (window + 1);
        queue.assign ((size_t) window + 1, {});
        average.assign ((size_t) window, 1.0f);
        setLatencySamples (window - 1);
    }

    void clear() override
    {
        delay[0].clear(); delay[1].clear();
        head = count = at = 0; time = 0;
        envelope = 1; sum = window;
        std::fill (average.begin(), average.end(), 1.0f);
        drive = dbToGain (input->get()); limit = dbToGain (ceiling->get());
        gainReductionDb = 0;
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        const float rel = onePole (release->get(), rate);
        const float top = dbToGain (ceiling->get());
        glide (drive, dbToGain (input->get()), n);
        limit = top;
        const int size = (int) queue.size();
        float lowest = 1.0f;

        for (int i = 0; i < n; ++i)
        {
            const float a = l[i] * drive, b = r[i] * drive;
            delay[0].push (a); delay[1].push (b);

            const float peak = juce::jmax (std::abs (a), std::abs (b));
            const float need = peak > limit ? limit / peak : 1.0f;

            // The lowest of the last `window` needs, kept as a rising queue.
            while (count > 0 && queue[(size_t) ((head + count - 1) % size)].second >= need) --count;
            queue[(size_t) ((head + count) % size)] = { time, need };
            ++count;
            while (queue[(size_t) head].first <= time - window) { head = (head + 1) % size; --count; }
            ++time;

            const float target = queue[(size_t) head].second;
            envelope = target < envelope ? target : envelope + rel * (target - envelope);

            sum += (double) envelope - (double) average[(size_t) at];
            average[(size_t) at] = envelope;
            at = (at + 1) % window;
            const float g = (float) (sum / window);
            lowest = juce::jmin (lowest, g);

            // The last clamp only catches rounding and a ceiling moved down
            // while loud samples were already on their way.
            l[i] = juce::jlimit (-limit, limit, delay[0].read (window - 1) * g);
            r[i] = juce::jlimit (-limit, limit, delay[1].read (window - 1) * g);
        }
        gainReductionDb.store (-gainToDb (lowest), std::memory_order_relaxed);
    }

    juce::AudioParameterFloat *input, *ceiling, *release;
    DelayLine delay[2];
    std::vector<std::pair<juce::int64, float>> queue;
    std::vector<float> average;
    int window = 64, head = 0, count = 0, at = 0;
    juce::int64 time = 0;
    double sum = 0;
    float envelope = 1, drive = 1, limit = 1;
};

//==============================================================================
class Saturator final : public Device
{
public:
    static Info describeDevice()   { return { "saturator", "Emberbite", "Saturator", "Distortion", "Warmth, clipping and dirt" }; }

    Saturator() : Device (describeDevice())
    {
        section ("Drive");
        type   = &choice ("type", "Type", { "Tape", "Tube", "Soft Clip", "Hard Clip", "Fold" }, 0);
        drive  = &knob ("drive", "Drive", 0, 36, 6, Unit::dB);
        section ("Tone");
        tone   = &knob ("tone", "Tone", -12, 12, 0, Unit::dB);
        section ("Output");
        output = &knob ("out", "Output", -24, 12, 0, Unit::dB);
        mix    = &knob ("mix", "Mix", 0, 100, 100, Unit::percent);
        presets = { { "Tape Warmth", { { "drive", 7 }, { "tone", -1.5f }, { "out", -2 } } },
                    { "Drum Clipper", { { "type", 3 }, { "drive", 6 } } },
                    { "Bass Guitar Grind", { { "type", 1 }, { "drive", 20 }, { "tone", 3 }, { "out", -7 }, { "mix", 55 } } },
                    { "Vocal Edge", { { "type", 1 }, { "drive", 12 }, { "tone", 2 }, { "out", -5 }, { "mix", 40 } } },
                    { "808 Grit", { { "type", 1 }, { "drive", 16 }, { "out", -6 }, { "mix", 70 } } },
                    { "Fuzz", { { "type", 3 }, { "drive", 32 }, { "tone", -4 }, { "out", -9 } } } };
    }

    static float shape (float x, int kind) noexcept
    {
        switch (kind)
        {
            case 0:  return std::tanh (x);
            case 1:  // Uneven, like a tube: even harmonics as well.
                     return x >= 0.0f ? 1.0f - std::exp (-x) : -std::tanh (-x * 0.8f) * 1.1f;
            case 2:  { const float c = juce::jlimit (-1.5f, 1.5f, x); return c - c * c * c * (4.0f / 27.0f); }
            case 3:  return juce::jlimit (-1.0f, 1.0f, x);
            default: return std::sin (x * juce::MathConstants<float>::halfPi);
        }
    }

private:
    void prepare() override
    {
        // Four times the rate while distorting, so the new harmonics do not
        // fold back as noise.
        oversampler = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversampler->initProcessing ((size_t) kRun);
        latency = juce::roundToInt (oversampler->getLatencyInSamples());
        dry[0].prepare (latency + 1); dry[1].prepare (latency + 1);
        setLatencySamples (latency);
    }

    void clear() override
    {
        if (oversampler != nullptr) oversampler->reset();
        for (int c = 0; c < 2; ++c) { dry[c].clear(); shelf[c].reset(); dc[c].reset(); }
        push = dbToGain (drive->get()); level = dbToGain (output->get()); wet = mix->get() * 0.01f; tilt = tone->get();
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        if (oversampler == nullptr) return;
        glide (push, dbToGain (drive->get()), n);
        glide (level, dbToGain (output->get()), n);
        glide (wet, mix->get() * 0.01f, n);
        glide (tilt, tone->get(), n);
        const int kind = type->getIndex();

        for (int i = 0; i < n; ++i) { dry[0].push (l[i]); dry[1].push (r[i]); dl[i] = dry[0].read (latency); dr[i] = dry[1].read (latency); }

        float* channels[] = { l, r };
        juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
        auto up = oversampler->processSamplesUp (block);
        for (size_t c = 0; c < 2; ++c)
        {
            auto* x = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                x[i] = shape (x[i] * push, kind);
        }
        oversampler->processSamplesDown (block);

        const auto high  = Svf::Coefficients::make (Svf::Type::highShelf, rate, 3000.0, 0.5, tilt);
        const auto block0 = Svf::Coefficients::make (Svf::Type::highPass, rate, 8.0, 0.7071);
        for (int i = 0; i < n; ++i)
        {
            const float a = dc[0].process (shelf[0].process (l[i], high), block0);
            const float b = dc[1].process (shelf[1].process (r[i], high), block0);
            l[i] = dl[i] + wet * (a * level - dl[i]);
            r[i] = dr[i] + wet * (b * level - dr[i]);
        }
    }

    juce::AudioParameterChoice* type;
    juce::AudioParameterFloat *drive, *tone, *output, *mix;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    DelayLine dry[2];
    Svf shelf[2], dc[2];
    float dl[kRun] {}, dr[kRun] {};
    float push = 1, level = 1, wet = 1, tilt = 0;
    int latency = 0;
};

//==============================================================================
class Delay final : public Device
{
public:
    static Info describeDevice()   { return { "delay", "Echowraith", "Delay", "Delay", "In time with the song, with ducking" }; }

    Delay() : Device (describeDevice())
    {
        section ("Time");
        sync     = &toggle ("sync", "Sync", true);
        note     = &choice ("note", "Note", syncNames(), 6);
        time     = &knob ("time", "Time", 1, 2000, 350, Unit::ms, 350);
        section ("Repeats");
        feedback = &knob ("fb", "Feedback", 0, 100, 35, Unit::percent);
        pingPong = &toggle ("pp", "Ping Pong", false);
        section ("Tone");
        lowCut   = &knob ("lc", "Low Cut", 20, 2000, 150, Unit::Hz, 200);
        highCut  = &knob ("hc", "High Cut", 500, 20000, 7000, Unit::Hz, 4000);
        wobble   = &knob ("mod", "Wobble", 0, 100, 0, Unit::percent);
        section ("Output");
        duck     = &knob ("duck", "Duck", 0, 100, 0, Unit::percent);
        mix      = &knob ("mix", "Mix", 0, 100, 25, Unit::percent);
        presets = { { "Slapback", { { "sync", 0 }, { "time", 95 }, { "fb", 8 }, { "mix", 22 } } },
                    { "Guitar Solo", { { "note", 8 }, { "fb", 32 }, { "duck", 45 }, { "lc", 250 }, { "hc", 4000 }, { "mod", 12 }, { "mix", 26 } } },
                    { "Post-Rock Swell", { { "note", 6 }, { "pp", 1 }, { "fb", 72 }, { "lc", 300 }, { "hc", 5000 }, { "mod", 20 }, { "mix", 45 } } },
                    { "Vocal Throw", { { "note", 8 }, { "fb", 45 }, { "duck", 70 }, { "lc", 300 }, { "hc", 4500 }, { "mix", 35 } } },
                    { "Wide Ping Pong", { { "note", 6 }, { "pp", 1 }, { "fb", 50 }, { "mix", 30 } } },
                    { "Worn Tape", { { "note", 5 }, { "fb", 60 }, { "hc", 3000 }, { "mod", 45 }, { "mix", 35 } } } };
    }
    double getTailLengthSeconds() const override   { return 8.0; }

private:
    void prepare() override   { for (auto& d : line) d.prepare ((int) (12.2 * rate)); }   // a bar at 20 bpm

    void clear() override
    {
        for (int c = 0; c < 2; ++c) { line[c].clear(); low[c].reset(); high[c].reset(); }
        length = target(); wet = mix->get() * 0.01f; back = feedback->get() * 0.01f; envelope = 0; phase = 0;
    }

    float target() const
    {
        const double seconds = sync->get() ? syncBeats (note->getIndex()) * 60.0 / songBpm : time->get() * 0.001;
        return (float) juce::jlimit (1.0, 12.0 * rate, seconds * rate);
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        const float goal = target();
        const float slide = onePole (120.0f, rate), att = onePole (5, rate), rel = onePole (250, rate);
        glide (wet, mix->get() * 0.01f, n);
        glide (back, feedback->get() * 0.01f, n);
        const auto cl = Svf::Coefficients::make (Svf::Type::highPass, rate, lowCut->get(), 0.6);
        const auto ch = Svf::Coefficients::make (Svf::Type::lowPass, rate, highCut->get(), 0.6);
        const float depth = wobble->get() * 0.01f * 0.003f * (float) rate, ducking = duck->get() * 0.01f;
        const bool cross = pingPong->get();
        const float step = 0.7f / (float) rate;

        for (int i = 0; i < n; ++i)
        {
            length += slide * (goal - length);
            phase += step; if (phase >= 1) phase -= 1;
            const float at = juce::jmax (1.0f, length - 1.0f + depth * (1.0f + std::sin (phase * juce::MathConstants<float>::twoPi)));
            float a = high[0].process (low[0].process (line[0].read (at), cl), ch);
            float b = high[1].process (low[1].process (line[1].read (at), cl), ch);

            // Repeats are rounded off instead of growing without end.
            const float fa = std::tanh (a * back), fb = std::tanh (b * back);
            if (cross) { line[0].push (0.5f * (l[i] + r[i]) + fb); line[1].push (fa); }
            else       { line[0].push (l[i] + fa); line[1].push (r[i] + fb); }

            const float loud = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            envelope += (loud > envelope ? att : rel) * (loud - envelope);
            const float g = 1.0f - ducking * juce::jmin (1.0f, envelope * 4.0f);

            const float dryGain = juce::jmin (1.0f, 2.0f * (1.0f - wet)), wetGain = juce::jmin (1.0f, 2.0f * wet) * g;
            l[i] = l[i] * dryGain + a * wetGain;
            r[i] = r[i] * dryGain + b * wetGain;
        }
    }

    juce::AudioParameterBool *sync, *pingPong;
    juce::AudioParameterChoice* note;
    juce::AudioParameterFloat *time, *feedback, *lowCut, *highCut, *wobble, *duck, *mix;
    DelayLine line[2];
    Svf low[2], high[2];
    float length = 1, wet = 0, back = 0, envelope = 0, phase = 0;
};

//==============================================================================
/** Eight delay lines feeding each other through a Hadamard matrix. */
class Reverb final : public Device
{
public:
    static Info describeDevice()   { return { "reverb", "Stonehall", "Reverb", "Reverb", "Rooms, plates and halls" }; }

    Reverb() : Device (describeDevice())
    {
        section ("Space");
        size     = &knob ("size", "Size", 0, 100, 55, Unit::percent);
        decay    = &knob ("decay", "Decay", 0.2f, 20, 2, Unit::seconds, 2.5f);
        preDelay = &knob ("pre", "Pre-Delay", 0, 250, 12, Unit::ms, 40);
        section ("Tone");
        damping  = &knob ("damp", "Damping", 0, 100, 40, Unit::percent);
        lowCut   = &knob ("lc", "Low Cut", 20, 1000, 120, Unit::Hz, 150);
        highCut  = &knob ("hc", "High Cut", 1000, 20000, 12000, Unit::Hz, 6000);
        section ("Output");
        width    = &knob ("width", "Width", 0, 100, 100, Unit::percent);
        mix      = &knob ("mix", "Mix", 0, 100, 25, Unit::percent);
        presets = { { "Small Room", { { "size", 15 }, { "decay", 0.5f }, { "pre", 2 }, { "damp", 55 }, { "mix", 20 } } },
                    { "Vocal Plate", { { "size", 35 }, { "decay", 1.6f }, { "pre", 25 }, { "damp", 25 }, { "lc", 250 }, { "mix", 22 } } },
                    { "Drum Room", { { "size", 30 }, { "decay", 0.9f }, { "pre", 0 }, { "damp", 35 }, { "lc", 90 }, { "mix", 24 } } },
                    { "Big Snare", { { "size", 45 }, { "decay", 1.8f }, { "pre", 18 }, { "damp", 20 }, { "lc", 300 }, { "mix", 28 } } },
                    { "Ambient Clean Guitar", { { "size", 85 }, { "decay", 6 }, { "pre", 35 }, { "damp", 50 }, { "lc", 250 }, { "mix", 42 } } },
                    { "Concert Hall", { { "size", 80 }, { "decay", 3.2f }, { "pre", 30 }, { "damp", 45 }, { "mix", 30 } } },
                    { "Endless", { { "size", 100 }, { "decay", 16 }, { "pre", 40 }, { "damp", 30 }, { "mix", 45 } } },
                    { "Send (100 % wet)", { { "mix", 100 } } } };
    }
    double getTailLengthSeconds() const override   { return (double) decay->get() + 0.3; }

private:
    static constexpr float kLineMs[8]     = { 31.3f, 37.9f, 41.7f, 47.1f, 53.9f, 61.3f, 68.7f, 79.1f };
    static constexpr float kDiffuseMs[4]  = { 4.77f, 3.59f, 12.73f, 9.31f };

    void prepare() override
    {
        for (auto& l : line) l.prepare ((int) (0.2 * rate));
        for (auto& c : diffuse) for (auto& d : c) d.prepare ((int) (0.02 * rate));
        for (auto& p : pre) p.prepare ((int) (0.26 * rate));
    }

    void clear() override
    {
        for (auto& l : line) l.clear();
        for (auto& c : diffuse) for (auto& d : c) d.clear();
        for (int c = 0; c < 2; ++c) { pre[c].clear(); low[c].reset(); high[c].reset(); }
        for (auto& d : damp) d = 0;
        scale = lineScale(); wet = mix->get() * 0.01f; ahead = preDelay->get() * 0.001f * (float) rate; phase = 0;
    }

    float lineScale() const   { return 0.35f + 1.5f * size->get() * 0.01f; }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (scale, lineScale(), n);
        glide (wet, mix->get() * 0.01f, n);
        glide (ahead, preDelay->get() * 0.001f * (float) rate, n);
        const float ms = (float) rate * 0.001f, spread = width->get() * 0.01f;
        const float soften = 0.85f * damping->get() * 0.01f;
        const auto cl = Svf::Coefficients::make (Svf::Type::highPass, rate, lowCut->get(), 0.6);
        const auto ch = Svf::Coefficients::make (Svf::Type::lowPass, rate, highCut->get(), 0.6);

        // The delays move slightly, against a metallic ring.
        phase += (float) (0.6 * n / rate); if (phase >= 1) phase -= 1;
        float at[8], g[8];
        for (int k = 0; k < 8; ++k)
        {
            const float len = kLineMs[k] * scale;
            const float sway = 0.12f * std::sin (juce::MathConstants<float>::twoPi * (phase + (float) k / 8.0f));
            goal[k] = (len + sway) * ms;
            if (length[k] <= 0) length[k] = goal[k];
            at[k] = (goal[k] - length[k]) / (float) n;
            g[k] = std::pow (10.0f, -3.0f * len * 0.001f / decay->get());
        }

        for (int i = 0; i < n; ++i)
        {
            pre[0].push (l[i]); pre[1].push (r[i]);
            float in[2] = { pre[0].read (ahead), pre[1].read (ahead) };
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    auto& d = diffuse[c][k];
                    const float held = d.read (juce::roundToInt (kDiffuseMs[k] * ms * (c == 0 ? 1.0f : 1.07f)));
                    const float v = in[c] - 0.62f * held;
                    d.push (v);
                    in[c] = held + 0.62f * v;
                }

            float x[8];
            for (int k = 0; k < 8; ++k)
            {
                length[k] += at[k];
                const float y = line[k].read (length[k]);
                damp[k] += (1.0f - soften) * (y - damp[k]);
                x[k] = damp[k] * g[k];
            }

            const float outL = x[0] - x[2] + x[4] - x[6], outR = x[1] - x[3] + x[5] - x[7];

            for (int step = 1; step < 8; step *= 2)
                for (int a = 0; a < 8; a += 2 * step)
                    for (int b = a; b < a + step; ++b)
                    {
                        const float p = x[b], q = x[b + step];
                        x[b] = p + q; x[b + step] = p - q;
                    }
            for (int k = 0; k < 8; ++k)
                line[k].push (x[k] * 0.35355339f + in[k & 1] * 0.5f);

            const float a = high[0].process (low[0].process (outL, cl), ch), b = high[1].process (low[1].process (outR, cl), ch);
            const float mid = 0.5f * (a + b), sideways = 0.5f * (a - b) * spread;
            const float dryGain = juce::jmin (1.0f, 2.0f * (1.0f - wet)), wetGain = juce::jmin (1.0f, 2.0f * wet);
            l[i] = l[i] * dryGain + (mid + sideways) * wetGain;
            r[i] = r[i] * dryGain + (mid - sideways) * wetGain;
        }
    }

    juce::AudioParameterFloat *size, *decay, *preDelay, *damping, *lowCut, *highCut, *width, *mix;
    std::array<DelayLine, 8> line;
    std::array<std::array<DelayLine, 4>, 2> diffuse;
    DelayLine pre[2];
    Svf low[2], high[2];
    float length[8] {}, goal[8] {}, damp[8] {};
    float scale = 1, wet = 0, ahead = 0, phase = 0;
};

//==============================================================================
class Modulation final : public Device
{
public:
    static Info describeDevice()   { return { "modulation", "Tidewheel", "Modulation", "Modulation", "Chorus, flanger, phaser, vibrato, tremolo" }; }

    Modulation() : Device (describeDevice())
    {
        section ("Effect");
        type     = &choice ("type", "Type", { "Chorus", "Flanger", "Phaser", "Vibrato", "Tremolo" }, 0);
        depth    = &knob ("depth", "Depth", 0, 100, 50, Unit::percent);
        feedback = &knob ("fb", "Feedback", -90, 90, 0, Unit::percent);
        section ("Speed");
        sync     = &toggle ("sync", "Sync", false);
        note     = &choice ("note", "Note", syncNames(), 8);
        speed    = &knob ("rate", "Rate", 0.02f, 12, 0.6f, Unit::slowHz, 1);
        section ("Output");
        spread   = &knob ("spread", "Stereo", 0, 100, 50, Unit::percent);
        mix      = &knob ("mix", "Mix", 0, 100, 50, Unit::percent);
        presets = { { "Wide Chorus", { { "depth", 60 }, { "rate", 0.45f }, { "spread", 100 } } },
                    { "80s Clean Guitar", { { "depth", 45 }, { "rate", 0.8f }, { "spread", 90 }, { "mix", 45 } } },
                    { "Heavy Riff Phaser", { { "type", 2 }, { "depth", 60 }, { "fb", 55 }, { "rate", 0.35f }, { "mix", 50 } } },
                    { "Amp Tremolo", { { "type", 4 }, { "depth", 60 }, { "rate", 5.5f }, { "spread", 0 }, { "mix", 100 } } },
                    { "Jet Flanger", { { "type", 1 }, { "depth", 90 }, { "fb", 70 }, { "rate", 0.12f } } },
                    { "Slow Phaser", { { "type", 2 }, { "depth", 85 }, { "fb", 45 }, { "rate", 0.2f } } },
                    { "Tremolo 1/8", { { "type", 4 }, { "depth", 80 }, { "sync", 1 }, { "note", 5 }, { "spread", 0 }, { "mix", 100 } } } };
    }

private:
    void prepare() override   { for (auto& d : line) d.prepare ((int) (0.06 * rate)); }
    void clear() override
    {
        for (int c = 0; c < 2; ++c) { line[c].clear(); last[c] = 0; for (auto& z : stage[c]) z = 0; }
        phase = 0; wet = mix->get() * 0.01f; amount = depth->get() * 0.01f;
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (wet, mix->get() * 0.01f, n);
        glide (amount, depth->get() * 0.01f, n);
        const int kind = type->getIndex();
        const double hz = sync->get() ? songBpm / 60.0 / syncBeats (note->getIndex()) : (double) speed->get();
        if (sync->get() && songPlaying)
            phase = songPpq / syncBeats (note->getIndex());
        phase -= std::floor (phase);
        cycle.store ((float) phase, std::memory_order_relaxed);
        const float fb = feedback->get() * 0.01f, offset = 0.5f * spread->get() * 0.01f, ms = (float) rate * 0.001f;
        float* io[2] = { l, r };

        for (int i = 0; i < n; ++i)
        {
            phase += hz / rate; if (phase >= 1) phase -= 1;
            for (int c = 0; c < 2; ++c)
            {
                const float lfo = 0.5f + 0.5f * std::sin (juce::MathConstants<float>::twoPi * ((float) phase + (c == 1 ? offset : 0.0f)));
                const float x = io[c][i];
                float y = 0, blend = wet;
                switch (kind)
                {
                    case 0:
                    {
                        line[c].push (x + last[c] * fb);
                        const float second = 1.0f - lfo;
                        y = 0.7f * (line[c].read ((8.0f + 7.0f * amount * lfo) * ms) + line[c].read ((13.0f + 9.0f * amount * second) * ms));
                        last[c] = std::tanh (y);
                        break;
                    }
                    case 1:
                        line[c].push (x + last[c] * fb);
                        y = line[c].read ((0.3f + 6.0f * amount * lfo) * ms);
                        last[c] = std::tanh (y);
                        break;
                    case 2:
                    {
                        const float f = 200.0f * std::pow (2.0f, 1.0f + 4.5f * amount * lfo);
                        const float t = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.45f, f / (float) rate));
                        const float a = (t - 1.0f) / (t + 1.0f);
                        y = x + last[c] * fb;
                        for (auto& z : stage[c]) { const float out = a * y + z; z = y - a * out; y = out; }
                        last[c] = std::tanh (y);
                        break;
                    }
                    case 3:
                        line[c].push (x);
                        y = line[c].read ((0.5f + 5.0f * amount * lfo) * ms);
                        blend = 1.0f;
                        break;
                    default:
                        y = x * (1.0f - amount * lfo);
                        break;
                }
                io[c][i] = x + blend * (y - x);
            }
        }
    }

    juce::AudioParameterChoice *type, *note;
    juce::AudioParameterFloat *depth, *feedback, *speed, *spread, *mix;
    juce::AudioParameterBool* sync;
    DelayLine line[2];
    float last[2] {}, stage[2][6] {};
    double phase = 0;
    float wet = 0, amount = 0;
};

//==============================================================================
/** The volume dip of a sidechained kick, without needing one. */
class Pump final : public Device
{
public:
    static Info describeDevice()   { return { "pump", "Warpulse", "Pump", "Dynamics", "Sidechain-style pumping in time, no kick needed" }; }

    Pump() : Device (describeDevice())
    {
        showsGainReduction = true;
        section ("Pump");
        note   = &choice ("note", "Every", syncNames(), 8);
        depth  = &knob ("depth", "Depth", 0, 100, 75, Unit::percent);
        hold   = &knob ("hold", "Hold", 0, 60, 5, Unit::percent);
        curve  = &knob ("curve", "Curve", 0.3f, 4, 1.4f, Unit::none, 1);
        offset = &knob ("off", "Offset", -50, 50, 0, Unit::percent);
        presets = { { "House", {} }, { "Subtle Movement", { { "depth", 35 }, { "curve", 1 } } }, { "Hard Chop", { { "note", 5 }, { "depth", 100 }, { "hold", 35 }, { "curve", 0.5f } } } };
    }

private:
    void clear() override   { gain = 1; gainReductionDb = 0; }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        const double beats = syncBeats (note->getIndex()), step = songBpm / (60.0 * rate) / beats;
        double p = songPpq / beats - offset->get() * 0.01;
        cycle.store (songPlaying ? (float) (p - std::floor (p)) : -1.0f, std::memory_order_relaxed);
        const float start = hold->get() * 0.01f, most = depth->get() * 0.01f, bend = curve->get(), quick = onePole (1.5f, rate);
        for (int i = 0; i < n; ++i, p += step)
        {
            float target = 1.0f;   // stopped: nothing to be in time with
            if (songPlaying)
            {
                const float t = juce::jlimit (0.0f, 1.0f, ((float) (p - std::floor (p)) - start) / (1.0f - start));
                target = 1.0f - most * (1.0f - std::pow (t, bend));
            }
            gain += quick * (target - gain);
            l[i] *= gain; r[i] *= gain;
        }
        gainReductionDb.store (juce::jmin (60.0f, -gainToDb (gain)), std::memory_order_relaxed);
    }

    juce::AudioParameterChoice* note;
    juce::AudioParameterFloat *depth, *hold, *curve, *offset;
    float gain = 1;
};

//==============================================================================
class Utility final : public Device
{
public:
    static Info describeDevice()   { return { "utility", "Utility", "Utility", "Utility", "Gain, width, mono, phase and bass mono" }; }

    Utility() : Device (describeDevice())
    {
        section ("Level");
        gain   = &knob ("gain", "Gain", -48, 24, 0, Unit::dB);
        pan    = &knob ("pan", "Balance", -100, 100, 0, Unit::percent);
        section ("Stereo");
        width  = &knob ("width", "Width", 0, 200, 100, Unit::percent);
        bass   = &knob ("bass", "Bass Mono", 20, 500, 20, Unit::Hz, 120);
        mono   = &toggle ("mono", "Mono", false);
        swap   = &toggle ("swap", "Swap L/R", false);
        section ("Phase");
        flipL  = &toggle ("inl", "Invert L", false);
        flipR  = &toggle ("inr", "Invert R", false);
        presets = { { "Double-Tracked Guitars", { { "width", 125 }, { "bass", 180 } } }, { "Mono Check", { { "mono", 1 } } }, { "Bass in the Middle", { { "bass", 120 } } }, { "Wider", { { "width", 140 }, { "bass", 150 } } } };
    }

private:
    void clear() override
    {
        level = dbToGain (gain->get()); wide = mono->get() ? 0.0f : width->get() * 0.01f; balance = pan->get() * 0.01f;
        cut.reset();
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (level, dbToGain (gain->get()), n);
        glide (wide, mono->get() ? 0.0f : width->get() * 0.01f, n);
        glide (balance, pan->get() * 0.01f, n);
        const bool swapped = swap->get(), narrow = bass->get() > 20.5f;
        const float a = flipL->get() ? -1.0f : 1.0f, b = flipR->get() ? -1.0f : 1.0f;
        const float gl = level * juce::jmin (1.0f, 1.0f - balance), gr = level * juce::jmin (1.0f, 1.0f + balance);
        const auto c = Svf::Coefficients::make (Svf::Type::highPass, rate, bass->get(), 0.7071);
        for (int i = 0; i < n; ++i)
        {
            float x = l[i] * a, y = r[i] * b;
            if (swapped) std::swap (x, y);
            const float mid = 0.5f * (x + y);
            float side = 0.5f * (x - y) * wide;
            if (narrow) side = cut.process (side, c);
            l[i] = (mid + side) * gl;
            r[i] = (mid - side) * gr;
        }
    }

    juce::AudioParameterFloat *gain, *pan, *width, *bass;
    juce::AudioParameterBool *mono, *swap, *flipL, *flipR;
    Svf cut;
    float level = 1, wide = 1, balance = 0;
};
}
