// Separate Stems (Milestone 7, step 6): the resampler, cached stem sets, the
// undoable stem folder, and (when HTDemucs is downloaded) a real separation of
// a short synthesized mix, including a cancelled one that must leave no files.

#include <JuceHeader.h>
#include "../AI/ClipStems.h"
#include "../AI/StemSeparator.h"
#include "../AI/ModelRegistry.h"
#include "../AudioEngine.h"

namespace
{
    using namespace Aerion::AI;

    juce::AudioBuffer<float> sine (double hz, double rate, int length, int channels = 2)
    {
        juce::AudioBuffer<float> b (channels, length);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; ++i)
                b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& audio, double rate)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (
            out != nullptr ? format.createWriterFor (out.get(), rate, (unsigned int) audio.getNumChannels(), 24, {}, 0) : nullptr);
        if (writer == nullptr)
            return false;
        out.release();
        return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    double rmsDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
    {
        double sum = 0.0;
        int n = 0;
        for (int c = 0; c < juce::jmin (a.getNumChannels(), b.getNumChannels()); ++c)
            for (int i = from; i < to; ++i, ++n)
                sum += juce::square ((double) a.getSample (c, i) - (double) b.getSample (c, i));
        return n > 0 ? std::sqrt (sum / n) : 0.0;
    }
}

class StemSeparationTests final : public juce::UnitTest
{
public:
    StemSeparationTests() : juce::UnitTest ("Separate Stems", "Aerion") {}

    void runTest() override
    {
        beginTest ("resampling 48 kHz to 44.1 kHz and back keeps the length and the signal");
        {
            const int length = 48000;
            const auto original = sine (1000.0, 48000.0, length);
            const auto down = StemSeparator::resample (original, 48000.0, 44100.0);
            expectEquals (down.getNumSamples(), 44100);
            const auto back = StemSeparator::resample (down, 44100.0, 48000.0, length);
            expectEquals (back.getNumSamples(), length);
            expectEquals (back.getNumChannels(), 2);
            // Away from the edges, where the filters settle.
            expectLessThan (rmsDifference (original, back, 2000, length - 2000), 0.01);
        }

        beginTest ("the same rate is a plain copy");
        {
            const auto original = sine (440.0, 44100.0, 1000);
            const auto same = StemSeparator::resample (original, 44100.0, 44100.0);
            expectEquals (rmsDifference (original, same, 0, 1000), 0.0);
        }

        juce::TemporaryFile tempRoot;
        const auto root = tempRoot.getFile();
        root.createDirectory();
        const auto source = root.getChildFile ("Song.wav");
        expect (writeWav (source, sine (220.0, 48000.0, 48000), 48000.0));

        beginTest ("a complete cached stem set is used without the model");
        {
            AnalysisCache cache (root.getChildFile ("cache"));
            const auto key = AnalysisCache::keyFor (source);
            const auto folder = cache.folderFor (key).getChildFile (ClipStems::folderName ("test"));
            folder.createDirectory();
            for (auto& name : ClipStems::stemNames())
                expect (writeWav (folder.getChildFile (name + ".wav"), sine (220.0, 48000.0, 480), 48000.0));

            Progress progress;
            StemResult result;
            ClipStems::separateFile (source, root.getChildFile ("no-model.onnx"), "test", cache, progress, result);
            expect (result.error.isEmpty(), result.error);
            expect (result.fromCache);
            expectEquals (result.files.size(), 4);
            for (int i = 0; i < result.files.size(); ++i)
                expectEquals (result.files[i].getFileName(), result.names[i] + ".wav");
        }

        beginTest ("an incomplete stem set is not taken as cached");
        {
            AnalysisCache cache (root.getChildFile ("cache2"));
            const auto key = AnalysisCache::keyFor (source);
            const auto folder = cache.folderFor (key).getChildFile (ClipStems::folderName ("test"));
            folder.createDirectory();
            expect (writeWav (folder.getChildFile ("Drums.wav"), sine (220.0, 48000.0, 480), 48000.0));

            Progress progress;
            progress.cancel();   // stop before any model would load
            StemResult result;
            ClipStems::separateFile (source, root.getChildFile ("no-model.onnx"), "test", cache, progress, result);
            expect (! result.fromCache);
            expect (result.files.isEmpty());
        }

        engineTest (root, source);
        modelTests (root);
    }

    void engineTest (const juce::File& root, const juce::File& source)
    {
        beginTest ("Separate Stems adds a folder of copies of the clip below its track and mutes it, in one undo step");

        AudioEngineManager engine;
        auto* track = engine.addAudioTrack();
        auto* after = engine.addAudioTrack();
        expect (track != nullptr && after != nullptr);
        if (track == nullptr)
            return;
        track->setName ("Mix");

        auto* clip = engine.insertAudioClipOnTrack (track, source, 2.0);
        expect (clip != nullptr);
        if (clip == nullptr)
            return;
        clip->setName ("Song");
        clip->setOffset (tracktion::TimeDuration::fromSeconds (0.25));
        clip->setGainDB (-3.0f);

        juce::Array<juce::File> files;
        for (auto& name : ClipStems::stemNames())
        {
            files.add (root.getChildFile (name + ".wav"));
            expect (writeWav (files.getLast(), sine (110.0, 48000.0, 48000), 48000.0));
        }

        const auto tracksBefore = tracktion::getAllTracks (engine.getEdit()).size();
        auto* folder = engine.insertStemsForClip (*clip, ClipStems::stemNames(), files);
        expect (folder != nullptr);
        if (folder == nullptr)
            return;

        expectEquals (folder->getName(), juce::String ("Song Stems"));
        const auto top = tracktion::getTopLevelTracks (engine.getEdit());
        expect (top.indexOf (folder) == top.indexOf (track) + 1, "right below the clip's track");
        expect (clip->isMuted(), "the source clip is muted");

        const auto stems = folder->getAllAudioSubTracks (false);
        expectEquals (stems.size(), 4);
        for (int i = 0; i < stems.size() && i < 4; ++i)
        {
            expectEquals (stems[i]->getName(), ClipStems::stemNames()[i]);
            auto* copy = dynamic_cast<tracktion::WaveAudioClip*> (stems[i]->getClips().getFirst());
            expect (copy != nullptr);
            if (copy == nullptr)
                continue;
            expect (copy->itemID != clip->itemID);
            expect (! copy->isMuted());
            expect (copy->getOriginalFile() == files[i], copy->getOriginalFile().getFullPathName());
            expectWithinAbsoluteError (copy->getPosition().getStart().inSeconds(), 2.0, 1.0e-9);
            expectWithinAbsoluteError (copy->getPosition().getOffset().inSeconds(), 0.25, 1.0e-9);
            expectWithinAbsoluteError (copy->getPosition().getLength().inSeconds(),
                                       clip->getPosition().getLength().inSeconds(), 1.0e-9);
            expectWithinAbsoluteError (copy->getGainDB(), -3.0f, 1.0e-4f);
        }

        engine.getUndoManager().undo();
        expectEquals (tracktion::getAllTracks (engine.getEdit()).size(), tracksBefore);
        expect (! clip->isMuted(), "undo unmutes the source clip");
    }

    // HTDemucs on 12 s of drums-like clicks, a bass line and a chord.
    void modelTests (const juce::File& root)
    {
        beginTest ("HTDemucs writes four stems at the file's rate and length that sum back to the mix (if downloaded)");

        ModelRegistry registry;
        if (! registry.isReady ("htdemucs") || ! OnnxRuntime::expectedLibrary().existsAsFile())
        {
            logMessage ("HTDemucs is not downloaded; skipped.");
            return;
        }

       #if AERION_LOCAL_AI
        constexpr double rate = 48000.0;
        const int length = (int) (12.0 * rate);
        juce::AudioBuffer<float> mix (2, length);
        mix.clear();
        juce::Random random (7);
        for (int i = 0; i < length; ++i)
        {
            const double t = i / rate;
            const double beat = std::fmod (t, 0.5);
            float v = (float) (0.6 * std::exp (-beat * 30.0) * std::sin (juce::MathConstants<double>::twoPi * 60.0 * beat));
            v += (float) (0.25 * std::sin (juce::MathConstants<double>::twoPi * (t < 6.0 ? 55.0 : 73.4) * t));
            for (double hz : { 261.6, 329.6, 392.0 })
                v += (float) (0.08 * std::sin (juce::MathConstants<double>::twoPi * hz * t));
            v += 0.05f * (random.nextFloat() - 0.5f) * (float) std::exp (-std::fmod (t, 0.25) * 80.0);
            mix.setSample (0, i, v);
            mix.setSample (1, i, v);
        }
        const auto file = root.getChildFile ("Mix.wav");
        expect (writeWav (file, mix, rate));

        const auto model = registry.fileFor ("htdemucs");
        const auto version = registry.find ("htdemucs")->version;

        {
            AnalysisCache cache (root.getChildFile ("model-cache"));
            Progress progress;
            StemResult result;
            ClipStems::separateFile (file, model, version, cache, progress, result);
            expect (result.error.isEmpty(), result.error);
            expect (! result.fromCache);
            expectEquals (result.files.size(), 4);

            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            juce::AudioBuffer<float> sum (2, length);
            sum.clear();
            for (auto& f : result.files)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
                expect (reader != nullptr, f.getFullPathName());
                if (reader == nullptr)
                    continue;
                expectEquals (reader->sampleRate, rate);
                expectEquals ((int) reader->lengthInSamples, length);
                expectEquals ((int) reader->bitsPerSample, 32);
                juce::AudioBuffer<float> stem (2, length);
                reader->read (&stem, 0, length, 0, true, true);
                for (int c = 0; c < 2; ++c)
                    sum.addFrom (c, 0, stem, c, 0, length);
            }

            // HTDemucs is not built to sum exactly, but closely: well below the mix.
            juce::AudioBuffer<float> silence (2, length);
            silence.clear();
            const double mixRms = rmsDifference (mix, silence, 0, length);
            const double residual = rmsDifference (mix, sum, 0, length);
            logMessage ("stems sum to the mix within " + juce::String (juce::Decibels::gainToDecibels (residual / mixRms), 1) + " dB");
            expectLessThan (residual, mixRms * 0.1);   // -20 dB

            StemResult again;
            Progress progress2;
            ClipStems::separateFile (file, model, version, cache, progress2, again);
            expect (again.fromCache, "the second request uses the cached stems");
        }

        beginTest ("two segments at once give the same stems as one (if downloaded)");
        {
            const auto audio = StemSeparator::resample (mix, rate, StemSeparator::sampleRate);
            StemSeparator separator (model);
            const auto one = separator.separate (audio, nullptr, StemSeparator::defaultOverlap, 1);
            const auto two = separator.separate (audio, nullptr, StemSeparator::defaultOverlap, 2);
            expect (one.size() == 4 && two.size() == 4);
            float most = 0.0f;
            for (size_t s = 0; s < juce::jmin (one.size(), two.size()); ++s)
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < audio.getNumSamples(); ++i)
                        most = juce::jmax (most, std::abs (one[s].getSample (c, i) - two[s].getSample (c, i)));
            expectLessThan (most, 1.0e-4f);
        }

        beginTest ("a separation for listening keeps its stems to itself (if downloaded)");
        {
            AnalysisCache cache (root.getChildFile ("listening-cache"));
            Progress progress;
            StemResult result;
            ClipStems::separateForListening (file, model, version, cache, progress, result);
            expect (result.error.isEmpty(), result.error);
            expect (result.files.isEmpty() && result.audio.size() == 4);
            expect (cache.folderFor (AnalysisCache::keyFor (file)).findChildFiles (juce::File::findFilesAndDirectories, true).isEmpty());
        }

        beginTest ("a cancelled separation leaves no stem files behind (if downloaded)");
        {
            AnalysisCache cache (root.getChildFile ("cancel-cache"));
            Progress progress;
            progress.onChange = [&progress]
            {
                if (progress.getFraction() > 0.0)
                    progress.cancel();
            };
            StemResult result;
            ClipStems::separateFile (file, model, version, cache, progress, result);
            expect (result.files.isEmpty());
            const auto folder = cache.folderFor (AnalysisCache::keyFor (file));
            expect (folder.findChildFiles (juce::File::findFilesAndDirectories, true).isEmpty(),
                    "nothing written for the cancelled run");
        }
       #endif
    }
};

static StemSeparationTests stemSeparationTests;
