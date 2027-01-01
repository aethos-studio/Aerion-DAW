#include "GuitarPro.h"
#include "Sheet.h"

namespace Aerion::GuitarPro
{
namespace
{
    struct Damaged {};

    struct Reader
    {
        const juce::uint8* data;
        size_t size, at = 0;
        int version = 0;                  // 300, 400, 406, 500, 510
        Song song;
        std::vector<int> programs;

        //== Pieces
        void need (size_t n) const        { if (n > size - at) throw Damaged(); }
        void skip (size_t n)              { need (n); at += n; }
        int u8()                          { need (1); return data[at++]; }
        int i8()                          { return (juce::int8) u8(); }
        int i16()                         { need (2); at += 2; return (juce::int16) juce::ByteOrder::littleEndianShort (data + at - 2); }
        int i32()                         { need (4); at += 4; return (int) juce::ByteOrder::littleEndianInt (data + at - 4); }
        int count (int most)              { const int n = i32(); if (n < 0 || n > most) throw Damaged(); return n; }

        juce::String text (size_t n)      // Windows' Western European letters
        {
            need (n);
            static constexpr juce::juce_wchar high[] { 0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
                                                       0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178 };
            juce::String s;
            for (size_t i = 0; i < n && data[at + i] != 0; ++i)
            {
                const auto c = data[at + i];
                s += juce::String::charToString (c >= 0x80 && c < 0xa0 ? high[c - 0x80] : (juce::juce_wchar) c);
            }
            at += n;
            return s;
        }
        juce::String fixedText (size_t room)
        {
            const auto n = (size_t) u8();
            const auto from = at;
            auto s = text (juce::jmin (n, room));
            at = from;
            skip (room);
            return s;
        }
        juce::String longText()           // its length twice
        {
            const int n = count (1 << 20);
            if (n == 0) return {};        // some programs leave the second one out
            return fixedText ((size_t) n - 1);
        }

        //== The file
        void readFile()
        {
            const auto name = fixedText (30);
            if (! name.startsWith ("FICHIER GUITAR PRO v")) throw Damaged();
            const auto number = name.fromLastOccurrenceOf ("v", false, false);
            version = number.upToFirstOccurrenceOf (".", false, false).getIntValue() * 100 + number.fromFirstOccurrenceOf (".", false, false).getIntValue();
            if (version < 300 || version >= 600) throw Damaged();
            const bool five = version >= 500;

            song.title = longText();
            longText();
            song.artist = longText();
            for (int i = 0; i < (five ? 6 : 5); ++i) longText();
            for (int i = count (10000); --i >= 0;) longText();
            const int feel = five ? 0 : u8() != 0 ? 8 : 0;
            if (version >= 400)           // lyrics
            {
                song.lyricTrack = i32() - 1;
                for (int i = 0; i < 5; ++i)
                {
                    const int bar = i32() - 1, length = count (1 << 24);
                    need ((size_t) length);
                    const auto words = juce::String::createStringFromData (data + at, length);
                    at += (size_t) length;
                    if (words.trim().isNotEmpty()) song.lyrics.push_back ({ juce::jmax (0, bar), words });
                }
            }
            if (version > 500) skip (4 + 4 + 11);
            if (five)
            {
                skip (7 * 4 + 2);         // the page
                for (int i = 0; i < 11; ++i) longText();
            }
            const int bpm = i32();
            song.tempos.push_back ({ 0, 0.0, juce::jlimit (10, 999, bpm) });
            if (version > 500) u8();
            const int key = five ? i8() : i32();
            if (five) i32(); else if (version >= 400) u8();

            for (int i = 0; i < 64; ++i) { programs.push_back (i32()); skip (8); }
            if (five)
            {
                for (auto& s : song.signs) { const int n = i16(); s = n > 0 ? n - 1 : -1; }
                for (auto& j : song.jumps) { const int n = i16(); j = n > 0 ? n - 1 : -1; }
                i32();
            }
            const int bars = count (20000), tracks = count (256);
            for (int i = 0; i < bars; ++i) { readBar (i, key); if (! five) song.bars.back().feel = feel; }
            for (int i = 0; i < tracks; ++i) readTrack (i);
            if (five) skip (version == 500 ? 2 : 1);

            for (int b = 0; b < bars; ++b)
                for (auto& t : song.tracks)
                {
                    t.bars.emplace_back();
                    for (int v = 0; v < (five ? 2 : 1); ++v)
                    {
                        double start = 0.0;
                        for (int n = count (1000); --n >= 0;)
                            start += readBeat (t, b, v, start);
                    }
                    if (five && at < size) u8();   // the last one may be missing
                }
            std::stable_sort (song.tempos.begin(), song.tempos.end(), [] (auto& x, auto& y) { return x.bar != y.bar ? x.bar < y.bar : x.beat < y.beat; });
        }

        void readBar (int index, int key)
        {
            const bool five = version >= 500;
            if (five && index > 0) u8();
            Bar b;
            if (index > 0)
            {
                const auto& p = song.bars.back();
                b.numerator = p.numerator; b.denominator = p.denominator; b.key = p.key; b.minor = p.minor;
            }
            else b.key = juce::jlimit (-7, 7, key);

            const int flags = u8();
            if (flags & 1) b.numerator = i8();
            if (flags & 2) b.denominator = i8();
            if (b.numerator < 1 || b.numerator > 64 || ! juce::isPowerOfTwo (b.denominator) || b.denominator < 1 || b.denominator > 64) throw Damaged();
            b.opens = (flags & 4) != 0;
            if (flags & 8) b.repeats = juce::jmax (0, i8() - (five ? 1 : 0));
            auto ending = [&] { if (flags & 16) b.endings = u8(); };
            if (! five) ending();
            if (flags & 32) { b.marker = longText(); skip (4); }
            if (flags & 64) { b.key = juce::jlimit (-7, 7, i8()); b.minor = i8() != 0; }
            if (five)
            {
                ending();
                if (flags & 3) skip (4);
                if ((flags & 16) == 0) u8();
                const int feel = u8();
                b.feel = feel == 1 ? 8 : feel == 2 ? 16 : 0;
            }
            else if (b.endings != 0)      // a count: this ending and those before it that none has taken
            {
                int taken = 0;
                for (auto p = song.bars.rbegin(); p != song.bars.rend() && ! p->opens; ++p) taken |= p->endings;
                b.endings = ((1 << juce::jmin (8, b.endings)) - 1) & ~taken;
            }
            song.bars.push_back (b);
        }

        void readTrack (int index)
        {
            const bool five = version >= 500;
            if (five && (index == 0 || version == 500)) u8();
            Track t;
            t.drums = (u8() & 1) != 0;
            t.name = fixedText (40).trim();
            const int strings = i32();
            if (strings < 0 || strings > 7) throw Damaged();
            for (int i = 0; i < 7; ++i) { const int s = i32(); if (i < strings) t.strings.push_back (juce::jlimit (0, 127, s)); }
            i32();
            const int channel = i32() - 1;
            i32();
            if (juce::isPositiveAndBelow (channel, 64)) t.program = juce::jlimit (0, 127, programs[(size_t) channel]);
            t.drums = t.drums || channel % 16 == 9;
            i32();
            t.capo = juce::jlimit (0, 24, i32());
            const int r = u8(), g = u8(), b = u8();
            t.colour = juce::Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b);
            skip (1);
            if (five)
            {
                skip (2 + 3 + 12 + 12 + 12);
                if (version == 500) skip (2 + 1);
                else { skip (4 + 4); longText(); longText(); }
            }
            song.tracks.push_back (std::move (t));
        }

        double readBeat (Track& track, int bar, int voice, double start)
        {
            const bool five = version >= 500;
            const int flags = u8();
            const int status = flags & 64 ? u8() : 1;   // 0: nothing here, 2: a rest
            const int value = i8();
            if (value < -2 || value > 6) throw Damaged();
            double length = 4.0 / (1 << (value + 2));
            if (flags & 1) length *= 1.5;
            if (flags & 32)
            {
                const int n = i32();
                if (n < 1 || n > 64) throw Damaged();
                int p = 1; while (p * 2 < n) p *= 2;
                if (n > 1) length *= (double) p / n;
            }
            Beat beat;
            if (flags & 2) readChord (beat, (int) track.strings.size());
            if (flags & 4) longText();
            const auto shared = flags & 8 ? readBeatEffects() : Score::Technique();
            if (flags & 16) readMix (bar, start);

            beat.start = start; beat.length = length;
            const int strings = u8();
            for (int s = 1; s <= 7; ++s)
                if (strings & (1 << (7 - s)))
                {
                    if (s > (int) track.strings.size()) throw Damaged();
                    beat.notes.push_back (readNote (s, track.strings[(size_t) s - 1], shared));
                }
            if (five) { const int more = i16(); if (more & 2048) u8(); }
            if (status == 0) return 0.0;
            if (status == 1 && ! beat.notes.empty()) track.bars.back()[(size_t) voice].push_back (std::move (beat));
            return length;
        }

        void readChord (Beat& beat, int strings)
        {
            std::array<int, 7> frets;
            frets.fill (-1);
            if (u8() == 0)
            {
                beat.chord = longText().trim();
                if (i32() == 0) return;
                for (int i = 0; i < 6; ++i) frets[(size_t) i] = i32();
            }
            else if (version >= 400)
            {
                skip (1 + 3 + 3 + 4 + 4 + 1);
                beat.chord = fixedText (22).trim();
                skip (3);
                i32();                    // the first fret of the picture
                for (auto& f : frets) f = i32();
                skip (1 + 5 + 5 + 5 + 7 + 1 + 7 + 1);
            }
            else
            {
                skip (1 + 3 + 5 * 4 + 1);
                beat.chord = fixedText (22).trim();
                skip (3 * 4);
                i32();
                for (int i = 0; i < 6; ++i) frets[(size_t) i] = i32();
                skip (4 + 6 * 4 + 7 + 1);
            }
            for (int i = strings; --i >= 0;) beat.frets.push_back (juce::isPositiveAndBelow (frets[(size_t) i], 37) ? frets[(size_t) i] : -1);
        }

        /** What the file says of a whole chord belongs to each of its notes. */
        Score::Technique readBeatEffects()
        {
            using namespace Score;
            Technique t;
            const int one = u8(), two = version >= 400 ? u8() : 0;
            if (one & 1) t.vibrato = 1;
            if (one & 2) t.vibrato = 2;
            if (version < 400 && (one & 4)) t.harmonic = Harmonic::natural;
            if (version < 400 && (one & 8)) t.harmonic = Harmonic::artificial;
            t.fadeIn = (one & 16) != 0;
            if (one & 32)
            {
                const int kind = u8();
                if (kind >= 1 && kind <= 3) t.hand = (Hand) kind;
                if (version < 400)
                    if (const int dip = i32(); kind == 0 && dip != 0) t.whammy = { { 0, 0.0f }, { 30, (float) -juce::jlimit (0, 600, std::abs (dip)) / 50.0f }, { 60, 0.0f } };
            }
            if (two & 4) t.whammy = readBend();
            if (one & 64)
            {
                const int first = i8(), second = i8();   // 1 (fast) to 6; version 5 has them the other way round
                const int down = version >= 500 ? second : first, up = version >= 500 ? first : second;
                t.stroke = down > 0 ? juce::jmin (6, down) : up > 0 ? -juce::jmin (6, up) : 0;
            }
            if (two & 2) { const int pick = i8(); t.pick = pick == 1 ? -1 : pick == 2 ? 1 : 0; }
            return t;
        }

        Score::Curve readBend()
        {
            Score::Curve c;
            u8(); i32();
            for (int n = count (1000); --n >= 0;)
            {
                const int at = i32(), value = i32();   // 100 is a whole tone
                u8();
                if (c.size() < 64) c.push_back ({ juce::jlimit (0, 60, at), (float) juce::jlimit (-1200, 1200, value) / 50.0f });
            }
            std::stable_sort (c.begin(), c.end(), [] (auto& a, auto& b) { return a.at < b.at; });
            if (std::all_of (c.begin(), c.end(), [] (auto& p) { return p.semitones == 0.0f; })) c.clear();
            return c;
        }

        void readMix (int bar, double beat)
        {
            const bool five = version >= 500;
            u8();
            if (five) skip (version == 500 ? 12 + 2 + 1 + 1 : 16);
            std::array<int, 6> levels;
            for (auto& l : levels) l = i8();
            if (five) longText();
            const int bpm = i32();
            for (int l : levels) if (l >= 0) u8();
            if (bpm >= 0)
            {
                u8();
                if (version > 500) u8();
                if (bpm > 0 && std::none_of (song.tempos.begin(), song.tempos.end(), [&] (auto& t) { return t.bar == bar && std::abs (t.beat - beat) < 1.0e-6 && t.bpm == bpm; }))
                    song.tempos.push_back ({ bar, beat, juce::jlimit (10, 999, bpm) });
            }
            if (version >= 400) u8();
            if (five)
            {
                u8();
                if (version > 500) { longText(); longText(); }
            }
        }

        Note readNote (int string, int open, const Score::Technique& shared)
        {
            using namespace Score;
            const bool five = version >= 500;
            const int flags = u8();
            Note n;
            n.string = string;
            n.technique = shared;
            auto& t = n.technique;
            int type = 1;
            if (flags & 32) type = u8();
            if (! five && (flags & 1)) skip (2);
            if (flags & 16) n.velocity = juce::jlimit (1, 127, 15 + 16 * (i8() - 1));
            if (flags & 32) n.fret = juce::jlimit (0, 99, i8());
            n.tied = type == 2;
            n.dead = type == 3;
            t.ghost = (flags & 4) != 0;
            if (flags & 64) t.accent = 1;
            if (five && (flags & 2)) t.accent = 2;
            if (flags & 128) skip (2);
            if (five)
            {
                if (flags & 1) skip (8);
                u8();
            }
            if (flags & 8)
            {
                const int one = u8(), two = version >= 400 ? u8() : 0;
                if (one & 1) t.bend = readBend();
                t.hammer = (one & 2) != 0;
                t.letRing = (one & 8) != 0;
                if (version < 400 && (one & 4)) t.slideTo = SlideTo::shift;
                if (one & 16)
                {
                    Grace g;
                    const int fret = u8();
                    u8();
                    const int link = u8();
                    u8();                                         // how long: Aerion's own length is used
                    const int extra = five ? u8() : 0;
                    g.dead = fret == 255 || (extra & 1) != 0;
                    g.onBeat = (extra & 2) != 0;
                    g.step = g.dead ? 0 : juce::jlimit (-36, 36, fret - n.fret);
                    g.link = link >= 1 && link <= 3 ? (GraceLink) link : GraceLink::none;
                    t.grace = g;
                }
                t.staccato = (two & 1) != 0;
                t.palmMute = (two & 2) != 0;
                if (two & 4) { const int s = u8(); t.tremolo = s <= 1 ? 8 : s == 2 ? 16 : 32; }
                if (two & 8)
                {
                    const int s = i8();
                    if (five)
                    {
                        t.slideTo  = s & 1 ? SlideTo::shift : s & 2 ? SlideTo::legato : SlideTo::none;
                        t.slideOut = s & 4 ? SlideOut::down : s & 8 ? SlideOut::up : SlideOut::none;
                        t.slideIn  = s & 16 ? SlideIn::below : s & 32 ? SlideIn::above : SlideIn::none;
                    }
                    else if (s == 1 || s == 2)   t.slideTo = (SlideTo) s;
                    else if (s == 3 || s == 4)   t.slideOut = (SlideOut) (s - 2);
                    else if (s == -1 || s == -2) t.slideIn = (SlideIn) -s;
                }
                if (two & 16)
                {
                    const int kind = i8();
                    t.harmonic = kind == 1 ? Harmonic::natural : kind == 3 ? Harmonic::tapped : kind == 4 ? Harmonic::pinch : kind == 5 ? Harmonic::semi : Harmonic::artificial;
                    if (five && kind == 2)   // the note that sounds: its name, sharp or flat, and octaves up
                    {
                        const int name = u8(), sign = i8(), octaves = u8();
                        const int above = ((name + sign - open - n.fret) % 12 + 12) % 12;
                        t.harmonicLift = octaves == 1 || octaves == 2 ? above + 12 * octaves : 12;
                    }
                    if (five && kind == 3) { const int at = u8() - n.fret; t.harmonicLift = at == 7 || at == 19 ? 19 : at == 5 ? 24 : 12; }
                    if (! five) t.harmonicLift = kind == 15 ? 24 : kind == 17 ? 19 : 0;
                }
                if (two & 32)
                {
                    const int fret = i8(), speed = i8();
                    if (fret != n.fret) t.trill = Trill { juce::jlimit (-24, 24, fret - n.fret), speed <= 1 ? 16 : speed == 2 ? 32 : 64 };
                }
                if (two & 64) t.vibrato = juce::jmax (1, t.vibrato);
            }
            return n;
        }
    };
}

bool isFile (const juce::File& f)         { return f.hasFileExtension ("gp3;gp4;gp5;gpx;gp"); }

bool isScoreFile (const juce::File& f)
{
    if (isFile (f) || f.hasFileExtension ("musicxml;mxl")) return true;
    if (! f.hasFileExtension ("xml;tab;txt") || ! f.existsAsFile()) return false;
    juce::FileInputStream in (f);
    if (! in.openedOk()) return false;
    juce::MemoryBlock start;
    in.readIntoMemoryBlock (start, 65536);
    const auto text = juce::String::createStringFromData (start.getData(), (int) start.getSize());
    return f.hasFileExtension ("xml") ? text.contains ("<score-partwise") || text.contains ("<score-timewise") : Score::looksLikeTab (text);
}

std::optional<Song> read (const juce::MemoryBlock& data, juce::String& problem)
{
    if (isPacked (data)) return readPacked (data, problem);
    Reader r { static_cast<const juce::uint8*> (data.getData()), data.getSize() };
    try
    {
        r.readFile();
        r.song.unread = r.size - r.at;
        return std::move (r.song);
    }
    catch (const Damaged&)
    {
        problem = r.version == 0 ? "This is not a Guitar Pro file." : "The Guitar Pro file is damaged, or Aerion cannot read this kind yet.";
        return {};
    }
}

Score::Form Song::form() const
{
    Score::Form f;
    for (auto& b : bars) f.bars.push_back ({ b.numerator, b.denominator, b.opens, b.repeats, b.endings });
    f.signs = signs;
    f.jumps = jumps;
    return f;
}
std::vector<int> Song::order() const   { return form().order(); }
}
