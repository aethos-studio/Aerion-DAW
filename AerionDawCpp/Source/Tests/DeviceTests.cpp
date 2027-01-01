#include "MessagePump.h"
#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../Devices/Device.h"
#include "../Devices/Effects.h"
#include "../Devices/Instruments.h"
#include "../Devices/Celtic.h"
#include "../Devices/Soundscapes.h"
#include "../Devices/FolkPicture.h"
#include "../Devices/Ambience.h"
#include "../Devices/Voidtide.h"
#include "../Devices/Mastering.h"
#include <numeric>
#include "../Devices/Ravenstring.h"
#include "../Devices/Ivorygrave.h"
#include "../Devices/Guitar.h"
#include "../Devices/Help.h"
#include "../Devices/Riffs.h"
#include "../Devices/UserPresets.h"
#include "../Devices/Art.h"
#include "../UserManual.h"

#include <map>
#include <set>

using namespace Devices;

/** Aerion's own plugins: the sound, saving, and living in a project. */
class DeviceTests final : public juce::UnitTest
{
public:
    DeviceTests() : juce::UnitTest ("Aerion plugins", "Aerion") {}

    static constexpr double kRate = 48000.0;
    const bool logKits = juce::SystemStats::getEnvironmentVariable ("AERION_LOG_LEVELS", {}).isNotEmpty();
    using Buffer = juce::AudioBuffer<float>;

    static void set (Device& d, const char* id, float value)
    {
        auto* p = d.findParameter (id);
        jassert (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    /** Runs audio through in blocks. Sidechain devices get `side` on inputs 3 and 4. */
    static void run (Device& d, Buffer& audio, juce::MidiBuffer midi = {}, int block = 512, const Buffer* side = nullptr, double rate = kRate)
    {
        d.setRateAndBufferSizeDetails (rate, block);
        d.prepareToPlay (rate, block);
        const int channels = juce::jmax (d.getTotalNumInputChannels(), d.getTotalNumOutputChannels());
        for (int at = 0; at < audio.getNumSamples(); at += block)
        {
            const int n = juce::jmin (block, audio.getNumSamples() - at);
            Buffer b (channels, n);
            b.clear();
            for (int c = 0; c < 2; ++c)
            {
                b.copyFrom (c, 0, audio, c, at, n);
                if (channels == 4 && side != nullptr) b.copyFrom (c + 2, 0, *side, c, at, n);
            }
            juce::MidiBuffer m;
            m.addEvents (midi, at, n, -at);
            d.processBlock (b, m);
            for (int c = 0; c < 2; ++c) audio.copyFrom (c, at, b, c, 0, n);
        }
    }

    static Buffer sine (double hz, float gain, double seconds, double rate = kRate)
    {
        Buffer b (2, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float x = gain * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate);
            b.setSample (0, i, x); b.setSample (1, i, x);
        }
        return b;
    }
    static Buffer noise (float gain, double seconds, int seed = 1)
    {
        juce::Random r (seed);
        Buffer b (2, (int) (seconds * kRate));
        for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, gain * (2 * r.nextFloat() - 1));
        return b;
    }
    static float db (float gain)   { return gainToDb (gain); }
    static float rms (const Buffer& b, double from, double to, int c = 0)
    {
        return b.getRMSLevel (c, (int) (from * kRate), (int) ((to - from) * kRate));
    }
    static juce::MidiBuffer note (int number, double on, double off, float velocity = 1.0f)
    {
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, number, velocity), (int) (on * kRate));
        m.addEvent (juce::MidiMessage::noteOff (1, number), (int) (off * kRate));
        return m;
    }
    /** Something like a mix: drum hits over a held chord and noise, too dull and
        too narrow. A higher `treble` is brighter. */
    static Buffer dullSong (double seconds, int seed, float treble = 0.04f)
    {
        juce::Random r (seed);
        Buffer b (2, (int) (seconds * kRate));
        float brown[2] {};
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float hit = std::exp (-(float) (i % 24000) / 4000.0f);
            float chord = 0;
            for (double hz : { 55.0, 110.0, 220.0, 277.0, 330.0, 660.0 }) chord += 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / kRate);
            const float middle = 2 * r.nextFloat() - 1;
            for (int c = 0; c < 2; ++c)
            {
                const float white = 0.85f * middle + 0.15f * (2 * r.nextFloat() - 1);
                brown[c] += 0.06f * (white - brown[c]);
                b.setSample (c, i, 0.3f * chord + (0.1f + 0.9f * hit) * (0.6f * brown[c] + treble * white));
            }
        }
        return b;
    }
    /** Presses Listen, plays `audio`, and waits for the settings. */
    static bool listenTo (Mastering& m, const Buffer& audio)
    {
        m.setRateAndBufferSizeDetails (kRate, 512);
        m.prepareToPlay (kRate, 512);
        m.startListening();
        auto copy = audio;
        run (m, copy);
        m.stopListening();
        for (int i = 0; i < 24000 && m.getPhase() != Mastering::Phase::idle; ++i) pumpMessages (10);   // a debug build takes minutes on a slow computer
        pumpMessages (50);
        return m.getPhase() == Mastering::Phase::idle;
    }
    /** Frequency from upward zero crossings. */
    static double pitchOf (const Buffer& b, double from, double to)
    {
        int first = -1, last = -1, count = 0;
        for (int i = (int) (from * kRate) + 1; i < (int) (to * kRate); ++i)
            if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) { if (first < 0) first = i; else ++count; last = i; }
        return count > 0 ? count * kRate / (last - first) : 0;
    }

    void runTest() override
    {
        beginTest ("every plugin: settings in range, any block size and rate, state and presets");
        {
            juce::StringArray ids;
            for (auto& info : all())
            {
                ids.add (info.id);
                for (const auto [rate, block] : { std::pair { 44100.0, 512 }, { 48000.0, 17 }, { 96000.0, 2048 }, { 192000.0, 1 } })
                {
                    auto d = create (info.id);
                    auto audio = noise (0.9f, block == 1 ? 0.02 : 0.25);
                    auto midi = note (36, 0.001, 0.01);
                    midi.addEvents (note (60, 0.002, 0.012), 0, -1, 0);
                    run (*d, audio, midi, block, nullptr, rate);
                    bool ok = true;
                    for (int i = 0; i < audio.getNumSamples(); ++i) ok = ok && std::isfinite (audio.getSample (0, i)) && std::abs (audio.getSample (0, i)) < 16.0f;
                    expect (ok, juce::String (info.name) + " at " + juce::String (rate));
                }

                // Every setting at both ends, with loud input.
                for (int end = 0; end < 2; ++end)
                {
                    auto d = create (info.id);
                    for (auto* p : d->getParameters()) p->setValueNotifyingHost ((float) end);
                    auto audio = noise (1.0f, 0.5);
                    run (*d, audio, note (60, 0.0, 0.2));
                    expect (std::isfinite (audio.getMagnitude (0, audio.getNumSamples())), juce::String (info.name) + " at its extremes");
                }

                auto a = create (info.id), b = create (info.id);
                juce::Random random (7);
                for (auto* p : a->getParameters()) { const float v = random.nextFloat(); p->setValueNotifyingHost (p->isBoolean() ? std::round (v) : v); }
                juce::MemoryBlock state;
                a->getStateInformation (state);
                b->setStateInformation (state.getData(), (int) state.getSize());
                for (int i = 0; i < a->getParameters().size(); ++i)
                    expectWithinAbsoluteError (b->getParameters()[i]->getValue(), a->getParameters()[i]->getValue(), 1.0e-4f,
                                               juce::String (info.name) + " " + a->getParameters()[i]->getName (40));
                b->setStateInformation ("nonsense", 8);   // ignored

                expect (a->getNumPrograms() > 1, juce::String (info.name) + " has presets");
                std::set<juce::String> names;
                for (int i = 0; i < a->getNumPrograms(); ++i)
                {
                    names.insert (a->getProgramName (i));
                    a->setCurrentProgram (i);
                }
                expectEquals ((int) names.size(), a->getNumPrograms());
            }
            auto unique = ids;
            unique.removeDuplicates (false);
            expectEquals (unique.size(), ids.size());
            expectEquals (ids.joinIntoString (" "), juce::String ("eq compressor gate deesser limiter saturator delay reverb modulation pump utility synth sampler drums amp tuner bass celtic soundscape ambience guitar piano voidtide mastering"),
                          "saved in projects: ids may be added, never changed");
        }

        beginTest ("your own presets: saved, listed, loaded, replaced and deleted, in every plugin");
        {
            const auto folder = juce::File::createTempFile ("presets");
            const juce::ScopedValueSetter<juce::File> elsewhere (UserPresets::otherFolder, folder);
            for (auto& info : all())
            {
                const auto a = create (info.id), b = create (info.id);
                const int builtIn = a->getNumPrograms();
                auto random = getRandom();
                for (auto* p : a->getParameters())   // values it can have: a switch is on or off
                    if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                        r->setValueNotifyingHost (r->convertTo0to1 (r->convertFrom0to1 (random.nextFloat())));
                auto same = [] (Device& x, Device& y)
                {
                    for (int i = 0; i < x.getParameters().size(); ++i)
                        if (std::abs (x.getParameters()[i]->getValue() - y.getParameters()[i]->getValue()) > 1.0e-4f) return false;
                    return true;
                };

                expect (UserPresets::save (*a, "  Doom: 1/2 \"Low\"  ").wasOk(), info.name);
                expectEquals (b->getNumPrograms(), builtIn + 1);
                expectEquals (b->getProgramName (builtIn), juce::String ("Doom: 1/2 \"Low\""));
                expectEquals (a->getCurrentProgram(), builtIn);
                b->setCurrentProgram (builtIn);
                expect (same (*a, *b), info.name);

                // A project remembers it by name, also when others are added before it.
                juce::MemoryBlock state;
                b->getStateInformation (state);
                expect (UserPresets::save (*a, "Abyss").wasOk());
                const auto c = create (info.id);
                c->setStateInformation (state.getData(), (int) state.getSize());
                expectEquals (c->getProgramName (c->getCurrentProgram()), juce::String ("Doom: 1/2 \"Low\""));

                // The same name, whatever its capitals, replaces it.
                a->setCurrentProgram (0);
                expect (UserPresets::save (*a, "ABYSS").wasOk());
                expectEquals (a->getNumPrograms(), builtIn + 2);
                b->setCurrentProgram (builtIn);
                if (auto* v = b->findParameter ("view")) v->setValueNotifyingHost (v->getDefaultValue());   // no preset touches this
                expect (same (*b, *create (info.id)), info.name);

                expect (UserPresets::save (*a, " ").failed() && UserPresets::save (*a, "default").failed());
                if (! a->getPresets().empty()) expect (UserPresets::save (*a, a->getPresets().front().name).failed());

                // Read again from disk; a damaged file and one of another plugin are left out.
                UserPresets::folderFor (info.id).getChildFile ("bad.aerionpreset").replaceWithText ("<AERIONPRESET name='x'><");
                UserPresets::folderFor (info.id).getChildFile ("other.aerionpreset").replaceWithText ("<AERIONPRESET name='x'><AERIONDEVICE id='nothing'/></AERIONPRESET>");
                UserPresets::refresh (info.id);
                expectEquals (UserPresets::count (info.id), 2);

                // Deleting keeps the sound.
                const auto before = c->getSettings()->toString();
                expect (UserPresets::remove (info.id, "abyss") && UserPresets::remove (info.id, "Doom: 1/2 \"Low\""));
                expect (! UserPresets::remove (info.id, "Abyss"));
                expectEquals (c->getNumPrograms(), builtIn);
                expectEquals (c->getCurrentProgram(), 0);
                expectEquals (c->getSettings()->toString(), before);
            }
            folder.deleteRecursively();
        }

        beginTest ("presets only name settings that exist, within their range");
        for (auto& info : all())
            for (auto& [preset, id, value] : presetValues (info.id))
            {
                auto d = create (info.id);
                auto* p = d->findParameter (id);
                expect (p != nullptr, juce::String (info.name) + ", " + preset + ": " + id);
                if (p != nullptr)
                    expectWithinAbsoluteError (p->convertFrom0to1 (p->convertTo0to1 (value)), value, 0.02f + std::abs (value) * 0.01f, juce::String (info.name) + ", " + preset + ": " + id);
            }

        beginTest ("EQ: the curve drawn is the sound heard");
        {
            Equaliser eq;
            auto flat = noise (0.5f, 0.2), same = flat;
            run (eq, same);
            float worst = 0;
            for (int i = 0; i < flat.getNumSamples(); ++i) worst = juce::jmax (worst, std::abs (flat.getSample (0, i) - same.getSample (0, i)));
            expect (worst < 1.0e-5f, "flat settings change nothing");

            set (eq, "lc_on", 1); set (eq, "lc_f", 80); set (eq, "lc_s", 1);
            set (eq, "ls_g", 6); set (eq, "b1_g", -9); set (eq, "b1_q", 3); set (eq, "b2_g", 12); set (eq, "hs_g", -6);
            set (eq, "hc_on", 1); set (eq, "hc_f", 12000);
            for (double f : { 40.0, 100.0, 250.0, 1000.0, 3500.0, 9000.0, 15000.0 })
            {
                auto s = sine (f, 0.1f, 1.0);
                run (eq, s);
                expectWithinAbsoluteError (db (rms (s, 0.5, 1.0) / (0.1f * 0.70711f)), eq.responseDb (f), 0.25f, juce::String (f) + " Hz");
            }
        }

        beginTest ("Compressor: ratio, sidechain and mix");
        {
            Compressor c;
            set (c, "thr", -20); set (c, "ratio", 4); set (c, "knee", 0); set (c, "att", 1); set (c, "rel", 2000);
            auto s = sine (1000, 1.0f, 2.0);
            run (c, s);
            expectWithinAbsoluteError (db (rms (s, 1.0, 2.0) * 1.41421f), -15.0f, 0.7f, "0 dB in, 20 over, a quarter of it out");

            auto quiet = sine (1000, 0.05f, 0.5), before = quiet;
            run (c, quiet);
            expectWithinAbsoluteError (rms (quiet, 0.2, 0.5), rms (before, 0.2, 0.5), 1.0e-4f);

            set (c, "sc", 1);
            auto pad = sine (500, 0.05f, 1.0);
            const auto kick = sine (60, 1.0f, 1.0);
            run (c, pad, {}, 512, &kick);
            expectWithinAbsoluteError (db (rms (pad, 0.5, 1.0) / rms (before, 0.2, 0.5)), -15.0f, 0.8f, "the sidechain ducks it");
            auto alone = sine (500, 0.9f, 1.0), aloneBefore = alone;
            run (c, alone);
            expectWithinAbsoluteError (rms (alone, 0.5, 1.0), rms (aloneBefore, 0.5, 1.0), 1.0e-3f, "a silent sidechain leaves it");
        }

        beginTest ("Gate and De-Esser act only on what they should");
        {
            Gate g;
            auto loud = sine (500, 0.5f, 0.5), quiet = sine (500, 0.001f, 0.5);
            const float was = rms (loud, 0.2, 0.5), wasQuiet = rms (quiet, 0.2, 0.5);
            run (g, loud); run (g, quiet);
            expectWithinAbsoluteError (rms (loud, 0.2, 0.5), was, 1.0e-3f);
            expect (db (rms (quiet, 0.2, 0.5) / wasQuiet) < -50.0f);

            DeEsser d;
            auto voice = sine (300, 0.5f, 0.5), ess = sine (9000, 0.5f, 0.5);
            run (d, voice); run (d, ess);
            expectWithinAbsoluteError (rms (voice, 0.2, 0.5), was, 0.01f);
            expect (db (rms (ess, 0.2, 0.5) / was) < -4.0f, juce::String (db (rms (ess, 0.2, 0.5) / was)));
        }

        beginTest ("Limiter: nothing over the ceiling, and its delay is what it reports");
        {
            Limiter l;
            set (l, "in", 24); set (l, "ceil", -1); set (l, "rel", 10);
            juce::Random r (3);
            Buffer b (2, 96000);
            for (int i = 0; i < b.getNumSamples(); ++i)   // sudden bursts, the hard case
            {
                const float g = (i / 700) % 3 == 0 ? 1.0f : 0.02f;
                b.setSample (0, i, g * (2 * r.nextFloat() - 1)); b.setSample (1, i, g * (2 * r.nextFloat() - 1));
            }
            run (l, b);
            expect (b.getMagnitude (0, b.getNumSamples()) <= dbToGain (-1) + 1.0e-5f);

            Limiter clean;
            Buffer click (2, 4800); click.clear(); click.setSample (0, 1000, 0.25f);
            run (clean, click);
            expectWithinAbsoluteError (click.getSample (0, 1000 + clean.getLatencySamples()), 0.25f, 1.0e-4f);
        }

        beginTest ("Mastering: the bands add up, and nothing changes that need not");
        {
            Master::Splitter splitter;
            splitter.prepare (kRate);
            auto in = noise (0.5f, 1.0);
            double a = 0, b = 0;
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                float bands[Master::kBands];
                const float x = in.getSample (0, i);
                splitter.process (x, bands);
                const float y = bands[0] + bands[1] + bands[2] + bands[3];
                a += x * x; b += y * y;
            }
            expectWithinAbsoluteError (10 * std::log10 (b / a), 0.0, 0.05);
            for (double hz : { 60.0, 120.0, 500.0, 1000.0, 3000.0, 6000.0, 12000.0 })
            {
                Mastering m;
                for (auto* id : { "tone", "width", "dyn", "stab", "impact", "clarity" }) set (m, id, 0);
                auto tone = sine (hz, 0.1f, 1.0);
                run (m, tone);
                expectWithinAbsoluteError (db (rms (tone, 0.5, 0.9)), db (0.1f) - 3.01f, 0.1f, juce::String (hz) + " Hz");
            }
        }

        beginTest ("Mastering: no peak over the ceiling, not between the samples either, and its delay is what it reports");
        {
            for (int kind = 0; kind < 3; ++kind)
            {
                Mastering m;
                set (m, "loud", -6); set (m, "ceil", -1);
                juce::Random r (3);
                Buffer b (2, 96000);
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float g = (i / 700) % 3 == 0 ? 1.0f : 0.02f;
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, i, kind == 0 ? g * (2 * r.nextFloat() - 1) : kind == 1 ? 0.95f * (float) std::sin (juce::MathConstants<double>::halfPi * i + 0.785) : g * (float) std::sin (0.9 * i));
                }
                run (m, b);
                Aerion::LoudnessAnalyser meter;
                meter.prepare (kRate, 2);
                meter.process (b.getArrayOfReadPointers(), 2, b.getNumSamples());
                const float peak = db (meter.getAndResetTruePeak());
                expect (b.getMagnitude (0, b.getNumSamples()) <= dbToGain (-1) + 1.0e-5f && peak < -0.8f, juce::String (peak) + " dBTP, kind " + juce::String (kind));
            }
            Mastering clean;
            clean.hearOriginal = true;
            Buffer click (2, 4800); click.clear(); click.setSample (0, 1000, 0.25f);
            run (clean, click);
            expectWithinAbsoluteError (click.getSample (0, 1000 + clean.getLatencySamples()), 0.25f, 1.0e-5f);

            Mastering through;
            for (auto* id : { "tone", "width", "dyn", "stab", "impact", "clarity" }) set (through, id, 0);
            auto high = sine (3000, 0.1f, 0.2);
            Buffer burst (2, 9600); burst.clear();
            for (int i = 0; i < 200; ++i) for (int c = 0; c < 2; ++c) burst.setSample (c, 2000 + i, high.getSample (c, i) * std::sin ((float) i * juce::MathConstants<float>::pi / 200));
            run (through, burst);
            int top = 0;
            for (int i = 0; i < 9600; ++i) if (std::abs (burst.getSample (0, i)) > std::abs (burst.getSample (0, top))) top = i;
            expect (std::abs (top - 2100 - through.getLatencySamples()) < 25, "a burst comes out in time: " + juce::String (top - 2100 - through.getLatencySamples()));
        }

        beginTest ("Mastering: listens, moves the song to the style and hits the loudness");
        for (const float loud : { -13.0f, -9.0f })
        {
            const auto song = dullSong (12.0, 5);
            const auto before = Master::measure (song, kRate);
            expect (before.known);
            auto m = std::make_unique<Mastering>();
            for (auto* id : { "tone", "width", "dyn" }) set (*m, id, 100);
            for (auto* id : { "stab", "impact", "clarity" }) set (*m, id, 0);
            set (*m, "style", Master::rock); set (*m, "loud", loud);
            expect (listenTo (*m, song), "it finishes");
            expect (m->getSong().known && m->getError().isEmpty());
            auto out = song;
            run (*m, out);
            const auto after = Master::measure (out, kRate), target = Master::targetFor (Master::rock);
            float was = 0, is = 0;
            for (size_t i = 2; i <= 8; ++i) { was += std::abs (before.tone[i] - target.tone[i]) / 7; is += std::abs (after.tone[i] - target.tone[i]) / 7; }
            // At -9 the limiter flattens the drums, which moves the balance: no EQ should fight that.
            // A style takes only a part of the distance for a fault.
            const float most = loud < -12.0f ? was : was + 0.8f;
            if (is >= most)
                for (size_t i = 0; i < Master::kTone; ++i)
                    logMessage (juce::String (Master::kCentres[i]) + " Hz: was " + juce::String (before.tone[i] - target.tone[i], 1) + ", set " + juce::String (m->getPlan().tone[i], 1) + ", now " + juce::String (after.tone[i] - target.tone[i], 1));
            expect (is < most, "tone: " + juce::String (was, 1) + " dB away before, " + juce::String (is, 1) + " after");
            expect (std::abs (after.width[2] - target.width[2]) < std::abs (before.width[2] - target.width[2]), "width: " + juce::String (before.width[2], 1) + " to " + juce::String (after.width[2], 1));
            expect (after.punch[1] < before.punch[1] + 0.3f, "dynamics: " + juce::String (before.punch[1], 1) + " to " + juce::String (after.punch[1], 1));
            expectWithinAbsoluteError (after.lufs, loud, 0.8f);

            expect (m->getGuessText().contains (" %"), m->getGuessText());

            // Saved with the project, but not in presets.
            juce::MemoryBlock state;
            m->getStateInformation (state);
            Mastering again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            auto twice = song;
            run (again, twice);
            expectWithinAbsoluteError (rms (twice, 2, 10), rms (out, 2, 10), 0.002f);
            expect (again.getGuess() == m->getGuess() && again.getGuessText() == m->getGuessText() && again.getSong().known);
            for (auto* id : { "style" }) { set (*m, id, Master::automatic); set (again, id, Master::automatic); }
            expect (std::abs (again.getPlan().tone[7] - m->getPlan().tone[7]) < 0.01f && std::abs (again.getTarget().tone[7] - m->getTarget().tone[7]) < 0.05f, "Auto is saved too");
            if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))   // from before Auto had its own plan
            {
                xml->removeAttribute ("chances"); xml->removeAttribute ("plan0");
                juce::MemoryBlock old;
                juce::AudioProcessor::copyXmlToBinary (*xml, old);
                Mastering earlier;
                earlier.setStateInformation (old.getData(), (int) old.getSize());
                set (earlier, "style", Master::automatic);
                const auto automatic = earlier.getPlan();
                set (earlier, "style", (float) earlier.getGuess());
                expect (automatic.tone == earlier.getPlan().tone && earlier.getSong().known);
            }
            set (*m, "style", Master::rock);
            expect (! m->getSettings()->hasAttribute ("song"));

            // Same Loudness: as loud as the song was.
            m->sameLoudness = true;
            auto quiet = song;
            run (*m, quiet);
            expectWithinAbsoluteError (Master::measure (quiet, kRate).lufs, juce::jmin (before.lufs, loud), 1.0f);
        }

        beginTest ("Mastering: finds the style, takes a reference, and refuses what it cannot use");
        {
            // Three measured songs: the model must see in them what it saw while it learned.
            struct Known { int style; float chance, numbers[33]; };
            static const Known known[] = {
                { Master::metal,    0.740f, { -6.28f, -7.79f, 9.0f, 8.4f, 2.32f, 1.29f, -2.97f, -4.3f, -4.74f, -7.01f, -11.08f, -34.4f, -29.38f, -12.65f, 0.3f, 6.31f, 6.86f, 6.91f, 8.24f, -6.02f, -6.25f, -3.86f, -5.61f, 2.04f, 2.48f, 2.23f, 2.16f, 7.22f, 7.76f, 4.28f, 4.29f, 0.27f, -0.33f } },
                { Master::hipHop,   0.669f, { -9.92f, -11.23f, 8.47f, 9.14f, 0.27f, -0.82f, -2.92f, -3.88f, -1.8f, 1.24f, -8.87f, -12.5f, -12.88f, -12.32f, -19.25f, 9.37f, 11.34f, 10.7f, 11.08f, -6.31f, -7.26f, -7.24f, -4.77f, 2.84f, 2.79f, 2.84f, 3.07f, 26.32f, 11.9f, 12.5f, 26.92f, 0.13f, -0.48f } },
                { Master::acoustic, 0.884f, { -20.42f, -25.69f, -6.56f, 3.7f, 13.13f, 12.43f, 7.05f, -9.25f, -27.05f, -41.39f, -44.94f, -77.31f, -83.35f, -71.33f, -34.15f, 9.22f, 11.74f, 11.64f, 11.59f, -8.33f, -15.17f, -17.44f, -3.93f, 1.89f, 1.62f, 2.28f, 2.22f, 20.99f, 22.12f, 31.99f, 10.58f, 0.1f, 0.62f } } };
            for (auto& k : known)
            {
                Master::Profile p;
                const float* n = k.numbers + 1;
                for (auto& v : p.tone) v = *n++;
                for (auto& v : p.width) v = *n++;
                for (auto& v : p.punch) v = *n++;
                for (auto& v : p.traits) v = *n++;
                const auto c = Master::chances (p);
                expectEquals (Master::guess (c), k.style);
                expectWithinAbsoluteError (c[(size_t) (k.style - Master::rock)], k.chance, 0.01f);
                expectWithinAbsoluteError (std::accumulate (c.begin(), c.end(), 0.0f), 1.0f, 1.0e-4f);
            }
            for (int s = Master::allPurpose; s < Master::reference; ++s)   // a finished song of a style is left nearly alone
            {
                const auto t = Master::targetFor (s);
                const auto p = Master::plan (t, t, { 1.0f }, -14, -1, nullptr, kRate, [] { return false; });
                for (auto v : p.tone) expect (std::abs (v) < 0.8f, "style " + juce::String (s) + " moved by " + juce::String (v, 2) + " dB");
            }
            const auto song = dullSong (12.0, 5), other = dullSong (8.0, 9, 0.35f);
            const juce::TemporaryFile wav (".wav"), text (".wav");
            {
                std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (wav.getFile()), kRate, 2, 24, {}, 0));
                w->writeFromAudioSampleBuffer (other, 0, other.getNumSamples());
            }
            text.getFile().replaceWithText ("not a sound");
            Mastering m;
            set (m, "style", Master::reference); set (m, "tone", 100); set (m, "stab", 0);
            expect (listenTo (m, song));
            m.setReference (text.getFile());
            for (int i = 0; i < 6000 && m.getError().isEmpty(); ++i) pumpMessages (20);
            expect (m.getError().isNotEmpty() && m.getReferenceName().isEmpty(), "a file that is no sound");
            const auto plain = m.getPlan();
            m.setReference (wav.getFile());
            for (int i = 0; i < 12000 && m.getPlan().tone == plain.tone; ++i) pumpMessages (20);
            expect (m.getError().isEmpty() && m.getReferenceName() == wav.getFile().getFileName());
            auto out = song;
            run (m, out);
            const auto a = Master::measure (song, kRate), b = Master::measure (out, kRate), t = Master::measure (other, kRate);
            expect (std::abs (b.tone[7] - t.tone[7]) < 0.6f * std::abs (a.tone[7] - t.tone[7]), juce::String (a.tone[7]) + " to " + juce::String (b.tone[7]) + ", reference " + juce::String (t.tone[7]));

            Mastering hasty;
            expect (listenTo (hasty, sine (200, 0.2f, 1.0)));
            expect (! hasty.getSong().known && hasty.getError().isNotEmpty(), "too short");

            // Damaged settings must not reach the sound.
            juce::MemoryBlock state;
            m.getStateInformation (state);
            if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
            {
                for (auto* id : { "plan1", "plan2", "song" }) { juce::StringArray n; for (int i = 0; i < (juce::String (id) == "song" ? 19 : 23); ++i) n.add (i % 2 ? "1e30" : "nan"); xml->setAttribute (id, n.joinIntoString (" ")); }
                juce::MemoryBlock bad;
                juce::AudioProcessor::copyXmlToBinary (*xml, bad);
                Mastering d;
                d.setStateInformation (bad.getData(), (int) bad.getSize());
                set (d, "style", Master::rock);
                auto x = song;
                run (d, x);
                expect (std::isfinite (x.getMagnitude (0, x.getNumSamples())) && x.getMagnitude (0, x.getNumSamples()) <= 1.0f);
            }

            auto going = std::make_unique<Mastering>();   // closed while it listens
            going->startListening();
            going.reset();
        }

        beginTest ("Mastering: listening makes the song as loud as finished ones, unless the user chose a loudness");
        {
            auto song = dullSong (12.0, 5);
            const float quiet = Master::measure (song, kRate).lufs;
            song.applyGain (dbToGain (-16.0f - quiet));
            Mastering m;
            auto loud = [] (Mastering& x) { return dynamic_cast<juce::AudioParameterFloat*> (x.findParameter ("loud"))->get(); };
            set (m, "style", Master::metal);
            expect (listenTo (m, song));
            expectWithinAbsoluteError (loud (m), -9.0f, 0.11f);
            auto out = song;
            run (m, out);
            expectWithinAbsoluteError (Master::measure (out, kRate).lufs, -9.0f, 0.9f);

            juce::MemoryBlock state;   // still its own choice after reopening
            m.getStateInformation (state);
            Mastering again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (again.isLoudnessAutomatic());

            set (m, "loud", -12.0f);
            expect (! m.isLoudnessAutomatic() && listenTo (m, song));
            expectWithinAbsoluteError (loud (m), -12.0f, 0.01f);

            Mastering already;   // never quieter than it was
            auto big = song;
            big.applyGain (dbToGain (9.0f));
            set (already, "style", Master::acoustic);
            expect (listenTo (already, big));
            expect (loud (already) > -8.0f && loud (already) <= -6.0f, juce::String (loud (already)));
        }

        beginTest ("Mastering: Impact lifts the start of a hit, Clarity fills a hole, and neither touches even sound");
        {
            auto plain = [] (Mastering& m) { for (auto* id : { "tone", "width", "dyn", "stab", "impact", "clarity" }) set (m, id, 0); };
            Mastering on, off, evenOn, evenOff, holeOn, holeOff;
            for (auto* m : { &on, &off, &evenOn, &evenOff, &holeOn, &holeOff }) plain (*m);
            for (auto* m : { &on, &evenOn }) set (*m, "impact", 100);
            for (auto* m : { &holeOn, &evenOn }) set (*m, "clarity", 100);

            auto hits = noise (0.1f, 3.0);
            for (int i = 0; i < hits.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) hits.setSample (c, i, hits.getSample (c, i) * (0.03f + std::exp (-(float) (i % 24000) / 5000.0f)));
            auto a = hits, b = hits;
            run (on, a); run (off, b);
            const double at = 2.0 + on.getLatencySamples() / kRate;
            const float start = db (rms (a, at + 0.002, at + 0.02) / rms (b, at + 0.002, at + 0.02)), later = db (rms (a, at + 0.25, at + 0.4) / rms (b, at + 0.25, at + 0.4));
            expect (start > 1.0f && start < 4.5f && std::abs (later) < 0.3f, "start " + juce::String (start, 2) + " dB, later " + juce::String (later, 2) + " dB");

            auto c = noise (0.1f, 2.0), d = c;
            run (evenOn, c); run (evenOff, d);
            expectWithinAbsoluteError (db (rms (c, 1, 1.9)), db (rms (d, 1, 1.9)), 0.3f);

            const auto notch = Svf::Coefficients::make (Svf::Type::bell, kRate, 2036, 2.0, -12);
            auto e = noise (0.1f, 2.0);
            for (int ch = 0; ch < 2; ++ch) { Svf f; for (int i = 0; i < e.getNumSamples(); ++i) e.setSample (ch, i, f.process (e.getSample (ch, i), notch)); }
            auto g = e;
            run (holeOn, e); run (holeOff, g);
            auto near = [] (const Buffer& x) { const auto band = Svf::Coefficients::make (Svf::Type::bandPass, kRate, 2036, 12.0); Svf f; double sum = 0; for (int i = 0; i < x.getNumSamples(); ++i) { const float v = f.process (x.getSample (0, i), band); if (i > 48000) sum += v * v; } return 10 * std::log10 (sum); };
            const double filled = near (e) - near (g);
            expect (filled > 1.0 && filled < 3.5, "filled by " + juce::String (filled, 2) + " dB");
        }

        beginTest ("Mastering: the Stabilizer turns down a whistle and leaves even sound alone");
        {
            Mastering on, off, evenOn, evenOff;
            for (auto* m : { &on, &off, &evenOn, &evenOff }) for (auto* id : { "tone", "width", "dyn", "impact", "clarity" }) set (*m, id, 0);
            for (auto* m : { &on, &evenOn }) set (*m, "stab", 100);
            for (auto* m : { &off, &evenOff }) set (*m, "stab", 0);
            auto a = sine (2036, 0.1f, 2.0), b = a, c = noise (0.1f, 2.0), d = c;
            run (on, a); run (off, b); run (evenOn, c); run (evenOff, d);
            expect (db (rms (a, 1, 1.9)) < db (rms (b, 1, 1.9)) - 3.0f, juce::String (db (rms (a, 1, 1.9)) - db (rms (b, 1, 1.9))) + " dB");
            expectWithinAbsoluteError (db (rms (c, 1, 1.9)), db (rms (d, 1, 1.9)), 0.8f);
        }

        beginTest ("Saturator: Mix at zero is the input, at the delay it reports; drive adds harmonics");
        {
            Saturator s;
            set (s, "drive", 24); set (s, "mix", 0);
            auto in = noise (0.5f, 0.3), out = in;
            run (s, out);
            float worst = 0;
            for (int i = 2000; i < in.getNumSamples() - 200; ++i) worst = juce::jmax (worst, std::abs (out.getSample (0, i + s.getLatencySamples()) - in.getSample (0, i)));
            expect (worst < 1.0e-4f, juce::String (worst));

            // Half wet, a quiet sound passes at its own level: wet and dry line up.
            set (s, "drive", 0); set (s, "mix", 50);
            auto low = sine (5000, 0.01f, 0.5); const float was = rms (low, 0.2, 0.5);
            run (s, low);
            expectWithinAbsoluteError (db (rms (low, 0.2, 0.5) / was), 0.0f, 0.2f);
        }

        beginTest ("Delay repeats after its time; the reverb dies away in its decay time and stays stable");
        {
            Delay d;
            set (d, "sync", 0); set (d, "time", 250); set (d, "fb", 0); set (d, "mix", 100); set (d, "lc", 20); set (d, "hc", 20000);
            Buffer click (2, 24000); click.clear(); click.setSample (0, 0, 1.0f);
            run (d, click);
            int at = 0;
            for (int i = 1; i < click.getNumSamples(); ++i) if (std::abs (click.getSample (0, i)) > std::abs (click.getSample (0, at))) at = i;
            expect (std::abs (at - 12000) <= 2, juce::String (at));

            Devices::Reverb r;
            set (r, "decay", 2); set (r, "mix", 100); set (r, "damp", 0); set (r, "pre", 0); set (r, "hc", 20000); set (r, "lc", 20);
            Buffer burst (2, (int) (3 * kRate)); burst.clear();
            const auto hiss = noise (0.5f, 0.1);
            for (int c = 0; c < 2; ++c) burst.copyFrom (c, 0, hiss, c, 0, hiss.getNumSamples());
            const float in = hiss.getRMSLevel (0, 0, hiss.getNumSamples());
            run (r, burst);
            const float fall = db (rms (burst, 1.3, 1.5) / rms (burst, 0.3, 0.5));
            expectWithinAbsoluteError (fall, -30.0f, 4.0f, "one second is half of a two second decay");
            const float loud = db (rms (burst, 0.05, 0.1) / in);
            expect (loud > -14.0f && loud < 6.0f, "reverb level " + juce::String (loud, 1) + " dB");
            const float left = rms (burst, 0.3, 0.8, 0), right = rms (burst, 0.3, 0.8, 1);
            expectWithinAbsoluteError (db (left / right), 0.0f, 1.5f, "both sides are as loud");

            set (r, "decay", 20); set (r, "size", 100);
            auto longer = noise (0.5f, 20);
            run (r, longer);
            expect (longer.getMagnitude (0, longer.getNumSamples()) < 12.0f);
        }

        beginTest ("Ambient Reverb: Decay holds in every space, it stays even and stable, and Freeze stands still");
        {
            const auto hiss = noise (0.3f, 0.3);
            const float in = hiss.getRMSLevel (0, 0, hiss.getNumSamples());
            auto burst = [&] (double seconds) { Buffer b (2, (int) (seconds * kRate)); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, hiss, c, 0, hiss.getNumSamples()); return b; };
            for (int space = 0; space < Ambience::kPlaces; ++space)
            {
                Ambience a; set (a, "space", (float) space); set (a, "decay", 4); set (a, "mix", 100); set (a, "pre", 0); set (a, "bloom", 0); set (a, "lc", 200); set (a, "hc", 2500);
                auto b = burst (5); run (a, b);
                const float fall = db (rms (b, 3.0, 3.6) / rms (b, 1.0, 1.6));
                const juce::String where (Ambience::places()[(size_t) space].name);
                expectWithinAbsoluteError (fall, -30.0f, 6.0f, where + ": two seconds are half of a four second decay");
                expectWithinAbsoluteError (db (rms (b, 0.8, 2.5, 0) / rms (b, 0.8, 2.5, 1)), 0.0f, 1.6f, where + ": both sides are as loud");
                const float loud = db (rms (b, 0.3, 0.6) / in);
                expect (loud > -26.0f && loud < 2.0f, where + ": level " + juce::String (loud, 1));
                if (logKits) logMessage (where + "  fall " + juce::String (fall, 1) + "  level " + juce::String (loud, 1));
            }
            for (int up = 0; up < 5; ++up)   // the most of everything, for a long time
            {
                Ambience a; set (a, "space", 4); set (a, "decay", 60); set (a, "size", (float) (up * 25)); set (a, "shim", 100); set (a, "up", (float) up); set (a, "lows", 200); set (a, "highs", 200);
                set (a, "bloom", 100); set (a, "mot", 100); set (a, "speed", 2); set (a, "mix", 100); set (a, "lc", 20); set (a, "hc", 20000); set (a, "width", 150);
                auto b = noise (0.5f, 25); run (a, b);
                expect (b.getMagnitude (0, b.getNumSamples()) < 8.0f, "stays in bounds, pitch " + juce::String (up) + ": " + juce::String (b.getMagnitude (0, b.getNumSamples()), 1));
                expect (rms (b, 20, 25) < 1.5f * rms (b, 8, 13), "does not grow, pitch " + juce::String (up));
            }
            {   // An octave above a tone, and nothing there without Shimmer.
                auto octave = [&] (float amount)
                {
                    Ambience a; set (a, "decay", 10); set (a, "mix", 100); set (a, "shim", amount); set (a, "mot", 0); set (a, "highs", 200);
                    auto b = sine (440, 0.3f, 6); run (a, b);
                    double re = 0, im = 0; const int from = (int) (4 * kRate), n = (int) kRate;
                    // A window of 20 Hz round 880 Hz: the shifter spreads the tone a little.
                    float sum = 0; for (int k = -10; k <= 10; ++k) { re = im = 0; for (int i = 0; i < n; ++i) { const double w = juce::MathConstants<double>::twoPi * (880 + k) * i / kRate; re += b.getSample (0, from + i) * std::cos (w); im += b.getSample (0, from + i) * std::sin (w); } sum += (float) ((re * re + im * im) / ((double) n * n)); }
                    return db (std::sqrt (sum) + 1.0e-9f);
                };
                const float off = octave (0), on = octave (60);
                expect (on > off + 20 && on > -50, "octave " + juce::String (off, 1) + " to " + juce::String (on, 1));
            }
            {   // Frozen half way through: the same level a long time later, and new sound stays out.
                Ambience a; set (a, "decay", 6); set (a, "mix", 100); set (a, "lc", 20);
                a.setRateAndBufferSizeDetails (kRate, 512); a.prepareToPlay (kRate, 512);
                Buffer all (2, (int) (40 * kRate)); all.clear(); for (int c = 0; c < 2; ++c) all.copyFrom (c, 0, hiss, c, 0, hiss.getNumSamples());
                const auto late = noise (0.5f, 0.5); for (int c = 0; c < 2; ++c) all.copyFrom (c, (int) (30 * kRate), late, c, 0, late.getNumSamples());
                for (int at = 0; at + 512 <= all.getNumSamples(); at += 512)
                {
                    if (at < kRate && at + 512 >= kRate) set (a, "freeze", 1);
                    Buffer b (all.getArrayOfWritePointers(), 2, at, 512); juce::MidiBuffer m; a.processBlock (b, m);
                }
                expectWithinAbsoluteError (db (rms (all, 25, 29) / rms (all, 3, 7)), 0.0f, 1.0f, "holds its level");
                expectWithinAbsoluteError (db (rms (all, 32, 38) / rms (all, 3, 7)), 0.0f, 1.0f, "new sound does not enter");
                expect (rms (all, 3, 7) > 0.003f, "there is something to hold");
            }
        }

        beginTest ("Echo Cloud: echoes come in time, die away as Feedback says, and it stays in bounds");
        {
            auto click = [&] (double seconds) { Buffer b (2, (int) (seconds * kRate)); b.clear(); const auto h = noise (0.5f, 0.01); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, h, c, 0, h.getNumSamples()); return b; };
            {   // One clear echo: nothing between, and half as loud each time.
                Voidtide v; set (v, "tide", 0); set (v, "sync", 0); set (v, "time", 500); set (v, "scat", 0); set (v, "blur", 0); set (v, "mot", 0); set (v, "fb", 50); set (v, "mix", 100); set (v, "lc", 20); set (v, "hc", 20000);
                auto b = click (3); run (v, b);
                const float one = rms (b, 0.495, 0.52), two = rms (b, 0.995, 1.02), three = rms (b, 1.495, 1.52);
                expect (one > 0.02f, "an echo at half a second: " + juce::String (db (one), 1)); expect (rms (b, 0.05, 0.49) < 0.001f * one + 1.0e-6f, "nothing before it");
                expectWithinAbsoluteError (db (two / one), -6.0f, 1.5f); expectWithinAbsoluteError (db (three / two), -6.0f, 1.5f);
            }
            {   // In time: a quarter note at 120 is the same half second.
                Voidtide v; set (v, "tide", 0); set (v, "note", 8); set (v, "scat", 0); set (v, "blur", 0); set (v, "mot", 0); set (v, "mix", 100); auto b = click (1); run (v, b);
                expect (rms (b, 0.495, 0.53) > 30 * rms (b, 0.2, 0.49), "synced");
            }
            for (int t = 0; t < Voidtide::kTides; ++t)
            {
                const juce::String who (Voidtide::tides()[(size_t) t].name);
                {   // Scattered and blurred it still loses 60 dB in ten Times of 50 %.
                    Voidtide v; set (v, "tide", (float) t); set (v, "sync", 0); set (v, "time", 300); set (v, "scat", 100); set (v, "blur", 100); set (v, "fb", 70); set (v, "mix", 100); set (v, "lc", 20); set (v, "hc", 20000);
                    auto b = noise (0.3f, 0.5); Buffer longer (2, (int) (6 * kRate)); longer.clear(); for (int c = 0; c < 2; ++c) longer.copyFrom (c, 0, b, c, 0, b.getNumSamples()); run (v, longer);
                    const float fall = db (rms (longer, 3.0, 3.9) / rms (longer, 1.2, 2.1));   // six Times
                    expectWithinAbsoluteError (fall, 6 * db (0.7f), 5.0f, who + " falls by " + juce::String (fall, 1));
                }
                for (float sink : { -12.0f, 0.0f, 12.0f })
                {
                    Voidtide v; set (v, "tide", (float) t); set (v, "sync", 0); set (v, "time", t % 2 ? 40.0f : 700.0f); set (v, "scat", 100); set (v, "blur", 100); set (v, "fb", 100); set (v, "sink", sink); set (v, "mot", 100); set (v, "speed", 4); set (v, "mix", 100); set (v, "lc", 20); set (v, "hc", 20000); set (v, "width", 150);
                    auto b = noise (0.7f, 15); run (v, b);
                    const float peak = b.getMagnitude (0, b.getNumSamples()); expect (std::isfinite (peak) && peak < 6.0f, who + " at its loudest " + juce::String (peak, 2));
                }
            }
            {   // Held: as loud twenty seconds later, and new sound stays out.
                Voidtide v; set (v, "fb", 60); set (v, "mix", 100); set (v, "scat", 80); set (v, "blur", 60);
                v.setRateAndBufferSizeDetails (kRate, 512); v.prepareToPlay (kRate, 512);
                Buffer all (2, (int) (30 * kRate)); all.clear(); const auto h = noise (0.3f, 1.5), late = noise (0.5f, 0.5);
                for (int c = 0; c < 2; ++c) { all.copyFrom (c, 0, h, c, 0, h.getNumSamples()); all.copyFrom (c, (int) (20 * kRate), late, c, 0, late.getNumSamples()); }
                for (int at = 0; at + 512 <= all.getNumSamples(); at += 512)
                {
                    if (at < kRate && at + 512 >= kRate) set (v, "hold", 1);
                    Buffer b (all.getArrayOfWritePointers(), 2, at, 512); juce::MidiBuffer m; v.processBlock (b, m);
                }
                expect (rms (all, 3, 7) > 0.003f); expectWithinAbsoluteError (db (rms (all, 15, 19) / rms (all, 3, 7)), 0.0f, 1.0f, "holds its level"); expectWithinAbsoluteError (db (rms (all, 24, 28) / rms (all, 3, 7)), 0.0f, 1.0f, "new sound does not enter");
            }
            {   // Turning the time while it sounds makes no click.
                Voidtide v; set (v, "sync", 0); set (v, "time", 400); set (v, "mix", 100); set (v, "fb", 80); set (v, "mot", 0); v.setRateAndBufferSizeDetails (kRate, 512); v.prepareToPlay (kRate, 512);
                auto b = sine (220, 0.3f, 4); float worst = 0, last = 0;
                for (int at = 0; at + 512 <= b.getNumSamples(); at += 512) { if (at > 2 * kRate) set (v, "time", 400.0f + (float) ((at / 512) % 40) * 20); Buffer part (b.getArrayOfWritePointers(), 2, at, 512); juce::MidiBuffer m; v.processBlock (part, m); }
                for (int i = (int) (2 * kRate); i < b.getNumSamples() - 512; ++i) { worst = juce::jmax (worst, std::abs (b.getSample (0, i) - last)); last = b.getSample (0, i); if (i == (int) (2 * kRate)) worst = 0; }
                expect (worst < 0.12f, "largest step " + juce::String (worst, 3));
            }
        }

        beginTest ("Utility: untouched by default; width, mono and phase");
        {
            Utility u;
            auto in = noise (0.5f, 0.2), out = in;
            run (u, out);
            float worst = 0;
            for (int i = 0; i < in.getNumSamples(); ++i) worst = juce::jmax (worst, std::abs (in.getSample (1, i) - out.getSample (1, i)));
            expect (worst < 1.0e-6f);
            set (u, "mono", 1);
            run (u, out);
            expectWithinAbsoluteError (out.getSample (0, 5000), out.getSample (1, 5000), 1.0e-6f);
        }

        beginTest ("Synth: in tune, falls silent, survives too many notes; Mono plays one");
        {
            Synth s;
            set (s, "w1", 3); set (s, "l2", 0); set (s, "cut", 20000); set (s, "rev", 0);
            Buffer b (2, 48000 * 2); b.clear();
            run (s, b, note (69, 0.0, 1.0));
            expectWithinAbsoluteError (pitchOf (b, 0.2, 0.9), 440.0, 0.5);
            expect (rms (b, 0.2, 0.9) > 0.05f);
            expect (rms (b, 1.8, 2.0) < 1.0e-4f, "silent after its release");

            juce::MidiBuffer many;
            for (int n = 20; n < 110; ++n) { many.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), n * 10); many.addEvent (juce::MidiMessage::noteOff (1, n), 40000 + n); }
            Buffer c (2, 48000 * 2); c.clear();
            run (s, c, many);
            expect (rms (c, 0.3, 0.8) > 0.05f && rms (c, 1.8, 2.0) < 1.0e-4f, "no note hangs");

            set (s, "mono", 1);
            juce::MidiBuffer two;
            two.addEvent (juce::MidiMessage::noteOn (1, 57, 1.0f), 0);
            two.addEvent (juce::MidiMessage::noteOn (1, 69, 1.0f), 24000);
            two.addEvent (juce::MidiMessage::noteOff (1, 69), 48000);   // back to the one still held
            two.addEvent (juce::MidiMessage::noteOff (1, 57), 72000);
            Buffer m (2, 48000 * 2); m.clear();
            run (s, m, two);
            expectWithinAbsoluteError (pitchOf (m, 0.2, 0.45), 220.0, 0.5);
            expectWithinAbsoluteError (pitchOf (m, 0.6, 0.95), 440.0, 0.8);
            expectWithinAbsoluteError (pitchOf (m, 1.1, 1.45), 220.0, 0.5);
        }

        const auto folder = juce::File::createTempFile ("devices");
        folder.createDirectory();
        const auto sound = folder.getChildFile ("tone.wav");
        {
            auto tone = sine (440, 0.5f, 1.0, 44100);
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (sound), 44100, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
        }

        beginTest ("Sampler: plays a file at the key's pitch, whatever its rate, and says when it is missing");
        {
            Sampler s;
            Buffer none (2, 4800); none.clear();
            run (s, none, note (60, 0, 0.05));
            expectEquals (none.getMagnitude (0, 4800), 0.0f, "no sample, no sound");

            expect (s.setMediaFile (sound));
            expect (! s.setMediaFile (folder.getChildFile ("no.wav")) && s.getMediaFile() == sound);
            Buffer b (2, 48000); b.clear();
            run (s, b, note (60, 0.0, 0.8));
            expectWithinAbsoluteError (pitchOf (b, 0.1, 0.7), 440.0, 0.5);
            b.clear();
            run (s, b, note (72, 0.0, 0.8));
            expectWithinAbsoluteError (pitchOf (b, 0.1, 0.4), 880.0, 1.0);
            expect (rms (b, 0.6, 0.7) < 1.0e-5f, "an octave up ends in half the time");
            set (s, "loop", 1);
            b.clear();
            run (s, b, note (72, 0.0, 0.9));
            expect (rms (b, 0.6, 0.7) > 0.1f, "looped");

            juce::MemoryBlock state;
            s.getStateInformation (state);
            Sampler again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (again.getMediaFile() == sound && again.getSample() != nullptr);
        }

        beginTest ("Drums: every piece sounds and ends; the closed hat stops the open one");
        {
            for (int kit = 0; kit < 3; ++kit)
            for (int n : Drums::kNotes)
            {
                Drums d;
                d.setNonRealtime (true);   // waits for the recordings, as an export does
                set (d, "kit", (float) kit);
                Buffer b (2, 48000 * 9); b.clear();
                run (d, b, note (n, 0.0, 0.01));
                expect (b.getMagnitude (0, 12000) > 0.05f, "kit " + juce::String (kit) + " note " + juce::String (n) + " peak " + juce::String (b.getMagnitude (0, 12000), 3));
                expect (b.getMagnitude (0, 48000) < 1.2f);
                expect (rms (b, 8.5, 9.0) < 1.0e-4f, "kit " + juce::String (kit) + " note " + juce::String (n) + " ends");
                if (logKits) logMessage ("kit " + juce::String (kit) + " " + juce::String (n) + ": peak " + juce::String (db (b.getMagnitude (0, 48000)), 1) + " dB, loudness " + juce::String (db (rms (b, 0, 0.2)), 1));
            }
            for (int kit : { 0, 1, 2 })
            {
            Drums d;
            d.setNonRealtime (true);
            set (d, "kit", (float) kit); set (d, "room", 0);
            auto hats = note (46, 0.0, 0.01);
            Buffer open (2, 48000), shut (2, 48000); open.clear(); shut.clear();
            run (d, open, hats);
            hats.addEvent (juce::MidiMessage::noteOn (1, 42, 0.01f), 4800);
            run (d, shut, hats);
            expect (rms (shut, 0.35, 0.45) < 0.25f * rms (open, 0.35, 0.45), "kit " + juce::String (kit));
            }
        }

        beginTest ("Drums: war drums are layered, and Tom Layers puts them under the toms");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;   // nothing there: calculated drums and voices, which gain less
            auto play = [&] (int piece, std::initializer_list<std::pair<const char*, float>> values)
            {
                Drums d; d.setNonRealtime (true); set (d, "room", 0); for (auto& [id, v] : values) set (d, id, v);
                Buffer b (2, 48000 * 2); b.clear(); run (d, b, note (Drums::kNotes[piece], 0, 0.01)); return b;
            };
            auto apart = [] (const Buffer& a, const Buffer& b) { float most = 0; for (int i = 0; i < a.getNumSamples(); ++i) most = juce::jmax (most, std::abs (a.getSample (0, i) - b.getSample (0, i))); return most; };
            for (int p : { Drums::lowTom, Drums::midTom, Drums::highTom, Drums::floorTom, Drums::smallTom })
            {
                const auto plain = play (p, {}), layered = play (p, { { "wlay", 100 } });
                expect (rms (layered, 0, 1) > (recorded ? 1.25f : 1.03f) * rms (plain, 0, 1), juce::String (Drums::kNames[p]) + " layered: " + juce::String (db (rms (layered, 0, 1) / rms (plain, 0, 1)), 1) + " dB more");
                expect (apart (plain, play (p, { { "wdep", 100 }, { "wply", 100 } })) < 1.0e-6f, "off by default, whatever the other two say");
            }
            expect (apart (play (Drums::snare, {}), play (Drums::snare, { { "wlay", 100 } })) < 1.0e-6f, "only toms");
            const auto deep = play (Drums::warLow, { { "wdep", 100 } }), shallow = play (Drums::warLow, { { "wdep", 0 } });
            expect (rms (deep, 0, 1) > (recorded ? 1.2f : 1.03f) * rms (shallow, 0, 1), "War Depth adds low end: " + juce::String (db (rms (deep, 0, 1) / rms (shallow, 0, 1)), 1) + " dB");
            expect (apart (play (Drums::warLow, {}), play (Drums::warLow, {})) < 1.0e-6f, "the same twice");
            if (recorded) expect (apart (play (Drums::warLow, { { "wply", 0 } }), play (Drums::warLow, { { "wply", 100 } })) > 0.02f, "Drummers");
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Drums: repeated hits are different takes, harder is louder, and an export repeats exactly");
        if (Drums::hasRecordings())
        {
            auto play = [&] (Drums& d, std::initializer_list<float> strengths)
            {
                d.setNonRealtime (true); set (d, "room", 0); set (d, "punch", 0);
                juce::MidiBuffer m; int at = 0;
                for (float v : strengths) { m.addEvent (juce::MidiMessage::noteOn (1, 38, v), at); at += 48000; }
                Buffer b (2, at); b.clear(); run (d, b, m); return b;
            };
            Drums one, two;
            const auto same = play (one, { 0.8f, 0.8f, 0.8f }), again = play (two, { 0.8f, 0.8f, 0.8f }), ramp = play (one, { 0.15f, 0.4f, 0.7f, 1.0f });
            float takes = 0, exports = 0;
            for (int i = 0; i < 20000; ++i) takes = juce::jmax (takes, std::abs (same.getSample (0, i) - same.getSample (0, 48000 + i)));
            for (int i = 0; i < same.getNumSamples(); ++i) exports = juce::jmax (exports, std::abs (same.getSample (0, i) - again.getSample (0, i)));
            expect (takes > 0.01f, "two hits in a row are not the same recording");
            expectEquals (exports, 0.0f);
            for (int k = 1; k < 4; ++k) expect (rms (ramp, k, k + 0.2) > 1.3f * rms (ramp, k - 1, k - 0.8), "step " + juce::String (k));
        }

        beginTest ("Drums: everything at full strength stays clean, and a tom rings out without flapping");
        {
            // Loud and quiet, the same hits have the same overtones, as long as Drive is off.
            for (int kit = 0; kit < 3; ++kit)
            {
                Drums d; d.setNonRealtime (true); set (d, "kit", (float) kit); set (d, "drive", 0); set (d, "dyn", 200); set (d, "punch", 100); set (d, "room", 60); set (d, "gain", 0);
                juce::MidiBuffer m;
                for (int i = 0; i < 16; ++i) for (int p : { Drums::kick, Drums::floorTom, Drums::snare, Drums::crash, Drums::china }) m.addEvent (juce::MidiMessage::noteOn (1, Drums::kNotes[p], 1.0f), i * 6000);
                Buffer b (2, 48000 * 3); b.clear(); run (d, b, m);
                const float peak = b.getMagnitude (0, b.getNumSamples()); int flat = 0;
                for (int i = 2; i < b.getNumSamples(); ++i) if (std::abs (b.getSample (0, i)) > 0.8f * peak && std::abs (b.getSample (0, i) - b.getSample (0, i - 1)) < 1.0e-3f && std::abs (b.getSample (0, i - 1) - b.getSample (0, i - 2)) < 1.0e-3f) ++flat;
                expect (peak > 0.3f && peak < 1.45f && flat < 60, "kit " + juce::String (kit) + ": peak " + juce::String (peak, 2) + ", samples pressed flat " + juce::String (flat));
            }
            if (Drums::hasRecordings())
                for (int p : { Drums::floorTom, Drums::lowTom, Drums::midTom })
                {
                    auto tail = [&] (float attack)
                    {
                        Drums d; d.setNonRealtime (true); set (d, "room", 0); set (d, "punch", 0); set (d, "attack", attack);
                        Buffer b (2, 48000); b.clear(); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, Drums::kNotes[p], 0.9f), 0); run (d, b, m);
                        float last = 0, sum = 0;   // the treble
                        for (int i = 9600; i < 28800; ++i) { const float x = b.getSample (0, i), h = x - last; last = x; if (i > 9600) sum += h * h; }
                        return db (std::sqrt (sum));
                    };
                    const float without = tail (0), with = tail (100);
                    expectWithinAbsoluteError (with, without, 1.0f, juce::String (Drums::kNames[p]) + ": Attack leaves the tail alone");
                }
        }

        beginTest ("Drums: kick, snare and toms have stick and air, and Attack, Brightness and Room Size do what they say");
        if (Drums::hasRecordings())
        {
            Drums loaded[3];   // keeps the recordings in memory: loading them again for every hit takes minutes
            for (int k = 0; k < 3; ++k) { loaded[k].setNonRealtime (true); set (loaded[k], "kit", (float) k); Buffer b (2, 512); b.clear(); run (loaded[k], b, note (38, 0.0, 0.01)); }
            auto hit = [&] (int n, std::initializer_list<std::pair<const char*, float>> values)
            {
                Drums d;
                d.setNonRealtime (true);
                set (d, "room", 0);
                for (auto& [id, v] : values) set (d, id, v);
                Buffer b (2, 48000); b.clear();
                run (d, b, note (n, 0.0, 0.01));
                return b;
            };
            auto treble = [] (const Buffer& b, double hz)   // against the whole sound, in dB
            {
                Svf f[2]; const auto c = Svf::Coefficients::make (Svf::Type::highPass, kRate, hz, 0.71);
                double high = 0, all = 1.0e-12;
                for (int i = 0; i < b.getNumSamples(); ++i) { float x = b.getSample (0, i); all += x * x; for (auto& s : f) x = s.process (x, c); high += x * x; }
                return (float) (10.0 * std::log10 (high / all + 1.0e-12));
            };
            for (float k : { 0.0f, 1.0f })
                for (int n : { 36, 38, 45, 47, 50 })
                {
                    const juce::String name ("kit " + juce::String (k) + " note " + juce::String (n));
                    expect (treble (hit (n, { { "kit", k } }), 8000) > -34.0f, name + " " + juce::String (treble (hit (n, { { "kit", k } }), 8000), 1));
                    expect (treble (hit (n, { { "kit", k }, { "bright", 9.0f } }), 6000) > treble (hit (n, { { "kit", k }, { "bright", -9.0f } }), 6000) + 8.0f, name + " brightness");
                    const auto soft = hit (n, { { "kit", k }, { "attack", 0.0f }, { "punch", 0.0f } }), sharp = hit (n, { { "kit", k }, { "attack", 100.0f }, { "punch", 0.0f } });
                    auto strike = [this] (const Buffer& b) { return db (b.getMagnitude (0, 4800)) - db (rms (b, 0.05, 0.25)); };   // against the ring after it
                    expect (strike (sharp) > strike (soft) + 1.0f, name + " attack");
                    if (n != 38) expect (treble (sharp, 3000) > treble (soft, 3000) + 4.0f, name + " click");   // a snare has its wires for that
                    expect (sharp.getMagnitude (0, 48000) < 1.0f, name + " stays below full scale");
                }
            // Bite: more of the crack or clang and a denser ring, on its own pieces only, for every kit.
            for (float k : { 0.0f, 1.0f, 2.0f })
                for (int n : { 36, 38, 40, 42, 46, 49, 51, 52 })
                {
                    const juce::String name ("kit " + juce::String (k) + " note " + juce::String (n));
                    const bool cymbal = n >= 42;
                    const auto plain = hit (n, { { "kit", k }, { "punch", 0.0f } }), other = hit (n, { { "kit", k }, { "punch", 0.0f }, { cymbal ? "sbite" : "cbite", 100.0f } }),
                               bitten = hit (n, { { "kit", k }, { "punch", 0.0f }, { cymbal ? "cbite" : "sbite", 100.0f } });
                    float same = 0, changed = 0;
                    for (int i = 0; i < plain.getNumSamples(); ++i) { same = juce::jmax (same, std::abs (plain.getSample (0, i) - other.getSample (0, i))); changed = juce::jmax (changed, std::abs (plain.getSample (0, i) - bitten.getSample (0, i))); }
                    expectEquals (same, 0.0f, name + ": not its bite");
                    if (n == 36) { expectEquals (changed, 0.0f, name + ": a kick has none"); continue; }
                    const float louder = db (rms (bitten, 0, 0.2)) - db (rms (plain, 0, 0.2));
                    if (logKits) logMessage (name + " bite: loudness " + juce::String (louder, 1) + " dB, treble " + juce::String (treble (bitten, 3000) - treble (plain, 3000), 1) + " dB, peak " + juce::String (db (bitten.getMagnitude (0, 48000)) - db (plain.getMagnitude (0, 48000)), 1));
                    expect (louder > 0.4f && louder < 10.0f, name + " louder by " + juce::String (louder, 1));
                    expect (bitten.getMagnitude (0, 48000) < 1.0f, name + " stays below full scale");
                }
            // Dynamics: the step between a soft and a hard note. Hardness: another recording, about as loud.
            auto velocity = [&] (float v, std::initializer_list<std::pair<const char*, float>> values)
            {
                Drums d; d.setNonRealtime (true); set (d, "room", 0); set (d, "punch", 0); set (d, "drive", 0);
                for (auto& [id, x] : values) set (d, id, x);
                Buffer b (2, 24000); b.clear();
                juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 38, v), 0); run (d, b, m); return b;
            };
            {
                // Heard where they are seen: the drums stand in the sound as in the picture, and the audience has it the other way round.
                const auto map = Art::load ("kit-map.png");
                for (int style = 0; style < 3; ++style)
                    for (int p = 0; p < Drums::numPieces; ++p)
                    {
                        double sum = 0, count = 0;
                        for (int y = 0; y < map.getHeight(); y += 3) for (int x = 0; x < map.getWidth(); x += 3) if (const int id = map.getPixelAt (x, y).getRed(); id == 40 + p) { sum += x; ++count; }
                        if (count == 0) continue;   // it shares its place with another
                        const double seen = sum / count / map.getWidth() * 2 - 1;
                        auto side = [&] (int view)
                        {
                            Drums d; d.setNonRealtime (true); set (d, "kit", (float) style); set (d, "view", (float) view); set (d, "room", 0);
                            Buffer b (2, 24000); b.clear();
                            juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, Drums::kNotes[p], 0.9f), 0); run (d, b, m);
                            return db (b.getRMSLevel (1, 0, 24000) / b.getRMSLevel (0, 0, 24000));
                        };
                        const float drummer = side (0), audience = side (1);
                        const auto what = juce::String (Drums::kNames[p]) + " in kit " + juce::String (style) + ": seen " + juce::String (seen, 2) + ", heard " + juce::String (drummer, 1) + " dB";
                        expectWithinAbsoluteError (drummer, -audience, 0.5f, what);
                        // Kick and snare are in the middle of every microphone, wherever they are drawn.
                        if (std::abs (seen) > 0.3 && ! Drums::isKick (p) && p != Drums::snare) expect (drummer * seen > 0 && std::abs (drummer) > 0.3f, what);
                    }
                Drums d; set (d, "view", 1); d.setCurrentProgram (2);
                expectEquals ((int) d.findParameter ("view")->convertFrom0to1 (d.findParameter ("view")->getValue()), 1, "a preset leaves the view alone");
            }
            auto step = [&] (float amount) { return db (rms (velocity (1.0f, { { "dyn", amount } }), 0, 0.2)) - db (rms (velocity (0.5f, { { "dyn", amount } }), 0, 0.2)); };
            const float none = step (0), natural = step (100), wide = step (200);
            expect (std::abs (none) < 2.0f && natural > 6.0f && wide > natural + 5.0f, "dynamics " + juce::String (none, 1) + " " + juce::String (natural, 1) + " " + juce::String (wide, 1));
            const auto gentle = velocity (0.4f, {}), firm = velocity (0.4f, { { "hard", 100.0f } });
            expect (std::abs (db (rms (gentle, 0, 0.2)) - db (rms (firm, 0, 0.2))) < 5.0f, "hardness keeps the level");
            {
                float apart = 0; for (int i = 0; i < 24000; ++i) apart = juce::jmax (apart, std::abs (gentle.getSample (0, i) - firm.getSample (0, i)));
                expect (apart > 0.02f, "a harder stroke is another recording");
            }
            // Other drums in the kit, also beside the electronic one.
            for (float k : { 0.0f, 1.0f, 2.0f })
                for (auto [id, n, models] : { std::tuple { "mk", 36, 4 }, { "ms", 38, 4 }, { "ms", 40, 4 }, { "mt", 45, 2 }, { "mc", 49, 2 }, { "mc", 42, 2 } })
                {
                    const auto own = hit (n, { { "kit", k } });
                    int same = 0;
                    for (int m = 1; m <= models; ++m)
                    {
                        const auto other = hit (n, { { "kit", k }, { id, (float) m } });
                        const auto name = "kit " + juce::String (k) + " " + id + " " + juce::String (m) + " note " + juce::String (n);
                        const float level = db (rms (other, 0, 0.2)), before = db (rms (own, 0, 0.2));
                        if (logKits) logMessage (name + ": " + juce::String (level - before, 1) + " dB");
                        expect (std::abs (level - before) < 9.0f, name + " level " + juce::String (level - before, 1));
                        float apart = 0; for (int i = 0; i < 24000; ++i) apart = juce::jmax (apart, std::abs (own.getSample (0, i) - other.getSample (0, i)));
                        same += apart < 1.0e-6f ? 1 : 0;
                    }
                    expectEquals (same, k == 2.0f ? 0 : 1, juce::String (id) + " note " + juce::String (n) + ": only the kit's own is the same");
                }
            const auto small = hit (38, { { "room", 100.0f }, { "size", 0.0f } }), big = hit (38, { { "room", 100.0f }, { "size", 100.0f } });
            expect (rms (big, 0.7, 0.95) > 2.0f * rms (small, 0.7, 0.95), "a hall rings longer");
        }

        beginTest ("Bass: in tune over the neck, a new note ends the last, and it falls silent");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;   // nothing there: the calculated string
            Bass d;
            d.setNonRealtime (true);
            // A bass note is mostly overtones: find the period, not the crossings.
            auto periodPitch = [] (const Buffer& b)
            {
                const float* x = b.getReadPointer (0) + 16000;
                std::vector<double> r;
                for (int lag = 150; lag < 2000; ++lag)
                {
                    double xy = 0, xx = 1e-9, yy = 1e-9;
                    for (int i = 0; i < 8000; ++i) { xy += x[i] * x[i + lag]; xx += x[i] * x[i]; yy += x[i + lag] * x[i + lag]; }
                    r.push_back (xy / std::sqrt (xx * yy));
                }
                const double best = *std::max_element (r.begin(), r.end());
                for (size_t i = 1; i + 1 < r.size(); ++i)   // the first period that fits, not two of them
                    if (r[i] > best - 0.04 && r[i] >= r[i - 1] && r[i] >= r[i + 1]) return 48000.0 / (150.0 + (double) i);
                return 0.0;
            };
            for (int strings = 0; strings < (recorded ? 2 : 1); ++strings)
            for (int n : { 28, 33, 41, 50 })
            {
                set (d, "strs", (float) strings);
                Buffer b (2, 48000 * 3); b.clear();
                run (d, b, note (n, 0.0, 1.0));
                const double hz = 440.0 * std::pow (2.0, (n - 69) / 12.0);
                expectWithinAbsoluteError (periodPitch (b), hz, hz * 0.015, (recorded ? strings ? "flatwound note " : "note " : "calculated note ") + juce::String (n));
                expect (rms (b, 0.0, 0.5) > 0.02f && b.getMagnitude (0, 48000) <= 1.0f);
                expect (rms (b, 2.5, 3.0) < 1.0e-4f, "ends");
            }
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Guitar: in tune over the neck, chords, palm mutes, two guitarists, and every preset at a sane level");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;
            const juce::String how (recorded ? "" : "calculated ");
            auto close = [] (const Buffer& b, double hz)
            {   // how well the sound repeats at this pitch, against a little beside it
                const float* x = b.getReadPointer (0) + 14000; double best = -1, at = 0;
                for (double lag = 48000 / hz / 1.05; lag < 48000 / hz * 1.05; lag += 0.05)
                {
                    const int k = (int) lag; const float f = (float) (lag - k); double xy = 0, xx = 1e-9, yy = 1e-9;
                    for (int i = 0; i < 8000; ++i) { const double y = x[i + k] * (1 - f) + x[i + k + 1] * f; xy += x[i] * y; xx += x[i] * x[i]; yy += y * y; }
                    if (const double q = xy / std::sqrt (xx * yy); q > best) { best = q; at = lag; }
                }
                return 48000.0 / at;
            };
            for (int wood = 0; wood < (recorded ? 3 : 1); ++wood)
            for (int n : { 36, 40, 45, 52, 59, 64, 71, 80 })
            {
                Ravenstring d; d.setNonRealtime (true); set (d, "wood", (float) wood); set (d, "model", (float) Ravenstring::kDirect); set (d, "room", 0);
                Buffer b (2, 48000 * 3); b.clear(); run (d, b, note (n, 0.0, 1.2));
                const double hz = 440.0 * std::pow (2.0, (n - 69) / 12.0);
                expectWithinAbsoluteError (close (b, hz), hz, hz * 0.012, how + d.findParameter ("wood")->getCurrentValueAsText() + " note " + juce::String (n));
                expect (rms (b, 0.05, 0.5) > 0.01f && b.getMagnitude (0, 48000) <= 1.0f, how + d.findParameter ("wood")->getCurrentValueAsText() + " note " + juce::String (n) + " level " + juce::String (db (rms (b, 0.05, 0.5)), 1));
                expect (rms (b, 2.6, 3.0) < 2.0e-4f, how + "ends");
            }
            auto play = [&] (std::initializer_list<std::pair<const char*, float>> values, float velocity = 0.9f)
            {
                Ravenstring d; d.setNonRealtime (true); for (auto& [id, v] : values) set (d, id, v);
                Buffer b (2, 48000 * 2); b.clear(); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 40, velocity), 0); m.addEvent (juce::MidiMessage::noteOff (1, 40), 60000); run (d, b, m); return b;
            };
            const auto open = play ({ { "model", 5 } }), muted = play ({ { "model", 5 }, { "mute", 90 } }), soft = play ({ { "model", 5 }, { "soft", 1 } }, 0.45f), hard = play ({ { "model", 5 }, { "soft", 1 } });
            auto ring = [&] (const Buffer& b) { return db (rms (b, 0.5, 0.9) / rms (b, 0.0, 0.1)); };
            expect (ring (muted) < ring (open) - 12, how + "a palm mute is short: " + juce::String (ring (open), 1) + " and " + juce::String (ring (muted), 1));
            expect (ring (soft) < ring (hard) - 9, how + "soft notes are muted: " + juce::String (ring (hard), 1) + " and " + juce::String (ring (soft), 1));
            if (recorded)
            {
                auto apart = [&] (const Buffer& b) { double s = 0, m = 1e-12; for (int i = 4800; i < 48000; ++i) { const double l = b.getSample (0, i), r = b.getSample (1, i); s += (l - r) * (l - r); m += (l + r) * (l + r); } return s / m; };
                expect (apart (play ({ { "twin", 0 }, { "room", 0 } })) < 1.0e-6 && apart (play ({ { "twin", 100 }, { "room", 0 } })) > 0.2, "Double is one guitar on each side");
                for (int p = 0; p < Ravenstring().getNumPrograms(); ++p)
                {
                    Ravenstring d; d.setNonRealtime (true); d.setCurrentProgram (p); Buffer b (2, 48000 * 5); b.clear(); run (d, b, note (40, 0.0, 1.0));
                    const float loud = db (rms (b, 0.0, 0.6)); if (logKits) logMessage (d.getProgramName (p).paddedRight (' ', 26) + juce::String (loud, 1) + "  peak " + juce::String (db (b.getMagnitude (0, b.getNumSamples())), 1));
                    expect (loud > -32 && loud < -6 && b.getMagnitude (0, b.getNumSamples()) <= 1.0f, d.getProgramName (p) + " level " + juce::String (loud, 1));
                    expect (rms (b, 4.8, 5.0) < 0.003f, d.getProgramName (p) + " ends");
                }
            }
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Celtic: every instrument is in tune and holds or rings as it should");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;
            auto periodPitch = [] (const Buffer& b, double from, double near)
            {
                const float* x = b.getReadPointer (0) + (int) (from * 48000);
                double best = -1, at = 0;
                for (double lag = 48000 / near / 1.06; lag < 48000 / near * 1.06; lag += 0.05)
                {
                    const int k = (int) lag; const float f = (float) (lag - k);
                    double xy = 0, xx = 1e-9, yy = 1e-9;
                    for (int i = 0; i < 6000; ++i) { const double y = x[i + k] * (1 - f) + x[i + k + 1] * f; xy += x[i] * y; xx += x[i] * x[i]; yy += y * y; }
                    if (const double q = xy / std::sqrt (xx * yy); q > best) { best = q; at = lag; }
                }
                return 48000.0 / at;
            };
            for (int k = 0; k < Celtic::numKinds; ++k)
            {
                Celtic d; d.setNonRealtime (true); set (d, "kind", (float) k); set (d, "room", 0);
                const auto who = d.findParameter ("kind")->getCurrentValueAsText() + (recorded ? "" : ", calculated");
                if (k == Celtic::drum)
                {
                    for (int n = 48; n < 60; ++n)
                    {
                        Buffer b (2, 48000); b.clear(); run (d, b, note (n, 0.0, 0.1));
                        expect (rms (b, 0.0, 0.1) > 0.02f && b.getMagnitude (0, 48000) <= 1.0f, who + " key " + juce::String (n) + ": " + juce::String (db (rms (b, 0.0, 0.1)), 1) + " dB");
                    }
                    continue;
                }
                for (int n : { 62, 69, 74, 81, 86 })
                {
                    Buffer b (2, 48000 * 9); b.clear();
                    run (d, b, note (n, 0.0, 7.0));
                    const double hz = 440.0 * std::pow (2.0, (n - 69) / 12.0), cents = 1200 * std::log2 (periodPitch (b, 0.5, hz) / hz);
                    const auto what = who + " " + juce::String (n);
                    expect (std::abs (cents) < 22, what + " is off by " + juce::String (cents, 1) + " cents");   // players are never exact
                    expect (rms (b, 0.05, 0.4) > 0.02f && b.getMagnitude (0, b.getNumSamples()) <= 1.0f, what + " " + juce::String (db (rms (b, 0.05, 0.4)), 1) + " dB");
                    expect (rms (b, 8.6, 9.0) < 0.002f, what + " ends");
                    if (! Celtic::isHeld (k)) continue;
                    float least = 1, most = 0;
                    for (double t = 0.6; t < 6.9; t += 0.05) { const float x = rms (b, t, t + 0.05); least = juce::jmin (least, x); most = juce::jmax (most, x); }
                    expect (db (most) - db (least) < 13.0f, what + " goes from " + juce::String (db (least), 1) + " to " + juce::String (db (most), 1) + " dB");
                }
            }
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Soundscapes: it finds the chord, and a melody that fits");
        {
            auto chord = [] (std::initializer_list<int> notes, int one = 0) { bool held[128] {}; for (int n : notes) held[n] = true; return Soundscapes::chordOf (held, one); };
            struct Case { std::initializer_list<int> notes; int root, kind; };
            for (auto& c : { Case { { 50, 57, 65 }, 2, 1 }, { { 48, 52, 55 }, 0, 2 }, { { 52, 55, 60 }, 0, 2 }, { { 53, 57, 60, 64 }, 5, 2 }, { { 45, 52, 60, 67 }, 9, 1 }, { { 40, 47, 52 }, 4, 0 }, { { 55, 60, 63 }, 0, 1 } })
            {
                const auto found = chord (c.notes);
                expect (found.root == c.root && found.kind == c.kind, "root " + juce::String (found.root) + " for " + juce::String (c.root) + ", kind " + juce::String (found.kind));
            }
            expect (chord ({ 50 }).in[9] && ! chord ({ 50 }).in[5] && chord ({ 50 }, 1).in[5] && chord ({ 50 }, 2).in[6] && ! chord ({ 50 }, 3).in[9], "one key");
            // Over every chord of a major key, the melody stays in that key.
            const bool major[12] { true, false, true, false, true, true, false, true, false, true, false, true };
            for (auto& c : { Case { { 48, 52, 55 } }, { { 50, 53, 57 } }, { { 52, 55, 59 } }, { { 53, 57, 60 } }, { { 55, 59, 62 } }, { { 57, 60, 64 } } })
                for (int k = -5; k < 12; ++k) { const auto found = chord (c.notes); expect (major[((found.root + Soundscapes::scaleNote (found, k)) % 12 + 12) % 12], "degree " + juce::String (k)); }
            for (int k = -10; k < 14; ++k) expect (Soundscapes::scaleNote (chord ({ 48, 52, 55 }), k) <= Soundscapes::scaleNote (chord ({ 48, 52, 55 }), k + 1), "upwards");
        }

        beginTest ("Soundscapes: every world and layer sounds, ends, and is the same every time");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;
            Soundscapes keeps; keeps.setNonRealtime (true); { Buffer b (2, 512); b.clear(); run (keeps, b, note (50, 0, 0.01)); }
            auto play = [&] (int world, std::initializer_list<std::pair<const char*, float>> values, double until, double seconds)
            {
                Soundscapes d; d.setNonRealtime (true); set (d, "world", (float) world); for (auto& [id, v] : values) set (d, id, v);
                juce::MidiBuffer m; for (int n : { 50, 57, 65 }) { m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0); m.addEvent (juce::MidiMessage::noteOff (1, n), (int) (until * kRate)); }
                Buffer b (2, (int) (seconds * kRate)); b.clear(); run (d, b, m); return b;
            };
            for (int w = 0; w < Soundscapes::kWorlds; ++w)
            {
                const auto name = juce::String (Soundscapes::worlds()[(size_t) w].name) + (recorded ? "" : ", calculated");
                const auto loud = play (w, { { "int", 100 }, { "mot", 100 }, { "a", 50 }, { "r", 200 } }, 4.0, 22.0);
                expect (rms (loud, 1.0, 4.0) > 0.02f && loud.getMagnitude (0, loud.getNumSamples()) <= 1.0f, name + " " + juce::String (db (rms (loud, 1.0, 4.0)), 1) + " dB");
                expect (rms (loud, 21.0, 22.0) < 0.002f, name + " ends: " + juce::String (db (rms (loud, 21.0, 22.0)), 1) + " dB");
                for (int c = 0; c < 2; ++c) { double middle = 0; for (int i = 0; i < loud.getNumSamples(); ++i) middle += loud.getSample (c, i); expect (std::abs (middle / loud.getNumSamples()) < 0.002, name + " stands still in the middle"); }
            }
            if (recorded)
            {
                for (int k = 0; k < Soundscapes::numLayers; ++k)
                {
                    Soundscapes d; d.setNonRealtime (true); set (d, "world", 6); set (d, "int", 80); set (d, "mot", 90); set (d, "a", 50);
                    for (int o = 0; o < Soundscapes::numLayers; ++o) set (d, Soundscapes::kLayerIds[o], o == k ? 100.0f : 0.0f);
                    Buffer b (2, (int) (12 * kRate)); b.clear(); run (d, b, note (50, 0, 11.5));
                    const float level = db (rms (b, 0.5, 11.5));
                    expect (level > -50.0f && level < -12.0f, juce::String (Soundscapes::kLayerNames[k]) + " alone " + juce::String (level, 1) + " dB");
                }
                const auto once = play (3, { { "mot", 100 } }, 6, 7), again = play (3, { { "mot", 100 } }, 6, 7);
                float apart = 0; for (int i = 0; i < once.getNumSamples(); ++i) apart = juce::jmax (apart, std::abs (once.getSample (0, i) - again.getSample (0, i)));
                expect (apart < 1.0e-6f, "the same twice");
                // A gap between two equal chords is not heard.
                Soundscapes d; d.setNonRealtime (true); for (int o = 1; o < Soundscapes::numLayers; ++o) set (d, Soundscapes::kLayerIds[o], 0); set (d, "mot", 0); set (d, "a", 50);
                auto m = note (50, 0, 3.0); m.addEvents (note (50, 3.12, 6.0), 0, -1, 0); Buffer b (2, (int) (6 * kRate)); b.clear(); run (d, b, m);
                expect (db (rms (b, 3.05, 3.3)) > db (rms (b, 2.5, 3.0)) - 5.0f, "joined chords");
            }
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Soundscapes: the octave you play in changes the scene, unless Range says otherwise");
        for (bool recorded : { true, false })
        {
            if (recorded && ! RecordingLibrary::installed()) continue;   // CI has none
            if (! recorded) RecordingLibrary::otherFolder = folder;   // nothing there: calculated drums and voices, which gain less
            // How much of the sound is above about 1 kHz.
            auto bright = [&] (int note0, float range)
            {
                Soundscapes d; d.setNonRealtime (true); set (d, "range", range); set (d, "int", 60); set (d, "nat", 0);
                juce::MidiBuffer m; for (int n : { 0, 7, 15 }) m.addEvent (juce::MidiMessage::noteOn (1, juce::jlimit (0, 127, note0 + n), 0.8f), 0);
                Buffer b (2, (int) (8 * kRate)); b.clear(); run (d, b, m);
                double low = 0, high = 0; float z = 0; const float a = 1.0f - std::exp (-6.2832f * 1000.0f / (float) kRate);
                for (int i = (int) (2 * kRate); i < b.getNumSamples(); ++i) { const float x = b.getSample (0, i); z += a * (x - z); low += z * z; high += (x - z) * (x - z); }
                expect (low + high > 1.0e-3, "it sounds from note " + juce::String (note0));
                return 10.0 * std::log10 ((high + 1.0e-12) / (low + 1.0e-12));
            };
            const double deep = bright (0, 0), middle = bright (60, 0), high = bright (84, 0);
            expect (recorded ? deep < middle - 1.0 && middle < high - 3.0 : deep < high, "C-1 " + juce::String (deep, 1) + ", C3 " + juce::String (middle, 1) + ", C6 " + juce::String (high, 1) + " dB");
            logMessage ("treble against bass: C-1 " + juce::String (deep, 1) + ", C3 " + juce::String (middle, 1) + ", C6 " + juce::String (high, 1) + " dB");
            const double low = bright (24, 1), top = bright (84, 1);
            if (recorded) expect (std::abs (low - top) < 0.7 * std::abs (bright (24, 0) - high), "Whole World: " + juce::String (low, 1) + " to " + juce::String (top, 1) + " dB");
            logMessage ("Whole World: C1 " + juce::String (low, 1) + ", C6 " + juce::String (top, 1) + " dB");

            // C-1 is a place of its own below C0: no harp there. Without the recordings there is none anywhere.
            auto harpAt = [&] (int key)
            {
                Soundscapes d; d.setNonRealtime (true); set (d, "mot", 90);
                for (int o = 0; o < Soundscapes::numLayers; ++o) set (d, Soundscapes::kLayerIds[o], o == Soundscapes::harp ? 100.0f : 0.0f);
                Buffer b (2, (int) (6 * kRate)); b.clear(); run (d, b, note (key, 0, 6)); return b.getMagnitude (0, b.getNumSamples());
            };
            const float under = harpAt (4), above = harpAt (16);
            if (recorded) expect (above > 0.003f && under < 0.02f * above, "harp at C-1 " + juce::String (under, 5) + ", at C0 " + juce::String (above, 5));
            expect (Soundscapes::zoneOf (11) == -4 && Soundscapes::zoneOf (12) == -3 && Soundscapes::zoneOf (0) == -4 && Soundscapes::zoneOf (127) == 3);

            RecordingLibrary::otherFolder = juce::File();

            // A song from 0.7.0 has no Range and keeps its sound; a new one has it.
            Soundscapes d; auto xml = d.getSettings();
            auto range = [&] { return d.findParameter ("range")->getValue(); };
            expect (range() < 0.5f, "a new one follows the keys");
            juce::MemoryBlock state;
            juce::AudioProcessor::copyXmlToBinary (*xml, state); d.setStateInformation (state.getData(), (int) state.getSize());
            expect (range() < 0.5f, "and still does when it is opened again");
            xml->removeAttribute ("p_range"); state.reset();
            juce::AudioProcessor::copyXmlToBinary (*xml, state); d.setStateInformation (state.getData(), (int) state.getSize());
            expect (range() > 0.5f, "an older song");
        }

        beginTest ("Celtic: ornaments, drone and mist, and one note at a time");
        {
            auto play = [&] (std::initializer_list<std::pair<const char*, float>> values, double until, double seconds)
            {
                Celtic d; d.setNonRealtime (true); set (d, "room", 0); for (auto& [id, v] : values) set (d, id, v);
                Buffer b (2, (int) (48000 * seconds)); b.clear(); run (d, b, note (74, 0.0, until)); return b;
            };
            const auto pipe = (float) Celtic::pipes;
            const auto plain = play ({ { "kind", pipe } }, 1.0, 1.0), cut = play ({ { "kind", pipe }, { "orn", 1 } }, 1.0, 1.0);
            auto apart = [] (const Buffer& a, const Buffer& b, double from, double to) { float most = 0; for (int i = (int) (from * 48000); i < (int) (to * 48000); ++i) most = juce::jmax (most, std::abs (a.getSample (0, i) - b.getSample (0, i))); return most; };
            expect (apart (plain, cut, 0.0, 0.04) > 0.02f, "a cut begins with another note");
            const auto droned = play ({ { "kind", 0 }, { "drone", 100 } }, 2.0, 6.0), misty = play ({ { "kind", 0 }, { "mist", 100 } }, 2.0, 12.0), bare = play ({ { "kind", 0 } }, 2.0, 6.0);
            expect (rms (droned, 1.5, 2.0) > rms (bare, 1.5, 2.0) + 0.02f, "a drone"); expect (rms (droned, 5.5, 6.0) < 0.002f, "that ends with the notes");
            expect (rms (misty, 1.5, 2.0) > rms (bare, 1.5, 2.0) + 0.005f, "mist"); expect (rms (misty, 11.0, 12.0) < 0.002f, "that clears");

            // Two overlapping notes: only the last one is left, unless it is switched off.
            auto pair = [&] (float mono)
            {
                Celtic d; d.setNonRealtime (true); set (d, "room", 0); set (d, "kind", pipe); set (d, "mono", mono); set (d, "r", 30);
                Buffer b (2, 48000); b.clear(); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0); m.addEvent (juce::MidiMessage::noteOn (1, 69, 0.8f), 12000); run (d, b, m); return b;
            };
            expect (rms (pair (0), 0.5, 0.9) > 1.2f * rms (pair (1), 0.5, 0.9), "one at a time");
        }

        beginTest ("Drums without the recordings: the calculated kits play");
        {
            RecordingLibrary::otherFolder = folder;
            Drums d;
            Buffer b (2, 24000); b.clear();
            run (d, b, note (38, 0.0, 0.01));
            expect (b.getMagnitude (0, 24000) > 0.05f);
            RecordingLibrary::otherFolder = juce::File();
        }

        beginTest ("Drums: a pad plays its own sound, keeps it when saved, and gives it back");
        {
            Drums d;
            set (d, "room", 0); set (d, "drive", 0);
            expect (d.setMediaFile (sound, Drums::snare));
            Buffer b (2, 24000); b.clear();
            run (d, b, note (38, 0.0, 0.01));
            expectWithinAbsoluteError (pitchOf (b, 0.1, 0.4), 440.0, 1.0);

            juce::MemoryBlock state;
            d.getStateInformation (state);
            Drums again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (again.getMediaFile (Drums::snare) == sound && ! again.isMissing (Drums::snare));
            expect (again.getMediaFile (Drums::kick) == juce::File());
            expect (d.setMediaFile ({}, Drums::snare) && d.getMediaFile (Drums::snare) == juce::File());
        }

        beginTest ("a click on a key or pad plays it");
        {
            Synth s; Drums d;
            d.setNonRealtime (true);
            for (auto [device, n] : { std::pair<Device*, int> { &s, 60 }, { &d, 38 } })
            {
                device->setRateAndBufferSizeDetails (kRate, 512);
                device->prepareToPlay (kRate, 512);
                device->audition (n, 0.8f);
                Buffer b (2, 512); float peak = 0;
                for (int i = 0; i < 10; ++i) { b.clear(); juce::MidiBuffer none; device->processBlock (b, none); peak = juce::jmax (peak, b.getMagnitude (0, 512)); }
                expect (peak > 0.02f, juce::String (device->info.name) + " " + juce::String (peak));
            }
        }

        beginTest ("Guitar Amp: the amps are about as loud, distort in order, and the gate silences hiss");
        {
            // Palm-muted low E, half a second each.
            Buffer riff (2, 48000 * 2);
            for (int i = 0; i < riff.getNumSamples(); ++i)
            {
                const double t = std::fmod (i / kRate, 0.5); double x = 0;
                for (int h = 1; h <= 12; ++h) x += std::sin (juce::MathConstants<double>::twoPi * 82.41 * h * t) / h * std::exp (-t * (3.0 + h));
                riff.setSample (0, i, 0.25f * (float) x); riff.setSample (1, i, 0.25f * (float) x);
            }
            float quietest = 100, loudest = -100;
            for (int m = 0; m < 6; ++m)
            {
                Amp a;
                set (a, "model", (float) m);
                if (m == 5) set (a, "cab", 3);
                auto b = riff;
                run (a, b);
                const float level = db (rms (b, 0.5, 2.0));
                if (logKits) logMessage ("amp " + juce::String (m) + ": " + juce::String (level, 1) + " dB, peak " + juce::String (db (b.getMagnitude (0, b.getNumSamples())), 1));
                quietest = juce::jmin (quietest, level); loudest = juce::jmax (loudest, level);
                expect (b.getMagnitude (0, b.getNumSamples()) < 1.0f, "does not go into the red");
            }
            expect (loudest - quietest < 4.0f, juce::String (quietest, 1) + " to " + juce::String (loudest, 1) + " dB");

            Amp metal;
            set (metal, "model", 4); set (metal, "gain", 8);
            auto hiss = noise (0.0005f, 1.0), gated = hiss;
            run (metal, hiss);
            set (metal, "gon", 1);
            run (metal, gated);
            expect (rms (gated, 0.6, 1.0) < 0.01f * rms (hiss, 0.6, 1.0), juce::String (db (rms (hiss, 0.6, 1.0)), 1) + " to " + juce::String (db (rms (gated, 0.6, 1.0)), 1));
            auto played = riff;
            run (metal, played);
            expect (rms (played, 0.5, 2.0) > 0.03f, "but not the riff");
        }

        beginTest ("Guitar Amp: your own cabinet is used, saved and reloaded");
        {
            Amp a;
            set (a, "cab", 4);
            expect (! a.setMediaFile (folder.getChildFile ("no.wav")) && ! a.hasOwnCab());
            expect (a.setMediaFile (sound) && a.hasOwnCab());
            juce::MemoryBlock state;
            a.getStateInformation (state);
            Amp again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (again.hasOwnCab() && again.getMediaFile() == sound);
        }

        beginTest ("Guitar Amp: captures play at any rate, in time, at a sensible level, and are saved");
        {
            Amp a;
            set (a, "model", (float) Amp::kCapture); set (a, "cab", (float) Amp::noCab); set (a, "vol", -6);
            const auto broken = folder.getChildFile ("broken.nam"); broken.replaceWithText ("{ \"version\": \"0.5.4\", \"architecture\": \"Nothing\" }");
            expect (! a.setMediaFile (broken, Amp::captureSlot) && ! a.hasCapture() && a.captureError.isNotEmpty());
            expect (! a.setMediaFile (sound, Amp::captureSlot) && ! a.setMediaFile (folder.getChildFile ("no.nam"), Amp::captureSlot));

            const juce::File examples (AERION_NAM_EXAMPLES);
            for (auto* name : { "wavenet_a1_standard.nam", "A2.nam", "lstm.nam", "my_model.nam" })
            {
                const auto file = examples.getChildFile (name);
                expect (a.setMediaFile (file, Amp::captureSlot) && a.hasCapture(), juce::String (name) + ": " + a.captureError);
                expect (a.getMediaFile (Amp::captureSlot) == file && a.getMediaFile (Amp::cabSlot) == juce::File());

                // The same riff at three rates: alike, once the reported delay is taken away.
                auto played = [&] (double rate)
                {
                    Buffer b (2, (int) (1.5 * rate));
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        const double t = i / rate, beat = std::fmod (t, 0.25);
                        const float x = 0.2f * (float) (std::exp (-6 * beat) * std::min (1.0, beat * 200) * (std::sin (juce::MathConstants<double>::twoPi * 110 * t) + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 331 * t)));
                        b.setSample (0, i, x); b.setSample (1, i, x);
                    }
                    const auto start = juce::Time::getMillisecondCounterHiRes();
                    run (a, b, {}, 128, nullptr, rate);
                    if (logKits) logMessage (juce::String (name) + " at " + juce::String (rate) + ": " + juce::String ((juce::Time::getMillisecondCounterHiRes() - start) / 15.0, 1) + " % of one core, level "
                                             + juce::String (db (b.getRMSLevel (0, (int) (0.2 * rate), (int) rate)), 1) + " dB, delay " + juce::String (a.getLatencySamples()));
                    return b;
                };
                const auto base = played (48000); const int late = a.getLatencySamples();
                const float level = base.getRMSLevel (0, 9600, 48000);
                expect (std::isfinite (level) && level < 2.0f, name);
                if (juce::String (name) == "lstm.nam") continue;   // a model with random weights, only here to be loaded
                for (double rate : { 44100.0, 96000.0 })
                {
                    const auto other = played (rate); const double lag = a.getLatencySamples();
                    double both = 0, one = 0, two = 0;
                    for (int i = 9600; i < 57600; ++i)
                    {
                        const double at = i * rate / 48000 + lag; const int k = (int) at; const double f = at - k;
                        const double x = base.getSample (0, i + late), y = other.getSample (0, k) * (1 - f) + other.getSample (0, k + 1) * f;
                        both += x * y; one += x * x; two += y * y;
                    }
                    expect (both / std::sqrt (one * two + 1.0e-20) > 0.97, juce::String (name) + " at " + juce::String (rate) + " alike: " + juce::String (both / std::sqrt (one * two + 1.0e-20), 4));
                }
            }

            juce::MemoryBlock state;
            a.getStateInformation (state);
            Amp again;
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (again.hasCapture() && again.getMediaFile (Amp::captureSlot) == a.getMediaFile (Amp::captureSlot));

            const auto moved = folder.getChildFile ("moved.nam"); expect (examples.getChildFile ("A2.nam").copyFileTo (moved) && a.setMediaFile (moved, Amp::captureSlot));
            a.getStateInformation (state); moved.deleteFile();
            again.setStateInformation (state.getData(), (int) state.getSize());
            expect (! again.hasCapture() && again.getMediaFile (Amp::captureSlot) == moved, "missing, and says which");
            auto still = sine (110, 0.2f, 0.5); run (again, still);
            expect (std::isfinite (still.getMagnitude (0, still.getNumSamples())));
        }

        beginTest ("Tuner: within a cent from a 5-string bass to the high E");
        for (int n : { 23, 26, 28, 33, 35, 38, 40, 45, 50, 55, 59, 64, 76 })
            for (double off : { -20.0, 0.0, 7.0 })
            {
                const double hz = 440.0 * std::pow (2.0, (n - 69 + off / 100.0) / 12.0);
                std::vector<float> x ((size_t) Device::kScopeSize);
                for (size_t i = 0; i < x.size(); ++i)   // a weak fundamental, as from a small pickup
                    x[i] = 0.1f * (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / kRate) + std::sin (2 * juce::MathConstants<double>::twoPi * hz * (double) i / kRate + 1.0)
                                           + 0.5 * std::sin (3 * juce::MathConstants<double>::twoPi * hz * (double) i / kRate + 2.0));
                const float found = Tuner::findPitch (x.data(), (int) x.size(), kRate);
                expect (found > 0 && std::abs (1200.0 * std::log2 (found / hz)) < 1.0, "note " + juce::String (n) + " " + juce::String (hz, 2) + " Hz, heard " + juce::String (found, 2));
            }
        expectEquals (Tuner::findPitch (std::vector<float> (4096, 0.0f).data(), 4096, kRate), 0.0f);

        beginTest ("every plugin and control is explained, in its window and in the manual");
        {
            const juce::TemporaryFile temp (".html");
            expect (UserManual::install (temp.getFile()));
            const auto manual = temp.getFile().loadFileAsString();
            auto inManual = [&] (const juce::String& s) { return manual.contains (s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;")); };
            for (auto& info : all())
            {
                auto& help = helpFor (info.id);
                expect (help.what != nullptr && ! help.steps.empty(), juce::String (info.name) + " has a help page");
                if (help.what == nullptr) continue;
                expect (manual.contains ("id=\"plugin-" + juce::String (info.id) + "\"") && inManual (help.what), juce::String (info.name) + " is in the manual");
                auto d = create (info.id);
                for (auto* p : d->getParameters())
                {
                    auto* r = dynamic_cast<juce::RangedAudioParameter*> (p);
                    const auto text = helpFor (info.id, r->paramID);
                    expect (text.isNotEmpty(), juce::String (info.name) + ": " + r->getName (64) + " (" + r->paramID + ") is not explained");
                    expect (inManual (text), juce::String (info.name) + ": " + r->getName (64) + " is out of date in the manual (AerionBench --devices --manual)");
                }
            }
        }

        beginTest ("in a project: listed, added, saved, reopened, and collected with their sounds");
        {
            AudioEngineManager engine;
            engine.createNewProject();
            auto& list = engine.getEngine().getPluginManager().knownPluginList;
            int listed = 0;
            for (auto& d : list.getTypes()) listed += isDevice (d) ? 1 : 0;
            expectEquals (listed, (int) all().size());

            auto add = [&] (tracktion::Track* t, const char* id) -> Device*
            {
                for (auto& i : all())
                    if (juce::String (i.id) == id)
                    {
                        auto p = engine.addPluginToTrack (t, describe (i));
                        expect (p != nullptr && AudioEngineManager::isInsertDevice (p.get()), id);
                        auto* e = dynamic_cast<tracktion::ExternalPlugin*> (p.get());
                        return e != nullptr ? dynamic_cast<Device*> (e->getAudioPluginInstance()) : nullptr;
                    }
                return nullptr;
            };
            {
                // From the Browser, with a preset: its name stays with the drag.
                auto* t = engine.addMidiTrack();
                const AudioEngineManager::PluginChoice choice { describe (Synth::describeDevice()), create ("synth")->getPresets()[1].name };
                const auto dropped = engine.findDevice (choice.toDragText());
                expect (dropped.has_value() && dropped->preset == choice.preset);
                if (dropped)
                {
                    auto p = engine.addPluginToTrack (t, *dropped);
                    auto* e = dynamic_cast<tracktion::ExternalPlugin*> (p.get());
                    expect (e != nullptr && e->getAudioPluginInstance()->getProgramName (e->getAudioPluginInstance()->getCurrentProgram()) == choice.preset);
                }
                expect (! engine.findDevice ("AUDIOFILE:x").has_value() && ! engine.findDevice ("PLUGIN:nothing").has_value());
                engine.deleteTrack (t);
            }

            auto* track = engine.addMidiTrack();
            for (auto& i : all())
                expect (add (track, i.id) != nullptr, juce::String (i.name) + " loads");

            auto devices = [&] (tracktion::Track* t)
            {
                std::map<juce::String, Device*> m;
                for (auto* p : AudioEngineManager::getInsertDevices (t))
                    if (auto* e = dynamic_cast<tracktion::ExternalPlugin*> (p))
                        if (auto* d = dynamic_cast<Device*> (e->getAudioPluginInstance())) m[d->info.id] = d;
                return m;
            };
            auto now = devices (track);
            expectEquals ((int) now.size(), (int) all().size());
            set (*now["compressor"], "thr", -33); set (*now["synth"], "cut", 1234);
            now["reverb"]->setCurrentProgram (2);
            expect (now["sampler"]->setMediaFile (sound));
            const auto hit = folder.getChildFile ("hit.wav");
            expect (sound.copyFileTo (hit) && now["drums"]->setMediaFile (hit, Drums::crash));

            for (int i = 0; i < 8; ++i)   // more than Tracktion allows on a master by itself
                expect (add (engine.getEdit().getMasterTrack(), "eq") != nullptr);
            expectEquals ((int) AudioEngineManager::getInsertDevices (engine.getEdit().getMasterTrack()).size(), 8);

            // The sidechain is offered to the plugins that have one.
            auto* other = engine.addAudioTrack();
            for (auto* p : AudioEngineManager::getInsertDevices (track))
                if (p->getName() == "Compressor")
                {
                    expect (p->canSidechain(), "sidechain input");
                    engine.setPluginSidechainSource (*p, other);
                    expect (p->getSidechainSourceID() == other->itemID);
                }

            const auto project = folder.getChildFile ("Song.aerion");
            engine.collectAndSave (project);
            const auto media = folder.getChildFile ("Song Files");
            expect (media.getChildFile ("tone.wav").existsAsFile(), "the sampler's sound is collected");
            expect (media.getChildFile ("hit.wav").existsAsFile(), "and a drum pad's");

            engine.loadProject (project);
            auto back = devices (engine.getAudioTracks()[0]);
            expectEquals ((int) back.size(), (int) all().size());
            if (back.size() == all().size())
            {
                auto value = [] (Device* d, const char* id) { auto* p = d->findParameter (id); return p->convertFrom0to1 (p->getValue()); };
                expectWithinAbsoluteError (value (back["compressor"], "thr"), -33.0f, 0.1f);
                expectWithinAbsoluteError (value (back["synth"], "cut"), 1234.0f, 5.0f);
                expectWithinAbsoluteError (value (back["reverb"], "decay"), 1.6f, 0.02f);
                expectEquals (back["reverb"]->getCurrentProgram(), 2);
                expect (back["sampler"]->getMediaFile() == media.getChildFile ("tone.wav"), back["sampler"]->getMediaFile().getFullPathName());
                expect (back["drums"]->getMediaFile (Drums::crash) == media.getChildFile ("hit.wav"), back["drums"]->getMediaFile (Drums::crash).getFullPathName());
            }
        }
        folder.deleteRecursively();

        beginTest ("Ivorygrave: every key, repeated notes, three pedals");
        {
            using Buffer = juce::AudioBuffer<float>;
            struct Event { double at; juce::MidiMessage m; };
            auto render = [] (Device& d, double seconds, std::vector<Event> events)
            {
                constexpr int kBlock = 480;
                d.setNonRealtime (true); d.setRateAndBufferSizeDetails (kRate, kBlock); d.prepareToPlay (kRate, kBlock);
                Buffer all (2, (int) (seconds * kRate) / kBlock * kBlock); all.clear();
                for (int at = 0; at < all.getNumSamples(); at += kBlock)
                {
                    juce::MidiBuffer midi;
                    for (auto& e : events) if (const int i = juce::roundToInt (e.at * kRate) - at; i >= 0 && i < kBlock) midi.addEvent (e.m, i);
                    Buffer part (all.getArrayOfWritePointers(), 2, at, kBlock); d.processBlock (part, midi);
                }
                return all;
            };
            auto on = [] (int n, float v) { return juce::MidiMessage::noteOn (1, n, v); };
            auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
            auto pedal = [] (int which, int value) { return juce::MidiMessage::controllerEvent (1, which, value); };
            auto level = [] (const Buffer& b, double from, double to) { return gainToDb (b.getRMSLevel (0, (int) (from * kRate), (int) ((to - from) * kRate))); };
            auto dry = [] (Device& d, int kind) { set (d, "kind", (float) kind); set (d, "room", 0); set (d, "mech", 0); set (d, "reso", 0); };

            // Recordings without a piano among them, as an older Aerion has them: calculated strings, not silence.
            {
                const auto old = juce::File::createTempFile ({});
                old.createDirectory(); old.getChildFile ("sounds.json").replaceWithText ("{}");
                RecordingLibrary::otherFolder = old;
                for (int kind : { Ivorygrave::grand, Ivorygrave::upright })
                {
                    Ivorygrave d; dry (d, kind);
                    const float loud = level (render (d, 0.6, { { 0.0, on (60, 0.7f) } }), 0.0, 0.4);
                    expect (loud > -50.0f, "no piano recordings: " + juce::String (loud, 1) + " dB");
                }
                RecordingLibrary::otherFolder = juce::File();
                old.deleteRecursively();
            }

            // No preset leaps out when stepping through them.
            {
                float least = 100, most = -100;
                for (int i = 0; i < Ivorygrave().getNumPrograms(); ++i)
                {
                    Ivorygrave d; d.setCurrentProgram (i);
                    const float loud = level (render (d, 2.0, { { 0.0, on (45, 0.7f) }, { 0.0, on (57, 0.7f) }, { 0.5, on (60, 0.7f) }, { 1.0, on (64, 0.7f) }, { 1.5, on (69, 0.7f) } }), 0.0, 2.0);
                    least = juce::jmin (least, loud); most = juce::jmax (most, loud);
                }
                expect (most - least < 9.0f, "presets from " + juce::String (least, 1) + " to " + juce::String (most, 1) + " dB");
            }

            for (int kind : { Ivorygrave::grand, Ivorygrave::upright, Ivorygrave::electric })
            {
                const juce::String name = "piano " + juce::String (kind) + " ";
                float least = 100, most = -100;
                for (int note = Ivorygrave::kLowest; note <= Ivorygrave::kHighest; note += 3)
                {
                    Ivorygrave d; dry (d, kind);
                    const auto b = render (d, 0.6, { { 0.0, on (note, 0.7f) } });
                    const float loud = level (b, 0.0, 0.4); least = juce::jmin (least, loud); most = juce::jmax (most, loud);
                    expect (loud > -50.0f && b.getMagnitude (0, b.getNumSamples()) < 1.0f, name + juce::String (note) + ": " + juce::String (loud, 1) + " dB");
                }
                expect (most - least < 18.0f, name + "is uneven: " + juce::String (least, 1) + " to " + juce::String (most, 1) + " dB");

                // In tune, and in the right octave: nothing sounds below the note.
                for (int note = 45; note <= 93; note += 4)
                {
                    Ivorygrave d; dry (d, kind);
                    const auto b = render (d, 1.1, { { 0.0, on (note, 0.6f) } });
                    const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                    auto power = [&] (double f)
                    {
                        const int from = (int) (0.1 * kRate), n = (int) (0.9 * kRate);
                        const double w = juce::MathConstants<double>::twoPi * f / kRate, k = 2.0 * std::cos (w);
                        double a = 0, z = 0;
                        for (int i = 0; i < n; ++i) { const double x = b.getSample (0, from + i) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) + k * a - z; z = a; a = x; }
                        return 10.0 * std::log10 (a * a + z * z - k * a * z + 1.0e-12);
                    };
                    int cents = 0; double best = -1000, below = -1000;
                    for (int c = -60; c <= 60; c += 3)
                    {
                        if (const double p = power (hz * std::pow (2.0, c / 1200.0)); p > best) { best = p; cents = c; }
                        below = juce::jmax (below, power (0.5 * hz * std::pow (2.0, c / 1200.0)));
                    }
                    expect (std::abs (cents) <= 18 && below < best - 15.0, name + juce::String (note) + " is " + juce::String (cents) + " cents off, " + juce::String (below - best, 1) + " dB an octave below");
                }

                // Harder is louder, at every step.
                float before = -200;
                for (float v : { 0.1f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f })
                {
                    Ivorygrave d; dry (d, kind);
                    const float now = level (render (d, 0.5, { { 0.0, on (60, v) } }), 0.0, 0.4);
                    expect (now > before + 0.5f, name + "velocity " + juce::String (v) + ": " + juce::String (now, 1) + " after " + juce::String (before, 1)); before = now;
                }

                // Let go, half pedal, pedal; the middle pedal keeps what was held.
                auto after = [&] (std::vector<Event> first) { Ivorygrave d; dry (d, kind); first.push_back ({ 0.1, on (48, 0.8f) }); first.push_back ({ 0.5, off (48) }); return level (render (d, 1.6, first), 1.3, 1.6); };
                const float let = after ({}), half = after ({ { 0.0, pedal (64, 52) } }), full = after ({ { 0.0, pedal (64, 127) } }), middle = after ({ { 0.3, pedal (66, 127) } });
                expect (full > let + 20.0f && half > let + 3.0f && half < full - 1.0f, name + "pedal: " + juce::String (let, 1) + ", " + juce::String (half, 1) + ", " + juce::String (full, 1));
                expectWithinAbsoluteError (middle, full, 1.5f, name + "middle pedal");
                expect (after ({ { 0.0, pedal (64, 127) }, { 0.7, pedal (64, 0) } }) < let + 6.0f, name + "pedal up ends the note");

                // The same note again under the pedal does not cut the first one off with a click.
                {
                    Ivorygrave d; dry (d, kind);
                    std::vector<Event> many { { 0.0, pedal (64, 127) } };
                    for (int i = 0; i < 12; ++i) { many.push_back ({ 0.1 + i * 0.1, on (60, 0.8f) }); many.push_back ({ 0.16 + i * 0.1, off (60) }); }
                    const auto b = render (d, 1.6, many);
                    expect (b.getMagnitude (0, b.getNumSamples()) < 1.0f && level (b, 1.2, 1.5) > -45.0f, name + "repeated");
                }
                // Far more notes than it has voices.
                {
                    Ivorygrave d; dry (d, kind);
                    std::vector<Event> many { { 0.0, pedal (64, 127) } };
                    for (int i = 0; i < 200; ++i) many.push_back ({ 0.01 * i, on (21 + (i * 7) % 88, 0.6f) });
                    const auto b = render (d, 2.4, many); bool good = true;
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) good = good && std::isfinite (b.getSample (c, i)) && std::abs (b.getSample (c, i)) <= 1.01f;
                    expect (good, name + "200 notes");
                }
            }
        }

        beginTest ("Beats & Riffs: every pattern can be played");
        {
            expect (Riffs::mistakes().isEmpty(), Riffs::mistakes().joinIntoString ("\n"));
            std::set<juce::String> names; std::map<juce::String, int> count;
            for (auto& r : Riffs::all())
            {
                ++count[r.instrument];
                expect (names.insert (r.instrument + r.title()).second, r.title() + " is there twice");
                expect (r.notes.size() >= 4 && create (r.instrument) != nullptr, r.title());
                expect (r.name == juce::File::createLegalFileName (r.name) && r.style == juce::File::createLegalFileName (r.style), r.title());
                for (int root = r.root < 0 ? 11 : 0; root < 12; ++root)
                    for (auto& n : r.inKey (root).notes)
                    {
                        if (! (n.beat >= 0 && n.beat < r.beats() && n.beat + n.length <= r.beats() + 0.26 && n.velocity > 0 && n.velocity <= 1)) expect (false, r.title() + " at " + juce::String (n.beat));
                        if (r.instrument == "drums" ? Drums::pieceFor (n.note) < 0 : r.instrument == "bass" ? n.note < 28 || n.note > 67 : r.instrument == "guitar" ? n.note < 38 || n.note > 88 : r.instrument == "piano" ? n.note < 21 || n.note > 108 : n.note < 20 || n.note > 100) expect (false, r.title() + " note " + juce::String (n.note));
                    }
                auto d = create (r.instrument); const auto preset = Riffs::presetFor (r.instrument, r.style); bool found = preset == "Init";
                for (int i = 0; i < d->getNumPrograms(); ++i) found = found || d->getProgramName (i) == preset;
                expect (found, "no preset " + preset);
            }
            expect (count["drums"] >= 100 && count["bass"] >= 25 && count["guitar"] >= 25 && count["synth"] >= 25 && count["celtic"] >= 20 && count["soundscape"] >= 16 && count["piano"] >= 20, "enough of them");
        }

        beginTest ("Beats & Riffs: listening, and adding to a track");
        {
            Drums d; set (d, "kit", (float) Drums::electronic); d.setRateAndBufferSizeDetails (kRate, 512); d.prepareToPlay (kRate, 512);
            auto loop = std::make_shared<Device::Loop>(); loop->beats = 1; loop->bpm = 120;
            loop->events = { { 0, 36, 0.9f }, { 0.1, 36, 0.0f }, { 0.5, 38, 0.9f }, { 0.6, 38, 0.0f } };
            d.playLoop (loop);
            juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer none; float peak = 0;
            const int second = (int) (kRate / 512) + 1;   // two times round
            for (int i = 0; i < second; ++i) { d.processBlock (b, none); peak = juce::jmax (peak, b.getMagnitude (0, 512)); }
            expect (peak > 0.02f, "it sounds");
            expect (d.noteHits[36].load() >= 2 && d.noteHits[36].load() <= 3 && d.noteHits[38].load() == 2, "and goes round in time");
            d.playLoop (nullptr);
            const int before = d.noteHits[36].load() + d.noteHits[38].load();
            for (int i = 0; i < second; ++i) d.processBlock (b, none);
            expectEquals (d.noteHits[36].load() + d.noteHits[38].load(), before, "it stops");
            expect (d.loopBeat.load() < 0 && ! d.noteDown[36].load());

            const juce::TemporaryFile place; const auto folder = place.getFile().getSiblingFile (place.getFile().getFileNameWithoutExtension());
            const juce::ScopedValueSetter<juce::File> elsewhere (Riffs::otherFolder, folder);
            Riffs::writeLibrary();
            expectEquals (folder.findChildFiles (juce::File::findFiles, true, "*.mid").size(), (int) Riffs::all().size());

            AudioEngineManager engine;
            engine.createNewProject();
            const auto& riff = *std::find_if (Riffs::all().begin(), Riffs::all().end(), [] (auto& r) { return r.style == "Metalcore"; });
            const auto file = Riffs::fileFor (riff);
            expect (file.isAChildOf (folder) && Riffs::instrumentFor (file) == "drums");
            auto* clip = engine.importMidiFile (file, nullptr, 0.0);
            expect (clip != nullptr);
            if (clip != nullptr)
            {
                expectEquals (clip->getSequence().getNumNotes(), (int) riff.notes.size());
                auto* track = clip->getAudioTrack(); Device* drums = nullptr;
                for (auto* p : AudioEngineManager::getInsertDevices (track))
                    if (auto* e = dynamic_cast<tracktion::ExternalPlugin*> (p)) drums = dynamic_cast<Device*> (e->getAudioPluginInstance());
                expect (drums != nullptr && juce::String (drums->info.id) == "drums", "a new track gets the instrument");
                if (drums != nullptr)
                {
                    expectEquals (drums->getProgramName (drums->getCurrentProgram()), juce::String ("Metalcore"));
                    expect (Riffs::addToTrack != nullptr && Riffs::addToTrack (*drums, file) && Riffs::addToTrack (*drums, file));
                    auto clips = track->getClips();
                    expectEquals (clips.size(), 3);
                    double end = 0;
                    for (auto* c : clips) { expectWithinAbsoluteError (c->getPosition().getStart().inSeconds(), end, 0.01, "one after the other"); end = c->getPosition().getEnd().inSeconds(); }
                    engine.undo(); expectEquals (track->getClips().size(), 2, "one undo takes one away");
                }
            }
            Drums stranger; expect (! Riffs::addToTrack (stranger, file), "a plugin that is on no track");
            folder.deleteRecursively();
        }

        beginTest ("every drum can be clicked in the picture");
        {
            std::set<int> there; const auto map = Devices::Art::load ("kit-map.png");
            expect (map.isValid());
            for (int y = 0; y < map.getHeight(); ++y) for (int x = 0; x < map.getWidth(); ++x) there.insert (map.getPixelAt (x, y).getRed());
            for (int p : { Drums::kick, Drums::snare, Drums::closedHat, Drums::openHat, Drums::lowTom, Drums::midTom, Drums::highTom, Drums::crash, Drums::ride, Drums::rideBell, Drums::china,
                             Drums::kick2, Drums::sideSnare, Drums::floorTom, Drums::smallTom, Drums::crash2, Drums::stack, Drums::sizzleRide, Drums::sizzleCrash }) expect (there.count (40 + p) == 1, Drums::kNames[p]);
            expect (there.count (1 + Drums::snare) == 1 && there.count (1 + Drums::footHat) == 1);
            for (auto* f : { "kit-rock.jpg", "kit-metal.jpg", "amp.jpg", "bass.jpg", "knob.png", "mic.png" }) expect (Devices::Art::load (f).isValid(), f);
        }

        beginTest ("the instruments of Feywind are pictured, and play the notes they show");
        {
            using namespace FolkShapes;
            for (int k = Celtic::fiddle; k < Celtic::numKinds; ++k) expect (Devices::Art::load (FolkPicture::artFor (k)).isValid(), FolkPicture::artFor (k));
            auto at = [] (int kind, float x, float y, bool octave = false) { return FolkPicture::noteAt (kind, { x, y }, 2, octave); };
            for (int s = 0; s < 4; ++s) expectEquals (at (Celtic::fiddle, 600, Fiddle::stringY (s, 600)), Fiddle::kOpen[s], "an open string");
            expectEquals (at (Celtic::fiddle, Fiddle::stopX (7), Fiddle::stringY (2, Fiddle::stopX (7))), 76, "a fifth up the A string");
            expectEquals (at (Celtic::dulcimer, Dulcimer::fretX (7) - 5, Dulcimer::stringY (0)), 62, "the octave fret");
            for (auto* w : { &kTin, &kLow })
            {
                const int kind = w == &kTin ? Celtic::whistle : Celtic::lowWhistle;
                expectEquals (at (kind, w->hole[5], w->mid), w->lowest, "all holes shut"); expectEquals (at (kind, w->hole[2], w->mid), w->lowest + 5, "three shut: G");
                expectEquals (at (kind, w->hole[5], w->mid, true), w->lowest + 12, "an octave up"); expectEquals (at (kind, w->window + 60, w->mid), w->lowest + 11, "none shut");
            }
            expectEquals (at (Celtic::flute, Flute::cup[2], Flute::mid), 67, "G on the flute"); expectEquals (at (Celtic::flute, Flute::cup[7], Flute::mid), 60, "its lowest note");
            expectEquals (at (Celtic::pipes, Pipes::topX + (Pipes::endX - Pipes::topX) * Pipes::along[6], Pipes::topY + (Pipes::endY - Pipes::topY) * Pipes::along[6]), 67, "low G on the pipes");
            expectEquals (at (Celtic::zither, 420, Zither::stringY (0)), FolkPicture::zitherNote (0, 2)); expect (at (Celtic::zither, 420, 20) < 0, "beside it");
            for (int k = 0; k < 2; ++k) for (auto [r, piece] : { std::pair { 0.9f, 0 }, { 0.45f, 1 }, { 0.1f, 2 } }) expectEquals (Celtic::drumPiece (at (Celtic::drum, kDrums[k].x + r * kDrums[k].radius, kDrums[k].y)), 3 * k + piece, "the drum");
        }

        beginTest ("a plugin on a track does not get in the way of undo and redo");
        {
            AudioEngineManager engine;
            engine.createNewProject();
            auto& um = engine.getUndoManager();
            auto pump = [] { pumpMessages (700); };
            const int before = engine.getAudioTracks().size();
            auto* track = engine.addMidiTrack();
            engine.addPluginToTrack (track, describe (Synth::describeDevice()));
            engine.addPluginToTrack (track, describe (Devices::Reverb::describeDevice()));
            pump();
            const int plugins = track->pluginList.size();
            expect (! engine.getTrackPhase (track));
            engine.setTrackPhase (track, false);
            expectEquals (track->pluginList.size(), plugins, "reading a track's phase adds nothing to it");
            engine.setTrackPhase (track, true);
            expect (engine.getTrackPhase (track));
            int steps = 0;
            while (um.canUndo() && ++steps < 20)
            {
                engine.undo();
                for (auto* t : engine.getAudioTracks()) engine.getTrackPhase (t);   // as the Inspector does
                pump();
            }
            expectEquals (engine.getAudioTracks().size(), before, "undo reaches the track");
            expect (um.canRedo(), "and can be redone");
        }

        beginTest ("typing back what a knob shows leaves it where it is");
        for (auto& info : all())
        {
            auto d = create (info.id);
            for (auto* p : d->getParameters())
                for (float at : { 0.0f, 0.3f, 0.5f, 0.77f, 1.0f })
                {
                    p->setValue (at);
                    const auto shown = p->getText (p->getValue(), 64);
                    p->setValue (p->getValueForText (shown));
                    expectEquals (p->getText (p->getValue(), 64), shown, juce::String (info.name) + " " + p->getName (64));
                    if (dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr)
                        expect (shown.length() <= (shown.endsWith ("LUFS") ? 10 : 9), juce::String (info.name) + " " + p->getName (64) + " shows " + shown);   // "-12.5 dB", not "28.7522 %"
                }
        }
        {
            Sampler s;
            auto* root = s.findParameter ("root");
            auto typed = [&] (const char* t) { return juce::roundToInt (root->convertFrom0to1 (root->getValueForText (t))); };
            expectEquals (root->getText (root->getValue(), 64), juce::String ("C4"));
            expectEquals (typed ("C4"), 60);   expectEquals (typed ("f#3"), 54);  expectEquals (typed ("Bb2"), 46);
            expectEquals (typed ("C-1"), 0);   expectEquals (typed ("69"), 69);
        }

        beginTest ("Celtic: sweeping across the harp in the window plays its strings, each once");
        {
            auto d = create ("celtic"); d->setNonRealtime (true);   // waits for its recordings
            d->enableAllBuses(); d->setRateAndBufferSizeDetails (kRate, 512); d->prepareToPlay (kRate, 512);
            std::unique_ptr<juce::AudioProcessorEditor> e (d->createEditorIfNeeded());
            juce::Component* harp = nullptr;
            std::function<void (juce::Component&)> find = [&] (juce::Component& c) { if (c.getTitle() == "Instrument to play") harp = &c; for (auto* k : c.getChildren()) find (*k); };
            find (*e);
            expect (harp != nullptr);
            if (harp != nullptr)
            {
                auto at = [harp] (float x) { const juce::Point<float> p (x * (float) harp->getWidth(), 0.49f * (float) harp->getHeight()), from (0.0f, p.y);
                                             return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, harp, harp,
                                                                      juce::Time(), from, juce::Time(), 1, true); };
                juce::AudioBuffer<float> b (d->getTotalNumOutputChannels(), 512); float loudest = 0;
                auto run = [&] { juce::MidiBuffer none; b.clear(); d->processBlock (b, none); loudest = juce::jmax (loudest, b.getMagnitude (0, 512)); };
                harp->mouseDown (at (0.40f)); run();
                for (float x = 0.40f; x < 0.60f; x += 0.004f) { harp->mouseDrag (at (x)); run(); }
                harp->mouseUp (at (0.60f)); for (int i = 0; i < 20; ++i) run();
                int strings = 0, most = 0, held = 0;
                for (size_t n = 0; n < 128; ++n) { const int h = d->noteHits[n].load(); strings += h > 0; most = juce::jmax (most, h); held += d->noteDown[n].load(); }
                expect (strings >= 14 && most == 1 && held == 0 && loudest > 0.01f, juce::String (strings) + " strings, " + juce::String (most) + " times, " + juce::String (held) + " held, peak " + juce::String (loudest));
            }
        }

        beginTest ("editors open at a sensible size");
        for (auto& info : all())
        for (bool everything : { false, true })
        {
            auto d = create (info.id);
            d->showsEverything = everything;
            d->setRateAndBufferSizeDetails (kRate, 512);
            std::unique_ptr<juce::AudioProcessorEditor> e (d->createEditorIfNeeded());
            expect (e != nullptr && e->getWidth() >= 200 && e->getWidth() <= 1000 && e->getHeight() >= 120 && e->getHeight() <= 760,
                    juce::String (info.name) + " " + (e != nullptr ? e->getLocalBounds().toString() : juce::String()));
        }
    }

    struct Value { juce::String preset, id; float value; };
    static std::vector<Value> presetValues (const juce::String& device)
    {
        std::vector<Value> values;
        if (auto d = create (device))
            for (auto& p : d->getPresets())
                for (auto& [id, v] : p.values)
                    values.push_back ({ p.name, id, v });
        return values;
    }
};

static DeviceTests deviceTests;
