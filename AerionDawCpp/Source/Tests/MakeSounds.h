#pragma once
#include "../Devices/Device.h"
#include <iostream>
#include <regex>
#include <set>

// AerionBench --make-sounds=<sources>,<output>: turns the public-domain (CC0)
// recordings in build/sample-sources into the sounds the Aetheris Suite ships.
// Sources, each cloned from github.com/sfzinstruments/karoryfer.<name>:
//   big-rusty-drums  f07ce00df34a46b6b08375be56fe116cf15782bc
//   unruly-drums     9bf75c2a1392f190cd1c264645653629f0b3a097
//   growlybass       4f483268fc66b5a6d5781d421c0d11b8d08d3fc6
// and github.com/freepats/electric-guitar-FSBS-direct as fsbs-guitar:
//   fsbs-guitar      4c1d54601836c3e1a262b0bb0f3dea0c0a881ad3
namespace MakeSounds
{
using Svf = Devices::Svf;
using T = Svf::Type;
struct Eq { T type; double hz, q, db; };

struct Spec
{
    juce::String name, folder;                                 // folder with a folder per microphone
    juce::String prefix;                                       // start of the file name
    std::vector<std::pair<juce::String, float>> close;         // microphone folder, share
    juce::StringArray over;                                    // one stereo or two mono microphones
    int layers, takes;
    double seconds;
    std::vector<Eq> eq {};                                     // on the close microphones
    float snap = 0;                                            // dB added to the first 12 ms
    float gate = 0;                                            // seconds after which the close microphone fades
};

inline std::map<std::pair<int, int>, juce::File> filesOf (const juce::File& dir, const juce::String& prefix)
{
    static const std::regex pattern ("_vl([0-9]+)_rr([0-9]+)$");
    std::map<std::pair<int, int>, juce::File> found;
    for (auto& f : dir.findChildFiles (juce::File::findFiles, true, "*.flac"))
    {
        const auto name = f.getFileNameWithoutExtension().toStdString();
        std::smatch m;
        if (f.getFileName().startsWith (prefix) && std::regex_search (name, m, pattern) && m.prefix().str() == prefix.toStdString())
            found[{ std::stoi (m[1]), std::stoi (m[2]) }] = f;
    }
    return found;
}

inline juce::AudioBuffer<float> load (const juce::File& f)
{
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    juce::AudioBuffer<float> b;
    if (r == nullptr) { std::cout << "cannot read " << f.getFullPathName() << std::endl; return b; }
    jassert (r->sampleRate == 44100.0);
    b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);
    return b;
}

struct Slice { int note = 0, layer = 0; juce::AudioBuffer<float> audio; double cents = 0; juce::Range<int> loop {}; };

inline float peakOf (const juce::AudioBuffer<float>& b, int c)   { return b.getMagnitude (c, 0, b.getNumSamples()); }
inline float rmsDb (const juce::AudioBuffer<float>& b, int c, double seconds)
{
    return Devices::gainToDb (b.getRMSLevel (c, 0, juce::jmin (b.getNumSamples(), (int) (44100 * seconds))));
}

/** Cuts the silence before the hit and fades the end. */
inline juce::AudioBuffer<float> trim (const juce::AudioBuffer<float>& in, double seconds)
{
    const float threshold = 0.05f * peakOf (in, 0);
    int from = 0;
    while (from < in.getNumSamples() - 1 && std::abs (in.getSample (0, from)) < threshold) ++from;
    from = juce::jmax (0, from - 44);
    const int n = juce::jmin ((int) (seconds * 44100), in.getNumSamples() - from);
    juce::AudioBuffer<float> out (in.getNumChannels(), n);
    for (int c = 0; c < in.getNumChannels(); ++c)
    {
        out.copyFrom (c, 0, in, c, from, n);
        out.applyGainRamp (c, 0, juce::jmin (20, n), 0.0f, 1.0f);
        const int fade = n * 2 / 5;
        for (int i = 0; i < fade; ++i)
            out.getWritePointer (c)[n - fade + i] *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fade);
    }
    return out;
}

inline bool write (const juce::File& dir, const juce::String& name, std::vector<Slice>& slices, juce::DynamicObject& index)
{
    juce::int64 total = 0;
    for (auto& s : slices) total += s.audio.getNumSamples();
    const int channels = slices.front().audio.getNumChannels();
    const auto file = dir.getChildFile (name + ".flac");
    file.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::FlacAudioFormat().createWriterFor (new juce::FileOutputStream (file), 44100, (unsigned) channels, 16, {}, 8));
    if (w == nullptr) { std::cout << "cannot write " << file.getFullPathName() << std::endl; return false; }

    // Levels relative to the loudest layer of each note.
    std::map<std::pair<int, int>, std::pair<double, juce::Array<juce::var>>> layers;
    int at = 0;
    for (auto& s : slices)
    {
        auto& l = layers[{ s.note, s.layer }];
        l.first += rmsDb (s.audio, 0, name.startsWith ("bass") || name.startsWith ("guitar") ? 0.6 : 0.08);
        juce::Array<juce::var> take { at, s.audio.getNumSamples(), std::round (s.cents * 10) / 10 };
        if (! s.loop.isEmpty()) { take.add (s.loop.getStart()); take.add (s.loop.getEnd()); }
        l.second.add (take);
        w->writeFromAudioSampleBuffer (s.audio, 0, s.audio.getNumSamples());
        at += s.audio.getNumSamples();
    }
    std::map<int, double> loudest;
    for (auto& [key, l] : layers) { l.first /= l.second.size(); auto [it, fresh] = loudest.try_emplace (key.first, l.first); if (! fresh) it->second = juce::jmax (it->second, l.first); }
    juce::Array<juce::var> list;
    juce::String shown;
    for (auto& [key, l] : layers)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("note", key.first); o->setProperty ("level", std::round ((l.first - loudest[key.first]) * 10) / 10); o->setProperty ("takes", l.second);
        list.add (o); shown << juce::String (l.first - loudest[key.first], 1) << "x" << l.second.size() << " ";
    }
    auto* entry = new juce::DynamicObject(); entry->setProperty ("layers", list);
    index.setProperty (juce::Identifier (name), entry);
    w.reset();
    std::cout << name.paddedRight (' ', 18) << juce::String (total / 44100.0, 1).paddedLeft (' ', 6) << " s  " << juce::String (file.getSize() / 1048576.0, 1).paddedLeft (' ', 5) << " MB  layers " << shown << std::endl;
    return true;
}

/** The pitch in Hz between two limits, or 0. */
inline double pitchOf (const juce::AudioBuffer<float>& b, double low, double high)
{
    const int from = 13000, n = 8192;
    if (b.getNumSamples() < from + n * 2) return 0;
    const float* d = b.getReadPointer (0) + from;
    double best = 0, where = 0; std::vector<double> r;
    const int a = (int) (44100 / high), z = (int) (44100 / low);
    for (int lag = a - 1; lag <= z + 1; ++lag)
    {
        double xy = 0, xx = 1e-9, yy = 1e-9;
        for (int i = 0; i < n; ++i) { xy += d[i] * d[i + lag]; xx += d[i] * d[i]; yy += d[i + lag] * d[i + lag]; }
        r.push_back (xy / std::sqrt (xx * yy));
    }
    for (size_t i = 1; i + 1 < r.size(); ++i)
        if (r[i] > best + 0.02 && r[i] >= r[i - 1] && r[i] >= r[i + 1])
        {
            best = r[i];
            where = (double) (a - 1) + (double) i + 0.5 * (r[i - 1] - r[i + 1]) / (r[i - 1] - 2 * r[i] + r[i + 1]);
        }
    return where > 0 ? 44100 / where : 0;
}

inline bool folk (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only = {});   // MakeFolkSounds.h
inline bool played (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only);   // MakePlayedSounds.h
inline bool pianos (const juce::File& sources, const juce::File& out, juce::DynamicObject& index, const juce::String& only);   // MakePianoSounds.h

/** The guitar, straight from its pickup: two strengths; three takes of the harder one, so that two guitarists never play the same. */
inline bool guitar (const juce::File& sources, const juce::File& out, juce::DynamicObject& index)
{
    static const std::regex pattern ("^([A-G]#?)([0-9])_s[0-9](_soft)?_0([0-9])$");
    static const char* kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    std::map<std::tuple<int, int, int>, juce::File> files;
    for (auto& f : sources.getChildFile ("fsbs-guitar/samples/bridge").findChildFiles (juce::File::findFiles, false, "*.wav"))
    {
        const auto name = f.getFileNameWithoutExtension().toStdString(); std::smatch m;
        if (! std::regex_match (name, m, pattern)) { std::cout << "what is " << name << std::endl; continue; }
        int k = 0; while (k < 12 && m[1].str() != kNames[k]) ++k;
        const int loud = m[3].matched ? 0 : 1, take = std::stoi (m[4]);
        if (take <= (loud ? 3 : 2)) files[{ 12 * (std::stoi (m[2]) + 1) + k, loud, take }] = f;
    }
    std::vector<Slice> v; std::map<int, juce::String> measured; float peak = 1.0e-6f;
    for (auto& [key, f] : files)
    {
        const auto [note, loud, take] = key;
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
        if (r == nullptr) { std::cout << "cannot read " << f.getFullPathName() << std::endl; return false; }
        juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples + 64); b.clear();
        r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        const double ratio = r->sampleRate / 44100.0;
        juce::AudioBuffer<float> mono (1, (int) ((double) r->lengthInSamples / ratio));
        juce::WindowedSincInterpolator().process (ratio, b.getReadPointer (0), mono.getWritePointer (0), mono.getNumSamples());
        auto cut = trim (mono, note < 52 ? 8.0 : note < 65 ? 6.5 : 5.0);
        // The hum below the lowest string is no part of a note.
        const auto hp = Svf::Coefficients::make (T::highPass, 44100, 45, 0.7); Svf hum; for (int i = 0; i < cut.getNumSamples(); ++i) cut.getWritePointer (0)[i] = hum.process (cut.getSample (0, i), hp);
        const double right = 440 * std::pow (2.0, (note - 69) / 12.0), hz = pitchOf (cut, right * 0.92, right * 1.08);
        const double cents = hz > 0 ? 1200 * std::log2 (hz / right) : 0;
        measured[note] << " " << juce::String (cents, 0); peak = juce::jmax (peak, peakOf (cut, 0));
        v.push_back ({ note, loud, std::move (cut), cents });
    }
    for (auto& [note, s] : measured) std::cout << "  guitar " << note << " sharp by" << s << std::endl;
    if (v.empty()) { std::cout << "missing fsbs-guitar" << std::endl; return false; }
    for (auto& h : v) h.audio.applyGain (0.95f / peak);
    return write (out, "guitar-picked", v, index);
}

/** Only the guitar, into a folder that has the others. */
inline int runGuitar (const juce::File& sources, const juce::File& out)
{
    auto all = juce::JSON::parse (out.getChildFile ("sounds.json"));
    if (! all.isObject() || ! guitar (sources, out, *all.getDynamicObject())) return 1;
    out.getChildFile ("sounds.json").replaceWithText (juce::JSON::toString (all, true));
    return 0;
}

inline int run (const juce::File& sources, const juce::File& out)
{
    out.createDirectory();
    const auto rusty = sources.getChildFile ("big-rusty-drums/Samples"), unruly = sources.getChildFile ("unruly-drums/Samples"), bass = sources.getChildFile ("growlybass/sustain");
    for (auto& f : { rusty, unruly, bass }) if (! f.isDirectory()) { std::cout << "missing " << f.getFullPathName() << std::endl; return 1; }

    const auto R = [&] (const char* p) { return rusty.getChildFile (p).getFullPathName(); };
    const auto U = [&] (const char* p) { return unruly.getChildFile (p).getFullPathName(); };
    const std::vector<Eq> tomEq { { T::highPass, 50, 0.7, 0 }, { T::bell, 420, 1.0, -7 }, { T::bell, 3800, 0.7, 8 } };
    const std::vector<Eq> metalTom { { T::highPass, 60, 0.8, 0 }, { T::bell, 450, 0.9, -11 }, { T::bell, 90, 1.1, 3 }, { T::highShelf, 3400, 0.7, 13 } };
    const std::vector<Eq> metalCymbal { { T::highPass, 400, 0.7, 0 } };
    const juce::StringArray oh { "oh" }, lr { "ohl", "ohr" };
    const std::vector<Spec> specs
    {
        { "rock-kick",     R ("kick_24/kick"), "k",        { { "kick", 1.0f } }, oh, 8, 4, 1.0, { { T::bell, 320, 0.9, -7 }, { T::bell, 62, 1.0, 3 }, { T::bell, 3200, 0.7, 10 } } },
        { "rock-snare",    R ("snare_14/center"), "sn_center",  { { "top", 0.75f }, { "btm", 0.35f } }, oh, 8, 4, 0.9, { { T::highPass, 90, 0.7, 0 }, { T::bell, 200, 1.0, 2 }, { T::highShelf, 5000, 0.7, 4 } } },
        { "rock-rim",      R ("snare_14/rimshot"), "sn_rims",   { { "top", 0.75f }, { "btm", 0.35f } }, oh, 6, 4, 0.9, { { T::highPass, 90, 0.7, 0 }, { T::bell, 200, 1.0, 2 }, { T::highShelf, 5000, 0.7, 3 } } },
        { "rock-stick",    R ("snare_14/sidestick"), "sn_ss",   { { "top", 1.0f } }, oh, 4, 3, 0.45 },
        { "rock-tom-high", R ("tom_14/center"), "t14",     { { "cl", 1.0f } }, oh, 5, 3, 1.7, tomEq },
        { "rock-tom-mid",  R ("tom_15/center"), "t15",     { { "cl", 1.0f } }, oh, 5, 3, 1.9, tomEq },
        { "rock-tom-low",  R ("tom_18/center"), "t18",     { { "cl", 1.0f } }, oh, 5, 3, 2.2, tomEq },
        { "rock-hat",      R ("hihat_14/cl"), "ht_cl",     { { "cl", 1.0f } }, oh, 6, 4, 0.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-hat-open", R ("hihat_14/ho"), "ht_ho",     { { "cl", 1.0f } }, oh, 4, 3, 2.4, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-hat-foot", R ("hihat_14/chik"), "ht_chik", { { "cl", 1.0f } }, oh, 3, 3, 0.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-ride",     R ("ride_22/rd"), "rd",         { { "cl", 1.0f } }, oh, 6, 3, 4.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-bell",     R ("ride_22/bl"), "rd_bl",      { { "cl", 1.0f } }, oh, 4, 2, 3.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-crash",    R ("crash_17/cr"), "cr",        { { "cl", 1.0f } }, oh, 5, 2, 6.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-china",    R ("china_18/cn"), "cn",        { { "cl", 1.0f } }, oh, 4, 2, 4.0, { { T::highPass, 250, 0.7, 0 } } },

        // More drums and cymbals, for either kit.
        { "rock-kick-open",  R ("kick_24_nodamp/kick"), "k_nodamp", { { "kick", 1.0f } }, oh, 6, 3, 1.5, { { T::bell, 320, 0.9, -5 }, { T::bell, 62, 1.0, 2 }, { T::bell, 3200, 0.7, 9 } } },
        { "rock-tom-floor",  R ("tom_22/center"), "t22",   { { "cl", 1.0f } }, oh, 5, 3, 2.4, tomEq },
        { "rock-tom-small",  U ("s13"), "s13_tom_clean",   { { "top", 1.0f } }, lr, 5, 3, 1.3, { { T::highPass, 70, 0.7, 0 }, { T::bell, 520, 1.0, -6 }, { T::bell, 4200, 0.7, 7 } } },
        { "rock-hat-loose",  R ("hihat_14/qo"), "ht_qo",   { { "cl", 1.0f } }, oh, 4, 4, 1.6, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-ride-sizzle", R ("ride_sizzle_19/rd"), "rds", { { "cl", 1.0f } }, oh, 5, 2, 4.0, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-crash-sizzle", R ("crash_sizzle_17/cr"), "crs", { { "cl", 1.0f } }, oh, 4, 2, 5.5, { { T::highPass, 250, 0.7, 0 } } },
        { "rock-stack",      R ("stack_3_layer/ed"), "st_ed", { { "cl", 1.0f } }, oh, 5, 3, 1.4, { { T::highPass, 300, 0.7, 0 } } },
        { "metal-kick-loose", U ("k20"), "kick_dirty",     { { "in", 1.0f }, { "out", 0.25f } }, oh, 6, 4, 0.8, { { T::bell, 300, 0.7, -11 }, { T::bell, 60, 1.1, 4 }, { T::bell, 4200, 0.7, 13 }, { T::highShelf, 6500, 0.7, 8 } }, 6, 0.30f },
        { "metal-snare-14",  U ("s14"), "s14_center",      { { "top", 0.8f }, { "btm", 0.4f } }, lr, 7, 4, 0.9, { { T::highPass, 100, 0.7, 0 }, { T::bell, 200, 1.1, 3 }, { T::bell, 520, 1.0, -5 }, { T::highShelf, 4500, 0.7, 6 } }, 3 },
        { "metal-snare-14-rim", U ("s14"), "s14_rimshot",  { { "top", 0.8f }, { "btm", 0.4f } }, lr, 6, 4, 0.9, { { T::highPass, 100, 0.7, 0 }, { T::bell, 200, 1.1, 3 }, { T::bell, 520, 1.0, -5 }, { T::highShelf, 4500, 0.7, 6 } }, 3 },
        { "metal-snare-22",  U ("s22"), "s22_center",      { { "top", 0.8f }, { "btm", 0.5f } }, lr, 6, 4, 1.4, { { T::highPass, 60, 0.7, 0 }, { T::bell, 420, 0.9, -6 }, { T::highShelf, 4000, 0.7, 8 } }, 3 },
        { "metal-snare-22-edge", U ("s22"), "s22_edge",    { { "top", 0.8f }, { "btm", 0.5f } }, lr, 5, 4, 1.4, { { T::highPass, 60, 0.7, 0 }, { T::bell, 420, 0.9, -6 }, { T::highShelf, 4000, 0.7, 8 } }, 3 },
        { "metal-tom-small", U ("s13"), "s13_tom_clean",   { { "top", 1.0f } }, lr, 5, 3, 0.9, { { T::highPass, 80, 0.8, 0 }, { T::bell, 520, 0.9, -9 }, { T::bell, 125, 1.1, 3 }, { T::highShelf, 3600, 0.7, 11 } }, 4, 0.40f },
        { "metal-tom-floor", R ("tom_22/center"), "t22",   { { "cl", 1.0f } }, oh, 5, 3, 1.6, metalTom, 4, 0.75f },
        { "metal-hat-loose", U ("h14"), "hh_loose_shank",  { { "cl", 1.0f } }, lr, 5, 4, 1.4, metalCymbal },
        { "metal-ride-edge", U ("r20"), "ride_edge",       { { "cl", 1.0f } }, oh, 4, 2, 4.5, metalCymbal },

        { "metal-kick",    U ("k20"), "kick_clean",  { { "in", 1.0f }, { "out", 0.25f } }, oh, 8, 4, 0.7, { { T::bell, 300, 0.7, -11 }, { T::bell, 60, 1.1, 5 }, { T::bell, 4200, 0.7, 15 }, { T::highShelf, 6500, 0.7, 9 } }, 9, 0.20f },
        { "metal-snare",   U ("s13"), "s13_rimshot", { { "top", 0.8f }, { "btm", 0.4f } }, lr, 6, 4, 0.8, { { T::highPass, 110, 0.7, 0 }, { T::bell, 210, 1.1, 4 }, { T::bell, 550, 1.0, -5 }, { T::highShelf, 4500, 0.7, 6 } }, 4 },
        { "metal-snare-2", U ("s13"), "s13_center",  { { "top", 0.8f }, { "btm", 0.4f } }, lr, 7, 4, 0.8, { { T::highPass, 110, 0.7, 0 }, { T::bell, 210, 1.1, 4 }, { T::bell, 550, 1.0, -5 }, { T::highShelf, 4500, 0.7, 6 } }, 4 },
        { "metal-stick",   U ("s13"), "s13_sstick",  { { "top", 1.0f } }, lr, 4, 3, 0.45 },
        { "metal-tom-high", R ("tom_14/center"), "t14",    { { "cl", 1.0f } }, oh, 4, 3, 1.1, metalTom, 4, 0.5f },
        { "metal-tom-mid",  R ("tom_15/center"), "t15",    { { "cl", 1.0f } }, oh, 4, 3, 1.2, metalTom, 4, 0.55f },
        { "metal-tom-low",  R ("tom_18/center"), "t18",    { { "cl", 1.0f } }, oh, 4, 3, 1.4, metalTom, 4, 0.65f },
        { "metal-hat",      U ("h14"), "hh_tight_shank",   { { "cl", 1.0f } }, lr, 6, 4, 0.4, metalCymbal },
        { "metal-hat-open", U ("h14"), "hh_open_shank",    { { "cl", 1.0f } }, lr, 4, 3, 2.4, metalCymbal },
        { "metal-hat-foot", U ("h14"), "hh_footchik",      { { "cl", 1.0f } }, lr, 3, 3, 0.5, metalCymbal },
        { "metal-ride",     U ("r20"), "ride_bow",         { { "cl", 1.0f } }, oh, 6, 3, 4.0, metalCymbal },
        { "metal-bell",     U ("r20"), "ride_bell",        { { "cl", 1.0f } }, oh, 4, 2, 3.0, metalCymbal },
        { "metal-crash",    U ("c16"), "cr_edge",          { { "cl", 1.0f } }, oh, 5, 2, 5.0, metalCymbal },
    };

    auto index = std::make_unique<juce::DynamicObject>();
    std::map<juce::String, float> overGain;   // one per source, so its overheads keep their balance
    auto overOf = [&] (const Spec& s) { return s.folder.contains ("rusty") ? juce::String ("rusty") : juce::String ("unruly"); };

    // The crash is the loudest thing in the overheads and sets their level.
    auto hits = [&] (const Spec& s, bool loudestOnly)
    {
        std::vector<Slice> v;
        const juce::File dir (s.folder);
        std::vector<std::map<std::pair<int, int>, juce::File>> close, over;
        for (auto& c : s.close) close.push_back (filesOf (dir.getChildFile (c.first), s.prefix));
        for (auto& o : s.over)  over.push_back  (filesOf (dir.getChildFile (o), s.prefix));
        std::set<int> all; for (auto& f : close[0]) all.insert (f.first.first);
        const std::vector<int> have (all.begin(), all.end());
        if (have.empty()) { std::cout << "nothing for " << s.name << std::endl; return v; }
        std::set<int> wanted;
        const int k = juce::jmin (s.layers, (int) have.size());
        for (int i = 0; i < k; ++i) wanted.insert (have[k == 1 ? have.size() - 1 : (size_t) juce::roundToInt ((double) i * (double) (have.size() - 1) / (k - 1))]);
        if (loudestOnly) wanted = { have.back() };

        for (int layer : wanted)
        {
            int taken = 0;
            for (auto& [key, first] : close[0])
            {
                if (key.first != layer || taken >= s.takes) continue;
                bool complete = true;
                for (auto* list : { &close, &over }) for (auto& m : *list) complete = complete && m.count (key) > 0;
                if (! complete) continue;
                auto c = load (first);
                juce::AudioBuffer<float> all3 (3, c.getNumSamples()); all3.clear();
                auto mixIn = [&] (int channel, const juce::AudioBuffer<float>& b, int from, float gain) { if (b.getNumChannels() > 0) all3.addFrom (channel, 0, b, juce::jmin (from, b.getNumChannels() - 1), 0, juce::jmin (b.getNumSamples(), all3.getNumSamples()), gain); };
                mixIn (0, c, 0, s.close[0].second);
                for (size_t i = 1; i < close.size(); ++i)
                {
                    // The bottom microphone hears the skin move the other way: add it in the polarity that helps.
                    const auto b = load (close[i][key]);
                    double same = 0; for (int n = 0; n < juce::jmin (b.getNumSamples(), c.getNumSamples(), 4410); ++n) same += b.getSample (0, n) * c.getSample (0, n);
                    mixIn (0, b, 0, s.close[i].second * (same < 0 ? -1.0f : 1.0f));
                }
                if (over.size() == 1)
                {
                    // Big Rusty Drums is heard from the stool, Unruly Drums from in front; in front it is.
                    const auto b = load (over[0][key]); const int left = s.folder.contains ("rusty") ? 1 : 0;
                    mixIn (1, b, left, 1); mixIn (2, b, 1 - left, 1);
                }
                else for (int i = 0; i < 2; ++i) mixIn (1 + i, load (over[(size_t) i][key]), 0, 1);
                v.push_back ({ 0, layer, trim (all3, s.seconds) });
                ++taken;
            }
        }
        return v;
    };
    for (auto& s : specs)
        if (s.name == "rock-crash" || s.name == "metal-crash")
        {
            float peak = 1.0e-4f;
            for (auto& h : hits (s, true)) peak = juce::jmax (peak, peakOf (h.audio, 1), peakOf (h.audio, 2));
            overGain[overOf (s)] = 0.6f / peak;
        }

    for (auto& s : specs)
    {
        auto v = hits (s, false);
        if (v.empty()) return 1;
        float peak = 1.0e-6f, over = 0;
        for (auto& h : v)
        {
            float* d = h.audio.getWritePointer (0);
            const int n = h.audio.getNumSamples();
            for (auto& e : s.eq)
            {
                const auto c = Svf::Coefficients::make (e.type, 44100, e.hz, e.q, e.db);
                Svf f; for (int i = 0; i < n; ++i) d[i] = f.process (d[i], c);
            }
            for (int i = 0; i < n; ++i)
            {
                const float t = (float) i / 44100.0f;
                d[i] *= 1.0f + (Devices::dbToGain (s.snap) - 1.0f) * std::exp (-t / 0.006f);
                if (s.gate > 0 && t > s.gate) d[i] *= std::exp (-(t - s.gate) * 14.0f);
            }
            peak = juce::jmax (peak, peakOf (h.audio, 0));
            for (int c : { 1, 2 }) { h.audio.applyGain (c, 0, n, overGain[overOf (s)]); over = juce::jmax (over, peakOf (h.audio, c)); }
        }
        const float overs = over > 0.98f ? 0.98f / over : 1.0f;
        for (auto& h : v) { h.audio.applyGain (0, 0, h.audio.getNumSamples(), 0.95f / peak); for (int c : { 1, 2 }) h.audio.applyGain (c, 0, h.audio.getNumSamples(), overs); }
        std::cout << "  overhead peak " << juce::String (over, 2) << "  close rms " << juce::String (rmsDb (v.back().audio, 0, 0.08), 1) << "  over rms " << juce::String (rmsDb (v.back().audio, 1, 0.08), 1) << " " << juce::String (rmsDb (v.back().audio, 2, 0.08), 1) << "  ";
        if (! write (out, s.name, v, *index)) return 1;
    }

    // The bass: three strengths, two takes.
    std::vector<Slice> v;
    std::map<int, juce::String> measured;
    static const char* kNames[] = { "c", "db", "d", "eb", "e", "f", "gb", "g", "ab", "a", "bb", "b" };
    for (int octave = 1; octave <= 6; ++octave)
        for (int k = 0; k < 12; ++k)
            for (int strength = 0; strength < 4; ++strength)
                for (int take = 1; take <= 2; ++take)
                {
                    static const char* kStrength[] = { "pp", "p", "f", "ff" };
                    const auto f = bass.getChildFile (juce::String (kNames[k]) + juce::String (octave) + "_" + kStrength[strength] + "_rr" + juce::String (take) + ".wav");
                    if (! f.existsAsFile() || strength == 0) continue;
                    const int note = 12 * octave + k;   // the files are named an octave too high; the pitch check below shows it
                    auto b = load (f);
                    juce::AudioBuffer<float> mono (1, b.getNumSamples()); mono.copyFrom (0, 0, b, 0, 0, b.getNumSamples());
                    if (strength == 2 && take == 1) measured[note] << juce::String (pitchOf (mono, 28, 700), 1) << " Hz (name says " << juce::String (440 * std::pow (2.0, (note - 69) / 12.0), 1) << ")  sharp by";
                    auto cut = trim (mono, note > 60 ? 4.0 : 6.0);
                    const double right = 440 * std::pow (2.0, (note - 69) / 12.0), hz = pitchOf (cut, right * 0.92, right * 1.08);
                    const double cents = hz > 0 ? 1200 * std::log2 (hz / right) : 0;
                    measured[note] << " " << juce::String (cents, 0);
                    v.push_back ({ note, strength, std::move (cut), cents });
                }
    float peak = 1.0e-6f; for (auto& h : v) peak = juce::jmax (peak, peakOf (h.audio, 0));
    for (auto& h : v) h.audio.applyGain (0.95f / peak);
    for (auto& [note, s] : measured) std::cout << "  bass " << note << ": " << s << std::endl;
    if (v.empty() || ! write (out, "bass-fingered", v, *index)) return 1;

    if (! guitar (sources, out, *index) || ! folk (sources, out, *index) || ! played (sources, out, *index, {}) || ! pianos (sources, out, *index, {})) return 1;
    out.getChildFile ("sounds.json").replaceWithText (juce::JSON::toString (juce::var (index.release()), true));
    out.getChildFile ("LICENSE.txt").replaceWithText ("You owe nobody a credit for using the recordings in this folder. All are in the public domain (CC0 1.0), but for the fiddle,\nwhich its maker lets everybody use \"for any projects, without restrictions\".\n"
        "They were made from Big Rusty Drums, Unruly Drums, Growlybass, Cithara Barbarica, Shinyguitar, Pastabass and Legato Vocal by Karoryfer Samples:\nhttps://github.com/sfzinstruments\n"
        "from the Electric Guitar FSBS, Spanish Classical Guitar and Bagpipe (played by Gilles Sadowski) by FreePats:\nhttps://github.com/freepats\n"
        "from the violin of the University of Iowa Electronic Music Studios, by Lawrence Fritts:\nhttps://theremin.music.uiowa.edu/MIS.html\n"
        "and from VSCO 2 Community Edition and the Versilian Community Sample Library by Versilian Studios:\nhttps://github.com/sgossner\nhttps://vis.versilstudios.com/vsco-community.html\nhttps://creativecommons.org/publicdomain/zero/1.0/\n");
    return 0;
}
}
