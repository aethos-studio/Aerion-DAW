#include "Form.h"
#include "../UndoStep.h"

namespace Aerion::Score
{
namespace te = tracktion;

//== The form ==================================================================
std::vector<int> Form::order() const
{
    std::vector<int> out;
    const int n = (int) bars.size();
    int start = 0, pass = 1, ending = 0, toCoda = -1;
    bool stopAtFine = false;
    std::array<bool, 14> done {};
    auto valid = [&] (int b) { return juce::isPositiveAndBelow (b, n); };

    for (int i = 0; i < n && out.size() < 20000;)
    {
        const auto& b = bars[(size_t) i];
        if (b.opens && i != start) { start = i; pass = 1; ending = 0; }
        if (b.endings != 0) ending = b.endings;
        if (ending != 0 && ((ending >> juce::jmin (pass - 1, 30)) & 1) == 0)   // another time's ending
        {
            if (b.repeats > 0) ending = 0;
            ++i;
            continue;
        }
        out.push_back (i);

        if (b.repeats > 0)
        {
            bool again = pass <= b.repeats;
            for (int k = i + 1; ending != 0 && k < n && ! again && ! bars[(size_t) k].opens; ++k)
                again = ((bars[(size_t) k].endings >> juce::jmin (pass, 30)) & 1) != 0;
            ending = 0;
            if (again) { ++pass; i = start; continue; }
            start = i + 1;
            pass = 1;
        }

        if (stopAtFine && i == signs[fine]) break;
        if (toCoda >= 0 && i == jumps[toCoda == 0 ? 12u : 13u] && valid (signs[(size_t) toCoda]))
        {
            i = start = signs[(size_t) toCoda];
            toCoda = -1; pass = 1; ending = 0;
            continue;
        }
        bool jumped = false;
        for (size_t j = 0; j < 12 && ! jumped; ++j)
        {
            if (jumps[j] != i || done[j]) continue;
            const int to = j < 4 ? 0 : signs[j < 8 ? (size_t) segno : (size_t) segnoSegno];
            if (! valid (to)) continue;
            done[j] = jumped = true;
            toCoda = j % 4 == 1 ? 0 : j % 4 == 2 ? 1 : -1;
            stopAtFine = j % 4 == 3;
            i = start = to;
            pass = 1; ending = 0;
        }
        if (! jumped) ++i;
    }
    return out;
}

bool Form::isPlain() const
{
    const auto o = order();
    if (o.size() != bars.size()) return false;
    for (size_t i = 0; i < o.size(); ++i) if (o[i] != (int) i) return false;
    return true;
}

const char* Form::jumpName (int j)
{
    static constexpr const char* names[] { "Da Capo", "Da Capo al Coda", "Da Capo al Double Coda", "Da Capo al Fine",
                                           "Dal Segno", "Dal Segno al Coda", "Dal Segno al Double Coda", "Dal Segno al Fine",
                                           "Dal Segno Segno", "Dal Segno Segno al Coda", "Dal Segno Segno al Double Coda", "Dal Segno Segno al Fine",
                                           "To Coda", "To Double Coda" };
    return juce::isPositiveAndBelow (j, 14) ? names[j] : "";
}

juce::String Form::toText() const             // "0 | 4/4 4/4( 4/4)1e1 | -1 -1 .. | -1 .."
{
    juce::StringArray b, s, j;
    for (auto& x : bars)
        b.add (juce::String (x.numerator) + "/" + juce::String (x.denominator) + (x.opens ? "(" : "")
               + (x.repeats > 0 ? ")" + juce::String (x.repeats) : juce::String()) + (x.endings != 0 ? "e" + juce::String (x.endings) : juce::String()));
    for (int x : signs) s.add (juce::String (x));
    for (int x : jumps) j.add (juce::String (x));
    return juce::String (start, 6) + "|" + b.joinIntoString (" ") + "|" + s.joinIntoString (" ") + "|" + j.joinIntoString (" ");
}

std::optional<Form> Form::fromText (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, "|", {});
    if (parts.size() != 4) return {};
    Form f;
    f.start = juce::jmax (0.0, parts[0].getDoubleValue());
    for (auto& t : juce::StringArray::fromTokens (parts[1], " ", {}))
    {
        FormBar b;
        b.numerator = t.getIntValue();
        b.denominator = t.fromFirstOccurrenceOf ("/", false, false).getIntValue();
        b.opens = t.containsChar ('(');
        b.repeats = juce::jlimit (0, 98, t.fromFirstOccurrenceOf (")", false, false).getIntValue());
        b.endings = t.fromFirstOccurrenceOf ("e", false, false).getIntValue() & 0xffff;
        if (b.numerator < 1 || b.numerator > 64 || b.denominator < 1 || b.denominator > 64 || f.bars.size() >= 20000) return {};
        f.bars.push_back (b);
    }
    const int n = (int) f.bars.size();
    auto read = [n] (const juce::String& list, auto& into)
    {
        const auto numbers = juce::StringArray::fromTokens (list, " ", {});
        for (size_t i = 0; i < into.size() && (int) i < numbers.size(); ++i)
            if (const int v = numbers[(int) i].getIntValue(); v >= 0 && v < n) into[i] = v;
    };
    read (parts[2], f.signs);
    read (parts[3], f.jumps);
    if (f.bars.empty()) return {};
    return f;
}

std::optional<Form> Form::of (te::Edit& edit)
{
    auto f = fromText (edit.state[IDs::scoreForm].toString());
    if (! f) return {};
    const BeatMap map (edit);
    Ticks at = map.toTicks (f->start);
    const auto order = f->order();
    if (order.empty()) return {};
    // The Timeline may have been changed since: every bar must still be where the form has it.
    Ticks end = at;
    for (int i : order) end += kQuarter * 4 * f->bars[(size_t) i].numerator / f->bars[(size_t) i].denominator;
    const auto bars = map.bars (at, end);
    if (bars.size() < order.size() || bars.front().start != at) return {};
    for (size_t i = 0; i < order.size(); ++i)
        if (const auto& b = f->bars[(size_t) order[i]]; bars[i].numerator != b.numerator || bars[i].denominator != b.denominator || bars[i].length != kQuarter * 4 * b.numerator / b.denominator)
            return {};
    return f;
}

void Form::store (te::Edit& edit) const
{
    auto* um = &edit.getUndoManager();
    if (isPlain() && std::all_of (signs.begin(), signs.end(), [] (int s) { return s < 0; }) && std::all_of (jumps.begin(), jumps.end(), [] (int s) { return s < 0; }))
        edit.state.removeProperty (IDs::scoreForm, um);
    else
        edit.state.setProperty (IDs::scoreForm, toText(), um);
}

Form Form::plain (te::Edit& edit, double endBeat)
{
    const BeatMap map (edit);
    Form f;
    for (auto& b : map.bars (0, juce::jmax ((Ticks) 1, map.toTicks (endBeat) - 8))) f.bars.push_back ({ b.numerator, b.denominator, false, 0, 0 });
    return f;
}

void Form::insertBar (int index, const FormBar& b)
{
    bars.insert (bars.begin() + index, b);
    for (auto& s : signs) if (s >= index) ++s;
    for (auto& j : jumps) if (j >= index) ++j;
}

//== Folded time ===============================================================
SongMap::SongMap (te::Edit& edit, bool fold) : map (edit)
{
    form = Form::of (edit);
    if (! form || ! fold || form->isPlain()) return;

    const auto order = form->order();
    timeEnd = map.toTicks (form->start);
    std::vector<int> passes (form->bars.size(), 0);
    for (int i : order)
    {
        const auto& b = form->bars[(size_t) i];
        Played p;
        p.at = timeEnd; p.length = kQuarter * 4 * b.numerator / b.denominator;
        p.beat = map.toBeat (p.at); p.end = map.toBeat (p.at + p.length);
        p.bar = i; p.pass = passes[(size_t) i]++;
        timeEnd += p.length;
        played.push_back (p);
    }
    beatEnd = played.back().end;
    writtenEnd = played.front().at;
    std::vector<Ticks> places (form->bars.size(), 0);
    for (size_t i = 0; i < form->bars.size(); ++i)      // a bar that is never played has no place
        for (size_t k = 0; k < played.size(); ++k)
            if (played[k].bar == (int) i)
            {
                places[i] = writtenEnd;
                Bar b;
                b.start = writtenEnd; b.length = played[k].length;
                b.numerator = form->bars[i].numerator; b.denominator = form->bars[i].denominator;
                writtenBars.push_back (b);
                writtenEnd += played[k].length;
                firsts.push_back ((int) k);
                break;
            }
    for (auto& p : played) p.written = places[(size_t) p.bar];
}

const SongMap::Played* SongMap::playedAt (double beat) const
{
    if (played.empty() || beat < played.front().beat - 1.0e-6 || beat >= beatEnd - 1.0e-6) return nullptr;
    auto it = std::upper_bound (played.begin(), played.end(), beat + 1.0e-6, [] (double b, auto& p) { return b < p.beat; });
    return &*(it - 1);
}

const SongMap::Played* SongMap::firstOf (Ticks t) const
{
    if (played.empty() || t < writtenBars.front().start || t >= writtenEnd) return nullptr;
    auto it = std::upper_bound (writtenBars.begin(), writtenBars.end(), t, [] (Ticks x, auto& b) { return x < b.start; });
    return &played[(size_t) firsts[(size_t) (it - 1 - writtenBars.begin())]];
}

double SongMap::toTicksExact (double beat) const
{
    const double t = map.toTicksExact (beat);
    if (! isFolded()) return t;
    if (const auto* p = playedAt (beat)) return (double) p->written + t - (double) p->at;
    return beat >= beatEnd - 1.0e-6 ? t - (double) (timeEnd - writtenEnd) : t;
}

double SongMap::toBeat (Ticks t) const
{
    if (! isFolded()) return map.toBeat (t);
    if (const auto* p = firstOf (t)) return map.toBeat (p->at + t - p->written);
    return map.toBeat (t >= writtenEnd ? t + timeEnd - writtenEnd : t);
}

double SongMap::beatsFor (Ticks from, Ticks length) const
{
    const double start = toBeat (from);
    return map.toBeat (map.toTicks (start) + length) - start;
}

double SongMap::endOf (double startBeat, double endBeat) const
{
    const double start = toTicksExact (startBeat), length = map.toTicksExact (endBeat) - map.toTicksExact (startBeat);
    const auto* p = playedAt (startBeat);
    if (p == nullptr) return start + length;
    const auto* last = p;
    while (last->end < endBeat - 1.0e-6 && last != &played.back() && (last + 1)->written == last->written + last->length) ++last;
    if (last == &played.back() && last->written + last->length == writtenEnd) return start + length;   // into the bars behind the form
    return juce::jmin (start + length, (double) (last->written + last->length));
}

int SongMap::passAt (double beat) const
{
    const auto* p = playedAt (beat);
    return p != nullptr ? p->pass : 0;
}

std::vector<double> SongMap::timesOf (const Bar& bar) const
{
    std::vector<double> out;
    for (auto& p : played) if (p.written == bar.start) out.push_back (p.beat);
    if (out.empty()) out.push_back (toBeat (bar.start));
    return out;
}

int SongMap::formBarAt (Ticks t) const
{
    if (const auto* p = firstOf (t)) return p->bar;
    if (isFolded() || ! form) return -1;
    if (! form->isPlain()) return -1;                   // shown unfolded: no signs
    Ticks at = map.toTicks (form->start);
    for (size_t i = 0; i < form->bars.size(); ++i)
    {
        at += kQuarter * 4 * form->bars[i].numerator / form->bars[i].denominator;
        if (t < at) return (int) i;
    }
    return -1;
}

std::vector<Bar> SongMap::bars (Ticks from, Ticks to, int* firstNumber) const
{
    if (! isFolded()) return map.bars (from, to, firstNumber);
    std::vector<Bar> all;
    if (writtenBars.front().start > 0) all = map.bars (0, writtenBars.front().start);
    all.insert (all.end(), writtenBars.begin(), writtenBars.end());
    const Ticks shift = timeEnd - writtenEnd;
    if (to > writtenEnd)
        for (auto b : map.bars (timeEnd, to + shift)) { b.start -= shift; all.push_back (b); }

    std::vector<Bar> out;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].end() <= from && i + 1 < all.size()) continue;
        if (all[i].start >= to && ! out.empty()) break;
        if (out.empty() && firstNumber != nullptr) *firstNumber = (int) i + 1;
        out.push_back (all[i]);
    }
    return out;
}

//== Triplet feel ==============================================================
std::vector<Feel> feelsOf (te::Edit& edit)
{
    std::vector<Feel> out;
    for (auto& t : juce::StringArray::fromTokens (edit.state[IDs::scoreFeel].toString(), " ", {}))
        if (const int kind = t.fromFirstOccurrenceOf (":", false, false).getIntValue(); t.containsChar (':') && (kind == 0 || kind == 8 || kind == 16))
            out.push_back ({ juce::jmax (0.0, t.getDoubleValue()), kind });
    std::stable_sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
    return out;
}

void storeFeels (te::Edit& edit, std::vector<Feel> feels)
{
    std::stable_sort (feels.begin(), feels.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
    juce::StringArray text;
    int now = 0;
    for (size_t i = 0; i < feels.size(); ++i)
    {
        if (i + 1 < feels.size() && std::abs (feels[i + 1].beat - feels[i].beat) < 1.0e-6) continue;   // the later word counts
        if (feels[i].kind == now) continue;
        now = feels[i].kind;
        text.add (juce::String (feels[i].beat, 6) + ":" + juce::String (now));
    }
    auto* um = &edit.getUndoManager();
    if (text.isEmpty()) edit.state.removeProperty (IDs::scoreFeel, um);
    else                edit.state.setProperty (IDs::scoreFeel, text.joinIntoString (" "), um);
}

int feelAt (const std::vector<Feel>& feels, double beat)
{
    int kind = 0;
    for (auto& f : feels) if (f.beat <= beat + 1.0e-6) kind = f.kind;
    return kind;
}

static double swingExact (double t, int kind)
{
    if (kind != 8 && kind != 16) return t;
    const double pair = kind == 8 ? (double) kQuarter : (double) kQuarter / 2.0, whole = std::floor (t / pair) * pair, in = (t - whole) / pair;
    return whole + pair * (in < 0.5 ? in * 4.0 / 3.0 : 2.0 / 3.0 + (in - 0.5) * 2.0 / 3.0);
}
Ticks swing (Ticks t, int kind)   { return (Ticks) std::llround (swingExact ((double) t, kind)); }

void swingSequence (juce::MidiMessageSequence& sequence, te::MidiClip& clip, bool inBeats)
{
    const auto feels = feelsOf (clip.edit);
    if (feels.empty()) return;
    auto& ts = clip.edit.tempoSequence;
    const BeatMap map (clip.edit);
    const double start = clip.getPosition().getStart().inSeconds(), origin = clip.getContentStartBeat().inBeats();
    for (auto* e : sequence)
    {
        const double at = e->message.getTimeStamp();
        const double beat = inBeats ? origin + at : ts.toBeats (te::TimePosition::fromSeconds (start + at)).inBeats();
        const int kind = feelAt (feels, beat);
        if (kind == 0 || beat < 0.0) continue;
        // Counted from the time signature's own start, which every bar line shares.
        const double t = map.toTicksExact (beat);
        const auto bar = map.bars ((Ticks) t, (Ticks) t + 1).front();
        const double ticks = (double) bar.start + swingExact (t - (double) bar.start, kind);
        const auto whole = (Ticks) std::floor (ticks);
        const double played = map.toBeat (whole) + (ticks - (double) whole) * (map.toBeat (whole + 1) - map.toBeat (whole));
        e->message.setTimeStamp (juce::jmax (0.0, inBeats ? played - origin : ts.toTime (te::BeatPosition::fromBeats (played)).inSeconds() - start));
    }
    sequence.updateMatchedPairs();
}

//== Writing repeats out =======================================================
namespace
{
    struct Range { double from, to; };

    /** The song's beats after the change: [0, at) stays, then the copies, then everything from `resume` on. */
    struct Plan
    {
        double at = 0.0, resume = 0.0, added = 0.0;
        std::vector<Range> copies;

        double shift() const                 { return added - (resume - at); }
        static constexpr double kNear = 1.0e-4;
        bool stays (double b) const          { return b < at - kNear; }
        bool moves (double b) const          { return b >= resume - kNear; }

        /** Events that hold until the next one: tempos, keys, time signatures, feels. */
        template <typename Event>
        std::vector<Event> apply (const std::vector<Event>& old, bool holds) const
        {
            std::vector<Event> out;
            auto add = [&] (Event e, double beat) { e.beat = beat; out.push_back (std::move (e)); };
            auto stretch = [&] (double from, double to, double target)
            {
                if (holds)
                {
                    const Event* before = nullptr;
                    for (auto& e : old) if (e.beat <= from + kNear) before = &e;
                    if (before != nullptr) add (*before, target);
                }
                for (auto& e : old)
                    if (e.beat > from + (holds ? kNear : -kNear) && e.beat < to - kNear) add (e, target + e.beat - from);
            };
            for (auto& e : old) if (stays (e.beat)) out.push_back (e);
            double target = at;
            for (auto& c : copies) { stretch (c.from, c.to, target); target += c.to - c.from; }
            stretch (resume, 1.0e12, target);
            return out;
        }
    };

    /** Each time only what changes. */
    template <typename Event, typename Same>
    std::vector<Event> tidied (std::vector<Event> events, Same&& same)
    {
        std::vector<Event> out;
        for (auto& e : events)
        {
            if (! out.empty() && std::abs (out.back().beat - e.beat) < Plan::kNear) out.pop_back();
            if (out.empty() || ! same (out.back(), e)) out.push_back (e);
        }
        return out;
    }

    juce::String rewrite (AudioEngineManager& engine, const Plan& plan)
    {
        auto& edit = engine.getEdit();
        auto& ts = edit.tempoSequence;
        auto* um = &edit.getUndoManager();
        auto beatOf = [&] (te::TimePosition t) { return ts.toBeats (t).inBeats(); };
        auto timeOf = [&] (double beat) { return ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))); };
        const double kNear = Plan::kNear;

        // What this cannot do is said before anything changes.
        auto touches = [&] (double from, double to)
        {
            if (to > plan.at + kNear) return true;
            for (auto& c : plan.copies) if (from < c.to - kNear && to > c.from + kNear) return true;
            return false;
        };
        for (auto* track : te::getAudioTracks (edit))
        {
            for (auto* c : track->getClips())
            {
                const double from = beatOf (c->getPosition().getStart()), to = beatOf (c->getPosition().getEnd());
                if (! touches (from, to)) continue;
                if (track->isFrozen (te::Track::anyFreeze) || (bool) track->state.getProperty (IDs::frozen, false))
                    return "The track \"" + track->getName() + "\" is frozen. Unfreeze it first.";
                auto* midi = dynamic_cast<te::MidiClip*> (c);
                if (midi == nullptr)
                    return "Repeats can only be changed where all tracks play MIDI clips. \"" + track->getName() + "\" has audio there.";
                if (midi->isLooping())
                    return "The clip \"" + c->getName() + "\" on \"" + track->getName() + "\" loops. Repeats can only be changed around clips that do not loop.";
            }
        }

        //== What there is, in beats
        struct NoteCopy { juce::ValueTree state; double beat; double length; };
        struct ClipPlan { te::Clip::Ptr clip; double start, end, offset; bool gone = false; std::vector<NoteCopy> add; std::vector<te::MidiNote*> remove; std::vector<std::pair<te::MidiNote*, double>> move; };
        struct NewClip { te::AudioTrack* track; std::vector<NoteCopy> notes; juce::String name; };
        std::vector<ClipPlan> clips;
        std::vector<NewClip> fresh;
        for (auto* track : te::getAudioTracks (edit))
        {
            std::vector<NoteCopy> copies;
            double target = plan.at;
            juce::String name = track->getName();
            for (auto& range : plan.copies)
            {
                for (auto* c : track->getClips())
                    if (auto* midi = dynamic_cast<te::MidiClip*> (c))
                    {
                        const double origin = midi->getContentStartBeat().inBeats(), from = juce::jmax (range.from, beatOf (c->getPosition().getStart())), to = juce::jmin (range.to, beatOf (c->getPosition().getEnd()));
                        for (auto* n : midi->getSequence().getNotes())
                            if (const double b = origin + n->getStartBeat().inBeats(); b >= from - kNear && b < to - kNear)
                            {
                                copies.push_back ({ n->state.createCopy(), target + b - range.from, juce::jmin (n->getLengthBeats().inBeats(), range.to - b) });
                                name = c->getName();
                            }
                    }
                target += range.to - range.from;
            }
            size_t host = std::numeric_limits<size_t>::max();
            for (auto* c : track->getClips())
            {
                auto* midi = dynamic_cast<te::MidiClip*> (c);
                if (midi == nullptr) continue;
                ClipPlan p { c, beatOf (c->getPosition().getStart()), beatOf (c->getPosition().getEnd()), 0.0, false, {}, {}, {} };
                const double origin = midi->getContentStartBeat().inBeats(), oldStart = p.start, oldEnd = p.end;
                if (oldEnd < plan.at - kNear || (oldEnd <= plan.at + kNear && plan.added < kNear)) continue;
                p.offset = oldStart - origin;
                const bool holds = oldStart < plan.at - kNear;                 // it reaches the place: the copies go into it
                if (plan.moves (oldStart)) p.start += plan.shift();
                else if (! holds) p.start = plan.at + plan.added;
                p.end = oldEnd > plan.resume - kNear ? oldEnd + plan.shift() : plan.at;
                if (holds && oldEnd <= plan.resume + kNear) p.end = plan.at + plan.added;
                if (p.end <= p.start + kNear) { p.gone = true; clips.push_back (std::move (p)); continue; }
                double newOrigin = p.start - p.offset;
                if (! holds && ! plan.moves (oldStart)) { p.offset = 0.0; newOrigin = p.start; }
                for (auto* n : midi->getSequence().getNotes())
                {
                    const double b = origin + n->getStartBeat().inBeats();
                    if (plan.stays (b)) continue;
                    if (! plan.moves (b)) { p.remove.push_back (n); continue; }
                    if (const double to = b + plan.shift() - newOrigin; std::abs (to - n->getStartBeat().inBeats()) > kNear) p.move.push_back ({ n, to });
                }
                if (holds) host = clips.size();
                clips.push_back (std::move (p));
            }
            if (host != std::numeric_limits<size_t>::max()) clips[host].add = std::move (copies);
            else if (! copies.empty()) fresh.push_back ({ track, std::move (copies), name });
        }

        struct Marker { double beat; double length; juce::ValueTree state; te::Clip::Ptr clip; };
        std::vector<Marker> markers;
        if (auto* mt = edit.getMarkerTrack())
            for (auto* c : mt->getClips())
            {
                const double from = beatOf (c->getPosition().getStart());
                markers.push_back ({ from, beatOf (c->getPosition().getEnd()) - from, c->state.createCopy(), c });
            }

        struct Tempo { double beat, bpm; bool gradual; };
        struct Meter { double beat; int numerator, denominator; };
        std::vector<Tempo> tempos;
        std::vector<Meter> meters;
        for (int i = 0; i < engine.getNumTempos(); ++i) tempos.push_back ({ engine.getTempoStartBeat (i), engine.getTempoBpm (i), engine.isTempoGradual (i) });
        for (auto* s : ts.getTimeSigs()) meters.push_back ({ meters.empty() ? 0.0 : s->getStartBeat().inBeats(), s->numerator.get(), s->denominator.get() });
        const auto keys = engine.getKeyChanges();
        const auto feels = feelsOf (edit);

        struct Point { double beat; float value, curve; };
        struct Curve { te::AutomationCurve* curve; std::vector<Point> points; };
        std::vector<Curve> curves;
        for (auto* track : te::getAllTracks (edit))
            for (auto* plugin : track->pluginList)
                for (int i = 0; i < plugin->getNumAutomatableParameters(); ++i)
                    if (auto param = plugin->getAutomatableParameter (i))
                    {
                        auto& curve = param->getCurve();
                        if (curve.getNumPoints() == 0) continue;
                        Curve c { &curve, {} };
                        for (int k = 0; k < curve.getNumPoints(); ++k) c.points.push_back ({ beatOf (curve.getPointTime (k)), curve.getPointValue (k), curve.getPointCurve (k) });
                        // Each copied stretch starts and ends with the value it has there.
                        std::vector<Point> now;
                        auto valueAt = [&] (double beat) { return curve.getValueAt (timeOf (beat)); };
                        for (auto& q : c.points) if (plan.stays (q.beat)) now.push_back (q);
                        if (! plan.copies.empty() && c.points.back().beat > plan.copies.front().from) now.push_back ({ plan.at, valueAt (plan.at - kNear), 0.0f });
                        double target = plan.at;
                        for (auto& r : plan.copies)
                        {
                            if (c.points.size() > 1) now.push_back ({ target, valueAt (r.from), 0.0f });
                            for (auto& q : c.points) if (q.beat > r.from + kNear && q.beat < r.to - kNear) now.push_back ({ target + q.beat - r.from, q.value, q.curve });
                            target += r.to - r.from;
                            if (c.points.size() > 1) now.push_back ({ target, valueAt (r.to - kNear), 0.0f });
                        }
                        if (c.points.size() > 1) now.push_back ({ target, valueAt (plan.resume), 0.0f });
                        for (auto& q : c.points) if (q.beat > plan.resume + kNear) now.push_back ({ q.beat + plan.shift(), q.value, q.curve });
                        if (c.points.size() == 1) now = c.points;
                        c.points = std::move (now);
                        curves.push_back (std::move (c));
                    }

        //== The change itself: tempo and bars first, because clips lie in seconds
        const auto newMeters = tidied (plan.apply (meters, true), [] (auto& a, auto& b) { return a.numerator == b.numerator && a.denominator == b.denominator; });
        const auto newTempos = tidied (plan.apply (tempos, true), [] (auto& a, auto& b) { return a.bpm == b.bpm && ! b.gradual; });
        const auto newKeys = tidied (plan.apply (keys, true), [] (auto& a, auto& b) { return a.key == b.key; });
        if (meters.size() > 1 || newMeters.size() > 1)
        {
            for (int i = engine.getNumTimeSigs(); --i > 0;) engine.removeTimeSigAtIndex (i);
            for (auto& m : newMeters) engine.setTimeSigAtBeat (m.beat, m.numerator, m.denominator);
        }
        if (tempos.size() > 1 || newTempos.size() > 1)
        {
            for (int i = engine.getNumTempos(); --i > 0;) engine.removeTempoAtIndex (i);
            for (auto& t : newTempos) engine.setTempoChange (t.beat, t.bpm, t.gradual);
        }
        if (keys.size() > 1 || newKeys.size() > 1)
        {
            for (int i = (int) engine.getKeyChanges().size(); --i > 0;) engine.removeKeyChange (i);
            for (auto& k : newKeys) engine.addKeyChange (k.beat, k.key);
        }
        if (! feels.empty()) storeFeels (edit, plan.apply (feels, true));

        auto write = [&] (te::MidiClip& clip, const std::vector<NoteCopy>& notes)
        {
            const double origin = clip.getContentStartBeat().inBeats();
            for (auto& n : notes)
            {
                const te::MidiNote old (n.state);
                auto* added = clip.getSequence().addNote (old.getNoteNumber(), te::BeatPosition::fromBeats (juce::jmax (0.0, n.beat - origin)), te::BeatDuration::fromBeats (n.length), old.getVelocity(), old.getColour(), um);
                if (added == nullptr) continue;
                for (auto& id : { IDs::scoreString, IDs::scoreVoice, IDs::scoreDead, IDs::scoreTechnique, IDs::scoreLyric })
                    if (n.state.hasProperty (id)) added->state.setProperty (id, n.state[id], um);
            }
        };
        for (auto& p : clips)
        {
            auto* midi = dynamic_cast<te::MidiClip*> (p.clip.get());
            if (p.gone) { p.clip->removeFromParent(); continue; }
            const auto start = timeOf (p.start);
            p.clip->setPosition ({ { start, timeOf (p.end) }, start - timeOf (p.start - p.offset) });
            auto& seq = midi->getSequence();
            for (auto* n : p.remove) seq.removeNote (*n, um);
            for (auto& [n, to] : p.move) n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, to)), n->getLengthBeats(), um);
            // A note must not ring into bars that now come in between.
            const double origin = midi->getContentStartBeat().inBeats();
            for (auto* n : seq.getNotes())
                if (const double b = origin + n->getStartBeat().inBeats(); plan.stays (b) && b + n->getLengthBeats().inBeats() > plan.at + kNear)
                    n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (plan.at - b), um);
            write (*midi, p.add);
        }
        for (auto& f : fresh)
            if (auto clip = f.track->insertMIDIClip (f.name, { timeOf (plan.at), timeOf (plan.at + plan.added) }, nullptr))
                write (*clip, f.notes);

        if (auto* mt = edit.getMarkerTrack())
        {
            auto place = [&] (te::Clip& c, double beat, double length) { c.setPosition ({ { timeOf (beat), timeOf (beat + length) }, {} }); };
            for (auto& m : markers)
            {
                double target = plan.at;
                for (auto& r : plan.copies)
                {
                    if (m.beat >= r.from - kNear && m.beat < r.to - kNear)
                        if (auto* copy = mt->insertNewClip (te::TrackItem::Type::marker, m.state[te::IDs::name].toString(), { timeOf (target + m.beat - r.from), timeOf (target + m.beat - r.from + m.length) }, nullptr))
                            for (auto& id : { IDs::chordMarker, IDs::scoreShape })
                                if (m.state.hasProperty (id)) copy->state.setProperty (id, m.state[id], um);
                    target += r.to - r.from;
                }
                if (plan.moves (m.beat))       place (*m.clip, m.beat + plan.shift(), m.length);
                else if (! plan.stays (m.beat)) m.clip->removeFromParent();
                else if (m.beat + m.length > plan.at + kNear && plan.shift() != 0.0) place (*m.clip, m.beat, plan.at - m.beat);
                else place (*m.clip, m.beat, m.length);
            }
        }
        for (auto& c : curves)
        {
            c.curve->clear();
            for (auto& q : c.points) c.curve->addPoint (timeOf (q.beat), q.value, q.curve);
        }
        return {};
    }
}

juce::String applyForm (AudioEngineManager& engine, const Form& from, const Form& to, const std::vector<int>& sources)
{
    auto& edit = engine.getEdit();
    const auto was = from.order(), now = to.order();
    if (now.size() >= 20000 || sources.size() != to.bars.size()) return "This would make the song too long.";
    std::set<int> heard;
    for (int i : now) heard.insert (sources[(size_t) i]);
    for (int i : was)
        if (heard.count (i) == 0) return "Bar " + juce::String (i + 1) + " would never be played again, so nothing was changed.";

    // The bars in the Timeline.
    const BeatMap map (edit);
    std::vector<Range> bars;
    Ticks at = map.toTicks (from.start);
    for (int i : was)
    {
        const Ticks length = kQuarter * 4 * from.bars[(size_t) i].numerator / from.bars[(size_t) i].denominator;
        bars.push_back ({ map.toBeat (at), map.toBeat (at + length) });
        at += length;
    }
    // Where the two differ.
    size_t head = 0, tail = 0;
    while (head < was.size() && head < now.size() && sources[(size_t) now[head]] == was[head]) ++head;
    while (tail < was.size() - head && tail < now.size() - head && sources[(size_t) now[now.size() - 1 - tail]] == was[was.size() - 1 - tail]) ++tail;
    if (head < was.size() || head < now.size())
    {
        Plan plan;
        plan.at = head < bars.size() ? bars[head].from : bars.back().to;
        plan.resume = tail > 0 ? bars[bars.size() - tail].from : bars.back().to;
        for (size_t k = head; k + tail < now.size(); ++k)
        {
            const auto first = (size_t) (std::find (was.begin(), was.end(), sources[(size_t) now[k]]) - was.begin());
            plan.added += bars[first].to - bars[first].from;
            if (! plan.copies.empty() && std::abs (plan.copies.back().to - bars[first].from) < Plan::kNear) plan.copies.back().to = bars[first].to;
            else plan.copies.push_back (bars[first]);
        }
        if (const auto problem = rewrite (engine, plan); problem.isNotEmpty()) return problem;
    }
    to.store (edit);
    engine.notifyEditContentChanged();
    return {};
}

//== Lyrics ====================================================================
juce::StringArray syllables (const juce::String& text)
{
    juce::StringArray out;
    juce::String now;
    bool comment = false;
    auto flush = [&] { if (now.isNotEmpty()) out.add (now == "_" ? juce::String() : now); now.clear(); };
    for (auto t = text.getCharPointer(); ! t.isEmpty();)
    {
        const auto c = t.getAndAdvance();
        if (comment)       { comment = c != ']'; continue; }
        if (c == '[')      { comment = true; continue; }
        if (juce::CharacterFunctions::isWhitespace (c)) { flush(); continue; }
        if (c == '-')
        {
            if (now.isEmpty()) out.add ({}); else { now << "-"; flush(); }
            continue;
        }
        if (c == '+')
        {
            if (now.isEmpty() && (t.isEmpty() || juce::CharacterFunctions::isWhitespace (*t))) out.add ({});
            else now << " ";
            continue;
        }
        now << juce::String::charToString (c);
    }
    flush();
    return out;
}
}
