#pragma once
#include "MakeFolkSounds.h"

// Recordings that need more than a list entry (MakeFolkSounds.h):
//   Iowa violin (2012)   theremin.music.uiowa.edu/MIS.html   fiddle: whole scales in one file, "without restrictions"
//   Bagpipe              github.com/freepats/bagpipe (CC0)   pipes and their drones
//   Legato Vocal         github.com/sfzinstruments/legato_vocal_tutorial (CC0)   a man's "ah"
//   Shinyguitar          github.com/sfzinstruments/karoryfer.shinyguitar (CC0)   steel-string guitar, by microphone
//   Spanish guitar       github.com/freepats/spanish-classical-guitar (CC0)   nylon-string guitar
//   Pastabass            github.com/sfzinstruments/karoryfer.pastabass (CC0)   flatwound bass, fingered; named an octave too high
namespace MakeSounds
{
inline double rightHz (int note)   { return 440 * std::pow (2.0, (note - 69) / 12.0); }

/** A long note, from its start, that goes on without end. Null if it is too short or too quiet. */
inline std::optional<Slice> sustained (const juce::AudioBuffer<float>& b, int note, int layer, double seconds, juce::String& noted)
{
    const float least = 0.05f * peakOf (b, 0); int from = 0;
    while (from < b.getNumSamples() - 1 && std::abs (b.getSample (0, from)) < least) ++from;
    from = juce::jmax (0, from - 200);
    int n = juce::jmin ((int) (seconds * 44100), b.getNumSamples() - from);
    if (n < 88200) return {};
    const float steady = b.getRMSLevel (0, from + 44100, 22050);
    while (n > 88200 && b.getRMSLevel (0, from + n - 8820, 8820) < 0.6f * steady) n -= 2205;
    juce::AudioBuffer<float> x (2, n);
    for (int c = 0; c < 2; ++c) { x.copyFrom (c, 0, b, c, from, n); x.applyGainRamp (c, 0, 200, 0.0f, 1.0f); }
    const double hz = pitchOf (x, rightHz (note) * 0.95, rightHz (note) * 1.05);
    Slice s { note, layer, {}, hz > 0 ? 1200 * std::log2 (hz / rightHz (note)) : 0 };
    const auto [range, quality] = loop (x, 0);
    if (quality < 0.4) return {};   // it would be heard
    if (quality < 0.7) noted << " [loop " << note << " " << juce::String (quality, 2) << "]";
    if (std::abs (s.cents) > 25) noted << " " << note << ":" << juce::String (s.cents, 0);
    s.loop = range; s.audio = std::move (x);
    s.audio.applyGain (0.16f / juce::jmax (1.0e-5f, s.audio.getRMSLevel (0, range.getStart(), range.getLength())));
    return s;
}

/** Equally loud long notes, written. */
inline bool finish (const juce::File& out, const juce::String& name, std::vector<Slice>& v, juce::DynamicObject& index, const juce::String& noted)
{
    if (v.empty()) { std::cout << "nothing for " << name << std::endl; return false; }
    std::stable_sort (v.begin(), v.end(), [] (const Slice& a, const Slice& b) { return std::pair (a.note, a.layer) < std::pair (b.note, b.layer); });
    float peak = 1.0e-6f; for (auto& h : v) peak = juce::jmax (peak, h.audio.getMagnitude (0, h.audio.getNumSamples()));
    if (peak > 0.95f) for (auto& h : v) h.audio.applyGain (0.95f / peak);
    if (! write (out, name, v, index)) return false;
    std::set<int> notes; for (auto& h : v) notes.insert (h.note);
    std::cout << "    " << notes.size() << " notes from " << *notes.begin() << " to " << *notes.rbegin() << "  peak " << juce::String (peak, 2) << "  noted" << noted << std::endl;
    return true;
}

inline void filter (juce::AudioBuffer<float>& b, const Eq& e)
{
    const auto c = Svf::Coefficients::make (e.type, 44100, e.hz, e.q, e.db);
    for (int k = 0; k < b.getNumChannels(); ++k) { Svf z; float* d = b.getWritePointer (k); for (int i = 0; i < b.getNumSamples(); ++i) d[i] = z.process (d[i], c); }
}

/** The fiddle: scales on each string. The same note on another string is another take. */
inline bool fiddle (const juce::File& sources, const juce::File& out, juce::DynamicObject& index)
{
    static const std::regex pattern ("arco\\.(mf|ff)\\.sul([GDAE])\\.([A-G]b?[0-9])([A-G]b?[0-9])?\\.stereo");
    auto files = sources.getChildFile ("iowa-violin").findChildFiles (juce::File::findFiles, false, "*.stereo.aif"); files.sort();
    std::vector<Slice> v; std::map<std::pair<int, int>, int> have; juce::String noted; std::map<int, juce::String> strings;
    auto add = [&] (const juce::String& strength, juce::juce_wchar string, int from, int to)
    {
        for (auto& f : files)
        {
            const auto name = f.getFileName().toStdString(); std::smatch m;
            if (! std::regex_search (name, m, pattern) || strength != juce::String (m[1].str()) || (juce::juce_wchar) m[2].str()[0] != string) continue;
            const int low = noteIn (juce::String (m[3].str())), high = m[4].matched ? noteIn (juce::String (m[4].str())) : low;
            auto all = loadAt44 (f); filter (all, { T::highPass, 160, 0.7, 0 });
            const int hop = 882, hops = all.getNumSamples() / hop; std::vector<float> level ((size_t) hops);
            for (int i = 0; i < hops; ++i) level[(size_t) i] = all.getRMSLevel (0, i * hop, hop);
            const float least = 0.012f * *std::max_element (level.begin(), level.end());
            for (int i = 0; i < hops;)
            {
                if (level[(size_t) i] < least) { ++i; continue; }
                int j = i, quiet = 0; while (j < hops && quiet < 6) { quiet = level[(size_t) j] < least ? quiet + 1 : 0; ++j; }
                const int start = juce::jmax (0, i * hop - 400), n = juce::jmin (all.getNumSamples(), (j - quiet) * hop) - start;
                i = j;
                if (n < 88200) continue;
                juce::AudioBuffer<float> one (2, n); for (int c = 0; c < 2; ++c) one.copyFrom (c, 0, all, c, start, n);
                // Which note of the scale: the shortest period that repeats about as well as the best one.
                const float* d = one.getReadPointer (0) + n / 3; std::vector<double> fit; double best = 0;
                for (int k = low; k <= high; ++k) { double q = 0; for (double off : { -0.3, -0.15, 0.0, 0.15, 0.3 }) q = juce::jmax (q, alike (d, d + juce::roundToInt (44100 / rightHz (k) * std::pow (2.0, off / 12)), 4096)); fit.push_back (q); best = juce::jmax (best, q); }
                int note = -1;
                for (int k = high; k >= low && note < 0; --k)
                    if (fit[(size_t) (k - low)] > 0.9 * best) { note = k; while (note > low && fit[(size_t) (note - 1 - low)] > fit[(size_t) (note - low)]) --note; }
                if (best < 0.6 || note < from || note > to) continue;
                const int layer = strength == "ff" ? 1 : 0;
                if (have[{ note, layer }] >= (layer == 0 ? 2 : 1)) continue;
                if (auto s = sustained (one, note, layer, 4.0, noted)) { ++have[{ note, layer }]; strings[note] << string; v.push_back (std::move (*s)); }
            }
        }
    };
    // Each note where a fiddler would play it, then where else it lies.
    add ("mf", 'G', 55, 61); add ("mf", 'D', 62, 68); add ("mf", 'A', 69, 75); add ("mf", 'E', 76, 100);
    add ("mf", 'G', 62, 72); add ("mf", 'D', 69, 80); add ("mf", 'A', 76, 90);
    add ("ff", 'G', 55, 61); add ("ff", 'D', 62, 68); add ("ff", 'A', 69, 75); add ("ff", 'E', 76, 100);
    for (int n = 55; n <= 96; ++n) if (strings[n].isEmpty()) noted << " missing " << n;
    return finish (out, "celtic-fiddle", v, index, noted);
}

/** Files that are one long note each. `add`: what the maker's numbering of octaves is off by. */
inline bool longNotes (const juce::File& sources, const juce::String& folder, const juce::File& out, const juce::String& name, juce::DynamicObject& index,
                       int add, double seconds, const juce::String& having, const juce::String& without, const std::vector<Eq>& eq)
{
    auto files = sources.getChildFile (folder).findChildFiles (juce::File::findFiles, false, "*.flac;*.wav"); files.sort();
    std::vector<Slice> v; juce::String noted;
    for (auto& f : files)
    {
        const auto called = f.getFileNameWithoutExtension(); const int note = noteIn (called);
        if (note < 0 || ! called.contains (having) || (without.isNotEmpty() && called.contains (without))) continue;
        auto b = loadAt44 (f); for (auto& e : eq) filter (b, e);
        if (auto s = sustained (b, note + add, 0, seconds, noted)) v.push_back (std::move (*s));
    }
    return finish (out, name, v, index, noted);
}

/** A plucked string for Ravenstring and Grimroot: mono, each note equally loud, its strengths as they were. */
struct Plucked { juce::String name, folder; std::regex pattern; std::vector<juce::String> strengths; int add, takes; double seconds; double hum; };
inline bool plucked (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const Plucked& p)
{
    auto files = sources.getChildFile (p.folder).findChildFiles (juce::File::findFiles, false, "*.flac;*.wav"); files.sort();
    std::vector<Slice> v; std::map<std::pair<int, int>, int> have; juce::String noted;
    for (auto& f : files)
    {
        const auto name = f.getFileNameWithoutExtension().toStdString(); std::smatch m;
        if (! std::regex_match (name, m, p.pattern)) continue;
        const int note = noteIn (juce::String (m[1].str())) + p.add;
        int layer = p.strengths.empty() ? 0 : -1; for (size_t i = 0; i < p.strengths.size(); ++i) if (p.strengths[i] == juce::String (m[2].str())) layer = (int) i;
        if (layer < 0 || have[{ note, layer }] >= p.takes) continue;
        auto b = loadAt44 (f); juce::AudioBuffer<float> mono (1, b.getNumSamples());
        mono.copyFrom (0, 0, b, 0, 0, b.getNumSamples()); mono.applyGain (0.5f); mono.addFrom (0, 0, b, 1, 0, b.getNumSamples(), 0.5f);
        filter (mono, { T::highPass, p.hum, 0.7, 0 });
        auto cut = trim (mono, p.seconds * (note < 55 ? 1.0 : note < 67 ? 0.8 : 0.6));
        const double hz = pitchOf (cut, rightHz (note) * 0.95, rightHz (note) * 1.05);
        double cents = hz > 0 ? 1200 * std::log2 (hz / rightHz (note)) : 0;
        if (std::abs (cents) > 30) { noted << " " << note << ":" << juce::String (cents, 0); if (std::abs (cents) > 60) cents = 0; }
        ++have[{ note, layer }]; v.push_back ({ note, layer, std::move (cut), cents });
    }
    std::map<int, float> loudest; for (auto& h : v) loudest[h.note] = juce::jmax (loudest[h.note], h.audio.getRMSLevel (0, 0, juce::jmin (26460, h.audio.getNumSamples())));
    for (auto& h : v) h.audio.applyGain (0.12f / juce::jmax (1.0e-5f, loudest[h.note]));
    return finish (out, p.name, v, index, noted);
}

/** All of these, or those whose name begins with `only`. */
inline bool played (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only)
{
    const auto wanted = [&] (const char* name) { return juce::String (name).startsWith (only); };
    if (wanted ("celtic-fiddle") && ! fiddle (sources, out, index)) return false;
    if (wanted ("celtic-pipes") && ! longNotes (sources, "bagpipe/samples", out, "celtic-pipes", index, 0, 5, "_3", "drone", { { T::highPass, 200, 0.7, 0 } })) return false;
    if (wanted ("celtic-drone") && ! longNotes (sources, "bagpipe/samples", out, "celtic-drone", index, 0, 8, "drone", {}, { { T::highPass, 60, 0.7, 0 } })) return false;
    if (wanted ("land-men") && ! longNotes (sources, "legato-vocal/Samples/vowel_sustain/a", out, "land-men", index, -12, 5, {}, {}, { { T::highPass, 55, 0.7, 0 } })) return false;
    if (wanted ("guitar-steel") && ! plucked (sources, out, index, { "guitar-steel", "shinyguitar/Samples/acoustic", std::regex ("([a-g]b?[0-9])_vl([2-4])_rr([0-9])_1"), { "2", "3", "4" }, 0, 3, 7.0, 60 })) return false;
    if (wanted ("guitar-nylon") && ! plucked (sources, out, index, { "guitar-nylon", "spanish-guitar/samples", std::regex ("([A-G]#?[0-9])"), {}, 0, 1, 8.0, 40 })) return false;
    if (wanted ("bass-soft") && ! plucked (sources, out, index, { "bass-soft", "pastabass/samples/fetuccine", std::regex ("([a-g]b?[0-9])_vl([1-4])_rr([0-9])"), { "1", "2", "3", "4" }, -12, 2, 7.0, 25 })) return false;
    return true;
}
}
