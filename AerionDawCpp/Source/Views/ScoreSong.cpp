#include "ScoreEditor.h"
#include "ChordFinder.h"
#include "../UndoStep.h"

// The song in the Score: repeats and jumps, sections, triplet feel, lyrics and chords.
namespace S = Aerion::Score;
namespace te = tracktion;
using S::Form;

bool ScoreEditor::setting (const char* key, bool otherwise) const
{
    auto* s = engine.getUserSettings();
    return s != nullptr ? s->getBoolValue (key, otherwise) : otherwise;
}

/** On a guitar unless the user says otherwise; a bass line rarely needs them. */
bool ScoreEditor::showsDiagrams() const
{
    const auto of = S::Instrument::of (clip.getTrack());
    if (of.strings.size() < 3) return false;
    return watched.getProperty (IDs::scoreDiagrams, *std::max_element (of.strings.begin(), of.strings.end()) >= 50);
}

void ScoreEditor::setAllTracks (bool all)
{
    if (auto* s = engine.getUserSettings()) s->setValue ("score.allTracks", all);
    cursorPlaced = false;
    refresh();
    update();
    showCursor();
}

//== Drawing ===================================================================
/** Over a line of music: sections, tempo, jumps, chords, endings and bar numbers. */
void ScoreEditor::paintHeader (juce::Graphics& g, const System& s)
{
    const Ticks from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    auto width = [] (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); };
    const float bodySize = juce::jlimit (7.0f, 14.0f, 9.0f * zoom);
    const auto body = Theme::uiSize (bodySize), strong = Theme::uiSize (juce::jlimit (8.0f, 15.0f, 10.0f * zoom)).withStyle (juce::Font::bold);

    if (s.marksY >= 0.0f)
    {
        const float y = s.y + s.marksY, h = space * 2.1f;
        std::map<Ticks, float> next;                    // what stands at the same place goes side by side
        auto place = [&] (Ticks at, float w) { auto it = next.find (at); const float x = it != next.end() ? it->second : at == from ? boxes[(size_t) s.first].x : xOf (s, at) - space; next[at] = x + w + space * 1.2f; return x; };
        for (auto& m : sections)
            if (m.at >= from && m.at < to)
            {
                const float w = width (strong, m.text) + space * 1.4f, x = place (m.at, w);
                g.setColour (Theme::textMain.withAlpha (0.8f));
                g.drawRoundedRectangle (x, y, w, h, 2.0f, 1.0f);
                g.setFont (strong);
                g.drawText (m.text, juce::Rectangle<float> (x, y, w, h), juce::Justification::centred, false);
            }
        g.setColour (Theme::textMuted);
        g.setFont (body);
        for (auto& m : tempos)
            if (m.at >= from && m.at < to)
            {
                const auto text = "= " + m.text;
                const float x = place (m.at, space * 1.6f + width (body, text));
                glyph (g, 0xe1d5, x + space * 0.2f, y + h * 0.72f, 0.55f);
                g.drawText (text, juce::Rectangle<float> (x + space * 1.6f, y, 80.0f, h), juce::Justification::centredLeft, false);
            }
        for (auto& m : feels)
            if (m.at >= from && m.at < to)
            {
                const float w = width (body, m.text), x = place (m.at, w);
                g.drawText (m.text, juce::Rectangle<float> (x, y, w + 4.0f, h), juce::Justification::centredLeft, false);
            }
        g.setColour (Theme::textMain);
        for (int b = s.first; b <= s.last; ++b)
        {
            if (formBarOf (b) == nullptr) continue;
            const auto& form = *map->getForm();
            const int i = formBars[(size_t) b];
            for (size_t k = 0; k < 4; ++k)
                if (form.signs[k] == i)
                {
                    const bool isCoda = k < 2;
                    const float x = place (bars[(size_t) b].start, space * (k % 2 == 1 ? 4.2f : 2.2f));
                    glyph (g, isCoda ? 0xe048 : 0xe047, x, y + h * (isCoda ? 0.75f : 0.95f), 0.62f);
                    if (k % 2 == 1) glyph (g, isCoda ? 0xe048 : 0xe047, x + space * 1.9f, y + h * (isCoda ? 0.75f : 0.95f), 0.62f);
                }
            juce::StringArray words;
            if (form.signs[Form::fine] == i) words.add ("Fine");
            for (int j = 0; j < 14; ++j) if (form.jumps[(size_t) j] == i) words.add (Form::jumpName (j));
            if (! words.isEmpty())
            {
                g.setFont (body.withStyle (juce::Font::italic | juce::Font::bold));
                const float right = boxes[(size_t) b].x + boxes[(size_t) b].width;
                g.drawText (words.joinIntoString (", "), juce::Rectangle<float> (right - 260.0f, y, 260.0f, h), juce::Justification::centredRight, false);
            }
        }
    }

    if (s.chordY >= 0.0f)
        for (auto& c : chordNames)
            if (c.at >= from && c.at < to)
            {
                const float x = xOf (s, c.at);
                g.setColour (Theme::textMain);
                g.setFont (strong);
                const bool drawn = s.diagramY >= 0.0f && ! c.shape.isEmpty();
                g.drawText (c.name, juce::Rectangle<float> (drawn ? x - space * 1.2f : x - space, s.y + s.chordY, 120.0f, space * 1.8f), juce::Justification::centredLeft, false);
                if (drawn)
                    S::drawChordDiagram (g, { x - space * 1.9f, s.y + s.diagramY, space * 5.4f, space * 5.8f }, c.shape, Theme::textMain, Theme::uiSize (space * 0.95f));
            }

    if (s.endingY >= 0.0f)
    {
        const float y = s.y + s.endingY + space * 0.2f, h = space * 1.6f;
        int runs = 0;                                    // the ending goes on to the end of its repeat
        for (int b = 0; b <= s.last; ++b)
        {
            const auto* f = formBarOf (b);
            if (f == nullptr) { runs = 0; continue; }
            const bool begins = f->endings != 0;
            if (begins) runs = f->endings;
            if (f->opens && ! begins) runs = 0;
            if (b >= s.first)
            {
                const float x = boxes[(size_t) b].x, right = x + boxes[(size_t) b].width;
                g.setColour (Theme::textMain.withAlpha (0.8f));
                g.setFont (body);
                if (runs != 0)
                {
                    g.fillRect (x + 2.0f, y, right - x - 6.0f, 1.1f);
                    if (begins)
                    {
                        g.fillRect (x + 2.0f, y, 1.1f, h);
                        juce::StringArray n;
                        for (int k = 0; k < 16; ++k) if (f->endings >> k & 1) n.add (juce::String (k + 1) + ".");
                        g.drawText (n.joinIntoString (" "), juce::Rectangle<float> (x + 6.0f, y, 90.0f, h), juce::Justification::centredLeft, false);
                    }
                    if (f->repeats > 0) g.fillRect (right - 5.0f, y, 1.1f, h);
                }
                if (f->repeats > 1)
                    g.drawText (juce::String (f->repeats + 1) + "x", juce::Rectangle<float> (right - 48.0f, y, 40.0f, h), juce::Justification::centredRight, false);
            }
            // Without a repeat of its own, the last ending is one bar.
            if (f->repeats > 0 || (begins && b + 1 < (int) bars.size() && map->getForm()->order().size() > 0 && [&]
                { for (int k = b; k < (int) bars.size(); ++k) if (const auto* o = formBarOf (k)) { if (k > b && (o->opens || o->endings != 0)) return true; if (o->repeats > 0) return false; } return true; }())) runs = 0;
        }
    }

    g.setFont (Theme::uiSize (juce::jlimit (7.0f, 11.0f, 8.0f * zoom)));
    g.setColour (Theme::textMuted);
    for (int b = s.first; b <= s.last; ++b)
        g.drawText (juce::String (firstBarNumber + b), juce::Rectangle<float> (boxes[(size_t) b].x + 1.0f, s.y + s.numberY + space * 0.2f, 40.0f, space * 1.8f), juce::Justification::centredLeft, false);
}

void ScoreEditor::paintRepeats (juce::Graphics& g, const System& s, float top, float bottom, bool dots)
{
    g.setColour (Theme::textMain.withAlpha (0.85f));
    const float thick = space * 0.42f, thin = juce::jmax (1.0f, space * 0.14f), size = space * 0.42f, middle = (top + bottom) * 0.5f, apart = (bottom - top) / 8.0f;
    auto two = [&] (float x) { if (dots) for (float d : { -apart, apart }) g.fillEllipse (x, middle + d - size * 0.5f, size, size); };
    for (int b = s.first; b <= s.last; ++b)
    {
        const auto* f = formBarOf (b);
        if (f == nullptr) continue;
        const auto& box = boxes[(size_t) b];
        if (f->opens)
        {
            const float x = b == s.first || box.showsMeter || box.showsKey ? box.columns.front().second - space * 3.0f : box.x;
            g.fillRect (x, top, thick, bottom - top);
            g.fillRect (x + thick + space * 0.25f, top, thin, bottom - top);
            two (x + thick + space * 0.65f);
        }
        if (f->repeats > 0)
        {
            const float x = box.x + box.width - thick;
            g.fillRect (x, top, thick, bottom - top);
            g.fillRect (x - space * 0.25f - thin, top, thin, bottom - top);
            two (x - space * 0.65f - size);
        }
    }
}

void ScoreEditor::paintLyrics (juce::Graphics& g, const System& s)
{
    if (s.verses == 0) return;
    const auto font = Theme::uiSize (space * 1.35f);
    g.setFont (font);
    const float edge = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
    for (int v = 0; v < s.verses; ++v)
    {
        const float y = s.y + s.lyricTop + (float) v * space * 1.9f, h = space * 1.8f;
        g.setColour (v == 0 ? Theme::textMain : Theme::textMain.withAlpha (0.75f));
        if (s.verses > 1) g.drawText (juce::String (v + 1) + ".", juce::Rectangle<float> (boxes[(size_t) s.first].x, y, space * 2.0f, h), juce::Justification::centredLeft, false);
        for (auto it = lyrics.lower_bound (bars[(size_t) s.first].start); it != lyrics.end() && it->first < bars[(size_t) s.last].end(); ++it)
        {
            const auto word = it->second[v];
            if (word.isEmpty()) continue;
            const bool on = word.endsWithChar ('-') && word.length() > 1;
            const auto text = on ? word.dropLastCharacters (1) : word;
            const float x = xOf (s, it->first), w = juce::GlyphArrangement::getStringWidth (font, text);
            const float left = x - juce::jmin (w * 0.5f, space * 2.0f);
            g.drawText (text, juce::Rectangle<float> (left, y, w + 4.0f, h), juce::Justification::centredLeft, false);
            if (! on) continue;
            float next = edge;
            for (auto k = std::next (it); k != lyrics.end(); ++k)
                if (k->second[v].isNotEmpty()) { if (k->first < bars[(size_t) s.last].end()) next = xOf (s, k->first) - space * 1.2f; break; }
            const float middle = (left + w + juce::jmax (next, left + w + space * 0.8f)) * 0.5f;
            g.fillRect (middle - space * 0.3f, y + h * 0.55f, space * 0.6f, 1.2f);
        }
    }
}

//== Which bars ================================================================
/** The first and last bar with selected notes; without a selection of several, the cursor's bar. */
std::pair<int, int> ScoreEditor::chosenBars()
{
    update();
    auto barAt = [&] (Ticks t) { int b = 0; while (b + 1 < (int) bars.size() && bars[(size_t) b].end() <= t) ++b; return b; };
    const auto chosen = host.scoreSelection();
    int a = std::numeric_limits<int>::max(), z = -1;
    if (chosen.size() > 1)
    {
        std::set<te::MidiNote*> set (chosen.begin(), chosen.end());
        for (auto& n : shown) if (n.written >= 0 && set.count (n.note) > 0) { const int b = barAt (n.written); a = juce::jmin (a, b); z = juce::jmax (z, b); }
    }
    if (z < 0) a = z = barAt (cursor.at);
    return { a, z };
}

/** The project's form, made longer to hold every bar shown. */
Form ScoreEditor::currentForm()
{
    auto& edit = clip.edit;
    auto& ts = edit.tempoSequence;
    double end = 0.0;
    for (auto* t : te::getAudioTracks (edit)) for (auto* c : t->getClips()) end = juce::jmax (end, ts.toBeats (c->getPosition().getEnd()).inBeats());
    if (! bars.empty()) end = juce::jmax (end, map->toBeat (bars.back().start) + map->beatsFor (bars.back().start, bars.back().length));
    auto form = Form::of (edit);
    if (! form) return Form::plain (edit, end);
    const S::BeatMap time (edit);
    Ticks at = time.toTicks (form->start);
    for (int i : form->order()) at += S::kQuarter * 4 * form->bars[(size_t) i].numerator / form->bars[(size_t) i].denominator;
    if (const Ticks to = time.toTicks (end) - 8; to > at)
    {
        auto longer = *form;
        for (auto& b : time.bars (at, to)) longer.bars.push_back ({ b.numerator, b.denominator, false, 0, 0 });
        // Bars behind a song that ends early, as at a Fine, would never be played.
        const auto was = form->order(), now = longer.order();
        if (now.size() == was.size() + longer.bars.size() - form->bars.size()) return longer;
    }
    return *form;
}

int ScoreEditor::formIndexOf (const Form& form, int bar) const
{
    const S::BeatMap time (clip.edit);
    const Ticks at = time.toTicks (map->toBeat (bars[(size_t) bar].start) + 1.0e-4);
    Ticks t = time.toTicks (form.start);
    for (int i : form.order())
    {
        t += S::kQuarter * 4 * form.bars[(size_t) i].numerator / form.bars[(size_t) i].denominator;
        if (at < t) return i;
    }
    return -1;
}

//== Changing the song =========================================================
void ScoreEditor::report (const juce::String& problem)
{
    if (problem.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Score", problem);
}

juce::String ScoreEditor::changeForm (const juce::String& undoName, const Form& from, const Form& to, std::vector<int> sources)
{
    if (! host.canEditScore()) return {};
    if (sources.empty()) { sources.resize (to.bars.size()); std::iota (sources.begin(), sources.end(), 0); }
    host.setScoreSelection ({});
    host.beginScoreUndo (undoName);
    juce::String problem;
    const juce::Component::SafePointer<ScoreEditor> safe (this);
    {
        const Aerion::UndoStep::Hold hold;
        passes.clear();                        // the repeats are written out anew, not mirrored
        problem = S::applyForm (engine, from, to, sources);
    }
    if (safe == nullptr) return problem;
    refresh();
    return problem;
}

/** The repeat around a bar: where it starts, and the bar that sends back; -1 if there is none. */
static std::pair<int, int> repeatAround (const Form& f, int bar)
{
    int start = 0;
    for (int i = 0; i < (int) f.bars.size(); ++i)
    {
        if (f.bars[(size_t) i].opens) start = i;
        if (f.bars[(size_t) i].repeats == 0) continue;
        int end = i;                           // with the endings behind it
        while (f.bars[(size_t) i].endings != 0 && end + 1 < (int) f.bars.size() && f.bars[(size_t) end + 1].endings != 0 && ! f.bars[(size_t) end + 1].opens) ++end;
        if (bar >= start && bar <= end) return { start, end };
        i = end;
        start = i + 1;
    }
    return { -1, -1 };
}

juce::String ScoreEditor::repeatBars (int times)
{
    const auto [a, z] = chosenBars();
    const auto from = currentForm();
    auto to = from;
    const int first = formIndexOf (from, a), last = formIndexOf (from, z);
    if (first < 0 || last < first) return "These bars do not follow each other in the song, so they cannot be repeated together.";
    // One repeat does not go into another.
    for (int b = first; b <= last; ++b)
        for (auto around = repeatAround (to, b); around.first >= 0; around = repeatAround (to, b))
            for (int k = around.first; k <= around.second; ++k) { auto& x = to.bars[(size_t) k]; x.opens = false; x.repeats = 0; x.endings = 0; }
    if (times > 1)
    {
        to.bars[(size_t) first].opens = true;
        to.bars[(size_t) last].repeats = times - 1;
        // A repeat further on that began at the song's start or after the last one keeps its place.
        for (int k = last + 1; k < (int) to.bars.size(); ++k)
        {
            if (to.bars[(size_t) k].opens) break;
            if (to.bars[(size_t) k].repeats > 0) { to.bars[(size_t) last + 1].opens = true; break; }
        }
    }
    return changeForm (times > 1 ? "Repeat Bars" : "Remove Repeat", from, to, {});
}

/** The bars played again get another ending: a new bar behind them, for the last time round. */
juce::String ScoreEditor::addEnding()
{
    const auto [a, z] = chosenBars();
    const auto from = currentForm();
    auto to = from;
    const int first = formIndexOf (from, a), last = formIndexOf (from, z);
    if (first < 0 || last < first) return "These bars do not follow each other in the song, so they cannot be repeated together.";
    auto [start, end] = repeatAround (from, last);
    int bit = 1;
    if (start < 0)
    {
        if (first == last) return "Select the bars to repeat first. The last of them becomes the first ending.";
        to.bars[(size_t) first].opens = true;
        to.bars[(size_t) last].repeats = 1;
        to.bars[(size_t) last].endings = 1;
        end = last;
    }
    else if (auto& b = to.bars[(size_t) end]; b.endings == 0)
    {
        if (start == end) return "A repeat of one bar has no room for endings. Select more bars.";
        bit = b.repeats;
        b.endings = (1 << b.repeats) - 1;      // the times before the last share the first ending
    }
    else
    {
        while (b.endings >> bit != 0) ++bit;
        if (bit > 14) return "There are too many endings.";
        b.repeats = juce::jmax (1, b.repeats);
    }
    std::vector<int> sources (to.bars.size());
    std::iota (sources.begin(), sources.end(), 0);
    const auto& like = to.bars[(size_t) end];
    to.insertBar (end + 1, { like.numerator, like.denominator, false, 0, 1 << bit });
    sources.insert (sources.begin() + end + 1, end);
    return changeForm ("Add Ending", from, to, sources);
}

juce::String ScoreEditor::toggleSign (int sign)
{
    const auto from = currentForm();
    auto to = from;
    const int bar = formIndexOf (from, chosenBars().first);
    if (bar < 0) return {};
    auto& at = to.signs[(size_t) sign];
    at = at == bar ? -1 : bar;
    return changeForm ("Score Sign", from, to, {});
}

juce::String ScoreEditor::toggleJump (int jump)
{
    const auto from = currentForm();
    auto to = from;
    const int bar = formIndexOf (from, chosenBars().second);
    if (bar < 0) return {};
    auto& at = to.jumps[(size_t) jump];
    const bool on = at != bar;
    if (on && jump < 12) for (size_t j = 0; j < 12; ++j) if (to.jumps[j] == bar) to.jumps[j] = -1;
    at = on ? bar : -1;
    if (on && jump < 12)
    {
        if (jump >= 4 && to.signs[jump < 8 ? (size_t) Form::segno : (size_t) Form::segnoSegno] < 0) return "Put a Segno sign where the song should go back to first.";
        if (jump % 4 == 3 && to.signs[Form::fine] < 0) return "Put Fine at the bar where the song should end first.";
        if ((jump % 4 == 1 || jump % 4 == 2) && (to.signs[jump % 4 == 1 ? 0u : 1u] < 0 || to.jumps[jump % 4 == 1 ? 12u : 13u] < 0))
            return "Put \"To Coda\" at the bar the song leaves from, and the Coda sign at the bar it goes to, first.";
    }
    return changeForm ("Score Jump", from, to, {});
}

void ScoreEditor::nameSection (const juce::String& text)
{
    if (! host.canEditScore() || bars.empty()) return;
    auto& edit = clip.edit;
    const auto& bar = bars[(size_t) chosenBars().first];
    host.beginScoreUndo ("Section");
    const Aerion::UndoStep::Hold hold;
    edit.ensureMarkerTrack();
    auto* mt = edit.getMarkerTrack();
    if (mt == nullptr) return;
    for (double beat : map->timesOf (bar))
    {
        const auto at = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beat));
        te::Clip* old = nullptr;
        for (auto* c : mt->getClips())
            if (! (bool) c->state.getProperty (IDs::chordMarker, false) && std::abs ((c->getPosition().getStart() - at).inSeconds()) < 0.005) old = c;
        if (old != nullptr && text.isEmpty()) old->removeFromParent();
        else if (old != nullptr)              old->setName (text);
        else if (text.isNotEmpty())           mt->insertNewClip (te::TrackItem::Type::marker, text, { at, at + te::TimeDuration::fromSeconds (1.0) }, nullptr);
    }
    changed();
}

void ScoreEditor::setFeel (int kind, bool wholeSong)
{
    if (! host.canEditScore() || bars.empty()) return;
    auto feelList = S::feelsOf (clip.edit);
    if (wholeSong) feelList = { { 0.0, kind } };
    else
    {
        const auto [a, z] = chosenBars();
        for (int b = a; b <= z; ++b)
            for (double from : map->timesOf (bars[(size_t) b]))
            {
                const double to = from + map->beatsFor (bars[(size_t) b].start, bars[(size_t) b].length);
                const int after = S::feelAt (feelList, to);
                feelList.erase (std::remove_if (feelList.begin(), feelList.end(), [&] (auto& f) { return f.beat > from - 1.0e-6 && f.beat < to + 1.0e-6; }), feelList.end());
                feelList.push_back ({ from, kind });
                feelList.push_back ({ to, after });
                std::stable_sort (feelList.begin(), feelList.end(), [] (auto& x, auto& y) { return x.beat < y.beat; });
            }
    }
    host.beginScoreUndo ("Triplet Feel");
    S::storeFeels (clip.edit, feelList);
    changed();
}

//== Lyrics ====================================================================
namespace
{
    /** The notes sung, in the order they are played: the first voice's, one of each chord. */
    std::vector<std::vector<te::MidiNote*>> sung (te::MidiClip& clip, double fromClipBeat)
    {
        std::vector<te::MidiNote*> notes;
        for (auto* n : clip.getSequence().getNotes())
            if ((int) n->state.getProperty (IDs::scoreVoice, 0) == 0 && n->getStartBeat().inBeats() > fromClipBeat - 0.03) notes.push_back (n);
        std::stable_sort (notes.begin(), notes.end(), [] (auto* a, auto* b) { return a->getStartBeat() < b->getStartBeat(); });
        std::vector<std::vector<te::MidiNote*>> out;
        for (auto* n : notes)
            if (! out.empty() && n->getStartBeat().inBeats() - out.back().front()->getStartBeat().inBeats() < 0.04) out.back().push_back (n);
            else out.push_back ({ n });
        return out;
    }
}

juce::String ScoreEditor::getLyrics()
{
    juce::StringArray words;
    for (auto& chord : sung (clip, getCursorBeat()))
    {
        juce::String word;
        for (auto* n : chord) if (word.isEmpty()) word = n->state[IDs::scoreLyric].toString();
        words.add (word.isEmpty() ? juce::String ("+") : word.replaceCharacter (' ', '+'));
    }
    while (! words.isEmpty() && words[words.size() - 1] == "+") words.remove (words.size() - 1);
    juce::String text;
    for (auto& w : words) text << w << (w.endsWithChar ('-') ? "" : " ");
    return text.trim();
}

void ScoreEditor::writeLyrics (const juce::String& text)
{
    if (! host.canEditScore()) return;
    const auto parts = S::syllables (text);
    auto* um = &clip.edit.getUndoManager();
    const double from = getCursorBeat();
    host.beginScoreUndo ("Lyrics");
    int i = 0;
    for (auto& chord : sung (clip, from))
    {
        const auto word = parts[i++];
        for (auto* n : chord) n->state.removeProperty (IDs::scoreLyric, um);
        if (word.isNotEmpty()) chord.front()->state.setProperty (IDs::scoreLyric, word, um);
    }
    changed();
    if (parts.size() > i) say (juce::String (parts.size() - i) + (parts.size() - i == 1 ? " syllable had" : " syllables had") + " no note left.");
}

void ScoreEditor::askForLyrics()
{
    struct Box final : juce::TextEditor { Box() { setMultiLine (true); setReturnKeyStartsNewLine (true); setSize (460, 170); } };
    auto box = std::make_shared<Box>();
    box->setText (getLyrics(), false);
    auto* alert = new juce::AlertWindow ("Lyrics", "One syllable for each note, from the cursor on. Split words with a hyphen (Hel-lo), and skip a note with a plus sign.\n"
                                         "Where bars repeat, go on with the next verse.", juce::MessageBoxIconType::NoIcon);
    alert->addCustomComponent (box.get());
    alert->addButton ("OK", 1);
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ScoreEditor> (this), alert, box] (int r)
    {
        const auto text = box->getText();
        delete alert;
        if (safe != nullptr && r == 1) safe->writeLyrics (text);
    }), false);
    box->grabKeyboardFocus();
}

void ScoreEditor::askForSection()
{
    update();
    if (bars.empty()) return;
    juce::String now;
    for (auto& m : sections) if (m.at == bars[(size_t) chosenBars().first].start) now = m.text;
    auto* alert = new juce::AlertWindow ("Section", "The name of the part that starts at this bar, such as Verse or Chorus. Leave it empty to remove it.", juce::MessageBoxIconType::NoIcon);
    alert->addTextEditor ("name", now);
    alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ScoreEditor> (this), alert] (int r)
    {
        const std::unique_ptr<juce::AlertWindow> owned (alert);
        if (safe != nullptr && r == 1) safe->nameSection (alert->getTextEditorContents ("name").trim());
    }), false);
}

//== Chords ====================================================================
void ScoreEditor::writeChord (const S::ChordFrets& shape)
{
    update();
    if (open.empty() || ! host.canEditScore()) return;
    host.beginScoreUndo ("Write Chord");
    const Aerion::UndoStep::Hold oneStep;
    for (size_t i = 0; i < open.size() && i < shape.frets.size(); ++i)
        if (shape.frets[i] >= 0) enterNote (open[i] + shape.frets[i], (int) i);
}

void ScoreEditor::openChordFinder()
{
    update();
    if (instrument.strings.size() < 3 || instrument.strings.size() > 8) return say ("Chord diagrams need an instrument with 3 to 8 strings.");
    namespace A = Aerion::AI::Analysis;
    A::ChordSegment first;
    first.root = 0;
    const auto chosen = host.scoreSelection();
    if (chosen.size() > 2)                     // what the selected notes make
    {
        A::Chroma sound {};
        int low = 127;
        for (auto* n : chosen) { sound[(size_t) (n->getNoteNumber() % 12)] += 1.0f; low = juce::jmin (low, n->getNoteNumber()); }
        if (const auto named = A::nameChord (sound, low % 12); named.isChord()) first = named;
    }
    else
        for (auto& c : chordNames)
            if (c.at <= cursor.at)
                if (const auto named = A::parseChord (c.name); named && named->isChord()) first = *named;

    auto finder = std::make_unique<ChordFinder> (instrument.strings, first);
    const juce::Component::SafePointer<ScoreEditor> safe (this);
    finder->onHear = [safe] (const S::ChordFrets& f)
    {
        if (safe != nullptr) for (int p : f.pitches (safe->open)) if (p >= 0) safe->sound (p);
    };
    finder->onWrite = [safe] (const S::ChordFrets& f) { if (safe != nullptr) safe->writeChord (f); };
    finder->onName = [safe] (const juce::String& chord, const S::ChordFrets& f)
    {
        if (safe == nullptr || ! safe->host.canEditScore()) return;
        safe->update();
        auto& ts = safe->clip.edit.tempoSequence;
        const auto& bar = safe->bars[(size_t) safe->chosenBars().first];
        const double from = safe->map->toBeat (safe->cursor.at), to = safe->map->toBeat (bar.start) + safe->map->beatsFor (bar.start, bar.length);
        auto seconds = [&] (double b) { return ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds(); };
        safe->host.beginScoreUndo ("Add Chord");
        const Aerion::UndoStep::Hold oneStep;
        for (auto* c : safe->engine.getChords())
            if (std::abs (c->getPosition().getStart().inSeconds() - seconds (from)) < 0.01) { c->removeFromParent(); break; }
        if (auto* added = safe->engine.addChord (seconds (from), seconds (juce::jmax (to, from + 0.25)), chord))
            added->state.setProperty (IDs::scoreShape, f.toText(), &safe->clip.edit.getUndoManager());
        safe->refresh();
    };
    juce::CallOutBox::launchAsynchronously (std::move (finder), localAreaToGlobal (songButtonBounds()), nullptr);
}

//== The menu ==================================================================
void ScoreEditor::showSongMenu()
{
    update();
    if (bars.empty()) return;
    const bool can = host.canEditScore();
    const auto [a, z] = chosenBars();
    const auto form = currentForm();
    const int first = formIndexOf (form, a), last = formIndexOf (form, z);
    const auto around = last >= 0 ? repeatAround (form, last) : std::pair<int, int> { -1, -1 };
    const auto which = a == z ? "Bar " + juce::String (firstBarNumber + a) : "Bars " + juce::String (firstBarNumber + a) + " to " + juce::String (firstBarNumber + z);

    juce::PopupMenu menu, repeat, signs, jumps, feel, feelHere;
    menu.addSectionHeader (which);
    for (int n = 2; n <= 8; ++n) repeat.addItem (100 + n, "Play " + juce::String (n) + " Times");
    menu.addSubMenu ("Repeat", repeat, can);
    menu.addItem (2, around.first >= 0 && form.bars[(size_t) around.second].endings != 0 ? "Add Another Ending" : "Add a Second Ending", can);
    menu.addItem (1, "Remove Repeat", can && around.first >= 0);
    for (auto [sign, text] : std::initializer_list<std::pair<int, const char*>> { { Form::segno, "Segno" }, { Form::segnoSegno, "Double Segno" }, { Form::coda, "Coda" }, { Form::doubleCoda, "Double Coda" }, { Form::fine, "Fine" } })
        signs.addItem (200 + sign, text, true, first >= 0 && form.signs[(size_t) sign] == first);
    menu.addSubMenu ("Sign at This Bar", signs, can);
    for (int j : { 12, 13, 0, 3, 1, 2, 4, 7, 5, 6, 8, 11, 9, 10 })
    {
        jumps.addItem (300 + j, Form::jumpName (j), true, last >= 0 && form.jumps[(size_t) j] == last);
        if (j == 13 || j == 2 || j == 6) jumps.addSeparator();
    }
    menu.addSubMenu ("Jump after This Bar", jumps, can);
    menu.addSeparator();
    menu.addItem (3, "Section Name...", can);
    const auto feelList = S::feelsOf (clip.edit);
    const int now = S::feelAt (feelList, map->toBeat (bars[(size_t) a].start));
    int id = 400;
    for (auto [kind, text] : std::initializer_list<std::pair<int, const char*>> { { 0, "Straight" }, { 8, "Long and Short Eighths" }, { 16, "Long and Short Sixteenths" } })
    {
        feel.addItem (id, text, true, now == kind && feelList.size() < 2);
        feelHere.addItem (id + 10, text, true, now == kind);
        ++id;
    }
    feel.addSeparator();
    feel.addSubMenu ("Only " + which, feelHere);
    menu.addSubMenu ("Triplet Feel", feel, can);
    menu.addSeparator();
    menu.addItem (4, "Lyrics...", can && ! instrument.drums);
    menu.addItem (5, "Find Chord...", can && instrument.strings.size() > 2);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (songButtonBounds())), [safe = juce::Component::SafePointer<ScoreEditor> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        juce::String problem;
        if (r == 1)        problem = safe->repeatBars (1);
        else if (r == 2)   problem = safe->addEnding();
        else if (r == 3)   safe->askForSection();
        else if (r == 4)   safe->askForLyrics();
        else if (r == 5)   safe->openChordFinder();
        else if (r < 200)  problem = safe->repeatBars (r - 100);
        else if (r < 300)  problem = safe->toggleSign (r - 200);
        else if (r < 400)  problem = safe->toggleJump (r - 300);
        else               safe->setFeel (juce::jmin (16, (r % 10) * 8), r < 410);
        if (safe != nullptr) safe->report (problem);
    });
}

//== Repeated bars follow the first one ========================================
/** What each repeated bar of this clip holds, each time it is played, as text to compare. */
std::map<ScoreEditor::Ticks, std::vector<juce::String>> ScoreEditor::passTexts() const
{
    std::map<Ticks, std::vector<juce::String>> out;
    if (map == nullptr || ! map->isFolded()) return out;
    std::map<Ticks, std::vector<juce::StringArray>> parts;
    for (auto& b : bars)
        if (const auto times = map->timesOf (b); times.size() > 1) parts[b.start].resize (times.size());
    const double origin = clip.getContentStartBeat().inBeats();
    for (auto* n : clip.getSequence().getNotes())
    {
        const double from = origin + n->getStartBeat().inBeats();
        const auto at = map->toTicksExact (from);
        auto it = parts.upper_bound ((Ticks) at + 8);
        if (it == parts.begin()) continue;
        --it;
        const auto bar = std::lower_bound (bars.begin(), bars.end(), it->first, [] (auto& b, Ticks t) { return b.start < t; });
        const int pass = map->passAt (from);
        if (bar == bars.end() || at >= (double) bar->end() - 8 || pass >= (int) it->second.size()) continue;
        const double end = juce::jmin ((double) bar->end(), map->endOf (from, from + n->getLengthBeats().inBeats()));
        juce::String t;
        t << juce::roundToInt ((at - (double) bar->start) / 20.0) << ' ' << juce::roundToInt ((end - at) / 20.0) << ' ' << n->getNoteNumber() << ' ' << n->getVelocity();
        for (auto& id : { IDs::scoreString, IDs::scoreVoice, IDs::scoreDead, IDs::scoreTechnique }) t << '|' << n->state[id].toString();
        it->second[(size_t) pass].add (t);
    }
    for (auto& [at, lists] : parts)
        for (auto& l : lists) { l.sort (false); out[at].push_back (l.joinIntoString (";")); }
    return out;
}

void ScoreEditor::mirrorRepeats()
{
    if (passes.empty() || map == nullptr || ! map->isFolded()) return;
    const auto now = passTexts();
    auto* um = &clip.edit.getUndoManager();
    auto& seq = clip.getSequence();
    const double origin = clip.getContentStartBeat().inBeats();
    bool any = false;
    for (auto& b : bars)
    {
        const auto before = std::as_const (passes).find (b.start), after = now.find (b.start);
        if (before == passes.end() || after == now.end() || before->second.size() != after->second.size() || before->second[0] == after->second[0]) continue;
        const auto times = map->timesOf (b);
        const double length = map->beatsFor (b.start, b.length);
        auto notesIn = [&] (double from)
        {
            std::vector<te::MidiNote*> out;
            for (auto* n : seq.getNotes()) if (const double at = origin + n->getStartBeat().inBeats(); at > from - 4.0e-4 && at < from + length - 4.0e-4) out.push_back (n);
            return out;
        };
        const auto model = notesIn (times[0]);
        for (size_t k = 1; k < times.size(); ++k)
        {
            if (before->second[k] != before->second[0]) continue;      // played differently this time: that stays
            std::map<int, juce::String> words;                          // each verse keeps its own
            for (auto* n : notesIn (times[k]))
            {
                if (const auto w = n->state[IDs::scoreLyric].toString(); w.isNotEmpty()) words[juce::roundToInt ((origin + n->getStartBeat().inBeats() - times[k]) * 50.0)] = w;
                seq.removeNote (*n, um);
            }
            for (auto* n : model)
            {
                auto* copy = seq.addNote (n->getNoteNumber(), n->getStartBeat() + te::BeatDuration::fromBeats (times[k] - times[0]), n->getLengthBeats(), n->getVelocity(), n->getColour(), um);
                if (copy == nullptr) continue;
                for (auto& id : { IDs::scoreString, IDs::scoreVoice, IDs::scoreDead, IDs::scoreTechnique })
                    if (n->state.hasProperty (id)) copy->state.setProperty (id, n->state[id], um);
                const int place = juce::roundToInt ((n->getStartBeat().inBeats() + origin - times[0]) * 50.0);
                if (auto w = words.find (place); w != words.end()) { copy->state.setProperty (IDs::scoreLyric, w->second, um); words.erase (w); }
            }
            any = true;
        }
    }
    if (any) dirty = true;
    passes = passTexts();
}
