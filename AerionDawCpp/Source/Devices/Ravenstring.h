#pragma once
#include "Guitar.h"
#include "Instruments.h"

namespace Devices
{
/** Recorded guitars, played by one or two guitarists: an electric one straight from
    its pickup, each player through an amp of their own (the ones from Ironmaw), and
    two acoustic ones in front of a microphone. */
class Ravenstring final : public Device, private juce::Timer
{
public:
    static Info describeDevice()   { return { "guitar", "Ravenstring", "Guitar", "Guitar", "Recorded electric and acoustic guitars, from fingerpicking to metal", true }; }
    static constexpr int kStrings[6] = { 40, 45, 50, 55, 59, 64 };   // E A D G B E
    static constexpr int kDirect = 5;   // no amp
    enum Wood { electric, steel, nylon, numWoods };

    Ravenstring() : Device (describeDevice())
    {
        section ("Hands");
        wood    = &choice ("wood", "Guitar", { "Electric", "Steel Acoustic", "Nylon Acoustic" }, electric);
        shape   = &choice ("play", "Play", { "Single Notes", "Octaves", "Power Chords", "Big Power Chords", "Minor Chords", "Major Chords" }, 0);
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
            { "Campfire",            { { "wood", steel }, { "pick", 45 }, { "strum", 10 }, { "r", 350 }, { "room", 18 } } },
            { "Fireside Strum",      { { "wood", steel }, { "play", 4 }, { "pick", 60 }, { "strum", 16 }, { "r", 260 }, { "mid", 4 }, { "treb", 6 }, { "twin", 50 }, { "room", 15 } } },
            { "Two by the River",    { { "wood", steel }, { "pick", 50 }, { "strum", 9 }, { "r", 600 }, { "treb", 6.5f }, { "bass", 4 }, { "twin", 100 }, { "room", 25 } } },
            { "Quiet before the Riff", { { "wood", steel }, { "pick", 25 }, { "r", 1400 }, { "treb", 4 }, { "twin", 35 }, { "room", 60 } } },
            { "Muted Picking",       { { "wood", steel }, { "mute", 45 }, { "pick", 70 }, { "r", 60 }, { "treb", 6 }, { "room", 12 } } },
            { "Nylon Lullaby",       { { "wood", nylon }, { "pick", 25 }, { "r", 700 }, { "strum", 14 }, { "room", 30 } } },
            { "Old Chapel",          { { "wood", nylon }, { "pick", 35 }, { "r", 1500 }, { "bass", 4 }, { "room", 75 } } },
            { "Straight from the Pickup", { { "model", 5 }, { "room", 0 } } } };
        startTimer (100);
    }
    ~Ravenstring() override   { stopTimer(); }
    double getTailLengthSeconds() const override   { return 0.006 * release->get() + (wood->getIndex() != electric && room->get() > 0 ? 2.5 : 0.3); }

private:
    static constexpr int kTogether = 6;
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
        const Recording* sound = nullptr;
        String strings[kTogether];
        DelayLine wire[kTogether];   // when the recordings are not here
        float pitch = 40, t = 0, damp = 0, dull[2] {}, dull2[2] {}, off = 0;
        Touched hand, second;        // the second guitarist hears the same hand through a filter of their own
    };

    void prepare() override
    {
        here = RecordingLibrary::installed();
        if (here) load();
        hall.prepare (rate, 1.9f, 1.0f);
        for (auto& v : voices.list) for (auto& w : v.wire) w.prepare ((int) (rate / 25.0));
        for (auto& a : rig) { a.setRateAndBufferSizeDetails (rate, kRun); a.prepareToPlay (rate, kRun); }
        late.prepare ((int) (0.03 * rate));
        setLatencySamples (rig[0].getLatencySamples());
    }
    void clear() override
    {
        voices.stop(); lastPitch = -1; turn = 0; source = {}; level = dbToGain (gain->get()); wide = twin->get() * 0.01f; late.clear();
        for (auto& a : rig) a.reset();
        hall.clear(); wet = room->get() * 0.01f; for (auto& f : body) f.reset();
        for (auto& v : voices.list) v.hand = v.second = {};
        touches.clear(); told = {};
        for (auto& v : voices.list) for (int s = 0; s < kTogether; ++s) { v.strings[s].layer = nullptr; v.strings[s].on = false; v.wire[s].clear(); }
    }

    void timerCallback() override   { if (here) load(); }
    void load()
    {
        static const char* const kNames[numWoods] = { "guitar-picked", "guitar-steel", "guitar-nylon" };
        const auto k = (size_t) wood->getIndex();
        const juce::ScopedLock sl (loading);
        if (sounds[k].load() != nullptr) return;
        kept.add (library->get (kNames[k]).get());
        sounds[k].store (kept.getLast().get(), std::memory_order_release);
    }
    const Recording* ready()
    {
        if (! here) return nullptr;
        if (isNonRealtime()) load();
        const auto* s = sounds[(size_t) wood->getIndex()].load (std::memory_order_acquire);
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
        v.hand.begin (std::exchange (told, {})); v.second = v.hand;
        const bool softly = v.hand.touch.has (Touch::soft);
        // The chords as they lie under a hand laid across all six strings.
        static constexpr int kShapes[6][kTogether] = { { 0, -1, -1, -1, -1, -1 }, { 0, 12, -1, -1, -1, -1 }, { 0, 7, -1, -1, -1, -1 }, { 0, 7, 12, -1, -1, -1 }, { 0, 7, 12, 15, 19, 24 }, { 0, 7, 12, 16, 19, 24 } };
        const auto* sound = ready(); v.sound = sound;
        const auto* intervals = kShapes[shape->getIndex()];
        v.pitch = slide->get() > 0.5f && lastPitch >= 0 ? lastPitch : (float) v.note;
        lastPitch = (float) v.note;
        // The hand on the strings: always as much as Palm Mute says, or only for soft notes, which are then as loud as the rest.
        const bool resting = touch->get() && v.velocity < 0.55f;
        v.damp = juce::jmax (mute->get() * 0.01f, resting ? 0.75f : 0.0f, v.hand.touch.has (Touch::dead) ? 1.0f : v.hand.touch.has (Touch::palm) ? 0.78f : 0.0f);
        const float hard = resting ? 0.60f + 0.55f * v.velocity : v.velocity;
        v.t = 0; v.off = 0; v.amp.value = 0;
        for (int c = 0; c < 2; ++c) v.dull[c] = v.dull2[c] = 0;
        for (int k = 0; k < kTogether; ++k)
        {
            auto& s = v.strings[k];
            s.on = intervals[k] >= 0; if (! s.on) continue;
            s.interval = (float) intervals[k]; s.wait = strum->get() * 0.001f * (float) (rate * k); s.at[0] = s.at[1] = 0; s.last = 0; s.pluck = 0; s.layer = nullptr;
            const int note = juce::jmin (120, v.note + intervals[k] + v.hand.touch.lift);
            if (sound != nullptr)
            {
                int nearest = 1000, strengths = 0;
                for (auto& l : sound->layers) nearest = std::abs (l.note - note) < std::abs (nearest - note) ? l.note : nearest;
                for (auto& l : sound->layers) if (l.note == nearest) ++strengths;
                int want = juce::jlimit (0, strengths - 1, (int) (hard * (float) strengths + 0.1f));
                for (auto& l : sound->layers) if (l.note == nearest && want-- == 0) s.layer = &l;
                // Two guitarists never play the same take: that difference is what sounds wide.
                const int takes = (int) s.layer->takes.size(); ++turn;
                for (int c = 0; c < 2; ++c) s.take[c] = s.layer->takes[(size_t) ((turn + c) % takes)];
                s.loud = dbToGain (-s.layer->level) * (0.25f + 0.75f * hard) * (k < 3 ? 1.0f : 0.75f);
                if (softly) { s.at[0] = s.at[1] = 0.02 * sound->rate; s.wait = 0; s.loud *= 0.85f; }   // no pick on the string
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
            const auto* sound = v.sound;
            v.pitch += move * ((float) v.note - v.pitch);
            const float shake = (vibrato->get() * 0.01f * juce::jlimit (0.0f, 1.0f, (v.t - 0.18f) * 4.0f) + voices.modWheel) * 0.38f * std::sin (v.t * 35.0f);
            const float pitch = v.pitch + (float) v.hand.touch.lift + v.hand.move (n, rate, v.t) + tune->get() + voices.bend + shake;
            if (v.hand.gone()) { v.amp.stop(); v.held = false; continue; }
            using namespace Aerion;
            const float snap = v.hand.touch.has (Touch::pop) ? 2.6f : v.hand.touch.has (Touch::slap) ? 1.6f : v.hand.touch.has (Touch::soft | Touch::pure) ? -0.5f : 0.0f;
            const float hz = noteHz (pitch);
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
                const float quick = std::exp (-v.t * 70.0f), rest = std::exp (-v.t * (11.0f * v.damp * v.damp)), a = v.amp.next (rates) * v.hand.gain (v.t, rate);
                for (int c = 0; c < players; ++c)
                {
                    v.dull[c] += open * (y[c] - v.dull[c]); v.dull2[c] += open * (v.dull[c] - v.dull2[c]);
                    const float body = v.damp > 0.001f ? v.dull2[c] * (1 + 0.8f * v.damp) + (y[c] - v.dull2[c]) * (0.55f * quick * v.damp + (1 - v.damp) * (1 - v.damp)) : y[c];
                    x[c][i] += (c == 0 ? v.hand : v.second).colour (body, hz, rate) * rest * juce::jmax (0.0f, 1 + (edge + snap) * quick) * a;
                }
                v.t += dt;
                if (! v.amp.active()) break;
            }
        }

        // Darker or brighter picking for the whole note.
        const auto tone = Svf::Coefficients::make (Svf::Type::highShelf, rate, 2600, 0.6, 8.0f * (pick->get() * 0.01f - 0.5f));
        for (int c = 0; c < players; ++c) for (int i = 0; i < n; ++i) x[c][i] = 0.40f * pickup[c].process (x[c][i], tone);
        glide (wet, room->get() * 0.01f, n);
        if (wood->getIndex() != electric)
        {
            playInRoom (x, l, r, n, players);
            return;
        }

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

    /** The acoustic guitars: no amp. The tone controls shape the wood, and the room is one to sit in. */
    void playInRoom (const float (&x)[2][kRun], float* l, float* r, int n, int players)
    {
        using T = Svf::Type;
        const auto c1 = Svf::Coefficients::make (T::lowShelf, rate, 140, 0.7, 2.0 * (low->get() - 5)), c2 = Svf::Coefficients::make (T::bell, rate, 750, 0.7, 2.0 * (middle->get() - 5)),
                   c3 = Svf::Coefficients::make (T::highShelf, rate, 3600, 0.7, 2.0 * (treble->get() - 5) + (wood->getIndex() == steel ? 5.0 : 1.5)),   // a microphone at the hole hears little of the strings' shine
                   c4 = Svf::Coefficients::make (T::highPass, rate, 70, 0.7);
        const float side = 0.85f * wide, loud = 6.0f * (1.0f - 0.22f * wide);
        const float rise = 1 - std::exp (-1.0f / (0.0015f * (float) rate)), fall = 1 - std::exp (-1.0f / (0.14f * (float) rate));
        for (int i = 0; i < n; ++i)
        {
            float y[2] {};
            for (int c = 0; c < players; ++c) y[c] = body[4 * c + 3].process (body[4 * c + 2].process (body[4 * c + 1].process (body[4 * c].process (x[c][i], c1), c2), c3), c4);
            if (players == 2) late.push (y[1]);
            const float a = y[0], b = players == 2 ? late.read ((int) (0.009 * rate)) * juce::jmin (1.0f, wide * 4) : 0.0f;
            float p = a + b * (1 - side), q = a * (1 - side) + b;
            hall.process (0.45f * wet * (a + b), p, q);
            // A finger on wood is far louder than the string that follows: held back a little, so the song hears both.
            p *= loud; q *= loud;
            const float now = juce::jmax (std::abs (p), std::abs (q)); held += (now - held) * (now > held ? rise : fall);
            const float hold = held > 0.2f ? std::pow (held / 0.2f, -0.6f) : 1.0f;
            l[i] += level * std::tanh (hold * p); r[i] += level * std::tanh (hold * q);
        }
    }

    juce::AudioParameterChoice *wood, *shape, *model, *cab;
    juce::AudioParameterBool *touch, *mono, *boost, *gate;
    juce::AudioParameterFloat *mute, *pick, *strum, *vibrato, *slide, *release, *tune, *drive, *low, *middle, *treble, *twin, *room, *gain;
    juce::SharedResourcePointer<RecordingLibrary> library;
    juce::ReferenceCountedArray<Recording> kept;
    std::array<std::atomic<Recording*>, (size_t) numWoods> sounds {};
    juce::CriticalSection loading;
    Voices<Voice, 8> voices;
    Aerion::Touch::Pending touches;
    Aerion::Touch::Note told;       // of the note that is starting
    Amp rig[2];
    Svf pickup[2], body[8];
    Space hall;
    DelayLine late;
    juce::MidiBuffer nothing;
    Noise source;
    int turn = 0;
    float lastPitch = -1, held = 0, level = 1, wide = 0, wet = 0;
    bool here = false;
};
}
