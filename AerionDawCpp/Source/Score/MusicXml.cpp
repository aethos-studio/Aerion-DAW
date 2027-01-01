#include "Sheet.h"
#include <numeric>

namespace Aerion::Score
{
namespace
{
    using Xml = juce::XmlElement;
    namespace A = Aerion::AI::Analysis;

    constexpr const char* kTypes[] { "whole", "half", "quarter", "eighth", "16th", "32nd", "64th" };
    constexpr const char* kLoud[] { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
    constexpr const char* kSteps = "CDEFGAB";
    constexpr int kPitchOfStep[] { 0, 2, 4, 5, 7, 9, 11 };

    Xml* add (Xml& to, const char* name)                          { return to.createNewChildElement (name); }
    Xml* add (Xml& to, const char* name, const juce::String& text){ auto* e = to.createNewChildElement (name); e->addTextElement (text); return e; }
    Xml* add (Xml& to, const char* name, juce::int64 n)           { return add (to, name, juce::String (n)); }

    /** What a chord is called in MusicXML; the text beside it always says it exactly. */
    juce::String kindOf (A::ChordQuality q)
    {
        const auto s = A::chordSuffix (q);
        static const std::map<juce::String, const char*> kinds {
            { "", "major" }, { "m", "minor" }, { "dim", "diminished" }, { "aug", "augmented" }, { "sus2", "suspended-second" }, { "sus4", "suspended-fourth" },
            { "5", "power" }, { "6", "major-sixth" }, { "m6", "minor-sixth" }, { "7", "dominant" }, { "maj7", "major-seventh" }, { "m7", "minor-seventh" },
            { "mMaj7", "major-minor" }, { "dim7", "diminished-seventh" }, { "m7b5", "half-diminished" }, { "9", "dominant-ninth" }, { "maj9", "major-ninth" }, { "m9", "minor-ninth" },
            { "11", "dominant-11th" }, { "13", "dominant-13th" } };
        const auto it = kinds.find (s);
        return it != kinds.end() ? it->second : "other";
    }

    void addPitch (Xml& note, const Spelling& s)
    {
        auto* p = add (note, "pitch");
        add (*p, "step", juce::String::charToString ((juce::juce_wchar) kSteps[s.step % 7]));
        if (s.alter != 0) add (*p, "alter", s.alter);
        add (*p, "octave", s.step / 7);
    }

    struct Writer
    {
        const Sheet& sheet;
        Ticks unit = 1;                   // one division
        juce::int64 units (Ticks t) const { return t / unit; }

        void words (Xml& direction, const juce::String& text)  { add (*add (direction, "direction-type"), "words", text); }

        /** Signs over the music that stand at from..to; `here` is where the writing is. */
        void marks (Xml& measure, Ticks from, Ticks to, Ticks here)
        {
            auto direction = [&] (Ticks at) { auto* d = add (measure, "direction"); d->setAttribute ("placement", "above"); return std::pair { d, at }; };
            auto finish = [&] (std::pair<Xml*, Ticks> d, std::function<void (Xml&)> sound)
            {
                if (const auto o = units (d.second - here); o != 0) add (*d.first, "offset", o);
                if (sound) sound (*add (*d.first, "sound"));
            };
            auto inside = [&] (Ticks at) { return at >= from && at < to; };
            for (auto& m : sheet.sections)
                if (inside (m.at)) { auto d = direction (m.at); add (*add (*d.first, "direction-type"), "rehearsal", m.text); finish (d, {}); }
            for (auto& t : sheet.tempos)
                if (inside (t.at))
                {
                    auto d = direction (t.at);
                    auto* m = add (*add (*d.first, "direction-type"), "metronome");
                    add (*m, "beat-unit", "quarter");
                    add (*m, "per-minute", t.bpm);
                    finish (d, [&] (Xml& s) { s.setAttribute ("tempo", t.bpm); });
                }
            for (auto& f : sheet.feels)
                if (inside (f.at))
                {
                    auto d = direction (f.at);
                    words (*d.first, f.kind == 0 ? "Straight" : f.kind == 8 ? "Triplet feel" : "Triplet feel (16ths)");
                    finish (d, [&] (Xml& s)
                    {
                        auto* swing = add (s, "swing");
                        if (f.kind == 0) { add (*swing, "straight"); return; }
                        add (*swing, "first", 2); add (*swing, "second", 1);
                        add (*swing, "swing-type", f.kind == 8 ? "eighth" : "16th");
                    });
                }
            for (auto& c : sheet.chords)
                if (inside (c.at)) chord (measure, c, here);
        }

        void chord (Xml& measure, const Sheet::Chord& c, Ticks here)
        {
            const auto parsed = A::parseChord (c.name);
            auto* h = add (measure, "harmony");
            auto tone = [&] (Xml& to, const char* step, const char* alter, int pitchClass, bool flat)
            {
                const int sharp[] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }, down[] { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
                const int s = (flat ? down : sharp)[pitchClass];
                add (to, step, juce::String::charToString ((juce::juce_wchar) kSteps[s]));
                if (const int a = pitchClass - kPitchOfStep[s]; a != 0) add (to, alter, a);
            };
            if (parsed && parsed->isChord())
            {
                const auto root = c.name.trimStart();
                tone (*add (*h, "root"), "root-step", "root-alter", parsed->root, root.substring (1, 2) == "b");
                auto* kind = add (*h, "kind", kindOf (parsed->quality));
                kind->setAttribute ("text", c.name.upToFirstOccurrenceOf ("/", false, false).substring (root.substring (1, 2).containsAnyOf ("#b") ? 2 : 1));
                if (parsed->bass >= 0) tone (*add (*h, "bass"), "bass-step", "bass-alter", parsed->bass, c.name.fromLastOccurrenceOf ("/", false, false).substring (1, 2) == "b");
            }
            else
            {
                add (*add (*h, "root"), "root-step", "C")->setAttribute ("text", "");
                add (*h, "kind", "none")->setAttribute ("text", c.name);
            }
            if (! c.shape.isEmpty())
            {
                const int strings = (int) c.shape.frets.size(), base = c.shape.highest() > 4 ? c.shape.lowest() : 1;
                auto* frame = add (*h, "frame");
                add (*frame, "frame-strings", strings);
                add (*frame, "frame-frets", juce::jmax (4, c.shape.highest() - base + 1));
                if (base > 1) add (*frame, "first-fret", base);
                for (int i = 0; i < strings; ++i)
                    if (const int f = c.shape.frets[(size_t) i]; f >= 0)
                    {
                        auto* n = add (*frame, "frame-note");
                        add (*n, "string", strings - i);
                        add (*n, "fret", f);
                    }
            }
            if (const auto o = units (c.at - here); o != 0) add (*h, "offset", o);
        }

        /** What stands beside one note. `incoming`: how the note before leads here. */
        void notations (Xml& note, const SheetPart& part, const SheetNote& n, const Symbol& s, bool firstOfTuplet, bool lastOfTuplet, bool firstOfChord, SlideTo slideIn, int hammerIn)
        {
            auto all = std::make_unique<Xml> ("notations"), technical = std::make_unique<Xml> ("technical"), ornaments = std::make_unique<Xml> ("ornaments"), articulations = std::make_unique<Xml> ("articulations");
            auto& t = n.technique;
            const bool starts = ! s.tiedBack, ends = ! s.tiedOn;
            if (s.tiedBack) add (*all, "tied")->setAttribute ("type", "stop");
            if (s.tiedOn)   add (*all, "tied")->setAttribute ("type", "start");
            else if (t.letRing) add (*all, "tied")->setAttribute ("type", "let-ring");
            if (firstOfTuplet) add (*all, "tuplet")->setAttribute ("type", "start");
            if (lastOfTuplet)  add (*all, "tuplet")->setAttribute ("type", "stop");

            auto slide = [&] (const char* type, SlideTo how)
            {
                auto* e = add (*all, how == SlideTo::shift ? "slide" : "glissando");
                e->setAttribute ("type", type); e->setAttribute ("number", juce::jmax (1, juce::jmin (6, n.string + 1)));
                e->setAttribute ("line-type", "solid");
            };
            if (starts && slideIn != SlideTo::none) slide ("stop", slideIn);
            if (ends && t.slideTo != SlideTo::none && n.next >= 0) slide ("start", t.slideTo);

            if (starts)
            {
                if (t.pick != 0) add (*technical, t.pick > 0 ? "down-bow" : "up-bow");
                if (t.harmonic != Harmonic::none) add (*add (*technical, "harmonic"), t.harmonic == Harmonic::natural ? "natural" : "artificial");
            }
            if (n.string >= 0)
            {
                add (*technical, "string", (int) part.instrument.strings.size() - n.string);
                add (*technical, "fret", n.fret);
            }
            auto link = [&] (const char* type, bool up)
            {
                auto* e = up ? add (*technical, "hammer-on", juce::String ("H")) : add (*technical, "pull-off", juce::String ("P"));
                e->setAttribute ("type", type); e->setAttribute ("number", juce::jmax (1, juce::jmin (6, n.string + 1)));
            };
            if (starts && hammerIn != 0) link ("stop", hammerIn > 0);
            if (ends && t.hammer && n.next >= 0) link ("start", part.notes[(size_t) n.next].pitch >= n.pitch);
            if (starts)
            {
                float before = 0.0f;
                for (size_t i = 0; i < t.bend.size(); ++i)
                {
                    const float now = t.bend[i].semitones;
                    if (std::abs (now - before) < 0.01f) continue;
                    auto* b = add (*technical, "bend");
                    add (*b, "bend-alter", juce::String (now - before, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."));
                    if (i == 0) add (*b, "pre-bend"); else if (now < before) add (*b, "release");
                    before = now;
                }
                if (t.hand == Hand::tap)  add (*technical, "tap");
                if (t.hand == Hand::slap || t.hand == Hand::pop) add (*technical, "other-technical", juce::String (t.hand == Hand::slap ? "slap" : "pop"));

                if (t.trill) { auto* e = add (*ornaments, "trill-mark"); e->setAttribute ("trill-step", std::abs (t.trill->step) == 1 ? "half" : "whole"); }
                else if (t.vibrato > 0) for (auto* type : { "start", "stop" }) add (*ornaments, "wavy-line")->setAttribute ("type", type);
                if (t.tremolo > 0) add (*ornaments, "tremolo", t.tremolo == 8 ? 1 : t.tremolo == 16 ? 2 : 3)->setAttribute ("type", "single");

                if (t.accent > 0) add (*articulations, t.accent > 1 ? "strong-accent" : "accent");
                if (t.staccato) add (*articulations, "staccato");
                if (t.slideIn != SlideIn::none) add (*articulations, t.slideIn == SlideIn::below ? "scoop" : "plop");
            }
            if (ends && t.slideOut != SlideOut::none) add (*articulations, t.slideOut == SlideOut::down ? "falloff" : "doit");
            for (auto* e : { &ornaments, &technical, &articulations }) if ((*e)->getNumChildElements() > 0) all->addChildElement (e->release());
            juce::ignoreUnused (firstOfChord);
            if (starts && t.stroke != 0) add (*all, "arpeggiate")->setAttribute ("direction", t.stroke > 0 ? "up" : "down");
            if (all->getNumChildElements() > 0) note.addChildElement (all.release());
        }

        void part (Xml& to, const SheetPart& p, int number)
        {
            const auto id = "P" + juce::String (number);
            std::vector<SlideTo> slides (p.notes.size(), SlideTo::none);
            std::vector<int> hammers (p.notes.size(), 0);
            for (auto& n : p.notes)
                if (n.next >= 0)
                {
                    if (n.technique.slideTo != SlideTo::none) slides[(size_t) n.next] = n.technique.slideTo;
                    if (n.technique.hammer) hammers[(size_t) n.next] = p.notes[(size_t) n.next].pitch >= n.pitch ? 1 : -1;
                }
            const int bars = (int) sheet.bars.size();
            for (int b = 0; b < bars; ++b)
            {
                const auto& bar = sheet.bars[(size_t) b];
                const auto& form = sheet.form[(size_t) b];
                auto* m = add (to, "measure");
                m->setAttribute ("number", b + 1);
                auto endingText = [] (int bits) { juce::StringArray n; for (int i = 0; i < 31; ++i) if (bits >> i & 1) n.add (juce::String (i + 1)); return n.joinIntoString (", "); };
                const bool endingStarts = form.endings != 0 && (b == 0 || sheet.form[(size_t) b - 1].endings != form.endings || sheet.form[(size_t) b - 1].repeats > 0);
                if (form.opens || endingStarts)
                {
                    auto* line = add (*m, "barline");
                    line->setAttribute ("location", "left");
                    if (form.opens) add (*line, "bar-style", "heavy-light");
                    if (endingStarts) { auto* e = add (*line, "ending"); e->setAttribute ("number", endingText (form.endings)); e->setAttribute ("type", "start"); }
                    if (form.opens) add (*line, "repeat")->setAttribute ("direction", "forward");
                }
                attributes (*m, p, b);
                if (sheet.signs[Form::segno] == b) sign (*m, "segno", "segno", "segno");
                if (sheet.signs[Form::segnoSegno] == b) sign (*m, "segno", "segno", "segno2");
                if (sheet.signs[Form::coda] == b) sign (*m, "coda", "coda", "coda");
                if (sheet.signs[Form::doubleCoda] == b) sign (*m, "coda", "coda", "coda2");

                // The pedal moves after `from`, up to and with `to`; what happens at the bar's start goes in front of its first note.
                auto pedal = [&] (Ticks from, Ticks to)
                {
                    auto one = [&] (Ticks at, const char* type)
                    {
                        auto* d = add (*m, "direction");
                        d->setAttribute ("placement", "below");
                        auto* e = add (*add (*d, "direction-type"), "pedal");
                        e->setAttribute ("type", type); e->setAttribute ("line", "yes");
                        if (at != from) add (*d, "offset", units (at - from));
                        if (p.staves.size() > 1) add (*d, "staff", (int) p.staves.size());
                    };
                    for (size_t i = 0; i < p.pedals.size(); ++i)
                    {
                        const auto [down, up] = p.pedals[i];
                        const bool again = i > 0 && p.pedals[i - 1].second == down, changes = i + 1 < p.pedals.size() && p.pedals[i + 1].first == up;
                        if (down >= from && down < to) one (down, again ? "change" : "start");
                        if (up > from && up <= to && ! changes) one (up, "stop");
                    }
                };
                bool wrote = false;
                for (int k = 0; k < (int) p.staves.size(); ++k)
                    for (int v = 0; v < 2; ++v)
                    {
                        const auto& staff = p.staves[(size_t) k];
                        const auto& voice = staff.bars[(size_t) b].voices[(size_t) v];
                        if (v == 1 && std::all_of (voice.symbols.begin(), voice.symbols.end(), [] (auto& s) { return s.isRest(); })) continue;
                        if (wrote) add (*add (*m, "backup"), "duration", units (bar.length));
                        const bool first = ! std::exchange (wrote, true);
                        auto place = [&] (Xml& note) { add (note, "voice", k * 2 + v + 1); };
                        if (voice.symbols.empty())
                        {
                            if (first && number == 1) marks (*m, bar.start, bar.end(), bar.start);
                            if (first) pedal (bar.start, bar.end());
                            auto* note = add (*m, "note");
                            add (*note, "rest")->setAttribute ("measure", "yes");
                            add (*note, "duration", units (bar.length));
                            place (*note);
                            if (p.staves.size() > 1) add (*note, "staff", k + 1);
                            continue;
                        }
                        for (int i = 0; i < (int) voice.symbols.size(); ++i)
                        {
                            const auto& s = voice.symbols[(size_t) i];
                            if (first && number == 1) marks (*m, s.start, s.end(), s.start);
                            if (first)
                                for (auto& [at, loud] : p.loudness)
                                    if (at >= s.start && at < s.end())
                                    {
                                        auto* d = add (*m, "direction");
                                        d->setAttribute ("placement", "below");
                                        add (*add (*add (*d, "direction-type"), "dynamics"), kLoud[juce::jlimit (0, 7, loud)]);
                                        if (at != s.start) add (*d, "offset", units (at - s.start));
                                    }
                            if (first) pedal (s.start, s.end());
                            symbol (*m, p, staff, voice, s, i, id, k, v, bar.fifths, slides, hammers);
                        }
                    }

                static constexpr const char* fromSign[] { "dacapo", "dalsegno", "dalsegno" };
                for (int j = 0; j < 14; ++j)
                    if (sheet.jumps[(size_t) j] == b)
                    {
                        auto* d = add (*m, "direction");
                        d->setAttribute ("placement", "above");
                        words (*d, Form::jumpName (j));
                        auto* sound = add (*d, "sound");
                        if (j >= 12) sound->setAttribute ("tocoda", j == 12 ? "coda" : "coda2");
                        else         sound->setAttribute (fromSign[j / 4], j < 4 ? "yes" : j < 8 ? "segno" : "segno2");
                    }
                if (sheet.signs[Form::fine] == b)
                {
                    auto* d = add (*m, "direction");
                    words (*d, "Fine");
                    add (*d, "sound")->setAttribute ("fine", "yes");
                }
                const bool endingStops = form.endings != 0 && (form.repeats > 0 || b + 1 == bars || sheet.form[(size_t) b + 1].endings != form.endings);
                if (form.repeats > 0 || endingStops || b + 1 == bars)
                {
                    auto* line = add (*m, "barline");
                    line->setAttribute ("location", "right");
                    if (form.repeats > 0 || b + 1 == bars) add (*line, "bar-style", "light-heavy");
                    if (endingStops) { auto* e = add (*line, "ending"); e->setAttribute ("number", endingText (form.endings)); e->setAttribute ("type", form.repeats > 0 ? "stop" : "discontinue"); }
                    if (form.repeats > 0) { auto* r = add (*line, "repeat"); r->setAttribute ("direction", "backward"); if (form.repeats > 1) r->setAttribute ("times", form.repeats + 1); }
                }
            }
        }

        void sign (Xml& measure, const char* name, const char* attribute, const char* value)
        {
            auto* d = add (measure, "direction");
            d->setAttribute ("placement", "above");
            add (*add (*d, "direction-type"), name);
            add (*d, "sound")->setAttribute (attribute, value);
        }

        void attributes (Xml& measure, const SheetPart& p, int b)
        {
            const auto& bar = sheet.bars[(size_t) b];
            const auto* last = b > 0 ? &sheet.bars[(size_t) b - 1] : nullptr;
            const bool key = last == nullptr || last->fifths != bar.fifths || sheet.minor[(size_t) b] != sheet.minor[(size_t) b - 1];
            const bool time = last == nullptr || last->numerator != bar.numerator || last->denominator != bar.denominator;
            if (! key && ! time) return;
            auto* a = add (measure, "attributes");
            if (last == nullptr) add (*a, "divisions", units (kQuarter));
            if (key && ! p.instrument.drums) { auto* k = add (*a, "key"); add (*k, "fifths", bar.fifths); add (*k, "mode", juce::String (sheet.minor[(size_t) b] ? "minor" : "major")); }
            if (time) { auto* t = add (*a, "time"); add (*t, "beats", bar.numerator); add (*t, "beat-type", bar.denominator); }
            if (last != nullptr) return;
            if (p.staves.size() > 1) add (*a, "staves", (int) p.staves.size());
            const int strings = (int) p.instrument.strings.size();
            for (int k = 0; k < (int) p.staves.size(); ++k)
            {
                auto* c = add (*a, "clef");
                if (p.staves.size() > 1) c->setAttribute ("number", k + 1);
                const auto& clef = p.staves[(size_t) k].clef;
                if (clef == "drums")    { add (*c, "sign", "percussion"); continue; }
                if (p.tabOnly)          { add (*c, "sign", "TAB"); add (*c, "line", strings - 1); continue; }
                add (*c, "sign", juce::String (clef.startsWith ("bass") ? "F" : "G"));
                add (*c, "line", clef.startsWith ("bass") ? 4 : 2);
                if (clef.endsWith ("8")) add (*c, "clef-octave-change", -1);
            }
            if (strings > 0)
            {
                auto* d = add (*a, "staff-details");
                if (p.tabOnly) add (*d, "staff-lines", strings);
                for (int i = 0; i < strings; ++i)
                {
                    const int pitch = p.instrument.strings[(size_t) i];
                    const auto s = spell (pitch, 0);
                    auto* t = add (*d, "staff-tuning");
                    t->setAttribute ("line", i + 1);
                    add (*t, "tuning-step", juce::String::charToString ((juce::juce_wchar) kSteps[s.step % 7]));
                    if (s.alter != 0) add (*t, "tuning-alter", s.alter);
                    add (*t, "tuning-octave", s.step / 7);
                }
                if (p.instrument.capo > 0) add (*d, "capo", p.instrument.capo);
            }
        }

        void symbol (Xml& m, const SheetPart& p, const SheetStaff& staff, const VoiceBar& voice, const Symbol& s, int index, const juce::String& id, int k, int v, int fifths,
                     const std::vector<SlideTo>& slides, const std::vector<int>& hammers)
        {
            if (s.hidden) { auto* f = add (m, "forward"); add (*f, "duration", units (s.length)); return; }
            const auto* tuplet = s.tuplet >= 0 ? &voice.tuplets[(size_t) s.tuplet] : nullptr;
            const bool tupletStarts = tuplet != nullptr && tuplet->first == index, tupletEnds = tuplet != nullptr && tuplet->last == index;
            auto tail = [&] (Xml& note, const juce::String& head, bool brackets)
            {
                add (note, "voice", k * 2 + v + 1);
                if (! s.wholeBar)
                {
                    add (note, "type", kTypes[juce::jlimit (0, 6, s.value)]);
                    for (int d = 0; d < s.dots; ++d) add (note, "dot");
                    if (tuplet != nullptr)
                    {
                        int normal = 1; while (normal * 2 < tuplet->number) normal *= 2;
                        auto* t = add (note, "time-modification");
                        add (*t, "actual-notes", tuplet->number); add (*t, "normal-notes", normal);
                    }
                }
                if (head.isNotEmpty()) { auto* h = add (note, "notehead", head); if (brackets) h->setAttribute ("parentheses", "yes"); }
                if (p.staves.size() > 1) add (note, "staff", k + 1);
            };
            if (s.isRest())
            {
                auto* note = add (m, "note");
                auto* rest = add (*note, "rest");
                if (s.wholeBar) rest->setAttribute ("measure", "yes");
                add (*note, "duration", units (s.length));
                tail (*note, {}, false);
                if (tupletStarts || tupletEnds) add (*add (*note, "notations"), "tuplet")->setAttribute ("type", tupletStarts ? "start" : "stop");
                return;
            }

            if (! s.tiedBack)                 // small notes in front
            {
                bool first = true;
                for (int i : s.notes)
                    if (const auto& n = p.notes[(size_t) staff.notes[(size_t) i]]; n.technique.grace)
                    {
                        const auto& g = *n.technique.grace;
                        auto* note = add (m, "note");
                        auto* sign = add (*note, "grace");
                        if (! g.onBeat) sign->setAttribute ("slash", "yes");
                        if (! std::exchange (first, false)) add (*note, "chord");
                        addPitch (*note, spell (n.pitch + g.step, fifths));
                        add (*note, "voice", k * 2 + v + 1);
                        add (*note, "type", "eighth");
                        if (g.dead) add (*note, "notehead", "x");
                        if (p.staves.size() > 1) add (*note, "staff", k + 1);
                        auto* all = add (*note, "notations");
                        if (g.link == GraceLink::slide) add (*all, "slide")->setAttribute ("type", "start");
                        auto* technical = add (*all, "technical");
                        if (n.string >= 0 && n.fret + g.step >= 0)
                        {
                            add (*technical, "string", (int) p.instrument.strings.size() - n.string);
                            add (*technical, "fret", n.fret + g.step);
                        }
                        if (g.link == GraceLink::hammer) add (*technical, g.step <= 0 ? "hammer-on" : "pull-off", juce::String (g.step <= 0 ? "H" : "P"))->setAttribute ("type", "start");
                        if (technical->getNumChildElements() == 0) all->removeChildElement (technical, true);
                        if (all->getNumChildElements() == 0) note->removeChildElement (all, true);
                    }
            }
            bool first = true;
            for (int i : s.notes)
            {
                const int which = staff.notes[(size_t) i];
                const auto& n = p.notes[(size_t) which];
                auto* note = add (m, "note");
                note->setAttribute ("dynamics", juce::String (n.velocity / 0.9, 2));
                const bool leader = std::exchange (first, false);
                if (! leader) add (*note, "chord");
                juce::String head;
                if (p.instrument.drums)
                {
                    const auto sign = drumSign (n.pitch);
                    auto* u = add (*note, "unpitched");
                    add (*u, "display-step", juce::String::charToString ((juce::juce_wchar) kSteps[sign.step % 7]));
                    add (*u, "display-octave", sign.step / 7);
                    head = sign.head == Head::cross ? "x" : sign.head == Head::circledCross ? "circle-x" : sign.head == Head::diamond ? "diamond" : sign.head == Head::triangle ? "triangle" : "";
                }
                else addPitch (*note, spell (n.pitch, fifths));
                add (*note, "duration", units (s.length));
                if (s.tiedBack) add (*note, "tie")->setAttribute ("type", "stop");
                if (s.tiedOn)   add (*note, "tie")->setAttribute ("type", "start");
                if (p.instrument.drums) add (*note, "instrument")->setAttribute ("id", id + "-I" + juce::String (n.pitch));
                if (n.dead) head = "x";
                tail (*note, head.isEmpty() && n.technique.ghost ? juce::String ("normal") : head, n.technique.ghost);
                notations (*note, p, n, s, tupletStarts && leader, tupletEnds && leader, leader, slides[(size_t) which], hammers[(size_t) which]);
                if (leader && ! s.tiedBack && k == 0 && v == 0)
                    if (const auto words = p.lyrics.find (s.start); words != p.lyrics.end())
                        for (int line = 0; line < words->second.size(); ++line)
                        {
                            const auto& word = words->second[line];
                            if (word.isEmpty()) continue;
                            bool inWord = false;      // the syllable before ended with a hyphen
                            if (auto before = words; before != p.lyrics.begin()) { --before; inWord = before->second[line].endsWithChar ('-'); }
                            const bool on = word.endsWithChar ('-');
                            auto* l = add (*note, "lyric");
                            l->setAttribute ("number", line + 1);
                            add (*l, "syllabic", juce::String (inWord ? (on ? "middle" : "end") : on ? "begin" : "single"));
                            add (*l, "text", on ? word.dropLastCharacters (1) : word);
                        }
                if (n.technique.palmMute) add (*add (*note, "play"), "mute", "palm");
            }
        }
    };

    //== Reading ===============================================================
    int number (const Xml* e, const char* child, int otherwise)
    {
        const auto* c = e != nullptr ? e->getChildByName (child) : nullptr;
        return c != nullptr && c->getAllSubText().trim().isNotEmpty() ? c->getAllSubText().trim().getIntValue() : otherwise;
    }
    juce::String text (const Xml* e, const char* child)
    {
        const auto* c = e != nullptr ? e->getChildByName (child) : nullptr;
        return c != nullptr ? c->getAllSubText().trim() : juce::String();
    }
    /** A damaged file may say "nan", "inf" or something endless. */
    double real (const juce::String& s)
    {
        const double v = s.getDoubleValue();
        return std::isfinite (v) ? juce::jlimit (-1.0e6, 1.0e6, v) : 0.0;
    }
    int pitchOfName (const Xml& e, const char* step, const char* alter, const char* octave)
    {
        const int s = juce::String (kSteps).indexOfChar (text (&e, step).toUpperCase()[0]);
        return s < 0 ? -1 : kPitchOfStep[s] + juce::roundToInt (real (text (&e, alter))) + (octave != nullptr ? 12 * (number (&e, octave, 4) + 1) : 0);
    }

    struct Reader
    {
        GuitarPro::Song song;
        struct Raw { int bar; double start, length; int staff; juce::String voice; GuitarPro::Note note; juce::StringArray words; };

        static std::unique_ptr<Xml> byPart (std::unique_ptr<Xml> score)      // from bars of parts to parts of bars
        {
            if (! score->hasTagName ("score-timewise")) return score;
            auto out = std::make_unique<Xml> ("score-partwise");
            std::map<juce::String, Xml*> parts;
            for (auto* e : score->getChildIterator())
            {
                if (! e->hasTagName ("measure")) { out->addChildElement (new Xml (*e)); continue; }
                for (auto* p : e->getChildWithTagNameIterator ("part"))
                {
                    auto& to = parts[p->getStringAttribute ("id")];
                    if (to == nullptr) { to = out->createNewChildElement ("part"); to->setAttribute ("id", p->getStringAttribute ("id")); }
                    auto* m = new Xml (*p);
                    m->setTagName ("measure");
                    m->removeAllAttributes();
                    for (int i = 0; i < e->getNumAttributes(); ++i) m->setAttribute (e->getAttributeName (i), e->getAttributeValue (i));
                    to->addChildElement (m);
                }
            }
            return out;
        }

        bool read (const Xml& score)
        {
            if (const auto* w = score.getChildByName ("work")) song.title = text (w, "work-title");
            if (song.title.isEmpty()) song.title = text (&score, "movement-title");
            if (const auto* i = score.getChildByName ("identification"))
                for (auto* c : i->getChildWithTagNameIterator ("creator"))
                    if (song.artist.isEmpty() || c->getStringAttribute ("type") == "composer") song.artist = c->getAllSubText().trim();
            std::map<juce::String, const Xml*> described;
            if (const auto* list = score.getChildByName ("part-list"))
                for (auto* p : list->getChildWithTagNameIterator ("score-part")) described[p->getStringAttribute ("id")] = p;

            size_t bars = 0;
            for (auto* p : score.getChildWithTagNameIterator ("part")) bars = juce::jmax (bars, (size_t) countBars (*p));
            if (bars == 0 || bars > 20000) return false;
            song.bars.resize (bars);
            song.showDynamics = false;
            bool first = true;
            for (auto* p : score.getChildWithTagNameIterator ("part"))
            {
                const auto d = described.find (p->getStringAttribute ("id"));
                readPart (*p, d != described.end() ? d->second : nullptr, std::exchange (first, false));
            }
            if (song.tempos.empty() || song.tempos.front().bar > 0 || song.tempos.front().beat > 0.0) song.tempos.insert (song.tempos.begin(), { 0, 0.0, 120 });
            std::stable_sort (song.tempos.begin(), song.tempos.end(), [] (auto& a, auto& b) { return a.bar != b.bar ? a.bar < b.bar : a.beat < b.beat; });
            return true;
        }

        static int countBars (const Xml& p) { int n = 0; for (auto* m : p.getChildWithTagNameIterator ("measure")) { juce::ignoreUnused (m); ++n; } return n; }

        void readPart (const Xml& part, const Xml* info, bool leads)
        {
            GuitarPro::Track t;
            t.name = text (info, "part-name");
            t.program = 0;
            std::map<juce::String, int> drumPitch;
            if (info != nullptr)
                for (auto* m : info->getChildWithTagNameIterator ("midi-instrument"))
                {
                    t.program = juce::jlimit (0, 127, number (m, "midi-program", t.program + 1) - 1);
                    t.drums = t.drums || number (m, "midi-channel", 1) == 10;
                    if (m->getChildByName ("midi-unpitched") != nullptr) drumPitch[m->getStringAttribute ("id")] = juce::jlimit (0, 127, number (m, "midi-unpitched", 39) - 1);
                }
            t.bars.resize (song.bars.size());
            std::map<int, juce::String> clefs;     // by staff
            std::map<int, int> tuning;             // by line, 1 is the lowest
            std::vector<Raw> notes;
            double divisions = 1.0;
            int transpose = 0, numerator = 4, denominator = 4, key = 0, feel = 0, lines = 0, ending = 0;
            bool minor = false, grand = false, unpitched = false;
            const bool names = leads || song.chords.empty();   // the chords of the first part that has any
            std::optional<Raw> grace;
            int b = -1;
            for (auto* m : part.getChildWithTagNameIterator ("measure"))
            {
                ++b;
                auto& bar = song.bars[(size_t) b];
                double at = 0.0, last = 0.0, furthest = 0.0;
                const size_t firstNote = notes.size();
                size_t chordStart = notes.size();
                for (auto* e : m->getChildIterator())
                {
                    if (e->hasTagName ("attributes"))
                    {
                        if (const double d = real (text (e, "divisions")); d >= 0.001) divisions = d;
                        if (const auto* k = e->getChildByName ("key")) { key = juce::jlimit (-7, 7, number (k, "fifths", 0)); minor = text (k, "mode") == "minor"; }
                        if (const auto* time = e->getChildByName ("time"); time != nullptr && time->getChildByName ("beats") != nullptr)
                        {
                            int sum = 0;
                            for (auto& n : juce::StringArray::fromTokens (text (time, "beats"), "+", {})) sum += n.getIntValue();
                            const int below = number (time, "beat-type", 4);
                            if (sum >= 1 && sum <= 64 && juce::isPowerOfTwo (below) && below <= 64) { numerator = sum; denominator = below; }
                        }
                        if (const auto* x = e->getChildByName ("transpose")) transpose = juce::jlimit (-48, 48, number (x, "chromatic", 0) + 12 * number (x, "octave-change", 0));
                        for (auto* c : e->getChildWithTagNameIterator ("clef")) if (const int staff = c->getIntAttribute ("number", 1); clefs.count (staff) == 0) clefs[staff] = text (c, "sign").toUpperCase();
                        grand = grand || number (e, "staves", 1) > 1;
                        for (auto* d : e->getChildWithTagNameIterator ("staff-details"))
                        {
                            lines = juce::jmax (lines, number (d, "staff-lines", 0));
                            t.capo = juce::jlimit (0, 24, number (d, "capo", t.capo));
                            for (auto* s : d->getChildWithTagNameIterator ("staff-tuning"))
                                if (const int pitch = pitchOfName (*s, "tuning-step", "tuning-alter", "tuning-octave"); pitch >= 0 && pitch < 128)
                                    tuning[s->getIntAttribute ("line")] = pitch;
                        }
                    }
                    else if (e->hasTagName ("backup"))  { at = juce::jmax (0.0, at - real (text (e, "duration")) / divisions); }
                    else if (e->hasTagName ("forward")) { at += real (text (e, "duration")) / divisions; furthest = juce::jmax (furthest, at); }
                    else if (e->hasTagName ("barline") && leads) barline (*e, bar, b, ending);
                    else if (e->hasTagName ("harmony") && names) harmony (*e, b, at + real (text (e, "offset")) / divisions);
                    else if (e->hasTagName ("direction") || e->hasTagName ("sound"))
                    {
                        if (leads) direction (*e, bar, b, at + real (text (e, "offset")) / divisions, feel);
                        for (auto* d : e->getChildWithTagNameIterator ("direction-type")) song.showDynamics = song.showDynamics || d->getChildByName ("dynamics") != nullptr;
                        for (auto* d : e->getChildWithTagNameIterator ("direction-type"))
                            if (const auto* x = d->getChildByName ("pedal"))
                            {
                                const auto type = x->getStringAttribute ("type");
                                const double when = juce::jmax (0.0, at + real (text (e, "offset")) / divisions);
                                if (type == "stop" || type == "change" || type == "discontinue") t.pedal.push_back ({ b, when, false });
                                if (type == "start" || type == "change" || type == "resume") t.pedal.push_back ({ b, when, true });
                            }
                    }
                    else if (e->hasTagName ("note"))
                    {
                        const double length = juce::jlimit (0.0, 64.0, real (text (e, "duration")) / divisions);
                        const bool chord = e->getChildByName ("chord") != nullptr, isGrace = e->getChildByName ("grace") != nullptr;
                        const double start = chord ? last : at;
                        if (! chord) { last = at; chordStart = notes.size(); if (! isGrace) at += length; }
                        furthest = juce::jmax (furthest, at);
                        if (e->getChildByName ("rest") != nullptr || e->getChildByName ("cue") != nullptr) { if (! isGrace) grace.reset(); continue; }
                        Raw r { b, start, length, number (e, "staff", 1), text (e, "voice"), {}, {} };
                        if (! readNote (*e, r, transpose, drumPitch, unpitched)) continue;
                        if (isGrace) { grace = r; continue; }
                        if (length <= 0.0) continue;
                        if (grace && ! r.note.tied && (! chord || grace->note.string == r.note.string))
                        {
                            if (! chord || grace->note.string > 0) apply (*grace, r.note);
                            if (r.note.technique.grace && chord) for (size_t i = chordStart; i < notes.size(); ++i) notes[i].note.technique.grace.reset();
                            if (grace->note.string <= 0 || grace->note.string == r.note.string) grace.reset();
                        }
                        notes.push_back (std::move (r));
                    }
                }
                if (leads || furthest > bar.length() + 1.0e-6)
                {
                    if (leads) { bar.numerator = numerator; bar.denominator = denominator; bar.key = key; bar.minor = minor; bar.feel = feel; }
                }
                // An upbeat stands at the end of its bar.
                if (b == 0 && furthest > 0.0 && furthest < bar.length() - 1.0e-6 && m->getStringAttribute ("implicit") == "yes")
                {
                    const double shift = bar.length() - furthest;
                    for (size_t i = firstNote; i < notes.size(); ++i) notes[i].start += shift;
                    for (auto& f : t.pedal) f.at += shift;
                    if (leads)
                    {
                        for (auto& c : song.chords) if (c.bar == 0) c.at += shift;
                        for (auto& x : song.tempos) if (x.bar == 0 && x.beat > 0.0) x.beat += shift;
                    }
                }
            }
            std::stable_sort (t.pedal.begin(), t.pedal.end(), [] (auto& x, auto& y) { return x.bar != y.bar ? x.bar < y.bar : x.at < y.at; });
            finish (t, notes, clefs, tuning, lines, grand, unpitched);
        }

        static void apply (const Raw& g, GuitarPro::Note& n)
        {
            Grace out;
            out.step = juce::jlimit (-36, 36, g.note.pitch - n.pitch);
            out.dead = g.note.dead;
            out.link = g.note.technique.hammer ? GraceLink::hammer : g.note.technique.slideTo != SlideTo::none ? GraceLink::slide : GraceLink::none;
            out.onBeat = g.note.technique.staccato;      // borrowed below for a grace note without a slash
            n.technique.grace = out;
        }

        bool readNote (const Xml& e, Raw& r, int transpose, const std::map<juce::String, int>& drumPitch, bool& unpitched)
        {
            auto& n = r.note;
            auto& t = n.technique;
            n.string = 0;
            if (const auto* p = e.getChildByName ("pitch")) n.pitch = pitchOfName (*p, "step", "alter", "octave") + transpose;
            else if (const auto* u = e.getChildByName ("unpitched"))
            {
                unpitched = true;
                const auto* i = e.getChildByName ("instrument");
                const auto known = i != nullptr ? drumPitch.find (i->getStringAttribute ("id")) : drumPitch.end();
                if (known != drumPitch.end()) n.pitch = known->second;
                else
                {
                    const int s = juce::String (kSteps).indexOfChar (text (u, "display-step").toUpperCase()[0]), step = juce::jmax (0, s) + 7 * number (u, "display-octave", 4);
                    const bool cross = text (&e, "notehead") == "x";
                    int best = 1000;
                    for (auto& d : drumSigns())
                        if (const int off = std::abs (d.step - step) * 2 + ((d.head != Head::normal) != cross ? 1 : 0); off < best) { best = off; n.pitch = d.pitch; }
                }
            }
            if (n.pitch < 0 || n.pitch > 127) return false;
            if (e.hasAttribute ("dynamics")) n.velocity = juce::jlimit (1, 127, juce::roundToInt (e.getDoubleAttribute ("dynamics") * 0.9));
            for (auto* tie : e.getChildWithTagNameIterator ("tie")) n.tied = n.tied || tie->getStringAttribute ("type") == "stop";
            if (const auto* h = e.getChildByName ("notehead"))
            {
                n.dead = h->getAllSubText().trim() == "x" && e.getChildByName ("unpitched") == nullptr;
                t.ghost = h->getStringAttribute ("parentheses") == "yes";
            }
            if (const auto* g = e.getChildByName ("grace")) t.staccato = g->getStringAttribute ("slash") != "yes";
            if (const auto* play = e.getChildByName ("play")) t.palmMute = text (play, "mute") == "palm";
            for (auto* l : e.getChildWithTagNameIterator ("lyric"))
            {
                const int line = juce::jlimit (0, 7, l->getIntAttribute ("number", 1) - 1);
                juce::String word;
                for (auto* w : l->getChildWithTagNameIterator ("text")) word << (word.isEmpty() ? "" : " ") << w->getAllSubText().trim();
                if (word.isEmpty()) continue;
                if (const auto s = text (l, "syllabic"); s == "begin" || s == "middle") word << "-";
                while (r.words.size() <= line) r.words.add ({});
                r.words.set (line, word);
            }
            for (auto* all : e.getChildWithTagNameIterator ("notations"))
            {
                for (auto* x : all->getChildIterator())
                {
                    const auto type = x->getStringAttribute ("type");
                    if (x->hasTagName ("tied"))        { t.letRing = t.letRing || type == "let-ring"; n.tied = n.tied || type == "stop"; }
                    else if (x->hasTagName ("slide") && type == "start")     t.slideTo = SlideTo::shift;
                    else if (x->hasTagName ("glissando") && type == "start") t.slideTo = SlideTo::legato;
                    else if (x->hasTagName ("arpeggiate"))                   t.stroke = x->getStringAttribute ("direction") == "down" ? -2 : 2;
                    else if (x->hasTagName ("technical"))                    technical (*x, n);
                    else if (x->hasTagName ("ornaments"))
                        for (auto* o : x->getChildIterator())
                        {
                            if (o->hasTagName ("trill-mark")) t.trill = Trill { o->getStringAttribute ("trill-step") == "half" ? 1 : 2, 16 };
                            else if (o->hasTagName ("wavy-line") && o->getStringAttribute ("type") == "start" && x->getChildByName ("trill-mark") == nullptr) t.vibrato = 1;
                            else if (o->hasTagName ("tremolo")) { const int marks = o->getAllSubText().trim().getIntValue(); t.tremolo = marks <= 1 ? 8 : marks == 2 ? 16 : 32; }
                        }
                    else if (x->hasTagName ("articulations"))
                        for (auto* a : x->getChildIterator())
                        {
                            if (a->hasTagName ("accent")) t.accent = 1;
                            else if (a->hasTagName ("strong-accent")) t.accent = 2;
                            else if (a->hasTagName ("staccato") || a->hasTagName ("staccatissimo")) t.staccato = true;
                            else if (a->hasTagName ("scoop"))   t.slideIn = SlideIn::below;
                            else if (a->hasTagName ("plop"))    t.slideIn = SlideIn::above;
                            else if (a->hasTagName ("falloff")) t.slideOut = SlideOut::down;
                            else if (a->hasTagName ("doit"))    t.slideOut = SlideOut::up;
                        }
                }
            }
            return true;
        }

        static void technical (const Xml& x, GuitarPro::Note& n)
        {
            auto& t = n.technique;
            std::vector<std::pair<float, bool>> bends;       // by how much, and whether already bent when picked
            for (auto* e : x.getChildIterator())
            {
                const auto words = e->getAllSubText().trim().toLowerCase();
                if (e->hasTagName ("string"))        n.string = juce::jlimit (0, 12, words.getIntValue());
                else if (e->hasTagName ("fret"))     n.fret = juce::jlimit (0, 36, words.getIntValue());
                else if ((e->hasTagName ("hammer-on") || e->hasTagName ("pull-off")) && e->getStringAttribute ("type") == "start") t.hammer = true;
                else if (e->hasTagName ("tap"))      t.hand = Hand::tap;
                else if (e->hasTagName ("harmonic")) t.harmonic = e->getChildByName ("artificial") != nullptr ? Harmonic::artificial : Harmonic::natural;
                else if (e->hasTagName ("down-bow")) t.pick = 1;
                else if (e->hasTagName ("up-bow"))   t.pick = -1;
                else if (e->hasTagName ("bend"))     bends.push_back ({ juce::jlimit (-12.0f, 12.0f, (float) real (text (e, "bend-alter"))), e->getChildByName ("pre-bend") != nullptr });
                else if (e->hasTagName ("other-technical")) t.hand = words == "slap" ? Hand::slap : words == "pop" ? Hand::pop : t.hand;
            }
            if (bends.empty()) return;
            float now = 0.0f;
            size_t moves = 0, done = 0;
            for (auto& b : bends) moves += b.second ? 0u : 1u;
            t.bend.push_back ({ 0, 0.0f });
            for (auto [by, before] : bends)
            {
                now += by;
                if (before) t.bend.back().semitones = now;
                else t.bend.push_back ({ (int) (60 * ++done / moves), now });
            }
            if (moves == 0) t.bend.push_back ({ 60, now });
        }

        void barline (const Xml& e, GuitarPro::Bar& bar, int b, int& ending)
        {
            juce::ignoreUnused (b);
            if (const auto* x = e.getChildByName ("ending"); x != nullptr && x->getStringAttribute ("type") == "start")
            {
                ending = 0;
                for (auto& n : juce::StringArray::fromTokens (x->getStringAttribute ("number"), ", ", {}))
                    if (const int k = n.getIntValue(); k >= 1 && k <= 30) ending |= 1 << (k - 1);
            }
            bar.endings = ending != 0 ? ending : bar.endings;
            if (const auto* r = e.getChildByName ("repeat"))
            {
                if (r->getStringAttribute ("direction") == "forward") bar.opens = true;
                else bar.repeats = juce::jlimit (1, 30, r->getIntAttribute ("times", 2) - 1);
            }
            if (const auto* x = e.getChildByName ("ending"); x != nullptr && x->getStringAttribute ("type") != "start") ending = 0;
        }

        void harmony (const Xml& e, int bar, double at)
        {
            const auto* kind = e.getChildByName ("kind");
            const auto* root = e.getChildByName ("root");
            if (kind == nullptr) return;
            auto tone = [] (const Xml& x, const char* step, const char* alter)
            {
                const int a = juce::roundToInt (real (text (&x, alter)));
                return text (&x, step).toUpperCase().substring (0, 1) + juce::String::repeatedString (a < 0 ? "b" : "#", juce::jmin (2, std::abs (a)));
            };
            const auto what = kind->getAllSubText().trim();
            juce::String name = what == "none" ? kind->getStringAttribute ("text") : root != nullptr ? tone (*root, "root-step", "root-alter") : juce::String();
            if (name.isEmpty()) return;
            if (what != "none")
            {
                auto suffix = kind->getStringAttribute ("text");
                if (! kind->hasAttribute ("text") || ! A::parseChord (name + suffix))
                    for (int q = 0; q < A::numChordQualities; ++q) if (kindOf ((A::ChordQuality) q) == what && what != "other") { suffix = A::chordSuffix ((A::ChordQuality) q); break; }
                name << suffix;
                if (const auto* bass = e.getChildByName ("bass")) name << "/" << tone (*bass, "bass-step", "bass-alter");
            }
            std::vector<int> frets;
            if (const auto* f = e.getChildByName ("frame"))
            {
                const int strings = juce::jlimit (1, 12, number (f, "frame-strings", 6));
                frets.assign ((size_t) strings, -1);
                for (auto* n : f->getChildWithTagNameIterator ("frame-note"))
                    if (const int s = number (n, "string", 0), fret = number (n, "fret", -1); s >= 1 && s <= strings && fret >= 0 && fret <= 36) frets[(size_t) (strings - s)] = fret;
            }
            song.chords.push_back ({ bar, juce::jmax (0.0, at), name, frets });
        }

        void direction (const Xml& e, GuitarPro::Bar& bar, int b, double at, int& feel)
        {
            juce::String words;
            double shown = 0.0;
            for (auto* d : e.getChildWithTagNameIterator ("direction-type"))
                for (auto* x : d->getChildIterator())
                {
                    if (x->hasTagName ("rehearsal") && bar.marker.isEmpty()) bar.marker = x->getAllSubText().trim();
                    else if (x->hasTagName ("words")) words << " " << x->getAllSubText().trim().toLowerCase();
                    else if (x->hasTagName ("segno") && song.signs[Form::segno] < 0) song.signs[Form::segno] = b;
                    else if (x->hasTagName ("coda") && song.signs[Form::coda] < 0)   song.signs[Form::coda] = b;
                    else if (x->hasTagName ("metronome"))
                    {
                        const auto unit = text (x, "beat-unit");
                        double quarters = 1.0;
                        for (int i = 0; i < 7; ++i) if (unit == kTypes[i]) quarters = 4.0 / (1 << i);
                        if (x->getChildByName ("beat-unit-dot") != nullptr) quarters *= 1.5;
                        shown = text (x, "per-minute").retainCharacters ("0123456789.").getDoubleValue() * quarters;
                    }
                }
            const auto* sound = e.hasTagName ("sound") ? &e : e.getChildByName ("sound");
            if (sound != nullptr)
            {
                if (sound->getDoubleAttribute ("tempo") > 0.0) shown = sound->getDoubleAttribute ("tempo");
                if (const auto* swing = sound->getChildByName ("swing")) feel = swing->getChildByName ("straight") != nullptr ? 0 : text (swing, "swing-type") == "16th" ? 16 : 8;
                const auto segno = sound->getStringAttribute ("segno"), coda = sound->getStringAttribute ("coda");
                auto second = [&] (Form::Sign one, Form::Sign two) { if (song.signs[one] == b) song.signs[one] = -1; song.signs[two] = b; };
                if (segno.endsWithChar ('2')) second (Form::segno, Form::segnoSegno); else if (segno.isNotEmpty()) song.signs[Form::segno] = b;
                if (coda.endsWithChar ('2')) second (Form::coda, Form::doubleCoda);   else if (coda.isNotEmpty()) song.signs[Form::coda] = b;
                if (sound->hasAttribute ("fine")) song.signs[Form::fine] = b;
                const bool head = sound->getStringAttribute ("dacapo") == "yes", back = sound->hasAttribute ("dalsegno");
                if (sound->hasAttribute ("tocoda")) song.jumps[sound->getStringAttribute ("tocoda").endsWithChar ('2') ? 13u : 12u] = b;
                if (head || back)
                    song.jumps[(size_t) ((head ? 0 : sound->getStringAttribute ("dalsegno").endsWithChar ('2') ? 8 : 4)
                                         + (words.contains ("double coda") ? 2 : words.contains ("coda") ? 1 : words.contains ("fine") ? 3 : 0))] = b;
            }
            if (shown >= 10.0 && shown < 1000.0) song.tempos.push_back ({ b, juce::jmax (0.0, at), juce::roundToInt (shown) });
        }

        void finish (GuitarPro::Track& t, std::vector<Raw>& notes, const std::map<int, juce::String>& clefs, const std::map<int, int>& tuning, int lines, bool grand, bool unpitched)
        {
            t.drums = t.drums || unpitched || std::any_of (clefs.begin(), clefs.end(), [] (auto& c) { return c.second == "PERCUSSION"; });
            // Notation with the same notes as tablature below it: written once, with the tablature's strings.
            int tab = 0, other = 0;
            for (auto& [staff, sign] : clefs) (sign == "TAB" ? tab : other) = staff;
            if (tab > 0 && other > 0)
            {
                std::vector<Raw> kept;
                for (auto& r : notes) if (r.staff != tab) kept.push_back (r);
                if (! kept.empty())
                {
                    for (auto& r : notes)
                        if (r.staff == tab && r.note.string > 0)
                            for (auto& k : kept)
                                if (k.bar == r.bar && std::abs (k.start - r.start) < 1.0e-6 && k.note.pitch == r.note.pitch && k.note.string == 0)
                                {
                                    k.note.string = r.note.string; k.note.fret = r.note.fret;
                                    if (k.note.technique.isNone()) k.note.technique = r.note.technique;
                                    break;
                                }
                    notes = std::move (kept);
                }
                grand = clefs.size() > 2;
            }
            bool strings = false;
            for (auto& r : notes) strings = strings || r.note.string > 0;
            if (! t.drums && (strings || tab > 0 || ! tuning.empty()))
            {
                for (auto it = tuning.rbegin(); it != tuning.rend(); ++it) t.strings.push_back (it->second);
                int most = lines > 0 && tab > 0 ? lines : 0;
                for (auto& r : notes) most = juce::jmax (most, r.note.string);
                if ((int) t.strings.size() < most || t.strings.empty())
                {
                    t.strings = most == 4 ? std::vector<int> { 43, 38, 33, 28 } : most == 5 ? std::vector<int> { 43, 38, 33, 28, 23 }
                                                                                            : std::vector<int> { 64, 59, 55, 50, 45, 40, 35, 30, 25, 20, 15, 10 };
                    t.strings.resize ((size_t) (most <= 5 && most >= 4 ? most : juce::jmax (6, most)));
                    for (auto& r : notes)             // the notes know better
                        if (r.note.string > 0 && r.note.pitch - r.note.fret >= 0) t.strings[(size_t) r.note.string - 1] = r.note.pitch - r.note.fret - t.capo;
                }
                if (t.strings.size() > 12) t.strings.resize (12);
                if (t.program == 0) t.program = t.strings.front() < 50 ? 33 : 25;
            }
            for (auto& r : notes)
                if (r.note.string > (int) t.strings.size()) r.note.string = 0;
            if (grand && t.strings.empty() && ! t.drums) t.clef = "grand";
            else if (t.strings.empty() && ! t.drums && ! clefs.empty()) t.clef = clefs.begin()->second == "F" ? "bass" : "treble";

            juce::StringArray voices;                 // the first is the upper one
            for (auto& r : notes) if (t.clef != "grand") voices.addIfNotAlreadyThere (r.voice);
            std::stable_sort (notes.begin(), notes.end(), [] (auto& a, auto& b) { return a.bar != b.bar ? a.bar < b.bar : a.start < b.start; });
            for (auto& r : notes)
            {
                auto& beats = t.bars[(size_t) r.bar][voices.indexOf (r.voice) > 0 ? 1u : 0u];
                if (beats.empty() || std::abs (beats.back().start - r.start) > 1.0e-6 || std::abs (beats.back().length - r.length) > 1.0e-6)
                {
                    beats.emplace_back();
                    beats.back().start = r.start; beats.back().length = r.length;
                }
                if (! r.words.isEmpty() && beats.back().words.isEmpty()) beats.back().words = r.words;
                beats.back().notes.push_back (std::move (r.note));
            }
            song.tracks.push_back (std::move (t));
        }
    };
}

juce::String toMusicXml (const Sheet& sheet)
{
    Writer w { sheet };
    Ticks unit = kQuarter;
    for (auto& b : sheet.bars) unit = std::gcd (unit, b.length);
    for (auto& p : sheet.parts)
        for (auto& s : p.staves)
            for (auto& b : s.bars)
                for (auto& v : b.voices)
                    for (auto& x : v.symbols) unit = std::gcd (unit, std::gcd (x.length, x.start - b.bar.start));
    w.unit = juce::jmax ((Ticks) 1, unit);

    Xml score ("score-partwise");
    score.setAttribute ("version", "4.0");
    if (sheet.title.isNotEmpty()) add (*add (score, "work"), "work-title", sheet.title);
    auto* id = add (score, "identification");
    if (sheet.artist.isNotEmpty()) add (*id, "creator", sheet.artist)->setAttribute ("type", "composer");
    add (*add (*id, "encoding"), "software", "Aerion DAW");
    auto* list = add (score, "part-list");
    int number = 0;
    for (auto& p : sheet.parts)
    {
        const auto name = "P" + juce::String (++number);
        auto* s = add (*list, "score-part");
        s->setAttribute ("id", name);
        add (*s, "part-name", p.name);
        std::set<int> drums;
        if (p.instrument.drums) for (auto& n : p.notes) drums.insert (n.pitch);
        auto instrument = [&] (const juce::String& key, const juce::String& called) { auto* i = add (*s, "score-instrument"); i->setAttribute ("id", key); add (*i, "instrument-name", called); };
        auto midi = [&] (const juce::String& key, int channel, int program, int pitch)
        {
            auto* m = add (*s, "midi-instrument");
            m->setAttribute ("id", key);
            add (*m, "midi-channel", channel); add (*m, "midi-program", program + 1);
            if (pitch >= 0) add (*m, "midi-unpitched", pitch + 1);
        };
        if (drums.empty())
        {
            const int channel = (number - 1) % 15 + 1;
            instrument (name + "-I1", p.name);
            midi (name + "-I1", p.instrument.drums ? 10 : channel >= 10 ? channel + 1 : channel, p.program(), -1);
        }
        for (int d : drums) instrument (name + "-I" + juce::String (d), drumSign (d).name != nullptr ? juce::String (drumSign (d).name) : "Drum " + juce::String (d));
        for (int d : drums) midi (name + "-I" + juce::String (d), 10, 0, d);
    }
    number = 0;
    for (auto& p : sheet.parts)
    {
        ++number;
        auto* e = add (score, "part");
        e->setAttribute ("id", "P" + juce::String (number));
        w.part (*e, p, number);
    }
    Xml::TextFormat format;
    format.dtd = "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">";
    format.lineWrapLength = 100000;
    return score.toString (format);
}

std::optional<GuitarPro::Song> readMusicXml (const juce::MemoryBlock& data, juce::String& problem)
{
    constexpr juce::int64 most = 256 << 20;
    juce::MemoryBlock plain;
    const auto* bytes = static_cast<const char*> (data.getData());
    if (data.getSize() > 4 && bytes[0] == 'P' && bytes[1] == 'K')      // .mxl: a zip with a list of what is in it
    {
        juce::MemoryInputStream in (data, false);
        juce::ZipFile zip (in);
        auto take = [&] (int i)
        {
            const auto* entry = zip.getEntry (i);
            if (entry == nullptr || entry->uncompressedSize > most) return juce::MemoryBlock();
            juce::MemoryBlock out;
            if (std::unique_ptr<juce::InputStream> s { zip.createStreamForEntry (i) }) s->readIntoMemoryBlock (out, (juce::pointer_sized_int) most);
            return out;
        };
        int index = -1;
        if (const auto list = juce::parseXML (take (zip.getIndexOfFileName ("META-INF/container.xml")).toString()))
            if (const auto* roots = list->getChildByName ("rootfiles"))
                if (const auto* root = roots->getChildByName ("rootfile")) index = zip.getIndexOfFileName (root->getStringAttribute ("full-path"));
        for (int i = 0; i < zip.getNumEntries() && index < 0; ++i)
            if (const auto name = zip.getEntry (i)->filename; name.endsWithIgnoreCase ("xml") && ! name.startsWith ("META-INF")) index = i;
        plain = take (index);
    }
    else plain = data;

    auto xml = juce::parseXML (juce::String::createStringFromData (plain.getData(), (int) plain.getSize()));
    if (xml == nullptr) { problem = "The file is damaged, or is not MusicXML."; return {}; }
    if (! xml->hasTagName ("score-partwise") && ! xml->hasTagName ("score-timewise")) { problem = "The file is not a MusicXML score."; return {}; }
    Reader r;
    if (! r.read (*Reader::byPart (std::move (xml)))) { problem = "The MusicXML file has no bars."; return {}; }
    return std::move (r.song);
}
}
