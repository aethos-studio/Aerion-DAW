#pragma once
#include "Device.h"

namespace Devices
{
/** A reverb for places that do not exist: tails of up to a minute, a slow
    bloom, a shimmer that climbs with every pass, and Freeze to hold it all.
    Sixteen long delays that feed one another through a lossless mix; what is
    lost on the way is decided by Decay, Lows and Highs alone, so it cannot
    run away. */
class Ambience final : public Device
{
public:
    static Info describeDevice()   { return { "ambience", "Everdeep", "Ambient Reverb", "Reverb", "Vast, slow spaces: long tails, shimmer and freeze" }; }

    struct Place { const char* name; const char* picture; float stretch, lows, highs, sway; };
    static constexpr int kPlaces = 5;
    static const std::array<Place, (size_t) kPlaces>& places()
    {   //                                         size   how long lows and highs last, movement
        static const std::array<Place, (size_t) kPlaces> list { {
            { "Mist",   "land-air-mist.jpg",   0.80f, 0.70f, 0.75f, 1.5f },
            { "Nave",   "land-air-nave.jpg",   1.00f, 1.10f, 0.60f, 0.6f },
            { "Cavern", "land-air-cavern.jpg", 1.15f, 1.45f, 0.35f, 0.8f },
            { "Canyon", "land-air-canyon.jpg", 1.60f, 0.90f, 0.50f, 0.5f },
            { "Void",   "land-air-void.jpg",   1.45f, 1.30f, 0.90f, 2.0f } } };
        return list;
    }

    Ambience() : Device (describeDevice())
    {
        juce::StringArray names; for (auto& p : places()) names.add (p.name);
        section ("Space");
        place    = &choice ("space", "Space", names, 1);
        size     = &knob ("size", "Size", 0, 100, 60, Unit::percent);
        decay    = &knob ("decay", "Decay", 1, 60, 8, Unit::seconds, 10);
        preDelay = &knob ("pre", "Pre-Delay", 0, 500, 20, Unit::ms, 80);
        bloom    = &knob ("bloom", "Bloom", 0, 100, 40, Unit::percent);
        section ("Shimmer");
        shimmer  = &knob ("shim", "Shimmer", 0, 100, 0, Unit::percent);
        interval = &choice ("up", "Shimmer Pitch", { "Octave Up", "Fifth and Octave", "Two Octaves Up", "Octave Down", "Octaves Up and Down" }, 0);
        section ("Movement");
        motion   = &knob ("mot", "Motion", 0, 100, 35, Unit::percent);
        speed    = &knob ("speed", "Motion Speed", 0.02f, 2, 0.2f, Unit::slowHz, 0.3f);
        section ("Tone");
        lows     = &knob ("lows", "Lows", 20, 200, 100, Unit::percent, 100);
        highs    = &knob ("highs", "Highs", 5, 200, 100, Unit::percent, 100);
        lowCut   = &knob ("lc", "Low Cut", 20, 1000, 120, Unit::Hz, 150);
        highCut  = &knob ("hc", "High Cut", 1000, 20000, 14000, Unit::Hz, 6000);
        section ("Output");
        freeze   = &toggle ("freeze", "Freeze", false);
        duck     = &knob ("duck", "Duck", 0, 100, 0, Unit::percent);
        width    = &knob ("width", "Width", 0, 150, 100, Unit::percent);
        mix      = &knob ("mix", "Mix", 0, 100, 35, Unit::percent);

        presets = {
            { "Morning Fog",        { { "space", 0 }, { "size", 45 }, { "decay", 6 }, { "bloom", 55 }, { "mot", 45 }, { "mix", 38 } } },
            { "Breath on Glass",    { { "space", 0 }, { "size", 25 }, { "decay", 3.5f }, { "bloom", 30 }, { "highs", 140 }, { "lc", 300 }, { "mix", 30 } } },
            { "Vespers",            { { "space", 1 }, { "size", 65 }, { "decay", 9 }, { "pre", 45 }, { "bloom", 30 }, { "mix", 34 } } },
            { "Choir of Ash",       { { "space", 1 }, { "size", 80 }, { "decay", 14 }, { "bloom", 65 }, { "shim", 25 }, { "up", 1 }, { "highs", 70 }, { "mix", 42 } } },
            { "Under the Mountain", { { "space", 2 }, { "size", 75 }, { "decay", 16 }, { "bloom", 50 }, { "lows", 130 }, { "highs", 60 }, { "lc", 60 }, { "mix", 40 } } },
            { "The Deep Lake",      { { "space", 2 }, { "size", 90 }, { "decay", 24 }, { "bloom", 70 }, { "shim", 30 }, { "up", 3 }, { "lc", 45 }, { "hc", 7000 }, { "mix", 42 } } },
            { "Echoing Walls",      { { "space", 3 }, { "size", 95 }, { "decay", 7 }, { "pre", 180 }, { "bloom", 0 }, { "mot", 15 }, { "mix", 34 } } },
            { "Last Light",         { { "space", 3 }, { "size", 70 }, { "decay", 12 }, { "pre", 60 }, { "bloom", 45 }, { "shim", 15 }, { "mix", 38 } } },
            { "Event Horizon",      { { "space", 4 }, { "size", 100 }, { "decay", 45 }, { "bloom", 85 }, { "mot", 60 }, { "speed", 0.08f }, { "mix", 50 } } },
            { "Stairway of Stars",  { { "space", 4 }, { "size", 80 }, { "decay", 18 }, { "bloom", 60 }, { "shim", 70 }, { "up", 0 }, { "mix", 45 } } },
            { "Glass Cathedral",    { { "space", 1 }, { "size", 75 }, { "decay", 15 }, { "bloom", 50 }, { "shim", 55 }, { "up", 1 }, { "highs", 150 }, { "lc", 250 }, { "mix", 42 } } },
            { "Snowblind",          { { "space", 0 }, { "size", 70 }, { "decay", 20 }, { "bloom", 80 }, { "shim", 45 }, { "up", 2 }, { "hc", 9000 }, { "lc", 350 }, { "mix", 40 } } },
            { "Heaven and Earth",   { { "space", 4 }, { "size", 85 }, { "decay", 22 }, { "bloom", 65 }, { "shim", 50 }, { "up", 4 }, { "lc", 50 }, { "mix", 45 } } },
            { "Clean Guitar Drift", { { "space", 0 }, { "size", 60 }, { "decay", 7 }, { "pre", 40 }, { "bloom", 35 }, { "shim", 18 }, { "lc", 220 }, { "duck", 30 }, { "mix", 40 } } },
            { "Breakdown Intro",    { { "space", 2 }, { "size", 85 }, { "decay", 12 }, { "pre", 30 }, { "bloom", 60 }, { "lc", 160 }, { "highs", 80 }, { "mix", 55 } } },
            { "Whistle over the Glen", { { "space", 3 }, { "size", 60 }, { "decay", 6 }, { "pre", 90 }, { "bloom", 25 }, { "lc", 250 }, { "duck", 25 }, { "mix", 32 } } },
            { "Voice from Afar",    { { "space", 1 }, { "size", 70 }, { "decay", 8 }, { "pre", 70 }, { "bloom", 40 }, { "lc", 280 }, { "duck", 55 }, { "mix", 40 } } },
            { "Frozen Moment",      { { "space", 4 }, { "size", 70 }, { "decay", 30 }, { "bloom", 60 }, { "freeze", 1 }, { "mix", 50 } } },
            { "Send (100 % wet)",   { { "mix", 100 } } } };
    }
    double getTailLengthSeconds() const override   { return (double) decay->get() + 1.0; }

    /** How much is sounding in the space, for the picture: 0 to 1. */
    std::atomic<float> fill { 0.0f };

private:
    friend class Voidtide;   // the same delays
    static constexpr int kLines = 16, kShifters = 4;
    static constexpr float kLineMs[kLines]  = { 37.1f, 41.9f, 46.3f, 52.7f, 58.1f, 63.7f, 69.1f, 75.7f, 82.3f, 88.9f, 96.1f, 104.3f, 113.3f, 123.1f, 135.7f, 148.9f };
    static constexpr float kShortMs[4]      = { 4.77f, 7.31f, 11.93f, 17.21f };
    static constexpr float kBloomMs[4]      = { 43.7f, 67.3f, 97.1f, 139.9f };
    static constexpr float kPi2 = juce::MathConstants<float>::twoPi;

    /** Reads between samples without dulling the sound, however long it goes round. */
    static float smooth (const DelayLine& d, double delay) noexcept
    {
        const int whole = (int) delay; const float t = (float) (delay - whole);
        if (t < 1.0e-6f) return d.read (whole);
        const float a = d.read (whole - 1), b = d.read (whole), c = d.read (whole + 1), e = d.read (whole + 2);
        return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - e + t * (3 * (b - c) + e - a)));
    }
    static float allpass (DelayLine& d, float x, int delay, float k) noexcept
    {
        const float held = d.read (delay), v = x - k * held;
        d.push (v);
        return held + k * v;
    }

    /** Changes the pitch with two reading heads that take turns. The two always
        add up to one, so it never makes anything louder. */
    struct Shifter
    {
        DelayLine line; float at = 0;
        float process (float x, float ratio, float window) noexcept
        {
            line.push (x);
            at += std::abs (1.0f - ratio) / window; if (at >= 1) at -= 1;
            const float other = at >= 0.5f ? at - 0.5f : at + 0.5f;
            auto head = [&] (float p) { const float s = std::sin (juce::MathConstants<float>::pi * p); return s * s * line.read (2.0f + window * (ratio > 1 ? 1 - p : p)); };
            return head (at) + head (other);
        }
    };

    void prepare() override
    {
        for (auto& l : line) l.prepare ((int) (0.60 * rate));
        for (int c = 0; c < 2; ++c)
        {
            for (auto& d : shortOnes[c]) d.prepare ((int) (0.03 * rate));
            for (auto& d : bloomOnes[c]) d.prepare ((int) (0.40 * rate));
            pre[c].prepare ((int) (0.52 * rate));
        }
        for (auto& s : shifter) s.line.prepare ((int) (0.12 * rate));
    }

    void clear() override
    {
        for (auto& l : line) l.clear();
        for (int c = 0; c < 2; ++c)
        {
            for (auto& d : shortOnes[c]) d.clear();
            for (auto& d : bloomOnes[c]) d.clear();
            pre[c].clear(); low[c].reset(); high[c].reset();
        }
        for (int k = 0; k < kShifters; ++k) { shifter[k].line.clear(); shifter[k].at = (float) k * 0.21f; }
        for (int k = 0; k < kLines; ++k) { bass[k] = body[k] = 0; length[k] = 0; }
        stretch = lineScale(); dry = dryGain(); wet = wetGain(); ahead = preDelay->get() * 0.001f * (float) rate; swell = bloom->get() * 0.01f;
        climb = freeze->get() ? 0.0f : shimmer->get() * 0.01f; hold = freeze->get() ? 1.0f : 0.0f; phase = 0; follower = 0; quiet = 1; level = 0; fill = 0;
    }

    float lineScale() const   { return (0.35f + 1.25f * size->get() * 0.01f) * places()[(size_t) place->getIndex()].stretch; }
    float dryGain() const     { return juce::jmin (1.0f, 2.0f - 0.02f * mix->get()); }
    float wetGain() const     { return juce::jmin (1.0f, 0.02f * mix->get()); }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        const auto& p = places()[(size_t) place->getIndex()];
        const bool frozen = freeze->get();
        glide (stretch, lineScale(), n);
        glide (dry, dryGain(), n); glide (wet, wetGain(), n);
        glide (ahead, preDelay->get() * 0.001f * (float) rate, n);
        glide (swell, bloom->get() * 0.01f, n);
        glide (hold, frozen ? 1.0f : 0.0f, n);
        glide (climb, shimmer->get() * 0.01f, n);

        const float ms = (float) rate * 0.001f, seconds = decay->get(), spread = width->get() * 0.01f;
        phase += (float) (speed->get() * n / rate); if (phase >= 1) phase -= 1;
        const float sway = 1.6f * p.sway * motion->get() * 0.01f * (1 - hold);
        const float longLows = juce::jmin (90.0f, seconds * p.lows * lows->get() * 0.01f), shortHighs = juce::jmin (90.0f, seconds * p.highs * highs->get() * 0.01f);
        const float kBass = onePole (1000.0f / (kPi2 * 250.0f), rate), kBody = onePole (1000.0f / (kPi2 * 3200.0f), rate);
        double step[kLines]; float gl[kLines], gm[kLines], gh[kLines], mean = 0;
        for (int k = 0; k < kLines; ++k)
        {
            const float len = kLineMs[k] * stretch, s = -3.0f * len * 0.001f;
            double goal = (double) ((len + sway * std::sin (kPi2 * (phase * (1.0f + 0.07f * (float) (k % 5)) + (float) k / kLines))) * ms);
            if (frozen) goal = std::round (goal);
            if (length[k] <= 0) length[k] = goal;
            // Never more than a slight bend in pitch, also when Size is turned.
            step[k] = juce::jlimit (-0.03, 0.03, (goal - length[k]) / n);
            if (std::abs (goal - length[k]) < 1.0e-3) { length[k] = goal; step[k] = 0; }
            auto held = [&] (float g) { return g + (1 - g) * hold; };
            const float mid = std::pow (10.0f, s / seconds); mean += mid / kLines;
            gm[k] = held (mid); gl[k] = held (std::pow (10.0f, s / longLows)); gh[k] = held (std::pow (10.0f, s / shortHighs));
        }
        // A long decay piles up: less goes in, so that Decay is not a volume control.
        const float feed = (1 - hold) * 0.62f * std::pow (juce::jmax (1.0e-4f, 1 - mean * mean), 0.36f);
        static constexpr float kRatios[5][2] = { { 2, 2 }, { 1.5f, 2 }, { 4, 2 }, { 0.5f, 0.5f }, { 2, 0.5f } };
        const auto* ratio = kRatios[interval->getIndex()];
        const float window = 85.0f * ms, shifted = climb * (1 - hold);

        const auto cl = Svf::Coefficients::make (Svf::Type::highPass, rate, lowCut->get(), 0.6);
        const auto ch = Svf::Coefficients::make (Svf::Type::lowPass, rate, highCut->get(), 0.6);
        const float rise = onePole (8.0f, rate), fall = onePole (350.0f, rate), ducking = duck->get() * 0.01f;
        float loudest = 0;

        for (int i = 0; i < n; ++i)
        {
            const float direct[2] = { l[i], r[i] };
            const float a = juce::jmax (std::abs (direct[0]), std::abs (direct[1]));
            follower += (a > follower ? rise : fall) * (a - follower);

            float in[2];
            for (int c = 0; c < 2; ++c)
            {
                pre[c].push (direct[c]);
                float x = low[c].process (pre[c].read (ahead), cl);
                const float side = c == 0 ? 1.0f : 1.063f;
                for (int k = 0; k < 4; ++k) x = allpass (shortOnes[c][k], x, juce::roundToInt (kShortMs[k] * side * ms), 0.62f);
                float slow = x;
                for (int k = 0; k < 4; ++k) slow = allpass (bloomOnes[c][k], slow, juce::roundToInt (kBloomMs[k] * side * ms), 0.66f);
                in[c] = feed * (x * (1 - swell) + 1.15f * slow * swell);
            }

            float x[kLines];
            for (int k = 0; k < kLines; ++k)
            {
                length[k] += step[k];
                const float y = smooth (line[k], length[k]);
                bass[k] += kBass * (y - bass[k]);
                body[k] += kBody * (y - body[k]);
                x[k] = gh[k] * (y - body[k]) + gm[k] * (body[k] - bass[k]) + gl[k] * bass[k];
                if (hold > 0.9999f) x[k] = y;
            }
            float out[2] = { 0, 0 };
            for (int k = 0; k < kLines; ++k) out[k & 1] += (k & 2 ? -x[k] : x[k]);

            for (int h = 1; h < kLines; h *= 2)   // every line to every other, nothing lost and nothing gained
                for (int j = 0; j < kLines; j += 2 * h)
                    for (int k = j; k < j + h; ++k) { const float u = x[k], v = x[k + h]; x[k] = u + v; x[k + h] = u - v; }
            for (auto& v : x) v *= 0.25f;

            if (shifted > 1.0e-4f)
                for (int k = 0; k < kShifters; ++k)
                    x[k] += shifted * (shifter[k].process (x[k], ratio[k & 1], window * (1.0f + 0.11f * (float) k)) - x[k]);

            for (int k = 0; k < kLines; ++k) line[k].push (juce::jlimit (-8.0f, 8.0f, x[k] + (k & 4 ? -in[k & 1] : in[k & 1])));

            quiet = 1;
            if (ducking > 0) quiet = 1.0f - ducking * 0.94f * juce::jlimit (0.0f, 1.0f, follower * 5.0f);
            const float wl = high[0].process (0.5f * out[0], ch), wr = high[1].process (0.5f * out[1], ch);
            loudest = juce::jmax (loudest, std::abs (wl), std::abs (wr));
            const float m = 0.5f * (wl + wr), s = 0.5f * (wl - wr) * spread;
            l[i] = dry * direct[0] + wet * quiet * (m + s);
            r[i] = dry * direct[1] + wet * quiet * (m - s);
        }
        level = juce::jmax (loudest, level * std::exp (-(float) n / (0.4f * (float) rate)));
        fill.store (juce::jlimit (0.0f, 1.0f, 1.0f + gainToDb (level) / 54.0f), std::memory_order_relaxed);
    }

    juce::AudioParameterChoice *place, *interval;
    juce::AudioParameterBool* freeze;
    juce::AudioParameterFloat *size, *decay, *preDelay, *bloom, *shimmer, *motion, *speed, *lows, *highs, *lowCut, *highCut, *duck, *width, *mix;

    DelayLine line[kLines], shortOnes[2][4], bloomOnes[2][4], pre[2];
    Shifter shifter[kShifters];
    Svf low[2], high[2];
    double length[kLines] {};
    float bass[kLines] {}, body[kLines] {};
    float stretch = 1, dry = 1, wet = 0, ahead = 0, swell = 0, climb = 0, hold = 0, phase = 0, follower = 0, quiet = 1, level = 0;
};
}
