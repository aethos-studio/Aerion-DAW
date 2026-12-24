// The metronome is its own bus: the click reaches the output but not the
// master bus that the meters and analysers read (Audio/MasterTap.h). Driven
// through Tracktion's hosted audio interface, so no sound card is needed.

#include <JuceHeader.h>
#include "../Audio/MasterTap.h"

namespace
{
    namespace te = tracktion;

    struct HostedBehaviour final : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override  { return false; }
    };

    juce::File writeTone (double rate, double seconds)
    {
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionTapTone", ".wav");
        juce::AudioBuffer<float> b (2, (int) (rate * seconds));
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), rate, 2, 24, {}, 0));
        if (w != nullptr)
        {
            out.release();
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        return f;
    }
}

class MetronomeBusTests final : public juce::UnitTest
{
public:
    MetronomeBusTests() : juce::UnitTest ("Metronome bus", "Aerion") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;
        constexpr int block = 256;

        Aerion::LoudnessAnalyser loudness;
        Aerion::SpectrumAnalyser spectrum;
        Aerion::CorrelationMeter correlation;
        Aerion::OutputPeak tapPeak;
        Aerion::OutputTap tap (loudness, spectrum, correlation, &tapPeak);
        tap.prepareToPlay (rate, block);
        Aerion::installMasterTapHook (tap);

        const auto tone = writeTone (rate, 4.0);
        {
            te::Engine engine ("AerionMetronomeTest", nullptr, std::make_unique<HostedBehaviour>());
            auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = rate;
            params.blockSize = block;
            params.inputChannels = 0;
            params.outputChannels = 2;
            io.initialise (params);
            io.prepareToPlay (rate, block);
            engine.getDeviceManager().dispatchPendingUpdates();

            auto edit = te::Edit::createSingleTrackEdit (engine);
            edit->clickTrackEnabled = true;
            edit->clickTrackGain = 1.0f;
            edit->setClickTrackOutput (te::DeviceManager::getDefaultAudioOutDeviceName (false));

            // Plays `seconds` of blocks; returns the device output's peak.
            auto run = [&] (double seconds)
            {
                auto& transport = edit->getTransport();
                transport.stop (false, true);
                transport.freePlaybackContext();
                transport.setPosition (te::TimePosition());
                transport.ensureContextAllocated (true);
                transport.play (false);
                juce::AudioBuffer<float> buffer (2, block);
                juce::MidiBuffer midi;
                float devicePeak = 0.0f;
                tapPeak.getAndReset();
                for (int i = 0; i < (int) (seconds * rate / block); ++i)
                {
                    buffer.clear();
                    io.processBlock (buffer, midi);
                    devicePeak = juce::jmax (devicePeak, buffer.getMagnitude (0, block));
                }
                transport.stop (false, true);
                return devicePeak;
            };

            beginTest ("the click plays on the output but not on the master bus the meters read");
            {
                const float devicePeak = run (1.5);   // three clicks at 120 BPM
                const float masterPeak = tapPeak.getAndReset();
                expectGreaterThan (devicePeak, 0.05f, "the click should be heard");
                expectLessThan (masterPeak, 1.0e-4f, "the click reached the master bus");
            }

            beginTest ("a track's audio does reach the master bus the meters read");
            {
                edit->clickTrackEnabled = false;
                if (auto* track = te::getAudioTracks (*edit).getFirst())
                    track->insertWaveClip ("Tone", tone, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) } }, false);
                run (1.0);
                expectGreaterThan (tapPeak.getAndReset(), 0.1f, "the master tap heard nothing");
            }

            edit.reset();
            engine.getDeviceManager().deviceManager.closeAudioDevice();
            engine.getDeviceManager().removeHostedAudioDeviceInterface();
        }
        Aerion::removeMasterTapHook();
        tone.deleteFile();
    }
};

static MetronomeBusTests metronomeBusTests;
