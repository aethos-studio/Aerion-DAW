#include "Sheet.h"
#include "Performance.h"

namespace Aerion::Score
{
namespace te = tracktion;

juce::MidiFile toMidiFile (AudioEngineManager& engine)
{
    constexpr int perQuarter = 960;
    auto& edit = engine.getEdit();
    auto& ts = edit.tempoSequence;
    const BeatMap map (edit);
    auto ticksAt = [&] (double beat) { return std::round (map.toTicksExact (beat) * perQuarter / (double) kQuarter); };
    auto ticksOf = [&] (double seconds) { return ticksAt (ts.toBeats (te::TimePosition::fromSeconds (seconds)).inBeats()); };

    juce::MidiFile file;
    file.setTicksPerQuarterNote (perQuarter);
    std::vector<juce::MidiMessageSequence> tracks;
    double end = 0.0;
    int channel = 0;
    for (auto* t : te::getAudioTracks (edit))
    {
        juce::MidiMessageSequence notes;
        const auto instrument = Instrument::of (t);
        bool any = false;
        const auto taken = instrument.drums ? 10 : [&] { const int c = channel % 15 + 1; return c >= 10 ? c + 1 : c; }();
        for (auto* c : t->getClips())
        {
            auto* clip = dynamic_cast<te::MidiClip*> (c);
            if (clip == nullptr || clip->isMuted()) continue;
            const auto& list = clip->getSequenceLooped();
            const auto base = te::MidiList::TimeBase::seconds;
            auto played = performClip (list, *clip, base, false, true);
            auto sequence = played ? *played : te::MidiList::createDefaultPlaybackMidiSequence (list, *clip, base, false);
            swingSequence (sequence, *clip, false);
            const double start = clip->getPosition().getStart().inSeconds(), length = clip->getPosition().getLength().inSeconds();
            sequence.updateMatchedPairs();
            for (auto* e : sequence)
            {
                auto m = e->message;
                if (m.isNoteOff()) continue;                    // written with its note
                const double at = m.getTimeStamp();
                if (at < -1.0e-6 || at >= length - 1.0e-6) continue;
                if (m.getChannel() > 0) m.setChannel (taken);
                m.setTimeStamp (ticksOf (start + at));
                notes.addEvent (m);
                any = any || m.isNoteOn();
                if (m.isNoteOn())
                {
                    const double off = e->noteOffObject != nullptr ? juce::jmin (length, e->noteOffObject->message.getTimeStamp()) : length;
                    auto stop = juce::MidiMessage::noteOff (taken, m.getNoteNumber());
                    stop.setTimeStamp (juce::jmax (m.getTimeStamp() + 1.0, ticksOf (start + off)));
                    notes.addEvent (stop);
                }
            }
            for (auto* n : clip->getSequence().getNotes())
                if (const auto word = n->state[IDs::scoreLyric].toString(); word.isNotEmpty())
                {
                    auto m = juce::MidiMessage::textMetaEvent (5, word);
                    m.setTimeStamp (ticksAt (clip->getContentStartBeat().inBeats() + n->getStartBeat().inBeats()));
                    if (m.getTimeStamp() >= 0.0) notes.addEvent (m);
                }
            end = juce::jmax (end, ts.toBeats (clip->getPosition().getEnd()).inBeats());
        }
        if (! any) continue;
        if (! instrument.drums) ++channel;
        juce::MidiMessageSequence out;
        out.addEvent (juce::MidiMessage::textMetaEvent (3, t->getName()));
        SheetPart part;
        part.instrument = instrument;
        out.addEvent (juce::MidiMessage::programChange (taken, part.program()));
        out.addSequence (notes, 0.0);
        out.sort();
        tracks.push_back (std::move (out));
    }

    juce::MidiMessageSequence song;
    auto put = [&] (juce::MidiMessage m, double at) { m.setTimeStamp (juce::jmax (0.0, at)); song.addEvent (m); };
    auto& signatures = ts.getTimeSigs();
    for (auto* s : signatures) put (juce::MidiMessage::timeSignatureMetaEvent (s->numerator.get(), s->denominator.get()), ticksAt (juce::jmax (0.0, s->getStartBeat().inBeats())));
    for (auto& k : engine.getKeyChanges())
        if (k.beat <= end && k.key.scale != 12)
            put (juce::MidiMessage::keySignatureMetaEvent (fifthsFor (k.key.root, Aerion::Scales::all[k.key.scale].notes, k.key.minor), k.key.minor), ticksAt (k.beat));
    double before = 0.0;                                         // a gliding tempo becomes small steps
    auto tempo = [&] (double beat)
    {
        const double bpm = ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (beat + 1.0e-6)));
        if (std::abs (bpm - before) < 0.005) return;
        before = bpm;
        put (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / juce::jmax (1.0, bpm))), ticksAt (beat));
    };
    std::set<double> places;
    for (double b = 0.0; b <= end; b += 0.25) places.insert (b);
    for (int i = 0; i < engine.getNumTempos(); ++i) if (const double b = engine.getTempoStartBeat (i); b >= 0.0 && b <= end) places.insert (b);
    for (double b : places) tempo (b);
    if (auto* markers = edit.getMarkerTrack())
        for (auto* c : markers->getClips())
            if (dynamic_cast<te::MarkerClip*> (c) != nullptr && ! (bool) c->state.getProperty (IDs::chordMarker, false))
                put (juce::MidiMessage::textMetaEvent (6, c->getName()), ticksOf (c->getPosition().getStart().inSeconds()));
    song.sort();
    file.addTrack (song);
    for (auto& t : tracks) file.addTrack (t);
    return file;
}
}
