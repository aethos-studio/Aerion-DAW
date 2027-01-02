#include "StemSeparator.h"
#include "Worker.h"

namespace Aerion::AI
{
    namespace
    {
        // torch's "reflect" padding: the edge sample is not repeated.
        inline int reflect (int i, int n) noexcept
        {
            if (i < 0)   i = -i;
            if (i >= n)  i = 2 * (n - 1) - i;
            return i;
        }

        // torch.hann_window (periodic).
        const std::vector<float>& hann()
        {
            static const std::vector<float> w = []
            {
                std::vector<float> v ((size_t) StemSeparator::fftSize);
                for (int k = 0; k < StemSeparator::fftSize; ++k)
                    v[(size_t) k] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) k
                                                             / (float) StemSeparator::fftSize);
                return v;
            }();
            return w;
        }

        constexpr int fftOrder   = 12;                              // 4096
        constexpr int padSamples = StemSeparator::hopSize / 2 * 3;  // HTDemucs._spec's re-padding
        constexpr int centre     = StemSeparator::fftSize / 2;      // torch.stft (center=True)
        const float   normalise  = 1.0f / std::sqrt ((float) StemSeparator::fftSize); // normalized=True
    }

    // HTDemucs._spec: reflect-pad by 1.5 hops so the frames line up with the
    // time branch, STFT with centre padding, then keep frames 2 .. 2+T and
    // drop the Nyquist bin.
    void StemSeparator::forward (const float* const* channels, int length, float* mag)
    {
        const int T  = framesFor (length);
        const int pl = T * hopSize + 2 * padSamples;   // after the 1.5-hop padding
        const auto& w = hann();
        juce::dsp::FFT fft (fftOrder);
        std::vector<float> padded ((size_t) (pl + fftSize)), buf ((size_t) fftSize * 2);

        for (int c = 0; c < 2; ++c)
        {
            const float* x = channels[c];
            for (int j = 0; j < pl + fftSize; ++j)
                padded[(size_t) j] = x[reflect (reflect (j - centre, pl) - padSamples, length)];

            float* re = mag + (size_t) (c * 2)     * bins * T;
            float* im = mag + (size_t) (c * 2 + 1) * bins * T;

            for (int f = 0; f < T; ++f)
            {
                const float* frame = padded.data() + (size_t) (f + 2) * hopSize;
                for (int k = 0; k < fftSize; ++k)
                    buf[(size_t) k] = frame[k] * w[(size_t) k];
                std::fill (buf.begin() + fftSize, buf.end(), 0.0f);
                fft.performRealOnlyForwardTransform (buf.data(), true);

                for (int b = 0; b < bins; ++b)
                {
                    re[(size_t) b * T + f] = buf[(size_t) b * 2]     * normalise;
                    im[(size_t) b * T + f] = buf[(size_t) b * 2 + 1] * normalise;
                }
            }
        }
    }

    // HTDemucs._ispec: put the Nyquist bin and the 2 + 2 outer frames back
    // (as zeros), iSTFT with overlap-add divided by the summed squared window,
    // then cut the 1.5-hop padding off again.
    void StemSeparator::inverseAdd (const float* spec, int length, float* const* out)
    {
        const int T = framesFor (length);
        const int totalFrames = T + 4;
        const int olaLength = fftSize + hopSize * (totalFrames - 1);
        const int first = centre + padSamples;         // output sample 0 in the OLA buffer
        const auto& w = hann();
        juce::dsp::FFT fft (fftOrder);

        std::vector<float> envelope ((size_t) olaLength, 0.0f);
        for (int t = 0; t < totalFrames; ++t)
            for (int k = 0; k < fftSize; ++k)
                envelope[(size_t) (t * hopSize + k)] += w[(size_t) k] * w[(size_t) k];

        std::vector<float> ola ((size_t) olaLength), buf ((size_t) fftSize * 2);

        for (int c = 0; c < 2; ++c)
        {
            std::fill (ola.begin(), ola.end(), 0.0f);
            const float* re = spec + (size_t) (c * 2)     * bins * T;
            const float* im = spec + (size_t) (c * 2 + 1) * bins * T;

            for (int f = 0; f < T; ++f)
            {
                // The full spectrum, mirrored, so every FFT engine reads it the same way.
                for (int b = 0; b < bins; ++b)
                {
                    buf[(size_t) b * 2]     = re[(size_t) b * T + f];
                    buf[(size_t) b * 2 + 1] = im[(size_t) b * T + f];
                }
                buf[(size_t) bins * 2] = buf[(size_t) bins * 2 + 1] = 0.0f;
                for (int b = bins + 1; b < fftSize; ++b)
                {
                    buf[(size_t) b * 2]     =  buf[(size_t) (fftSize - b) * 2];
                    buf[(size_t) b * 2 + 1] = -buf[(size_t) (fftSize - b) * 2 + 1];
                }
                fft.performRealOnlyInverseTransform (buf.data());   // scaled by 1 / N

                float* dst = ola.data() + (size_t) (f + 2) * hopSize;
                const float g = 1.0f / normalise;                    // undo normalized=True
                for (int k = 0; k < fftSize; ++k)
                    dst[k] += buf[(size_t) k] * g * w[(size_t) k];
            }

            float* y = out[c];
            for (int n = 0; n < length; ++n)
            {
                const auto j = (size_t) (first + n);
                y[n] += envelope[j] > 1.0e-11f ? ola[j] / envelope[j] : 0.0f;
            }
        }
    }

    juce::AudioBuffer<float> StemSeparator::resample (const juce::AudioBuffer<float>& audio,
                                                      double from, double to, int outLength)
    {
        const int channels = audio.getNumChannels(), length = audio.getNumSamples();
        if (outLength <= 0)
            outLength = (int) std::llround ((double) length * to / juce::jmax (1.0, from));
        juce::AudioBuffer<float> out (juce::jmax (1, channels), juce::jmax (0, outLength));
        out.clear();
        if (channels <= 0 || length <= 0 || outLength <= 0 || from <= 0.0 || to <= 0.0)
            return out;

        if (std::abs (from - to) < 0.5)
        {
            for (int c = 0; c < channels; ++c)
                out.copyFrom (c, 0, audio, c, 0, juce::jmin (length, outLength));
            return out;
        }

        auto lowpass = [] (float* data, int n, double cutoff, double rate)
        {
            auto sections = juce::dsp::FilterDesign<float>::designIIRLowpassHighOrderButterworthMethod (
                (float) cutoff, rate, 8);
            for (int pass = 0; pass < 2; ++pass)
            {
                for (auto* coeffs : sections)
                {
                    juce::dsp::IIR::Filter<float> filter (coeffs);
                    for (int i = 0; i < n; ++i)
                        data[i] = filter.processSample (data[i]);
                }
                std::reverse (data, data + n);
            }
        };

        const double ratio = from / to;
        std::vector<float> in;
        for (int c = 0; c < channels; ++c)
        {
            in.assign (audio.getReadPointer (c), audio.getReadPointer (c) + length);
            if (from > to)
                lowpass (in.data(), length, 0.45 * to, from);   // nothing above the new Nyquist
            in.resize ((size_t) length + 8, 0.0f);              // the interpolator's look-ahead

            // The interpolator lags by its base latency (2 input samples); starting
            // that far in puts the output on the input's time grid.
            constexpr int latency = 2;
            juce::LagrangeInterpolator interpolator;
            const int produced = juce::jmin (outLength, (int) std::floor ((double) length / ratio));
            interpolator.process (ratio, in.data() + latency, out.getWritePointer (c), produced);
            if (from < to)
                lowpass (out.getWritePointer (c), outLength, 0.45 * from, to);   // the interpolation's images
        }
        return out;
    }

   #if AERION_LOCAL_AI
    StemSeparator::StemSeparator (const juce::File& modelFile, int threads)
        : session (modelFile, threads)
    {
        auto shapeOf = [this] (size_t input)
        {
            return session.get().GetInputTypeInfo (input).GetTensorTypeAndShapeInfo().GetShape();
        };
        const auto mixShape = shapeOf (0);
        const auto magShape = shapeOf (1);
        if (mixShape.size() != 3 || magShape.size() != 4 || mixShape[1] != 2 || magShape[2] != bins)
            throw std::runtime_error ("This is not an HTDemucs model Aerion can run.");

        segment = (int) mixShape[2];
        frames  = (int) magShape[3];
        if (frames != framesFor (segment))
            throw std::runtime_error ("The model's spectrogram does not match its segment length.");

        const auto specShape = session.get().GetOutputTypeInfo (0).GetTensorTypeAndShapeInfo().GetShape();
        sources = specShape.size() == 5 ? (int) specShape[1] : 4;
    }

    int StemSeparator::defaultLanes()
    {
        // 16 GB machines report a little less.
        return juce::SystemStats::getNumPhysicalCpus() >= 6 && juce::SystemStats::getMemorySizeInMegabytes() >= 15000 ? 2 : 1;
    }

    std::vector<juce::AudioBuffer<float>> StemSeparator::separate (const juce::AudioBuffer<float>& mix,
                                                                   Progress* progress, double overlap, int lanes)
    {
        const int total = mix.getNumSamples();
        const int stride = (int) ((1.0 - juce::jlimit (0.0, 0.5, overlap)) * segment);   // apply_model's overlap

        // apply_model's triangle weights, peak 1.
        std::vector<float> weight ((size_t) segment);
        {
            const int half = segment / 2;
            for (int i = 0; i < segment; ++i)
                weight[(size_t) i] = (float) (i < half ? i + 1 : segment - i);
            const float peak = *std::max_element (weight.begin(), weight.end());
            for (auto& v : weight)
                v /= peak;
        }

        std::vector<juce::AudioBuffer<float>> result;
        for (int s = 0; s < sources; ++s)
        {
            result.emplace_back (2, total);
            result.back().clear();
        }
        std::vector<float> weightSum ((size_t) total, 0.0f);

        const int chunks = total > 0 ? (total + stride - 1) / stride : 0;
        std::atomic<int> next { 0 };
        std::atomic<bool> stop { false };
        std::mutex joining;
        int finished = 0;
        std::exception_ptr failure;

        // One lane: takes the next segment until none is left.
        const auto work = [&]
        {
            std::vector<float> input ((size_t) segment * 2), mag ((size_t) 4 * bins * frames);
            std::vector<float> waves ((size_t) sources * 2 * segment);
            auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
            const std::array<int64_t, 3> mixDims { 1, 2, segment };
            const std::array<int64_t, 4> magDims { 1, 4, bins, frames };
            const std::vector<const char*> inNames  { "mix", "mag" };
            const std::vector<const char*> outNames { "spec", "wave" };

            for (int k = next++; k < chunks; k = next++)
            {
                if (stop.load() || (progress != nullptr && progress->shouldCancel()))
                    return;

                // TensorChunk.padded: a short last chunk takes audio from before it
                // and zeros after the end, so the model always sees a full segment.
                const int offset = k * stride;
                const int chunkLength = std::min (segment, total - offset);
                const int delta = segment - chunkLength;
                const int start = offset - delta / 2;
                std::fill (input.begin(), input.end(), 0.0f);
                for (int c = 0; c < 2; ++c)
                {
                    const float* src = mix.getReadPointer (std::min (c, mix.getNumChannels() - 1));
                    for (int i = std::max (0, -start); i < segment && start + i < total; ++i)
                        input[(size_t) (c * segment + i)] = src[start + i];
                }

                const float* channels[] = { input.data(), input.data() + segment };
                forward (channels, segment, mag.data());

                std::vector<Ort::Value> inputs;
                inputs.push_back (Ort::Value::CreateTensor<float> (memory, input.data(), input.size(),
                                                                   mixDims.data(), mixDims.size()));
                inputs.push_back (Ort::Value::CreateTensor<float> (memory, mag.data(), mag.size(),
                                                                   magDims.data(), magDims.size()));
                std::vector<Ort::Value> outputs;
                try
                {
                    outputs = session.run (inNames, inputs, outNames, progress);
                }
                catch (...)
                {
                    if (stop.load() || (progress != nullptr && progress->shouldCancel()))
                        return;
                    throw;
                }

                const float* specOut = outputs[0].GetTensorData<float>();
                const float* waveOut = outputs[1].GetTensorData<float>();
                const int trim = delta / 2;                    // center_trim

                for (int s = 0; s < sources; ++s)
                {
                    float* wave = waves.data() + (size_t) s * 2 * segment;
                    std::copy_n (waveOut + (size_t) s * 2 * segment, (size_t) 2 * segment, wave);
                    float* outChannels[] = { wave, wave + segment };
                    inverseAdd (specOut + (size_t) s * 4 * bins * frames, segment, outChannels);
                }

                // At most two segments share a sample, so the order they are added in
                // changes nothing.
                const std::scoped_lock sl (joining);
                for (int s = 0; s < sources; ++s)
                    for (int c = 0; c < 2; ++c)
                    {
                        float* dst = result[(size_t) s].getWritePointer (c, offset);
                        const float* src = waves.data() + (size_t) (s * 2 + c) * segment + trim;
                        for (int i = 0; i < chunkLength; ++i)
                            dst[i] += weight[(size_t) i] * src[i];
                    }
                for (int i = 0; i < chunkLength; ++i)
                    weightSum[(size_t) (offset + i)] += weight[(size_t) i];

                ++finished;
                if (progress != nullptr)
                    progress->set ((double) finished / chunks, "Separating stems");
            }
        };

        const auto lane = [&]
        {
            try
            {
                work();
            }
            catch (...)
            {
                const std::scoped_lock sl (joining);
                if (failure == nullptr)
                    failure = std::current_exception();
                stop.store (true);
            }
        };

        {
            std::vector<std::unique_ptr<Worker>> others;
            for (int i = 1; i < juce::jmin (lanes, chunks); ++i)
                others.push_back (std::make_unique<Worker> (lane));
            lane();
        }   // waits for the others
        if (failure != nullptr)
            std::rethrow_exception (failure);
        if (progress != nullptr && progress->shouldCancel())
            return {};

        for (auto& buffer : result)
            for (int c = 0; c < 2; ++c)
            {
                float* d = buffer.getWritePointer (c);
                for (int i = 0; i < total; ++i)
                    d[i] /= weightSum[(size_t) i];
            }
        return result;
    }
   #endif
}
