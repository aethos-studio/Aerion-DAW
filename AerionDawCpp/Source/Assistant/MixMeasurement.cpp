#include "MixMeasurement.h"
#include "../AudioEngine.h"
#include "../Audio/LoudnessMeter.h"
#include "../Export/MixdownExportJob.h"

namespace te = tracktion;

namespace Aerion::Assistant
{
    MixStats measure (juce::AudioFormatReader& reader)
    {
        constexpr int order = 12, size = 1 << order;
        const int channels = juce::jlimit (1, 2, (int) reader.numChannels);

        LoudnessAnalyser analyser;
        analyser.prepare (reader.sampleRate, channels);
        LoudnessMeter meter;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        std::vector<float> data ((size_t) size * 2);
        juce::AudioBuffer<float> block (channels, size);

        double ll = 0, rr = 0, lr = 0, bands[MixStats::kBands] {};
        float peak = 0;
        MixStats out;
        out.loudestLufs = -200.0;

        for (juce::int64 pos = 0; pos < reader.lengthInSamples; pos += size)
        {
            const int n = (int) juce::jmin ((juce::int64) size, reader.lengthInSamples - pos);
            block.clear();
            reader.read (&block, 0, n, pos, true, true);
            const auto* l = block.getReadPointer (0);
            const auto* r = block.getReadPointer (channels - 1);

            analyser.process (block.getArrayOfReadPointers(), channels, n);
            meter.update (analyser, true);
            if (pos + n >= (juce::int64) (reader.sampleRate * 3.0))
                out.loudestLufs = juce::jmax (out.loudestLufs, (double) meter.getReadings().shortTerm);
            peak = juce::jmax (peak, block.getMagnitude (0, n));
            for (int i = 0; i < n; ++i)
            {
                ll += (double) l[i] * l[i];
                rr += (double) r[i] * r[i];
                lr += (double) l[i] * r[i];
            }

            for (int c = 0; c < channels; ++c)
            {
                std::fill (data.begin(), data.end(), 0.0f);
                std::copy_n (block.getReadPointer (c), size, data.begin());
                window.multiplyWithWindowingTable (data.data(), (size_t) size);
                fft.performFrequencyOnlyForwardTransform (data.data(), true);
                for (int bin = 1; bin <= size / 2; ++bin)
                {
                    const double hz = bin * reader.sampleRate / size;
                    for (int b = 0; b < MixStats::kBands; ++b)
                        if (hz >= MixStats::kEdges[b] && hz < MixStats::kEdges[b + 1])
                            bands[b] += (double) data[(size_t) bin] * data[(size_t) bin];
                }
            }
        }

        if (peak < juce::Decibels::decibelsToGain (-90.0f))
            return out;

        auto db = [] (double power)   { return power > 1.0e-10 ? 10.0 * std::log10 (power) : -100.0; };
        const auto& readings = meter.getReadings();
        auto finite = [] (double v)   { return std::isfinite (v) ? juce::jmax (-100.0, v) : -100.0; };

        out.silent = false;
        out.lufs = finite (readings.integrated);
        out.loudestLufs = juce::jmax (finite (out.loudestLufs), out.lufs);   // shorter than 3 s: the whole
        out.truePeakDb = finite (readings.truePeakDb);
        const double meanSquare = (ll + rr) / (2.0 * (double) reader.lengthInSamples);
        out.crestDb = juce::Decibels::gainToDecibels ((double) peak) - db (meanSquare);
        out.correlation = ll > 0.0 && rr > 0.0 ? lr / std::sqrt (ll * rr) : 1.0;
        const double mid = ll + rr + 2.0 * lr, side = ll + rr - 2.0 * lr;
        out.widthDb = mid > 0.0 ? juce::jlimit (-100.0, 100.0, db (juce::jmax (0.0, side) / mid)) : 100.0;

        double total = 0;
        for (auto b : bands)
            total += b;
        for (int b = 0; b < MixStats::kBands; ++b)
            out.bandDb[b] = total > 0.0 ? db (bands[b] / total) : -100.0;
        return out;
    }

    namespace
    {
        class Measurement : public MixdownExportJob::Listener, public std::enable_shared_from_this<Measurement>
        {
        public:
            Measurement (AudioEngineManager& e, std::vector<int> t, te::TimeRange r, std::function<void (const Measured&)> d)
                : engine (e), targets (std::move (t)), range (r), done (std::move (d))
            {
            }

            ~Measurement() override   { job.reset(); }   // joins the render before its copy and file go

            void start()
            {
                // Plugins open a second time for this, as they do for an export.
                auto& edit = engine.getEdit();
                edit.flushState();
                copy = AudioEngineManager::loadEdit (engine.getEngine(), edit.state.createCopy(), te::Edit::forRendering);
                if (copy != nullptr)   // what is soloed for a listen says nothing about the mix
                    for (auto* t : te::getAllTracks (*copy))
                        t->setSolo (false);
                next();
            }

        private:
            void exportProgress (float) override {}

            void exportFinished (const MixdownExportJob::Result& r) override
            {
                // Not from inside the job's own callback: it is about to be deleted.
                juce::MessageManager::callAsync ([weak = weak_from_this(), r]
                {
                    if (auto self = weak.lock())
                        self->rendered (r);
                });
            }

            void rendered (const MixdownExportJob::Result& r)
            {
                job.reset();
                std::unique_ptr<juce::AudioFormatReader> reader;
                if (r.ok)
                    reader.reset (juce::WavAudioFormat().createReaderFor (file.getFile().createInputStream().release(), true));
                if (reader == nullptr)
                    return finish (r.error.isNotEmpty() ? r.error : juce::String ("The rendered audio could not be read."));
                result.stats.push_back (measure (*reader));
                reader.reset();
                next();
            }

            void next()
            {
                if (copy == nullptr)
                    return finish ("The project could not be rendered.");
                if (result.stats.size() == targets.size())
                    return finish ({});

                file.getFile().deleteFile();
                job = std::make_unique<MixdownExportJob> (engine.getEngine(), *copy, file.getFile(), range, 48000.0, 2, 0,
                                                          targets[result.stats.size()], false);
                job->useFloatSamples();   // levels above 0 dB must be seen, not cut off
                job->addListener (this);
                job->start();
            }

            void finish (const juce::String& error)
            {
                result.error = error;
                const auto keep = shared_from_this();
                if (engine.activeMeasurement == keep)
                    engine.activeMeasurement = nullptr;
                done (result);
            }

            AudioEngineManager& engine;
            const std::vector<int> targets;
            const te::TimeRange range;
            const std::function<void (const Measured&)> done;
            Measured result;
            juce::TemporaryFile file { ".wav" };
            std::unique_ptr<te::Edit> copy;
            std::unique_ptr<MixdownExportJob> job;
        };
    }

    void measureMix (AudioEngineManager& engine, const std::vector<int>& targets, double start, double end,
                     std::function<void (const Measured&)> done)
    {
        auto m = std::make_shared<Measurement> (engine, targets, te::TimeRange (te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (end)),
                                                std::move (done));
        engine.activeMeasurement = m;
        m->start();
    }
}
