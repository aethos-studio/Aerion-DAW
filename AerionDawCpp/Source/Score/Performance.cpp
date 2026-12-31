#include "Performance.h"

namespace Aerion::Score
{
namespace te = tracktion;

bool playsTouches (te::Track* track)
{
    if (track != nullptr)
        for (auto* p : track->pluginList)
            if (auto* e = dynamic_cast<te::ExternalPlugin*> (p); e != nullptr && e->isSynth())
                return e->getName().containsIgnoreCase ("Ravenstring") || e->getName().containsIgnoreCase ("Grimroot");
    return false;
}

std::optional<juce::MidiMessageSequence> performClip (const te::MidiList& list, te::MidiClip& clip, te::MidiList::TimeBase base, bool mpe, bool forFile)
{
    auto plain = [] (const te::MidiNote& n) { return ! n.state.hasProperty (IDs::scoreTechnique) && ! n.state.hasProperty (IDs::scoreDead); };
    const auto& all = list.getNotes();
    if (mpe || std::all_of (all.begin(), all.end(), [&] (auto* n) { return plain (*n); })) return {};

    const auto instrument = Instrument::of (clip.getTrack());
    if (instrument.drums) return {};
    const auto open = instrument.openPitches();
    auto& ts = clip.edit.tempoSequence;
    const double origin = clip.getContentStartBeat().inBeats(), clipStart = clip.getPosition().getStart().inSeconds(), clipEnd = clip.getPosition().getEnd().inSeconds();
    const bool raw = base == te::MidiList::TimeBase::beatsRaw;
    auto secondsAt = [&] (double beat) { return ts.toTime (te::BeatPosition::fromBeats (origin + beat)).inSeconds(); };

    auto* groove = clip.edit.engine.getGrooveTemplateManager().getTemplateByName (clip.getGrooveTemplate());
    if (groove != nullptr && groove->isEmpty()) groove = nullptr;
    auto* chosen = clip.getSelectedEvents();

    std::vector<Played> notes;
    std::vector<Note> places;
    std::vector<int> fixed;
    for (auto* n : all)
    {
        if (n->isMute() || n->getLengthBeats().inBeats() <= 0.00001 || (chosen != nullptr && ! chosen->isSelected (n))) continue;
        Played p;
        if (raw) { p.start = secondsAt (n->getStartBeat().inBeats()); p.end = secondsAt (n->getEndBeat().inBeats()); }
        else
        {
            p.start = clipStart + n->getPlaybackTime (te::MidiNote::startEdge, clip, groove).inSeconds();
            p.end   = clipStart + n->getPlaybackTime (te::MidiNote::endEdge, clip, groove).inSeconds();
            if (p.end <= clipStart || p.start >= clipEnd || p.end <= p.start) continue;
        }
        p.quarter = 60.0 / juce::jmax (1.0, ts.getBpmAt (te::TimePosition::fromSeconds (p.start)));
        p.pitch = n->getNoteNumber(); p.velocity = n->getVelocity();
        p.voice = n->state.getProperty (IDs::scoreVoice, 0);
        p.dead = n->state.getProperty (IDs::scoreDead, false);
        p.technique = Technique::fromText (n->state[IDs::scoreTechnique].toString());
        const int string = (int) open.size() - (int) n->state.getProperty (IDs::scoreString, (int) open.size() + 1);
        fixed.push_back (juce::isPositiveAndBelow (string, (int) open.size()) && juce::isPositiveAndBelow (p.pitch - open[(size_t) string], 37) ? string : -1);
        places.push_back ({ n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), p.pitch, -1 });
        notes.push_back (std::move (p));
    }
    if (! open.empty())
    {
        const auto strings = assignStrings (places, fixed, open);
        for (size_t i = 0; i < notes.size(); ++i)
        {
            notes[i].string = strings[i];
            if (strings[i] >= 0) notes[i].fret = notes[i].pitch - open[(size_t) strings[i]];
        }
    }

    // Controllers and the rest as ever; only the notes are ours.
    const auto usual = te::MidiList::createDefaultPlaybackMidiSequence (list, clip, base, false);
    juce::MidiMessageSequence out;
    for (auto* e : usual) if (! e->message.isNoteOnOrOff()) out.addEvent (e->message);
    for (auto& e : perform (notes, ! forFile && playsTouches (clip.getTrack()), list.getMidiChannel().getChannelNumber()))
    {
        const double at = raw ? ts.toBeats (te::TimePosition::fromSeconds (e.at)).inBeats() - origin : e.at - clipStart;
        if (at < 0.0 && e.message.isNoteOff()) continue;
        out.addEvent (e.message, juce::jmax (0.0, at) - e.message.getTimeStamp());
    }
    out.updateMatchedPairs();
    return out;
}
}
