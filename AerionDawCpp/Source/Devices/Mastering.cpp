#include "Mastering.h"

namespace Devices
{
namespace Master
{
namespace
{
    /** Tone is compared around the level of the middle octaves, 125 Hz to 4 kHz. */
    void centre (std::array<float, kTone>& t)
    {
        float middle = 0;
        for (size_t i = 2; i <= 7; ++i) middle += t[i] / 6.0f;
        for (auto& v : t) v -= middle;
    }

    float loudnessOf (const juce::AudioBuffer<float>& audio, double rate)
    {
        Aerion::LoudnessAnalyser analyser;
        analyser.prepare (rate, 2);
        Aerion::LoudnessMeter meter;
        for (int at = 0; at < audio.getNumSamples(); at += 4096)
        {
            const float* in[] = { audio.getReadPointer (0, at), audio.getReadPointer (1, at) };
            analyser.process (in, 2, juce::jmin (4096, audio.getNumSamples() - at));
            meter.update (analyser, true);
        }
        const float l = meter.getReadings().integrated;
        return std::isfinite (l) ? l : -70.0f;
    }

    /** The energy of every octave, centred. */
    std::array<float, kTone> toneOf (const juce::AudioBuffer<float>& audio, double rate)
    {
        const int total = audio.getNumSamples();
        const int order = 13 + (rate > 50000 ? 1 : 0) + (rate > 100000 ? 1 : 0), size = 1 << order;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        std::vector<float> data ((size_t) size * 2);
        std::vector<int> octaveOf ((size_t) size / 2, -1);
        for (int bin = 1; bin < size / 2; ++bin) octaveOf[(size_t) bin] = juce::roundToInt (std::log2 (bin * rate / size / 1000.0)) + 5;
        std::array<double, kTone> octave {};
        for (int at = 0; at < total; at += size / 2)
            for (int c = 0; c < 2; ++c)
            {
                std::fill (data.begin(), data.end(), 0.0f);
                std::copy_n (audio.getReadPointer (c, at), juce::jmin (size, total - at), data.begin());
                window.multiplyWithWindowingTable (data.data(), (size_t) size);
                fft.performFrequencyOnlyForwardTransform (data.data(), true);
                for (size_t bin = 1; bin < octaveOf.size(); ++bin)
                    if (const int o = octaveOf[bin]; juce::isPositiveAndBelow (o, kTone)) octave[(size_t) o] += (double) data[bin] * data[bin];
            }
        double loudest = 1.0e-20;
        for (auto e : octave) loudest = juce::jmax (loudest, e);
        std::array<float, kTone> t;
        for (size_t i = 0; i < kTone; ++i) t[i] = (float) (10.0 * std::log10 (juce::jmax (1.0e-9, octave[i] / loudest)));
        centre (t);
        return t;
    }

    /** Moves the gains until the bands, which overlap, together give `want`. */
    void fit (std::array<float, kTone>& gains, const std::array<float, kTone>& want, double rate)
    {
        for (int round = 0; round < 12; ++round)
            for (size_t i = 0; i < kTone; ++i)
                if (kCentres[i] < rate * 0.45)
                    gains[i] = juce::jlimit (-8.0f, 8.0f, gains[i] + 0.6f * (want[i] - toneResponse (gains, kCentres[i], rate)));
    }
}

Profile targetFor (int style)
{
    // Written by ear and habit for each style, not measured from anyone's records.
    struct Row { std::array<float, kTone> tone; std::array<float, kBands> width, punch; };
    static const Row rows[] = {
        /* All-Purpose */ { { -9, -1, -1, -3, -5, -7, -9, -11, -14, -21 },           { -22, -12, -9, -7 }, { 5, 5, 5, 5 } },
        /* Rock        */ { { -12, -2, -1, -2.5f, -4, -5.5f, -7, -9.5f, -13, -21 },  { -24, -11, -8, -6 }, { 4, 4, 4, 5 } },
        /* Metal       */ { { -12, -1, -0.5f, -3, -5, -6.5f, -7, -8.5f, -12, -20 },  { -24, -9, -7, -6 },  { 3.5f, 3.5f, 3.5f, 4.5f } },
        /* Pop         */ { { -8, 0, -1.5f, -3.5f, -5.5f, -7.5f, -9, -10.5f, -13, -19 }, { -24, -12, -8, -5 }, { 4.5f, 4.5f, 4.5f, 5 } },
        /* Hip-Hop     */ { { -4, 2, 0, -4, -7, -9, -10.5f, -12, -14.5f, -21 },      { -25, -14, -10, -7 }, { 5, 5, 5, 5.5f } },
        /* Electronic  */ { { -5, 2, 0, -4.5f, -7, -8, -9.5f, -11, -12.5f, -18 },    { -24, -11, -7, -4.5f }, { 4.5f, 4, 4, 5 } },
        /* Acoustic    */ { { -18, -6, -1, -1.5f, -4, -7, -10, -13, -17, -25 },      { -18, -11, -9, -8 }, { 6.5f, 6.5f, 6.5f, 7 } },
        /* Cinematic   */ { { -10, -3, -1, -2, -4.5f, -8, -12, -16, -21, -30 },      { -14, -7, -6, -5 },  { 8, 8, 8, 8 } } };
    const auto& row = rows[juce::jlimit (0, (int) std::size (rows) - 1, style - allPurpose)];
    Profile p;
    p.known = true; p.tone = row.tone; p.width = row.width; p.punch = row.punch;
    centre (p.tone);
    return p;
}

int guess (const Profile& song)
{
    int best = allPurpose;
    float least = 1.0e9f;
    for (int s = allPurpose; s < reference; ++s)
    {
        const auto t = targetFor (s);
        float far = 0;
        for (size_t i = 1; i <= 8; ++i) far += juce::square (song.tone[i] - t.tone[i]);
        for (size_t b = 1; b < kBands; ++b)
            far += 0.3f * juce::square (juce::jlimit (-30.0f, 6.0f, song.width[b]) - t.width[b]) + 0.5f * juce::square (song.punch[b] - t.punch[b]);
        if (far < least) { least = far; best = s; }
    }
    return best;
}

Profile measure (const juce::AudioBuffer<float>& audio, double rate)
{
    Profile p;
    const int total = audio.getNumSamples();
    if (audio.getNumChannels() < 2 || total < (int) (rate * 0.5) || audio.getMagnitude (0, total) < 1.0e-4f)
        return p;

    p.tone = toneOf (audio, rate);

    // Width and punch: the bands as the plugin itself hears them.
    Splitter mid, side;
    mid.prepare (rate); side.prepare (rate);
    std::array<Follower, kBands> follow;
    for (auto& f : follow) f.prepare (rate);
    std::array<double, kBands> mids {}, sides {};
    std::array<std::vector<float>, kBands> levels;
    for (int i = 0; i < total; ++i)
    {
        float m[kBands], s[kBands];
        const float l = audio.getSample (0, i), r = audio.getSample (1, i);
        mid.process (0.5f * (l + r), m); side.process (0.5f * (l - r), s);
        for (size_t b = 0; b < kBands; ++b)
        {
            follow[b].add (m[b] * m[b] + s[b] * s[b]);
            mids[b] += (double) m[b] * m[b]; sides[b] += (double) s[b] * s[b];
            if (i % 256 == 255) levels[b].push_back (follow[b].db());
        }
    }
    for (size_t b = 0; b < kBands; ++b)
    {
        p.width[b] = (float) (10.0 * std::log10 ((sides[b] + 1.0e-12) / (mids[b] + 1.0e-12)));
        const float mean = (float) (10.0 * std::log10 ((mids[b] + sides[b]) / total + 1.0e-12));
        auto& v = levels[b];
        std::sort (v.begin(), v.end());
        p.punch[b] = juce::jlimit (0.0f, 30.0f, v[(size_t) ((double) (v.size() - 1) * 0.95)] - mean);
    }
    p.lufs = loudnessOf (audio, rate);
    p.known = true;
    return p;
}

Profile measure (const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate < 8000 || reader->numChannels < 1)
    {
        error = "This file could not be read. Try a WAV, FLAC, OGG, AIFF or MP3 file.";
        return {};
    }

    // The loudest half minute, as a chorus says more than an intro.
    const int second = (int) reader->sampleRate;
    const auto length = juce::jmin (reader->lengthInSamples, (juce::int64) second * 60 * 20);
    juce::AudioBuffer<float> block (2, second);
    std::vector<double> energy;
    for (juce::int64 at = 0; at < length; at += second)
    {
        block.clear();
        reader->read (&block, 0, (int) juce::jmin ((juce::int64) second, length - at), at, true, true);
        double e = 0;
        for (int c = 0; c < 2; ++c) e += juce::square ((double) block.getRMSLevel (c, 0, second));
        energy.push_back (e);
    }
    constexpr int wanted = 30;
    int from = 0;
    double best = -1;
    for (int i = 0; i + 1 <= juce::jmax (1, (int) energy.size() - wanted + 1); ++i)
    {
        double e = 0;
        for (int k = i; k < juce::jmin ((int) energy.size(), i + wanted); ++k) e += energy[(size_t) k];
        if (e > best) { best = e; from = i; }
    }
    const auto start = (juce::int64) from * second;
    juce::AudioBuffer<float> part (2, (int) juce::jlimit ((juce::int64) 0, (juce::int64) second * wanted, length - start));
    part.clear();
    reader->read (&part, 0, part.getNumSamples(), start, true, true);
    auto p = measure (part, reader->sampleRate);
    if (! p.known) error = "This file is silent or too short to compare with.";
    return p;
}

Plan plan (const Profile& song, const Profile& target, const Amounts& amounts, float loudness, float ceiling,
           const juce::AudioBuffer<float>* audio, double rate, const std::function<bool()>& stop)
{
    Plan p;

    // Tone: gains whose sum, bands overlapping, comes closest to the difference.
    std::array<float, kTone> want {};
    for (size_t i = 0; i < kTone; ++i)
    {
        const float apart = target.tone[i] - song.tone[i];
        const float most = i == 0 || i == kTone - 1 ? 3.0f : 6.0f;
        want[i] = apart > 18.0f ? 0.0f : juce::jlimit (-6.0f, most, apart);   // nothing is there: do not raise noise
    }
    fit (p.tone, want, rate);

    for (size_t b = 0; b < kBands; ++b)
        if (song.width[b] > -35.0f)   // mono has no sides to raise
            p.width[b] = juce::jlimit (-6.0f, b == 0 ? 0.0f : 4.0f, target.width[b] - song.width[b]);

    if (audio != nullptr)
    {
        // Dynamics: the loudest moments come down by what they stand out too far,
        // at 2:1, and the band gets back the energy it lost.
        Splitter mid, side;
        mid.prepare (rate); side.prepare (rate);
        std::array<Follower, kBands> follow;
        for (auto& f : follow) f.prepare (rate);
        std::array<std::vector<float>, kBands> levels;
        for (int i = 0; i < audio->getNumSamples(); ++i)
        {
            float m[kBands], s[kBands];
            const float l = audio->getSample (0, i), r = audio->getSample (1, i);
            mid.process (0.5f * (l + r), m); side.process (0.5f * (l - r), s);
            for (size_t b = 0; b < kBands; ++b)
            {
                follow[b].add (m[b] * m[b] + s[b] * s[b]);
                if (i % 256 == 255) levels[b].push_back (follow[b].db());
            }
        }
        for (size_t b = 0; b < kBands; ++b)
        {
            const float excess = juce::jlimit (0.0f, 5.0f, song.punch[b] - target.punch[b]);
            auto sorted = levels[b];
            if (excess <= 0.0f || sorted.empty()) continue;
            std::sort (sorted.begin(), sorted.end());
            p.threshold[b] = sorted[(size_t) ((double) (sorted.size() - 1) * 0.95)] - 2.0f * excess;
            double before = 0, after = 0;
            for (auto v : levels[b])
            {
                before += std::pow (10.0, v * 0.1);
                after  += std::pow (10.0, (v - 0.5f * juce::jmax (0.0f, v - p.threshold[b])) * 0.1);
            }
            p.makeup[b] = (float) juce::jlimit (0.0, 6.0, 10.0 * std::log10 (before / juce::jmax (1.0e-20, after)));
        }

        // Level: play it through the whole plugin until it comes out as loud as asked.
        juce::AudioBuffer<float> shaped;
        const int total = audio->getNumSamples();
        const auto was = toneOf (*audio, rate);
        auto asked = want;
        for (int round = 0; round < 3 && ! stop(); ++round)
        {
            shaped.makeCopyOf (*audio);
            Shaper shaper;
            shaper.prepare (rate);
            for (int at = 0; at < total; at += 32)
                shaper.process (shaped.getWritePointer (0, at), shaped.getWritePointer (1, at), juce::jmin (32, total - at), p, amounts);
            if (amounts.tone < 0.2f || round == 2) break;

            // The other parts move the balance too: ask Tone for what is missing.
            const auto is = toneOf (shaped, rate);
            for (size_t i = 0; i < kTone; ++i)
            {
                const float taste = i <= 1 ? amounts.low : i >= 8 ? amounts.high : 0.0f;   // that was on purpose
                const float missing = was[i] + amounts.tone * want[i] + taste - is[i];
                if (want[i] != 0.0f) asked[i] = juce::jlimit (-7.0f, 7.0f, asked[i] + juce::jlimit (-3.0f, 3.0f, missing) / amounts.tone);
            }
            fit (p.tone, asked, rate);
        }
        if (shaped.getNumSamples() == 0) return p;
        float gain = loudness - loudnessOf (shaped, rate);
        PeakLimiter limiter;
        limiter.prepare (rate);
        for (int round = 0; round < 4 && ! stop(); ++round)
        {
            gain = juce::jlimit (-24.0f, 30.0f, gain);
            auto out = shaped;
            limiter.clear();
            float drive = dbToGain (gain);
            for (int at = 0; at < total; at += 32)
                limiter.process (out.getWritePointer (0, at), out.getWritePointer (1, at), juce::jmin (32, total - at), drive, dbToGain (gain), dbToGain (ceiling));
            const float off = loudness - loudnessOf (out, rate);
            if (std::abs (off) < 0.1f) break;
            gain += off;
        }
        p.heard = loudness - gain;
        return p;
    }

    double before = 0, after = 0;
    for (size_t i = 1; i < kTone; ++i)
    {
        const double e = std::pow (10.0, song.tone[i] * 0.1);
        before += e; after += e * std::pow (10.0, amounts.tone * want[i] * 0.1);
    }
    p.heard = song.lufs + (float) (10.0 * std::log10 (juce::jmax (1.0e-20, after) / juce::jmax (1.0e-20, before)));
    return p;
}
}

//==============================================================================
Mastering::Mastering() : Device (describeDevice()), juce::Thread ("Mastering")
{
    showsGainReduction = true;
    section ("Style");      style    = &choice ("style", "Style", Master::styleNames(), Master::automatic);
    section ("Match");      tone     = &knob ("tone", "Tone", 0, 100, 60, Unit::percent);
                            width    = &knob ("width", "Width", 0, 100, 50, Unit::percent);
                            dynamics = &knob ("dyn", "Dynamics", 0, 100, 50, Unit::percent);
                            stable   = &knob ("stab", "Stabilizer", 0, 100, 25, Unit::percent);
    section ("Taste");      vocal    = &knob ("vocal", "Vocals", -4, 4, 0, Unit::dB);
                            low      = &knob ("low", "Low", -6, 6, 0, Unit::dB);
                            high     = &knob ("high", "High", -6, 6, 0, Unit::dB);
    section ("Level");      loudness = &knob ("loud", "Loudness", -24, -6, -14, Unit::lufs);
                            ceiling  = &knob ("ceil", "Ceiling", -3, 0, -1, Unit::dB);

    presets = { { "Gentle Finish",    { { "tone", 35 }, { "width", 25 }, { "dyn", 25 }, { "stab", 15 } } },
                { "Rock Record",      { { "style", Master::rock }, { "tone", 65 }, { "dyn", 60 }, { "loud", -10 } } },
                { "Modern Metal",     { { "style", Master::metal }, { "tone", 70 }, { "width", 60 }, { "dyn", 70 }, { "stab", 40 }, { "loud", -8 } } },
                { "Pop Shine",        { { "style", Master::pop }, { "tone", 70 }, { "width", 60 }, { "high", 1 }, { "loud", -10 } } },
                { "Club",             { { "style", Master::electronic }, { "tone", 70 }, { "width", 60 }, { "low", 1 }, { "loud", -8 } } },
                { "Natural Acoustic", { { "style", Master::acoustic }, { "tone", 45 }, { "width", 30 }, { "dyn", 20 }, { "loud", -16 } } },
                { "Film Score",       { { "style", Master::cinematic }, { "tone", 40 }, { "dyn", 10 }, { "stab", 10 }, { "loud", -20 } } },
                { "Loudness Only",    { { "tone", 0 }, { "width", 0 }, { "dyn", 0 }, { "stab", 0 } } } };
}

Mastering::~Mastering()
{
    cancelPendingUpdate();
    stopThread (10000);
}

Master::Amounts Mastering::amounts() const
{
    return { tone->get() * 0.01f, width->get() * 0.01f, dynamics->get() * 0.01f, stable->get() * 0.01f, vocal->get(), low->get(), high->get() };
}

Master::Profile Mastering::getTarget() const
{
    const juce::ScopedLock sl (lock);
    const int s = style->getIndex() == Master::automatic ? guessed : style->getIndex();
    return s == Master::reference ? reference : Master::targetFor (s);
}

//== listening =================================================================
void Mastering::startListening()
{
    if (phase.load() != Phase::idle) return;
    const double at = getSampleRate() > 0 ? getSampleRate() : rate;
    juce::AudioBuffer<float> fresh (2, (int) (at * kListenSeconds));
    fresh.clear();   // touches the memory here, not on the audio thread
    {
        const juce::SpinLock::ScopedLockType sl (captureLock);
        std::swap (capture, fresh);
        captureRate = at; captured = 0; enough = false;
        phase = Phase::listening;
    }
    if (! isThreadRunning()) startThread();
    notify();
}

void Mastering::stopListening()   { enough = true; notify(); }

void Mastering::setReference (const juce::File& f)
{
    {
        const juce::ScopedLock sl (lock);
        referenceFile = f;
    }
    if (! isThreadRunning()) startThread();
    notify();
}

void Mastering::run()
{
    while (! threadShouldExit())
    {
        juce::File file;
        { const juce::ScopedLock sl (lock); file = std::exchange (referenceFile, juce::File()); }
        if (file != juce::File())
        {
            juce::String why;
            const auto p = Master::measure (file, why);
            {
                const juce::ScopedLock sl (lock);
                error = why;
                if (p.known) { reference = p; referenceName = file.getFileName(); solveAgain = true; }
            }
            triggerAsyncUpdate();
        }

        if (phase.load() == Phase::listening)
        {
            const bool full = captured.load() >= capture.getNumSamples();
            if (! full && ! enough.load()) { wait (50); continue; }
            const bool usable = captured.load() >= (int) (kLeastSeconds * captureRate);
            {
                const juce::SpinLock::ScopedLockType sl (captureLock);
                phase = usable ? Phase::thinking : Phase::idle;
            }
            if (! usable)
            {
                const juce::ScopedLock sl (lock);
                error = "That was too short. Play the song and let it listen for a few seconds.";
            }
            else
            {
                capture.setSize (2, captured.load(), true);
                const auto p = Master::measure (capture, captureRate);
                const juce::ScopedLock sl (lock);
                if (p.known) { song = p; guessed = Master::guess (p); solveAgain = true; }
                error = p.known ? juce::String() : juce::String ("That was too quiet to work with. Play the song and listen again.");
            }
        }

        bool solve;
        { const juce::ScopedLock sl (lock); solve = std::exchange (solveAgain, false) && song.known; }
        if (solve) think();
        if (phase.load() == Phase::thinking) phase = Phase::idle;
        if (solve) { triggerAsyncUpdate(); continue; }
        wait (-1);
    }
}

/** Works out a plan for every style, so that changing it is instant. */
void Mastering::think()
{
    Master::Profile s, ref;
    int best;
    { const juce::ScopedLock sl (lock); s = song; ref = reference; best = guessed; }

    // The loudest ten seconds decide the level. After reopening a project there
    // is nothing to play, only what was measured.
    juce::AudioBuffer<float> part;
    double partRate = 0;
    {
        const juce::SpinLock::ScopedLockType sl (captureLock);   // a new recording may start any time
        const int have = phase.load() == Phase::listening ? 0 : juce::jmin (captured.load(), capture.getNumSamples());
        if (have > 0)
        {
            partRate = captureRate;
            part.makeCopyOf (capture);
            part.setSize (2, have, true);
        }
    }
    if (const int have = part.getNumSamples(); have > 0)
    {
        const int step = (int) partRate, size = juce::jmin (have, step * 10);
        int from = 0;
        float most = -1;
        for (int at = 0; at + size <= have; at += step)
            if (const float e = part.getRMSLevel (0, at, size) + part.getRMSLevel (1, at, size); e > most) { most = e; from = at; }
        juce::AudioBuffer<float> loudest (2, size);
        for (int c = 0; c < 2; ++c) loudest.copyFrom (c, 0, part, c, from, size);
        part = std::move (loudest);
    }

    std::array<Master::Plan, Master::kStyles> made;
    for (int i = Master::allPurpose; i < Master::kStyles && ! threadShouldExit(); ++i)
    {
        const auto target = i < Master::reference ? Master::targetFor (i) : ref.known ? ref : s;
        made[(size_t) i] = Master::plan (s, target, amounts(), loudness->get(), ceiling->get(), partRate > 0 ? &part : nullptr,
                                         partRate > 0 ? partRate : juce::jmax (8000.0, rate), [this] { return threadShouldExit(); });
    }
    if (threadShouldExit()) return;
    made[Master::automatic] = made[(size_t) best];
    {
        const juce::ScopedLock sl (lock);
        plans = made;
    }
    publish();
}

/** Hands the plans to the audio thread. */
void Mastering::publish()
{
    const juce::ScopedLock sl (lock);
    const juce::SpinLock::ScopedLockType live (planLock);
    livePlans = plans;
    liveSongLufs = song.lufs;
}

void Mastering::handleAsyncUpdate()   { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }

//== sound =====================================================================
void Mastering::prepare()
{
    shaper.prepare (rate);
    limiter.prepare (rate);
    for (auto& d : dry) d.prepare (limiter.latency() + 1);
    setLatencySamples (limiter.latency());
    loudnessOut.prepare (rate, 2);

    const juce::SpinLock::ScopedLockType sl (captureLock);
    if (phase.load() == Phase::listening && std::abs (captureRate - rate) > 1.0)   // two rates in one recording
    {
        captured = 0;
        enough = true;
    }
}

void Mastering::clear()
{
    shaper.clear(); limiter.clear();
    for (auto& d : dry) d.clear();
    if (const juce::SpinLock::ScopedTryLockType sl (planLock); sl.isLocked()) { now = livePlans[(size_t) style->getIndex()]; nowSongLufs = liveSongLufs; }
    drive = dbToGain (loudness->get() - now.heard);
    dryMix = hearOriginal ? 1.0f : 0.0f; trim = 1;
    gainReductionDb = 0;
}

void Mastering::process (float* l, float* r, const float*, const float*, int n)
{
    if (phase.load (std::memory_order_relaxed) == Phase::listening)
        if (const juce::SpinLock::ScopedTryLockType sl (captureLock); sl.isLocked() && phase.load() == Phase::listening)
        {
            float peak = 0;
            for (int i = 0; i < n; ++i) peak = juce::jmax (peak, std::abs (l[i]), std::abs (r[i]));
            const int at = captured.load(), m = juce::jmin (n, capture.getNumSamples() - at);
            if (peak > 0.0005f && m > 0)   // not the silence before Play
            {
                capture.copyFrom (0, at, l, m); capture.copyFrom (1, at, r, m);
                captured = at + m;
            }
        }

    if (const juce::SpinLock::ScopedTryLockType sl (planLock); sl.isLocked()) { now = livePlans[(size_t) style->getIndex()]; nowSongLufs = liveSongLufs; }

    for (int i = 0; i < n; ++i) { dry[0].push (l[i]); dry[1].push (r[i]); }
    shaper.process (l, r, n, now, amounts());
    float next = drive;
    glide (next, dbToGain (loudness->get() - now.heard), n);
    const float least = limiter.process (l, r, n, drive, next, dbToGain (ceiling->get()));

    glide (dryMix, hearOriginal ? 1.0f : 0.0f, n);
    glide (trim, sameLoudness ? dbToGain (juce::jmin (0.0f, nowSongLufs - loudness->get())) : 1.0f, n);
    if (dryMix > 0.0f || trim != 1.0f)
        for (int i = 0; i < n; ++i)
        {
            const int back = limiter.latency() + n - 1 - i;
            l[i] = l[i] * trim * (1 - dryMix) + dry[0].read (back) * dryMix;
            r[i] = r[i] * trim * (1 - dryMix) + dry[1].read (back) * dryMix;
        }

    gainReductionDb.store (-gainToDb (least), std::memory_order_relaxed);
    const float* out[] = { l, r };
    loudnessOut.process (out, 2, n);
}

//== saving ====================================================================
namespace
{
    template <typename Array> void put (juce::StringArray& s, const Array& a)   { for (auto v : a) s.add (juce::String (v, 2)); }

    struct Numbers
    {
        explicit Numbers (const juce::String& s)   { list.addTokens (s, " ", {}); list.removeEmptyStrings(); }
        float next (float low, float high)
        {
            const float v = at < list.size() ? list[at].getFloatValue() : 0.0f;
            ++at;
            return std::isfinite (v) ? juce::jlimit (low, high, v) : 0.0f;
        }
        template <typename Array> void get (Array& a, float low, float high)   { for (auto& v : a) v = next (low, high); }
        juce::StringArray list;
        int at = 0;
    };
    constexpr int kProfileNumbers = Master::kTone + 2 * Master::kBands + 1, kPlanNumbers = Master::kTone + 3 * Master::kBands + 1;

    juce::String textOf (const Master::Profile& p)
    {
        juce::StringArray s;
        put (s, p.tone); put (s, p.width); put (s, p.punch); s.add (juce::String (p.lufs, 2));
        return s.joinIntoString (" ");
    }
    Master::Profile profileFrom (const juce::String& text)
    {
        Numbers n (text);
        Master::Profile p;
        if (n.list.size() != kProfileNumbers) return p;
        n.get (p.tone, -120, 60); n.get (p.width, -120, 120); n.get (p.punch, 0, 30); p.lufs = n.next (-70, 10);
        p.known = true;
        return p;
    }
}

void Mastering::saveSong (juce::XmlElement& xml) const
{
    const juce::ScopedLock sl (lock);
    if (reference.known) { xml.setAttribute ("reference", textOf (reference)); xml.setAttribute ("referenceName", referenceName); }
    if (! song.known) return;
    xml.setAttribute ("song", textOf (song));
    xml.setAttribute ("guess", guessed);
    for (int i = Master::allPurpose; i < Master::kStyles; ++i)
    {
        auto& p = plans[(size_t) i];
        juce::StringArray s;
        put (s, p.tone); put (s, p.width); put (s, p.makeup); put (s, p.threshold); s.add (juce::String (p.heard, 2));
        xml.setAttribute ("plan" + juce::String (i), s.joinIntoString (" "));
    }
}

void Mastering::loadSong (const juce::XmlElement& xml)
{
    {
        const juce::ScopedLock sl (lock);
        song = profileFrom (xml.getStringAttribute ("song"));
        reference = profileFrom (xml.getStringAttribute ("reference"));
        referenceName = reference.known ? xml.getStringAttribute ("referenceName") : juce::String();
        guessed = juce::jlimit ((int) Master::allPurpose, (int) Master::cinematic, xml.getIntAttribute ("guess", Master::allPurpose));
        plans = {};
        for (int i = Master::allPurpose; song.known && i < Master::kStyles; ++i)
        {
            Numbers n (xml.getStringAttribute ("plan" + juce::String (i)));
            auto& p = plans[(size_t) i];
            if (n.list.size() != kPlanNumbers) { p.heard = song.lufs; continue; }
            n.get (p.tone, -8, 8); n.get (p.width, -6, 4); n.get (p.makeup, 0, 6); n.get (p.threshold, -120, 20); p.heard = n.next (-60, 24);
        }
        plans[Master::automatic] = plans[(size_t) guessed];
    }
    publish();
}
}
