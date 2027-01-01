#include "GuitarPro.h"
#include "Sheet.h"
#include "ScoreTrack.h"
#include "ChordShapes.h"
#include "Pedal.h"
#include "../UndoStep.h"
#include "../Devices/Device.h"

namespace Aerion::GuitarPro
{
namespace te = tracktion;

static AudioEngineManager::PluginChoice instrumentFor (const Track& t)
{
    juce::String device = "synth", preset;
    if (t.drums) device = "drums";
    else if (t.program >= 32 && t.program < 40) device = "bass";
    else if (t.program >= 0 && t.program < 8 && t.strings.empty())
    {
        device = "piano";
        preset = t.program == 4 || t.program == 5 ? "Tines" : t.program == 3 ? "Tavern Upright" : "Close Grand";
    }
    else if ((t.program >= 24 && t.program < 32) || (t.strings.size() >= 6 && t.program < 24 && t.program > 7) || t.program == 105)
    {
        device = "guitar";
        preset = t.program == 24 ? "Nylon Lullaby" : t.program == 25 || t.program == 105 ? "Campfire"
               : t.program == 28 ? "Chug Machine"  : t.program == 29 || t.program == 30 ? "Tremolo Storm" : "Glass Morning";
    }
    for (auto& info : Devices::all())
        if (device == info.id)
            return { Devices::describe (info), preset };
    return {};
}

/** A note goes on through a tie, with what is written beside the tied one. */
static void extend (Score::Technique& t, const Score::Technique& more, double length, double added)
{
    const double all = juce::jmax (1.0e-6, length + added), first = length / all;
    auto join = [&] (Score::Curve& c, const Score::Curve& next)
    {
        if (c.empty() && next.empty()) return;
        if (c.empty()) c.push_back ({ 0, 0.0f });    // straight up to the tie
        else for (auto& p : c) p.at = juce::roundToInt (p.at * first);
        if (! next.empty() && c.size() == 1 && c.front().at == 0) c.push_back ({ juce::roundToInt (60.0 * first), c.front().semitones });
        for (auto& p : next) c.push_back ({ juce::roundToInt (60.0 * first + p.at * (1.0 - first)), p.semitones });
    };
    join (t.bend, more.bend);
    join (t.whammy, more.whammy);
    t.vibrato = juce::jmax (t.vibrato, more.vibrato);
    t.letRing = t.letRing || more.letRing;
    t.hammer = more.hammer;               // what leads to the next note stands at the end
    t.slideTo = more.slideTo;
    t.slideOut = more.slideOut;
}

te::MidiClip* import (AudioEngineManager& engine, const juce::File& file, double startSeconds, juce::String& problem)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data)) { problem = "The file could not be read."; return nullptr; }
    const bool xml = file.hasFileExtension ("musicxml;mxl;xml"), text = file.hasFileExtension ("tab;txt");
    const auto song = xml ? Score::readMusicXml (data, problem) : text ? Score::readAsciiTab (juce::String::createStringFromData (data.getData(), (int) data.getSize()), problem) : read (data, problem);
    if (! song) return nullptr;
    const juce::String kind (xml ? "MusicXML" : text ? "Tablature" : "Guitar Pro");

    const auto order = song->order();
    bool anyNotes = false;
    for (auto& t : song->tracks)
        for (auto& bar : t.bars)
            anyNotes = anyNotes || ! bar[0].empty() || ! bar[1].empty();
    if (order.empty() || ! anyNotes) { problem = "The file has no notes."; return nullptr; }

    auto& edit = engine.getEdit();
    auto& tempo = edit.tempoSequence;
    auto* um = &edit.getUndoManager();
    Aerion::UndoStep::begin (*um, "Import " + kind + " File");
    const Aerion::UndoStep::Hold oneStep;

    bool empty = true;
    for (auto* t : te::getAudioTracks (edit)) empty = empty && t->getClips().isEmpty();
    const bool takeMap = empty && startSeconds < 0.001;

    if (takeMap)
    {
        // The file's own bars: a beat is the lower number of the time signature, so a bar has as many as the upper one says.
        double beat = 0.0, bpm = 0.0;
        const Bar* before = nullptr;
        for (int index : order)
        {
            const auto& b = song->bars[(size_t) index];
            if (before == nullptr || before->numerator != b.numerator || before->denominator != b.denominator)
                engine.setTimeSigAtBeat (beat, b.numerator, b.denominator);
            if (before == nullptr || before->key != b.key || before->minor != b.minor)
                engine.addKeyChange (beat, { ((b.key * 7) % 12 + 12 + (b.minor ? 9 : 0)) % 12, b.minor });
            for (auto& t : song->tempos)
                if (t.bar == index && t.bpm != bpm && t.beat < b.length() - 1.0e-6)
                {
                    engine.setTempoChange (beat + t.beat * b.denominator / 4.0, t.bpm, false);
                    bpm = t.bpm;
                }
            beat += b.numerator;
            before = &b;
        }
    }

    const Score::BeatMap map (edit);
    Score::Ticks origin = 0;
    if (! takeMap)
    {
        const auto at = map.toTicks (tempo.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, startSeconds))).inBeats());
        const auto near = map.bars (at, at + 1).front();
        origin = at - near.start > near.length / 2 ? near.end() : near.start;
    }

    std::vector<double> barStarts;        // quarter notes from the origin
    double total = 0.0;
    for (int index : order) { barStarts.push_back (total); total += song->bars[(size_t) index].length(); }
    auto beatAt = [&] (double quarters) { return map.toBeat (origin + Score::toTicks (quarters)); };
    const double firstBeat = beatAt (0.0);
    const te::TimeRange range (tempo.toTime (te::BeatPosition::fromBeats (firstBeat)), tempo.toTime (te::BeatPosition::fromBeats (beatAt (total))));

    // The words, each line from its own bar on, one syllable a beat: by bar, beat and line.
    std::map<std::pair<int, int>, juce::StringArray> words;
    if (juce::isPositiveAndBelow (song->lyricTrack, (int) song->tracks.size()))
        for (auto& line : song->lyrics)
        {
            const auto parts = Score::syllables (line.text);
            int next = 0;
            const auto& bars = song->tracks[(size_t) song->lyricTrack].bars;
            for (int b = line.bar; b < (int) bars.size() && next < parts.size(); ++b)
                for (int k = 0; k < (int) bars[(size_t) b][0].size() && next < parts.size(); ++k)
                    if (const auto& notes = bars[(size_t) b][0][(size_t) k].notes; std::any_of (notes.begin(), notes.end(), [] (auto& n) { return ! n.tied; }))
                        words[{ b, k }].add (parts[next++]);
        }

    te::MidiClip* first = nullptr;
    int number = 0;
    for (auto& t : song->tracks)
    {
        ++number;
        struct Sounding { double start = 0, end = -1; int pitch = 0, velocity = 95, string = 0, voice = 0; bool dead = false; Score::Technique technique; juce::String lyric; };
        std::vector<Sounding> notes;
        std::map<int, size_t> last;       // by voice and string
        std::map<int, int> lastFret;
        std::map<int, int> times;         // how often each bar has been played
        for (size_t i = 0; i < order.size(); ++i)
        {
            const double length = song->bars[(size_t) order[i]].length();
            const int pass = times[order[i]]++;
            for (int voice = 0; voice < 2; ++voice)
            {
                int index = -1;
                for (auto& beat : t.bars[(size_t) order[i]][(size_t) voice])
                {
                    ++index;
                    juce::String lyric;       // the first line the first time, the second line the second
                    if (voice == 0 && number - 1 == song->lyricTrack)
                        if (auto w = words.find ({ order[i], index }); w != words.end()) lyric = w->second[pass];
                    if (lyric.isEmpty() && voice == 0) lyric = beat.words[pass];
                    if (beat.start > length - 1.0e-6) continue;   // more notes than the bar holds
                    const double start = barStarts[i] + beat.start, end = barStarts[i] + juce::jmin (length, beat.start + beat.length);
                    for (auto& n : beat.notes)
                    {
                        const int key = n.string > 0 ? voice * 16 + n.string : 1000 + voice * 128 + n.pitch;
                        if (n.tied)
                            if (auto it = last.find (key); it != last.end() && std::abs (notes[it->second].end - start) < 1.0e-6)
                            {
                                auto& whole = notes[it->second];
                                extend (whole.technique, n.technique, whole.end - whole.start, end - start);
                                whole.end = end;
                                continue;
                            }
                        const int fret = n.tied && lastFret.count (key) > 0 ? lastFret[key] : n.fret;
                        const int pitch = n.pitch >= 0 ? n.pitch : t.drums ? n.fret : t.strings[(size_t) n.string - 1] + t.capo + fret;
                        if (pitch < 0 || pitch > 127) continue;
                        lastFret[key] = fret;
                        last[key] = notes.size();
                        notes.push_back ({ start, end, pitch, n.dead ? juce::jmin (45, n.velocity) : n.velocity, n.string, voice, n.dead, n.technique, lyric });
                        lyric.clear();
                    }
                }
            }
        }

        auto* track = engine.addMidiTrack();
        if (track == nullptr) continue;
        const auto name = t.name.isNotEmpty() ? t.name : "Track " + juce::String (number);
        track->setName (name);
        auto open = t.strings;
        std::reverse (open.begin(), open.end());
        juce::StringArray numbers;
        for (int s : open) numbers.add (juce::String (s));
        track->state.setProperty (IDs::scoreTuning, t.drums ? juce::String ("drums") : open.empty() ? juce::String ("none") : numbers.joinIntoString (" "), um);
        if (t.capo > 0 && ! t.drums) track->state.setProperty (IDs::scoreCapo, t.capo, um);
        if (! t.drums && song->showDynamics) track->state.setProperty (IDs::scoreDynamics, true, um);
        if (t.clef.isNotEmpty()) track->state.setProperty (IDs::scoreClef, t.clef, um);
        if (const auto choice = instrumentFor (t); choice.device.name.isNotEmpty())
            engine.addPluginToTrack (track, choice);

        if (auto clip = track->insertMIDIClip (name, range, nullptr))
        {
            auto& seq = clip->getSequence();
            for (auto& n : notes)
            {
                const double from = beatAt (n.start);
                auto* added = seq.addNote (n.pitch, te::BeatPosition::fromBeats (from - firstBeat), te::BeatDuration::fromBeats (beatAt (n.end) - from), n.velocity, 0, um);
                if (added == nullptr) continue;
                if (! t.drums && n.string > 0) added->state.setProperty (IDs::scoreString, n.string, um);
                if (n.voice == 1) added->state.setProperty (IDs::scoreVoice, 1, um);
                if (n.lyric.isNotEmpty()) added->state.setProperty (IDs::scoreLyric, n.lyric, um);
                if (n.dead) added->state.setProperty (IDs::scoreDead, true, um);
                if (! t.drums)
                    if (const auto text = n.technique.toText(); text.isNotEmpty()) added->state.setProperty (IDs::scoreTechnique, text, um);
            }
            bool down = false;                   // the pedal, as often as its bars are played
            double lifted = -1.0;
            auto foot = [&] (double quarters, bool press)
            {
                if (press == down) return;
                double beat = beatAt (quarters) - firstBeat;
                if (press && std::abs (beat - lifted) < 1.0e-6) beat += Score::kRetake;
                seq.addControllerEvent (te::BeatPosition::fromBeats (beat), Score::kPedal, press ? Score::kPedalDown : 0, um);
                if (! press) lifted = beat;
                down = press;
            };
            for (size_t i = 0; i < order.size() && ! t.pedal.empty(); ++i)
                for (auto& f : t.pedal)
                    if (f.bar == order[i] && f.at <= song->bars[(size_t) f.bar].length() + 1.0e-6) foot (juce::jmin (total - 0.02, barStarts[i] + f.at), f.down);
            foot (total - 0.02, false);
            if (first == nullptr && ! notes.empty()) first = clip.get();
        }
    }

    // Its repeats and its triplet feel.
    if (! edit.state.hasProperty (IDs::scoreForm))
    {
        auto form = song->form();
        form.start = firstBeat;
        form.store (edit);
    }
    if (takeMap)
    {
        if (song->title.isNotEmpty())  edit.state.setProperty (IDs::scoreTitle, song->title, um);
        if (song->artist.isNotEmpty()) edit.state.setProperty (IDs::scoreArtist, song->artist, um);
        std::vector<Score::Feel> feels;
        for (size_t i = 0; i < order.size(); ++i) feels.push_back ({ beatAt (barStarts[i]), song->bars[(size_t) order[i]].feel });
        Score::storeFeels (edit, feels);
    }

    // Chords: those over the bars, or from the first track that names some.
    if (engine.getChords().empty() && ! song->chords.empty())
    {
        struct Named { double at; const Chord* chord; };
        std::vector<Named> chords;
        for (size_t i = 0; i < order.size(); ++i)
            for (auto& c : song->chords)
                if (c.bar == order[i] && c.at < song->bars[(size_t) c.bar].length() - 1.0e-6) chords.push_back ({ barStarts[i] + c.at, &c });
        std::stable_sort (chords.begin(), chords.end(), [] (auto& a, auto& b) { return a.at < b.at; });
        auto seconds = [&] (double quarters) { return tempo.toTime (te::BeatPosition::fromBeats (beatAt (quarters))).inSeconds(); };
        for (size_t i = 0; i < chords.size(); ++i)
            if (const double end = i + 1 < chords.size() ? chords[i + 1].at : total; end > chords[i].at + 1.0e-6)
                if (auto* added = engine.addChord (seconds (chords[i].at), seconds (end), chords[i].chord->name))
                    if (const Score::ChordFrets shape { chords[i].chord->frets }; ! shape.isEmpty())
                        added->state.setProperty (IDs::scoreShape, shape.toText(), um);
    }
    else if (engine.getChords().empty())
        for (auto& t : song->tracks)
        {
            struct Named { double at; juce::String name; std::vector<int> frets; };
            std::vector<Named> chords;
            for (size_t i = 0; i < order.size(); ++i)
                for (auto& beat : t.bars[(size_t) order[i]][0])
                    if (beat.chord.isNotEmpty() && beat.start < song->bars[(size_t) order[i]].length() - 1.0e-6)
                        chords.push_back ({ barStarts[i] + beat.start, beat.chord, beat.frets });
            if (chords.empty()) continue;
            auto seconds = [&] (double quarters) { return tempo.toTime (te::BeatPosition::fromBeats (beatAt (quarters))).inSeconds(); };
            for (size_t i = 0; i < chords.size(); ++i)
                if (auto* chord = engine.addChord (seconds (chords[i].at), seconds (i + 1 < chords.size() ? chords[i + 1].at : total), chords[i].name))
                    if (const Score::ChordFrets shape { chords[i].frets }; ! t.drums && ! shape.isEmpty())
                        chord->state.setProperty (IDs::scoreShape, shape.toText(), um);
            break;
        }

    // The song's parts, as markers.
    edit.ensureMarkerTrack();
    if (auto* markers = edit.getMarkerTrack())
        for (size_t i = 0; i < order.size(); ++i)
            if (const auto& name = song->bars[(size_t) order[i]].marker; name.isNotEmpty())
            {
                const auto at = tempo.toTime (te::BeatPosition::fromBeats (beatAt (barStarts[i])));
                markers->insertNewClip (te::TrackItem::Type::marker, name, { at, at + te::TimeDuration::fromSeconds (1.0) }, nullptr);
            }

    engine.notifyEditContentChanged();
    return first;
}
}
