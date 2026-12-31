// The Score's parts that need no screen: note values, voices, spelling,
// fingering, and reading Guitar Pro files.

#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../ProjectData.h"
#include "../Score/ScoreTrack.h"
#include "../Score/GuitarPro.h"

namespace
{
    namespace te = tracktion;
    using namespace Aerion::Score;

    std::vector<Bar> barsOf (int count, int num = 4, int den = 4)
    {
        std::vector<Bar> bars;
        for (int i = 0; i < count; ++i)
        {
            Bar b;
            b.numerator = num; b.denominator = den; b.length = kQuarter * 4 * num / den; b.start = b.length * i;
            bars.push_back (b);
        }
        return bars;
    }

    /** "4 8. 16r" and so on: a letter r is a rest, ~ ties to the next, h hides, t3 is a tuplet; | between bars. */
    juce::String text (const std::vector<WrittenBar>& bars, int voice = 0)
    {
        juce::StringArray out;
        for (auto& b : bars)
        {
            juce::StringArray bar;
            for (auto& s : b.voices[(size_t) voice].symbols)
            {
                auto t = s.wholeBar ? juce::String ("bar") : juce::String (1 << s.value);
                for (int i = 0; i < s.dots; ++i) t << ".";
                if (s.tuplet >= 0) t << "t" << b.voices[(size_t) voice].tuplets[(size_t) s.tuplet].number;
                if (s.isRest() && ! s.wholeBar) t << "r";
                if (s.hidden) t << "h";
                if (s.tiedOn) t << "~";
                bar.add (t);
            }
            out.add (bar.joinIntoString (" "));
        }
        return out.joinIntoString (" | ");
    }

    juce::String written (const std::vector<Note>& notes, int count = 1, int num = 4, int den = 4, Options o = {}, int voice = 0)
    {
        const auto bars = write (notes, barsOf (count, num, den), o);
        for (auto& b : bars)      // whatever is written fills its bar, without gaps
            for (auto& v : b.voices)
                if (Ticks at = b.bar.start; ! v.isEmpty())
                {
                    for (auto& s : v.symbols) { if (s.start != at || s.length <= 0) return "GAP " + text (bars, voice); at = s.end(); }
                    if (at != b.bar.end()) return "OPEN " + text (bars, voice);
                }
        return text (bars, voice);
    }

    //== A Guitar Pro file, byte by byte ========================================
    struct GpWriter
    {
        int version;
        juce::MemoryOutputStream out;
        void b (int v)                         { out.writeByte ((char) v); }
        void i (int v)                         { out.writeInt (v); }
        void s (int v)                         { out.writeShort ((short) v); }
        void zeros (int n)                     { while (--n >= 0) b (0); }
        void fixed (const char* t, int room)   { const int n = (int) strlen (t); b (n); out.write (t, (size_t) n); zeros (room - n); }
        void text (const char* t)              { const int n = (int) strlen (t); i (n + 1); b (n); out.write (t, (size_t) n); }
        bool five() const                      { return version >= 500; }

        struct N { int string, fret, type = 1; bool bend = false; std::vector<int> signs {}; };   // signs: the bytes behind the note
        bool chord = false;                    // the next beat has one
        void beat (int value, std::vector<N> notes, bool dotted = false, int tuplet = 0, bool rest = false, int bpm = 0, std::vector<int> stroke = {})
        {
            b ((dotted ? 1 : 0) | (tuplet ? 32 : 0) | (rest ? 64 : 0) | (bpm ? 16 : 0) | (stroke.empty() ? 0 : 8) | (chord ? 2 : 0));
            if (rest) b (2);
            b (value);
            if (tuplet) i (tuplet);
            if (std::exchange (chord, false))
            {
                if (version >= 400) { b (1); zeros (16); fixed ("Em", 22); zeros (3); }
                else { b (0); text ("Em"); }
                i (1);
                for (int f : { 0, 0, 0, 2, 2, 0 }) i (f);
                if (version >= 400) { i (-1); zeros (32); }
            }
            if (! stroke.empty()) { b (64); if (version >= 400) b (0); for (int x : stroke) b (x); }
            if (bpm)
            {
                b (-1);
                if (five()) zeros (16);
                for (int k = 0; k < 6; ++k) b (-1);
                if (five()) text ("");
                i (bpm); b (0);
                if (five()) b (0);
                if (version >= 400) b (0);
                if (five()) { b (-1); text (""); text (""); }
            }
            int strings = 0;
            for (auto& n : notes) strings |= 1 << (7 - n.string);
            b (strings);
            for (auto& n : notes)
            {
                b (32 | 16 | (n.bend || ! n.signs.empty() ? 8 : 0));
                b (n.type); b (6); b (n.fret);
                if (five()) b (0);
                for (int x : n.signs) b (x);
                if (n.bend)
                {
                    b (1); if (version >= 400) b (0);
                    b (1); i (100); i (2); i (0); i (0); b (0); i (60); i (100); b (0);
                }
            }
            if (five()) s (0);
        }
    };

    /** Bars: 1 opens a repeat, 2 is the first ending, 3 the second, 4 is in 6/8 and has a marker. */
    juce::MemoryBlock guitarPro (int version)
    {
        GpWriter w { version, {} };
        const bool five = w.five();
        w.fixed (version == 510 ? "FICHIER GUITAR PRO v5.10" : version == 406 ? "FICHIER GUITAR PRO v4.06" : "FICHIER GUITAR PRO v3.00", 30);
        w.text ("Test \xe9tude"); w.text (""); w.text ("Aethos");
        for (int k = 0; k < (five ? 6 : 5); ++k) w.text ("");
        w.i (0);
        if (! five) w.b (1);                          // triplet feel
        if (version >= 400) { w.i (1); for (int k = 0; k < 5; ++k) { w.i (1); w.i (k == 0 ? 13 : 0); if (k == 0) w.out.write ("Hel-lo my son", 13); } }
        if (five) { w.zeros (19); w.zeros (30); for (int k = 0; k < 11; ++k) w.text (""); }
        w.i (140);
        if (five) { w.b (0); w.b (1); w.i (0); }
        else { w.i (1); if (version >= 400) w.b (0); }
        for (int k = 0; k < 64; ++k) { w.i (k == 0 ? 25 : 0); w.zeros (8); }
        if (five) { for (int k = 0; k < 19; ++k) w.s (-1); w.i (0); }
        w.i (4); w.i (2);
        auto header = [&] (int flags, std::function<void()> rest) { w.b (flags); rest(); };
        header (1 | 2 | 4, [&] { w.b (4); w.b (4); if (five) { w.zeros (4); w.b (0); w.b (1); } });
        if (five) w.b (0);
        header (8 | 16, [&] { w.b (five ? 2 : 1); w.b (1); if (five) w.b (0); });
        if (five) w.b (0);
        header (16, [&] { w.b (2); if (five) w.b (0); });
        if (five) w.b (0);
        header (1 | 2 | 32, [&] { w.b (6); w.b (8); w.text ("Ending"); w.zeros (4); if (five) { w.zeros (4); w.b (0); w.b (0); } });

        auto track = [&] (bool drums, const char* name, std::vector<int> strings, int channel, int capo, bool isFirst)
        {
            if (five && isFirst) w.b (0);
            w.b (drums ? 1 : 0); w.fixed (name, 40); w.i ((int) strings.size());
            strings.resize (7);
            for (int p : strings) w.i (p);
            w.i (1); w.i (channel); w.i (channel); w.i (24); w.i (capo); w.zeros (4);
            if (five) { w.zeros (2 + 3 + 12 + 12 + 12 + 8); w.text (""); w.text (""); }
        };
        track (false, "Rhythm", { 64, 59, 55, 50, 45, 40 }, 1, 2, true);
        track (true, "Kit", { 0, 0, 0, 0, 0, 0 }, 10, 0, false);
        if (five) w.b (0);

        auto end = [&] (std::function<void()> second = {}) { if (! five) return; if (second) second(); else w.i (0); w.b (0); };
        auto kit = [&] { w.i (1); w.beat (0, { { 1, 42 }, { 5, 36 } }); end(); };
        w.i (7);
        w.chord = true;
        w.beat (0, { { 5, 2 }, { 6, 0 } }); w.beat (1, { { 4, 2, 1, true } }); w.beat (1, {}, false, 0, true);
        for (int f : { 5, 7, 8 }) w.beat (1, { { 2, f } }, false, 3);
        w.beat (0, { { 1, 12 } });
        end(); kit();
        w.i (1); w.beat (-2, { { 1, 0, 2 } }); end(); kit();                                       // tied to the bar before
        w.i (2); w.beat (-1, { { 3, 4, 3 } }, true);
        // A grace note two frets lower, hammered on; from version 4 a harmonic an octave and a fifth up, and a trill two frets up.
        std::vector<int> signs { 16 };
        if (version >= 400) signs.push_back (16 | 32);
        for (int x : { 7, 6, 3, 1 }) signs.push_back (x);
        if (five) signs.push_back (2);
        if (five) for (int x : { 2, 11, 0, 1 }) signs.push_back (x);   // it sounds as a B
        else if (version >= 400) signs.push_back (17);
        if (version >= 400) for (int x : { 11, 2 }) signs.push_back (x);
        w.beat (0, { { 3, 9, 1, false, signs } }, false, 0, false, 90, five ? std::vector<int> { 0, 4 } : std::vector<int> { 4, 0 }); end(); kit();
        w.i (2); w.beat (0, { { 6, 3 } }, true); w.beat (0, { { 6, 5 } }, true);
        end ([&] { w.i (1); w.beat (-1, { { 1, 0 } }, true); }); kit();
        return w.out.getMemoryBlock();
    }
}

class ScoreTests final : public juce::UnitTest
{
public:
    ScoreTests() : juce::UnitTest ("Score", "Aerion") {}

    void runTest() override
    {
        beginTest ("exact notes keep their values");
        expectEquals (written ({ { 0, 1 }, { 1, 1 }, { 2, 2 } }), juce::String ("4 4 2"));
        expectEquals (written ({ { 0, 1.5 }, { 1.5, 0.5 }, { 2, 0.75 }, { 2.75, 0.25 }, { 3, 1 } }), juce::String ("4. 8 8. 16 4"));
        expectEquals (written ({ { 0, 0.5 }, { 0.5, 1 }, { 1.5, 0.5 }, { 2, 2 } }), juce::String ("8 4 8 2"));
        expectEquals (written ({ { 0, 0.125 }, { 0.125, 0.125 }, { 0.25, 0.75 } }), juce::String ("32 32 8. 2r 4r").replace ("2r 4r", "4r 2r"));
        expectEquals (written ({ { 0, 4 } }, 2), juce::String ("1 | bar"));
        expectEquals (written ({}, 1), juce::String ("bar"));

        beginTest ("the middle of the bar and the bar lines stay visible");
        expectEquals (written ({ { 1.5, 1 } }), juce::String ("4r 8r 8~ 8 8r 4r"));
        expectEquals (written ({ { 3, 2 } }, 2), juce::String ("2r 4r 4~ | 4 4r 2r"));
        expectEquals (written ({ { 0, 1.5 }, { 1.5, 1.5 } }, 1, 6, 8), juce::String ("4. 4."));
        expectEquals (written ({ { 0, 3 } }, 1, 6, 8), juce::String ("2."));
        expectEquals (written ({ { 0, 1 }, { 1, 0.5 }, { 1.5, 0.5 }, { 2, 0.5 }, { 2.5, 0.5 } }, 1, 6, 8), juce::String ("4 8 8 8 8"));

        beginTest ("tuplets");
        const double t = 1.0 / 3.0;
        expectEquals (written ({ { 0, t }, { t, t }, { 2 * t, t }, { 1, 1 }, { 2, 2 } }), juce::String ("8t3 8t3 8t3 4 2"));
        expectEquals (written ({ { 0, 2 * t }, { 2 * t, t }, { 1, 1 }, { 2, 2 } }), juce::String ("4t3 8t3 4 2"));
        expectEquals (written ({ { 0, 2 * t }, { 2 * t, 2 * t }, { 4 * t, 2 * t }, { 2, 2 } }), juce::String ("4t3 4t3 4t3 2"));
        {
            std::vector<Note> five, six;
            for (int i = 0; i < 5; ++i) five.push_back ({ i * 0.2, 0.2 });
            for (int i = 0; i < 6; ++i) six.push_back ({ i / 6.0, 1.0 / 6.0 });
            expectEquals (written (five), juce::String ("16t5 16t5 16t5 16t5 16t5 4r 2r"));
            std::vector<Note> nine;
            for (int i = 0; i < 9; ++i) nine.push_back ({ i * 2 / 9.0, 2 / 9.0 });
            expectEquals (written (nine), juce::String ("16t9 16t9 16t9 16t9 16t9 16t9 16t9 16t9 16t9 2r"));
            std::vector<Note> offBeat { { 0, 0.25 }, { 0.25, 0.25 }, { 0.5, 0.25 } };
            for (int i = 0; i < 5; ++i) offBeat.push_back ({ 0.75 + i * 0.2, 0.2 });
            offBeat.push_back ({ 1.75, 0.25 });
            expectEquals (written (offBeat), juce::String ("16 16 16 16t5 16t5 16t5 16t5 16t5 16 2r"));
            expectEquals (written (six), juce::String ("16t6 16t6 16t6 16t6 16t6 16t6 4r 2r"));
        }

        beginTest ("played notes become readable, whatever their timing");
        expectEquals (written ({ { 0.02, 0.9 }, { 0.97, 0.45 }, { 1.52, 0.4 }, { 2.03, 1.8 } }), juce::String ("4 8 8 2"));
        expectEquals (written ({ { 0.01, 0.3 }, { 0.34, 0.3 }, { 0.65, 0.31 }, { 1.02, 0.93 }, { 2.01, 1.9 } }), juce::String ("8t3 8t3 8t3 4 2"));
        {
            Options quarters; quarters.finest = 1; quarters.triplets = false;
            expectEquals (written ({ { 0.113, 0.81 }, { 1.097, 0.713 }, { 1.931, 0.807 }, { 3.053, 0.911 } }, 1, 4, 4, quarters), juce::String ("4 4 4 4"));
        }
        {
            juce::Random rng (7);     // nothing is ever lost, and every bar is full
            for (int run = 0; run < 300; ++run)
            {
                std::vector<Note> n;
                double at = rng.nextDouble();
                while (at < 15.5) { n.push_back ({ at, 0.05 + rng.nextDouble() * 1.5, 40 + rng.nextInt (40) }); at += rng.nextInt (4) == 0 ? 0.0 : rng.nextDouble() * 0.8; }
                Options o; o.finest = 1 << rng.nextInt (4); o.triplets = rng.nextBool(); o.drums = run % 10 == 9;
                const int shape = rng.nextInt (3);
                const int num = shape == 0 ? 4 : shape == 1 ? 7 : 6, den = shape == 0 ? 4 : 8;
                const auto bars = write (n, barsOf (16 / 3 + 1, num, den), o);
                std::set<int> seen;
                bool full = true;
                for (auto& b : bars)
                    for (auto& v : b.voices)
                    {
                        Ticks p = b.bar.start;
                        for (auto& s : v.symbols) { full = full && s.start == p && s.length > 0; p = s.end(); seen.insert (s.notes.begin(), s.notes.end()); }
                        full = full && (v.isEmpty() || p == b.bar.end());
                    }
                int inside = 0;
                for (auto& x : n) inside += toTicks (x.start) < bars.back().bar.end() - kQuarter ? 1 : 0;
                expect (full, "a bar is not full in run " + juce::String (run));
                expect ((int) seen.size() >= inside || o.drums, "notes are missing in run " + juce::String (run));
            }
        }

        beginTest ("voices: a held bass is one of its own, and chosen voices stay");
        {
            const std::vector<Note> bass { { 0, 4, 40 }, { 0, 1, 64 }, { 1, 1, 65 }, { 2, 1, 67 }, { 3, 1, 69 } };
            expectEquals (written (bass), juce::String ("4 4 4 4"));
            expectEquals (written (bass, 1, 4, 4, {}, 1), juce::String ("1"));
            const std::vector<Note> chosen { { 0, 2, 64 }, { 2, 2, 65 }, { 1, 1, 50, 1 } };
            expectEquals (written (chosen, 1, 4, 4, {}, 1), juce::String ("4r 4 2r"));
            Options drums; drums.drums = true;
            const std::vector<Note> kit { { 0, 0.1, 42 }, { 0, 0.1, 36 }, { 0.5, 0.1, 42 }, { 1, 0.1, 38 }, { 1, 0.1, 42 } };
            expectEquals (written (kit, 1, 4, 4, drums), juce::String ("8 8 4 2r"));
            expectEquals (written (kit, 1, 4, 4, drums, 1), juce::String ("4 4rh 2rh"));
        }

        beginTest ("beams join eighths within the beat");
        {
            const auto bars = write ({ { 0, 0.5 }, { 0.5, 0.5 }, { 1, 0.5 }, { 1.5, 0.5 }, { 2, 0.25 }, { 2.25, 0.25 }, { 2.5, 0.5 }, { 3, 0.5 } }, barsOf (1), {});
            const auto& s = bars[0].voices[0].symbols;
            expect (s[0].beam >= 0 && s[0].beam == s[3].beam, "four eighths together");
            expect (s[4].beam >= 0 && s[4].beam == s[6].beam && s[4].beam != s[3].beam);
            expectEquals (s[7].beam, -1);
        }

        beginTest ("spelling follows the key");
        {
            auto name = [] (int pitch, int fifths)
            {
                const auto s = spell (pitch, fifths);
                static const char* alters[] { "bb", "b", "", "#", "x" };
                return juce::String::charToString ((juce::juce_wchar) "CDEFGAB"[s.step % 7]) + alters[s.alter + 2] + juce::String (s.step / 7);
            };
            expectEquals (name (60, 0), juce::String ("C4"));
            expectEquals (name (59, 0), juce::String ("B3"));
            expectEquals (name (66, 0), juce::String ("F#4"));
            expectEquals (name (70, 0), juce::String ("Bb4"));
            expectEquals (name (68, 0), juce::String ("G#4"));    // A minor's leading note
            expectEquals (name (61, -4), juce::String ("Db4"));
            expectEquals (name (71, -6), juce::String ("Cb5"));
            expectEquals (name (60, 7), juce::String ("B#3"));
            for (int f = -7; f <= 7; ++f)
                for (int p = 24; p < 100; ++p)
                {
                    const auto s = spell (p, f);
                    static constexpr int letters[] { 0, 2, 4, 5, 7, 9, 11 };
                    expectEquals ((s.step / 7 + 1) * 12 + letters[s.step % 7] + s.alter, p);
                }
            expectEquals (pitchOf (28 + 3, 1), 66);               // the F line in G major
            using Aerion::Scales::all;
            expectEquals (fifthsFor (0, all[0].notes, false), 0);
            expectEquals (fifthsFor (9, all[1].notes, true), 0);
            expectEquals (fifthsFor (9, all[2].notes, true), 0);  // A harmonic minor
            expectEquals (fifthsFor (2, all[4].notes, true), 0);  // D dorian
            expectEquals (fifthsFor (3, all[0].notes, false), -3);
            expectEquals (fifthsFor (4, all[10].notes, true), 1); // E minor pentatonic
        }

        beginTest ("fingering: chords as guitarists play them");
        {
            const std::vector<int> open { 40, 45, 50, 55, 59, 64 };
            auto frets = [&] (const std::vector<Note>& notes, std::vector<int> fixed = {})
            {
                juce::StringArray out;
                const auto strings = assignStrings (notes, fixed, open);
                for (size_t i = 0; i < notes.size(); ++i)
                    out.add (strings[i] < 0 ? juce::String ("-") : juce::String (strings[i]) + ":" + juce::String (notes[i].pitch - open[(size_t) strings[i]]));
                return out.joinIntoString (" ");
            };
            expectEquals (frets ({ { 0, 1, 40 }, { 0, 1, 47 }, { 0, 1, 52 }, { 0, 1, 56 }, { 0, 1, 59 }, { 0, 1, 64 } }), juce::String ("0:0 1:2 2:2 3:1 4:0 5:0"));   // E
            expectEquals (frets ({ { 0, 1, 48 }, { 0, 1, 52 }, { 0, 1, 55 }, { 0, 1, 60 }, { 0, 1, 64 } }), juce::String ("1:3 2:2 3:0 4:1 5:0"));                     // C
            expectEquals (frets ({ { 0, 1, 64 } }, { 4 }), juce::String ("4:5"));
            expectEquals (frets ({ { 0, 1, 30 } }), juce::String ("-"));
            std::vector<Note> many;
            for (int i = 0; i < 2000; ++i) many.push_back ({ i * 0.25, 0.25, 40 + (i * 7) % 40 });
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto strings = assignStrings (many, {}, open);
            expect (std::none_of (strings.begin(), strings.end(), [] (int s) { return s < 0; }));
            expect (juce::Time::getMillisecondCounterHiRes() - start < 2000.0, "2000 notes take too long");
            expect (parseTuning ("E2 A2 D3 G3 B3 E4") == open);
            expect (parseTuning (tuningText (open)) == open);
            expect (parseTuning ("E2 what").empty());
        }

        readGuitarPro();
        importGuitarPro();
    }

    void readGuitarPro()
    {
        namespace GP = Aerion::GuitarPro;
        for (int version : { 300, 406, 510 })
        {
            beginTest ("Guitar Pro " + juce::String (version / 100) + ": what the file says");
            juce::String problem;
            const auto data = guitarPro (version);
            const auto song = GP::read (data, problem);
            expect (song.has_value(), problem);
            if (! song) continue;
            expectEquals ((int) song->unread, 0);
            expectEquals (song->title, juce::String (juce::CharPointer_UTF8 ("Test \xc3\xa9tude")));
            expectEquals ((int) song->tracks.size(), 2);
            expectEquals (song->tracks[0].name, juce::String ("Rhythm"));
            expectEquals (song->tracks[0].program, 25);
            expect (song->tracks[1].drums && ! song->tracks[0].drums);
            {
                const auto& bent = song->tracks[0].bars[0][0][1].notes[0].technique;
                expectEquals (bent.toText(), juce::String ("bend:0/0,60/200"), "a whole tone up");
            }
            if (const auto& third = song->tracks[0].bars[2][0]; third.size() == 2)
                expectEquals (third[1].notes[0].technique.toText(),
                              juce::String (version >= 400 ? "str:4 harm:2 lift:19 gr:-2,3,0," : "str:4 gr:-2,3,0,") + (version >= 500 ? "1" : "0") + (version >= 400 ? " tr:2,32" : ""));
            else
                expect (false, "two beats in the third bar");
            expect (song->order() == std::vector<int> { 0, 1, 0, 2, 3 });
            const auto& first = song->tracks[0].bars[0][0][0];
            expectEquals (first.chord, juce::String ("Em"));
            expect (first.frets == std::vector<int> { 0, 2, 2, 0, 0, 0 }, "its frets, the lowest string first");
            expectEquals (song->bars[0].feel, 8);
            expectEquals (song->bars[3].feel, version >= 500 ? 0 : 8);
            expectEquals ((int) song->lyrics.size(), version >= 400 ? 1 : 0);
            if (! song->lyrics.empty()) expect (song->lyricTrack == 0 && song->lyrics[0].text == "Hel-lo my son");
            expectEquals ((int) song->tempos.size(), 2);
            expectEquals (song->tempos.back().bpm, 90);
            expectWithinAbsoluteError (song->tempos.back().beat, 3.0, 1.0e-9);
            expectWithinAbsoluteError (song->tracks[0].bars[0][0][3].start, 2.0 + 1.0 / 3.0, 1.0e-9);

            // A file cut short anywhere is refused, and never read past its end.
            for (size_t cut = 0; cut + 2 < data.getSize(); cut += 13)
                expect (! GP::read (juce::MemoryBlock (data.getData(), cut), problem).has_value() && problem.isNotEmpty());
            juce::Random rng (version);   // nor does nonsense do harm
            for (int run = 0; run < 400; ++run)
            {
                auto broken = data;
                for (int k = 0; k < 4; ++k) broken[rng.nextInt ((int) broken.getSize())] = (char) rng.nextInt (256);
                if (const auto s = GP::read (broken, problem)) s->order();
            }
        }

        beginTest ("repeats, endings and jumps, as they are played");
        {
            GP::Song s;
            auto bars = [&] (int n) { s = {}; s.bars.resize ((size_t) n); };
            using Order = std::vector<int>;
            bars (3); s.bars[1].repeats = 2;
            expect (s.order() == Order { 0, 1, 0, 1, 0, 1, 2 }, "without a sign, from the start");
            bars (5); s.bars[1].opens = true; s.bars[2].endings = 0b011; s.bars[2].repeats = 2; s.bars[3].endings = 0b100;
            expect (s.order() == Order { 0, 1, 2, 1, 2, 1, 3, 4 }, "endings 1, 2 and 3");
            bars (4); s.jumps[0] = 2;
            expect (s.order() == Order { 0, 1, 2, 0, 1, 2, 3 }, "da capo, once");
            bars (6); s.signs[2] = 1; s.jumps[5] = 3; s.jumps[12] = 2; s.signs[0] = 5;
            expect (s.order() == Order { 0, 1, 2, 3, 1, 2, 5 }, "dal segno al coda");
            bars (4); s.signs[4] = 1; s.jumps[3] = 3;
            expect (s.order() == Order { 0, 1, 2, 3, 0, 1 }, "da capo al fine");
        }
    }

    void importGuitarPro()
    {
        beginTest ("importing a Guitar Pro file: tracks, strings, bars and tempo, as one step");
        AudioEngineManager engine;
        auto& edit = engine.getEdit();
        auto& um = edit.getUndoManager();
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionImport", ".gp5");
        const auto data = guitarPro (510);
        file.replaceWithData (data.getData(), data.getSize());
        expect (AudioEngineManager::isMidiFile (file) && ! engine.canReadAudioFile (file));

        for (auto* t : te::getAudioTracks (edit))
            for (auto* c : juce::Array<te::Clip*> (t->getClips())) c->removeFromParent();

        // Damaged files that can still be read: whatever they say, one Undo takes it back.
        const int had = te::getAudioTracks (edit).size();
        juce::Random rng (5);
        int taken = 0;
        for (int run = 0; run < 60; ++run)
        {
            auto broken = data;
            for (int k = 0; k < 2; ++k) broken[200 + rng.nextInt ((int) broken.getSize() - 200)] = (char) rng.nextInt (256);
            juce::String problem;
            const auto song = Aerion::GuitarPro::read (broken, problem);
            if (! song || song->tracks.size() > 8 || song->order().size() > 200) continue;
            file.replaceWithData (broken.getData(), broken.getSize());
            if (engine.importMidiFile (file, nullptr, 0.0) == nullptr) continue;
            ++taken;
            um.undo();
            expectEquals (te::getAudioTracks (edit).size(), had, "undone after damaged file " + juce::String (run));
        }
        expect (taken > 10, juce::String (taken) + " damaged files were imported");
        file.replaceWithData (data.getData(), data.getSize());

        um.beginNewTransaction();
        const int before = te::getAudioTracks (edit).size();
        auto* clip = engine.importMidiFile (file, nullptr, 0.0);
        expect (clip != nullptr);
        if (clip != nullptr)
        {
            auto* track = clip->getTrack();
            expectEquals (te::getAudioTracks (edit).size(), before + 2);
            expectEquals (track->getName(), juce::String ("Rhythm"));
            const auto instrument = Instrument::of (track);
            expect (instrument.strings == std::vector<int> { 40, 45, 50, 55, 59, 64 });
            expectEquals (instrument.capo, 2);
            expect (Instrument::of (te::getAudioTracks (edit).getLast()).drums);

            // 0 1 0 2 of 4/4, then 6/8.
            const BeatMap map (edit);
            const auto bars = map.bars (0, map.toTicks (edit.tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats()));
            expectEquals ((int) bars.size(), 5);
            expect (bars.back().numerator == 6 && bars.back().denominator == 8 && bars.back().length == 3 * kQuarter);
            expectWithinAbsoluteError (engine.getTempoBpm (0), 140.0, 1.0e-6);
            // 15 quarters at 140, then 4 at 90.
            expectWithinAbsoluteError (clip->getPosition().getEnd().inSeconds(), 15.0 * 60.0 / 140.0 + 4.0 * 60.0 / 90.0, 1.0e-3);
            expectEquals (engine.getKeyChanges().front().key.root, 7);
            expect (Form::of (edit).value_or (Form()).order() == std::vector<int> { 0, 1, 0, 2, 3 }, "the repeat and its endings are kept");
            expectEquals (feelAt (feelsOf (edit), 0.0), 8);
            expectEquals (feelAt (feelsOf (edit), 17.0), 0);
            expect (! engine.getChords().empty());
            if (! engine.getChords().empty())
            {
                expectEquals (engine.getChords()[0]->getName(), juce::String ("Em"));
                expectEquals (engine.getChords()[0]->state[IDs::scoreShape].toString(), juce::String ("0 2 2 0 0 0"));
            }

            std::vector<te::MidiNote*> notes (clip->getSequence().getNotes().begin(), clip->getSequence().getNotes().end());
            expectEquals ((int) notes.size(), 7 + 7 + 2 + 3);
            if (notes.size() == 19)
            {
                const auto& tied = *notes[6];
                expectEquals (tied.getNoteNumber(), 64 + 2 + 12);
                expectWithinAbsoluteError (tied.getLengthBeats().inBeats(), 5.0, 1.0e-4);   // into the bar behind
                expectWithinAbsoluteError (notes[13]->getLengthBeats().inBeats(), 1.0, 1.0e-4);   // but not the second time
                expect ((bool) notes[14]->state[IDs::scoreDead]);
                juce::StringArray words;
                for (auto* n : notes) if (n->state.hasProperty (IDs::scoreLyric)) words.add (n->state[IDs::scoreLyric].toString());
                expectEquals (words.joinIntoString (" "), juce::String ("Hel- lo my son"));
                int second = 0;
                for (auto* n : notes) second += (int) n->state.getProperty (IDs::scoreVoice, 0);
                expectEquals (second, 1);
                expectWithinAbsoluteError (map.toTicksExact (notes.back()->getStartBeat().inBeats()) / (double) kQuarter, 17.5, 1.0e-4);
            }

            um.undo();
            expectEquals (te::getAudioTracks (edit).size(), before);
            expectEquals (engine.getNumTimeSigs(), 1);
            expect (! Form::of (edit) && feelsOf (edit).empty() && engine.getChords().empty(), "Undo takes the song's form, feel and chords too");
        }

        // Into a song that has clips: its bars and tempo stay.
        auto* own = engine.addMidiTrack();
        own->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (4.0) }, nullptr);
        const double bpm = engine.getTempoBpm (0);
        clip = engine.importMidiFile (file, nullptr, 60.0 / bpm * 4.3);
        expect (clip != nullptr);
        if (clip != nullptr)
        {
            expectWithinAbsoluteError (engine.getTempoBpm (0), bpm, 1.0e-6);
            expectEquals (engine.getNumTimeSigs(), 1);
            expectWithinAbsoluteError (clip->getPosition().getStart().inSeconds(), 60.0 / bpm * 4.0, 1.0e-3);   // the nearest bar
        }
        file.deleteFile();
    }
};

static ScoreTests scoreTests;
