#pragma once
#include "Ambience.h"

namespace Devices
{
/** Echoes that turn into a place. Eight long delays, up to four seconds, that
    begin as one clear echo: Scatter pulls their times apart, and with it they
    feed each other more and more; Blur smears every pass. Each line loses by
    its own length, so the whole cloud dies away as evenly as a single echo. */
class Voidtide final : public Device
{
public:
    static Info describeDevice()   { return { "voidtide", "Voidtide", "Echo Cloud", "Delay", "Echoes in time that dissolve into endless clouds" }; }

    struct Tide { const char* name; float ratio[8]; float sway, blur; };
    static constexpr int kTides = 5, kLines = 8;
    static const std::array<Tide, (size_t) kTides>& tides()
    {   // where the lines go with Scatter at 100 %, how much they move, how much they smear by nature
        static const std::array<Tide, (size_t) kTides> list { {
            { "Beacon",    { 1, 1, 0.5f, 0.75f, 0.75f, 0.5f, 0.25f, 0.25f },                    0.5f, 0.0f },
            { "Drift",     { 1, 0.963f, 0.927f, 0.889f, 0.853f, 0.811f, 0.773f, 0.739f },       1.0f, 0.1f },
            { "Swarm",     { 1, 0.619f, 0.383f, 0.827f, 0.293f, 0.709f, 0.467f, 0.197f },       1.0f, 0.0f },
            { "Undertow",  { 1, 0.983f, 0.941f, 0.953f, 0.883f, 0.907f, 0.829f, 0.859f },       0.7f, 0.5f },
            { "Maelstrom", { 1, 0.531f, 0.773f, 0.313f, 0.907f, 0.431f, 0.677f, 0.223f },       2.4f, 0.35f } } };
        return list;
    }

    Voidtide() : Device (describeDevice())
    {
        juce::StringArray names; for (auto& t : tides()) names.add (t.name);
        section ("Echo");
        tide     = &choice ("tide", "Tide", names, 1);
        sync     = &toggle ("sync", "Sync", true);
        note     = &choice ("note", "Note", syncNames(), 8);
        time     = &knob ("time", "Time", 20, 4000, 500, Unit::ms, 600);
        feedback = &knob ("fb", "Feedback", 0, 100, 60, Unit::percent);
        section ("Cloud");
        scatter  = &knob ("scat", "Scatter", 0, 100, 35, Unit::percent);
        blur     = &knob ("blur", "Blur", 0, 100, 40, Unit::percent);
        sink     = &knob ("sink", "Pitch per Echo", -12, 12, 0, Unit::semitones);
        section ("Movement");
        motion   = &knob ("mot", "Motion", 0, 100, 30, Unit::percent);
        speed    = &knob ("speed", "Motion Speed", 0.02f, 4, 0.3f, Unit::slowHz, 0.4f);
        section ("Tone");
        lowCut   = &knob ("lc", "Low Cut", 20, 1000, 120, Unit::Hz, 150);
        highCut  = &knob ("hc", "High Cut", 500, 20000, 9000, Unit::Hz, 5000);
        section ("Output");
        hold     = &toggle ("hold", "Hold", false);
        duck     = &knob ("duck", "Duck", 0, 100, 0, Unit::percent);
        width    = &knob ("width", "Width", 0, 150, 100, Unit::percent);
        mix      = &knob ("mix", "Mix", 0, 100, 35, Unit::percent);

        presets = {
            { "Lantern Row",          { { "tide", 0 }, { "scat", 0 }, { "blur", 0 }, { "fb", 50 }, { "mot", 10 }, { "mix", 30 } } },
            { "Falling Stars",        { { "tide", 0 }, { "note", 11 }, { "scat", 100 }, { "blur", 10 }, { "fb", 55 }, { "mix", 34 } } },
            { "Dissolving Echo",      { { "tide", 1 }, { "note", 9 }, { "scat", 30 }, { "blur", 45 }, { "fb", 68 }, { "mix", 36 } } },
            { "Slow Horizon",         { { "tide", 3 }, { "note", 11 }, { "scat", 70 }, { "blur", 75 }, { "fb", 72 }, { "hc", 6500 }, { "mix", 42 } } },
            { "Clean Guitar Galaxy",  { { "tide", 1 }, { "note", 6 }, { "scat", 60 }, { "blur", 70 }, { "fb", 80 }, { "lc", 220 }, { "duck", 35 }, { "mix", 42 } } },
            { "Solo over the Abyss",  { { "tide", 1 }, { "note", 8 }, { "scat", 25 }, { "blur", 50 }, { "fb", 55 }, { "lc", 250 }, { "hc", 5000 }, { "duck", 55 }, { "mix", 36 } } },
            { "Tremolo Wall",         { { "tide", 2 }, { "note", 9 }, { "scat", 85 }, { "blur", 80 }, { "fb", 82 }, { "lc", 200 }, { "mix", 48 } } },
            { "Breakdown Aftermath",  { { "tide", 3 }, { "note", 10 }, { "scat", 80 }, { "blur", 90 }, { "fb", 86 }, { "lc", 180 }, { "hc", 4500 }, { "duck", 70 }, { "mix", 50 } } },
            { "Ghost Choir",          { { "tide", 2 }, { "sync", 0 }, { "time", 900 }, { "scat", 90 }, { "blur", 90 }, { "fb", 88 }, { "lc", 280 }, { "duck", 30 }, { "mix", 40 } } },
            { "Pipes on the Wind",    { { "tide", 1 }, { "note", 9 }, { "scat", 55 }, { "blur", 65 }, { "fb", 70 }, { "lc", 300 }, { "hc", 6000 }, { "mix", 34 } } },
            { "Sinking Ship",         { { "tide", 1 }, { "note", 8 }, { "scat", 20 }, { "blur", 35 }, { "fb", 78 }, { "sink", -1 }, { "mix", 42 } } },
            { "Ascension",            { { "tide", 3 }, { "note", 10 }, { "scat", 60 }, { "blur", 70 }, { "fb", 76 }, { "sink", 12 }, { "lc", 200 }, { "hc", 8000 }, { "mix", 38 } } },
            { "Bottomless",           { { "tide", 3 }, { "note", 11 }, { "scat", 75 }, { "blur", 80 }, { "fb", 82 }, { "sink", -12 }, { "lc", 35 }, { "hc", 5000 }, { "mix", 44 } } },
            { "Eye of the Maelstrom", { { "tide", 4 }, { "sync", 0 }, { "time", 1600 }, { "scat", 100 }, { "blur", 85 }, { "fb", 93 }, { "mot", 75 }, { "mix", 50 } } },
            { "Iron Hull",            { { "tide", 2 }, { "sync", 0 }, { "time", 70 }, { "scat", 60 }, { "blur", 20 }, { "fb", 84 }, { "mot", 15 }, { "mix", 34 } } },
            { "Supernova Tail",       { { "tide", 4 }, { "sync", 0 }, { "time", 3200 }, { "scat", 85 }, { "blur", 100 }, { "fb", 95 }, { "mot", 45 }, { "hc", 11000 }, { "mix", 52 } } },
            { "Held Breath",          { { "tide", 1 }, { "note", 10 }, { "scat", 60 }, { "blur", 80 }, { "fb", 80 }, { "hold", 1 }, { "mix", 50 } } },
            { "Send (100 % wet)",     { { "mix", 100 } } } };
    }
    double getTailLengthSeconds() const override
    {
        const double g = juce::jlimit (0.001, 0.995, feedback->get() * 0.01);
        return juce::jmin (120.0, 1.0 + 4.0 * seconds (120.0) * juce::jmax (1.0, -3.0 / std::log10 (g) / 3.0));
    }

    /** For the picture: how loud the cloud is, 0 to 1. */
    std::atomic<float> fill { 0.0f };
    double seconds (double bpm) const   { return juce::jlimit (0.005, 4.0, sync->get() ? syncBeats (note->getIndex()) * 60.0 / bpm : time->get() * 0.001); }

private:
    static constexpr float kPi2 = juce::MathConstants<float>::twoPi, kWindowMs = 60.0f;
    static constexpr float kDoorMs[4] = { 5.3f, 8.9f, 14.3f, 22.7f };

    void prepare() override
    {
        for (auto& l : line) l.prepare ((int) (4.2 * rate));
        for (auto& s : smear) s.prepare ((int) (0.25 * rate));
        for (auto& s : shifter) s.line.prepare ((int) (0.10 * rate));
        for (auto& c : door) for (auto& d : c) d.prepare ((int) (0.03 * rate));
    }
    void clear() override
    {
        for (auto& l : line) l.clear();
        for (auto& s : smear) s.clear();
        for (auto& c : door) for (auto& d : c) d.clear();
        for (auto& f : low) f.reset();
        for (auto& f : high) f.reset();
        for (int k = 0; k < kLines; ++k) { shifter[k].line.clear(); shifter[k].at = (float) k * 0.117f; whole[k] = old[k] = 0; fade[k] = 1; }
        apart = scatter->get() * 0.01f; soften = blurNow(); bent = std::abs (sink->get()) > 0.01f ? 1.0f : 0.0f; still = hold->get() ? 1.0f : 0.0f;
        swayed = false; dry = dryGain(); wet = wetGain(); phase = 0; follower = 0; level = 0; quiet = 1; fill = 0;
    }
    float blurNow() const   { return juce::jmin (1.0f, blur->get() * 0.01f + tides()[(size_t) tide->getIndex()].blur * juce::jmin (1.0f, blur->get() * 0.05f)); }
    float dryGain() const   { return juce::jmin (1.0f, 2.0f - 0.02f * mix->get()); }
    float wetGain() const   { return juce::jmin (1.0f, 0.02f * mix->get()); }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        const auto& t = tides()[(size_t) tide->getIndex()];
        const bool holding = hold->get();
        glide (apart, scatter->get() * 0.01f, n); glide (soften, blurNow(), n);
        glide (bent, std::abs (sink->get()) > 0.01f ? 1.0f : 0.0f, n); glide (still, holding ? 1.0f : 0.0f, n);
        glide (dry, dryGain(), n); glide (wet, wetGain(), n);

        const double base = seconds (songBpm) * rate;
        const float ms = (float) rate * 0.001f, loop = juce::jmin (1.0f, feedback->get() * 0.01f), step = 1.0f / (30.0f * ms);
        const float bend = bent * (1 - still), window = kWindowMs * ms, ratio = std::pow (2.0f, sink->get() / 12.0f);
        phase += (float) (speed->get() * n / rate); if (phase >= 1) phase -= 1;
        const float sway = 2.2f * t.sway * motion->get() * 0.01f * (1 - still) * ms;

        float keep[kLines], part[kLines], move[kLines];
        for (int k = 0; k < kLines; ++k)
        {
            const float share = 1 + (t.ratio[k] - 1) * apart;
            const double goal = base * share;
            // A new time fades over from the old one: no swoop, no click.
            if (whole[k] <= 0) whole[k] = old[k] = goal;
            if (fade[k] >= 1 && ! holding && std::abs (goal - whole[k]) > 0.5) { old[k] = whole[k]; whole[k] = goal; fade[k] = 0; }
            // Each line loses what the echo loses in that time: Feedback is per Time, whatever Scatter does.
            const float g = std::pow (juce::jmax (1.0e-5f, loop), share);
            keep[k] = g + (1 - g) * still;
            part[k] = 0.31f + 0.027f * (float) k;   // how much of the way goes through the smear
            const float now = sway * std::sin (kPi2 * (phase + (float) k * 0.381966f));
            if (! swayed) swing[k] = now;
            move[k] = (now - swing[k]) / (float) n;
        }
        swayed = true;

        const auto cl = Svf::Coefficients::make (Svf::Type::highPass, rate, lowCut->get(), 0.6), ch = Svf::Coefficients::make (Svf::Type::lowPass, rate, highCut->get(), 0.6);
        const float angle = apart * (float) juce::MathConstants<double>::pi * 0.25f, co = std::cos (angle), si = std::sin (angle);
        // Lines that say the same add up, lines that differ do not.
        const float gather = 0.25f + 0.25f * juce::jmin (1.0f, apart * 4);
        const float smooth1 = 0.68f * soften, spread = width->get() * 0.01f, ducking = duck->get() * 0.01f;
        const float rise = onePole (8.0f, rate), fall = onePole (350.0f, rate);
        float loudest = 0;

        for (int i = 0; i < n; ++i)
        {
            const float direct[2] = { l[i], r[i] };
            const float a = juce::jmax (std::abs (direct[0]), std::abs (direct[1]));
            follower += (a > follower ? rise : fall) * (a - follower);

            float in[2];
            for (int c = 0; c < 2; ++c)
            {
                float x = direct[c];
                for (int k = 0; k < 4; ++k) x = Ambience::allpass (door[c][k], x, juce::roundToInt (kDoorMs[k] * (c == 0 ? 1.0f : 1.071f) * ms), 0.6f);
                in[c] = (1 - still) * (direct[c] + soften * (x - direct[c]));
            }

            float x[kLines];
            for (int k = 0; k < kLines; ++k)
            {
                swing[k] += move[k];
                auto read = [&] (double length, float& wayOfSmear)
                {
                    wayOfSmear = juce::jmin ((float) length * part[k], 0.24f * (float) rate);
                    if (still > 0.9999f)   // whole samples: reading between them would wear the held cloud away
                    {
                        wayOfSmear = std::round (juce::jmax (2.0f, wayOfSmear));
                        return line[k].read (juce::jmax (2, juce::roundToInt (length) - (int) wayOfSmear));
                    }
                    return Ambience::smooth (line[k], juce::jmax (2.0, length - wayOfSmear - bend * 0.5f * window + swing[k] + (double) sway));
                };
                float s1, y = read (whole[k], s1), back = Ambience::smooth (smear[k], juce::jmax (2.0f, s1));
                if (fade[k] < 1)
                {
                    float s0; const float y0 = read (old[k], s0), b0 = Ambience::smooth (smear[k], juce::jmax (2.0f, s0));
                    y = y0 + fade[k] * (y - y0); back = b0 + fade[k] * (back - b0);
                    fade[k] = juce::jmin (1.0f, fade[k] + step);
                }
                const float v = y - smooth1 * back;
                smear[k].push (v); y = back + smooth1 * v;

                if (bend > 1.0e-4f) y += bend * (shifter[k].process (y, ratio, window) - y);
                const float toned = high[k].process (low[k].process (y, cl), ch);
                x[k] = still > 0.9999f ? y : toned + still * (y - toned);
            }

            float out[2] = { 0, 0 };
            for (int k = 0; k < kLines; ++k) { out[k & 1] += gather * x[k]; x[k] *= keep[k]; }

            // From every line to itself (one clear echo) to every line to all others; nothing is lost or gained.
            for (int h = 4; h >= 1; h /= 2)
                for (int j = 0; j < kLines; j += 2 * h)
                    for (int k = j; k < j + h; ++k) { const float u = x[k], v = x[k + h]; x[k] = co * u - si * v; x[k + h] = si * u + co * v; }

            for (int k = 0; k < kLines; ++k)
            {
                const float v = x[k] + in[k & 1], e = std::abs (v);
                line[k].push (e <= 1.0f ? v : std::copysign (1.0f + std::tanh (0.5f * (e - 1.0f)), v));   // with Feedback at 100 % it fills up and stays there
            }

            quiet = ducking > 0 ? 1.0f - ducking * 0.94f * juce::jlimit (0.0f, 1.0f, follower * 5.0f) : 1.0f;
            loudest = juce::jmax (loudest, std::abs (out[0]), std::abs (out[1]));
            const float m = 0.5f * (out[0] + out[1]), s = 0.5f * (out[0] - out[1]) * spread;
            l[i] = dry * direct[0] + wet * quiet * (m + s);
            r[i] = dry * direct[1] + wet * quiet * (m - s);
        }
        level = juce::jmax (loudest, level * std::exp (-(float) n / (0.15f * (float) rate)));
        fill.store (juce::jlimit (0.0f, 1.0f, 1.0f + gainToDb (level) / 48.0f), std::memory_order_relaxed);
    }

    juce::AudioParameterChoice *tide, *note;
    juce::AudioParameterBool *sync, *hold;
    juce::AudioParameterFloat *time, *feedback, *scatter, *blur, *sink, *motion, *speed, *lowCut, *highCut, *duck, *width, *mix;

    DelayLine line[kLines], smear[kLines], door[2][4];
    Ambience::Shifter shifter[kLines];
    Svf low[kLines], high[kLines];
    double whole[kLines] {}, old[kLines] {};
    float fade[kLines] {}, swing[kLines] {};
    bool swayed = false;
    float apart = 0, soften = 0, bent = 0, still = 0, dry = 1, wet = 0, phase = 0, follower = 0, level = 0, quiet = 1;
};
}
