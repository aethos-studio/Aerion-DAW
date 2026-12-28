#include "ClipPitch.h"

namespace Aerion::AI
{
    namespace te = tracktion;

    namespace ids
    {
        #define DECLARE_ID(x) static const juce::Identifier x (#x);
        DECLARE_ID (PITCHEDIT) DECLARE_ID (NOTE) DECLARE_ID (on) DECLARE_ID (pitchOriginal)
        DECLARE_ID (start) DECLARE_ID (end) DECLARE_ID (centre) DECLARE_ID (newStart) DECLARE_ID (newEnd)
        DECLARE_ID (shift) DECLARE_ID (drift) DECLARE_ID (vibrato) DECLARE_ID (transition) DECLARE_ID (gain)
        #undef DECLARE_ID
    }

    static const juce::String curveName = "pitch-1.curve", renderPrefix = "pitch-";

    ClipPitch::ClipPitch (InferenceService& s, AnalysisCache& c) : service (s), cache (c) {}
    ClipPitch::~ClipPitch() = default;

    //== the clip's data =======================================================
    juce::File ClipPitch::recordingOf (te::WaveAudioClip& clip)
    {
        const auto original = clip.state[ids::pitchOriginal].toString();
        return juce::File::isAbsolutePath (original) ? juce::File (original) : clip.getOriginalFile();
    }

    void ClipPitch::setRecording (te::WaveAudioClip& clip, const juce::File& file)
    {
        clip.state.setProperty (ids::pitchOriginal, file.getFullPathName(), nullptr);
    }

    juce::String ClipPitch::problemWith (te::WaveAudioClip& clip)
    {
        if (clip.hasAnyTakes())
            return "This clip has takes. Unpack them or flatten the comp first: the edits belong to one recording.";
        const auto file = recordingOf (clip);
        if (! file.existsAsFile())
            return "This clip's audio file is missing.";
        const double length = te::AudioFile (clip.edit.engine, file).getLength();
        if (length <= 0.0)
            return "Aerion cannot read " + file.getFileName() + ".";
        if (length > maxSeconds)
            return "Pitch editing works on files up to " + juce::String ((int) (maxSeconds / 60.0)) + " minutes long. "
                 + file.getFileName() + " is longer.";
        return {};
    }

    PitchNotes ClipPitch::notesOf (const te::Clip& clip)
    {
        PitchNotes notes;
        for (auto v : clip.state.getChildWithName (ids::PITCHEDIT))
        {
            PitchNote n;
            n.start = v[ids::start];       n.end = v[ids::end];       n.centre = v[ids::centre];
            n.newStart = v[ids::newStart]; n.newEnd = v[ids::newEnd];
            n.shift = v[ids::shift];       n.drift = v[ids::drift];   n.vibrato = v[ids::vibrato];
            n.transition = v[ids::transition];
            n.gainDb = v[ids::gain];

            // A damaged project must not reach the renderer.
            const double from = notes.empty() ? 0.0 : notes.back().end, to = notes.empty() ? 0.0 : notes.back().newEnd;
            if (! (n.start >= from - 1.0e-6 && n.end > n.start && n.newStart >= to - 1.0e-6 && n.newEnd > n.newStart
                   && n.centre > 0.0f && n.centre < 140.0f && std::abs (n.shift) <= 48.0f))
                continue;
            n.drift = juce::jlimit (0.0f, 1.0f, n.drift);
            n.vibrato = juce::jlimit (0.0f, 4.0f, n.vibrato);
            n.transition = juce::jlimit (0.0f, 1.0f, n.transition);
            n.gainDb = juce::jlimit (-100.0f, 24.0f, n.gainDb);
            notes.push_back (n);
        }
        return notes;
    }

    void ClipPitch::setNotes (te::Clip& clip, const PitchNotes& notes, juce::UndoManager* um)
    {
        auto tree = clip.state.getChildWithName (ids::PITCHEDIT);
        const bool fresh = ! tree.isValid();
        if (fresh)
            tree = juce::ValueTree (ids::PITCHEDIT, { { ids::on, true } });
        auto* undo = fresh ? nullptr : um;

        while (tree.getNumChildren() > (int) notes.size())   tree.removeChild (tree.getNumChildren() - 1, undo);
        while (tree.getNumChildren() < (int) notes.size())   tree.appendChild (juce::ValueTree (ids::NOTE), undo);
        for (int i = 0; i < (int) notes.size(); ++i)
        {
            auto v = tree.getChild (i);
            const auto& n = notes[(size_t) i];
            auto set = [&] (const juce::Identifier& id, double value)
            {
                if (! v.hasProperty (id) || (double) v[id] != value) v.setProperty (id, value, undo);
            };
            set (ids::start, n.start);       set (ids::end, n.end);       set (ids::centre, n.centre);
            set (ids::newStart, n.newStart); set (ids::newEnd, n.newEnd);
            set (ids::shift, n.shift);       set (ids::drift, n.drift);   set (ids::vibrato, n.vibrato);
            set (ids::transition, n.transition);
            set (ids::gain, n.gainDb);
        }
        if (fresh)
            clip.state.appendChild (tree, um);
        else if (! (bool) tree[ids::on])
            tree.setProperty (ids::on, true, um);   // an edit nobody can hear would be puzzling
    }

    bool ClipPitch::hasEdits (const te::Clip& clip)   { return PitchTracker::anyEdited (notesOf (clip)); }

    bool ClipPitch::isOn (const te::Clip& clip)
    {
        const auto tree = clip.state.getChildWithName (ids::PITCHEDIT);
        return ! tree.isValid() || (bool) tree[ids::on];
    }

    void ClipPitch::setOn (te::Clip& clip, bool on, juce::UndoManager* um)
    {
        if (auto tree = clip.state.getChildWithName (ids::PITCHEDIT); tree.isValid())
            tree.setProperty (ids::on, on, um);
    }

    void ClipPitch::removeEdits (te::Clip& clip, juce::UndoManager* um)
    {
        clip.state.removeChild (clip.state.getChildWithName (ids::PITCHEDIT), um);
    }

    void ClipPitch::forget (juce::ValueTree state)
    {
        state.removeChild (state.getChildWithName (ids::PITCHEDIT), nullptr);
        state.removeProperty (ids::pitchOriginal, nullptr);
    }

    //== files =================================================================
    namespace
    {
        juce::Result readFile (const juce::File& file, juce::AudioBuffer<float>& audio, double& rate)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
            if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 || reader->numChannels == 0)
                return juce::Result::fail ("Aerion cannot read " + file.getFileName() + ".");
            if ((double) reader->lengthInSamples / reader->sampleRate > ClipPitch::maxSeconds + 1.0)
                return juce::Result::fail (file.getFileName() + " is too long for pitch editing.");
            rate = reader->sampleRate;
            audio.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            std::vector<float*> channels;
            for (int c = 0; c < audio.getNumChannels(); ++c) channels.push_back (audio.getWritePointer (c));
            // All channels: AudioFormatReader::read (AudioBuffer) fills two at most.
            if (! reader->read (channels.data(), audio.getNumChannels(), 0, audio.getNumSamples()))
                return juce::Result::fail ("Aerion cannot read " + file.getFileName() + ".");
            return juce::Result::ok();
        }

        juce::Result curveFor (const juce::String& key, const juce::AudioBuffer<float>& audio, double rate,
                               AnalysisCache& cache, Progress& progress, PitchCurve& curve)
        {
            curve = PitchCurve::load (cache.findFile (key, curveName));
            if (curve.isValid())
                return juce::Result::ok();
            curve = PitchTracker::track (audio, rate, &progress);
            if (progress.shouldCancel())
                return juce::Result::ok();
            const auto target = cache.folderFor (key).getChildFile (curveName);
            if (target.getParentDirectory().createDirectory())
                curve.save (target);   // only saves work next time
            return curve.isValid() ? juce::Result::ok() : juce::Result::fail ("Aerion found no sound in this file.");
        }
    }

    juce::Result ClipPitch::analyseFile (const juce::File& file, AnalysisCache& cache, Progress& progress, PitchCurve& curve)
    {
        const auto key = AnalysisCache::keyFor (file);
        if (key.isEmpty())
            return juce::Result::fail ("Aerion cannot read " + file.getFileName() + ".");
        curve = PitchCurve::load (cache.findFile (key, curveName));
        if (curve.isValid())
            return juce::Result::ok();

        progress.set (-1.0, "Reading audio");
        juce::AudioBuffer<float> audio;
        double rate = 0.0;
        if (const auto r = readFile (file, audio, rate); r.failed())
            return r;
        return curveFor (key, audio, rate, cache, progress, curve);
    }

    juce::Result ClipPitch::renderFile (const juce::File& recording, const PitchNotes& notes, const juce::String& name,
                                        AnalysisCache& cache, Progress& progress)
    {
        const auto key = AnalysisCache::keyFor (recording);
        juce::AudioBuffer<float> audio;
        double rate = 0.0;
        if (const auto r = readFile (recording, audio, rate); r.failed())
            return r;
        PitchCurve curve;
        if (const auto r = curveFor (key, audio, rate, cache, progress, curve); r.failed())
            return r;
        audio = PitchTracker::render (audio, rate, curve, notes, &progress);
        if (progress.shouldCancel())
            return juce::Result::ok();

        const auto target = cache.folderFor (key).getChildFile (name);
        const auto cannot = juce::Result::fail ("Aerion could not write " + target.getFullPathName() + ".");
        if (! target.getParentDirectory().createDirectory())
            return cannot;

        // Renamed when complete, so half a file is never played.
        juce::TemporaryFile temp (target);
        {
            std::unique_ptr<juce::OutputStream> stream (temp.getFile().createOutputStream());
            if (stream == nullptr)
                return cannot;
            juce::WavAudioFormat wav;   // 32 bits: JUCE writes IEEE float
            std::unique_ptr<juce::AudioFormatWriter> writer (
                wav.createWriterFor (stream.get(), rate, (unsigned int) audio.getNumChannels(), 32, {}, 0));
            if (writer == nullptr)
                return cannot;
            stream.release();   // the writer owns it now
            if (! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()) || ! writer->flush())
                return cannot;
        }
        return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : cannot;
    }

    juce::String ClipPitch::keyFor (const juce::File& file)
    {
        const auto size = file.getSize(), time = file.getLastModificationTime().toMilliseconds();
        auto& k = keys[file.getFullPathName()];
        if (k.key.isEmpty() || k.size != size || k.time != time)
            k = { size, time, AnalysisCache::keyFor (file) };
        return k.key;
    }

    juce::String ClipPitch::wantedName (te::WaveAudioClip& clip, const juce::File& recording)
    {
        if (! isOn (clip))
            return {};
        const auto notes = notesOf (clip);
        if (! PitchTracker::anyEdited (notes))
            return {};
        const auto key = keyFor (recording);
        if (key.isEmpty())
            return {};
        juce::MemoryOutputStream all;
        all << "1|" << key;   // another number when rendering changes
        for (auto& n : notes)
        {
            // Rounded: a saved project keeps 15 digits, and must find the same file.
            for (double v : { n.start, n.end, n.newStart, n.newEnd }) all.writeInt64 (std::llround (v * 1.0e7));
            for (float v : { n.centre, n.shift, n.drift, n.vibrato, n.transition, n.gainDb }) all.writeInt ((int) std::lround (v * 1.0e4f));
        }
        return renderPrefix + juce::SHA256 (all.getData(), all.getDataSize()).toHexString().substring (0, 24) + ".wav";
    }

    //== work ==================================================================
    ClipPitch::Curve ClipPitch::known (te::WaveAudioClip& clip)
    {
        const auto it = curves.find (keyFor (recordingOf (clip)));
        return it != curves.end() ? it->second : nullptr;
    }

    juce::String ClipPitch::analyse (te::WaveAudioClip& clip, std::function<void (Curve, const juce::String&)> done)
    {
        if (const auto why = problemWith (clip); why.isNotEmpty())
            return why;
        if (auto c = known (clip))
        {
            done (c, {});
            return {};
        }
        const auto file = recordingOf (clip);
        const auto key = keyFor (file);
        auto curve = std::make_shared<PitchCurve>();
        auto& cacheRef = cache;
        service.submit (Job::create ("Find Pitch",
            [file, curve, &cacheRef] (Progress& p) { return analyseFile (file, cacheRef, p, *curve); },
            [self = juce::WeakReference<ClipPitch> (this), key, curve, done = std::move (done)] (Job::State state, const juce::String& error)
            {
                if (self == nullptr) return;
                if (state == Job::State::succeeded) self->curves[key] = curve;
                done (state == Job::State::succeeded ? Curve (curve) : nullptr,
                      state == Job::State::cancelled ? juce::String ("Cancelled.") : error);
            }));
        return {};
    }

    void ClipPitch::setSource (te::WaveAudioClip& clip, const juce::File& file)
    {
        // Follows from the edits, so it is no step of its own to undo.
        clip.state.setProperty (te::IDs::source, file.getFullPathName(), nullptr);
        if (onSourceChanged)
            onSourceChanged (clip);
    }

    void ClipPitch::update()
    {
        auto* edit = getEdit != nullptr ? getEdit() : nullptr;
        if (edit == nullptr)
            return;

        std::set<juce::String> wanted;
        bool started = false;
        for (auto* track : te::getAudioTracks (*edit))
            for (auto* c : track->getClips())
            {
                auto* clip = dynamic_cast<te::WaveAudioClip*> (c);
                if (clip == nullptr || (! clip->state.hasProperty (ids::pitchOriginal) && ! clip->state.getChildWithName (ids::PITCHEDIT).isValid()))
                    continue;

                const auto recording = recordingOf (*clip);
                const auto playing = clip->getSourceFileReference().getFile();
                if (clip->state.hasProperty (ids::pitchOriginal) && playing != recording && ! playing.getFileName().startsWith (renderPrefix))
                {
                    forget (clip->state);   // the clip was given another file
                    continue;
                }

                const auto name = recording.existsAsFile() ? wantedName (*clip, recording) : juce::String();
                if (name.isEmpty())
                {
                    if (clip->state.hasProperty (ids::pitchOriginal) && (recording.existsAsFile() || ! hasEdits (*clip) || ! isOn (*clip)))
                    {
                        clip->state.removeProperty (ids::pitchOriginal, nullptr);
                        if (playing != recording) setSource (*clip, recording);
                    }
                    continue;
                }

                wanted.insert (name);
                if (playing.getFileName() == name && playing.existsAsFile())
                    continue;

                clip->state.setProperty (ids::pitchOriginal, recording.getFullPathName(), nullptr);
                if (const auto made = cache.findFile (keyFor (recording), name); made.existsAsFile())
                {
                    setSource (*clip, made);
                    continue;
                }
                if (! playing.existsAsFile())
                    setSource (*clip, recording);   // better than silence until the render is there
                if (pending.count (name) > 0 || failed.count (name) > 0)
                    continue;

                auto& cacheRef = cache;
                started = true;
                pending[name] = Job::create ("Pitch Edits",
                    [recording, notes = notesOf (*clip), name, &cacheRef] (Progress& p) { return renderFile (recording, notes, name, cacheRef, p); },
                    [self = juce::WeakReference<ClipPitch> (this), name] (Job::State state, const juce::String& error)
                    {
                        if (self == nullptr) return;
                        self->pending.erase (name);
                        if (state == Job::State::failed)
                        {
                            self->failed.insert (name);
                            if (self->onProblem) self->onProblem (error);
                        }
                        self->update();
                        if (self->onProgress) self->onProgress();
                    });
                service.submit (pending[name]);
            }

        for (auto& [name, job] : pending)
            if (wanted.count (name) == 0)
                job->cancel();
        if (started && onProgress)
            onProgress();
    }

    bool ClipPitch::isUpdating (te::WaveAudioClip& clip)
    {
        return ! pending.empty() && pending.count (wantedName (clip, recordingOf (clip))) > 0;
    }
}
