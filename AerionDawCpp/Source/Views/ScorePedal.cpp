#include "ScoreEditor.h"
#include "../Score/Pedal.h"

// The sustain pedal in the Score: "Ped." under the lower staff, and a line to where it is lifted.
namespace S = Aerion::Score;
namespace te = tracktion;

/** From the clips' controllers, placed at the chords they belong to. */
void ScoreEditor::findPedals (const std::vector<te::MidiClip*>& clips)
{
    pedals.clear();
    if (instrument.drums) return;
    std::set<Ticks> places;
    for (auto& o : onsets) { places.insert (o.start); places.insert (o.end); }
    for (auto& b : bars) places.insert (b.start);
    auto near = [&] (Ticks t)                  // feet are a little late
    {
        Ticks best = t, away = S::kQuarter * 3 / 10;
        for (auto it = places.lower_bound (t - away); it != places.end() && *it <= t + away; ++it)
            if (std::abs (*it - t) < away) { away = std::abs (*it - t); best = *it; }
        return best;
    };
    auto& ts = clip.edit.tempoSequence;
    for (auto* c : clips)
    {
        const double origin = c->getContentStartBeat().inBeats(), first = ts.toBeats (c->getPosition().getStart()).inBeats(), last = ts.toBeats (c->getPosition().getEnd()).inBeats();
        for (auto& p : S::pressesOf (c->getSequence(), last - origin))
        {
            const double from = juce::jmax (first, origin + p.from), to = juce::jmin (last, origin + p.to);
            if (to <= from || map->passAt (from) > 0) continue;
            const Ticks a = near (map->toTicks (from)), z = near ((Ticks) std::llround (map->endOf (from, to)));
            if (z > a) pedals.push_back ({ a, z, p.from, p.to, c == &clip });
        }
    }
    std::sort (pedals.begin(), pedals.end(), [] (auto& a, auto& b) { return a.from < b.from; });
}

void ScoreEditor::paintPedals (juce::Graphics& g, const System& s, float y)
{
    const auto from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    const float edge = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width - space * 0.4f, line = y + space * 0.8f, thick = juce::jmax (1.0f, space * 0.14f);
    g.setColour (Theme::textMain.withAlpha (0.85f));
    for (size_t i = 0; i < pedals.size(); ++i)
    {
        auto p = pedals[i];
        if (drag == Drag::pedal && (int) i == dragPedal && paperWidth <= 0.0f) (dragPedalEnd ? p.to : p.from) = dragTicks;
        if (p.to <= from || p.from >= to) continue;
        const bool starts = p.from >= from, ends = p.to <= to;
        const bool again = starts && i > 0 && pedals[i - 1].to == p.from, changes = ends && i + 1 < pedals.size() && pedals[i + 1].from == p.to;
        float x0 = starts ? xOf (s, p.from) - space * 0.6f : boxes[(size_t) s.first].columns.front().second - space * 0.6f;
        const float x1 = ends ? (p.to >= to ? edge : xOf (s, p.to) - space * 0.6f) : edge, tip = space * 0.55f;
        juce::Path bracket;
        if (starts && ! again) { glyph (g, 0xe650, x0, line, 0.75f); x0 += space * 3.0f; bracket.startNewSubPath (x0, line); }
        else if (again)        { bracket.startNewSubPath (x0, line - tip * 1.6f); bracket.lineTo (x0 + tip, line); }      // up, and down again
        else                   bracket.startNewSubPath (x0, line);
        if (x1 > bracket.getCurrentPosition().x) bracket.lineTo (changes ? juce::jmax (x1 - tip, bracket.getCurrentPosition().x) : x1, line);
        if (changes && p.to < to) bracket.lineTo (x1, line - tip * 1.6f);
        else if (ends)            bracket.lineTo (bracket.getCurrentPosition().x, line - tip * 1.6f);
        g.strokePath (bracket, juce::PathStrokeType (thick));
    }
}

//== Editing ===================================================================
/** Runs for each time this stretch is played, with beats of the clip's contents. */
void ScoreEditor::eachPass (Ticks from, Ticks to, const std::function<void (double, double)>& work)
{
    const auto barAt = [&] (Ticks t) { size_t b = 0; while (b + 1 < bars.size() && bars[b].end() <= t) ++b; return b; };
    const auto &a = bars[barAt (from)], &z = bars[barAt (juce::jmax (from, to - 1))];
    const auto starts = map->timesOf (a), ends = map->timesOf (z);
    const double origin = clip.getContentStartBeat().inBeats(), into = map->beatsFor (a.start, from - a.start), past = map->beatsFor (z.start, to - z.start);
    const double first = juce::jmax (0.0, map->toBeat (clipStart) - origin);
    const double last = first + clip.edit.tempoSequence.toBeats (clip.getPosition().getEnd()).inBeats() - clip.edit.tempoSequence.toBeats (clip.getPosition().getStart()).inBeats();
    const double length = ends[0] + past - starts[0] - into;
    for (double s : starts)
        for (double e : ends)
            if (const double x = s + into - origin, y = e + past - origin; std::abs (y - x - length) < 1.0e-3 && x >= first - 1.0e-3 && x < last)
                work (juce::jmax (first, x), juce::jmin (y, last - 0.02));     // lifted inside the clip, or it would stay down
}

/** What the selected notes cover, or the chord at the cursor. */
std::pair<ScoreEditor::Ticks, ScoreEditor::Ticks> ScoreEditor::chosenSpan()
{
    update();
    const auto chosen = host.scoreSelection();
    const std::set<te::MidiNote*> set (chosen.begin(), chosen.end());
    Ticks a = std::numeric_limits<Ticks>::max(), z = -1;
    for (auto& o : onsets)
        for (int i : o.notes)
            if (shown[(size_t) i].mine && set.count (shown[(size_t) i].note) > 0) { a = juce::jmin (a, o.start); z = juce::jmax (z, o.end); }
    return { a, z };
}

bool ScoreEditor::pedalCovers (Ticks from, Ticks to) const
{
    return std::any_of (pedals.begin(), pedals.end(), [&] (auto& p) { return p.mine && p.from <= from && p.to >= to; });
}

/** Presses the pedal under the selected notes; when it is down under all of them, takes it away. */
void ScoreEditor::togglePedal()
{
    const auto [a, z] = chosenSpan();
    if (z < 0) return say ("Put the cursor on a note, or select some, first.");
    if (! host.canEditScore() || instrument.drums) return;
    const bool remove = pedalCovers (a, z);
    host.beginScoreUndo (remove ? "Remove Pedal" : "Sustain Pedal");
    auto* um = &clip.edit.getUndoManager();
    auto& list = clip.getSequence();
    if (remove)
    {
        for (auto& p : std::vector<Pedal> (pedals))
            if (p.mine && p.from < z && p.to > a) removePedal (p);
    }
    else eachPass (a, z, [&] (double from, double to) { if (to > from) S::pressPedal (list, from, to, um); });
    changed();
}

/** As played, which may be a little beside the place where it is drawn. */
void ScoreEditor::removePedal (const Pedal& p)
{
    auto* um = &clip.edit.getUndoManager();
    const double away = p.start - clipBeat (p.from), length = p.end - p.start;
    eachPass (p.from, p.to, [&] (double from, double)
    {
        using Beat = te::BeatPosition;
        const double at = juce::jmax (0.0, from + away);
        bool kept = false;                       // the next press begins where this one ends
        for (auto& x : S::pressesOf (clip.getSequence(), at + length)) kept = kept || std::abs (x.from - at - length) < 1.0e-3;
        clip.getSequence().removeControllersBetween (S::kPedal, Beat::fromBeats (at - 1.0e-4), Beat::fromBeats (at + length + (kept ? -1.0e-4 : 1.0e-4)), um);
    });
}

/** Puts one end of a press somewhere else. */
void ScoreEditor::movePedal (int index, bool end, Ticks to)
{
    if (! juce::isPositiveAndBelow (index, (int) pedals.size()) || ! host.canEditScore()) return;
    const auto p = pedals[(size_t) index];
    const Ticks a = end ? p.from : to, z = end ? to : p.to;
    if (z <= a || (a == p.from && z == p.to)) return;
    host.beginScoreUndo ("Move Pedal");
    removePedal (p);
    eachPass (a, z, [&] (double from, double until) { if (until > from) S::pressPedal (clip.getSequence(), from, until, &clip.edit.getUndoManager()); });
    changed();
}

/** The press at this place, and which end of it; -1: none. */
int ScoreEditor::pedalAt (const System& s, juce::Point<float> p, bool& end) const
{
    const float y = pedalRowY (s);
    if (y < 0.0f || std::abs (p.y - y) > kRowSpaces * space * 0.6f) return -1;
    const auto from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    int found = -1;
    float nearest = 1.0e9f;
    for (size_t i = 0; i < pedals.size(); ++i)
    {
        const auto& q = pedals[i];
        if (! q.mine || q.to <= from || q.from >= to) continue;
        const float x0 = q.from >= from ? xOf (s, q.from) - space * 0.6f : 0.0f, x1 = q.to <= to ? xOf (s, q.to) : 1.0e6f;
        if (p.x < x0 - space || p.x > x1 + space) continue;
        const float left = std::abs (p.x - x0 - space), right = std::abs (p.x - x1);
        if (juce::jmin (left, right) < nearest) { nearest = juce::jmin (left, right); found = (int) i; end = right < left; }
    }
    return found;
}

/** For tests and screen readers: "1-2.5 2.5-4", in quarter notes from the start of the song. */
juce::String ScoreEditor::getPedalText()
{
    update();
    juce::StringArray out;
    for (auto& p : pedals) out.add (juce::String (S::toBeats (p.from)) + "-" + juce::String (S::toBeats (p.to)));
    return out.joinIntoString (" ");
}
