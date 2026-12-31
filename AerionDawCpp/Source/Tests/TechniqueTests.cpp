#include "../Score/Performance.h"
#include "../Score/Touch.h"
#include "../Devices/Ravenstring.h"

// Playing techniques: how they are kept, what they send, and how that sounds.
namespace
{
    using namespace Aerion::Score;
    namespace Touch = Aerion::Touch;
    constexpr double kRate = 48000.0;

    Played note (double start, double length, int pitch, int string, const juce::String& technique = {}, int fret = 5)
    {
        Played p;
        p.start = start; p.end = start + length; p.pitch = pitch; p.string = string; p.fret = fret;
        p.technique = Technique::fromText (technique);
        return p;
    }

    /** "on 60, off 60": the notes alone. */
    juce::String played (const std::vector<Sent>& sent)
    {
        juce::StringArray t;
        for (auto& s : sent)
            if (s.message.isNoteOnOrOff()) t.add (juce::String (s.message.isNoteOn() ? "+" : "-") + juce::String (s.message.getNoteNumber()) + "@" + juce::String (s.at + 1.0e-6, 2));
        return t.joinIntoString (" ");
    }

    template <typename Instrument>
    juce::AudioBuffer<float> sound (const std::vector<Played>& notes, double seconds, std::initializer_list<std::pair<const char*, float>> values = {})
    {
        Instrument d;
        d.setNonRealtime (true);
        for (auto& [id, v] : values) { auto* p = d.findParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); }
        d.setRateAndBufferSizeDetails (kRate, 512);
        d.prepareToPlay (kRate, 512);
        juce::AudioBuffer<float> out (2, (int) (seconds * kRate));
        out.clear();
        const auto sent = perform (notes, true, 1);
        for (int at = 0; at < out.getNumSamples(); at += 512)
        {
            const int n = juce::jmin (512, out.getNumSamples() - at);
            juce::MidiBuffer m;
            for (auto& s : sent)
                if (const int k = juce::roundToInt (s.at * kRate) - at; k >= 0 && k < n) m.addEvent (s.message, k);
            juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, at, n);
            d.processBlock (part, m);
        }
        return out;
    }

    float level (const juce::AudioBuffer<float>& b, double from, double to)
    {
        return b.getRMSLevel (0, (int) (from * kRate), (int) ((to - from) * kRate));
    }

    /** The pitch around a moment, in semitones, near an expected one. */
    double pitchAt (const juce::AudioBuffer<float>& b, double at, double expected)
    {
        const double hz = 440.0 * std::pow (2.0, (expected - 69.0) / 12.0);
        const int from = (int) (at * kRate), n = 4000;
        const float* x = b.getReadPointer (0) + from;
        double best = -2.0, found = 0.0;
        for (double lag = kRate / hz / 1.19; lag < kRate / hz * 1.19; lag += 0.1)
        {
            const int k = (int) lag; const float f = (float) (lag - k);
            double xy = 0, xx = 1e-12, yy = 1e-12;
            for (int i = 0; i < n; ++i) { const double y = x[i + k] * (1 - f) + x[i + k + 1] * f; xy += x[i] * y; xx += x[i] * x[i]; yy += y * y; }
            if (const double q = xy / std::sqrt (xx * yy); q > best) { best = q; found = lag; }
        }
        return 69.0 + 12.0 * std::log2 (kRate / found / 440.0);
    }
}

namespace
{
    /** How strong one pitch is from 0.5 to 1.0 s. */
    float tone (const juce::AudioBuffer<float>& b, double pitch)
    {
        const double w = juce::MathConstants<double>::twoPi * 440.0 * std::pow (2.0, (pitch - 69.0) / 12.0) / kRate;
        double re = 0, im = 0; const int from = (int) (0.5 * kRate), n = (int) (0.5 * kRate);
        for (int i = 0; i < n; ++i)
        {
            const double x = b.getSample (0, from + i) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n));
            re += x * std::cos (w * i); im += x * std::sin (w * i);
        }
        return (float) (std::sqrt (re * re + im * im) / n + 1.0e-9);
    }
}

class TechniqueTests final : public juce::UnitTest
{
public:
    TechniqueTests() : juce::UnitTest ("Score techniques", "Aerion") {}

    void runTest() override
    {
        beginTest ("techniques keep their text");
        {
            const juce::String all ("pm lr gh st fade h ac:2 vib:1 tp:32 str:-3 pk:1 hand:2 harm:4 lift:19 sl:2 so:1 si:2 gr:-2,3,0,1 tr:2,32 bend:0/0,30/200,60/50 bar:0/0,60/-350");
            expectEquals (Technique::fromText (all).toText(), all);
            expect (Technique::fromText ("").isNone() && Technique().toText().isEmpty());
            expectEquals (Technique::fromText ("pm later:9 bend tr: gr: vib:99 bend:70/9999,-4/0 , :").toText(), juce::String ("pm vib:2 gr:0,0,0,0 tr:0,16 bend:0/0,60/2400"));
            expectWithinAbsoluteError (valueAt (Technique::fromText ("bend:10/0,20/200").bend, 15.0f), 1.0f, 0.001f);
            juce::Random r (4);
            for (int i = 0; i < 2000; ++i)
            {
                juce::String t;
                for (int k = r.nextInt (30); --k >= 0;) t << "pmbendtrgr:/,-0123456789 "[r.nextInt (25)];
                const auto once = Technique::fromText (t).toText();
                expectEquals (Technique::fromText (once).toText(), once);
            }
        }

        beginTest ("harmonics sound where the string divides");
        expectEquals (liftOf (Technique::fromText ("harm:1"), 12), 0);
        expectEquals (liftOf (Technique::fromText ("harm:1"), 7), 12);
        expectEquals (liftOf (Technique::fromText ("harm:1"), 5), 19);
        expectEquals (liftOf (Technique::fromText ("harm:2"), 3), 12);

        beginTest ("the next note of the string");
        expect (followers ({ note (0, 1, 60, 3), note (0, 1, 50, 1), note (1, 1, 62, 3), note (2, 1, 52, 1) }) == std::vector<int> { 2, 3, -1, -1 });
        expect (followers ({ note (0, 1, 60, -1), note (1, 1, 48, -1), note (1, 1, 62, -1) }) == std::vector<int> { 2, -1, -1 });

        beginTest ("what is sent");
        expectEquals (played (perform ({ note (0, 0.5, 60, 2), note (0.5, 0.5, 62, 2) }, true, 1)), juce::String ("+60@0.00 -60@0.50 +62@0.50 -62@1.00"));
        expectEquals (played (perform ({ note (0, 0.5, 60, 2, "st") }, true, 1)), juce::String ("+60@0.00 -60@0.25"));
        expectEquals (played (perform ({ note (0, 0.4, 60, 2, "h"), note (0.5, 0.5, 62, 2) }, true, 1)), juce::String ("+60@0.00 -60@0.50 +62@0.50 -62@1.00"));
        expectEquals (played (perform ({ note (0, 0.5, 60, 2, "lr"), note (1, 0.5, 62, 2) }, true, 1)), juce::String ("+60@0.00 -60@1.00 +62@1.00 -62@1.50"));
        expectEquals (played (perform ({ note (0, 0.5, 60, 2, "tp:16") }, true, 1)), juce::String ("+60@0.00 -60@0.13 +60@0.13 -60@0.25 +60@0.25 -60@0.38 +60@0.38 -60@0.50"));
        expectEquals (played (perform ({ note (0, 0.5, 60, 2, "tr:2,16") }, true, 1)), juce::String ("+60@0.00 -60@0.13 +62@0.13 -62@0.25 +60@0.25 -60@0.38 +62@0.38 -62@0.50"));
        expectEquals (played (perform ({ note (0, 1, 60, 2), note (1, 0.5, 62, 2, "gr:-2,3,0,0") }, true, 1)), juce::String ("+60@0.00 -60@0.94 +60@0.94 -60@1.00 +62@1.00 -62@1.50"));
        expectEquals (played (perform ({ note (0, 1, 40, 0, "str:6"), note (0, 1, 47, 1), note (0, 1, 52, 2) }, true, 1)), juce::String ("+40@0.00 +47@0.25 +52@0.50 -40@1.00 -47@1.00 -52@1.00"));
        expectEquals (played (perform ({ note (0, 1, 40, 0, "str:-6"), note (0, 1, 47, 1), note (0, 1, 52, 2) }, true, 1)), juce::String ("+52@0.00 +47@0.25 +40@0.50 -52@1.00 -47@1.00 -40@1.00"));
        {
            const auto plain = perform ({ note (0, 0.5, 60, 2, "harm:2"), note (0.5, 0.5, 60, 2, "bend:0/0,60/200"), note (1.0, 0.5, 60, 2, "pm") }, false, 3);
            expectEquals (played (plain), juce::String ("+72@0.00 -72@0.50 +60@0.50 -60@1.00 +60@1.00 -60@1.13"));
            int top = 0; bool foreign = false;
            for (auto& s : plain) { if (s.message.isPitchWheel()) top = juce::jmax (top, s.message.getPitchWheelValue()); foreign = foreign || s.message.isSysEx() || s.message.getChannel() != 3; }
            expect (top > 16000 && ! foreign, "other plugins get the pitch wheel and nothing private");
            expect (plain.back().message.isPitchWheel() && plain.back().message.getPitchWheelValue() == 8192, "the wheel goes back");
        }
        {
            juce::Random r (11);        // whatever is written, every note ends, and none is started twice
            const char* some[] { "pm", "lr", "h", "sl:1", "sl:2", "so:1", "si:1", "gr:-2,1,0,0", "gr:3,3,0,1", "tr:1,32", "tp:32", "str:4", "st", "harm:1", "bend:0/0,60/100", "bar:0/0,30/-500", "hand:1", "fade", "vib:2" };
            for (int run = 0; run < 400; ++run)
            {
                std::vector<Played> n;
                for (int k = 0; k < 14; ++k)
                {
                    juce::String t;
                    for (int j = r.nextInt (4); --j >= 0;) t << some[r.nextInt (19)] << " ";
                    n.push_back (note (r.nextInt (24) * 0.125, 0.02 + r.nextFloat(), 38 + r.nextInt (40), r.nextInt (7) - 1, t, r.nextInt (20)));
                    n.back().dead = r.nextInt (8) == 0;
                }
                for (bool touches : { true, false })
                {
                    std::array<int, 128> on {};
                    double last = 0; bool ok = true;
                    for (auto& s : perform (n, touches, 1))
                    {
                        ok = ok && s.at >= last - 1.0e-9 && s.at < 20.0; last = s.at;
                        const auto& m = s.message;
                        if (m.isNoteOn()) ok = ok && ++on[(size_t) m.getNoteNumber()] == 1;
                        if (m.isNoteOff()) ok = ok && --on[(size_t) m.getNoteNumber()] == 0;
                    }
                    for (int o : on) ok = ok && o == 0;
                    expect (ok, "run " + juce::String (run));
                    if (! ok) return;
                }
            }
        }

        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("aerion-no-sounds");
        for (bool recorded : { true, false })
        {
            if (recorded && ! Devices::RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) Devices::RecordingLibrary::otherFolder = folder;
            const juce::String how (recorded ? " (recorded)" : " (calculated)");
            sounds<Devices::Ravenstring> ("Ravenstring" + how, 57, { { "model", 5.0f }, { "room", 0.0f }, { "gain", 0.0f } });
            sounds<Devices::Bass> ("Grimroot" + how, 40, { { "grit", 0.0f }, { "comp", 0.0f }, { "mono", 0.0f } });
            Devices::RecordingLibrary::otherFolder = juce::File();
        }
        inProject();
    }

private:
    template <typename Instrument>
    void sounds (const juce::String& name, int low, std::initializer_list<std::pair<const char*, float>> values)
    {
        beginTest ("how it sounds: " + name);
        auto play = [&] (std::vector<Played> n, double seconds = 1.6) { return sound<Instrument> (n, seconds, values); };
        auto near = [&] (const juce::AudioBuffer<float>& b, double at, double pitch, double by, const juce::String& what)
        {
            const double is = pitchAt (b, at, pitch);
            expect (std::abs (is - pitch) < by, name + ", " + what + ": " + juce::String (is - pitch, 2) + " semitones off at " + juce::String (at, 2));
        };
        auto db = [] (float a, float b) { return 20.0f * std::log10 (juce::jmax (1.0e-9f, a) / juce::jmax (1.0e-9f, b)); };

        const auto open = play ({ note (0, 1.2, low, 2) });
        near (open, 0.4, low, 0.15, "a plain note");

        const auto bent = play ({ note (0, 1.2, low, 2, "bend:0/0,20/200,60/200") });
        near (bent, 0.7, low + 2, 0.2, "a whole tone bend");
        {
            // Bending one string leaves the other where it is.
            const auto two = play ({ note (0, 1.2, low, 2, "bend:0/0,20/200,60/200"), note (0, 1.2, low + 7, 4) });
            const float moved = tone (two, low + 2), left = tone (two, low), other = tone (two, low + 7), dragged = tone (two, low + 9);
            expect (moved > 3 * left && other > 3 * dragged, name + ": only one string bends: " + juce::String (moved / left, 1) + " and " + juce::String (other / dragged, 1));
        }

        const auto slid = play ({ note (0, 0.6, low, 2, "sl:2"), note (0.6, 0.8, low + 3, 2) });
        near (slid, 0.2, low, 0.2, "before a slide");
        near (slid, 0.85, low + 3, 0.2, "after a slide");
        const auto again = play ({ note (0, 0.6, low, 2), note (0.6, 0.8, low + 3, 2) });
        expect (level (slid, 0.60, 0.64) < level (again, 0.60, 0.64), name + ": a slide does not pick again");
        expect (level (slid, 0.62, 0.8) > 0.0005f, name + ": but it goes on, " + juce::String (level (slid, 0.62, 0.8), 5));

        const auto hammered = play ({ note (0, 0.4, low, 2, "h"), note (0.4, 0.8, low + 2, 2) });
        near (hammered, 0.6, low + 2, 0.2, "a hammer-on");
        expect (level (hammered, 0.45, 0.7) > 0.0005f, name + ": a hammer-on is heard");

        const auto harmonic = play ({ note (0, 1.2, low, 2, "harm:2") });
        near (harmonic, 0.4, low + 12, 0.2, "a harmonic");

        auto ring = [&] (const juce::AudioBuffer<float>& b) { return db (level (b, 0.45, 0.8), level (b, 0.0, 0.1)); };
        const auto muted = play ({ note (0, 1.2, low, 2, "pm") });
        auto x = note (0, 1.2, low, 2); x.dead = true;
        const auto dead = play ({ x });
        expect (ring (muted) < ring (open) - 8, name + ": a palm mute is short, " + juce::String (ring (open), 1) + " and " + juce::String (ring (muted), 1));
        expect (ring (dead) < ring (muted) - 6, name + ": a dead note is shorter still, " + juce::String (ring (dead), 1));
        const auto faded = play ({ note (0, 1.2, low, 2, "fade") });
        expect (level (faded, 0.0, 0.05) < 0.2f * level (open, 0.0, 0.05), name + ": a fade in starts from nothing");

        const auto half = play ({ note (0, 1.2, low, 2, "pm"), note (0, 1.2, low + 7, 4) });
        expect (tone (half, low + 7) > 4 * tone (half, low), name + ": a palm mute stays on its string");
        for (auto* b : { &bent, &slid, &hammered, &harmonic, &muted, &dead, &faded })
            expect (b->getMagnitude (0, b->getNumSamples()) <= 1.0f && level (*b, 1.55, 1.6) < 0.05f, name + ": stays in range and ends");
    }

    void inProject()
    {
        beginTest ("a clip with techniques, as Tracktion plays it");
        namespace te = tracktion;
        AudioEngineManager engine;
        auto* track = engine.addMidiTrack();
        track->state.setProperty (IDs::scoreTuning, "40 45 50 55 59 64", nullptr);
        auto clip = track->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (8.0) }, nullptr);
        auto& seq = clip->getSequence();
        auto add = [&] (int pitch, double at) { return seq.addNote (pitch, te::BeatPosition::fromBeats (at), te::BeatDuration::fromBeats (1.0), 90, 0, nullptr); };
        auto* first = add (57, 0.0); add (59, 1.0);
        using Base = te::MidiList::TimeBase;
        expect (! performClip (seq, *clip, Base::seconds, false).has_value(), "plain notes are left to Tracktion");
        first->state.setProperty (IDs::scoreTechnique, "pm h", nullptr);
        for (auto base : { Base::seconds, Base::beatsRaw })
        {
            const auto s = seq.exportToPlaybackMidiSequence (*clip, base, false);
            const double beat = base == Base::beatsRaw ? 1.0 : 60.0 / engine.getTempoBpm (0);
            int notes = 0; bool wheel = false, priv = false;
            for (auto* e : s)
            {
                if (e->message.isNoteOn()) expectWithinAbsoluteError (e->message.getTimeStamp(), beat * notes++, 0.0001);
                wheel = wheel || e->message.isPitchWheel(); priv = priv || e->message.isSysEx();
            }
            expectEquals (notes, 2);
            expect (! priv, "a track without Aerion's guitar gets nothing private");
            juce::ignoreUnused (wheel);
        }
        for (auto& info : Devices::all())
            if (juce::String (info.id) == "guitar") engine.addPluginToTrack (track, { Devices::describe (info), {} });
        expect (playsTouches (track), "Ravenstring is recognised");
        bool priv = false;
        for (auto* e : seq.exportToPlaybackMidiSequence (*clip, Base::seconds, false)) priv = priv || e->message.isSysEx();
        expect (priv, "Ravenstring is told");
    }
};

static TechniqueTests techniqueTests;
