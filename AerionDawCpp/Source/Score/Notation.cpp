#include "Notation.h"

namespace Aerion::Score
{
namespace
{
    constexpr Ticks kExact = 5;   // notes this near a value were put there, not played there

    Ticks nearestMultiple (Ticks t, Ticks step)
    {
        const Ticks q = (t >= 0 ? t + step / 2 : t - step / 2) / step;
        return q * step;
    }

    /** A stretch of a bar whose notes share one division. */
    struct Region
    {
        Ticks start, end, step;
        int tuplet = 0;                   // 3, 5, 6, 7, 9; 0: none
        Ticks snap (Ticks t) const        { return juce::jlimit (start, end, start + nearestMultiple (t - start, step)); }
    };

    int powerBelow (int n)                { int p = 1; while (p * 2 <= n) p *= 2; return p; }

    struct Event                          // notes of one voice that start together
    {
        std::vector<int> notes;
        Ticks rawStart = 0, rawEnd = 0, start = 0, end = 0;
        int bar = 0;
    };

    int barAt (const std::vector<Bar>& bars, Ticks t)
    {
        auto it = std::upper_bound (bars.begin(), bars.end(), t, [] (Ticks v, const Bar& b) { return v < b.start; });
        return juce::jmax (0, (int) (it - bars.begin()) - 1);
    }

    //== Dividing the bars ======================================================
    bool fits (const std::vector<Ticks>& points, Ticks origin, Ticks step)
    {
        for (auto p : points)
            if (std::abs (p - origin - nearestMultiple (p - origin, step)) > kExact)
                return false;
        return true;
    }

    std::vector<Ticks> within (const std::vector<Ticks>& sorted, Ticks from, Ticks to)
    {
        return { std::lower_bound (sorted.begin(), sorted.end(), from - kExact), std::upper_bound (sorted.begin(), sorted.end(), to + kExact) };
    }

    std::vector<Region> divide (const Bar& bar, const std::vector<Ticks>& onsets, const std::vector<Ticks>& ends, const Options& o)
    {
        std::vector<Region> out;
        const Ticks window = bar.denominator >= 8 ? kQuarter * 4 / bar.denominator : kQuarter;

        auto straight = [&] (const std::vector<Ticks>& p, Ticks from, Ticks size) -> Ticks
        {
            for (Ticks step = size; step >= kQuarter / 32; step /= 2)
                if (fits (p, from, step)) return step;
            return 0;
        };
        auto tuplet = [&] (const std::vector<Ticks>& p, Ticks from, Ticks size, int finest) -> Region
        {
            for (int n : { 3, 5, 7, 9 })
                for (int d = 1; d <= finest; d *= 2)
                    if (size % (n * d) == 0 && size / (n * d) >= kQuarter / 24 && fits (p, from, size / (n * d)))
                        return { from, from + size, size / (n * d), n };
            return { from, from + size, 0, 0 };
        };

        for (Ticks at = bar.start; at < bar.end();)
        {
            const Ticks end = juce::jmin (at + window, bar.end());

            // Tuplets over several beats: only where the notes lie on them exactly.
            bool wide = false;
            for (int beats : { 4, 2 })
            {
                const Ticks size = window * beats;
                if (o.drums || (at - bar.start) % size != 0 || at + size > bar.end()) continue;
                auto starts = within (onsets, at, at + size - 3 * kExact), stops = within (ends, at + 3 * kExact, at + size);
                auto both = starts;
                both.insert (both.end(), stops.begin(), stops.end());
                if (starts.size() < 2 || straight (both, at, window) != 0) continue;
                const auto r = tuplet (both, at, size, 2);
                bool inner = r.tuplet == 0;
                for (Ticks b = at + window; b < at + size; b += window)   // each beat can be written by itself
                    for (auto p : both) inner = inner || std::abs (p - b) <= kExact;
                if (inner) continue;
                out.push_back (r);
                at += size;
                wide = true;
                break;
            }
            if (wide) continue;

            // A tuplet that starts between two beats, as in many a solo.
            for (Ticks before = window / 4; before < window && ! wide && ! o.drums; before += window / 4)
            {
                const Ticks from = at + before, to = from + window, after = (to - at + window - 1) / window * window + at;
                if (after > bar.end()) break;
                auto points = [&] (Ticks a, Ticks b)
                {
                    auto p = within (onsets, a, b - 3 * kExact), e = within (ends, a + 3 * kExact, b);
                    p.insert (p.end(), e.begin(), e.end());
                    return p;
                };
                const auto whole = points (at, at + window), inside = points (from, to);
                if (straight (whole, at, window) != 0 || tuplet (whole, at, window, 1).tuplet != 0) break;
                if (within (onsets, from, to - 3 * kExact).size() < 3 || straight (inside, from, window) != 0) continue;
                const auto r = tuplet (inside, from, window, 1);
                const Ticks first = straight (points (at, from), at, window), last = straight (points (to, after), to, window);
                if (r.tuplet == 0 || first == 0 || last == 0) continue;
                out.push_back ({ at, from, juce::jmin (first, window / 4), 0 });
                out.push_back (r);
                out.push_back ({ to, after, juce::jmin (last, window / 4), 0 });
                at = after;
                wide = true;
            }
            if (wide) continue;

            const auto starts = within (onsets, at, end - 3 * kExact);
            auto both = starts;
            if (! o.drums)
                for (auto e : within (ends, at + 3 * kExact, end)) both.push_back (e);

            Region r { at, end, 0, 0 };
            const bool full = end - at == window;
            for (const auto* points : std::initializer_list<const std::vector<Ticks>*> { &both, &starts })   // exact with its ends, else only its starts
            {
                if (r.step != 0) break;
                r.step = straight (*points, at, end - at);
                if (r.step == 0 && full)
                    r = tuplet (*points, at, window, 8);
            }
            if (r.step == 0 || starts.empty())   // played: the finest value the user wants to read
            {
                const Ticks coarse = juce::jmin (end - at, kQuarter / o.finest);
                if (r.step == 0 || r.tuplet == 0) r = { at, end, starts.empty() && r.step != 0 ? juce::jmin (r.step, coarse) : coarse, 0 };
                if (o.triplets && full && ! starts.empty())
                {
                    auto error = [&] (Ticks step) { double e = 0; for (auto p : starts) e += (double) std::abs (p - at - nearestMultiple (p - at, step)); return e; };
                    const Ticks third = window / 3 / (window == kQuarter && o.finest >= 8 ? 2 : 1);
                    // Two notes a third apart need two or more notes to tell, and to be clearly nearer.
                    if (starts.size() >= 2 && error (third) < 0.55 * error (coarse) && error (third) < (double) starts.size() * (double) third * 0.25)
                        r = { at, end, third, 3 };
                }
            }
            out.push_back (r);
            at = end;
        }
        return out;
    }

    //== Values =================================================================
    bool single (Ticks length, bool dotted, int& value, int& dots)
    {
        for (value = 0; value <= 8; ++value)
            for (dots = 0; dots <= (dotted ? 2 : 0); ++dots)
                if (lengthOf (value, dots) == length && (dots < 2 || value <= 3))
                    return true;
        return false;
    }

    struct Piece { Ticks length; int value, dots; };

    /** Writes a length starting `at` ticks into the bar so that the beats stay visible. */
    void split (Ticks at, Ticks length, const Bar& bar, bool rest, std::vector<Piece>& out)
    {
        const Ticks beat = bar.beat();
        const Ticks end = at + length, half = bar.length / 2;
        const bool four = ! bar.isCompound() && bar.numerator == 4;
        const bool onBeat = at % beat == 0, crosses = at / beat != (end - 1) / beat;
        int value, dots;
        if (single (length, ! rest || bar.isCompound(), value, dots))
        {
            bool good = true;
            if (crosses && onBeat)
                good = bar.isCompound() ? length % beat == 0 && (dots <= 1) : (! rest || ! four || at % (2 * beat) == 0 || length <= beat);
            else if (crosses)
                good = ! rest && ! bar.isCompound() && at % beat == beat / 2 && (length == beat) && ! (four && at < half && end > half);
            else if (! onBeat && ! bar.isCompound())
                good = dots == 0 ? at % beat % length == 0 || (! rest && at % beat % (length / 2) == 0) : at % beat + length == beat && ! rest;
            if (good)
                return out.push_back ({ length, value, dots });
        }

        // Cut at the strongest place inside.
        std::vector<Ticks> levels;
        if (four) levels.push_back (half);
        for (Ticks l = beat; l >= kQuarter / 64; l = (l == beat && bar.isCompound()) ? beat / 3 : l / 2) levels.push_back (l);
        for (auto l : levels)
            if (const Ticks cut = (at / l + 1) * l; cut < end)
            {
                // From a beat on, as much as fits in one value comes first.
                if (l == beat && onBeat)
                    for (Ticks n = length / beat; n > 1; --n)
                        if (single (n * beat, ! rest, value, dots) && dots <= 1 && n * beat < length)
                        {
                            split (at, n * beat, bar, rest, out);
                            return split (at + n * beat, length - n * beat, bar, rest, out);
                        }
                split (at, cut - at, bar, rest, out);
                return split (cut, end - cut, bar, rest, out);
            }
        value = 8;
        while (value > 0 && lengthOf (value - 1) <= length) --value;
        out.push_back ({ length, value, 0 });
    }

    std::vector<Piece> tupletPieces (Ticks at, Ticks length, const Region& r)
    {
        // In written values: a triplet's region is one and a half times as long.
        const int n = r.tuplet, normal = powerBelow (n);
        auto written = [&] (Ticks t) { return t * n / normal; };
        std::vector<Piece> out;
        while (length > 0)
        {
            Piece best { r.step, 8, 0 };
            bool found = false;
            for (int value = 0; value <= 8 && ! found; ++value)
                for (int dots = 1; dots >= 0; --dots)
                {
                    const Ticks w = lengthOf (value, dots), actual = w * normal / n;
                    if (w <= written (length) && actual % r.step == 0 && (dots == 0 || actual == length) && (at % actual == 0 || actual == length || actual <= r.step))
                    {
                        best = { actual, value, dots };
                        found = true;
                        break;
                    }
                }
            out.push_back (best);
            at += best.length;
            length -= best.length;
        }
        return out;
    }

    //== Beams ==================================================================
    void joinBeams (VoiceBar& v, const Bar& bar)
    {
        auto& s = v.symbols;
        auto groupOf = [&] (const Symbol& x) -> Ticks
        {
            const Ticks at = x.start - bar.start, beat = bar.beat();
            if (! bar.isCompound() && bar.denominator == 4 && bar.numerator % 2 == 0)   // plain eighths go in fours
            {
                const Ticks from = at / (2 * beat) * (2 * beat);
                bool plain = true;
                for (auto& y : s)
                    if (const Ticks b = y.start - bar.start; b >= from && b < from + 2 * beat)
                        plain = plain && y.value == 3 && y.tuplet < 0 && ! y.isRest();
                if (plain) return from;
            }
            return bar.denominator >= 8 && ! bar.isCompound() ? at / (kQuarter) * kQuarter : at / beat * beat;
        };
        int next = 0;
        for (size_t i = 0; i < s.size();)
        {
            size_t j = i;
            while (j < s.size() && s[j].beams() > 0 && groupOf (s[j]) == groupOf (s[i])) ++j;
            if (j - i >= 2)
            {
                for (size_t k = i; k < j; ++k) s[k].beam = next;
                ++next;
            }
            i = juce::jmax (j, i + 1);
        }
    }
}

//==============================================================================
std::vector<int> assignVoices (const std::vector<Note>& notes, const std::vector<Bar>& bars, bool drums)
{
    std::vector<int> voice (notes.size(), 0);
    if (bars.empty()) return voice;
    if (drums)
    {
        for (size_t i = 0; i < notes.size(); ++i)
            voice[i] = notes[i].voice >= 0 ? notes[i].voice : drumSign (notes[i].pitch).feet ? 1 : 0;
        return voice;
    }

    std::vector<std::vector<int>> inBar (bars.size());
    for (int i = 0; i < (int) notes.size(); ++i)
        inBar[(size_t) barAt (bars, toTicks (notes[(size_t) i].start) + kQuarter / 32)].push_back (i);

    for (auto& list : inBar)
    {
        bool chosen = false;
        for (int i : list)
            if (notes[(size_t) i].voice >= 0) { voice[(size_t) i] = notes[(size_t) i].voice; chosen = chosen || notes[(size_t) i].voice == 1; }
        if (chosen || list.size() < 3) continue;

        // A note held while two or more others come and go is a voice of its own, if
        // it stays below them all (a bass) or above them all (a melody).
        std::vector<int> below, above;
        for (int i : list)
        {
            const auto& held = notes[(size_t) i];
            int moving = 0; bool low = true, high = true;
            double last = -1.0;
            for (int j : list)
            {
                const auto& n = notes[(size_t) j];
                if (j == i || n.start < held.start + 0.05 || n.start > held.start + held.length - 0.2) continue;
                if (n.start > last + 0.05) { ++moving; last = n.start; }
                low = low && n.pitch > held.pitch; high = high && n.pitch < held.pitch;
            }
            if (held.voice >= 0 || moving < 2 || held.length < 0.9) continue;
            if (low) below.push_back (i);
            else if (high) above.push_back (i);
        }
        // Everything ringing on, as with a held pedal, is not two voices.
        if (below.empty() == above.empty() || (below.size() + above.size()) * 2 > list.size()) continue;
        const auto& held = below.empty() ? above : below;
        if (! below.empty())
            for (int i : held) voice[(size_t) i] = 1;
        else
            for (int i : list)
                if (std::find (held.begin(), held.end(), i) == held.end()) voice[(size_t) i] = 1;
    }
    return voice;
}

std::vector<WrittenBar> write (const std::vector<Note>& notes, const std::vector<Bar>& bars, const Options& o)
{
    std::vector<WrittenBar> out (bars.size());
    for (size_t i = 0; i < bars.size(); ++i) out[i].bar = bars[i];
    if (bars.empty()) return out;

    const auto voices = assignVoices (notes, bars, o.drums);
    const Ticks songEnd = bars.back().end();

    for (int voice = 0; voice < 2; ++voice)
    {
        std::vector<int> mine;
        std::vector<Ticks> onsets, ends;
        for (int i = 0; i < (int) notes.size(); ++i)
        {
            const auto& n = notes[(size_t) i];
            const Ticks s = toTicks (n.start);
            if (voices[(size_t) i] != voice || s < bars.front().start - kExact || s >= songEnd - kExact) continue;
            mine.push_back (i);
            onsets.push_back (s);
            ends.push_back (toTicks (n.start + n.length));
        }
        if (mine.empty() && voice == 1) continue;
        std::sort (mine.begin(), mine.end(), [&] (int a, int b)
        {
            const auto &x = notes[(size_t) a], &y = notes[(size_t) b];
            return x.start != y.start ? x.start < y.start : x.pitch != y.pitch ? x.pitch < y.pitch : a < b;
        });
        std::sort (onsets.begin(), onsets.end());
        std::sort (ends.begin(), ends.end());

        std::vector<std::vector<Region>> regions;
        for (auto& b : bars) regions.push_back (divide (b, onsets, ends, o));
        auto regionAt = [&] (Ticks t) -> const Region&
        {
            const auto& list = regions[(size_t) barAt (bars, t)];
            for (auto& r : list)
                if (t < r.end) return r;
            return list.back();
        };
        auto exact = [&] (Ticks t) { const auto& r = regionAt (juce::jlimit (bars.front().start, songEnd - 1, t)); return std::abs (r.snap (t) - t) <= kExact; };

        // Notes that start together become chords.
        std::vector<Event> events;
        for (int i : mine)
        {
            const auto& n = notes[(size_t) i];
            const Ticks raw = toTicks (n.start), rawEnd = toTicks (n.start + n.length);
            const Ticks at = regionAt (juce::jmax (bars.front().start, raw)).snap (raw);
            if (at >= songEnd) continue;
            auto& bar = out[(size_t) barAt (bars, at)];
            if (std::abs (at - raw) > kQuarter / 7) bar.simplified = true;
            if (! events.empty() && events.back().start == at)
            {
                auto& e = events.back();
                if (raw - e.rawStart > kQuarter / 10) bar.simplified = true;
                bool twice = false;
                for (int j : e.notes) twice = twice || notes[(size_t) j].pitch == n.pitch;
                if (! twice || o.drums == false) e.notes.push_back (i);
                if (std::abs (rawEnd - e.rawEnd) > kQuarter / 4 && ! o.drums) bar.simplified = true;
                e.rawEnd = juce::jmax (e.rawEnd, rawEnd);
                continue;
            }
            Event e;
            e.notes = { i };
            e.rawStart = raw; e.rawEnd = rawEnd; e.start = at;
            events.push_back (std::move (e));
        }

        for (size_t i = 0; i < events.size(); ++i)
        {
            auto& e = events[i];
            const Ticks next = i + 1 < events.size() ? events[i + 1].start : songEnd;
            const auto& r = regionAt (e.start);
            if (o.drums)
            {
                const auto& bar = bars[(size_t) barAt (bars, e.start)];
                const Ticks beatEnd = bar.start + ((e.start - bar.start) / bar.beat() + 1) * bar.beat();
                e.end = juce::jmin (next, beatEnd);
                continue;
            }
            const Ticks end = juce::jmin (e.rawEnd, songEnd);
            e.end = regionAt (juce::jmax (e.start, end - 1)).snap (end);
            if (e.end <= e.start) e.end = juce::jmin (r.end, e.start + r.step);
            // A played note that stops a little early is written up to the next one.
            if (! (exact (e.rawStart) && exact (end)) || end - e.rawStart < kQuarter / 32)
            {
                const Ticks beatEnd = regionAt (juce::jmax (e.start, e.end - 1)).end;
                const Ticks target = juce::jmin (next, juce::jmax (beatEnd, e.end));
                if (target > e.end && target - e.end <= juce::jmax (r.step, (e.end - e.start) / 2)) e.end = target;
            }
            if (e.end > next)
            {
                if (e.end - next > kQuarter / 2) out[(size_t) barAt (bars, e.start)].simplified = true;
                e.end = next;
            }
        }

        // Into bars, as values, with rests between.
        bool asked = false;
        for (int i : mine) asked = asked || notes[(size_t) i].voice == voice;
        size_t ev = 0;
        for (size_t b = 0; b < bars.size(); ++b)
        {
            const auto& bar = bars[b];
            auto& v = out[b].voices[(size_t) voice];
            while (ev < events.size() && events[ev].end <= bar.start) ++ev;
            const bool empty = ev >= events.size() || events[ev].start >= bar.end();
            if (empty)
            {
                if (voice == 0)
                {
                    Symbol s;
                    s.start = bar.start; s.length = bar.length; s.value = 0; s.wholeBar = true;
                    v.symbols.push_back (s);
                }
                continue;
            }

            std::map<Ticks, int> tupletOf;   // region start -> tuplet
            auto add = [&] (Ticks from, Ticks to, const Event* e)
            {
                while (from < to)
                {
                    const auto& r = regionAt (from);
                    Ticks end = juce::jmin (to, bar.end());
                    if (r.tuplet != 0) end = juce::jmin (end, r.end);
                    else for (auto& q : regions[b]) if (q.tuplet != 0 && q.start > from) { end = juce::jmin (end, q.start); break; }

                    const bool whole = r.tuplet != 0 && from == r.start && end == r.end;   // a full tuplet is no tuplet
                    std::vector<Piece> pieces;
                    if (r.tuplet != 0 && ! whole) pieces = tupletPieces (from - r.start, end - from, r);
                    else split (from - bar.start, end - from, bar, e == nullptr, pieces);

                    for (auto& p : pieces)
                    {
                        Symbol s;
                        s.start = from; s.length = p.length; s.value = p.value; s.dots = p.dots;
                        if (e != nullptr)
                        {
                            s.notes = e->notes;
                            s.tiedBack = from > e->start;
                            s.tiedOn = from + p.length < e->end;
                        }
                        else s.hidden = voice == 1 && ! asked;
                        const int index = (int) v.symbols.size();
                        if (r.tuplet != 0 && ! whole)
                        {
                            auto [it, added] = tupletOf.try_emplace (r.start, (int) v.tuplets.size());
                            if (added) v.tuplets.push_back ({ r.tuplet, index, index });
                            v.tuplets[(size_t) it->second].last = index;
                            s.tuplet = it->second;
                        }
                        v.symbols.push_back (std::move (s));
                        from += p.length;
                    }
                }
            };

            Ticks at = bar.start;
            for (size_t k = ev; k < events.size() && events[k].start < bar.end(); ++k)
            {
                const Ticks from = juce::jmax (events[k].start, bar.start), to = juce::jmin (events[k].end, bar.end());
                if (from > at) add (at, from, nullptr);
                add (from, to, &events[k]);
                at = juce::jmax (at, to);
            }
            if (at < bar.end()) add (at, bar.end(), nullptr);

            // Six sixteenths in a beat read as a sextuplet.
            for (auto& t : v.tuplets)
                if (t.number == 3 && t.last - t.first == 5)
                {
                    bool same = true;
                    for (int k = t.first; k <= t.last; ++k) same = same && v.symbols[(size_t) k].value == v.symbols[(size_t) t.first].value;
                    if (same) t.number = 6;
                }
            joinBeams (v, bar);
        }
    }
    return out;
}

//== Spelling ==================================================================
int alterInKey (int step, int fifths)
{
    static constexpr int order[] { 3, 0, 4, 1, 5, 2, 6 };   // F C G D A E B
    const int letter = ((step % 7) + 7) % 7;
    for (int i = 0; i < 7; ++i)
        if (order[i] == letter)
            return fifths > i ? 1 : fifths < 0 && -fifths > 6 - i ? -1 : 0;
    return 0;
}

static constexpr int kLetterPitch[] { 0, 2, 4, 5, 7, 9, 11 };

Spelling spell (int pitch, int fifths)
{
    // Along the circle of fifths, the twelve notes around the key: raised ones
    // above it (F# C# G# in C major), lowered ones below (Bb Eb).
    const int pc = ((pitch % 12) + 12) % 12;
    for (int f = fifths - 3; f <= fifths + 8; ++f)   // 0 = C, 1 = G, -1 = F
        if ((((f * 7) % 12) + 12) % 12 == pc)
        {
            const int letter = (((f * 4) % 7) + 7) % 7;
            const int alter = (int) std::floor ((f + 1) / 7.0);   // F(-1)..B(5) are natural
            const int octave = (int) std::floor ((pitch - alter - kLetterPitch[letter]) / 12.0) - 1;
            return { octave * 7 + letter, alter };
        }
    return {};
}

int pitchOf (int step, int fifths)
{
    const int octave = (int) std::floor (step / 7.0);
    return juce::jlimit (0, 127, (octave + 1) * 12 + kLetterPitch[step - octave * 7] + alterInKey (step, fifths));
}

int fifthsFor (int root, int scaleNotes, bool minor)
{
    // The signature that agrees with the most notes of the scale; C-major-like ones first.
    int best = 0, bestScore = -100;
    constexpr int major = 0xab5;   // C D E F G A B
    for (int f : { 0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6 })
    {
        const int tonic = (((f * 7) % 12) + 12) % 12;
        int score = 0;
        for (int n = 0; n < 12; ++n)
            if ((scaleNotes >> n) & 1)
                score += ((major >> ((root + n - tonic + 24) % 12)) & 1) ? 1 : -1;
        const int home = minor ? (tonic + 9) % 12 : tonic;
        score = score * 2 + (home == ((root % 12) + 12) % 12 ? 3 : 0);
        if (score > bestScore) { bestScore = score; best = f; }
    }
    return best;
}

//== Drums =====================================================================
const std::vector<DrumSign>& drumSigns()
{
    static const std::vector<DrumSign> list {
        { 44, "Hi-Hat Pedal", 29, Head::cross, true },    { 35, "Low Kick", 30, Head::normal, true },      { 36, "Kick", 31, Head::normal, true },
        { 41, "Low Floor Tom", 32, Head::normal, false }, { 43, "Floor Tom", 33, Head::normal, false },    { 45, "Low Tom", 34, Head::normal, false },
        { 38, "Snare", 35, Head::normal, false },         { 37, "Side Stick", 35, Head::cross, false },    { 40, "Snare 2", 35, Head::diamond, false },
        { 39, "Clap", 35, Head::triangle, false },        { 47, "Low-Mid Tom", 36, Head::normal, false },  { 48, "High-Mid Tom", 37, Head::normal, false },
        { 50, "High Tom", 38, Head::normal, false },      { 51, "Ride", 38, Head::cross, false },          { 53, "Ride Bell", 38, Head::diamond, false },
        { 59, "Ride 2", 38, Head::circledCross, false },  { 42, "Closed Hi-Hat", 39, Head::cross, false }, { 46, "Open Hi-Hat", 39, Head::circledCross, false },
        { 56, "Cowbell", 39, Head::triangle, false },     { 54, "Tambourine", 40, Head::triangle, false }, { 49, "Crash", 40, Head::cross, false },
        { 57, "Crash 2", 41, Head::cross, false },        { 55, "Splash", 41, Head::diamond, false },      { 52, "China", 42, Head::cross, false } };
    return list;
}

DrumSign drumSign (int pitch)
{
    for (auto& s : drumSigns())
        if (s.pitch == pitch) return s;
    return { pitch, nullptr, 34, Head::diamond, false };
}

//== Tunings ===================================================================
const std::vector<Tuning>& tunings()
{
    static const std::vector<Tuning> list {
        { "Guitar: Standard E", { 40, 45, 50, 55, 59, 64 } },     { "Guitar: Drop D", { 38, 45, 50, 55, 59, 64 } },
        { "Guitar: Eb Standard", { 39, 44, 49, 54, 58, 63 } },    { "Guitar: D Standard", { 38, 43, 48, 53, 57, 62 } },
        { "Guitar: Drop C", { 36, 43, 48, 53, 57, 62 } },         { "Guitar: Drop B", { 35, 42, 47, 52, 56, 61 } },
        { "Guitar: Drop A", { 33, 40, 45, 50, 54, 59 } },         { "Guitar: DADGAD", { 38, 45, 50, 55, 57, 62 } },
        { "Guitar: Open G", { 38, 43, 50, 55, 59, 62 } },         { "Guitar: Open D", { 38, 45, 50, 54, 57, 62 } },
        { "7-String: Standard B", { 35, 40, 45, 50, 55, 59, 64 } }, { "7-String: Drop A", { 33, 40, 45, 50, 55, 59, 64 } },
        { "8-String: Standard F#", { 30, 35, 40, 45, 50, 55, 59, 64 } },
        { "Bass: Standard E", { 28, 33, 38, 43 }, true },         { "Bass: Drop D", { 26, 33, 38, 43 }, true },
        { "Bass: Drop C", { 24, 31, 36, 41 }, true },             { "Bass: 5-String B", { 23, 28, 33, 38, 43 }, true },
        { "Bass: 6-String B", { 23, 28, 33, 38, 43, 48 }, true },
        { "Ukulele", { 67, 60, 64, 69 } },                        { "Mandolin", { 55, 62, 69, 76 } },
        { "Banjo: Open G", { 67, 50, 55, 59, 62 } } };
    return list;
}

std::vector<int> parseTuning (const juce::String& text)
{
    std::vector<int> out;
    for (auto& t : juce::StringArray::fromTokens (text, " ,;-", {}))
    {
        if (t.isEmpty()) continue;
        int note = -1;
        if (t.containsOnly ("0123456789"))
            note = t.getIntValue();
        else if (const int letter = juce::String ("CDEFGAB").indexOfChar (juce::CharacterFunctions::toUpperCase (t[0])); letter >= 0)
        {
            int i = 1, alter = 0;
            if (t[1] == '#') { alter = 1; ++i; } else if (t[1] == 'b') { alter = -1; ++i; }
            const auto octave = t.substring (i);
            if (octave.isNotEmpty() && octave.containsOnly ("0123456789"))
                note = (octave.getIntValue() + 1) * 12 + kLetterPitch[letter] + alter;
        }
        if (note < 0 || note > 115) return {};
        out.push_back (note);
    }
    if (out.size() > 12) return {};
    return out;
}

juce::String tuningText (const std::vector<int>& strings)
{
    juce::StringArray names;
    for (int s : strings) names.add (juce::MidiMessage::getMidiNoteName (s, true, true, 4));
    return names.joinIntoString (" ");
}

//== Fingering =================================================================
std::vector<int> assignStrings (const std::vector<Note>& notes, const std::vector<int>& fixed, const std::vector<int>& open)
{
    std::vector<int> result (notes.size(), -1);
    if (open.empty()) return result;
    const int strings = (int) open.size();

    std::vector<int> order (notes.size());
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return notes[(size_t) a].start < notes[(size_t) b].start; });

    struct Shape { std::vector<int> strings; double cost = 0; double hand = 0; int from = -1; double total = 0; };
    struct Chord { std::vector<int> notes; std::vector<Shape> shapes; };
    std::vector<Chord> chords;
    for (int i : order)
    {
        if (chords.empty() || notes[(size_t) i].start - notes[(size_t) chords.back().notes.front()].start > 0.03) chords.push_back ({});
        chords.back().notes.push_back (i);
    }

    for (auto& c : chords)
    {
        // High notes first: they are what a listener follows.
        std::sort (c.notes.begin(), c.notes.end(), [&] (int a, int b) { return notes[(size_t) a].pitch > notes[(size_t) b].pitch; });
        std::vector<int> now (c.notes.size(), -1);
        int left = 40000;   // tries; big clusters of notes must not take forever
        std::function<void (size_t, unsigned, int, int, int, int)> choose = [&] (size_t k, unsigned used, int lowest, int highest, int missing, int openCount)
        {
            if (--left < 0) return;
            if (k == c.notes.size())
            {
                Shape s;
                s.strings = now;
                const bool pressed = lowest <= highest;
                const int span = pressed ? highest - lowest : 0;
                s.hand = pressed ? (double) lowest : -1.0;
                s.cost = missing * 1000.0 + (pressed ? lowest * 0.18 + juce::jmax (0, highest - 12) * 0.5 : 0.0)
                       + (span > 3 ? (span - 3) * (span > 4 ? 9.0 : 2.5) : span * 0.15) + (pressed && lowest > 5 ? openCount * 1.0 : 0.0);
                c.shapes.push_back (std::move (s));
                return;
            }
            const auto& n = notes[(size_t) c.notes[k]];
            const int wanted = fixed.empty() ? -1 : fixed[(size_t) c.notes[k]];
            bool any = false;
            for (int s = strings; --s >= 0;)
            {
                const int fret = n.pitch - open[(size_t) s];
                if ((used >> s) & 1 || fret < 0 || fret > (wanted == s ? 36 : kFrets) || (wanted >= 0 && wanted != s)) continue;
                any = true;
                now[k] = s;
                choose (k + 1, used | (1u << s), fret > 0 ? juce::jmin (lowest, fret) : lowest, fret > 0 ? juce::jmax (highest, fret) : highest, missing, openCount + (fret == 0));
            }
            now[k] = -1;
            if (! any) choose (k + 1, used, lowest, highest, missing + 1, openCount);
        };
        choose (0, 0u, 99, -1, 0, 0);
        std::stable_sort (c.shapes.begin(), c.shapes.end(), [] (auto& a, auto& b) { return a.cost < b.cost; });
        if (c.shapes.size() > 24) c.shapes.resize (24);
        if (c.shapes.empty()) c.shapes.push_back ({ std::vector<int> (c.notes.size(), -1) });
    }

    // The cheapest way through all chords, moving the hand as little as possible.
    for (size_t i = 0; i < chords.size(); ++i)
    {
        auto& c = chords[i];
        for (auto& s : c.shapes)
        {
            s.total = s.cost;
            if (i == 0) { s.from = -1; continue; }
            const auto& before = chords[i - 1];
            const double gap = notes[(size_t) c.notes[0]].start - notes[(size_t) before.notes[0]].start;
            double best = 1.0e12;
            for (int p = 0; p < (int) before.shapes.size(); ++p)
            {
                const auto& q = before.shapes[(size_t) p];
                double move = q.hand >= 0 && s.hand >= 0 ? std::abs (q.hand - s.hand) : 0.0;
                move = (move <= 2 ? move * 0.35 : 0.7 + (move - 2) * 1.1) / (gap > 2.0 ? 2.5 : 1.0);
                for (size_t a = 0; a < c.notes.size(); ++a)   // a string that still rings
                    for (size_t b = 0; b < before.notes.size(); ++b)
                        if (s.strings[a] >= 0 && s.strings[a] == q.strings[b])
                        {
                            const auto& old = notes[(size_t) before.notes[b]];
                            if (old.start + old.length > notes[(size_t) c.notes[a]].start + 0.15) move += 1.2;
                        }
                if (const double t = q.total + move; t < best) { best = t; s.from = p; }
            }
            s.total += best;
        }
        // An open string says nothing about where the hand is.
        if (i > 0)
            for (auto& s : c.shapes)
                if (s.hand < 0 && s.from >= 0) s.hand = chords[i - 1].shapes[(size_t) s.from].hand;
    }
    if (chords.empty()) return result;
    int at = 0;
    for (int k = 1; k < (int) chords.back().shapes.size(); ++k)
        if (chords.back().shapes[(size_t) k].total < chords.back().shapes[(size_t) at].total) at = k;
    for (size_t i = chords.size(); i-- > 0;)
    {
        const auto& s = chords[i].shapes[(size_t) at];
        for (size_t k = 0; k < chords[i].notes.size(); ++k) result[(size_t) chords[i].notes[k]] = s.strings[k];
        at = juce::jmax (0, s.from);
    }
    return result;
}
}
