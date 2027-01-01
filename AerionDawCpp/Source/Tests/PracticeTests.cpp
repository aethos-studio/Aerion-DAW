// Practising with the Score: the speed trainer, scales, and playback at another speed, which must
// keep the pitch of notes and recordings. Played through Tracktion's hosted audio, without a sound card.

#include <JuceHeader.h>
#include "HostedAudio.h"
#include "../Score/SpeedTrainer.h"
#include "../Score/ScaleFinder.h"
#include "../AudioEngine.h"
#include "MessagePump.h"

namespace
{
    namespace te = tracktion;
    namespace S = Aerion::Score;
    constexpr double kRate = 48000.0;

    struct PracticeBehaviour final : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override              { return false; }
        bool keepPitchWhenSpeedChanges (te::Edit&) override      { return keep; }
        bool keep = false;
    };

    /** Writes down when notes reach a track's instrument, to the sample. */
    struct NoteProbe final : te::Plugin
    {
        NoteProbe (te::PluginCreationInfo info) : te::Plugin (info) {}
        ~NoteProbe() override                                    { notifyListenersOfDeletion(); }
        static const char* getPluginName()                       { return "Note Probe"; }
        static constexpr const char* xmlTypeName = "aerionNoteProbe";
        juce::String getName() const override                    { return getPluginName(); }
        juce::String getPluginType() override                    { return xmlTypeName; }
        juce::String getSelectableDescription() override         { return getName(); }
        bool takesMidiInput() override                           { return true; }
        bool takesAudioInput() override                          { return true; }
        bool isSynth() override                                  { return true; }
        void initialise (const te::PluginInitialisationInfo&) override   {}
        void deinitialise() override                             {}
        void applyToBuffer (const te::PluginRenderContext& c) override
        {
            if (c.bufferForMidiMessages != nullptr)
                for (auto& m : *c.bufferForMidiMessages)
                    if (m.isNoteOn()) { songTimes.push_back (c.editTime.getStart().inSeconds() + m.getTimeStamp()); times.push_back (samples / kRate + m.getTimeStamp()); outside = outside || m.getTimeStamp() * kRate >= c.bufferNumSamples; }
            samples += c.bufferNumSamples;
        }
        std::vector<double> times, songTimes;      // since the probe began, and where in the song
        double samples = 0.0;
        bool outside = false;
    };

    juce::File writeSine (double hz, double seconds)
    {
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionPractice", ".wav");
        juce::AudioBuffer<float> b (2, (int) (kRate * seconds));
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / kRate));
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), kRate, 2, 24, {}, 0));
        if (w != nullptr) { out.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
        return f;
    }

    double pitchOf (const juce::AudioBuffer<float>& b, double from, double to)   // by rising zero crossings
    {
        int first = -1, last = -1, count = 0;
        for (int i = (int) (from * kRate) + 1; i < (int) (to * kRate); ++i)
            if (b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f) { if (first < 0) first = i; else ++count; last = i; }
        return count > 0 ? count * kRate / (last - first) : 0.0;
    }

    /** When it gets loud after at least 60 ms of quiet, in seconds. */
    std::vector<double> onsetsIn (const juce::AudioBuffer<float>& b, float level)
    {
        std::vector<double> out;
        int quiet = (int) kRate;
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > level) { if (quiet > (int) (kRate * 0.06)) out.push_back (i / kRate); quiet = 0; }
            else ++quiet;
        return out;
    }
}

class PracticeTests final : public juce::UnitTest
{
public:
    PracticeTests() : juce::UnitTest ("Score practice", "Aerion") {}

    void runTest() override
    {
        beginTest ("the trainer gets faster each time round the loop and stops at its goal");
        {
            S::SpeedTrainer t;
            t.start ({ 60, 75, 10, 2 });
            juce::String speeds;
            for (int pass = 0; pass < 6; ++pass)
            {
                for (double at = 10.0; at < 14.0; at += 0.03) t.update (at, 10.0, 14.0);
                speeds << t.getSpeed() << " ";
            }
            expectEquals (speeds, juce::String ("60 60 70 70 75 75 "));
            expect (t.isAtGoal());
            t.start ({ 60, 100, 5, 1 });
            t.update (13.0, 10.0, 14.0);
            expect (! t.update (12.0, 10.0, 14.0), "a jump back by hand is not a time round");
            t.start ({ 120, 100, 15, 1 });
            expect (t.passed() && t.getSpeed() == 105 && t.passed() && t.getSpeed() == 100 && ! t.passed(), "downwards");
            t.start ({ 5, 900, 0, 0 });
            expect (t.getSpeed() == 25 && t.getPlan().to == 150 && t.getPlan().step == 1 && t.getPlan().every == 1, "limits");
        }

        beginTest ("scales are found from their notes");
        {
            auto best = [] (std::initializer_list<int> notes)
            {
                std::array<double, 12> w {};
                for (int n : notes) w[(size_t) (n % 12)] += 1.0;
                const auto found = S::findScales (w, *notes.begin() % 12, *(notes.end() - 1) % 12);
                if (found.empty()) return juce::String ("none");
                const auto& s = found.front().scale;
                return juce::String (s.root) + " " + S::namedScales()[(size_t) s.scale].name;
            };
            expectEquals (best ({ 60, 62, 64, 65, 67, 69, 71, 72 }), juce::String ("0 Major"));
            expectEquals (best ({ 57, 59, 60, 62, 64, 65, 67, 69 }), juce::String ("9 Minor"));
            expectEquals (best ({ 57, 60, 62, 64, 67, 69, 57 }), juce::String ("9 Minor Pentatonic"));
            expectEquals (best ({ 52, 55, 57, 58, 59, 62, 64 }), juce::String ("4 Blues"));
            expectEquals (best ({ 62, 64, 65, 67, 69, 71, 72, 74 }), juce::String ("2 Dorian"));
            expectEquals (best ({ 52, 53, 56, 57, 59, 60, 62, 64 }), juce::String ("4 Phrygian Dominant"));
            expect (S::findScales ({}).empty(), "nothing from nothing");
            const S::RootedScale s { 9, 10 };
            expect (S::RootedScale::fromText (s.toText()) == s && ! S::RootedScale::fromText ({}).isValid());
            std::set<juce::String> ids;
            for (auto& n : S::namedScales()) ids.insert (n.id);
            expectEquals ((int) ids.size(), (int) S::namedScales().size());
        }

        const auto sine = writeSine (440.0, 6.0);
        {
            auto owned = std::make_unique<PracticeBehaviour>();
            auto* behaviour = owned.get();
            te::Engine engine ("AerionPracticeTest", nullptr, std::move (owned));
            auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
            constexpr int block = 1024;
            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = kRate; params.blockSize = block; params.inputChannels = 0; params.outputChannels = 2;
            io.initialise (params);
            io.prepareToPlay (kRate, block);
            engine.getDeviceManager().dispatchPendingUpdates();
            engine.getPluginManager().createBuiltInType<NoteProbe>();
            auto edit = te::Edit::createSingleTrackEdit (engine);
            auto* track = te::getAudioTracks (*edit).getFirst();
            auto& transport = edit->getTransport();

            auto play = [&] (int percent, double seconds, double* endedAt = nullptr)
            {
                behaviour->keep = percent != 100;
                transport.stop (false, true);
                transport.freePlaybackContext();
                transport.setPosition (te::TimePosition());
                transport.ensureContextAllocated (true);
                transport.getCurrentPlaybackContext()->setTempoAdjustment (percent / 100.0 - 1.0);
                transport.play (false);
                juce::AudioBuffer<float> all (2, (int) (seconds * kRate) / block * block), buffer (2, block);
                juce::MidiBuffer midi;
                for (int at = 0; at < all.getNumSamples(); at += block)
                {
                    buffer.clear();
                    io.processBlock (buffer, midi);
                    for (int c = 0; c < 2; ++c) all.copyFrom (c, at, buffer, c, 0, block);
                }
                if (endedAt != nullptr) *endedAt = transport.getCurrentPlaybackContext()->getPosition().inSeconds();
                transport.stop (false, true);
                return all;
            };

            beginTest ("a recording keeps its pitch at every speed");
            track->insertWaveClip ("Sine", sine, { { te::TimePosition(), te::TimeDuration::fromSeconds (6.0) } }, false);
            for (int percent : { 100, 75, 50, 25, 125, 150 })
            {
                double ended = 0.0;
                const auto heard = play (percent, 3.0, &ended);
                expectWithinAbsoluteError (pitchOf (heard, 1.0, 2.8), 440.0, 3.0, juce::String (percent) + "%");
                expectGreaterThan (heard.getRMSLevel (0, (int) kRate, (int) kRate), 0.2f, juce::String (percent) + "%");
                expectWithinAbsoluteError (ended, 3.0 * percent / 100.0, 0.1, "position at " + juce::String (percent) + "%");
            }
            for (auto* c : juce::Array<te::Clip*> (track->getClips())) c->removeFromParent();

            beginTest ("the metronome and notes keep time at every speed");
            edit->clickTrackGain = 1.0f;
            edit->setClickTrackOutput (te::DeviceManager::getDefaultAudioOutDeviceName (false));
            auto synth = edit->getPluginCache().createNewPlugin (NoteProbe::xmlTypeName, {});
            track->pluginList.insertPlugin (synth, 0, nullptr);
            te::MidiClip::Ptr clip = track->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (8.0) }, nullptr);
            for (int i = 0; i < 16; ++i) clip->getSequence().addNote (72, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.25), 127, 0, nullptr);
            for (const bool click : { true, false })
                for (int percent : { 100, 70, 50, 150 })
                {
                    edit->clickTrackEnabled = click;
                    track->setMute (click);
                    auto& probe = dynamic_cast<NoteProbe&> (*synth);
                    probe.times.clear(); probe.samples = 0.0; probe.outside = false;
                    const auto heard = play (percent, 4.0);
                    const auto at = click ? onsetsIn (heard, 0.05f) : probe.times;
                    expect (! probe.outside, "a note lies behind its block");
                    const double beat = 0.5 * 100.0 / percent;
                    double worst = 0.0;
                    for (size_t i = 1; i < at.size(); ++i) worst = juce::jmax (worst, std::abs (at[i] - at[0] - beat * (double) i));
                    const auto name = juce::String (click ? "click " : "notes ") + juce::String (percent) + "%";
                    expectGreaterOrEqual ((int) at.size(), (int) (4.0 / beat) - 1, name);
                    expectLessThan (worst, 0.003, name + ": the worst is " + juce::String (worst * 1000.0, 2) + " ms off");
                }
            clip = nullptr;
            synth = nullptr;
            transport.freePlaybackContext();
            edit.reset();
            removeHostedAudio (engine.getDeviceManager());
        }

        beginTest ("the trainer in Aerion: faster each time round, then everything as before");
        {
            AudioEngineManager engine;
            pumpMessages (500);                    // the audio device is set up from the message loop
            auto* track = engine.addAudioTrack();
            engine.insertAudioClipOnTrack (track, sine, 0.0);
            auto& dm = engine.getEdit().engine.getDeviceManager();
            auto& hosted = dm.getHostedAudioDeviceInterface();
            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = kRate; params.blockSize = 480; params.inputChannels = 0; params.outputChannels = 2; params.useMidiDevices = false;
            hosted.initialise (params);
            hosted.prepareToPlay (kRate, 480);
            dm.dispatchPendingUpdates();
            pumpMessages (300);                    // Aerion hears of the new device, which stops playback

            auto& transport = engine.getEdit().getTransport();
            const te::TimeRange loop (te::TimePosition::fromSeconds (3.0), te::TimePosition::fromSeconds (5.0));
            transport.setLoopRange (loop);
            const double tempo = engine.getEdit().tempoSequence.getTempo (0)->getBpm();
            expect (engine.startSpeedTrainer ({ 50, 100, 25, 1 }, 1.0, 1.8));
            juce::Array<int> speeds;
            juce::AudioBuffer<float> buffer (2, 480);
            juce::MidiBuffer midi;
            double pitched = 0.0;
            const auto end = juce::Time::getMillisecondCounterHiRes() + 8000.0;
            double fed = juce::Time::getMillisecondCounterHiRes();
            juce::AudioBuffer<float> slow (2, 480 * 60);
            int blocks = 0;
            while (juce::Time::getMillisecondCounterHiRes() < end && speeds.size() < 3)
            {
                for (; fed < juce::Time::getMillisecondCounterHiRes(); fed += 10.0, ++blocks)      // as fast as a device would
                {
                    buffer.clear();
                    hosted.processBlock (buffer, midi);
                    if (blocks >= 40 && blocks < 100) slow.copyFrom (0, (blocks - 40) * 480, buffer, 0, 0, 480);
                }
                speeds.addIfNotAlreadyThere (engine.getPracticeSpeed());
                pumpMessages (5);
            }
            pitched = pitchOf (slow, 0.0, 0.59);
            expect (speeds == juce::Array<int> { 50, 75, 100 }, "speeds");
            expectWithinAbsoluteError (pitched, 440.0, 4.0, "the recording's pitch at half speed");
            engine.stop();
            pumpMessages (120);
            expect (! engine.getSpeedTrainer().isRunning(), "stopping ends it");
            expectEquals (engine.getPracticeSpeed(), 100);
            expect (transport.getLoopRange() == loop && ! engine.isLooping(), "the loop is back");
            expectEquals (engine.getEdit().tempoSequence.getTempo (0)->getBpm(), tempo);
            transport.freePlaybackContext();
            removeHostedAudio (dm);
        }
        beginTest ("MIDI is recorded, and played back, where it was played, also after practising");
        {
            AudioEngineManager engine;
            pumpMessages (500);
            auto& dm = engine.getEdit().engine.getDeviceManager();
            auto& hosted = dm.getHostedAudioDeviceInterface();
            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = kRate; params.blockSize = 480; params.inputChannels = 0; params.outputChannels = 2; params.useMidiDevices = false;
            hosted.initialise (params);
            hosted.prepareToPlay (kRate, 480);
            dm.dispatchPendingUpdates();
            pumpMessages (300);
            engine.getEngine().getPluginManager().createBuiltInType<NoteProbe>();

            juce::AudioBuffer<float> buffer (2, 480);
            juce::MidiBuffer midi;
            double fed = juce::Time::getMillisecondCounterHiRes();
            auto run = [&] (double ms)
            {
                const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
                while (juce::Time::getMillisecondCounterHiRes() < end)
                {
                    for (; fed < juce::Time::getMillisecondCounterHiRes(); fed += 10.0) { buffer.clear(); hosted.processBlock (buffer, midi); }
                    pumpMessages (2);
                }
            };

            for (int practised : { 100, 50, 125 })
            {
                auto* track = engine.addMidiTrack();
                auto probe = engine.getEdit().getPluginCache().createNewPlugin (NoteProbe::xmlTypeName, {});
                track->pluginList.insertPlugin (probe, 0, nullptr);
                engine.playKey (nullptr, 40, 0.5f);      // turns the input on
                engine.releaseKey (40);
                engine.setTrackArmed (track, true);
                run (300);
                if (practised != 100)
                {
                    engine.setPracticeSpeed (practised);
                    engine.play();
                    run (2000);
                    engine.stop();
                    engine.setPracticeSpeed (100);
                    run (100);
                }
                engine.setTransportPosition (4.0);
                run (100);
                engine.record();
                run (600);
                std::vector<double> played;
                for (int note : { 60, 64, 67 })
                {
                    played.push_back (engine.getTransportPosition());
                    engine.playKey (nullptr, note, 0.8f);
                    run (200);
                    engine.releaseKey (note);
                    run (150);
                }
                engine.stop();
                run (200);
                const juce::String when = "after practising at " + juce::String (practised) + " %";
                expectEquals (track->getClips().size(), 1, when);
                if (auto* clip = dynamic_cast<te::MidiClip*> (track->getClips().getFirst()))
                {
                    auto& ts = engine.getEdit().tempoSequence;
                    std::vector<double> written;
                    for (auto* n : clip->getSequence().getNotes())
                        written.push_back (ts.toTime (clip->getContentStartBeat() + te::toDuration (n->getStartBeat())).inSeconds());
                    expectEquals ((int) written.size(), 3, when);
                    for (size_t i = 0; i < juce::jmin (written.size(), played.size()); ++i)
                    {
                        logMessage (when + ": played " + juce::String (played[i], 3) + ", written " + juce::String (written[i], 3));
                        expectWithinAbsoluteError (written[i], played[i], 0.04, when);
                    }
                    auto* p = dynamic_cast<NoteProbe*> (probe.get());
                    engine.setTrackArmed (track, false);
                    engine.setTransportPosition (3.5);
                    run (100);
                    p->songTimes.clear();
                    engine.play();
                    run (2600);
                    engine.stop();
                    run (100);
                    expectEquals ((int) p->songTimes.size(), (int) written.size(), when);
                    for (size_t i = 0; i < juce::jmin (written.size(), p->songTimes.size()); ++i)
                        expectWithinAbsoluteError (p->songTimes[i], written[i], 0.002, when + ": played back");
                }
            }
            engine.getEdit().getTransport().freePlaybackContext();
            removeHostedAudio (dm);
        }
        sine.deleteFile();
    }
};

static PracticeTests practiceTests;
