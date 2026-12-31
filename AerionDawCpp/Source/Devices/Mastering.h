#pragma once
#include "Effects.h"
#include "../Audio/LoudnessMeter.h"
#include "MasteringModel.h"

// Stormcrest: finishes a song. It listens to it, compares it with a style or
// with a song the user likes, and works out tone, width, dynamics and level.
namespace Devices
{
namespace Master
{
    constexpr int kTone = 10, kBands = 4, kStable = 13;
    /** The middle of each octave that Tone works on. */
    inline constexpr float kCentres[kTone] = { 32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    /** Between the bands that Width and Dynamics work on. */
    inline constexpr float kSplits[kBands - 1] = { 120, 1000, 6000 };

    /** What a style is recognised by besides the tone: how rough three ranges
        are (distortion, cymbals), how much they change from moment to moment, how
        far each range's level swings, and how steady and how fast the beat is. */
    constexpr int kTraits = 14;

    /** How a piece of music sounds, in numbers. */
    struct Profile
    {
        bool known = false;
        std::array<float, kTone>  tone {};      // energy of each octave, dB, against the middle of the range
        std::array<float, kBands> width {};     // side against mid, dB
        std::array<float, kBands> punch {};     // how far loud moments stand out, dB
        std::array<float, kTone>  spread {};    // only of a style: how far its songs differ, dB; 0 for one song
        std::array<float, kTraits> traits {};   // only while the style is found: not saved
        float lufs = -14;
    };

    /** What to do to it, with every amount at 100 %. */
    struct Plan
    {
        std::array<float, kTone>  tone {};                    // dB
        std::array<float, kBands> width {}, makeup {};        // dB
        std::array<float, kBands> threshold { 0, 0, 0, 0 };   // dBFS
        float heard = -14;                                    // the loudness it has before Loudness raises it
    };

    struct Amounts { float tone = 0, width = 0, dynamics = 0, stable = 0, vocal = 0, low = 0, high = 0, impact = 0, clarity = 0; };

    enum Style { automatic, allPurpose, rock, metal, pop, hipHop, electronic, acoustic, cinematic, reference, kStyles };
    inline juce::StringArray styleNames()   { return { "Auto", "All-Purpose", "Rock", "Metal", "Pop", "Hip-Hop", "Electronic", "Acoustic", "Cinematic", "Reference" }; }
    /** What music of a style is like; not for automatic and reference. */
    Profile targetFor (int style);
    /** How likely each style is, from rock to cinematic; together 1. */
    using Chances = std::array<float, Model::kKnown>;
    Chances chances (const Profile&);
    /** Between the styles, as likely as each is: a song is rarely just one. */
    Profile targetFor (const Chances&);
    /** The style with the best chance. */
    int guess (const Chances&);
    Profile measure (const juce::AudioBuffer<float>&, double sampleRate);
    /** The loudest half minute of a file, measured. */
    Profile measure (const juce::File&, juce::String& error);
    /** `audio` may be null: then the level is an estimate. `stop` ends it early. */
    Plan plan (const Profile& song, const Profile& target, const Amounts&, float loudness, float ceiling,
               const juce::AudioBuffer<float>* audio, double sampleRate, const std::function<bool()>& stop);

    inline Svf::Coefficients toneBand (int i, double rate, float db)
    {
        if (i == 0)         return Svf::Coefficients::make (Svf::Type::lowShelf, rate, 44, 0.7, db);
        if (i == kTone - 1) return Svf::Coefficients::make (Svf::Type::highShelf, rate, 11500, 0.7, db);
        return Svf::Coefficients::make (Svf::Type::bell, rate, kCentres[i], 1.3, db);
    }
    inline float toneResponse (const std::array<float, kTone>& gains, float hz, double rate)
    {
        double g = 1;
        for (int i = 0; i < kTone; ++i) g *= toneBand (i, rate, gains[(size_t) i]).magnitudeAt (hz, rate);
        return (float) (20.0 * std::log10 (juce::jmax (1.0e-6, g)));
    }

    //==========================================================================
    /** Four bands that add up to the input again, only turned in phase. */
    class Splitter
    {
    public:
        void prepare (double rate)
        {
            for (size_t i = 0; i < 3; ++i)
            {
                low[i]  = Svf::Coefficients::make (Svf::Type::lowPass,  rate, kSplits[i], 0.70710678);
                high[i] = Svf::Coefficients::make (Svf::Type::highPass, rate, kSplits[i], 0.70710678);
                band[i] = Svf::Coefficients::make (Svf::Type::bandPass, rate, kSplits[i], 0.70710678);
            }
            clear();
        }
        void clear()   { for (auto& s : split) for (auto& f : s) f.reset(); for (auto& f : turn) f.reset(); }
        void process (float x, float* out) noexcept
        {
            float lo, hi;
            divide (1, x, lo, hi);
            // Each side also gets the phase of the split it does not go through.
            lo -= 2.0f * turn[0].process (lo, band[2]);
            hi -= 2.0f * turn[1].process (hi, band[0]);
            divide (0, lo, out[0], out[1]);
            divide (2, hi, out[2], out[3]);
        }
    private:
        void divide (size_t i, float x, float& lo, float& hi) noexcept
        {
            auto& s = split[i];
            lo = s[1].process (s[0].process (x, low[i]), low[i]);
            hi = s[3].process (s[2].process (x, high[i]), high[i]);
        }
        std::array<Svf::Coefficients, 3> low, high, band;
        std::array<std::array<Svf, 4>, 3> split;
        std::array<Svf, 2> turn;
    };

    /** The level of a band, as Dynamics follows it. */
    struct Follower
    {
        void prepare (double rate)   { up = onePole (10.0f, rate); down = onePole (150.0f, rate); power = 0; }
        void add (float p) noexcept  { power += (p > power ? up : down) * (p - power); }
        float db() const noexcept    { return 10.0f * std::log10 (juce::jmax (1.0e-10f, power)); }
        float up = 0, down = 0, power = 0;
    };

    //==========================================================================
    /** Everything before the level: dynamics and width, tone, voice, stability. */
    class Shaper
    {
    public:
        void prepare (double sampleRate)
        {
            rate = sampleRate;
            for (auto& s : splitter) s.prepare (rate);
            for (int i = 0; i < kStable; ++i)
            {
                at[(size_t) i] = 180.0f * std::pow (2.0f, (float) i * 0.5f);
                listen[(size_t) i] = Svf::Coefficients::make (Svf::Type::bandPass, rate, at[(size_t) i], 2.9);
            }
            rise = onePole (20.0f, rate); fall = onePole (200.0f, rate);
            clear();
        }
        void clear()
        {
            for (auto& s : splitter) s.clear();
            for (auto& f : follower) f.prepare (rate);
            hit.fill (1);
            for (auto& f : quick) { f.prepare (rate); f.up = onePole (1.0f, rate); f.down = onePole (50.0f, rate); }
            for (auto& f : slow)  { f.prepare (rate); f.up = onePole (60.0f, rate); f.down = onePole (200.0f, rate); }
            for (auto& c : toneFilter) for (auto& f : c) f.reset();
            for (auto& c : stableFilter) for (auto& f : c) f.reset();
            for (auto& c : tasteFilter) for (auto& f : c) f.reset();
            for (auto& f : ear) f.reset();
            voiceFilter.reset();
            power.fill (0); cut.fill (0); lastCut.fill (1000); lastTone.fill (1000); tone.fill (0);
            midGain.fill (1); sideGain.fill (1); taste = {}; lastTaste.fill (1000);
        }

        /** Up to a run of 32 samples. */
        void process (float* l, float* r, int n, const Plan& p, const Amounts& a) noexcept
        {
            const float move = juce::jmin (1.0f, (float) n * onePole (20.0f, rate));

            // Dynamics and width, in four bands of mid and side.
            std::array<float, kBands> midStep {}, sideStep {}, hitStep {};
            const float jump = juce::jmin (1.0f, (float) n * onePole (3.0f, rate));
            for (size_t b = 0; b < kBands; ++b)
            {
                const float over = juce::jmax (0.0f, follower[b].db() - p.threshold[b]);
                const float db = a.dynamics * (p.makeup[b] - 0.5f * over);
                const float mid = dbToGain (db), side = dbToGain (db + a.width * p.width[b]);
                midStep[b]  = move * (mid - midGain[b]) / (float) n;
                sideStep[b] = move * (side - sideGain[b]) / (float) n;

                // Impact: the first moment of a hit, before the band's level follows.
                const float starts = quick[b].db() < -50.0f ? 0.0f : juce::jlimit (0.0f, 8.0f, quick[b].db() - slow[b].db() - 3.0f);
                hitStep[b] = jump * (dbToGain (a.impact * 0.5f * starts) - hit[b]) / (float) n;
            }
            for (int i = 0; i < n; ++i)
            {
                float m[kBands], s[kBands], mid = 0, side = 0;
                splitter[0].process (0.5f * (l[i] + r[i]), m);
                splitter[1].process (0.5f * (l[i] - r[i]), s);
                for (size_t b = 0; b < kBands; ++b)
                {
                    const float power = m[b] * m[b] + s[b] * s[b];
                    follower[b].add (power); quick[b].add (power); slow[b].add (power);
                    midGain[b] += midStep[b]; sideGain[b] += sideStep[b]; hit[b] += hitStep[b];
                    mid += m[b] * midGain[b] * hit[b]; side += s[b] * sideGain[b] * hit[b];
                }
                l[i] = mid; r[i] = side;   // mid and side until the end
            }

            for (int b = 0; b < kTone; ++b)
            {
                const auto k = (size_t) b;
                tone[k] += move * (a.tone * p.tone[k] - tone[k]);
                if (std::abs (tone[k]) < 0.01f && std::abs (lastTone[k]) < 0.011f) continue;
                if (std::abs (tone[k] - lastTone[k]) > 0.01f) toneBands[k] = toneBand (b, rate, lastTone[k] = tone[k]);
                for (int i = 0; i < n; ++i) { l[i] = toneFilter[0][k].process (l[i], toneBands[k]); r[i] = toneFilter[1][k].process (r[i], toneBands[k]); }
            }

            const float wanted[3] = { a.low, a.high, a.vocal };
            for (size_t k = 0; k < 3; ++k)
            {
                taste[k] += move * (wanted[k] - taste[k]);
                if (std::abs (taste[k]) < 0.01f && std::abs (lastTaste[k]) < 0.011f) continue;
                if (std::abs (taste[k] - lastTaste[k]) > 0.01f)
                    tasteBands[k] = k == 2 ? Svf::Coefficients::make (Svf::Type::bell, rate, 1800, 0.45, lastTaste[k] = taste[k])
                                           : Svf::Coefficients::make (k == 0 ? Svf::Type::lowShelf : Svf::Type::highShelf, rate, k == 0 ? 110 : 7000, 0.6, lastTaste[k] = taste[k]);
                if (k == 2) for (int i = 0; i < n; ++i) l[i] = voiceFilter.process (l[i], tasteBands[k]);   // the middle only
                else        for (int i = 0; i < n; ++i) { l[i] = tasteFilter[0][k].process (l[i], tasteBands[k]); r[i] = tasteFilter[1][k].process (r[i], tasteBands[k]); }
            }

            if (a.stable > 0.0f || a.clarity > 0.0f || highestCut > 0.02f) stabilise (l, r, n, a.stable, a.clarity, move);

            for (int i = 0; i < n; ++i) { const float mid = l[i], side = r[i]; l[i] = mid + side; r[i] = mid - side; }
        }

    private:
        /** Turns down what sticks out from its neighbours, only while it does.
            Clarity fills the holes between them, where voices and guitars speak. */
        void stabilise (float* mid, float* side, int n, float amount, float clarity, float move) noexcept
        {
            std::array<float, kStable> db;
            for (size_t k = 0; k < kStable; ++k)
            {
                for (int i = 0; i < n; ++i) { const float x = ear[k].process (mid[i], listen[k]), e = x * x; power[k] += (e > power[k] ? rise : fall) * (e - power[k]); }
                db[k] = 10.0f * std::log10 (juce::jmax (1.0e-9f, power[k]));
            }
            highestCut = 0;
            for (int k = 0; k < kStable; ++k)
            {
                if (at[(size_t) k] > rate * 0.4) break;
                float around = 0; int count = 0;
                for (int d : { -2, -1, 1, 2 }) if (juce::isPositiveAndBelow (k + d, kStable)) { around += db[(size_t) (k + d)]; ++count; }
                const float apart = db[(size_t) k] < -65.0f ? 0.0f : db[(size_t) k] - around / (float) count;
                const bool speaks = k >= 4 && k <= 10 && db[(size_t) k] > -60.0f;   // 720 Hz to 5.8 kHz
                const float fill = speaks ? clarity * juce::jlimit (0.0f, 3.0f, (-apart - 0.5f) * 0.8f) : 0.0f;
                auto& c = cut[(size_t) k];
                c += move * (amount * juce::jlimit (0.0f, 6.0f, (apart - 3.0f) * 0.8f) - fill - c);
                highestCut = juce::jmax (highestCut, std::abs (c));
                auto& last = lastCut[(size_t) k];
                if (std::abs (c) < 0.02f && std::abs (last) < 0.05f) continue;
                if (std::abs (c - last) > 0.03f) stableBands[(size_t) k] = Svf::Coefficients::make (Svf::Type::bell, rate, at[(size_t) k], 2.9, -(last = c));
                for (int i = 0; i < n; ++i) { mid[i] = stableFilter[0][(size_t) k].process (mid[i], stableBands[(size_t) k]); side[i] = stableFilter[1][(size_t) k].process (side[i], stableBands[(size_t) k]); }
            }
        }

        double rate = 44100;
        Splitter splitter[2];
        std::array<Follower, kBands> follower, quick, slow;
        std::array<float, kBands> midGain {}, sideGain {}, hit {};
        std::array<float, kTone> tone {}, lastTone {};
        std::array<Svf::Coefficients, kTone> toneBands;
        std::array<std::array<Svf, kTone>, 2> toneFilter;
        std::array<float, 3> taste {}, lastTaste {};
        std::array<Svf::Coefficients, 3> tasteBands;
        std::array<std::array<Svf, 2>, 2> tasteFilter;
        Svf voiceFilter;
        std::array<float, kStable> at {}, power {}, cut {}, lastCut {};
        std::array<Svf::Coefficients, kStable> listen, stableBands;
        std::array<Svf, kStable> ear;
        std::array<std::array<Svf, kStable>, 2> stableFilter;
        float rise = 0, fall = 0, highestCut = 0;
    };

    //==========================================================================
    /** A look-ahead limiter that also sees the peaks between the samples, which
        a converter or an MP3 brings out. */
    class PeakLimiter
    {
    public:
        static constexpr int kTaps = 16, kPhases = 3;

        void prepare (double sampleRate)
        {
            rate = sampleRate;
            window = juce::jmax (8, (int) (0.004 * rate));
            for (auto& d : delay) d.prepare (window + kTaps);
            queue.assign ((size_t) window + 1, {});
            average.assign ((size_t) window, 1.0f);
            for (int p = 0; p < kPhases; ++p)
            {
                double sum = 0;
                for (int t = 0; t < kTaps; ++t)
                {
                    // Newest first; the point lies between taps 7 and 8.
                    const double x = t - (kTaps / 2 - 1) - (p + 1) / 4.0, pix = juce::MathConstants<double>::pi * x;
                    const double w = 0.5 + 0.5 * std::cos (pix / (kTaps / 2 + 0.5));
                    sum += taps[p][t] = (float) (std::sin (pix) / pix * w);
                }
                for (auto& t : taps[p]) t /= (float) sum;
            }
            clear();
        }
        void clear()
        {
            for (auto& d : delay) d.clear();
            head = count = place = 0; time = 0; envelope = 1; sum = window;
            std::fill (average.begin(), average.end(), 1.0f);
        }
        int latency() const   { return window - 1 + kTaps / 2; }

        /** `drive` moves to its new value over the run. Returns the lowest gain. */
        float process (float* l, float* r, int n, float& drive, float newDrive, float ceiling) noexcept
        {
            const float step = (newDrive - drive) / (float) n, release = onePole (90.0f, rate);
            const float aim = ceiling * 0.988f;   // 0.1 dB: the gain itself moves between samples
            const int size = (int) queue.size();
            float lowest = 1;
            for (int i = 0; i < n; ++i)
            {
                drive += step;
                delay[0].push (l[i] * drive); delay[1].push (r[i] * drive);
                float peak = 0;
                for (auto& d : delay)
                {
                    peak = juce::jmax (peak, std::abs (d.read (kTaps / 2)), std::abs (d.read (kTaps / 2 - 1)));
                    for (auto& phase : taps)
                    {
                        float x = 0;
                        for (int t = 0; t < kTaps; ++t) x += phase[t] * d.read (t);
                        peak = juce::jmax (peak, std::abs (x));
                    }
                }
                const float need = peak > aim ? aim / peak : 1.0f;
                while (count > 0 && queue[(size_t) ((head + count - 1) % size)].second >= need) --count;
                queue[(size_t) ((head + count) % size)] = { time, need };
                ++count;
                while (queue[(size_t) head].first <= time - window) { head = (head + 1) % size; --count; }
                ++time;
                const float target = queue[(size_t) head].second;
                envelope = target < envelope ? target : envelope + release * (target - envelope);
                sum += (double) envelope - (double) average[(size_t) place];
                average[(size_t) place] = envelope;
                place = (place + 1) % window;
                const float g = (float) (sum / window);
                lowest = juce::jmin (lowest, g);
                l[i] = juce::jlimit (-ceiling, ceiling, delay[0].read (latency()) * g);
                r[i] = juce::jlimit (-ceiling, ceiling, delay[1].read (latency()) * g);
            }
            drive = newDrive;
            return lowest;
        }

    private:
        double rate = 44100, sum = 0;
        DelayLine delay[2];
        float taps[kPhases][kTaps] {};
        std::vector<std::pair<juce::int64, float>> queue;
        std::vector<float> average;
        int window = 64, head = 0, count = 0, place = 0;
        juce::int64 time = 0;
        float envelope = 1;
    };
}

//==============================================================================
class Mastering final : public Device, private juce::Thread, private juce::AsyncUpdater
{
public:
    static Info describeDevice()   { return { "mastering", "Stormcrest", "Mastering", "Mastering", "Listens to your song and finishes it" }; }

    Mastering();
    ~Mastering() override;

    //== The window (message thread) ===========================================
    enum class Phase { idle, listening, thinking };
    static constexpr double kListenSeconds = 20, kLeastSeconds = 4;
    Phase getPhase() const noexcept        { return phase.load(); }
    /** How much of the listening is done, 0 to 1. */
    float getProgress() const noexcept     { return (float) (captured.load() / (kListenSeconds * juce::jmax (1.0, captureRate))); }
    void  startListening();
    /** Goes on with what it has, or stops if that is too little. */
    void  stopListening();
    void  setReference (const juce::File&);
    juce::String getReferenceName() const  { const juce::ScopedLock sl (lock); return referenceName; }
    /** How loud finished songs like this one are, and never quieter than it is. */
    float getUsualLoudness (int style) const;
    /** Loudness was set by the plugin itself, not by the user. */
    bool  isLoudnessAutomatic() const      { return std::abs (loudness->get() - ownLoudness.load()) < 0.06f; }
    /** Sets Loudness for the chosen style. Message thread. */
    void  setUsualLoudness();
    /** Why the last file could not be used; empty if it could. */
    juce::String getError() const          { const juce::ScopedLock sl (lock); return error; }

    Master::Profile getSong() const        { const juce::ScopedLock sl (lock); return song; }
    Master::Profile getTarget() const;
    Master::Plan    getPlan() const        { const juce::ScopedLock sl (lock); return plans[(size_t) style->getIndex()]; }
    int  getGuess() const                  { const juce::ScopedLock sl (lock); return guessed; }
    /** What Auto takes the song for, such as "Rock 48 %, Metal 30 %". */
    juce::String getGuessText() const;

    /** Listening aids. Never saved and never in an export, which plays a copy. */
    std::atomic<bool> hearOriginal { false }, sameLoudness { false };
    /** The loudness of what comes out. */
    Aerion::LoudnessAnalyser loudnessOut;

private:
    void prepare() override;
    void clear() override;
    void process (float* l, float* r, const float*, const float*, int n) override;
    void saveSong (juce::XmlElement&) const override;
    void loadSong (const juce::XmlElement&) override;
    void run() override;
    void handleAsyncUpdate() override;
    void think();
    void publish();
    Master::Amounts amounts() const;

    juce::AudioParameterChoice* style;
    juce::AudioParameterFloat *tone, *width, *dynamics, *stable, *impact, *clarity, *vocal, *low, *high, *loudness, *ceiling;

    // Written under `lock` by the worker, read by the window.
    juce::CriticalSection lock;
    Master::Profile song, reference;
    std::array<Master::Plan, Master::kStyles> plans;
    int guessed = Master::rock;
    Master::Chances likely {};                // all 0 in projects from before it was known
    juce::String referenceName, error;
    juce::File referenceFile;                 // waiting to be measured
    bool solveAgain = false;

    // The audio thread's copy; it only tries the lock, and keeps the old one.
    juce::SpinLock planLock;
    std::array<Master::Plan, Master::kStyles> livePlans;
    float liveSongLufs = -14;
    Master::Plan now;
    float nowSongLufs = -14;

    juce::SpinLock captureLock;
    juce::AudioBuffer<float> capture;
    double captureRate = 44100;
    std::atomic<int> captured { 0 };
    std::atomic<Phase> phase { Phase::idle };
    std::atomic<bool> enough { false }, raise { false };
    std::atomic<float> ownLoudness { 1000.0f };   // what the plugin set Loudness to; 1000: nothing yet

    Master::Shaper shaper;
    Master::PeakLimiter limiter;
    DelayLine dry[2];
    float drive = 1, dryMix = 0, trim = 1;
};
}
