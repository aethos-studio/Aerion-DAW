#include "ClipAnalysis.h"

namespace Aerion::AI
{
    namespace
    {
        // The clip's pitch change moves the key it is heard in.
        Analysis::KeyResult transposed (Analysis::KeyResult k, float semitones)
        {
            const int shift = juce::roundToInt (semitones);
            auto move = [shift] (int root) { return root < 0 ? root : ((root + shift) % 12 + 12) % 12; };
            k.root = move (k.root);
            k.altRoot = move (k.altRoot);
            return k;
        }
    }

    ClipAnalysis::ClipAnalysis (InferenceService& s, AnalysisCache& c) : service (s), cache (c) {}

    juce::var ClipAnalysis::toVar (const Analysis::TempoResult& t)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("bpm", t.bpm);
        o->setProperty ("sure", t.sure);
        return o;
    }

    juce::var ClipAnalysis::toVar (const Analysis::KeyResult& k)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("root", k.root);
        o->setProperty ("minor", k.minor);
        o->setProperty ("score", k.score);
        o->setProperty ("altRoot", k.altRoot);
        o->setProperty ("altMinor", k.altMinor);
        o->setProperty ("altScore", k.altScore);
        return o;
    }

    std::optional<Analysis::TempoResult> ClipAnalysis::tempoFrom (const juce::var& v)
    {
        if (! v.isObject() || ! v.hasProperty ("bpm"))
            return std::nullopt;
        Analysis::TempoResult t;
        t.bpm = (double) v["bpm"];
        t.sure = (bool) v["sure"];
        return t;
    }

    std::optional<Analysis::KeyResult> ClipAnalysis::keyFrom (const juce::var& v)
    {
        if (! v.isObject() || ! v.hasProperty ("root"))
            return std::nullopt;
        Analysis::KeyResult k;
        k.root = (int) v["root"];
        k.minor = (bool) v["minor"];
        k.score = (float) (double) v["score"];
        k.altRoot = (int) v["altRoot"];
        k.altMinor = (bool) v["altMinor"];
        k.altScore = (float) (double) v["altScore"];
        return k;
    }

    juce::String ClipAnalysis::knownKeyFor (const juce::File& file)
    {
        auto it = knownKeys.find (file.getFullPathName());
        if (it == knownKeys.end())
            return {};
        const auto& known = it->second;
        if (known.size != file.getSize() || known.modified != file.getLastModificationTime().toMilliseconds())
        {
            knownKeys.erase (it);
            return {};
        }
        return known.key;
    }

    std::optional<Analysis::TempoResult> ClipAnalysis::cachedTempo (tracktion::WaveAudioClip& clip)
    {
        const auto key = knownKeyFor (clip.getOriginalFile());
        return key.isEmpty() ? std::nullopt : tempoFrom (cache.load (key)["tempo"]);
    }

    std::optional<Analysis::KeyResult> ClipAnalysis::cachedKey (tracktion::WaveAudioClip& clip)
    {
        const auto key = knownKeyFor (clip.getOriginalFile());
        if (key.isEmpty())
            return std::nullopt;
        if (auto k = keyFrom (cache.load (key)["key"]))
            return transposed (*k, clip.getPitchChange());
        return std::nullopt;
    }

    void ClipAnalysis::analyseAudioFile (const juce::File& file, ClipAnalysisKind kind, float pitchSemitones,
                                         AnalysisCache& cache, Progress& progress, ClipAnalysisResult& result,
                                         juce::String* cacheKey)
    {
        result.kind = kind;
        progress.set (-1.0, "Reading audio");
        const auto key = AnalysisCache::keyFor (file);
        if (cacheKey != nullptr)
            *cacheKey = key;
        const auto stored = cache.load (key);

        if (kind == ClipAnalysisKind::tempo)
            if (auto t = tempoFrom (stored["tempo"]))
            {
                result.tempo = *t;
                result.fromCache = true;
                return;
            }
        if (kind == ClipAnalysisKind::key)
            if (auto k = keyFrom (stored["key"]))
            {
                result.key = transposed (*k, pitchSemitones);
                result.fromCache = true;
                return;
            }

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
        {
            result.error = "Aerion cannot read " + file.getFileName() + ".";
            return;
        }

        const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxSeconds * reader->sampleRate));
        const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
        juce::AudioBuffer<float> audio (channels, length);
        reader->read (&audio, 0, length, 0, true, channels > 1);
        if (progress.shouldCancel())
            return;

        if (kind == ClipAnalysisKind::tempo)
        {
            progress.set (0.0, "Detecting tempo");
            result.tempo = Analysis::detectTempo (audio, reader->sampleRate, &progress);
            if (result.tempo.bpm <= 0.0)
                result.error = "No tempo found. The audio may have no clear beat.";
            else
                cache.store (key, "tempo", toVar (result.tempo));
        }
        else
        {
            progress.set (0.0, "Detecting key");
            juce::AudioBuffer<float> mono (1, length);
            mono.copyFrom (0, 0, audio, 0, 0, length);
            if (channels > 1)
            {
                mono.addFrom (0, 0, audio, 1, 0, length);
                mono.applyGain (0.5f);
            }
            const auto frames = Analysis::chromaFrames (mono.getReadPointer (0), length, reader->sampleRate, &progress);
            const auto k = Analysis::keyFromChroma (Analysis::total (frames));
            if (! k.isValid())
                result.error = "No key found. The audio may be silent or have no pitched notes.";
            else
            {
                cache.store (key, "key", toVar (k));
                result.key = transposed (k, pitchSemitones);
            }
        }
    }

    bool ClipAnalysis::start (tracktion::Clip& clip, ClipAnalysisKind kind,
                              std::function<void (const ClipAnalysisResult&)> done)
    {
        auto result = std::make_shared<ClipAnalysisResult>();
        result->kind = kind;
        result->clipID = clip.itemID;
        result->clipName = clip.getName();

        // A MIDI clip's key comes straight from its notes: no audio, no job.
        if (auto* midi = dynamic_cast<tracktion::MidiClip*> (&clip))
        {
            if (kind != ClipAnalysisKind::key)
                return false;
            std::vector<Analysis::Note> notes;
            for (auto* n : midi->getSequence().getNotes())
                notes.push_back ({ n->getNoteNumber(), n->getLengthBeats().inBeats(), n->getVelocity() / 127.0f });
            result->key = Analysis::keyFromChroma (Analysis::chromaFromNotes (notes));
            if (! result->key.isValid())
                result->error = "This clip has no notes.";
            done (*result);
            return true;
        }

        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (&clip);
        if (wave == nullptr)
            return false;

        const auto file = wave->getOriginalFile();
        if (! file.existsAsFile())
            return false;

        result->playedSpeed = wave->getAutoTempo() ? 1.0 : wave->getSpeedRatio();
        const float pitch = wave->getPitchChange();
        auto& cacheRef = cache;
        auto keyOut = std::make_shared<juce::String>();

        auto work = [result, file, kind, pitch, &cacheRef, keyOut] (Progress& progress) -> juce::Result
        {
            analyseAudioFile (file, kind, pitch, cacheRef, progress, *result, keyOut.get());
            return juce::Result::ok();
        };

        auto finished = [this, result, file, keyOut, done = std::move (done)] (Job::State state, const juce::String& error)
        {
            if (state == Job::State::cancelled)
                return;
            if (keyOut->isNotEmpty())
                knownKeys[file.getFullPathName()] = { file.getSize(), file.getLastModificationTime().toMilliseconds(), *keyOut };
            if (state == Job::State::failed)
                result->error = error.isNotEmpty() ? error : juce::String ("The analysis failed.");
            done (*result);
        };

        service.submit (Job::create (kind == ClipAnalysisKind::tempo ? "Detect Tempo" : "Detect Key",
                                     std::move (work), std::move (finished)));
        return true;
    }
}
