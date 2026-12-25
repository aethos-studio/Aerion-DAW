// AerionStemSpike: the Stem Separation go / no-go spike (Milestone 7, A0).
//
//   AerionStemSpike --model htdemucs.onnx --in song.wav --out <folder>
//                   [--ref <folder with ref_drums.wav ...>] [--threads N]
//
// Separates the file with Aerion's own STFT, segmenting and ONNX Runtime, and
// reports what Documentation/LOCAL_AI_SPIKE.md records: model load time, time
// against real time, peak memory, how closely the stems sum back to the mix,
// and (with --ref) how closely each stem matches demucs in PyTorch
// (Tools/LocalAI/export_htdemucs.py --check writes those).

#include <JuceHeader.h>
#include "../AI/StemSeparator.h"

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <psapi.h>
 #pragma comment (lib, "psapi.lib")
#else
 #include <sys/resource.h>
#endif

using Aerion::AI::StemSeparator;

namespace
{
    double peakMemoryMB()
    {
       #if JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS pmc {};
        if (GetProcessMemoryInfo (GetCurrentProcess(), &pmc, sizeof (pmc)))
            return (double) pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
        return 0.0;
       #else
        rusage usage {};
        getrusage (RUSAGE_SELF, &usage);
        return (double) usage.ru_maxrss / (1024.0 * 1024.0);   // bytes on macOS
       #endif
    }

    juce::String arg (const juce::StringArray& args, const juce::String& name, const juce::String& fallback = {})
    {
        const int i = args.indexOf (name);
        return i >= 0 && i + 1 < args.size() ? args[i + 1] : fallback;
    }

    bool readStereo44k (const juce::File& file, juce::AudioBuffer<float>& out)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
            return false;

        const int length = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> raw (2, length);
        reader->read (&raw, 0, length, 0, true, reader->numChannels > 1);
        if (reader->numChannels == 1)
            raw.copyFrom (1, 0, raw, 0, 0, length);

        const double ratio = reader->sampleRate / StemSeparator::sampleRate;
        if (std::abs (ratio - 1.0) < 1.0e-9)
        {
            out = std::move (raw);
            return true;
        }
        const int outLength = (int) std::ceil (length / ratio);
        out.setSize (2, outLength);
        for (int c = 0; c < 2; ++c)
        {
            juce::LagrangeInterpolator interpolator;
            interpolator.process (ratio, raw.getReadPointer (c), out.getWritePointer (c), outLength,
                                  length, 0);
        }
        std::cout << "resampled from " << reader->sampleRate << " Hz\n";
        return true;
    }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        auto stream = file.createOutputStream();
        if (stream == nullptr)
            return false;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), StemSeparator::sampleRate,
                                                                              2, 32, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release();   // the writer owns it now
        return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    double energy (const juce::AudioBuffer<float>& b, int length)
    {
        double e = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
                e += (double) b.getSample (c, i) * b.getSample (c, i);
        return e;
    }

    double db (double ratio)   { return 10.0 * std::log10 (std::max (ratio, 1.0e-30)); }

    // istft (stft (x)) should give x back: checks the C++ STFT on its own.
    double roundTripErrorDb (const juce::AudioBuffer<float>& mix, int segment)
    {
        juce::AudioBuffer<float> in (2, segment), back (2, segment);
        in.clear();
        back.clear();
        for (int c = 0; c < 2; ++c)
            in.copyFrom (c, 0, mix, c, 0, std::min (segment, mix.getNumSamples()));
        std::vector<float> mag ((size_t) 4 * StemSeparator::bins * StemSeparator::framesFor (segment));
        StemSeparator::forward (in.getArrayOfReadPointers(), segment, mag.data());
        StemSeparator::inverseAdd (mag.data(), segment, back.getArrayOfWritePointers());
        juce::AudioBuffer<float> diff (back);
        for (int c = 0; c < 2; ++c)
            diff.addFrom (c, 0, in, c, 0, segment, -1.0f);
        // HTDemucs drops the outer two frames on each side, so only the
        // inside of a segment comes back exactly (the overlap covers the rest).
        const int edge = StemSeparator::fftSize;
        double e = 0.0, ref = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = edge; i < segment - edge; ++i)
            {
                e   += (double) diff.getSample (c, i) * diff.getSample (c, i);
                ref += (double) in.getSample (c, i) * in.getSample (c, i);
            }
        return db (e / std::max (ref, 1.0e-30));
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;   // AudioFormatManager wants a message manager on some platforms
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    const juce::File model (arg (args, "--model")), input (arg (args, "--in")), out (arg (args, "--out"));
    const juce::String refFolder = arg (args, "--ref");
    const int threads = arg (args, "--threads", "0").getIntValue();
    const double overlap = arg (args, "--overlap", juce::String (StemSeparator::defaultOverlap)).getDoubleValue();
    if (! model.existsAsFile() || ! input.existsAsFile() || out == juce::File())
    {
        std::cout << "usage: AerionStemSpike --model htdemucs.onnx --in song.wav --out <folder> [--ref <folder>] [--threads N] [--overlap 0.25]\n";
        return 2;
    }
    out.createDirectory();

    const auto& runtime = Aerion::AI::OnnxRuntime::load();
    if (! runtime.available)
    {
        std::cout << "ONNX Runtime not available: " << runtime.error << "\n";
        return 1;
    }
    std::cout << "ONNX Runtime " << runtime.version << "\n";

    juce::AudioBuffer<float> mix;
    if (! readStereo44k (input, mix))
    {
        std::cout << "cannot read " << input.getFullPathName() << "\n";
        return 1;
    }
    const int length = mix.getNumSamples();
    const double seconds = length / StemSeparator::sampleRate;
    std::cout << "input " << input.getFileName() << ": " << juce::String (seconds, 2) << " s\n";

    try
    {
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        const int threadCount = threads > 0 ? threads : Aerion::AI::OnnxSession::defaultThreadCount();
        StemSeparator separator (model, threadCount);
        auto t1 = juce::Time::getMillisecondCounterHiRes();
        std::cout << "model " << model.getFileName() << " (" << juce::File::descriptionOfSizeInBytes (model.getSize())
                  << "), segment " << separator.segmentLength() << " samples, " << threadCount
                  << " threads, loaded in " << juce::String ((t1 - t0) / 1000.0, 2) << " s\n";

        std::cout << "STFT round trip error: " << juce::String (roundTripErrorDb (mix, separator.segmentLength()), 1) << " dB\n";

        Aerion::AI::Progress progress;
        progress.onChange = [&progress]
        {
            std::cout << "\r  " << juce::roundToInt (progress.getFraction() * 100.0) << " %   " << std::flush;
        };
        t0 = juce::Time::getMillisecondCounterHiRes();
        auto stems = separator.separate (mix, &progress, overlap);
        t1 = juce::Time::getMillisecondCounterHiRes();
        const double took = (t1 - t0) / 1000.0;
        std::cout << "\nseparated in " << juce::String (took, 2) << " s = " << juce::String (took / seconds, 3)
                  << " x real time; peak memory " << juce::String (peakMemoryMB(), 0) << " MB\n";

        const auto names = StemSeparator::sourceNames();
        juce::AudioBuffer<float> sum (2, length);
        sum.clear();
        for (size_t s = 0; s < stems.size(); ++s)
        {
            writeWav (out.getChildFile (names[(int) s].toLowerCase() + ".wav"), stems[s]);
            for (int c = 0; c < 2; ++c)
                sum.addFrom (c, 0, stems[s], c, 0, length);
        }
        for (int c = 0; c < 2; ++c)
            sum.addFrom (c, 0, mix, c, 0, length, -1.0f);
        std::cout << "stems summed against the mix: residual " << juce::String (db (energy (sum, length) / energy (mix, length)), 1)
                  << " dB\n";

        if (refFolder.isNotEmpty())
        {
            for (size_t s = 0; s < stems.size(); ++s)
            {
                juce::AudioBuffer<float> ref;
                const auto file = juce::File (refFolder).getChildFile ("ref_" + names[(int) s].toLowerCase() + ".wav");
                if (! readStereo44k (file, ref))
                    continue;
                const int n = std::min (length, ref.getNumSamples());
                juce::AudioBuffer<float> diff (2, n);
                for (int c = 0; c < 2; ++c)
                {
                    diff.copyFrom (c, 0, ref, c, 0, n);
                    diff.addFrom (c, 0, stems[s], c, 0, n, -1.0f);
                }
                std::cout << "  " << names[(int) s] << ": matches PyTorch to "
                          << juce::String (db (energy (ref, n) / std::max (energy (diff, n), 1.0e-30)), 1)
                          << " dB SDR\n";
            }
        }
    }
    catch (const std::exception& e)
    {
        std::cout << "failed: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
