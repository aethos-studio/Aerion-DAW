#include "ClipToMidi.h"

namespace Aerion::AI
{
    //==============================================================================
    ClipTiming ClipTiming::of (tracktion::WaveAudioClip& clip)
    {
        ClipTiming t;
        const auto pos = clip.getPosition();
        t.clipStart    = pos.getStart().inSeconds();
        t.clipLength   = pos.getLength().inSeconds();
        t.offset       = pos.getOffset().inSeconds();
        t.reversed     = clip.getIsReversed();
        t.sourceLength = clip.getSourceLength().inSeconds();
        t.pitch        = clip.getPitchChange();

        // As the Timeline draws it: Follow Tempo plays the loop's beats at the project tempo.
        t.speed = juce::jmax (0.01, clip.getSpeedRatio());
        if (clip.getAutoTempo())
        {
            const double beats = clip.getLoopInfo().getNumBeats();
            const double bpm   = clip.edit.tempoSequence.getTempoAt (pos.getStart()).getBpm();
            if (t.sourceLength > 0.0 && beats > 0.0 && bpm > 0.0)
                t.speed = (t.sourceLength * bpm) / (beats * 60.0);
        }

        if (clip.getWarpTime() && ! t.reversed)
            for (auto* m : clip.getWarpTimeManager().getMarkers())
                t.warp.emplace_back (m->sourceTime.inSeconds(), m->warpTime.inSeconds());
        return t;
    }

    double ClipTiming::toClipTime (double fileSeconds) const
    {
        double s = reversed ? sourceLength - fileSeconds : fileSeconds;

        // Warp markers map the file piecewise-linearly; outside them the nearest
        // segment carries on.
        if (warp.size() >= 2)
        {
            size_t i = 1;
            while (i < warp.size() - 1 && s > warp[i].first)
                ++i;
            const auto [s0, w0] = warp[i - 1];
            const auto [s1, w1] = warp[i];
            s = s1 > s0 ? w0 + (s - s0) * (w1 - w0) / (s1 - s0) : w0;
        }
        return s / speed - offset;
    }

    //==============================================================================
    std::vector<AudioEngineManager::ConvertedNote> MidiConversion::notes (const BasicPitch::Settings& settings) const
    {
        std::vector<AudioEngineManager::ConvertedNote> out;
        if (activations == nullptr)
            return out;

        const auto found = BasicPitch::extractNotes (*activations, settings);
        const int transpose = juce::roundToInt (timing.pitch);
        const double length = timing.clipLength;

        // Bends go on one channel, so (as Basic Pitch does by default) only notes
        // that overlap no other note keep theirs.
        std::vector<bool> overlaps (found.size(), false);
        if (settings.pitchBends)
            for (size_t i = 0; i < found.size(); ++i)
                for (size_t j = i + 1; j < found.size() && found[j].startFrame < found[i].endFrame; ++j)
                    overlaps[i] = overlaps[j] = true;

        for (size_t i = 0; i < found.size(); ++i)
        {
            const auto& n = found[i];
            double a = timing.toClipTime (n.start), b = timing.toClipTime (n.end);
            if (a > b)
                std::swap (a, b);
            if (b <= 0.0 || a >= length)
                continue;
            a = juce::jmax (0.0, a);
            b = juce::jmin (length, b);
            if (b - a < 0.005)
                continue;

            AudioEngineManager::ConvertedNote note;
            note.start = a;
            note.length = b - a;
            note.pitch = n.pitch + transpose;
            note.velocity = n.velocity();
            if (note.pitch < 0 || note.pitch > 127)
                continue;

            if (! overlaps[i] && ! n.bends.empty())
            {
                int last = 8192;
                for (size_t k = 0; k < n.bends.size(); ++k)
                {
                    const int value = juce::jlimit (0, 16383, 8192 + juce::roundToInt (4096.0 * n.bends[k] / 3.0));
                    const double t = timing.toClipTime (BasicPitch::Activations::frameTime (n.startFrame + (int) k));
                    if (value != last && t >= a && t < b)
                    {
                        note.pitchWheel.emplace_back (t, value);
                        last = value;
                    }
                }
                if (last != 8192)
                    note.pitchWheel.emplace_back (b, 8192);   // back to centre for the next note
            }
            out.push_back (std::move (note));
        }

        std::sort (out.begin(), out.end(), [] (const auto& x, const auto& y)
        {
            return x.start != y.start ? x.start < y.start : x.pitch < y.pitch;
        });
        return out;
    }

    //==============================================================================
    ClipToMidi::ClipToMidi (InferenceService& s, AnalysisCache& c) : service (s), cache (c) {}

    void ClipToMidi::convertFile (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                  AnalysisCache& cache, Progress& progress, MidiConversion& result)
    {
        progress.set (-1.0, "Reading audio");
        const auto key = AnalysisCache::keyFor (file);
        const auto cacheName = "basic-pitch-" + modelVersion + ".bin";

        if (auto cached = cache.findFile (key, cacheName); cached.existsAsFile())
        {
            auto a = BasicPitch::Activations::load (cached);
            if (! a.isEmpty())
            {
                result.activations = std::make_shared<const BasicPitch::Activations> (std::move (a));
                result.fromCache = true;
                return;
            }
        }

       #if AERION_LOCAL_AI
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

        const auto mono = BasicPitch::toModelRate (audio, length, reader->sampleRate);
        audio.setSize (0, 0);
        if (progress.shouldCancel())
            return;

        auto a = BasicPitch::infer (mono, model, progress);
        if (progress.shouldCancel())
            return;
        if (a.isEmpty())
        {
            result.error = "The audio is too short to convert.";
            return;
        }

        if (key.isNotEmpty())
            a.save (cache.folderFor (key).getChildFile (cacheName));
        result.activations = std::make_shared<const BasicPitch::Activations> (std::move (a));
       #else
        juce::ignoreUnused (model);
        result.error = "This build of Aerion has no Local AI.";
       #endif
    }

    juce::String ClipToMidi::start (tracktion::WaveAudioClip& clip, const juce::File& model, const juce::String& modelVersion,
                                    std::function<void (const MidiConversion&)> done)
    {
        const auto file = clip.getOriginalFile();
        if (! file.existsAsFile())
            return "This clip's audio file is missing, so there is nothing to convert.";
        if (clip.isLooping())
            return "Convert to MIDI does not work on looped clips yet. Turn the clip's loop off first.";

        auto result = std::make_shared<MidiConversion>();
        result->clipID   = clip.itemID;
        result->clipName = clip.getName();
        if (auto* track = clip.getTrack())
            result->trackID = track->itemID;
        result->timing = ClipTiming::of (clip);

        auto& cacheRef = cache;
        auto work = [result, file, model, modelVersion, &cacheRef] (Progress& progress) -> juce::Result
        {
            convertFile (file, model, modelVersion, cacheRef, progress, *result);
            return juce::Result::ok();
        };

        auto finished = [result, done = std::move (done)] (Job::State state, const juce::String& error)
        {
            if (state == Job::State::cancelled)
                return;
            if (state == Job::State::failed)
                result->error = error.isNotEmpty() ? error : juce::String ("The conversion failed.");
            done (*result);
        };

        service.submit (Job::create ("Convert to MIDI", std::move (work), std::move (finished)));
        return {};
    }
}
