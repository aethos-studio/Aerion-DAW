#pragma once
#include "Guitar.h"
#include "Instruments.h"

namespace Devices
{
/** An electric guitar recorded straight from its pickup, played by one or two
    guitarists, each through an amp of their own (the ones from Ironmaw). */
class Ravenstring final : public Device
{
public:
    static Info describeDevice()   { return { "guitar", "Ravenstring", "Guitar", "Guitar", "A recorded electric guitar with its amps, from clean to metal", true }; }
    static constexpr int kStrings[6] = { 40, 45, 50, 55, 59, 64 };   // E A D G B E
    static constexpr int kDirect = 5;   // no amp

    Ravenstring() : Device (describeDevice())
    {
        section ("Hands");
        shape   = &choice ("play", "Play", { "Single Notes", "Octaves", "Power Chords", "Big Power Chords" }, 0);
        mute    = &knob ("mute", "Palm Mute", 0, 100, 0, Unit::percent);
        touch   = &toggle ("soft", "Mute Soft Notes", false);
        pick    = &knob ("pick", "Pick", 0, 100, 50, Unit::percent);
        strum   = &knob ("strum", "Strum", 0, 80, 6, Unit::ms, 20);
        vibrato = &knob ("vib", "Vibrato", 0, 100, 0, Unit::percent);
        slide   = &knob ("gl", "Slide", 0, 400, 0, Unit::ms, 80);
        release = &knob ("r", "Release", 10, 3000, 90, Unit::ms, 300);
        tune    = &knob ("tune", "Tune", -12, 12, 0, Unit::semitones);
        mono    = &toggle ("mono", "One String", false);
        section ("Amp");
        model    = &choice ("model", "Amp", { "Clean", "Crunch", "Classic Rock", "High Gain", "Modern Metal", "No Amp" }, 1);
        drive    = &knob ("drive", "Gain", 0, 10, 4);
        low      = &knob ("bass", "Bass", 0, 10, 5);
        middle   = &knob ("mid", "Middle", 0, 10, 5);
        treble   = &knob ("treb", "Treble", 0, 10, 5);
        boost    = &toggle ("bon", "Boost", false);
        gate     = &toggle ("gon", "Gate", false);
        cab      = &choice ("cab", "Cabinet", { "Open 1x12", "Vintage 4x12", "Modern 4x12" }, 0);
        section ("Output");
        twin     = &knob ("twin", "Double", 0, 100, 0, Unit::percent);
        room     = &knob ("room", "Room", 0, 100, 10, Unit::percent);
        gain     = &knob ("gain", "Volume", -36, 12, -6, Unit::dB);

        presets = {
            { "Glass Morning",       { { "model", 0 }, { "drive", 2.5f }, { "treb", 6 }, { "r", 900 }, { "twin", 45 }, { "room", 35 } } },
            { "Lonely Lighthouse",   { { "model", 0 }, { "drive", 3 }, { "pick", 25 }, { "treb", 4 }, { "vib", 15 }, { "r", 1400 }, { "room", 50 } } },
            { "Edge of Breaking",    { { "model", 1 }, { "drive", 3.5f }, { "strum", 14 }, { "twin", 30 } } },
            { "Garage Chords",       { { "play", 2 }, { "model", 1 }, { "drive", 6.5f }, { "mid", 6 }, { "strum", 9 }, { "twin", 60 }, { "cab", 1 } } },
            { "Stadium Riff",        { { "play", 2 }, { "model", 2 }, { "drive", 5.5f }, { "mid", 6 }, { "twin", 80 }, { "cab", 1 }, { "room", 15 } } },
            { "Punk Fist",           { { "play", 3 }, { "model", 2 }, { "drive", 7.5f }, { "treb", 6 }, { "pick", 70 }, { "strum", 4 }, { "twin", 100 }, { "cab", 1 } } },
            { "Thrash Engine",       { { "play", 2 }, { "soft", 1 }, { "model", 3 }, { "drive", 6 }, { "bass", 6 }, { "mid", 3.5f }, { "treb", 6.5f }, { "pick", 75 }, { "strum", 2 }, { "r", 40 }, { "bon", 1 }, { "gon", 1 }, { "twin", 100 }, { "cab", 1 }, { "room", 0 } } },
            { "Black Feather",       { { "play", 2 }, { "soft", 1 }, { "model", 4 }, { "drive", 5 }, { "mid", 5.5f }, { "pick", 70 }, { "strum", 2 }, { "r", 40 }, { "bon", 1 }, { "gon", 1 }, { "twin", 100 }, { "cab", 2 }, { "room", 0 } } },
            { "Drop C Hammer",       { { "play", 2 }, { "soft", 1 }, { "tune", -4 }, { "model", 4 }, { "drive", 4.5f }, { "bass", 4 }, { "mid", 6.5f }, { "treb", 6 }, { "pick", 85 }, { "strum", 1 }, { "r", 35 }, { "bon", 1 }, { "gon", 1 }, { "twin", 100 }, { "cab", 2 }, { "room", 0 } } },
            { "Chug Machine",        { { "mute", 75 }, { "model", 4 }, { "drive", 5 }, { "bass", 5 }, { "mid", 6 }, { "pick", 85 }, { "r", 30 }, { "bon", 1 }, { "gon", 1 }, { "twin", 100 }, { "cab", 2 }, { "room", 0 } } },
            { "Tremolo Storm",       { { "model", 3 }, { "drive", 7 }, { "bass", 4 }, { "treb", 7 }, { "pick", 60 }, { "r", 200 }, { "twin", 100 }, { "cab", 1 }, { "room", 40 } } },
            { "Funeral Bell",        { { "play", 3 }, { "model", 2 }, { "drive", 10 }, { "bass", 7.5f }, { "treb", 4 }, { "pick", 35 }, { "strum", 22 }, { "r", 900 }, { "twin", 90 }, { "cab", 1 }, { "room", 25 } } },
            { "Raven's Cry",         { { "mono", 1 }, { "gl", 45 }, { "vib", 45 }, { "model", 3 }, { "drive", 6.5f }, { "mid", 7 }, { "treb", 5 }, { "bon", 1 }, { "r", 180 }, { "twin", 20 }, { "cab", 1 }, { "room", 40 } } },
            { "Twin Ravens",         { { "mono", 1 }, { "gl", 30 }, { "vib", 30 }, { "play", 1 }, { "model", 4 }, { "drive", 5.5f }, { "mid", 7 }, { "r", 150 }, { "twin", 80 }, { "cab", 1 }, { "room", 30 } } },
            { "Straight from the Pickup", { { "model", 5 }, { "room", 0 } } } };
    }
    double getTailLengthSeconds() const override   { return 0.006 * release->get() + 0.3; }

private:
    static constexpr int kTogether = 3;
    struct Voice
    {
        /** One string under both guitarists' hands. */
        struct String
        {
            bool on = false;
            float interval = 0, wait = 0, loud = 1;
            const Recording::Layer* layer = nullptr;
            Recording::Take take[2];
            double at[2] {};
            float last = 0; int pluck = 0;
        };
        int note = 40; float velocity = 0; juce::uint32 order = 0; bool held = false;
        Envelope amp;
        String strings[kTogether];
        DelayLine wire[kTogether];   // when the recordings are not here
        float pitch = 40, t = 0, damp = 0, dull[2] {}, dull2[2] {}, off = 0;
    };

    void prepare() override
    {
        here = RecordingLibrary::installed();
        if (sound == nullptr && here) sound = library->get ("guitar-picked");
        for (auto& v : voices.list) for (auto& w : v.wire) w.prepare ((int) (rate / 25.0));
        for (auto& a : rig) { a.setRateAndBufferSizeDetails (rate, kRun); a.prepareToPlay (rate, kRun); }
        late.prepare ((int) (0.03 * rate));
        setLatencySamples (rig[0].getLatencySamples());
    }
    void clear() override
    {
        voices.stop(); lastPitch = -1; turn = 0; source = {}; level = dbToGain (gain->get()); wide = twin->get() * 0.01f; late.clear();
        for (auto& a : rig) a.reset();
        for (auto& v : voices.list) for (int s = 0; s < kTogether; ++s) { v.strings[s].layer = nullptr; v.strings[s].on = false; v.wire[s].clear(); }
    }

    void handleMidi (const juce::MidiMessage& m) override
    {
        if (sound != nullptr && isNonRealtime()) RecordingLibrary::wait (*sound);
        if (m.isNoteOn() && mono->get())
            for (auto& v : voices.list) if (v.amp.active() && v.held) { v.held = false; v.amp.release(); }
        voices.handle (m, [this] (Voice& v, bool) { begin (v); });
    }

    void begin (Voice& v)
    {
        static constexpr int kShapes[4][kTogether] = { { 0, -1, -1 }, { 0, 12, -1 }, { 0, 7, -1 }, { 0, 7, 12 } };
        const auto* intervals = kShapes[shape->getIndex()];
        v.pitch = slide->get() > 0.5f && lastPitch >= 0 ? lastPitch : (float) v.note;
        lastPitch = (float) v.note;
        // The hand on the strings: always as much as Palm Mute says, or only for soft notes, which are then as loud as the rest.
        const bool resting = touch->get() && v.velocity < 0.55f;
        v.damp = juce::jmax (mute->get() * 0.01f, resting ? 0.75f : 0.0f);
        const float hard = resting ? 0.60f + 0.55f * v.velocity : v.velocity;
        v.t = 0; v.off = 0; v.amp.value = 0;
        for (int c = 0; c < 2; ++c) v.dull[c] = v.dull2[c] = 0;
        for (int k = 0; k < kTogether; ++k)
        {
            auto& s = v.strings[k];
            s.on = intervals[k] >= 0; if (! s.on) continue;
            s.interval = (float) intervals[k]; s.wait = strum->get() * 0.001f * (float) (rate * k); s.at[0] = s.at[1] = 0; s.last = 0; s.pluck = 0; s.layer = nullptr;
            const int note = v.note + intervals[k];
            if (sound != nullptr && sound->ready.load (std::memory_order_acquire) && sound->found)
            {
                int nearest = 1000, strengths = 0;
                for (auto& l : sound->layers) nearest = std::abs (l.note - note) < std::abs (nearest - note) ? l.note : nearest;
                for (auto& l : sound->layers) if (l.note == nearest) ++strengths;
                int want = juce::jlimit (0, strengths - 1, (int) (hard * (float) strengths + 0.1f));
                for (auto& l : sound->layers) if (l.note == nearest && want-- == 0) s.layer = &l;
                // Two guitarists never play the same take: that difference is what sounds wide.
                const int takes = (int) s.layer->takes.size(); ++turn;
                for (int c = 0; c < 2; ++c) s.take[c] = s.layer->takes[(size_t) ((turn + c) % takes)];
                s.loud = dbToGain (-s.layer->level) * (0.25f + 0.75f * hard);
            }
            else if (! here)
            {
                v.wire[k].clear();
                s.pluck = (int) (rate / noteHz ((float) note + tune->get()));
                s.loud = (0.25f + 0.75f * hard) * std::pow (2.0f, juce::jmax (0.0f, (float) (note - 40)) / 36.0f);   // short strings hold less
            }
        }
    }

    void setRig (Amp& a)
    {
        auto put = [&a] (const char* id, float v)
        {
            auto* p = a.findParameter (id); const float to = p->convertTo0to1 (v);
            if (std::abs (p->getValue() - to) > 1.0e-6f) p->setValueNotifyingHost (to);   // nobody listens: it only sets the value
        };
        const int m = juce::jmin (model->getIndex(), kDirect - 1);
        put ("model", (float) m); put ("gain", drive->get()); put ("bass", low->get()); put ("mid", middle->get()); put ("treb", treble->get());
        put ("cab", (float) cab->getIndex()); put ("bon", boost->get() ? 1.0f : 0.0f); put ("bdrv", 1.0f); put ("btone", 7.0f); put ("gon", gate->get() ? 1.0f : 0.0f); put ("gthr", -50.0f);
        put ("pres", m == 4 ? 6.0f : 5.0f); put ("vol", 0.0f); put ("room", room->get());
    }

    void process (float* l, float* r, const float*, const float*, int n) override
    {
        glide (level, dbToGain (gain->get()), n); glide (wide, twin->get() * 0.01f, n);
        const auto rates = Envelope::rates (0.5f, 1, 1, release->get(), rate);
        const float move = slide->get() > 0.5f ? 1.0f - std::pow (1.0f - onePole (slide->get() * 0.33f, rate), (float) n) : 1.0f;
        const float dt = 1.0f / (float) rate, edge = 1.6f * (pick->get() * 0.01f - 0.5f);
        const int players = wide > 1.0e-4f ? 2 : 1;
        float x[2][kRun] {};

        for (auto& v : voices.list)
        {
            if (! v.amp.active()) continue;
            v.pitch += move * ((float) v.note - v.pitch);
            const float shake = (vibrato->get() * 0.01f * juce::jlimit (0.0f, 1.0f, (v.t - 0.18f) * 4.0f) + voices.modWheel) * 0.38f * std::sin (v.t * 35.0f);
            const float pitch = v.pitch + tune->get() + voices.bend + shake;
            const float open = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (9000.0f * std::pow (0.055f, v.damp), 0.4f * (float) rate) / (float) rate);
            double step[kTogether] {}; float period[kTogether] {}, bright[kTogether] {}, keep[kTogether] {};
            for (int k = 0; k < kTogether; ++k)
                if (auto& s = v.strings[k]; s.on)
                {
                    if (s.layer != nullptr) step[k] = sound->rate / rate * std::pow (2.0, ((double) pitch + s.interval - s.layer->note) / 12.0);
                    period[k] = (float) rate / noteHz (pitch + s.interval);
                    const float low = period[k] / (float) rate * 82.4f;   // 1 at the low E
                    bright[k] = juce::jlimit (0.60f, 0.95f, 1.0f - 0.40f * low); keep[k] = 1.0f - 0.003f * std::sqrt (low);
                }

            for (int i = 0; i < n; ++i)
            {
                float y[2] { 0, 0 }; bool sounding = false;
                for (int k = 0; k < kTogether; ++k)
                {
                    auto& s = v.strings[k];
                    if (! s.on) continue;
                    if (s.wait >= 1) { s.wait -= 1; sounding = true; continue; }
                    if (s.layer != nullptr)
                        for (int c = 0; c < players; ++c)
                        {
                            const int at = (int) s.at[c];
                            if (at >= s.take[c].length - 1) continue;
                            sounding = true;
                            y[c] += s.loud * sound->at (s.take[c], 0, at, (float) (s.at[c] - at));
                            // The second one is tuned a hair differently.
                            s.at[c] += step[k] * (1.0 - (s.take[c].cents - (c == 1 ? 3.0f : 0.0f)) * 0.00057762);
                        }
                    else if (! here)
                    {
                        sounding = true;
                        auto& w = v.wire[k];
                        const float back = w.read (juce::jlimit (1.0f, (float) w.mask - 2.0f, period[k] - 1.0f - (1 - bright[k]) / bright[k]));
                        s.last += bright[k] * (back - s.last);
                        float a = keep[k] * s.last;
                        if (s.pluck > 0) { --s.pluck; a += 0.5f * source.next(); }
                        w.push (a); y[0] += s.loud * a; y[1] += s.loud * a;
                    }
                }
                if (! sounding && here) { v.amp.stop(); v.held = false; break; }

                // The palm takes the treble and the length; the pick is the bright first instant.
                const float quick = std::exp (-v.t * 70.0f), rest = std::exp (-v.t * (11.0f * v.damp * v.damp)), a = v.amp.next (rates);
                for (int c = 0; c < players; ++c)
                {
                    v.dull[c] += open * (y[c] - v.dull[c]); v.dull2[c] += open * (v.dull[c] - v.dull2[c]);
                    const float body = v.damp > 0.001f ? v.dull2[c] * (1 + 0.8f * v.damp) + (y[c] - v.dull2[c]) * (0.55f * quick * v.damp + (1 - v.damp) * (1 - v.damp)) : y[c];
                    x[c][i] += body * rest * (1 + edge * quick) * a;
                }
                v.t += dt;
                if (! v.amp.active()) break;
            }
        }

        // Darker or brighter picking for the whole note.
        const auto tone = Svf::Coefficients::make (Svf::Type::highShelf, rate, 2600, 0.6, 8.0f * (pick->get() * 0.01f - 0.5f));
        for (int c = 0; c < players; ++c) for (int i = 0; i < n; ++i) x[c][i] = 0.40f * pickup[c].process (x[c][i], tone);

        float out[2][2][kRun];
        for (int c = 0; c < players; ++c)
        {
            for (int side = 0; side < 2; ++side) std::copy (x[c], x[c] + n, out[c][side]);
            if (model->getIndex() == kDirect) continue;
            setRig (rig[c]);
            float* both[] = { out[c][0], out[c][1] };
            juce::AudioBuffer<float> b (both, 2, n);
            rig[c].processBlock (b, nothing);
        }
        // Alone in the middle, or one on each side.
        const float near = std::cos (0.25f * juce::MathConstants<float>::pi * (1 + wide)), far = std::sin (0.25f * juce::MathConstants<float>::pi * (1 + wide));
        const float same = 1.0f - 0.29f * wide;
        for (int i = 0; i < n; ++i)
        {
            const float a0 = out[0][0][i], a1 = out[0][1][i];
            if (players == 2) { late.push (0.5f * (out[1][0][i] + out[1][1][i])); }
            const float b = players == 2 ? late.read ((int) (0.009 * rate)) * juce::jmin (1.0f, wide * 4) : 0.0f, mid = 1.4142f * same;
            const float sl = mid * (far * a0 + near * b), sr = mid * (near * a1 + far * b);
            l[i] += std::tanh (level * sl); r[i] += std::tanh (level * sr);
        }
    }

    juce::AudioParameterChoice *shape, *model, *cab;
    juce::AudioParameterBool *touch, *mono, *boost, *gate;
    juce::AudioParameterFloat *mute, *pick, *strum, *vibrato, *slide, *release, *tune, *drive, *low, *middle, *treble, *twin, *room, *gain;
    juce::SharedResourcePointer<RecordingLibrary> library;
    Recording::Ptr sound;
    Voices<Voice, 8> voices;
    Amp rig[2];
    Svf pickup[2];
    DelayLine late;
    juce::MidiBuffer nothing;
    Noise source;
    int turn = 0;
    float lastPitch = -1, level = 1, wide = 0;
    bool here = false;
};
}
