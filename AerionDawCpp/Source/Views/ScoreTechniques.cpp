#include "ScoreEditor.h"
#include "BendEditor.h"

// The playing techniques in the Score: their signs, their keys and their menu.
namespace S = Aerion::Score;
namespace te = tracktion;
using S::Technique;

namespace
{
    enum Row { rowDynamics, rowBar, rowWave, rowHand, rowRing, rowPalm, rowPedal };

    juce::String tones (float semitones)               // "full", "1/2", "1 1/2"
    {
        const int quarters = juce::roundToInt (std::abs (semitones) * 2.0f), whole = quarters / 4, rest = quarters % 4;
        const juce::String part = rest == 0 ? "" : rest == 1 ? "1/4" : rest == 2 ? "1/2" : "3/4";
        if (whole == 1 && rest == 0) return "full";
        return whole == 0 ? part : (juce::String (whole) + " " + part).trim();
    }
    const char* harmonicName (S::Harmonic h)
    {
        switch (h)
        {
            case S::Harmonic::natural:    return "N.H.";
            case S::Harmonic::artificial: return "A.H.";
            case S::Harmonic::tapped:     return "T.H.";
            case S::Harmonic::pinch:      return "P.H.";
            case S::Harmonic::semi:       return "S.H.";
            case S::Harmonic::none:       break;
        }
        return "";
    }
    int loudnessOf (int velocity)   { return juce::jlimit (0, 7, juce::roundToInt ((float) (velocity - 15) / 16.0f)); }

    /** Several techniques of one chord, for the signs that stand above it once. */
    template <typename Notes, typename Test>
    const Technique* find (const Notes& shown, const std::vector<int>& notes, Test&& test)
    {
        for (int i : notes) if (test (shown[(size_t) i].technique)) return &shown[(size_t) i].technique;
        return nullptr;
    }
}

//== Laying out ================================================================
std::vector<int> ScoreEditor::techniqueRows (const System& sys, bool& bends) const
{
    std::set<int> rows;
    bends = false;
    const auto from = bars[(size_t) sys.first].start, to = bars[(size_t) sys.last].end();
    for (auto& o : onsets)
    {
        if (o.start < from || o.start >= to) continue;
        if (loudness.count (o.start) > 0) rows.insert (rowDynamics);
        for (int i : o.notes)
        {
            const auto& t = shown[(size_t) i].technique;
            bends = bends || (! t.bend.empty() && showsTab());
            if (! t.whammy.empty()) rows.insert (rowBar);
            if (t.vibrato > 0 || t.trill) rows.insert (rowWave);
            if (t.hand != S::Hand::none || t.pick != 0 || t.fadeIn || t.harmonic != S::Harmonic::none || (! showsStaff() && (t.accent > 0 || t.staccato || t.tremolo > 0))
                || (! showsTab() && ! t.bend.empty())) rows.insert (rowHand);
            if (t.letRing) rows.insert (rowRing);
            if (t.palmMute) rows.insert (rowPalm);
        }
    }
    for (auto& p : pedals) if (p.from < to && p.to > from) rows.insert (rowPedal);
    return { rows.begin(), rows.end() };
}

float ScoreEditor::pedalRowY (const System& s) const
{
    return s.rows.empty() || s.rows.back() != rowPedal ? -1.0f : s.y + s.rowTop + kRowSpaces * space * ((float) s.rows.size() - 0.5f);
}

//== Drawing ===================================================================
void ScoreEditor::paintArc (juce::Graphics& g, float x0, float y0, float x1, float y1, float height) const
{
    juce::Path p;
    p.startNewSubPath (x0, y0);
    p.quadraticTo ((x0 + x1) * 0.5f, (y0 + y1) * 0.5f + height * 2.0f, x1, y1);
    p.quadraticTo ((x0 + x1) * 0.5f, (y0 + y1) * 0.5f + height * 2.0f - (height > 0 ? 0.35f : -0.35f) * space, x0, y0);
    g.fillPath (p);
}

/** The signs in their rows between the staff and the strings. */
void ScoreEditor::paintTechniqueRows (juce::Graphics& g, const System& s)
{
    if (s.rows.empty()) return;
    const float rowH = kRowSpaces * space, edge = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
    const auto from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    auto middle = [&] (int row) -> float
    {
        const auto it = std::find (s.rows.begin(), s.rows.end(), row);
        return it == s.rows.end() ? -1.0f : s.y + s.rowTop + rowH * ((float) (it - s.rows.begin()) + 0.5f);
    };
    const auto small = Theme::uiSize (space * 1.05f);
    const auto ink = Theme::textMain.withAlpha (0.8f);
    auto text = [&] (const juce::String& t, float x, float y)
    {
        g.setFont (small);
        const float w = juce::GlyphArrangement::getStringWidth (small, t);
        g.drawText (t, juce::Rectangle<float> (x, y - rowH * 0.5f, w + 4.0f, rowH), juce::Justification::centredLeft, false);
        return x + w;
    };
    auto wave = [&] (float x0, float x1, float y, float high)
    {
        if (x1 < x0 + space) return;
        juce::Path p;
        p.startNewSubPath (x0, y);
        const float half = space * 0.55f;
        bool up = true;
        for (float x = x0; x + half <= x1 + 0.1f; x += half, up = ! up) p.quadraticTo (x + half * 0.5f, y + (up ? -high : high) * 2.0f, x + half, y);
        g.strokePath (p, juce::PathStrokeType (juce::jmax (1.0f, space * 0.16f)));
    };

    if (const float y = pedalRowY (s); y >= 0.0f) paintPedals (g, s, y);
    std::vector<const Onset*> here;
    for (auto& o : onsets) if (o.start >= from && o.start < to) here.push_back (&o);
    auto endOf = [&] (const Onset& o) { return o.end >= to ? edge - space * 0.5f : xOf (s, o.end) - space * 1.2f; };

    // What goes on over several notes: a name, then dashes to the last of them.
    auto span = [&] (int row, const juce::String& name, auto&& test)
    {
        const float y = middle (row);
        if (y < 0.0f) return;
        g.setColour (ink);
        for (size_t i = 0; i < here.size();)
        {
            if (find (shown, here[i]->notes, test) == nullptr) { ++i; continue; }
            size_t j = i, last = i;
            for (; j < here.size(); ++j)
                if (find (shown, here[j]->notes, test) != nullptr) last = j;
                else if (here[j]->voice == here[i]->voice) break;
            const float x = xOf (s, here[i]->start) - space * 0.6f, after = text (name, x, y) + space * 0.5f, end = xOf (s, here[last]->start) + space * 0.8f;
            if (last > i && end > after + space * 0.5f)
            {
                const float dashes[] { space * 0.6f, space * 0.5f };
                g.drawDashedLine ({ after, y, end, y }, dashes, 2, 1.0f);
                g.fillRect (end, y, 1.0f, space * 0.6f);
            }
            i = juce::jmax (j, last + 1);
        }
    };
    span (rowPalm, "P.M.", [] (const Technique& t) { return t.palmMute; });
    span (rowRing, "let ring", [] (const Technique& t) { return t.letRing; });

    for (auto* o : here)
    {
        const float x = xOf (s, o->start), end = endOf (*o);
        g.setColour (inkOf (o->voice).withMultipliedAlpha (0.85f));
        if (auto l = loudness.find (o->start); l != loudness.end() && o->voice == 0)
        {
            static constexpr juce::juce_wchar signs[] { 0xe52a, 0xe52b, 0xe520, 0xe52c, 0xe52d, 0xe522, 0xe52f, 0xe530 };
            glyph (g, signs[l->second], x - space * 0.7f, middle (rowDynamics) + space * 0.35f, 0.9f);
        }
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return ! q.whammy.empty(); }))
        {
            const float y = middle (rowBar);
            float furthest = 0.0f;
            for (auto& p : t->whammy) if (std::abs (p.semitones) > std::abs (furthest)) furthest = p.semitones;
            const float after = text ("w/bar " + juce::String (furthest < 0 ? "-" : "+") + tones (furthest).replace ("full", "1"), x - space * 0.6f, y) + space * 0.5f;
            const float dashes[] { space * 0.6f, space * 0.5f };
            if (end > after) g.drawDashedLine ({ after, y, end, y }, dashes, 2, 1.0f);
        }
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.vibrato > 0 || q.trill.has_value(); }))
        {
            const float y = middle (rowWave);
            float at = x - space * 0.6f;
            if (t->trill)
            {
                glyph (g, 0xe566, at, y + space * 0.5f, 0.85f);
                at += space * 2.0f;
                for (int i : o->notes)
                    if (const auto& n = shown[(size_t) i]; n.technique.trill && n.string >= 0)
                    {
                        at = text ("(" + juce::String (n.note->getNoteNumber() - open[(size_t) n.string] + n.technique.trill->step) + ")", at, y) + space * 0.4f;
                        break;
                    }
            }
            wave (at, juce::jmax (end, x + space * 1.6f), y, space * (t->vibrato >= 2 ? 0.5f : 0.28f));
        }
        const float y = middle (rowHand);
        if (y < 0.0f) continue;
        float at = x - space * 0.6f;
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.fadeIn; }))
        {
            juce::ignoreUnused (t);
            juce::Path p;
            const float w = space * 1.5f, h = space * 0.45f;
            p.startNewSubPath (at + w, y - h); p.lineTo (at, y); p.lineTo (at + w, y + h);
            g.strokePath (p, juce::PathStrokeType (1.1f));
            at += w + space * 0.4f;
        }
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.pick != 0; }))
        {
            glyph (g, t->pick > 0 ? 0xe610 : 0xe612, at, y + space * 0.6f, 0.8f);
            at += space * 1.4f;
        }
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.hand != S::Hand::none; }))
            at = text (t->hand == S::Hand::tap ? "T" : t->hand == S::Hand::slap ? "S" : "P", at, y) + space * 0.4f;
        if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.harmonic != S::Harmonic::none; }))
            at = text (harmonicName (t->harmonic), at, y) + space * 0.4f;
        if (! showsTab())
            if (const auto* t = find (shown, o->notes, [] (auto& q) { return ! q.bend.empty(); }))
            {
                float most = 0.0f;
                for (auto& p : t->bend) most = juce::jmax (most, p.semitones);
                at = text ("bend " + tones (most), at, y) + space * 0.4f;
            }
        if (! showsStaff())
        {
            if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.accent > 0; })) { glyph (g, t->accent > 1 ? 0xe4ac : 0xe4a0, at, y + space * 0.45f, 0.9f); at += space * 1.4f; }
            if (find (shown, o->notes, [] (auto& q) { return q.staccato; }) != nullptr)          { glyph (g, 0xe4a2, at, y + space * 0.2f, 1.2f); at += space * 0.8f; }
            if (const auto* t = find (shown, o->notes, [] (auto& q) { return q.tremolo > 0; }))  text (juce::String::repeatedString ("/", t->tremolo == 8 ? 1 : t->tremolo == 16 ? 2 : 3), at, y);
        }
    }
}

/** What is written on the strings themselves. */
void ScoreEditor::paintTabTechniques (juce::Graphics& g, const System& s)
{
    const auto from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    const float edge = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
    const auto small = Theme::uiSize (space * 0.95f);
    const float line = juce::jmax (1.0f, space * 0.15f);

    for (auto& o : onsets)
    {
        if (o.start < from || o.start >= to) continue;
        const float x = xOf (s, o.start);
        g.setColour (inkOf (o.voice).withMultipliedAlpha (0.9f));

        // A strummed chord.
        if (const auto* t = find (shown, o.notes, [] (auto& q) { return q.stroke != 0; }); t != nullptr && o.notes.size() > 1)
        {
            int low = 99, high = -1;
            for (int i : o.notes) if (const int k = shown[(size_t) i].string; k >= 0) { low = juce::jmin (low, k); high = juce::jmax (high, k); }
            if (high > low)
            {
                const float at = x - space * 1.7f, y0 = stringY (s, t->stroke > 0 ? low : high), y1 = stringY (s, t->stroke > 0 ? high : low);
                g.drawArrow ({ at, y0, at, y1 }, line, space * 0.9f, space * 0.9f);
            }
        }
        for (int i : o.notes)
        {
            const auto& n = shown[(size_t) i];
            const auto& t = n.technique;
            if (n.string < 0 || t.isNone()) continue;
            const float y = stringY (s, n.string);
            const int fret = n.note->getNoteNumber() - open[(size_t) n.string];
            const float half = space * (fret > 9 ? 1.05f : 0.75f) + (t.ghost || t.harmonic != S::Harmonic::none ? space * 0.55f : 0.0f);

            if (t.hammer || t.slideTo != S::SlideTo::none)
            {
                float next = edge - space * 0.4f;
                int rises = 1;
                if (n.next >= 0)
                {
                    const auto& after = shown[(size_t) n.next];
                    rises = after.note->getNoteNumber() >= n.note->getNoteNumber() ? 1 : -1;
                    if (after.written >= from && after.written < to) next = xOf (s, after.written) - space * 0.8f;
                }
                const float x0 = x + half;
                if (t.slideTo != S::SlideTo::none)
                    g.drawLine (x0, y + (float) rises * space * 0.4f, next - space * 0.1f, y - (float) rises * space * 0.4f, line);
                if (t.hammer || t.slideTo == S::SlideTo::legato)
                    paintArc (g, x + space * 0.2f, y - space * 0.65f, next + space * 0.6f, y - space * 0.65f, -space * 0.45f);
                if (t.hammer && n.next >= 0)
                {
                    g.setFont (small);
                    g.drawText (rises > 0 ? "H" : "P", juce::Rectangle<float> (space * 2.0f, space * 1.2f).withCentre ({ (x + next + space * 0.8f) * 0.5f, y - space * 1.75f }), juce::Justification::centred, false);
                }
            }
            if (t.slideIn != S::SlideIn::none)
            {
                const float d = t.slideIn == S::SlideIn::below ? 0.5f : -0.5f;
                g.drawLine (x - half - space * 1.1f, y + d * space, x - half, y - d * space * 0.4f, line);
            }
            if (t.slideOut != S::SlideOut::none)
            {
                const float d = t.slideOut == S::SlideOut::down ? 0.5f : -0.5f;
                g.drawLine (x + half, y - d * space * 0.4f, x + half + space * 1.1f, y + d * space, line);
            }
            if (t.grace)
            {
                g.setFont (small.withStyle (juce::Font::bold));
                const float at = x - space * 1.9f;
                const auto box = juce::Rectangle<float> (space * 1.3f, space * 1.1f).withCentre ({ at, y });
                const juce::Graphics::ScopedSaveState state (g);
                g.setColour (Theme::bgPanel); g.fillRect (box);
                g.setColour (inkOf (o.voice).withMultipliedAlpha (0.85f));
                g.drawText (t.grace->dead ? juce::String ("x") : juce::String (fret + t.grace->step), box.expanded (3.0f), juce::Justification::centred, false);
                if (t.grace->link == S::GraceLink::slide) g.drawLine (at + space * 0.6f, y + space * 0.35f, x - half + space * 0.1f, y - space * 0.35f, line);
                else if (t.grace->link != S::GraceLink::none) paintArc (g, at, y - space * 0.6f, x, y - space * 0.6f, -space * 0.35f);
            }
            if (! t.bend.empty())
            {
                // Up to one height above the strings, whatever the interval: the words say how far.
                const float top = s.y + s.tabTop - space * 1.1f, x0 = x + half, end = o.end >= to ? edge - space : xOf (s, o.end) - space * 1.4f;
                const float w = juce::jlimit (space * 1.6f, space * 9.0f, end - x0);
                auto placeOf = [&] (const S::CurvePoint& p) { return juce::Point<float> (x0 + w * (float) p.at / 60.0f, p.semitones > 0.05f ? top : y); };
                auto label = [&] (float semitones, float at) { g.setFont (small); g.drawText (tones (semitones), juce::Rectangle<float> (space * 6.0f, space * 1.2f).withCentre ({ at, top - space * 0.8f }), juce::Justification::centred, false); };
                auto head = [&] (juce::Point<float> p, bool up) { juce::Path a; const float d = up ? space * 0.75f : -space * 0.75f; a.addTriangle (p.x, p.y, p.x - space * 0.38f, p.y + d, p.x + space * 0.38f, p.y + d); g.fillPath (a); };
                const auto& c = t.bend;
                if (c.front().semitones > 0.05f)       // bent before it is picked
                {
                    g.drawLine (x0, y, x0, top + space * 0.5f, line);
                    head ({ x0, top }, true);
                    label (c.front().semitones, x0);
                }
                for (size_t k = 1; k < c.size(); ++k)
                {
                    const auto a = placeOf (c[k - 1]), z = placeOf (c[k]);
                    const float change = c[k].semitones - c[k - 1].semitones;
                    if (std::abs (change) < 0.05f)
                    {
                        const float dashes[] { space * 0.4f, space * 0.4f };
                        if (c[k].semitones > 0.05f && z.x > a.x + space) g.drawDashedLine ({ a.x + space * 0.4f, a.y, z.x, z.y }, dashes, 2, line * 0.8f);
                        continue;
                    }
                    juce::Path p;
                    p.startNewSubPath (a);
                    p.quadraticTo (z.x, a.y, z.x, z.y + (change > 0 ? 0.5f : -0.5f) * space * (a.y == z.y ? 0.0f : 1.0f));
                    g.strokePath (p, juce::PathStrokeType (line));
                    if (a.y != z.y) head (z, change > 0);
                    if (c[k].semitones > 0.05f) label (c[k].semitones, z.x);
                }
            }
        }
    }
}

/** What is written on the staff. */
void ScoreEditor::paintStaffTechniques (juce::Graphics& g, const System& s, int k)
{
    const auto& staff = staves[(size_t) k];
    const auto from = bars[(size_t) s.first].start, to = bars[(size_t) s.last].end();
    const float edge = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
    auto placeOf = [&] (int note, juce::Point<float>& p) -> bool
    {
        for (auto& it : s.items)
            if (it.staff == k && ! it.symbol->tiedBack)
                for (auto& h : it.heads)
                    if (h.note == note) { p = { it.x + h.dx * space, stepY (s, k, h.step) }; return true; }
        return false;
    };
    for (auto& it : s.items)
    {
        if (it.staff != k || it.heads.empty()) continue;
        const auto& sym = *it.symbol;
        g.setColour (inkOf (it.voice));
        const float stem = it.x + (it.up ? 0.53f : -0.53f) * space;
        const float away = it.up ? 1.0f : -1.0f;       // from the stem's side of the heads to the other
        const float outer = stepY (s, k, it.up ? it.heads.front().step : it.heads.back().step);
        int accent = 0, tremolo = 0; bool staccato = false;
        for (auto& h : it.heads)
        {
            const auto& n = shown[(size_t) h.note];
            const auto& t = n.technique;
            const float x = it.x + h.dx * space, y = stepY (s, k, h.step);
            accent = juce::jmax (accent, t.accent); staccato = staccato || t.staccato; tremolo = juce::jmax (tremolo, t.tremolo);
            if (t.ghost)
            {
                glyph (g, 0xe0f5, x - space * 1.05f, y);
                glyph (g, 0xe0f6, x + space * 0.75f, y);
            }
            if (sym.tiedOn || t.isNone()) { if (sym.tiedBack || t.isNone()) continue; }
            if (t.grace && ! sym.tiedBack && ! n.dead)
            {
                const int fifths = bars[(size_t) it.bar].fifths;
                const auto spelt = S::spell (juce::jlimit (0, 127, n.note->getNoteNumber() + t.grace->step) + staff.shift(), fifths);
                const float at = x - space * (h.accidental != 9 ? 3.2f : 2.3f), gy = stepY (s, k, spelt.step);
                glyph (g, 0xe560, at, gy, 0.85f);
                if (spelt.alter != S::alterInKey (spelt.step, fifths))
                    glyph (g, spelt.alter == 0 ? 0xe261 : spelt.alter > 0 ? 0xe262 : 0xe260, at - space * 0.8f, gy, 0.65f);
                if (t.grace->link != S::GraceLink::none) paintArc (g, at + space * 0.3f, gy + space * 0.6f, x, y + space * 0.7f, space * 0.35f);
            }
            if ((t.hammer || t.slideTo != S::SlideTo::none) && ! sym.tiedOn)
            {
                juce::Point<float> p { edge - space * 0.3f, y };
                const bool found = n.next >= 0 && shown[(size_t) n.next].written >= from && shown[(size_t) n.next].written < to && placeOf (n.next, p);
                const float side = found ? 0.75f : 0.0f;
                if (t.hammer || t.slideTo == S::SlideTo::legato)
                    paintArc (g, x + space * 0.2f, y + away * space * 0.75f, p.x - (found ? space * 0.2f : 0.0f), p.y + away * space * 0.75f, away * space * 0.6f);
                if (t.slideTo != S::SlideTo::none && p.x - x > space * 1.8f)
                    g.drawLine (x + space * 0.85f, y + (p.y - y) * 0.15f, p.x - space * (side + 0.1f), p.y - (p.y - y) * 0.15f, juce::jmax (1.0f, space * 0.14f));
            }
            if (sym.tiedOn) continue;
            if (t.slideOut != S::SlideOut::none) { const float d = t.slideOut == S::SlideOut::down ? 0.6f : -0.6f; g.drawLine (x + space * 0.85f, y, x + space * 2.1f, y + d * space * 1.4f, juce::jmax (1.0f, space * 0.14f)); }
        }
        for (auto& h : it.heads)
            if (const auto& t = shown[(size_t) h.note].technique; t.slideIn != S::SlideIn::none && ! sym.tiedBack)
            {
                const float d = t.slideIn == S::SlideIn::below ? 0.8f : -0.8f, x = it.x + h.dx * space - space * (h.accidental != 9 ? 1.9f : 0.85f), y = stepY (s, k, h.step);
                g.drawLine (x - space * 1.2f, y + d * space, x, y, juce::jmax (1.0f, space * 0.14f));
            }
        if (sym.tiedBack) continue;
        float mark = outer + away * space * 1.3f;
        if (staccato) { glyph (g, it.up ? 0xe4a3 : 0xe4a2, it.x - space * 0.17f, mark); mark += away * space * 0.9f; }
        if (accent > 0) glyph (g, (juce::juce_wchar) (accent > 1 ? (it.up ? 0xe4ad : 0xe4ac) : (it.up ? 0xe4a1 : 0xe4a0)), it.x - space * (accent > 1 ? 0.48f : 0.68f), mark + (it.up ? 0.0f : 0.0f));
        if (tremolo > 0)
            glyph (g, (juce::juce_wchar) (tremolo == 8 ? 0xe220 : tremolo == 16 ? 0xe221 : 0xe222), sym.value == 0 ? it.x : stem, sym.value == 0 ? outer - space * 2.0f : (s.y + it.tip + stepY (s, k, it.up ? it.heads.back().step : it.heads.front().step)) * 0.5f);
    }
}

//== Writing them ==============================================================
juce::String ScoreEditor::getTechniqueText()
{
    update();
    juce::StringArray out;
    for (auto& o : onsets)
        for (int i : o.notes)
            if (const auto& n = shown[(size_t) i]; n.dead || ! n.technique.isNone())
                out.add (juce::String (n.note->getNoteNumber()) + "[" + ((n.dead ? "x " : "") + n.technique.toText()).trim() + "]");
    return out.joinIntoString (" ");
}

bool ScoreEditor::editTechniques (const juce::String& undoName, const std::function<void (Technique&, const Shown&)>& change)
{
    update();
    if (! host.canEditScore() || instrument.drums) return false;
    std::set<te::MidiNote*> chosen;
    for (auto* n : host.scoreSelection()) chosen.insert (n);
    std::vector<std::pair<te::MidiNote*, juce::String>> to;
    for (auto& n : shown)
        if (chosen.count (n.note) > 0)
        {
            auto t = n.technique;
            change (t, n);
            if (t != n.technique) to.push_back ({ n.note, t.toText() });
        }
    if (chosen.empty()) say ("Put the cursor on a note, or select some, first.");
    if (to.empty()) return false;
    host.beginScoreUndo (undoName);
    auto* um = &clip.edit.getUndoManager();
    for (auto& [n, text] : to)
        if (text.isEmpty()) n->state.removeProperty (IDs::scoreTechnique, um);
        else                n->state.setProperty (IDs::scoreTechnique, text, um);
    changed();
    return true;
}

/** Turns a technique on for the selected notes, or off when all of them have it. */
void ScoreEditor::toggleTechnique (const juce::String& name, const std::function<bool (const Technique&)>& has, const std::function<void (Technique&, bool)>& set)
{
    editTechniques (name, [this, &has, &set, on = ! allSelected (has)] (Technique& t, const Shown&) { set (t, on); });
}

bool ScoreEditor::allSelected (const std::function<bool (const Technique&)>& has)
{
    update();
    const auto chosen = host.scoreSelection();
    bool any = false;
    for (auto& n : shown)
        if (chosen.contains (n.note)) { any = true; if (! has (n.technique)) return false; }
    return any;
}

void ScoreEditor::toggleDead()
{
    update();
    const auto chosen = host.scoreSelection();
    if (chosen.isEmpty()) return say ("Put the cursor on a note, or select some, first.");
    if (! host.canEditScore() || instrument.drums) return;
    bool all = true;
    for (auto* n : chosen) all = all && (bool) n->state.getProperty (IDs::scoreDead, false);
    host.beginScoreUndo ("Dead Note");
    for (auto* n : chosen)
        if (all) n->state.removeProperty (IDs::scoreDead, &clip.edit.getUndoManager());
        else     n->state.setProperty (IDs::scoreDead, true, &clip.edit.getUndoManager());
    changed();
}

/** Hammer-ons and slides lead somewhere: to a later note on the same string. */
void ScoreEditor::toggleLink (const juce::String& name, const std::function<bool (const Technique&)>& has, const std::function<void (Technique&, bool)>& set)
{
    const bool on = ! allSelected (has);
    bool leads = false;
    const auto chosen = host.scoreSelection();
    for (auto& n : shown) leads = leads || (chosen.contains (n.note) && n.next >= 0);
    if (on && ! leads && ! chosen.isEmpty()) return say (open.empty() ? "There is no later note to go to." : "There is no later note on this string to go to.");
    editTechniques (name, [&] (Technique& t, const Shown& n) { if (! on || n.next >= 0) set (t, on); });
}

void ScoreEditor::openBendEditor (bool whammy)
{
    update();
    const auto chosen = host.scoreSelection();
    const Shown* first = nullptr;
    for (auto& n : shown) if (first == nullptr && chosen.contains (n.note)) first = &n;
    if (first == nullptr) return say ("Put the cursor on a note, or select some, first.");
    if (! host.canEditScore() || instrument.drums) return;

    const int index = (int) (first - shown.data());
    const auto curve = whammy ? first->technique.whammy : first->technique.bend;
    auto editor = std::make_unique<BendEditor> (curve, whammy, [safe = juce::Component::SafePointer<ScoreEditor> (this), whammy] (const S::Curve& c)
    {
        if (safe == nullptr) return;
        safe->editTechniques (whammy ? "Whammy Bar" : "Bend", [&] (Technique& t, const Shown&) { (whammy ? t.whammy : t.bend) = c; });
    });
    auto at = getNoteBounds (index, showsTab());
    juce::CallOutBox::launchAsynchronously (std::move (editor), localAreaToGlobal (at.isEmpty() ? techniqueButtonBounds() : at), nullptr);
}

bool ScoreEditor::techniqueKey (juce::juce_wchar c, bool shift)
{
    if (instrument.drums) return false;
    using T = Technique;
    const auto key = juce::CharacterFunctions::toLowerCase (c);
    auto flag = [this] (const char* name, bool T::* member) { toggleTechnique (name, [member] (const T& t) { return t.*member; }, [member] (T& t, bool on) { t.*member = on; }); return true; };
    if (c == '>') { toggleTechnique ("Accent", [] (const T& t) { return t.accent == 1; }, [] (T& t, bool on) { t.accent = on ? 1 : 0; }); return true; }
    if (key == 's')
    {
        const auto kind = shift ? S::SlideTo::shift : S::SlideTo::legato;
        toggleLink ("Slide", [kind] (const T& t) { return t.slideTo == kind; }, [kind] (T& t, bool on) { t.slideTo = on ? kind : S::SlideTo::none; if (on) t.hammer = false; });
        return true;
    }
    if (key == 'p' && shift) { togglePedal(); return true; }
    if (shift) return false;
    if (cursor.tab && key == 'b') { openBendEditor (false); return true; }
    if (cursor.tab && key == 'g')
    {
        toggleTechnique ("Grace Note", [] (const T& t) { return t.grace.has_value(); }, [] (T& t, bool on) { if (on) t.grace = S::Grace { -2, S::GraceLink::hammer, false, false }; else t.grace.reset(); });
        return true;
    }
    switch (key)
    {
        case 'h': toggleLink ("Hammer-On", [] (const T& t) { return t.hammer; }, [] (T& t, bool on) { t.hammer = on; if (on) t.slideTo = S::SlideTo::none; }); return true;
        case 'v': toggleTechnique ("Vibrato", [] (const T& t) { return t.vibrato == 1; }, [] (T& t, bool on) { t.vibrato = on ? 1 : 0; }); return true;
        case 'n': toggleTechnique ("Harmonic", [] (const T& t) { return t.harmonic == S::Harmonic::natural; }, [] (T& t, bool on) { t.harmonic = on ? S::Harmonic::natural : S::Harmonic::none; t.harmonicLift = 0; }); return true;
        case 't': toggleTechnique ("Tremolo Picking", [] (const T& t) { return t.tremolo > 0; }, [] (T& t, bool on) { t.tremolo = on ? 32 : 0; t.trill.reset(); }); return true;
        case 'p': return flag ("Palm Mute", &T::palmMute);
        case 'i': return flag ("Let Ring", &T::letRing);
        case 'o': return flag ("Ghost Note", &T::ghost);
        case 'x': toggleDead(); return true;
        case 'w': openBendEditor (true); return true;
        default: return false;
    }
}

void ScoreEditor::showTechniqueMenu (bool atNote)
{
    using T = Technique;
    using Has = std::function<bool (const T&)>;
    using Set = std::function<void (T&, bool)>;
    struct Entry { juce::String name; Has has; Set set; bool leads; };
    auto entries = std::make_shared<std::vector<Entry>>();
    update();
    const bool any = ! host.scoreSelection().isEmpty() && host.canEditScore() && ! instrument.drums;
    auto add = [&] (juce::PopupMenu& m, const char* name, Has has, Set set, const char* key = "", bool leads = false)
    {
        juce::PopupMenu::Item item (name);
        item.itemID = 100 + (int) entries->size();
        item.isEnabled = any;
        item.isTicked = any && allSelected (has);
        item.shortcutKeyDescription = key;
        m.addItem (item);
        entries->push_back ({ name, std::move (has), std::move (set), leads });
    };
    auto plain = [&] (juce::PopupMenu& m, int id, const char* name, bool ticked, const char* key)
    {
        juce::PopupMenu::Item item (name);
        item.itemID = id; item.isEnabled = any; item.isTicked = any && ticked; item.shortcutKeyDescription = key;
        m.addItem (item);
    };
    auto choice = [&] (juce::PopupMenu& m, const char* name, auto member, auto value, auto none, const char* key = "", bool leads = false)
    {
        add (m, name, [member, value] (const T& t) { return t.*member == value; }, [member, value, none] (T& t, bool on) { t.*member = on ? value : none; }, key, leads);
    };

    juce::PopupMenu menu, slides, harmonics, vibrato, repeats, trills, graces, strokes, hands, loud;
    const bool tab = cursor.tab;
    plain (menu, 1, "Bend...", allSelected ([] (auto& t) { return ! t.bend.empty(); }), tab ? "B" : "");
    plain (menu, 2, "Whammy Bar...", allSelected ([] (auto& t) { return ! t.whammy.empty(); }), "W");
    menu.addSeparator();
    add (menu, "Hammer-On / Pull-Off", [] (const T& t) { return t.hammer; }, [] (T& t, bool on) { t.hammer = on; if (on) t.slideTo = S::SlideTo::none; }, "H", true);
    choice (slides, "Legato Slide to the Next Note", &T::slideTo, S::SlideTo::legato, S::SlideTo::none, "S", true);
    choice (slides, "Slide to the Next Note, Picked", &T::slideTo, S::SlideTo::shift, S::SlideTo::none, "Shift+S", true);
    slides.addSeparator();
    choice (slides, "Slide In from Below", &T::slideIn, S::SlideIn::below, S::SlideIn::none);
    choice (slides, "Slide In from Above", &T::slideIn, S::SlideIn::above, S::SlideIn::none);
    choice (slides, "Slide Out Downwards", &T::slideOut, S::SlideOut::down, S::SlideOut::none);
    choice (slides, "Slide Out Upwards", &T::slideOut, S::SlideOut::up, S::SlideOut::none);
    menu.addSubMenu ("Slide", slides, any);
    choice (vibrato, "Slight", &T::vibrato, 1, 0, "V");
    choice (vibrato, "Wide", &T::vibrato, 2, 0);
    menu.addSubMenu ("Vibrato", vibrato, any);
    menu.addSeparator();
    choice (menu, "Palm Mute", &T::palmMute, true, false, "P");
    choice (menu, "Let Ring", &T::letRing, true, false, "I");
    choice (menu, "Staccato", &T::staccato, true, false);
    plain (menu, 3, "Dead Note", [&] { const auto c = host.scoreSelection(); return std::all_of (c.begin(), c.end(), [] (auto* n) { return (bool) n->state.getProperty (IDs::scoreDead, false); }); }(), "X");
    choice (menu, "Ghost Note", &T::ghost, true, false, "O");
    choice (loud, "Accent", &T::accent, 1, 0, ">");
    choice (loud, "Strong Accent", &T::accent, 2, 0);
    choice (loud, "Fade In", &T::fadeIn, true, false);
    menu.addSubMenu ("Accent", loud, any);
    menu.addSeparator();
    static constexpr const char* names[] { "", "Natural", "Artificial", "Tapped", "Pinch", "Semi" };
    for (int i = 1; i <= 5; ++i)
        add (harmonics, names[i], [i] (const T& t) { return (int) t.harmonic == i; }, [i] (T& t, bool on) { t.harmonic = on ? (S::Harmonic) i : S::Harmonic::none; t.harmonicLift = 0; }, i == 1 ? "N" : "");
    menu.addSubMenu ("Harmonic", harmonics, any);
    for (int n : { 8, 16, 32 })
        add (repeats, n == 8 ? "Eighths" : n == 16 ? "Sixteenths" : "Thirty-seconds", [n] (const T& t) { return t.tremolo == n; }, [n] (T& t, bool on) { t.tremolo = on ? n : 0; if (on) t.trill.reset(); }, n == 32 ? "T" : "");
    menu.addSubMenu ("Tremolo Picking", repeats, any);
    for (int step : { 1, 2, 3, 4, 5, 7 })
        for (int speed : { 16, 32 })
            add (trills, (juce::String (step) + (step == 1 ? " Fret Up, " : " Frets Up, ") + (speed == 16 ? "Sixteenths" : "Thirty-seconds")).toRawUTF8(),
                 [step, speed] (const T& t) { return t.trill == S::Trill { step, speed }; }, [step, speed] (T& t, bool on) { if (on) t.trill = S::Trill { step, speed }; else t.trill.reset(); if (on) t.tremolo = 0; });
    menu.addSubMenu ("Trill", trills, any);
    for (int step : { -1, -2, -3, 1, 2, 3 })
        for (auto link : { S::GraceLink::hammer, S::GraceLink::slide, S::GraceLink::none })
            add (graces, (juce::String (std::abs (step)) + (std::abs (step) == 1 ? " Fret " : " Frets ") + (step < 0 ? "Below, " : "Above, ") + (link == S::GraceLink::hammer ? (step < 0 ? "Hammered" : "Pulled Off") : link == S::GraceLink::slide ? "Slide" : "Picked")).toRawUTF8(),
                 [step, link] (const T& t) { return t.grace && t.grace->step == step && t.grace->link == link; },
                 [step, link] (T& t, bool on) { if (on) t.grace = S::Grace { step, link, false, false }; else t.grace.reset(); }, step == -2 && link == S::GraceLink::hammer && tab ? "G" : "");
    menu.addSubMenu ("Grace Note", graces, any);
    menu.addSeparator();
    choice (hands, "Tapping", &T::hand, S::Hand::tap, S::Hand::none);
    choice (hands, "Slap", &T::hand, S::Hand::slap, S::Hand::none);
    choice (hands, "Pop", &T::hand, S::Hand::pop, S::Hand::none);
    hands.addSeparator();
    choice (hands, "Pick Down", &T::pick, 1, 0);
    choice (hands, "Pick Up", &T::pick, -1, 0);
    menu.addSubMenu ("Right Hand", hands, any);
    choice (strokes, "Down, Fast", &T::stroke, 2, 0);
    choice (strokes, "Down, Slow", &T::stroke, 4, 0);
    choice (strokes, "Up, Fast", &T::stroke, -2, 0);
    choice (strokes, "Up, Slow", &T::stroke, -4, 0);
    menu.addSubMenu ("Strum Chord", strokes, any);
    menu.addSeparator();
    const auto [from, to] = chosenSpan();
    plain (menu, 5, "Sustain Pedal", to >= 0 && pedalCovers (from, to), "Shift+P");
    plain (menu, 4, "Remove All Techniques", false, "");

    auto options = juce::PopupMenu::Options();
    options = atNote ? options.withMousePosition() : options.withTargetScreenArea (localAreaToGlobal (techniqueButtonBounds()));
    menu.showMenuAsync (options, [safe = juce::Component::SafePointer<ScoreEditor> (this), entries] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1 || r == 2) return safe->openBendEditor (r == 2);
        if (r == 3) return safe->toggleDead();
        if (r == 5) return safe->togglePedal();
        if (r == 4) { safe->editTechniques ("Remove Techniques", [] (T& t, const Shown&) { t = {}; }); return; }
        const auto& e = (*entries)[(size_t) (r - 100)];
        if (e.leads) safe->toggleLink (e.name, e.has, e.set);
        else         safe->toggleTechnique (e.name, e.has, e.set);
    });
}

/** Where the loudness changes, for the signs from ppp to fff. */
void ScoreEditor::findLoudness()
{
    loudness.clear();
    if (instrument.drums || ! (bool) trackState.getProperty (IDs::scoreDynamics, false)) return;
    int before = -1;
    for (auto& o : onsets)
    {
        if (o.voice != 0) continue;
        int most = 0;
        for (int i : o.notes)
            if (const auto& n = shown[(size_t) i]; ! n.dead && ! n.technique.ghost) most = juce::jmax (most, n.note->getVelocity());
        if (most == 0) continue;
        const int now = loudnessOf (most);
        if (now != before) loudness[o.start] = now;
        before = now;
    }
}
