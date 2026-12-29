#pragma once
#include <JuceHeader.h>
#if AETHERIS_PLUGINS
 #include "../SuitePlugins/Shared.h"
#endif

#include <atomic>
#include <map>
#include <vector>

// The recorded sounds of the Aetheris Suite: drums and bass, each hit at several
// strengths and several times. AerionBench --make-sounds makes the files.
namespace Devices
{
/** One drum, or one bass technique: every strength and take in one file. */
struct Recording : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Recording>;

    struct Take  { int start = 0, length = 0; float cents = 0; int loopStart = 0, loopEnd = 0; };   // cents: how sharp it was played
    /** Takes that are equally strong, and at the same note. */
    struct Layer { int note = 0; float level = 0; std::vector<Take> takes; };

    juce::String name;
    int channels = 1;
    double rate = 44100;
    std::vector<juce::int16> data;   // interleaved
    std::vector<Layer> layers;       // by note, then from soft to loud
    bool found = false;              // written before `ready`
    std::atomic<bool> ready { false };

    /** Audio thread: the layer nearest to `db` below the loudest at a note. */
    const Layer* layerFor (int note, float db) const noexcept
    {
        const Layer* best = nullptr;
        int nearest = 1000;
        for (auto& l : layers) nearest = juce::jmin (nearest, std::abs (l.note - note));
        for (auto& l : layers)
            if (std::abs (l.note - note) == nearest && (best == nullptr || std::abs (l.level - db) < std::abs (best->level - db)))
                best = &l;
        return best;
    }

    /** One channel at a position between samples. */
    float at (const Take& t, int channel, int i, float frac) const noexcept
    {
        auto s = [&] (int k) { return k < 0 || k >= t.length ? 0.0f : (float) data[(size_t) ((t.start + k) * channels + channel)]; };
        const float y0 = s (i - 1), y1 = s (i), y2 = s (i + 1), y3 = s (i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return (((c3 * frac + c2) * frac + c1) * frac + y1) * (1.0f / 32768.0f);
    }
};

/** Loads recordings in the background and shares them between plugins. */
class RecordingLibrary
{
public:
    /** Any thread but the audio thread. Returns at once; the sound is there
        when `ready` is set, and stays loaded while somebody holds it. */
    Recording::Ptr get (const juce::String& name)
    {
        const juce::ScopedLock sl (lock);
        for (auto it = loaded.begin(); it != loaded.end();)
            it = it->first != name && it->second->ready && it->second->getReferenceCount() == 1 ? loaded.erase (it) : std::next (it);

        auto& r = loaded[name];
        if (r == nullptr)
        {
            r = new Recording();
            r->name = name;
            pool.addJob ([p = r] { read (*p); p->ready.store (true, std::memory_order_release); });
        }
        return r;
    }

    static void wait (const Recording& r)   { while (! r.ready.load (std::memory_order_acquire)) juce::Thread::sleep (2); }

    /** Tests: somewhere else. */
    inline static juce::File otherFolder;
    static juce::File folder()
    {
        if (otherFolder != juce::File()) return otherFolder;
       #if AETHERIS_PLUGINS   // the VST3 versions (Source/SuitePlugins)
        return Shared::sounds();
       #else
       #if JUCE_MAC
        const auto own = juce::File::getSpecialLocation (juce::File::currentApplicationFile).getChildFile ("Contents/Resources/Sounds");
       #else
        const auto own = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("Sounds");
       #endif
       #ifdef AERION_SOUNDS_DIR   // tests and bench; the variable tries a computer without the recordings, as in CI
        if (juce::SystemStats::getEnvironmentVariable ("AERION_NO_SOUNDS", {}).isNotEmpty()) return juce::File (AERION_SOUNDS_DIR).getSiblingFile ("no-sounds");
        if (! own.isDirectory()) return juce::File (AERION_SOUNDS_DIR);
       #endif
        return own;
       #endif
    }
    static bool installed()   { return folder().getChildFile ("sounds.json").existsAsFile(); }

private:
    static void read (Recording& r)
    {
        const auto entry = juce::JSON::parse (folder().getChildFile ("sounds.json"))[juce::Identifier (r.name)];
        auto* layers = entry["layers"].getArray();
        std::unique_ptr<juce::AudioFormatReader> reader;
        if (auto in = folder().getChildFile (r.name + ".flac").createInputStream())
            reader.reset (juce::FlacAudioFormat().createReaderFor (in.release(), true));
        if (layers == nullptr || reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 200000000) return;

        const int total = (int) reader->lengthInSamples;
        r.channels = (int) reader->numChannels;
        r.rate = reader->sampleRate;
        r.data.resize ((size_t) total * (size_t) r.channels);
        juce::AudioBuffer<float> part (r.channels, 1 << 16);
        for (int at = 0; at < total; at += part.getNumSamples())
        {
            const int n = juce::jmin (part.getNumSamples(), total - at);
            if (! reader->read (part.getArrayOfWritePointers(), r.channels, at, n)) return;
            for (int c = 0; c < r.channels; ++c)
                for (int i = 0; i < n; ++i)
                    r.data[(size_t) ((at + i) * r.channels + c)] = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (part.getSample (c, i) * 32768.0f));
        }
        for (auto& l : *layers)
        {
            Recording::Layer layer { (int) l["note"], (float) (double) l["level"], {} };
            if (auto* takes = l["takes"].getArray())
                for (auto& t : *takes)
                    if (const int start = t[0], length = t[1]; start >= 0 && length > 0 && start <= total - length)
                    {
                        Recording::Take take { start, length, (float) (double) t[2] };
                        if (const int from = t.size() > 4 ? (int) t[3] : 0, to = t.size() > 4 ? (int) t[4] : 0; from >= 0 && to > from && to <= length) { take.loopStart = from; take.loopEnd = to; }
                        layer.takes.push_back (take);
                    }
            if (! layer.takes.empty()) r.layers.push_back (std::move (layer));
        }
        r.found = ! r.layers.empty();
    }

    juce::CriticalSection lock;
    std::map<juce::String, Recording::Ptr> loaded;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (juce::jlimit (1, 4, juce::SystemStats::getNumCpus() / 2)) };
};
}
