#include "ClipStems.h"
#include "StemSeparator.h"

namespace Aerion::AI
{
    ClipStems::ClipStems (InferenceService& s, AnalysisCache& c) : service (s), cache (c) {}

    namespace
    {
        bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
        {
            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
            if (stream == nullptr)
                return false;
            juce::WavAudioFormat wav;   // 32 bits: JUCE writes IEEE float
            std::unique_ptr<juce::AudioFormatWriter> writer (
                wav.createWriterFor (stream.get(), rate, (unsigned int) audio.getNumChannels(), 32, {}, 0));
            if (writer == nullptr)
                return false;
            stream.release();   // the writer owns it now
            return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
    }

    void ClipStems::separateFile (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                  AnalysisCache& cache, Progress& progress, StemResult& result)
    {
        separate (file, model, modelVersion, cache, progress, result, false);
    }

    void ClipStems::separateForListening (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                          AnalysisCache& cache, Progress& progress, StemResult& result)
    {
        separate (file, model, modelVersion, cache, progress, result, true);
    }

    void ClipStems::separate (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                              AnalysisCache& cache, Progress& progress, StemResult& result, bool quick)
    {
        progress.set (-1.0, "Reading audio");
        result.names = stemNames();
        result.files.clear();
        result.audio.clear();

        const auto key = AnalysisCache::keyFor (file);
        if (key.isEmpty())
        {
            result.error = "Aerion cannot read " + file.getFileName() + ".";
            return;
        }

        const auto folder = folderName (modelVersion);
        {
            juce::Array<juce::File> cached;
            for (const auto& name : result.names)
                if (auto f = cache.findFile (key, folder + "/" + name + ".wav"); f.existsAsFile())
                    cached.add (f);
            if (cached.size() == result.names.size())
            {
                result.files = cached;
                result.fromCache = true;
                return;
            }
        }

       #if AERION_LOCAL_AI
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        {
            result.error = "Aerion cannot read " + file.getFileName() + ".";
            return;
        }
        if ((double) reader->lengthInSamples / reader->sampleRate > maxSeconds)
        {
            result.error = "Separate Stems works on files up to " + juce::String ((int) (maxSeconds / 60.0))
                         + " minutes long. " + file.getFileName() + " is longer.";
            return;
        }

        const double fileRate = reader->sampleRate;
        const int length = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> mix;
        {
            juce::AudioBuffer<float> audio (2, length);
            reader->read (&audio, 0, length, 0, true, true);   // a mono file fills both channels
            if (reader->numChannels == 1)
                audio.copyFrom (1, 0, audio, 0, 0, length);
            reader.reset();
            if (progress.shouldCancel())
                return;
            mix = StemSeparator::resample (audio, fileRate, StemSeparator::sampleRate);
        }
        if (progress.shouldCancel())
            return;

        std::vector<juce::AudioBuffer<float>> stems;
        {
            progress.set (0.0, "Loading the model");
            StemSeparator separator (model);
            stems = separator.separate (mix, &progress, quick ? StemSeparator::quickOverlap : StemSeparator::defaultOverlap);
        }
        mix.setSize (0, 0);
        if (progress.shouldCancel() || stems.size() != (size_t) result.names.size())
            return;
        if (quick)
        {
            result.audio = std::move (stems);
            return;
        }

        // Written to a side folder and renamed when complete, so a cancelled or
        // failed run never leaves a stem set that looks finished.
        const auto target  = cache.folderFor (key).getChildFile (folder);
        const auto partial = target.getSiblingFile (folder + ".partial");
        partial.deleteRecursively();
        if (! partial.createDirectory())
        {
            result.error = "Aerion could not write to " + partial.getParentDirectory().getFullPathName() + ".";
            return;
        }

        juce::Array<juce::File> written;
        for (int s = 0; s < result.names.size(); ++s)
        {
            if (progress.shouldCancel())
            {
                partial.deleteRecursively();
                return;
            }
            progress.set (1.0, "Writing " + result.names[s]);
            auto audio = StemSeparator::resample (stems[(size_t) s], StemSeparator::sampleRate, fileRate, length);
            stems[(size_t) s].setSize (0, 0);
            const auto f = partial.getChildFile (result.names[s] + ".wav");
            if (! writeWav (f, audio, fileRate))
            {
                partial.deleteRecursively();
                result.error = "Aerion could not write " + f.getFullPathName() + ".";
                return;
            }
            written.add (target.getChildFile (f.getFileName()));
        }

        target.deleteRecursively();
        if (! partial.moveFileTo (target))
        {
            partial.deleteRecursively();
            result.error = "Aerion could not write to " + target.getParentDirectory().getFullPathName() + ".";
            return;
        }
        result.files = written;
       #else
        juce::ignoreUnused (model, cache, progress, quick);
        result.error = "This build of Aerion has no Refract.";
       #endif
    }

    juce::String ClipStems::start (tracktion::WaveAudioClip& clip, const juce::File& model, const juce::String& modelVersion,
                                   std::function<void (const StemResult&)> done)
    {
        const auto file = clip.getOriginalFile();
        if (! file.existsAsFile())
            return "This clip's audio file is missing, so there is nothing to separate.";

        auto result = std::make_shared<StemResult>();
        result->clipID   = clip.itemID;
        result->clipName = clip.getName();
        if (auto* track = clip.getTrack())
            result->trackID = track->itemID;

        auto& cacheRef = cache;
        auto work = [result, file, model, modelVersion, &cacheRef] (Progress& progress) -> juce::Result
        {
            separateFile (file, model, modelVersion, cacheRef, progress, *result);
            return juce::Result::ok();
        };

        auto finished = [result, done = std::move (done)] (Job::State state, const juce::String& error)
        {
            if (state == Job::State::cancelled)
                return;
            if (state == Job::State::failed)
                result->error = error.isNotEmpty() ? error : juce::String ("Stem Separation failed.");
            done (*result);
        };

        service.submit (Job::create ("Separate Stems", std::move (work), std::move (finished)));
        return {};
    }
}
