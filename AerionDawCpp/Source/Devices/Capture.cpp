#include "Capture.h"

#if JUCE_MSVC
 #pragma warning (push, 0)
#endif
#include "CaptureJson.h"
#include "NAM/get_dsp.h"
#if JUCE_MSVC
 #pragma warning (pop)
#endif

#include <cmath>
#include <vector>

namespace Devices
{
namespace
{
    /** Changes the sample rate of a stream. Output k is the input at time
        k * step, known as soon as `half` more samples have come in. */
    struct Resampler
    {
        static constexpr int kPhases = 256, kSide = 16;
        std::vector<float> table, ring;
        int half = 0, mask = 0;
        juce::int64 come = 0, gone = 0;   // samples in and out so far
        double step = 1;

        void prepare (double from, double to)
        {
            step = from / to;
            const double band = juce::jmin (1.0, to / from);   // the lower of the two rates sets the limit
            half = (int) std::ceil (kSide / band);
            table.assign ((size_t) ((kPhases + 1) * 2 * half), 0.0f);
            for (int p = 0; p <= kPhases; ++p)
            {
                double sum = 0; auto* row = table.data() + p * 2 * half;
                for (int i = 0; i < 2 * half; ++i)
                {
                    const double x = (double) (i - half + 1) - (double) p / kPhases, u = x / half;
                    const double window = std::abs (u) >= 1 ? 0.0 : 0.35875 + 0.48829 * std::cos (juce::MathConstants<double>::pi * u) + 0.14128 * std::cos (2 * juce::MathConstants<double>::pi * u) + 0.01168 * std::cos (3 * juce::MathConstants<double>::pi * u);
                    const double a = juce::MathConstants<double>::pi * x * band * 0.94;
                    const double v = window * (std::abs (a) < 1.0e-9 ? 1.0 : std::sin (a) / a);
                    row[i] = (float) v; sum += v;
                }
                for (int i = 0; i < 2 * half; ++i) row[i] = (float) (row[i] / sum);
            }
            const int size = juce::nextPowerOfTwo (4 * half + 8);
            ring.assign ((size_t) size, 0.0f); mask = size - 1;
            come = gone = 0;
        }
        void push (float x) noexcept   { ring[(size_t) (come & mask)] = x; ++come; }
        bool ready() const noexcept    { return (juce::int64) ((double) gone * step) + half < come; }
        float next() noexcept
        {
            const double at = (double) gone * step; const auto whole = (juce::int64) at;
            const float phase = (float) (at - (double) whole) * kPhases; const int p = (int) phase; const float t = phase - (float) p;
            const auto* a = table.data() + p * 2 * half; const auto* b = a + 2 * half;
            float y = 0;
            for (int i = 0; i < 2 * half; ++i)
                if (const auto from = whole - half + 1 + i; from >= 0) y += ring[(size_t) (from & mask)] * (a[i] + t * (b[i] - a[i]));
            ++gone;
            return y;
        }
    };
}

struct Capture::Inside
{
    std::unique_ptr<nam::DSP> model;
    std::vector<NAM_SAMPLE> in, out;
    Resampler there, back;
    std::vector<float> waiting;           // converted back, not yet played
    juce::int64 written = 0, played = 0;
    int latency = 0;
    bool converts = false;
};

Capture::Capture() : inside (std::make_unique<Inside>()) {}
Capture::~Capture() = default;
int Capture::getLatency() const noexcept   { return inside->latency; }

std::unique_ptr<Capture> Capture::load (const juce::File& file, juce::String& error)
{
    error = {};
    if (! file.existsAsFile())                    { error = "The file does not exist."; return {}; }
    if (file.getSize() > 200 * 1024 * 1024)       { error = "The file is too large to be a capture."; return {}; }
    try
    {
        const auto json = nlohmann::json::parse (file.loadFileAsString().toStdString());
        nam::DspLoadOptions options; options.prewarm = false;   // prepare() does that
        std::unique_ptr<Capture> c (new Capture());
        c->inside->model = nam::get_dsp (json, options);
        auto& m = *c->inside->model;
        if (m.NumInputChannels() != 1 || m.NumOutputChannels() != 1) { error = "Only captures with one input and one output can be played."; return {}; }
        m.SetPrewarmOnReset (true);
        if (m.HasLoudness()) c->trimDb = juce::jlimit (-30.0f, 30.0f, (float) (-18.0 - m.GetLoudness()));
        if (const auto meta = json.find ("metadata"); meta != json.end() && meta->is_object())
            if (const auto gear = meta->find ("gear_type"); gear != meta->end() && gear->is_string())
                c->hasCabinet = juce::String (gear->get<std::string>()).containsIgnoreCase ("cab");
        return c;
    }
    catch (const std::exception& e) { error = "It is not a capture Aerion can play (" + juce::String (e.what()).substring (0, 160) + ")."; }
    catch (...)                     { error = "It is not a capture Aerion can play."; }
    return {};
}

void Capture::prepare (double rate, int longest)
{
    auto& s = *inside;
    const double trained = s.model->GetExpectedSampleRate() > 0 ? s.model->GetExpectedSampleRate() : 48000.0;
    s.converts = std::abs (trained - rate) > 0.5 && ! s.model->SupportsArbitrarySampleRate();
    const double run = s.converts ? trained : rate;
    const int most = (int) std::ceil (longest * run / rate) + 4;
    s.in.assign ((size_t) most, 0); s.out.assign ((size_t) most, 0);
    s.model->Reset (run, most);
    s.latency = 0;
    if (s.converts)
    {
        s.there.prepare (rate, trained); s.back.prepare (trained, rate);
        s.latency = s.there.half + (int) std::ceil (s.back.half * rate / trained) + 3;
        s.waiting.assign ((size_t) juce::nextPowerOfTwo (longest + s.latency + 16), 0.0f);
        s.written = 0; s.played = -s.latency;
    }
}

void Capture::process (float* x, int n) noexcept
{
    auto& s = *inside;
    NAM_SAMPLE* in[] = { s.in.data() }; NAM_SAMPLE* out[] = { s.out.data() };
    if (! s.converts)
    {
        for (int i = 0; i < n; ++i) s.in[(size_t) i] = (NAM_SAMPLE) x[i];
        s.model->process (in, out, n);
        for (int i = 0; i < n; ++i) x[i] = (float) s.out[(size_t) i];
        return;
    }
    int count = 0;
    for (int i = 0; i < n; ++i)
    {
        s.there.push (x[i]);
        while (s.there.ready() && count < (int) s.in.size()) s.in[(size_t) count++] = (NAM_SAMPLE) s.there.next();
    }
    if (count > 0) s.model->process (in, out, count);
    const auto mask = (juce::int64) s.waiting.size() - 1;
    for (int i = 0; i < count; ++i)
    {
        s.back.push ((float) s.out[(size_t) i]);
        while (s.back.ready()) s.waiting[(size_t) (s.written++ & mask)] = s.back.next();
    }
    for (int i = 0; i < n; ++i, ++s.played) x[i] = s.played >= 0 && s.played < s.written ? s.waiting[(size_t) (s.played & mask)] : 0.0f;
}
}
