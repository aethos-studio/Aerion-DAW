#include "Technique.h"
#include "Touch.h"
#include <map>

namespace Aerion::Score
{
bool Technique::operator== (const Technique& o) const
{
    return palmMute == o.palmMute && letRing == o.letRing && ghost == o.ghost && staccato == o.staccato && fadeIn == o.fadeIn && hammer == o.hammer
        && accent == o.accent && vibrato == o.vibrato && tremolo == o.tremolo && stroke == o.stroke && pick == o.pick && hand == o.hand
        && harmonic == o.harmonic && harmonicLift == o.harmonicLift && slideTo == o.slideTo && slideOut == o.slideOut && slideIn == o.slideIn
        && grace == o.grace && trill == o.trill && bend == o.bend && whammy == o.whammy;
}

//== As text ===================================================================
static juce::String curveText (const Curve& c)
{
    juce::StringArray out;
    for (auto& p : c) out.add (juce::String (p.at) + "/" + juce::String (juce::roundToInt (p.semitones * 100.0f)));
    return out.joinIntoString (",");
}

static Curve curveFrom (const juce::String& text)
{
    Curve c;
    for (auto& t : juce::StringArray::fromTokens (text, ",", {}))
        if (t.containsChar ('/') && c.size() < 64)
            c.push_back ({ juce::jlimit (0, 60, t.upToFirstOccurrenceOf ("/", false, false).getIntValue()),
                           (float) juce::jlimit (-2400, 2400, t.fromFirstOccurrenceOf ("/", false, false).getIntValue()) * 0.01f });
    std::stable_sort (c.begin(), c.end(), [] (auto& a, auto& b) { return a.at < b.at; });
    return c;
}

juce::String Technique::toText() const
{
    juce::StringArray t;
    auto flag = [&] (bool on, const char* name) { if (on) t.add (name); };
    auto number = [&] (int n, const char* name) { if (n != 0) t.add (juce::String (name) + ":" + juce::String (n)); };
    flag (palmMute, "pm"); flag (letRing, "lr"); flag (ghost, "gh"); flag (staccato, "st"); flag (fadeIn, "fade"); flag (hammer, "h");
    number (accent, "ac"); number (vibrato, "vib"); number (tremolo, "tp"); number (stroke, "str"); number (pick, "pk");
    number ((int) hand, "hand"); number ((int) harmonic, "harm"); number (harmonicLift, "lift");
    number ((int) slideTo, "sl"); number ((int) slideOut, "so"); number ((int) slideIn, "si");
    if (grace) t.add ("gr:" + juce::String (grace->step) + "," + juce::String ((int) grace->link) + "," + juce::String (grace->dead ? 1 : 0) + "," + juce::String (grace->onBeat ? 1 : 0));
    if (trill) t.add ("tr:" + juce::String (trill->step) + "," + juce::String (trill->speed));
    if (! bend.empty())   t.add ("bend:" + curveText (bend));
    if (! whammy.empty()) t.add ("bar:" + curveText (whammy));
    return t.joinIntoString (" ");
}

Technique Technique::fromText (const juce::String& text)
{
    Technique t;
    auto speed = [] (int n) { return n <= 0 ? 0 : n <= 8 ? 8 : n <= 16 ? 16 : n <= 32 ? 32 : 64; };
    for (auto& token : juce::StringArray::fromTokens (text, " ", {}))
    {
        const auto name = token.upToFirstOccurrenceOf (":", false, false), value = token.fromFirstOccurrenceOf (":", false, false);
        const int n = value.getIntValue();
        const auto parts = juce::StringArray::fromTokens (value, ",", {});
        if (name == "pm") t.palmMute = true;
        else if (name == "lr") t.letRing = true;
        else if (name == "gh") t.ghost = true;
        else if (name == "st") t.staccato = true;
        else if (name == "fade") t.fadeIn = true;
        else if (name == "h") t.hammer = true;
        else if (name == "ac") t.accent = juce::jlimit (0, 2, n);
        else if (name == "vib") t.vibrato = juce::jlimit (0, 2, n);
        else if (name == "tp") t.tremolo = juce::jmin (32, speed (n));
        else if (name == "str") t.stroke = juce::jlimit (-6, 6, n);
        else if (name == "pk") t.pick = juce::jlimit (-1, 1, n);
        else if (name == "hand") t.hand = (Hand) juce::jlimit (0, 3, n);
        else if (name == "harm") t.harmonic = (Harmonic) juce::jlimit (0, 5, n);
        else if (name == "lift") t.harmonicLift = juce::jlimit (0, 48, n);
        else if (name == "sl") t.slideTo = (SlideTo) juce::jlimit (0, 2, n);
        else if (name == "so") t.slideOut = (SlideOut) juce::jlimit (0, 2, n);
        else if (name == "si") t.slideIn = (SlideIn) juce::jlimit (0, 2, n);
        else if (name == "gr") t.grace = Grace { juce::jlimit (-36, 36, n), (GraceLink) juce::jlimit (0, 3, parts[1].getIntValue()), parts[2] == "1", parts[3] == "1" };
        else if (name == "tr") t.trill = Trill { juce::jlimit (-24, 24, n), juce::jmax (16, speed (parts[1].getIntValue())) };
        else if (name == "bend") t.bend = curveFrom (value);
        else if (name == "bar") t.whammy = curveFrom (value);
    }
    return t;
}

float valueAt (const Curve& c, float at)
{
    if (c.empty()) return 0.0f;
    if (at <= (float) c.front().at) return c.front().semitones;
    for (size_t i = 1; i < c.size(); ++i)
        if (at < (float) c[i].at)
            return c[i - 1].semitones + (c[i].semitones - c[i - 1].semitones) * (at - (float) c[i - 1].at) / (float) (c[i].at - c[i - 1].at);
    return c.back().semitones;
}

int liftOf (const Technique& t, int fret)
{
    if (t.harmonic == Harmonic::none) return 0;
    if (t.harmonicLift > 0) return t.harmonicLift;
    if (t.harmonic == Harmonic::natural)
    {
        // Where the string is touched, and what then rings, in semitones above it.
        static constexpr int nodes[][2] { { 12, 12 }, { 7, 19 }, { 19, 19 }, { 5, 24 }, { 24, 24 }, { 4, 28 }, { 9, 28 }, { 16, 28 }, { 3, 31 }, { 2, 34 } };
        for (auto& n : nodes) if (n[0] == fret) return n[1] - fret;
        return 12;
    }
    return t.harmonic == Harmonic::pinch ? 24 : 12;
}

//== Playing ===================================================================
std::vector<int> followers (const std::vector<Played>& notes)
{
    std::vector<int> order (notes.size()), next (notes.size(), -1);
    for (int i = 0; i < (int) order.size(); ++i) order[(size_t) i] = i;
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return notes[(size_t) a].start < notes[(size_t) b].start; });
    constexpr double together = 0.012;

    std::map<int, int> later;                 // by string: the nearest note to come
    for (auto it = order.rbegin(); it != order.rend(); ++it)
    {
        const auto& n = notes[(size_t) *it];
        if (n.string < 0) continue;
        if (auto l = later.find (n.string); l != later.end() && notes[(size_t) l->second].start > n.start + together) next[(size_t) *it] = l->second;
        later[n.string] = *it;
    }
    for (size_t k = 0; k < order.size(); ++k)
    {
        const auto& n = notes[(size_t) order[k]];
        if (n.string >= 0) continue;
        double chord = -1.0; int nearest = 1000;
        for (size_t j = k + 1; j < order.size(); ++j)
        {
            const auto& m = notes[(size_t) order[j]];
            if (m.voice != n.voice || m.start <= n.start + together) continue;
            if (chord < 0.0) chord = m.start;
            if (m.start > chord + together) break;
            if (std::abs (m.pitch - n.pitch) < nearest) { nearest = std::abs (m.pitch - n.pitch); next[(size_t) order[k]] = order[j]; }
        }
    }
    return next;
}

std::vector<Sent> perform (const std::vector<Played>& notes, bool touches, int channel)
{
    struct Strike                             // one sound of the string
    {
        double from = 0.0, to = 0.0;
        int pitch = 60, velocity = 95, flags = 0, origin = -1, lift = 0;
        std::function<float (double)> bend;   // semitones, by time; none: straight
    };
    std::vector<Strike> strikes;
    const auto next = followers (notes);
    struct Incoming { int flags = 0, origin = -1; };
    std::vector<Incoming> incoming (notes.size());
    auto graceLength = [] (const Played& n) { return juce::jlimit (0.03, 0.09, n.quarter / 8.0); };
    auto graceBefore = [&] (const Played& n) { return n.technique.grace && ! n.technique.grace->onBeat && n.start > graceLength (n) ? graceLength (n) : 0.0; };

    std::vector<int> order (notes.size());
    for (int i = 0; i < (int) order.size(); ++i) order[(size_t) i] = i;
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return notes[(size_t) a].start < notes[(size_t) b].start; });

    // Strummed chords: how late each string is.
    std::vector<double> late (notes.size(), 0.0);
    for (size_t a = 0; a < order.size();)
    {
        size_t z = a + 1;
        while (z < order.size() && notes[(size_t) order[z]].start - notes[(size_t) order[a]].start < 0.004) ++z;
        std::vector<int> chord (order.begin() + (std::ptrdiff_t) a, order.begin() + (std::ptrdiff_t) z);
        int stroke = 0;
        for (int i : chord) if (stroke == 0) stroke = notes[(size_t) i].technique.stroke;
        if (stroke != 0 && chord.size() > 1)
        {
            std::sort (chord.begin(), chord.end(), [&] (int x, int y) { return (notes[(size_t) x].pitch < notes[(size_t) y].pitch) == (stroke > 0) && notes[(size_t) x].pitch != notes[(size_t) y].pitch; });
            const auto& n = notes[(size_t) chord.front()];
            const double all = juce::jmin (n.quarter / (double) (1 << juce::jmax (0, 6 - std::abs (stroke))), (n.end - n.start) * 0.6);
            for (size_t k = 0; k < chord.size(); ++k) late[(size_t) chord[k]] = all * (double) k / (double) (chord.size() - 1);
        }
        a = z;
    }

    for (int i : order)
    {
        const auto& n = notes[(size_t) i];
        const auto& t = n.technique;
        const int after = next[(size_t) i];
        double start = n.start + late[(size_t) i], end = juce::jmax (n.end, start + 0.01);
        const double cut = after >= 0 ? notes[(size_t) after].start - graceBefore (notes[(size_t) after]) : 1.0e12;
        if (t.staccato && ! t.letRing) end = start + (end - start) * 0.5;
        if (t.letRing) end = juce::jmax (end, juce::jmin (cut, start + n.quarter * 8.0));
        const bool joins = after >= 0 && cut - n.end < n.quarter * 0.4 && notes[(size_t) after].pitch != n.pitch
                        && (t.hammer || t.slideTo != SlideTo::none);
        if (joins || (n.string >= 0 && end > cut)) end = juce::jmax (start + 0.01, cut);

        int flags = 0;
        if (t.palmMute) flags |= Touch::palm;
        if (n.dead) flags |= Touch::dead;
        if (t.hand == Hand::tap) flags |= Touch::soft;
        if (t.hand == Hand::slap) flags |= Touch::slap;
        if (t.hand == Hand::pop) flags |= Touch::pop;
        if (t.harmonic == Harmonic::pinch || t.harmonic == Harmonic::semi) flags |= Touch::squeal;
        else if (t.harmonic != Harmonic::none) flags |= Touch::pure;
        if (t.fadeIn) flags |= Touch::swell;
        if (t.vibrato == 1) flags |= Touch::vibrato;
        if (t.vibrato >= 2) flags |= Touch::wide;
        const int lift = liftOf (t, n.fret);
        const int velocity = juce::jlimit (1, 127, juce::roundToInt ((float) n.velocity * (t.accent == 1 ? 1.2f : t.accent >= 2 ? 1.4f : 1.0f) * (t.ghost ? 0.6f : 1.0f)));

        auto in = incoming[(size_t) i];
        if (t.grace && ! n.dead)
        {
            const double before = graceBefore (n), length = graceLength (n), at = before > 0.0 ? start - before : start;
            if (before <= 0.0) start = juce::jmin (start + length, end - 0.01);
            Strike g;
            g.from = at; g.to = start; g.pitch = juce::jlimit (0, 127, n.pitch + t.grace->step); g.velocity = velocity;
            g.flags = in.flags | (t.palmMute ? Touch::palm : 0) | (t.grace->dead ? Touch::dead : 0); g.origin = in.origin;
            in = {};
            if (t.grace->link != GraceLink::none && ! t.grace->dead && g.pitch != n.pitch)
            {
                in.origin = g.pitch;
                in.flags = t.grace->link == GraceLink::hammer ? Touch::soft : Touch::carry;
                if (t.grace->link != GraceLink::hammer)
                    g.bend = [at, start, to = (float) (n.pitch - g.pitch)] (double s) { return to * (float) juce::jlimit (0.0, 1.0, (s - at) / juce::jmax (0.001, start - at)); };
            }
            strikes.push_back (std::move (g));
        }

        // Everything that moves the pitch while the note sounds.
        std::function<float (double)> bend;
        const double length = end - start;
        const float to = joins && t.slideTo != SlideTo::none ? (float) (notes[(size_t) after].pitch - n.pitch) : 0.0f;
        if (! t.bend.empty() || ! t.whammy.empty() || to != 0.0f || t.slideIn != SlideIn::none || t.slideOut != SlideOut::none)
            bend = [b = t.bend, w = t.whammy, start, length, end, to, si = t.slideIn, so = t.slideOut] (double s)
            {
                const float along = (float) juce::jlimit (0.0, 60.0, (s - start) / length * 60.0);
                float p = valueAt (b, along) + valueAt (w, along);
                auto ramp = [] (double x) { return (float) juce::jlimit (0.0, 1.0, x); };
                if (to != 0.0f) { const double d = juce::jmin (0.18, length * 0.5); p += to * ramp ((s - (end - d)) / d); }
                if (si != SlideIn::none) p += (si == SlideIn::below ? -3.0f : 3.0f) * (1.0f - ramp ((s - start) / juce::jmin (0.1, length * 0.5)));
                if (so != SlideOut::none) { const double d = juce::jmin (0.25, length * 0.5); p += (so == SlideOut::down ? -7.0f : 7.0f) * ramp ((s - (end - d)) / d); }
                return p;
            };

        if (joins)
            incoming[(size_t) after] = { t.slideTo == SlideTo::shift ? 0 : t.slideTo == SlideTo::legato ? (int) Touch::carry : (int) Touch::soft, t.slideTo == SlideTo::shift ? -1 : n.pitch };

        const int speed = t.trill ? t.trill->speed : t.tremolo;
        const double step = speed > 0 ? n.quarter * 4.0 / speed : 0.0;
        const int times = step > 0.0 ? juce::jlimit (1, 512, (int) std::ceil (length / step - 0.25)) : 1;
        for (int k = 0; k < times; ++k)
        {
            Strike s;
            s.from = start + k * step;
            s.to = k + 1 == times ? end : start + (k + 1) * step;
            const bool other = t.trill && k % 2 == 1;
            s.pitch = juce::jlimit (0, 127, n.pitch + (other ? t.trill->step : 0));
            s.velocity = velocity; s.flags = flags; s.lift = lift; s.bend = bend;
            if (k == 0) { s.flags |= in.flags; s.origin = in.origin; }
            else if (t.trill && t.trill->step != 0) { s.flags |= Touch::soft; s.origin = strikes.back().pitch; }
            strikes.push_back (std::move (s));
        }
    }

    strikes.erase (std::remove_if (strikes.begin(), strikes.end(), [] (auto& s) { return s.to - s.from < 0.003; }), strikes.end());

    // A pitch can sound only once at a time in MIDI: the later one takes over.
    std::stable_sort (strikes.begin(), strikes.end(), [] (auto& a, auto& b) { return a.from < b.from; });
    std::map<int, size_t> sounding;
    std::vector<bool> drop (strikes.size(), false);
    auto keyOf = [&] (const Strike& s) { return juce::jlimit (0, 127, s.pitch + (touches ? 0 : s.lift)); };
    for (size_t k = 0; k < strikes.size(); ++k)
    {
        auto& s = strikes[k];
        const int key = keyOf (s);
        if (auto it = sounding.find (key); it != sounding.end())
        {
            auto& earlier = strikes[it->second];
            if (s.from < earlier.from + 0.002) { earlier.to = juce::jmax (earlier.to, s.to); drop[k] = true; continue; }
            earlier.to = juce::jmin (earlier.to, s.from);
        }
        sounding[key] = k;
    }

    struct Event { double at; int rank; juce::MidiMessage message; };
    std::vector<Event> events;
    constexpr double every = 0.008;
    const bool wheel = ! touches && std::any_of (strikes.begin(), strikes.end(), [] (auto& s) { return s.bend || (s.flags & (Touch::vibrato | Touch::wide)) != 0; });
    for (size_t k = 0; k < strikes.size(); ++k)
    {
        if (drop[k]) continue;
        auto s = strikes[k];
        const int key = keyOf (s);
        if (touches)
        {
            if (s.flags != 0)   events.push_back ({ s.from, 1, Touch::message (key, Touch::shape, s.flags) });
            if (s.origin >= 0)  events.push_back ({ s.from, 1, Touch::message (key, Touch::from, s.origin) });
            if (s.lift > 0)     events.push_back ({ s.from, 1, Touch::message (key, Touch::lift, s.lift) });
        }
        else
        {
            if (s.flags & Touch::dead)      { s.to = juce::jmin (s.to, s.from + 0.04); s.velocity = juce::jmax (1, s.velocity * 2 / 3); }
            else if (s.flags & Touch::palm) { s.to = juce::jmin (s.to, s.from + 0.13); s.velocity = juce::jmax (1, s.velocity * 9 / 10); }
            if (s.flags & (Touch::soft | Touch::carry)) s.velocity = juce::jmax (1, s.velocity * 3 / 4);
        }
        auto pitchAt = [&] (double at)
        {
            float p = s.bend ? s.bend (at) : 0.0f;
            if (! touches && (s.flags & (Touch::vibrato | Touch::wide)) != 0)
                p += (s.flags & Touch::wide ? 0.7f : 0.3f) * (float) (juce::jlimit (0.0, 1.0, (at - s.from - 0.08) * 6.0) * std::sin ((at - s.from) * 36.0));
            return p;
        };
        auto send = [&] (double at, int rank, float p)
        {
            events.push_back ({ at, rank, touches ? Touch::pitchMessage (key, p)
                                                  : juce::MidiMessage::pitchWheel (channel, juce::jlimit (0, 16383, 8192 + juce::roundToInt (juce::jlimit (-2.0f, 2.0f, p) * 4096.0f))) });
        };
        float said = pitchAt (s.from);
        if (wheel || (touches && std::abs (said) > 0.005f)) send (s.from, 1, said);
        events.push_back ({ s.from, 2, juce::MidiMessage::noteOn (channel, key, (juce::uint8) s.velocity) });
        if (s.bend || (wheel && (s.flags & (Touch::vibrato | Touch::wide)) != 0))
            for (double at = s.from + every; at < s.to - 0.002; at += every)
                if (const float p = pitchAt (at); std::abs (p - said) > 0.01f) { send (at, 3, p); said = p; }
        events.push_back ({ s.to, 0, juce::MidiMessage::noteOff (channel, key) });
    }
    std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b) { return a.at != b.at ? a.at < b.at : a.rank < b.rank; });
    std::vector<Sent> out;
    out.reserve (events.size() + 1);
    for (auto& e : events) out.push_back ({ e.at, std::move (e.message) });
    if (wheel && ! out.empty()) out.push_back ({ out.back().at, juce::MidiMessage::pitchWheel (channel, 8192) });
    return out;
}
}
