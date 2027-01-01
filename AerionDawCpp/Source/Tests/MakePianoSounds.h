#pragma once
#include "MakePlayedSounds.h"

// The pianos of Ivorygrave, from public-domain (CC0) recordings:
//   VCSL   github.com/sgossner/VCSL   Grand Piano, Steinway B (three strengths) and Upright Piano, Knight (two)
// Every second recorded note: none is played more than two semitones away. The instrument
// makes soft notes soft, so the files hold every strength equally loud. Both pianos were tuned
// well, with octaves a little wide as is usual (first and second partials within 4 cents of 440 Hz
// in the middle), so their pitch is left alone.
namespace MakeSounds
{
/** From just before the hammer, with a fade over the last part. */
inline juce::AudioBuffer<float> strike (const juce::AudioBuffer<float>& in, double seconds, float fadeShare)
{
    const float threshold = 0.012f * juce::jmax (peakOf (in, 0), peakOf (in, 1));
    int from = 0;
    while (from < in.getNumSamples() - 1 && std::abs (in.getSample (0, from)) < threshold && std::abs (in.getSample (1, from)) < threshold) ++from;
    from = juce::jmax (0, from - 60);
    const int n = juce::jmin ((int) (seconds * 44100), in.getNumSamples() - from), fade = (int) ((float) n * fadeShare);
    juce::AudioBuffer<float> out (2, n);
    for (int c = 0; c < 2; ++c)
    {
        out.copyFrom (c, 0, in, c, from, n);
        out.applyGainRamp (c, 0, juce::jmin (40, n), 0.0f, 1.0f);
        for (int i = 0; i < fade; ++i)
            out.getWritePointer (c)[n - fade + i] *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fade);
    }
    return out;
}

/** How loud a note seems: without the lowest rumble, over its first half second. */
inline float loudnessOf (const juce::AudioBuffer<float>& b)
{
    juce::AudioBuffer<float> x; x.makeCopyOf (b);
    filter (x, { T::highPass, 130, 0.6, 0 });
    const int n = juce::jmin (22050, x.getNumSamples());
    return juce::jmax (1.0e-5f, std::sqrt (0.5f * (juce::square (x.getRMSLevel (0, 0, n)) + juce::square (x.getRMSLevel (1, 0, n)))));
}

struct PianoSource { juce::String name, folder; std::regex pattern; int add; double longest; std::vector<juce::String> strengths; float loud; double low; };

inline bool piano (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const PianoSource& p)
{
    struct Found { juce::File file; int note, layer; };
    std::vector<Found> found; std::set<int> notes;
    for (auto& f : sources.getChildFile ("VCSL/Chordophones/Zithers").getChildFile (p.folder).findChildFiles (juce::File::findFiles, false, "*.wav"))
    {
        const auto name = f.getFileNameWithoutExtension().toStdString(); std::smatch m;
        if (! std::regex_match (name, m, p.pattern)) continue;
        static const char* kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        int k = 0; while (k < 12 && m[1].str() != kNames[k]) ++k;
        const int note = 12 * (std::stoi (m[2]) + 1) + k + p.add;
        int layer = p.strengths.empty() ? 0 : -1;
        for (size_t i = 0; i < p.strengths.size(); ++i) if (name.find (p.strengths[i].toStdString()) != std::string::npos) layer = (int) i;
        if (layer >= 0) { found.push_back ({ f, note, layer }); notes.insert (note); }
    }
    if (notes.empty()) { std::cout << "nothing for " << p.name << std::endl; return false; }
    std::set<int> keep { *notes.rbegin() }; int last = -100;
    for (int n : notes) if (n - last >= 3) { keep.insert (n); last = n; }

    std::vector<Slice> v; juce::String noted;
    for (auto& f : found)
    {
        if (! keep.contains (f.note)) continue;
        auto b = loadAt44 (f.file); if (b.getNumSamples() < 2205) { noted << " [short: " << f.file.getFileName() << "]"; continue; }
        filter (b, { T::highPass, juce::jmin (p.low, 0.6 * 440.0 * std::pow (2.0, (f.note - 69) / 12.0)), 0.7, 0 });
        const double seconds = juce::jmax (p.longest * 0.2, p.longest * std::pow (2.0, -(f.note - 21) / 36.0));
        Slice s { f.note, f.layer, strike (b, seconds, 0.45f) };
        s.audio.applyGain (p.loud / loudnessOf (s.audio));
        v.push_back (std::move (s));
    }
    // One peak must not make the whole piano quiet.
    for (auto& s : v) if (const float top = juce::jmax (peakOf (s.audio, 0), peakOf (s.audio, 1)); top > 0.95f) { noted << " [peak " << s.note << "/" << s.layer << " " << juce::String (top, 2) << "]"; s.audio.applyGain (0.95f / top); }
    return finish (out, p.name, v, index, noted);
}

/** All of them, or those whose name begins with `only`. */
inline bool pianos (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only)
{
    const auto wanted = [&] (const char* name) { return juce::String (name).startsWith (only); };
    const juce::String grand ("Grand Piano, Steinway B/"), upright ("Upright Piano, Knight/");
    const std::regex sus ("JHPiano_Sus_Close_([A-G]#?)(-?[0-9])_vl[2-4]_rr1"), rel ("JHPiano_NoSusRel_Close_([A-G]#?)(-?[0-9])_vl3_rr1"),
                     play ("Player_vl[12]_rr1_([A-G]#?)(-?[0-9])"), let ("Player_rel_rr1_([A-G]#?)(-?[0-9])");
    if (wanted ("piano-grand")       && ! piano (sources, out, index, { "piano-grand", grand + "Sus", sus, 0, 20.0, { "_vl2_", "_vl3_", "_vl4_" }, 0.09f, 24 })) return false;
    if (wanted ("piano-grand-off")   && ! piano (sources, out, index, { "piano-grand-off", grand + "Rel", rel, 0, 0.9, {}, 0.05f, 40 })) return false;
    if (wanted ("piano-upright")     && ! piano (sources, out, index, { "piano-upright", upright + "Sustains", play, 12, 14.0, { "_vl1_", "_vl2_" }, 0.09f, 26 })) return false;
    if (wanted ("piano-upright-off") && ! piano (sources, out, index, { "piano-upright-off", upright + "Releases", let, 12, 0.9, {}, 0.05f, 40 })) return false;
    if (wanted ("piano-pedal"))
    {
        std::vector<Slice> v;
        for (int up = 0; up < 2; ++up)
        {
            auto files = sources.getChildFile ("VCSL/Chordophones/Zithers").getChildFile (upright + (up ? "Pedal/Off" : "Pedal/On")).findChildFiles (juce::File::findFiles, false, "*.wav"); files.sort();
            for (auto& f : files) { auto s = strike (loadAt44 (f), 1.2, 0.5f); s.applyGain (0.5f / juce::jmax (1.0e-4f, peakOf (s, 0), peakOf (s, 1))); v.push_back ({ up, 0, std::move (s) }); }
        }
        if (! finish (out, "piano-pedal", v, index, {})) return false;
    }
    return true;
}
}
