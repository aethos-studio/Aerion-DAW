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
        o->setProperty ("method", 2);   // Aerion's beat analysis; 1 (absent) was SoundTouch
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
        if (! v.isObject() || ! v.hasProperty ("bpm") || (int) v.getProperty ("method", 1) < 2)
            return std::nullopt;   // older results came from SoundTouch: detect again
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

    juce::var ClipAnalysis::toVar (const std::vector<Analysis::ChordSegment>& chords)
    {
        juce::Array<juce::var> list;
        for (const auto& c : chords)
            list.add (juce::Array<juce::var> { c.start, c.end, c.root, (int) c.quality, (double) c.score, c.bass });
        return list;
    }

    std::optional<std::vector<Analysis::ChordSegment>> ClipAnalysis::chordsFrom (const juce::var& v)
    {
        if (! v.isArray())
            return std::nullopt;
        std::vector<Analysis::ChordSegment> out;
        for (const auto& item : *v.getArray())
        {
            // Six fields since every chord type (root, quality, score, bass);
            // older results had five (major or minor only): detect again.
            if (! item.isArray() || item.size() < 6)
                return std::nullopt;
            const int quality = (int) item[3];
            if (quality < 0 || quality >= Analysis::numChordQualities)
                return std::nullopt;
            Analysis::ChordSegment c;
            c.start = (double) item[0];
            c.end   = (double) item[1];
            c.root  = (int) item[2];
            c.quality = (Analysis::ChordQuality) quality;
            c.score = (float) (double) item[4];
            c.bass  = (int) item[5];
            out.push_back (c);
        }
        return out;
    }

    std::vector<ClipAnalysisResult::PlacedChord> ClipAnalysis::place (const std::vector<Analysis::ChordSegment>& chords,
                                                                      const std::function<double (double)>& toClipSeconds,
                                                                      double clipStart, double clipLength, float pitchSemitones)
    {
        const int shift = juce::roundToInt (pitchSemitones);
        struct Item { double start, end; Analysis::ChordSegment chord; };
        auto move = [shift] (int pc) { return pc < 0 ? -1 : ((pc + shift) % 12 + 12) % 12; };
        std::vector<Item> items;
        for (const auto& c : chords)
        {
            double a = toClipSeconds (c.start), b = toClipSeconds (c.end);
            if (a > b)
                std::swap (a, b);   // a reversed clip
            a = juce::jmax (0.0, a);
            b = juce::jmin (clipLength, b);
            if (b - a < 0.05)
                continue;
            auto chord = c;
            chord.root = move (c.root);
            chord.bass = move (c.bass);
            items.push_back ({ a, b, chord });
        }
        std::sort (items.begin(), items.end(), [] (const Item& x, const Item& y) { return x.start < y.start; });

        std::vector<Item> joined;
        for (const auto& it : items)
        {
            if (! joined.empty() && joined.back().chord.sameChord (it.chord))
                joined.back().end = juce::jmax (joined.back().end, it.end);
            else
                joined.push_back (it);
        }
        while (! joined.empty() && ! joined.front().chord.isChord())
            joined.erase (joined.begin());
        while (! joined.empty() && ! joined.back().chord.isChord())
            joined.pop_back();

        std::vector<ClipAnalysisResult::PlacedChord> out;
        for (const auto& it : joined)
            out.push_back ({ clipStart + it.start, clipStart + it.end, Analysis::chordName (it.chord) });
        return out;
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
        if (kind == ClipAnalysisKind::chords)
            if (auto c = chordsFrom (stored["chords"]))
            {
                result.chords = *c;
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

        // One pass works out everything not yet known about the file, so the
        // file is read once and the other two results are then instant.
        const double rate = reader->sampleRate;
        reader.reset();
        const bool needTempo  = ! tempoFrom (stored["tempo"]).has_value();
        const bool needKey    = ! keyFrom (stored["key"]).has_value();
        const bool needChords = ! chordsFrom (stored["chords"]).has_value();

        std::optional<Analysis::TempoResult> tempo;
        if (needTempo)
        {
            progress.set (0.0, "Detecting tempo");
            tempo = Analysis::detectTempo (audio, rate, &progress);
            if (progress.shouldCancel())
                return;
            if (tempo->bpm > 0.0)
                cache.store (key, "tempo", toVar (*tempo));
        }

        std::optional<Analysis::KeyResult> keyResult;
        std::optional<std::vector<Analysis::ChordSegment>> chords;
        if (needKey || needChords)
        {
            progress.set (0.0, "Detecting key and chords");
            double monoRate = rate;
            const auto mono = Analysis::analysisMono (audio, length, monoRate);
            audio.setSize (0, 0);
            const auto frames = Analysis::chromaFrames (mono.data(), (int) mono.size(), monoRate, &progress);
            if (progress.shouldCancel())
                return;
            if (needKey)
            {
                keyResult = Analysis::keyFromChroma (Analysis::total (frames));
                if (keyResult->isValid())
                    cache.store (key, "key", toVar (*keyResult));
            }
            if (needChords)
            {
                chords = Analysis::chordsFromChroma (frames);
                if (std::any_of (chords->begin(), chords->end(), [] (const auto& c) { return c.isChord(); }))
                    cache.store (key, "chords", toVar (*chords));
            }
        }

        switch (kind)
        {
            case ClipAnalysisKind::tempo:
                result.tempo = tempo.value_or (Analysis::TempoResult {});
                if (result.tempo.bpm <= 0.0)
                    result.error = "No tempo found. The audio may have no clear beat.";
                break;
            case ClipAnalysisKind::key:
                if (! keyResult.has_value() || ! keyResult->isValid())
                    result.error = "No key found. The audio may be silent or have no pitched notes.";
                else
                    result.key = transposed (*keyResult, pitchSemitones);
                break;
            case ClipAnalysisKind::chords:
                result.chords = chords.value_or (std::vector<Analysis::ChordSegment> {});
                if (std::none_of (result.chords.begin(), result.chords.end(), [] (const auto& c) { return c.isChord(); }))
                    result.error = "No chords found. The audio may be silent or have no clear harmony.";
                break;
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
            if (kind == ClipAnalysisKind::tempo)
                return false;
            if (kind == ClipAnalysisKind::chords)
            {
                const auto pos = midi->getPosition();
                const double clipStart = pos.getStart().inSeconds();
                std::vector<Analysis::TimedNote> notes;
                for (auto* n : midi->getSequence().getNotes())
                {
                    const double a = midi->getTimeOfContentBeat (n->getStartBeat()).inSeconds() - clipStart;
                    const double b = midi->getTimeOfContentBeat (n->getEndBeat()).inSeconds() - clipStart;
                    if (b > 0.0 && b > a)
                        notes.push_back ({ n->getNoteNumber(), juce::jmax (0.0, a), b - juce::jmax (0.0, a),
                                           n->getVelocity() / 127.0f });
                }
                result->chords = Analysis::chordsFromChroma (Analysis::chromaFramesFromNotes (notes));
                result->placedChords = place (result->chords, [] (double t) { return t; },
                                              clipStart, pos.getLength().inSeconds(), 0.0f);
                if (result->placedChords.empty())
                    result->error = notes.empty() ? juce::String ("This clip has no notes.")
                                                  : juce::String ("No chords found. The notes may not form chords.");
                done (*result);
                return true;
            }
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
        const auto timing = ClipTiming::of (*wave);
        auto& cacheRef = cache;
        auto keyOut = std::make_shared<juce::String>();

        auto work = [result, file, kind, pitch, &cacheRef, keyOut] (Progress& progress) -> juce::Result
        {
            analyseAudioFile (file, kind, pitch, cacheRef, progress, *result, keyOut.get());
            return juce::Result::ok();
        };

        auto finished = [this, result, file, keyOut, timing, pitch, done = std::move (done)] (Job::State state, const juce::String& error)
        {
            if (state == Job::State::cancelled)
                return;
            if (result->kind == ClipAnalysisKind::chords && result->error.isEmpty())
            {
                result->placedChords = place (result->chords, [&timing] (double t) { return timing.toClipTime (t); },
                                              timing.clipStart, timing.clipLength, pitch);
                if (result->placedChords.empty() && state == Job::State::succeeded)
                    result->error = "No chords found in the part of the file this clip plays.";
            }
            if (keyOut->isNotEmpty())
                knownKeys[file.getFullPathName()] = { file.getSize(), file.getLastModificationTime().toMilliseconds(), *keyOut };
            if (state == Job::State::failed)
                result->error = error.isNotEmpty() ? error : juce::String ("The analysis failed.");
            done (*result);
        };

        service.submit (Job::create (kind == ClipAnalysisKind::tempo ? "Detect Tempo"
                                     : kind == ClipAnalysisKind::chords ? "Detect Chords" : "Detect Key",
                                     std::move (work), std::move (finished)));
        return true;
    }
}
