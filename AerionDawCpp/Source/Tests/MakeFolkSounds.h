#pragma once
#include "MakeSounds.h"

// The recorded instruments of the Celtic and Soundscapes plugins, from public-domain (CC0) recordings:
//   VCSL                  github.com/sgossner/VCSL          harp, strumstick, recorders, frame drum, bass drum, chimes, glasses, vibraphone
//   VSCO 2 CE             github.com/sgossner/VSCO-2-CE     flute, string sections, contrabass, horns
//   Cithara Barbarica     github.com/sfzinstruments         zither
namespace MakeSounds
{
struct Folk
{
    juce::String name, folder, wildcard;
    int octave;                              // what to add to the note in the file name: makers count differently
    int seconds;                             // the longest take
    bool loops;                              // a long note that goes on for as long as it is held
    int takes;                               // at most, for each note and strength
    std::vector<juce::String> strengths;     // parts of the file name, soft to loud; empty = one
    std::vector<Eq> eq {};
    std::vector<juce::String> pieces {};     // a drum: parts of the name, one note each from 0
};

inline juce::AudioBuffer<float> loadAt44 (const juce::File& f)
{
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr) { std::cout << "cannot read " << f.getFullPathName() << std::endl; return {}; }
    juce::AudioBuffer<float> in (2, (int) r->lengthInSamples + 64); in.clear();
    r->read (&in, 0, (int) r->lengthInSamples, 0, true, true);
    if (r->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
    if (r->sampleRate == 44100.0) return in;
    const double ratio = r->sampleRate / 44100.0;
    juce::AudioBuffer<float> out (2, (int) ((double) r->lengthInSamples / ratio)); out.clear();
    for (int c = 0; c < 2; ++c) { juce::WindowedSincInterpolator s; s.process (ratio, in.getReadPointer (c), out.getWritePointer (c), out.getNumSamples()); }
    return out;
}

/** The note a file name says, in the numbering where C4 is 60, or -1. */
inline int noteIn (const juce::String& name)
{
    static const std::regex pattern ("(?:^|_)([A-Ga-g])([#b]?)([0-7])(?:_|$)");
    const auto text = name.toStdString(); std::smatch m;
    if (! std::regex_search (text, m, pattern)) return -1;
    static constexpr int kSemitone[7] = { 9, 11, 0, 2, 4, 5, 7 };
    return 12 * (std::stoi (m[3]) + 1) + kSemitone[std::toupper (m[1].str()[0]) - 'A'] + (m[2] == "#" ? 1 : m[2] == "b" ? -1 : 0);
}

/** How a stretch of sound repeats, from -1 to 1. */
inline double alike (const float* a, const float* b, int n)
{
    double xy = 0, xx = 1e-9, yy = 1e-9;
    for (int i = 0; i < n; ++i) { xy += a[i] * b[i]; xx += a[i] * a[i]; yy += b[i] * b[i]; }
    return xy / std::sqrt (xx * yy);
}

/** Makes the end run into an earlier place without a seam. Returns { start, length }, and how well they matched. */
inline std::pair<juce::Range<int>, double> loop (juce::AudioBuffer<float>& b, double hz)
{
    const int n = b.getNumSamples(), fade = 11025, window = 2048;
    const int last = n - window - 8;
    const float* d = b.getReadPointer (0);
    juce::ignoreUnused (hz);
    double best = -2; int start = juce::jmin (n / 3, 44100), end = last;
    const int usual = start;
    // Where a player's tone wavers, another place may come back better.
    for (int tries = 0; tries < 24 && best < 0.9; ++tries)
    {
        const int from = tries == 0 ? usual : 22050 + (int) ((juce::int64) (n / 2 - 22050) * tries / 24);
        const int first = juce::jmax (from + fade + 22050, n - fade - 44100);
        for (const double least : { 0.6, -1.0 }) for (int at = first; at < last && (least > 0 || best < -1); ++at)
        {
            // Coarse first: most places are far off.
            if (alike (d + from, d + at, 256) < least) continue;
            const double level = std::abs (Devices::gainToDb (b.getRMSLevel (0, at, window)) - Devices::gainToDb (b.getRMSLevel (0, from, window)));
            if (const double q = alike (d + from, d + at, window) - 0.03 * level; q > best) { best = q; start = from; end = at; }
        }
    }
    // The last part before `end` turns into what comes before `start`.
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        float* s = b.getWritePointer (c);
        const int f = juce::jmin (fade, start);
        std::vector<float> before (s + start - f, s + start);
        const float same = (float) juce::jlimit (0.0, 1.0, alike (before.data(), s + end - f, f));   // the less alike, the more a plain fade would dip
        for (int i = 0; i < f; ++i) { const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) f); s[end - f + i] = s[end - f + i] * (1 - w) + before[(size_t) i] * w; s[end - f + i] /= std::sqrt ((1 - w) * (1 - w) + w * w + 2 * same * w * (1 - w)); }
        for (int i = 0; i < 4; ++i) s[end + i] = s[start + i];   // for reading between samples
    }
    b.setSize (b.getNumChannels(), end + 4, true);
    return { { start, end }, best };
}

/** Which instruments: those of the Celtic plugin and those of Soundscapes. */
inline std::vector<Folk> folkList()
{
    const juce::String wind ("VCSL/Aerophones/Edge-blown Aerophones/");
    const std::vector<Eq> breath { { T::highPass, 180, 0.7, 0 } };
    const juce::String strings ("VSCO-2-CE/Strings/"), struck ("VCSL/Idiophones/Struck Idiophones/");
    return
    {
        { "land-violins",       strings + "Violin Section/susVib", "*.wav", 12, 6, true, 1, { "_v2_" }, { { T::highPass, 150, 0.7, 0 } } },
        { "land-violas",        strings + "Viola Section/susvib", "*.wav", 12, 6, true, 1, { "_v2_" }, { { T::highPass, 100, 0.7, 0 } } },
        { "land-cellos",        strings + "Cello Section/susvib", "*.wav", 12, 6, true, 1, { "_v3_" }, { { T::highPass, 45, 0.7, 0 } } },
        { "land-basses",        strings + "Solo Contrabass/SusVib", "*.wav", 12, 6, true, 1, { "_v3_" }, { { T::highPass, 28, 0.7, 0 } } },
        { "land-horns",         "VSCO-2-CE/Brass/F Horn/sus", "*.wav", 12, 5, true, 1, { "_v2_" }, { { T::highPass, 45, 0.7, 0 } } },
        { "land-chimes",        struck + "Hand Chimes", "*.wav", 12, 5, false, 1, {} },
        { "land-bowed",         struck + "Vibraphone/Bowed", "*.wav", 12, 8, false, 1, {} },
        { "land-glass",         "VCSL/Idiophones/Friction Idiophones/Wine Glasses/Sustains/Slow", "*.wav", 12, 8, false, 1, {}, { { T::highPass, 200, 0.7, 0 } } },
        { "land-drum",          "VCSL/Membranophones/Struck Membranophones/Bass Drum 2", "*hit*.wav", 0, 4, false, 2, { "_pp", "_mp", "_mf", "_f_", "_ff_" }, {}, { "bassdrum_hit" } },
        { "celtic-harp",        "VCSL/Chordophones/Composite Chordophones/Folk Harp", "*.wav", 12, 7, false, 1, { "_v2", "_v3" } },
        { "celtic-whistle",     wind + "Baroque Soprano Recorder/Sustain", "*.wav", 12, 5, true, 1, {}, { { T::highPass, 300, 0.7, 0 }, { T::bell, 3200, 0.8, 4 }, { T::highShelf, 6000, 0.7, 5 } } },
        { "celtic-low-whistle", wind + "Baroque Alto Recorder/Sustain", "*.wav", 12, 5, true, 1, {}, breath },
        { "celtic-flute",       "VSCO-2-CE/Woodwinds/Flute/susvib", "*.wav", 12, 5, true, 1, {}, breath },
        { "celtic-dulcimer",    "VCSL/Chordophones/Composite Chordophones/Strumstick/Finger", "*.wav", 12, 6, false, 1, { "_vl1_", "_vl2_", "_vl3_" } },
        { "celtic-zither",      "cithara-barbarica/Samples", "*.wav", 0, 6, false, 2, { "sul_tasto", "_finger_", "_nail_" } },
        { "celtic-drum",        "VCSL/Membranophones/Struck Membranophones/Frame Drum", "*.wav", 0, 3, false, 2, { "_v2_", "_v3_" }, { { T::highPass, 35, 0.7, 0 } },
                                { "HDrumL_Hit_", "HDrumL_HitMuted", "HDrumS_Hit_", "HDrumS_HitMuted" } },
    };
}

inline bool folk (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only)
{
    for (auto& s : folkList())
    {
        if (! s.name.startsWith (only)) continue;
        const auto folder = sources.getChildFile (s.folder);
        auto files = folder.findChildFiles (juce::File::findFiles, true, s.wildcard); files.sort();
        std::vector<Slice> v; std::map<std::pair<int, int>, int> have;
        double worst = 1; juce::String moved; int unlooped = 0;
        for (auto& f : files)
        {
            const auto name = f.getFileNameWithoutExtension();
            int strength = s.strengths.empty() ? 0 : -1, note = -1;
            for (size_t i = 0; i < s.strengths.size(); ++i) if ((name + "_").contains (s.name == "land-drum" || s.strengths[i].endsWithChar ('_') ? s.strengths[i] : s.strengths[i] + "_")) strength = (int) i;
            for (size_t i = 0; i < s.pieces.size(); ++i) if (name.contains (s.pieces[i])) note = (int) i;
            if (s.pieces.empty()) note = noteIn (name);
            if (s.name == "celtic-zither" && note > 80) continue;   // its top string has no clear pitch
            if (name.contains ("muted") || note < 0 || strength < 0 || have[{ note + s.octave, strength }] >= s.takes) continue;

            auto b = loadAt44 (f); if (b.getNumSamples() < 4410) continue;
            for (auto& e : s.eq) { const auto c = Svf::Coefficients::make (e.type, 44100, e.hz, e.q, e.db); for (int k = 0; k < 2; ++k) { Svf z; float* d = b.getWritePointer (k); for (int i = 0; i < b.getNumSamples(); ++i) d[i] = z.process (d[i], c); } }

            double cents = 0;
            auto cut = trim (b, (double) s.seconds + (s.loops ? 2.5 : 0));
            if (s.pieces.empty())
            {
                const double right = 440 * std::pow (2.0, (note + s.octave - 69) / 12.0), hz = pitchOf (cut, right * 0.94, right * 1.06);
                note += s.octave;
                // A plucked string that has died away says little about its pitch.
                const float* d = cut.getReadPointer (0) + 13000;
                const double sure = hz > 0 ? alike (d, d + juce::roundToInt (44100 / hz), 8192) : 0;
                if (sure > 0.9) cents = 1200 * std::log2 (hz / right);
                if (sure <= 0.9 || std::abs (cents) > 35) moved << " " << name << " " << juce::String (cents, 0) << " (" << juce::String (sure, 2) << ")";
            }
            Slice slice { note, strength, {}, cents };
            if (s.loops)
            {
                // Without trim's fade at the end.
                const int from = [&] { const float level = 0.05f * peakOf (b, 0); int i = 0; while (i < b.getNumSamples() - 1 && std::abs (b.getSample (0, i)) < level) ++i; return juce::jmax (0, i - 200); }();
                int n = juce::jmin (s.seconds * 44100, b.getNumSamples() - from);
                const float steady = b.getRMSLevel (0, from + 44100, 22050);   // stop before the player does
                if (Devices::gainToDb (steady) < -46.0f) { moved << " [too quiet: " << name << "]"; continue; }   // more hiss than tone
                while (n > 88200 && b.getRMSLevel (0, from + n - 8820, 8820) < 0.6f * steady) n -= 2205;
                juce::AudioBuffer<float> x (2, n); for (int c = 0; c < 2; ++c) { x.copyFrom (c, 0, b, c, from, n); x.applyGainRamp (c, 0, 200, 0.0f, 1.0f); }
                const auto [range, quality] = loop (x, 0);
                worst = juce::jmin (worst, quality); if (quality < 0.7) { ++unlooped; moved << " [loop " << name << " " << juce::String (quality, 2) << "]"; }
                slice.loop = range; slice.audio = std::move (x);
            }
            else slice.audio = std::move (cut);
            ++have[{ note, strength }];
            v.push_back (std::move (slice));
        }
        if (v.empty()) { std::cout << "nothing for " << s.name << std::endl; return false; }
        if (! s.loops && s.pieces.empty())
        {
            // The strings of a real instrument are far from equally loud: bring them most of the way together, and call the loudest stroke the loudest.
            auto loudness = [] (const Slice& h) { const int from = 2205, n = juce::jmin (15435, h.audio.getNumSamples() - from); return juce::jmax (1.0e-5f, h.audio.getRMSLevel (0, from, n)); };
            std::map<int, std::vector<Slice*>> strings; for (auto& h : v) strings[h.note].push_back (&h);
            for (auto& [note, on] : strings)
            {
                float most = 0, peak = 0; for (auto* h : on) { most = juce::jmax (most, loudness (*h)); peak = juce::jmax (peak, peakOf (h->audio, 0), peakOf (h->audio, 1)); }
                const float g = juce::jmin (0.9f / peak, std::pow (0.12f / most, 0.85f));
                for (auto* h : on) h->audio.applyGain (g);
                if (s.takes > 1) continue;   // its strengths are ways of plucking
                std::stable_sort (on.begin(), on.end(), [&] (Slice* a, Slice* b2) { return loudness (*a) < loudness (*b2); });
                for (size_t i = 0; i < on.size(); ++i) on[i]->layer = (int) i;
            }
        }
        std::stable_sort (v.begin(), v.end(), [] (const Slice& a, const Slice& b2) { return std::pair (a.note, a.layer) < std::pair (b2.note, b2.layer); });

        // Long notes are equally loud from low to high; plucked ones keep what the strings do.
        if (s.loops) for (auto& h : v) h.audio.applyGain (0.16f / juce::jmax (1.0e-5f, h.audio.getRMSLevel (0, h.loop.getStart(), h.loop.getLength())));
        float peak = 1.0e-6f; for (auto& h : v) peak = juce::jmax (peak, h.audio.getMagnitude (0, h.audio.getNumSamples()));
        if (! s.loops || peak > 0.95f) for (auto& h : v) h.audio.applyGain (0.95f / peak);
        if (! write (out, s.name, v, index)) return false;
        std::set<int> notes; for (auto& h : v) notes.insert (h.note);
        std::cout << "    notes"; for (int n : notes) std::cout << " " << n; std::cout << (s.loops ? "  worst loop " + juce::String (worst, 2) : juce::String()) << "\n    noted" << moved << std::endl;
    }
    return true;
}

/** Only these, next to the sounds that are there. */
inline int runFolk (const juce::File& sources, const juce::File& out, const juce::String& only)
{
    const auto file = out.getChildFile ("sounds.json");
    auto all = juce::JSON::parse (file); if (all.getDynamicObject() == nullptr) { std::cout << "no sounds in " << out.getFullPathName() << std::endl; return 1; }
    if (! folk (sources, out, *all.getDynamicObject(), only) || ! played (sources, out, *all.getDynamicObject(), only) || ! pianos (sources, out, *all.getDynamicObject(), only)) return 1;
    file.replaceWithText (juce::JSON::toString (all, true));
    return 0;
}
}
