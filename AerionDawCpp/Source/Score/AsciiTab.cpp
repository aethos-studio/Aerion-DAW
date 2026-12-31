#include "Sheet.h"
#include <numeric>

namespace Aerion::Score
{
namespace
{
    struct DrumLine { const char* label; std::vector<int> pitches; const char* signs; };   // one sign for each pitch
    const std::vector<DrumLine>& drumLines()
    {
        static const std::vector<DrumLine> lines {
            { "CC", { 49, 57 }, "xX" }, { "RD", { 51, 59, 53 }, "xXb" }, { "HH", { 42, 46 }, "xo" }, { "T1", { 48, 50 }, "oO" }, { "T2", { 45, 47 }, "oO" },
            { "SD", { 38, 40, 37 }, "oOx" }, { "FT", { 41, 43 }, "oO" }, { "BD", { 36, 35 }, "oO" }, { "HF", { 44 }, "x" } };
        return lines;
    }

    juce::String label (int pitch, bool highest)
    {
        static constexpr const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const juce::String n (names[pitch % 12]);
        return highest ? n.toLowerCase() : n;
    }
}

juce::String toAsciiTab (const Sheet& sheet)
{
    juce::String out;
    if (sheet.title.isNotEmpty())  out << sheet.title << "\n";
    if (sheet.artist.isNotEmpty()) out << "by " << sheet.artist << "\n";
    if (! sheet.tempos.empty())    out << "Tempo: " << sheet.tempos.front().bpm << "\n";
    bool any = false;
    for (auto& p : sheet.parts)
    {
        const auto strings = p.instrument.strings;
        if (strings.empty() && ! p.instrument.drums) continue;

        // Which lines there are, from the top.
        std::vector<int> lineOf (128, -1);
        std::vector<juce::String> labels;
        std::vector<char> signOf (128, 'o');
        if (p.instrument.drums)
        {
            std::set<int> used;
            for (auto& n : p.notes) used.insert (n.pitch);
            for (auto& d : drumLines())
            {
                if (std::none_of (d.pitches.begin(), d.pitches.end(), [&] (int x) { return used.count (x) > 0; })) continue;
                for (size_t i = 0; i < d.pitches.size(); ++i) { lineOf[(size_t) d.pitches[i]] = (int) labels.size(); signOf[(size_t) d.pitches[i]] = d.signs[i]; }
                labels.push_back (d.label);
            }
            for (int x : used) if (lineOf[(size_t) x] < 0) { lineOf[(size_t) x] = (int) labels.size(); labels.push_back (juce::String (x).paddedLeft ('0', 2)); }
        }
        else for (int s = (int) strings.size(); --s >= 0;) labels.push_back (label (strings[(size_t) s], s + 1 == (int) strings.size() && strings.size() > 4));
        if (labels.empty()) continue;
        any = true;
        int margin = 1;
        for (auto& l : labels) margin = juce::jmax (margin, l.length());

        out << "\nTrack: " << p.name << "\n";
        if (! strings.empty()) out << "Tuning: " << tuningText (strings) << "\n";
        if (p.instrument.capo > 0) out << "Capo: " << p.instrument.capo << "\n";

        struct Block { std::vector<juce::String> lines; juce::String above, section; int numerator = 4, denominator = 4; };
        std::vector<Block> blocks;
        for (int b = 0; b < (int) sheet.bars.size(); ++b)
        {
            const auto& bar = sheet.bars[(size_t) b];
            const auto& form = sheet.form[(size_t) b];
            std::map<Ticks, std::vector<juce::String>> events;
            for (auto& staff : p.staves)
                for (auto& voice : staff.bars[(size_t) b].voices)
                    for (auto& s : voice.symbols)
                    {
                        if (s.isRest() || s.tiedBack) continue;
                        auto& texts = events[s.start - bar.start];
                        texts.resize (labels.size());
                        for (int i : s.notes)
                        {
                            const auto& n = p.notes[(size_t) staff.notes[(size_t) i]];
                            const int line = p.instrument.drums ? lineOf[(size_t) n.pitch] : n.string < 0 ? -1 : (int) strings.size() - 1 - n.string;
                            if (line < 0) continue;
                            if (p.instrument.drums) { texts[(size_t) line] = juce::String::charToString ((juce::juce_wchar) signOf[(size_t) n.pitch]); continue; }
                            const auto& t = n.technique;
                            juce::String x = n.dead ? juce::String ("x") : juce::String (n.fret);
                            if (t.harmonic != Harmonic::none) x = "<" + x + ">"; else if (t.ghost) x = "(" + x + ")";
                            float top = 0.0f;
                            for (auto& c : t.bend) top = juce::jmax (top, c.semitones);
                            if (top >= 0.5f) x << "b" << (n.fret + juce::roundToInt (top));
                            if (t.vibrato > 0) x << "~";
                            if (n.next >= 0 && t.hammer) x << (p.notes[(size_t) n.next].pitch >= n.pitch ? "h" : "p");
                            else if (n.next >= 0 && t.slideTo != SlideTo::none) x << (p.notes[(size_t) n.next].pitch >= n.pitch ? "/" : "\\");
                            texts[(size_t) line] = x;
                        }
                    }

            Ticks step = bar.length;
            int widest = 1;
            auto width = [] (auto& texts) { int w = 1; for (auto& x : texts) w = juce::jmax (w, x.length()); return w; };
            for (auto& [at, texts] : events) { step = std::gcd (step, at); widest = juce::jmax (widest, width (texts)); }
            step = juce::jmax ((Ticks) 1, step);
            const auto steps = (int) (bar.length / step);
            int cell = (8 + steps - 1) / steps;           // characters for each step, so that every text has room
            for (auto it = events.begin(); it != events.end(); ++it)
            {
                const auto gap = (int) (((std::next (it) != events.end() ? std::next (it)->first : bar.length) - it->first) / step);
                cell = juce::jmax (cell, (width (it->second) + gap) / juce::jmax (1, gap));
            }
            const bool even = steps * cell <= 96;
            if (! even) cell = widest + 1;
            Block block;
            block.numerator = bar.numerator; block.denominator = bar.denominator;
            block.lines.assign (labels.size(), "-");
            int column = 1;
            Ticks last = 0;
            auto advance = [&] (Ticks to)
            {
                column += even ? (int) ((to - last) / step) * cell : to > last ? juce::jmax (cell, (int) ((to - last) * 4 / kQuarter) * 2) : 0;
                for (auto& l : block.lines) l = l.paddedRight ('-', column);
                last = to;
            };
            for (auto& [at, texts] : events)
            {
                advance (at);
                for (size_t i = 0; i < texts.size(); ++i) block.lines[i] << texts[i];
            }
            advance (bar.length);
            // Repeat signs: two stars beside the bar line.
            const size_t middle = labels.size() / 2;
            auto star = [&] (bool left) { for (size_t i = 0; i < labels.size(); ++i) { const auto c = i + 1 == middle || i == middle ? "*" : "|"; block.lines[i] = left ? c + block.lines[i] : block.lines[i] + c; } };
            if (form.opens) star (true);
            if (form.repeats > 0) star (false);
            for (int k = 0; k < 9; ++k) if (form.endings >> k & 1) block.above << (k + 1) << ".";
            if (form.repeats > 1) block.above << " x" << (form.repeats + 1);
            for (int k = 0; k < 5; ++k) if (sheet.signs[(size_t) k] == b) block.above << " " << juce::StringArray { "Coda", "Double Coda", "Segno", "Segno Segno", "Fine" }[k];
            for (int k = 0; k < 14; ++k) if (sheet.jumps[(size_t) k] == b) block.above << " " << Form::jumpName (k);
            for (auto& m : sheet.sections) if (m.at >= bar.start && m.at < bar.end()) block.section = m.text;
            blocks.push_back (std::move (block));
        }

        for (size_t first = 0; first < blocks.size();)
        {
            const auto& f = blocks[first];
            if (f.section.isNotEmpty()) out << "\n[" << f.section << "]";
            const bool time = first == 0 ? f.numerator != 4 || f.denominator != 4 : f.numerator != blocks[first - 1].numerator || f.denominator != blocks[first - 1].denominator;
            if (time) out << "\nTime: " << f.numerator << "/" << f.denominator;
            size_t last = first;
            int width = margin + 1 + f.lines[0].length() + 1;
            while (last + 1 < blocks.size())
            {
                const auto& n = blocks[last + 1];
                if (n.section.isNotEmpty() || n.numerator != f.numerator || n.denominator != f.denominator || width + n.lines[0].length() + 1 > 90) break;
                width += n.lines[0].length() + 1;
                ++last;
            }
            juce::String above;
            int at = margin + 1;
            for (size_t b = first; b <= last; ++b)
            {
                if (blocks[b].above.isNotEmpty()) above = above.paddedRight (' ', at) + (above.length() > at ? " " : "") + blocks[b].above.trim();
                at += blocks[b].lines[0].length() + 1;
            }
            out << "\n" << (above.isNotEmpty() ? above + "\n" : juce::String());
            for (size_t i = 0; i < labels.size(); ++i)
            {
                out << labels[i].paddedRight (' ', margin) << "|";
                for (size_t b = first; b <= last; ++b) out << blocks[b].lines[i] << "|";
                out << "\n";
            }
            first = last + 1;
        }
    }
    return any ? out : juce::String();
}

//== Reading ===================================================================
namespace
{
    struct Line { juce::String label, body; int offset = 0; };       // offset: where the body starts in the text

    /** "e|--3--|" or "|--3--|" or "--3--|--". */
    std::optional<Line> tabLine (const juce::String& raw)
    {
        const auto text = raw.trimEnd();
        int at = 0;
        while (at < text.length() && text[at] == ' ') ++at;
        const int labelAt = at;
        while (at < text.length() && at - labelAt < 4 && (juce::CharacterFunctions::isLetterOrDigit (text[at]) || text[at] == '#')) ++at;
        auto label = text.substring (labelAt, at);
        int body = at;
        while (body < text.length() && text[body] == ' ') ++body;
        if (body >= text.length()) return {};
        if (text[body] == '|' || text[body] == ':') ++body;
        else if (text[body] != '-') return {};
        else if (label.isNotEmpty() && label.retainCharacters ("0123456789").isNotEmpty()) { body = labelAt; label.clear(); }   // it starts with a fret
        Line l { label, text.substring (body), body };
        if (const int end = l.body.lastIndexOfAnyOf ("|-*"); end >= 0) l.body = l.body.substring (0, end + 1);          // "x2" behind the last bar line
        int dashes = 0, strange = 0;
        for (auto c = l.body.getCharPointer(); ! c.isEmpty();)
        {
            const auto x = c.getAndAdvance();
            if (x == '-' || x == '|') ++dashes;
            else if (! juce::String ("0123456789hpbrstvxXoO/\\~()<>[]*:.=^ TPMSgfFB+").containsChar (x)) ++strange;
        }
        if (dashes < 3 || strange > 0 || dashes * 3 < l.body.length()) return {};
        return l;
    }

    int pitchClass (const juce::String& name)
    {
        if (name.isEmpty() || name.length() > 2) return -1;
        const int s = juce::String ("CDEFGAB").indexOfChar (name.toUpperCase()[0]);
        static constexpr int of[] { 0, 2, 4, 5, 7, 9, 11 };
        if (s < 0) return -1;
        if (name.length() == 2 && name[1] != '#' && name[1] != 'b') return -1;
        return (of[s] + (name.length() < 2 ? 0 : name[1] == '#' ? 1 : -1) + 12) % 12;
    }

    const DrumLine* drumLine (const juce::String& label)
    {
        static const std::map<juce::String, int> others { { "C", 0 }, { "CR", 0 }, { "C1", 0 }, { "R", 1 }, { "RC", 1 }, { "RI", 1 }, { "H", 2 }, { "CH", 2 }, { "OH", 2 }, { "HT", 3 }, { "T", 3 }, { "MT", 4 },
                                                         { "S", 5 }, { "SN", 5 }, { "LT", 6 }, { "F", 6 }, { "T3", 6 }, { "B", 7 }, { "K", 7 }, { "KD", 7 }, { "BA", 7 }, { "FH", 8 }, { "HP", 8 } };
        const auto l = label.toUpperCase();
        for (auto& d : drumLines()) if (l == d.label) return &d;
        const auto it = others.find (l);
        return it != others.end() ? &drumLines()[(size_t) it->second] : nullptr;
    }

    struct Group { std::vector<Line> lines; juce::String above; };
    bool isDrums (const Group& g)
    {
        int named = 0, sure = 0;
        for (auto& l : g.lines)
        {
            const bool number = l.label.length() == 2 && l.label.containsOnly ("0123456789");
            named += drumLine (l.label) != nullptr || number;
            sure += (l.label.length() == 2 && pitchClass (l.label) < 0);
        }
        return named == (int) g.lines.size() && sure > 0;
    }
}

bool looksLikeTab (const juce::String& text)
{
    int run = 0, bars = 0;
    for (auto& l : juce::StringArray::fromLines (text))
    {
        const auto t = tabLine (l);
        run = t ? run + 1 : 0;
        bars += t && t->body.containsChar ('|');
        if (run >= 4 && bars >= 4) return true;
    }
    return false;
}

std::optional<GuitarPro::Song> readAsciiTab (const juce::String& text, juce::String& problem)
{
    GuitarPro::Song song;
    song.showDynamics = false;
    int bpm = 120, numerator = 4, denominator = 4, capo = 0;
    std::vector<int> tuning;               // the one the text names, highest first
    juce::String trackName, section, above;
    bool newTrack = true, title = false;
    struct Building { GuitarPro::Track track; bool drums = false; };
    std::vector<Building> tracks;
    Group group;

    auto barsOf = [&] (const Group& g) -> bool
    {
        const bool drums = isDrums (g);
        const int count = (int) g.lines.size();
        if (count < (drums ? 1 : 4) || count > 12) return false;
        std::vector<int> strings;
        if (! drums)
        {
            if ((int) tuning.size() == count) strings = tuning;
            else
            {
                strings = count == 4 ? std::vector<int> { 43, 38, 33, 28 } : count == 5 ? std::vector<int> { 43, 38, 33, 28, 23 } : std::vector<int> { 64, 59, 55, 50, 45, 40, 35, 30, 25, 20, 15, 10 };
                strings.resize ((size_t) count);
                for (int i = 0; i < count; ++i)
                    if (const int c = pitchClass (g.lines[(size_t) i].label); c >= 0)
                    {
                        const int off = ((c - strings[(size_t) i]) % 12 + 18) % 12 - 6;
                        strings[(size_t) i] += off;
                    }
            }
        }
        if (newTrack || tracks.empty() || tracks.back().drums != drums || (! drums && (int) tracks.back().track.strings.size() != count))
        {
            Building b;
            b.drums = b.track.drums = drums;
            b.track.strings = strings;
            b.track.capo = drums ? 0 : capo;
            b.track.program = drums ? 0 : ! strings.empty() && strings.front() < 50 ? 33 : 25;
            b.track.name = trackName.isNotEmpty() ? trackName : drums ? juce::String ("Drums") : juce::String (b.track.program == 33 ? "Bass" : "Guitar");
            tracks.push_back (std::move (b));
            newTrack = false;
        }
        auto& track = tracks.back().track;

        int width = 0;
        for (auto& l : g.lines) width = juce::jmax (width, l.body.length());
        auto at = [&] (int line, int column) { const auto& b = g.lines[(size_t) line].body; return column < b.length() ? b[column] : (juce::juce_wchar) '-'; };
        auto isBar = [&] (int column) { int n = 0; for (int i = 0; i < count; ++i) n += at (i, column) == '|'; return n * 2 >= count && n > 0; };
        // Between a doubled line and the stars of a repeat, some strings have a line and some a star.
        auto stars = [&] (int column) { int n = 0; for (int i = 0; i < count; ++i) { const auto c = at (i, column); n += c == '*' || c == ':' || (c == 'o' && ! drums); } return n >= 1 && n <= 2; };

        int from = 0;
        bool opens = false;
        for (int column = 0; column <= width; ++column)
        {
            if (column < width && ! isBar (column)) continue;
            // "|*" and "||" together are one doubled line: a repeat starts or ends here.
            const bool starred = column < width && stars (column);
            if (starred && column == from) { opens = true; from = column + 1; continue; }
            int a = from, z = column;
            from = column + 1;
            if (z <= a) { continue; }
            if (stars (a) && z - a > 1) { opens = true; ++a; }
            const bool inside = ! starred && z - a > 1 && stars (z - 1), closes = starred || inside;
            if (inside) --z;
            if (z - a < 2)                       // only the stars stood here
            {
                if (z - a == 1 && stars (a)) { if (! track.bars.empty() && column + 1 >= width) song.bars[track.bars.size() - 1].repeats = 1; else opens = true; }
                continue;
            }
            const size_t index = track.bars.size();
            track.bars.emplace_back();
            if (song.bars.size() <= index)
            {
                GuitarPro::Bar bar;
                bar.numerator = numerator; bar.denominator = denominator;
                bar.opens = opens; bar.repeats = closes ? 1 : 0;
                bar.marker = std::exchange (section, {});
                song.bars.push_back (bar);
            }
            opens = false;
            auto& bar = song.bars[index];
            // "1." above a bar is an ending, "x3" how often it is played.
            const int offset = g.lines.front().offset;
            const auto signs = g.above.substring (juce::jmax (0, a + offset - 1), z + offset);
            for (int i = 0; i + 1 < signs.length(); ++i)
                if (signs[i] >= '1' && signs[i] <= '8' && signs[i + 1] == '.' && ! juce::CharacterFunctions::isDigit (i > 0 ? signs[i - 1] : (juce::juce_wchar) 'a')) bar.endings |= 1 << (signs[i] - '1');
                else if (signs[i] == 'x' && signs[i + 1] >= '2' && signs[i + 1] <= '9' && bar.repeats > 0) bar.repeats = signs[i + 1] - '1';

            // The notes, by the column they start in.
            std::map<int, std::vector<GuitarPro::Note>> found;
            for (int i = 0; i < count; ++i)
            {
                GuitarPro::Note* before = nullptr;
                for (int c = a; c < z; ++c)
                {
                    const auto x = at (i, c);
                    if (x == '-' || x == ' ') continue;
                    if (drums)
                    {
                        const auto* d = drumLine (g.lines[(size_t) i].label);
                        if (x != 'x' && x != 'X' && x != 'o' && x != 'O' && x != 'b' && x != 'g') continue;
                        GuitarPro::Note n;
                        n.string = 0;
                        n.pitch = d == nullptr ? g.lines[(size_t) i].label.getIntValue() : d->pitches.front();
                        if (d != nullptr) if (const int k = juce::String (d->signs).indexOfChar (x); k >= 0) n.pitch = d->pitches[(size_t) k];
                        if (n.pitch >= 0 && n.pitch < 128) found[c].push_back (n);
                        continue;
                    }
                    auto& t = [&]() -> Technique& { static Technique none; none = {}; return before != nullptr ? before->technique : none; }();
                    if (x == 'h' || x == 'p') { t.hammer = true; continue; }
                    if (x == '/' || x == 's') { if (before != nullptr && c + 1 < z && juce::CharacterFunctions::isDigit (at (i, c + 1))) t.slideTo = SlideTo::shift; else t.slideOut = SlideOut::up; continue; }
                    if (x == '\\')            { if (before != nullptr && c + 1 < z && juce::CharacterFunctions::isDigit (at (i, c + 1))) t.slideTo = SlideTo::shift; else t.slideOut = SlideOut::down; continue; }
                    if (x == '~' || x == 'v') { t.vibrato = 1; continue; }
                    auto digits = [&] (int& column2) { int n = 0, used = 0; while (column2 < z && used < 2 && juce::CharacterFunctions::isDigit (at (i, column2)) && n * 10 + (int) (at (i, column2) - '0') <= 36) { n = n * 10 + (int) (at (i, column2++) - '0'); ++used; } return used > 0 ? n : -1; };
                    if (x == 'b' || x == 'r')
                    {
                        int next = c + 1;
                        const bool open = next < z && at (i, next) == '(';
                        if (open) ++next;
                        const int target = digits (next);
                        if (open && next < z && at (i, next) == ')') ++next;
                        if (x == 'b' && before != nullptr) t.bend = { { 0, 0.0f }, { 60, (float) juce::jlimit (1, 5, target > before->fret ? target - before->fret : 2) } };
                        if (x == 'r' && before != nullptr && t.bend.size() == 2) { const float top = t.bend[1].semitones; t.bend = { { 0, 0.0f }, { 30, top }, { 60, 0.0f } }; }
                        c = next - 1;
                        continue;
                    }
                    const bool harmonic = x == '<' || x == '[', ghost = x == '(', dead = x == 'x' || x == 'X';
                    int next = c + (harmonic || ghost ? 1 : 0);
                    const int fret = dead ? 0 : digits (next);
                    if (fret < 0) continue;
                    if (dead) ++next;
                    if ((harmonic || ghost) && next < z && juce::String (">])").containsChar (at (i, next))) ++next;
                    GuitarPro::Note n;
                    n.string = i + 1; n.fret = fret; n.dead = dead;
                    n.technique.ghost = ghost;
                    if (harmonic) n.technique.harmonic = Harmonic::natural;
                    // Kept apart until the bar is read: a later sign may still belong to it.
                    auto& list = found[c];
                    list.reserve ((size_t) count);
                    list.push_back (n);
                    before = &list.back();
                    c = next - 1;
                }
            }
            if (found.empty()) continue;

            // Tablature shows when only by its spacing: the simplest grid the columns lie on.
            std::vector<int> columns;
            for (auto& [c, notes] : found) columns.push_back (c - a);
            const double quarters = bar.length();
            const int size = z - a;
            std::vector<double> starts;
            double best = 1.0e9;
            for (const double fine : { 1.0, 2.0, 4.0, 3.0, 8.0, 6.0 })
            {
                const double steps = quarters * fine;
                if (std::abs (steps - std::round (steps)) > 1.0e-6) continue;
                for (int lead : { 1, 0, 2, 3 })
                for (int slack : { 0, 1, 2, 3, -1 })        // the last dashes are often left out, or one is added
                {
                    if (lead > columns.front() || size - lead < 2) continue;
                    double worst = 0.0;
                    std::vector<double> places;
                    for (int c : columns)
                    {
                        const double place = (c - lead) * steps / (size - lead + slack), near = std::round (place);
                        worst = juce::jmax (worst, std::abs (place - near));
                        if (! places.empty() && near / fine <= places.back() + 1.0e-9) worst += 10.0;
                        places.push_back (near / fine);
                    }
                    if (places.back() >= quarters - 1.0e-9) worst += 10.0;
                    const double cost = worst + (lead == 1 ? 0.0 : 0.01) + std::abs (slack) * 0.012 + fine * 0.002;
                    if (cost < best - 1.0e-9 && (best > 0.12 || cost < best - 0.08)) { best = cost; starts = places; }
                }
            }
            if (starts.empty() || best > 5.0)       // too crowded for any: evenly
            {
                starts.clear();
                for (size_t i = 0; i < columns.size(); ++i) starts.push_back (quarters * (double) i / (double) columns.size());
            }
            size_t i = 0;
            for (auto& [c, notes] : found)
            {
                GuitarPro::Beat beat;
                beat.start = starts[i];
                beat.length = (i + 1 < starts.size() ? starts[i + 1] : quarters) - starts[i];
                beat.notes = notes;
                track.bars.back()[0].push_back (std::move (beat));
                ++i;
            }
        }
        return true;
    };

    auto flush = [&] { if (! group.lines.empty()) barsOf (group); group = {}; };
    for (auto& raw : juce::StringArray::fromLines (text))
    {
        if (auto l = tabLine (raw))
        {
            if (group.lines.empty()) group.above = std::exchange (above, {});
            group.lines.push_back (std::move (*l));
            continue;
        }
        flush();
        above = raw;
        const auto line = raw.trim();
        if (line.isEmpty()) continue;
        auto value = [&] (const char* name) { return line.startsWithIgnoreCase (name) ? line.fromFirstOccurrenceOf (":", false, false).trim() : juce::String(); };
        if (const auto v = value ("Track:"); v.isNotEmpty())       { trackName = v; newTrack = true; capo = 0; tuning.clear(); numerator = denominator = 4; }
        else if (const auto w = value ("Tuning:"); w.isNotEmpty())
        {
            tuning = parseTuning (w);
            std::reverse (tuning.begin(), tuning.end());
        }
        else if (const auto c = value ("Capo:"); c.isNotEmpty())   capo = juce::jlimit (0, 24, c.retainCharacters ("0123456789").getIntValue());
        else if (const auto s = value ("Tempo:"); s.isNotEmpty())  { if (const int n = s.retainCharacters ("0123456789").getIntValue(); n >= 10 && n < 1000) bpm = n; }
        else if (const auto m = value ("Time:"); m.isNotEmpty())
        {
            const int up = m.upToFirstOccurrenceOf ("/", false, false).getIntValue(), low = m.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if (up >= 1 && up <= 64 && low >= 1 && low <= 64 && juce::isPowerOfTwo (low)) { numerator = up; denominator = low; }
        }
        else if (line.startsWithChar ('[') && line.endsWithChar (']') && line.length() < 60) section = line.substring (1, line.length() - 1);
        else if (tracks.empty() && ! title) { song.title = line; title = true; }
        else if (tracks.empty() && song.artist.isEmpty() && line.startsWithIgnoreCase ("by ")) song.artist = line.substring (3).trim();
    }
    flush();
    if (tracks.empty() || song.bars.empty()) { problem = "No tablature was found in the text."; return {}; }
    for (auto& t : tracks) { t.track.bars.resize (song.bars.size()); song.tracks.push_back (std::move (t.track)); }
    song.tempos.push_back ({ 0, 0.0, bpm });
    return song;
}
}
