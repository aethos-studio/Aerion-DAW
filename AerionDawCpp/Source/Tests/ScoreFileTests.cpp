// The Score's files: MusicXML and ASCII tablature as other programs write them, the
// way back out, MIDI and PDF.
#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../Score/Sheet.h"
#include "../Score/PdfPages.h"
#include "../Score/Pedal.h"

namespace
{
    namespace te = tracktion;
    using namespace Aerion::Score;

    juce::MemoryBlock blockOf (const juce::String& s)   { return { s.toRawUTF8(), s.getNumBytesAsUTF8() }; }

    /** "bar:start+length pitch[string.fret techniques]" of one track. */
    juce::String told (const Aerion::GuitarPro::Track& t, bool strings = true)
    {
        juce::StringArray out;
        for (size_t b = 0; b < t.bars.size(); ++b)
            for (int v = 0; v < 2; ++v)
                for (auto& beat : t.bars[b][(size_t) v])
                    for (auto& n : beat.notes)
                    {
                        juce::String s;
                        s << (int) b << ":" << juce::String (beat.start, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << "+" << juce::String (beat.length, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << " ";
                        s << (n.pitch >= 0 ? n.pitch : t.strings[(size_t) n.string - 1] + t.capo + n.fret);
                        if (strings && n.string > 0) s << "[" << n.string << "." << n.fret << "]";
                        if (n.tied) s << "~";
                        if (v == 1) s << "'";
                        if (n.dead) s << "x";
                        if (const auto q = n.technique.toText(); q.isNotEmpty()) s << "{" << q << "}";
                        for (auto& w : beat.words) s << "\"" << w << "\"";
                        out.add (s);
                    }
        return out.joinIntoString (" ");
    }
    juce::String told (const std::optional<Aerion::GuitarPro::Song>& s, size_t track = 0, bool strings = true)
    {
        return s && track < s->tracks.size() ? told (s->tracks[track], strings) : juce::String ("nothing");
    }

    juce::String note (const char* step, int octave, int duration, const juce::String& more = {}, const char* before = "")
    {
        return juce::String ("<note>") + before + "<pitch><step>" + step + "</step><octave>" + juce::String (octave) + "</octave></pitch>"
             + (duration > 0 ? "<duration>" + juce::String (duration) + "</duration>" : juce::String()) + more + "</note>";
    }
    juce::String score (const juce::String& measures, const juce::String& part = "<score-part id=\"P1\"><part-name>Piano</part-name></score-part>")
    {
        return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 3.1 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
               "<score-partwise version=\"3.1\"><work><work-title>" + juce::String::fromUTF8 ("Caf\xc3\xa9") + " &amp; Bar</work-title></work><part-list>" + part + "</part-list><part id=\"P1\">" + measures + "</part></score-partwise>";
    }
}

class ScoreFileTests final : public juce::UnitTest
{
public:
    ScoreFileTests() : juce::UnitTest ("Score files", "Aerion") {}

    void runTest() override
    {
        juce::String problem;
        beginTest ("MusicXML: a piano part with two staves, chords, ties and an upbeat");
        {
            const auto text = score (
                "<measure number=\"0\" implicit=\"yes\"><attributes><divisions>2</divisions><key><fifths>-3</fifths><mode>minor</mode></key><time><beats>3</beats><beat-type>4</beat-type></time><staves>2</staves>"
                "<clef number=\"1\"><sign>G</sign></clef><clef number=\"2\"><sign>F</sign></clef></attributes><direction><direction-type><metronome><beat-unit>quarter</beat-unit><beat-unit-dot/><per-minute>60</per-minute></metronome></direction-type></direction>"
                + note ("G", 4, 2, "<voice>1</voice><staff>1</staff>") + "</measure>"
                "<measure number=\"1\">" + note ("C", 5, 4, "<tie type=\"start\"/><voice>1</voice><staff>1</staff>") + note ("E", 5, 4, "<voice>1</voice><staff>1</staff>", "<chord/>") + note ("D", 5, 2, "<voice>1</voice><staff>1</staff>")
                + "<backup><duration>6</duration></backup>" + note ("C", 3, 6, "<voice>5</voice><staff>2</staff>") + "</measure>"
                "<measure number=\"2\">" + note ("C", 5, 6, "<tie type=\"stop\"/><voice>1</voice><staff>1</staff>") + "</measure>");
            const auto s = readMusicXml (blockOf (text), problem);
            expect (s.has_value(), problem);
            expectEquals (told (s), juce::String ("0:2+1 67 1:0+2 72 1:0+2 76 1:0+3 48 1:2+1 74 2:0+3 72~"));
            if (s)
            {
                expectEquals (s->title, juce::String::fromUTF8 ("Caf\xc3\xa9 & Bar"));
                expect (s->bars[1].numerator == 3 && s->bars[1].key == -3 && s->bars[1].minor);
                expectEquals (s->tempos.front().bpm, 90);
                expectEquals (s->tracks[0].clef, juce::String ("grand"));
                expect (s->tracks[0].strings.empty());
            }

            // The same by bars instead of parts, and zipped.
            auto wise = text.replace ("score-partwise", "score-timewise").replace ("<part id=\"P1\">", "").replace ("</measure></part>", "</measure>").replace ("</measure>", "</part></measure>");
            for (auto* m : { "<measure number=\"0\" implicit=\"yes\">", "<measure number=\"1\">", "<measure number=\"2\">" }) wise = wise.replace (m, juce::String (m) + "<part id=\"P1\">");
            expectEquals (told (readMusicXml (blockOf (wise), problem)), told (s));
            juce::MemoryBlock zipped;
            {
                juce::ZipFile::Builder zip;
                zip.addEntry (new juce::MemoryInputStream (blockOf ("<container><rootfiles><rootfile full-path=\"music/a.xml\"/></rootfiles></container>"), true), 9, "META-INF/container.xml", {});
                zip.addEntry (new juce::MemoryInputStream (blockOf ("<nothing/>"), true), 9, "a.xml", {});
                zip.addEntry (new juce::MemoryInputStream (blockOf (text), true), 9, "music/a.xml", {});
                juce::MemoryOutputStream out (zipped, false);
                zip.writeToStream (out, nullptr);
            }
            expectEquals (told (readMusicXml (zipped, problem)), told (s));
        }

        beginTest ("MusicXML: a guitar with notation and the same notes as tablature");
        {
            const auto tab = [] (int string, int fret, const char* more = "") { return "<voice>5</voice><staff>2</staff><notations><technical>" + juce::String (more) + "<string>" + juce::String (string) + "</string><fret>" + juce::String (fret) + "</fret></technical></notations>"; };
            const auto s = readMusicXml (blockOf (score (
                "<measure number=\"1\"><attributes><divisions>1</divisions><time><beats>4</beats><beat-type>4</beat-type></time><staves>2</staves><clef number=\"1\"><sign>G</sign><clef-octave-change>-1</clef-octave-change></clef>"
                "<clef number=\"2\"><sign>TAB</sign></clef><staff-details number=\"2\"><staff-lines>6</staff-lines></staff-details></attributes><harmony><root><root-step>B</root-step><root-alter>-1</root-alter></root><kind>minor-seventh</kind></harmony>"
                + note ("E", 3, 2, "<voice>1</voice><staff>1</staff>") + note ("A", 3, 2, "<voice>1</voice><staff>1</staff>") + "<backup><duration>4</duration></backup>"
                + note ("E", 3, 2, tab (4, 2, "<hammer-on type=\"start\">H</hammer-on>")) + note ("A", 3, 2, tab (3, 2, "<bend><bend-alter>2</bend-alter></bend>")) + "</measure>")), problem);
            expectEquals (told (s), juce::String ("0:0+2 52[4.2]{h} 0:2+2 57[3.2]{bend:0/0,60/200}"));
            if (s)
            {
                expect (s->tracks[0].strings == std::vector<int> { 64, 59, 55, 50, 45, 40 });
                expect (s->chords.size() == 1 && s->chords[0].name == "Bbm7");
            }
        }

        beginTest ("MusicXML: a transposing instrument, a grace note, repeats and a jump");
        {
            const auto s = readMusicXml (blockOf (score (
                "<measure number=\"1\"><barline location=\"left\"><repeat direction=\"forward\"/></barline><attributes><divisions>1</divisions><transpose><diatonic>-1</diatonic><chromatic>-2</chromatic></transpose></attributes>"
                "<direction><direction-type><rehearsal>A</rehearsal></direction-type></direction>"
                + note ("E", 5, 0, "", "<grace slash=\"yes\"/>") + note ("D", 5, 4) + "</measure>"
                "<measure number=\"2\"><barline location=\"left\"><ending number=\"1, 2\" type=\"start\"/></barline>" + note ("C", 5, 4) + "<barline location=\"right\"><ending number=\"1, 2\" type=\"stop\"/><repeat direction=\"backward\" times=\"3\"/></barline></measure>"
                "<measure number=\"3\"><barline location=\"left\"><ending number=\"3\" type=\"start\"/></barline>" + note ("B", 4, 4) + "<direction><sound fine=\"yes\"/></direction><barline location=\"right\"><ending number=\"3\" type=\"discontinue\"/></barline></measure>"
                "<measure number=\"4\">" + note ("A", 4, 4) + "<direction><direction-type><words>D.C. al Fine</words></direction-type><sound dacapo=\"yes\"/></direction></measure>")), problem);
            expect (s.has_value(), problem);
            if (s)
            {
                expectEquals (told (s), juce::String ("0:0+4 72{gr:2,0,0,0} 1:0+4 70 2:0+4 69 3:0+4 67"));
                expectEquals (s->bars[0].marker, juce::String ("A"));
                const auto order = s->order();
                juce::StringArray t; for (int b : order) t.add (juce::String (b));
                expect (t.joinIntoString (" ").startsWith ("0 1 0 1 0 2 3 0"), t.joinIntoString (" "));
                expect (s->jumps[3] == 3 && s->signs[Form::fine] == 2);
            }
        }

        beginTest ("MusicXML: what is not one is refused, and nonsense does no harm");
        {
            for (auto* bad : { "", "hello", "<html/>", "<score-partwise/>", "<score-partwise><part id=\"P1\"/></score-partwise>", "PK\x03\x04zzzz" })
            {
                problem.clear();
                expect (! readMusicXml (blockOf (bad), problem) && problem.isNotEmpty(), bad);
            }
            const auto good = score ("<measure number=\"1\"><attributes><divisions>4</divisions></attributes>" + note ("D", 5, 4, "<lyric><syllabic>begin</syllabic><text>Hel</text></lyric>") + note ("D", 5, 4) + "</measure>");
            juce::Random rng (3);
            for (int run = 0; run < 500; ++run)
            {
                auto data = blockOf (good);
                for (int k = 0; k < 3; ++k) data[rng.nextInt ({ (int) good.indexOf ("<part-list>"), (int) data.getSize() })] = (char) (32 + rng.nextInt (90));
                if (const auto s = readMusicXml (data, problem)) s->order();
            }
            for (auto* number : { "nan", "inf", "-inf", "1e300", "-5", "" })
                for (auto* where : { "<divisions>4<", "<duration>4<" })
                {
                    const auto s = readMusicXml (blockOf (good.replace (where, juce::String (where).upToFirstOccurrenceOf ("4", false, false) + number + "<")), problem);
                    if (! s) continue;
                    for (auto& bar : s->tracks[0].bars)
                        for (auto& beat : bar[0]) expect (std::isfinite (beat.start) && std::isfinite (beat.length) && beat.length > 0.0, juce::String (where) + number);
                }
        }

        beginTest ("MusicXML: chords over a part that is not the first, and text in 16 bits");
        {
            const juce::String chord ("<harmony><root><root-step>%</root-step></root><kind>major</kind></harmony>");
            const auto bars = "<measure number=\"1\"><attributes><divisions>1</divisions></attributes>" + chord.replace ("%", "C") + note ("C", 4, 4) + "</measure><measure number=\"2\">" + chord.replace ("%", "G") + note ("G", 4, 4) + "</measure>";
            const auto text = score (bars.replace (chord.replace ("%", "C"), "").replace (chord.replace ("%", "G"), ""), "<score-part id=\"P1\"><part-name>Voice</part-name></score-part><score-part id=\"P2\"><part-name>Guitar</part-name></score-part>")
                                  .replace ("</part></score-partwise>", "</part><part id=\"P2\">" + bars + "</part></score-partwise>");
            const auto s = readMusicXml (blockOf (text), problem);
            expect (s && s->chords.size() == 2 && s->chords[0].name == "C" && s->chords[1].name == "G" && s->chords[1].bar == 1, "both chords");

            juce::MemoryBlock wide;
            wide.append ("\xff\xfe", 2);
            const auto said = text.replace ("UTF-8", "UTF-16");      // holds the converted text too
            const auto sixteen = said.toUTF16();
            wide.append (sixteen.getAddress(), sixteen.sizeInBytes() - 2);
            const auto w = readMusicXml (wide, problem);
            expect (w && w->title == juce::String::fromUTF8 ("Caf\xc3\xa9 & Bar"), "UTF-16: " + problem);
        }

        beginTest ("ASCII tab as people write it");
        {
            const juce::String text ("My Song\nby Somebody\n\nIntro\n"
                                     "e|-------0-------|-----------------|\n"
                                     "B|-----1---1-----|-----------------|\n"
                                     "G|---0-------0---|--5h7-----7b9----|\n"
                                     "D|-2-----------2-|----------------x|\n"
                                     "A|---------------|---------5/7~----|\n"
                                     "E|---------------|-----------------|  x2\n");
            expect (looksLikeTab (text) && ! looksLikeTab ("Dear all,\n- one\n- two\n- three\n- four\nbye"));
            const auto s = readAsciiTab (text, problem);
            expect (s.has_value(), problem);
            if (s)
            {
                expectEquals (s->title, juce::String ("My Song"));
                expectEquals (s->artist, juce::String ("Somebody"));
                expectEquals ((int) s->bars.size(), 2);
                juce::String starts;
                for (auto& b : s->tracks[0].bars[0][0]) starts << b.start << "/" << b.notes[0].string << "." << b.notes[0].fret << " ";
                expectEquals (starts, juce::String ("0/4.2 0.5/3.0 1/2.1 1.5/1.0 2/2.1 2.5/3.0 3/4.2 ").replace ("0/4.2 0.5", "0/4.2 0.5"));
                const auto second = told (*s);
                expect (second.contains ("[3.5]{h}") && second.contains ("[3.7]{bend:0/0,60/200}") && second.contains ("[5.5]{sl:1}") && second.contains ("[5.7]{vib:1}") && second.contains ("x"), second);
            }

            const auto low = readAsciiTab ("G|-----|\nD|-----|\nA|-0-3-|\nD|-0-2-|\n", problem);
            expect (low && low->tracks[0].strings == std::vector<int> { 43, 38, 33, 26 }, "a bass with its lowest string down to D");
            const auto drums = readAsciiTab ("HH|x-x-x-x-|\nSD|--o---o-|\nBD|o---o---|\n", problem);
            expect (drums && drums->tracks[0].drums && (int) drums->tracks[0].bars[0][0].size() == 4, "drums");
            expect (! readAsciiTab ("Just some words.\n", problem) && problem.isNotEmpty());

            const auto again = readAsciiTab ("e|*--0---|*--1---*|---2---|\nB|*------|*------*|-------|\nG|-------|--------|-------|\nD|-------|--------|-------|\n", problem);
            expect (again.has_value());

            // Nonsense does no harm.
            const juce::String signs ("0123456789hpbr/\\~<>()[]xX*:.|-- \n#eEoO");
            juce::Random rng (9);
            for (int run = 0; run < 1500; ++run)
            {
                auto broken = blockOf (run % 3 == 0 ? juce::String ("HH|x-x-x-x-|\nSD|--o---o-|\nBD|o---o---|\n") : text);
                for (int k = 0; k < 2 + run % 9; ++k) broken[rng.nextInt ((int) broken.getSize())] = (char) signs[rng.nextInt (signs.length())];
                if (const auto b = readAsciiTab (broken.toString(), problem))
                    for (auto& t : b->tracks)
                        for (size_t i = 0; i < t.bars.size(); ++i)
                            for (auto& beat : t.bars[i][0]) expect (beat.start >= 0.0 && beat.length > 0.0 && beat.start + beat.length < b->bars[i].length() + 1.0e-6);
            }
        }

        writtenAndRead();
        midi();
        pedal();
        guitarPro7();

        beginTest ("PDF: pages, a title and shapes");
        {
            Aerion::PdfPages pages (595.0f, 842.0f, juce::String::fromUTF8 ("Caf\xc3\xa9"));
            for (int i = 0; i < 2; ++i) pages.addPage ([] (juce::Graphics& g) { g.fillAll (juce::Colours::red); g.setColour (juce::Colours::black); g.drawText ("Hello", 10, 10, 100, 20, juce::Justification::left); });
            juce::MemoryOutputStream out;
            expect (pages.write (out));
            juce::String text;
            for (size_t i = 0; i < out.getDataSize(); ++i) if (const auto c = static_cast<const char*> (out.getData())[i]; c > 0) text << juce::String::charToString (c);
            expect (text.startsWith ("%PDF-1.4") && text.trimEnd().endsWith ("%%EOF") && text.contains ("/Count 2") && text.containsIgnoreCase ("FEFF00430061006600E9"));
        }
    }

private:
    static Sheet sheetOf (const std::vector<Note>& notes, const std::vector<int>& strings, int bars, std::function<void (std::vector<SheetNote>&)> decorate)
    {
        Sheet s;
        s.title = "Round Trip";
        SheetPart p;
        p.name = "Guitar";
        p.instrument.strings = strings;
        std::vector<Played> played;
        const auto chosen = assignStrings (notes, std::vector<int> (notes.size(), -1), strings);
        for (size_t i = 0; i < notes.size(); ++i)
        {
            SheetNote n;
            n.pitch = notes[i].pitch; n.string = chosen[i]; n.fret = chosen[i] >= 0 ? n.pitch - strings[(size_t) chosen[i]] : 0;
            p.notes.push_back (n);
            Played q; q.start = notes[i].start; q.end = q.start + notes[i].length; q.pitch = n.pitch; q.string = n.string;
            played.push_back (q);
        }
        const auto next = followers (played);
        for (size_t i = 0; i < notes.size(); ++i) p.notes[i].next = next[i];
        decorate (p.notes);
        for (int b = 0; b < bars; ++b)
        {
            Bar bar; bar.start = b * 4 * kQuarter;
            s.bars.push_back (bar); s.form.push_back ({}); s.minor.push_back (false);
        }
        SheetStaff staff;
        staff.clef = "treble8";
        for (int i = 0; i < (int) notes.size(); ++i) staff.notes.push_back (i);
        staff.bars = write (notes, s.bars, {});
        p.staves.push_back (std::move (staff));
        s.parts.push_back (std::move (p));
        s.tempos.push_back ({ 0, 133 });
        return s;
    }

    void writtenAndRead()
    {
        beginTest ("written as MusicXML and ASCII tab, and read back");
        const double t = 1.0 / 3.0;
        const std::vector<Note> notes { { 0, 1, 52 }, { 1, 0.5, 55 }, { 1.5, 0.5, 57 }, { 2, t, 60 }, { 2 + t, t, 62 }, { 2 + 2 * t, t, 64 }, { 3, 2, 67 },
                                        { 5, 1, 52 }, { 5, 1, 59 }, { 6, 1.5, 64 }, { 7.5, 0.5, 65 } };
        auto s = sheetOf (notes, { 40, 45, 50, 55, 59, 64 }, 3, [] (auto& n)
        {
            n[0].technique.palmMute = true;
            n[1].technique.hammer = true;
            n[3].technique.vibrato = 1;
            n[4].technique.slideTo = SlideTo::shift;
            n[6].technique.bend = { { 0, 0.0f }, { 60, 2.0f } };
            n[7].technique.accent = 1; n[8].technique.letRing = true;
            n[9].technique = Technique::fromText ("harm:1");
            n[10].dead = true;
        });
        s.form[0].opens = true; s.form[1].repeats = 2; s.form[1].endings = 3; s.form[2].endings = 4;
        s.sections.push_back ({ 4 * kQuarter, "Chorus" });
        s.chords.push_back ({ 0, "Em7", ChordFrets::fromText ("0 2 0 0 0 0") });
        s.chords.push_back ({ 6 * kQuarter, "F#m/C#", {} });
        s.parts[0].lyrics[0] = { "Hel-", "Good" }; s.parts[0].lyrics[kQuarter] = { "lo", "bye" };

        juce::String problem;
        const auto xml = toMusicXml (s);
        const auto x = readMusicXml (blockOf (xml), problem);
        expect (x.has_value(), problem);
        if (x)
        {
            const auto text = told (*x);
            const char* parts[] { "0:0+1 52[4.2]{pm}\"Hel-\"\"Good\"", "0:1+0.5 55", "{h}", "0:2.333+0.333 62", "{sl:1}", "0:3+1 67", "bend:0/0,60/200", "1:0+1 67", "~", "1:3.5+0.5 65", "\"lo\"\"bye\"" };
            for (auto* p : parts) expect (text.contains (p), juce::String (p) + " in " + text);
            expect (x->bars[0].opens && x->bars[1].repeats == 2 && x->bars[1].endings == 3 && x->bars[2].endings == 4);
            expectEquals (x->bars[1].marker, juce::String ("Chorus"));
            expectEquals (x->tempos.front().bpm, 133);
            expect (x->chords.size() == 2 && x->chords[0].name == "Em7" && x->chords[0].frets == std::vector<int> { 0, 2, 0, 0, 0, 0 } && x->chords[1].name == "F#m/C#" && std::abs (x->chords[1].at - 2.0) < 1.0e-6);
            expect (x->tracks[0].strings == std::vector<int> { 64, 59, 55, 50, 45, 40 });
        }

        const auto tab = toAsciiTab (s);
        const auto a = readAsciiTab (tab, problem);
        expect (a.has_value(), problem);
        if (a)
        {
            juce::StringArray from, to;
            for (auto& n : notes) from.add (juce::String (n.start, 2) + " " + juce::String (n.pitch));
            for (size_t b = 0; b < a->bars.size(); ++b)
                for (auto& beat : a->tracks[0].bars[b][0])
                    for (auto& n : beat.notes) to.add (juce::String ((double) b * 4.0 + beat.start, 2) + " " + (n.dead ? juce::String ("65") : juce::String (a->tracks[0].strings[(size_t) n.string - 1] + n.fret)));
            from.sort (false); to.sort (false);
            expectEquals (to.joinIntoString (", "), from.joinIntoString (", "), tab);
            expect (a->bars[0].opens && a->bars[1].repeats == 2 && a->bars[1].endings == 3 && a->bars[2].endings == 4, tab);
            expectEquals (a->bars[1].marker, juce::String ("Chorus"));
            expectEquals (a->tempos.front().bpm, 133);
        }
    }

    //== Guitar Pro 6 to 8 =====================================================
    static juce::String gpif()
    {
        auto prop = [] (const char* name, const juce::String& what) { return "<Property name=\"" + juce::String (name) + "\">" + what + "</Property>"; };
        auto note = [&] (int id, int string, int fret, const juce::String& more = {}, const juce::String& props = {})
        {
            return "<Note id=\"" + juce::String (id) + "\">" + more + "<Properties>" + prop ("String", "<String>" + juce::String (string) + "</String>") + prop ("Fret", "<Fret>" + juce::String (fret) + "</Fret>") + props + "</Properties></Note>";
        };
        auto beat = [] (int id, int rhythm, const juce::String& notes, const juce::String& more = {})
        {
            return "<Beat id=\"" + juce::String (id) + "\"><Dynamic>MF</Dynamic><Rhythm ref=\"" + juce::String (rhythm) + "\"/>" + (notes.isEmpty() ? juce::String() : "<Notes>" + notes + "</Notes>") + more + "</Beat>";
        };
        const juce::String on ("<Enable/>");
        juce::String x ("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<GPIF><GPVersion>7</GPVersion><Score><Title><![CDATA[A <b> & B]]></Title><Artist><![CDATA[Nobody]]></Artist></Score>"
            "<MasterTrack><Tracks>0 1 2</Tracks><Automations><Automation><Type>Tempo</Type><Bar>0</Bar><Position>0</Position><Value>80 3</Value></Automation>"
            "<Automation><Type>Tempo</Type><Bar>1</Bar><Position>0.5</Position><Value>90 2</Value></Automation></Automations></MasterTrack><Tracks>"
            "<Track id=\"0\"><Name><![CDATA[Lead]]></Name><Color>10 20 30</Color><Sounds><Sound><MIDI><Program>30</Program></MIDI></Sound></Sounds><Staves><Staff><Properties>"
            "<Property name=\"CapoFret\"><Fret>2</Fret></Property><Property name=\"Tuning\"><Pitches>38 45 50 55 59 64</Pitches></Property>"
            "<Property name=\"DiagramCollection\"><Items><Item id=\"4\" name=\"D5\"><Diagram baseFret=\"0\"><Fret string=\"0\" fret=\"0\"/><Fret string=\"1\" fret=\"0\"/><Fret string=\"2\" fret=\"0\"/></Diagram></Item></Items></Property>"
            "</Properties></Staff></Staves></Track>"
            "<Track id=\"1\"><Name>Keys</Name><GeneralMidi table=\"Instrument\"><Program>0</Program></GeneralMidi><Staves><Staff/><Staff/></Staves></Track>"
            "<Track id=\"2\"><Name>Kit</Name><InstrumentSet><Type>drumKit</Type><Elements><Element><Articulations><Articulation><OutputMidiNumber>38</OutputMidiNumber></Articulation>"
            "<Articulation><OutputMidiNumber>36</OutputMidiNumber></Articulation></Articulations></Element></Elements></InstrumentSet></Track></Tracks>"
            "<MasterBars><MasterBar><Key><AccidentalCount>-1</AccidentalCount><Mode>Minor</Mode></Key><Time>4/4</Time><Repeat start=\"true\" end=\"false\" count=\"0\"/><Section><Letter>A</Letter><Text><![CDATA[Verse]]></Text></Section><Bars>0 10 11 20</Bars></MasterBar>"
            "<MasterBar><Time>3/4</Time><TripletFeel>Triplet8th</TripletFeel><Repeat start=\"false\" end=\"true\" count=\"3\"/><AlternateEndings>1 2</AlternateEndings><Bars>1 10 11 21</Bars><Directions><Jump>DaCapoAlFine</Jump><Target>Fine</Target></Directions></MasterBar></MasterBars>"
            "<Bars><Bar id=\"0\"><Clef>G2</Clef><Voices>0 -1 -1 -1</Voices></Bar><Bar id=\"1\"><Clef>G2</Clef><Voices>1 2 -1 -1</Voices></Bar><Bar id=\"10\"><Clef>G2</Clef><Voices>10 -1 -1 -1</Voices></Bar>"
            "<Bar id=\"11\"><Clef>F4</Clef><Voices>11 -1 -1 -1</Voices></Bar><Bar id=\"20\"><Clef>Neutral</Clef><Voices>20 -1 -1 -1</Voices></Bar><Bar id=\"21\"><Clef>Neutral</Clef><SimileMark>Simple</SimileMark></Bar></Bars>"
            "<Voices><Voice id=\"0\"><Beats>0 1 2 3 4 5</Beats></Voice><Voice id=\"1\"><Beats>6 7</Beats></Voice><Voice id=\"2\"><Beats>8</Beats></Voice><Voice id=\"10\"><Beats>10</Beats></Voice><Voice id=\"11\"><Beats>11</Beats></Voice><Voice id=\"20\"><Beats>20 21</Beats></Voice></Voices><Beats>");
        x << beat (0, 0, "0", "<Chord>4</Chord><Lyrics><Line>Hel-</Line><Line>Good</Line></Lyrics>") << beat (1, 2, "1") << beat (2, 2, "2") << beat (3, 2, "3") << beat (4, 1, "4", "<GraceNotes>OnBeat</GraceNotes>") << beat (5, 3, "5 6")
          << beat (6, 0, "7") << beat (7, 0, {}) << beat (8, 3, "8") << beat (10, 3, "10 11") << beat (11, 3, "12") << beat (20, 1, "20") << beat (21, 1, "21")
          << "</Beats><Notes>"
          << note (0, 0, 0, "<LetRing/>", prop ("PalmMuted", on)) << note (1, 3, 2, {}, prop ("HopoOrigin", on)) << note (2, 3, 4, "<Vibrato>Wide</Vibrato>") << note (3, 3, 5, "<Accent>9</Accent>", prop ("Slide", "<Flags>17</Flags>"))
          << note (4, 4, 3, {}, prop ("HopoOrigin", on)) << note (5, 4, 5, "<Trill>68</Trill><Tie origin=\"true\" destination=\"false\"/>")
          << note (6, 5, 7, "<AntiAccent>Normal</AntiAccent>", prop ("Bended", on) + prop ("BendOriginValue", "<Float>0</Float>") + prop ("BendDestinationValue", "<Float>100</Float>") + prop ("BendDestinationOffset", "<Float>50</Float>"))
          << note (7, 4, 5, "<Tie origin=\"false\" destination=\"true\"/>") << note (8, 1, 12, {}, prop ("HarmonicType", "<HType>Artificial</HType>") + prop ("HarmonicFret", "<HFret>7</HFret>") + prop ("Muted", on))
          << "<Note id=\"10\"><Properties>" << prop ("Midi", "<Number>64</Number>") << "</Properties></Note><Note id=\"11\"><Properties>" << prop ("Tone", "<Step>7</Step>") << prop ("Octave", "<Number>5</Number>") << "</Properties></Note>"
          << "<Note id=\"12\"><Properties>" << prop ("Midi", "<Number>36</Number>") << "</Properties></Note>"
          << "<Note id=\"20\"><InstrumentArticulation>1</InstrumentArticulation><Properties/></Note><Note id=\"21\"><InstrumentArticulation>0</InstrumentArticulation><Properties/></Note></Notes>"
             "<Rhythms><Rhythm id=\"0\"><NoteValue>Quarter</NoteValue></Rhythm><Rhythm id=\"1\"><NoteValue>Eighth</NoteValue></Rhythm><Rhythm id=\"2\"><NoteValue>Eighth</NoteValue><PrimaryTuplet num=\"3\" den=\"2\"/></Rhythm>"
             "<Rhythm id=\"3\"><NoteValue>Half</NoteValue><AugmentationDot count=\"1\"/></Rhythm></Rhythms></GPIF>";
        return x.replace ("<Rhythm ref=\"3\"/><Notes>5 6", "<Rhythm ref=\"4\"/><Notes>5 6").replace ("</Rhythms>", "<Rhythm id=\"4\"><NoteValue>Half</NoteValue></Rhythm></Rhythms>");
    }

    /** Guitar Pro 6's own container, plain and packed. */
    static juce::MemoryBlock sectors (const juce::MemoryBlock& file)
    {
        constexpr size_t sector = 0x1000;
        const size_t count = (file.getSize() + sector - 1) / sector;
        juce::MemoryBlock out (4 + sector * (2 + count), true);
        out.copyFrom ("BCFS", 0, 4);
        auto put = [&] (size_t at, size_t n) { const auto v = juce::ByteOrder::swapIfBigEndian ((juce::uint32) n); out.copyFrom (&v, (int) (4 + at), 4); };
        put (sector, 2);
        out.copyFrom ("score.gpif", (int) (4 + sector + 4), 10);
        put (sector + 0x8c, file.getSize());
        for (size_t i = 0; i < count; ++i) put (sector + 0x94 + i * 4, 2 + i);
        out.copyFrom (file.getData(), (int) (4 + sector * 2), file.getSize());
        return out;
    }
    static juce::MemoryBlock packed (const juce::MemoryBlock& plain)
    {
        std::vector<bool> bits;
        auto high = [&] (size_t v, int n) { while (--n >= 0) bits.push_back ((v >> n & 1) != 0); };
        auto low  = [&] (size_t v, int n) { for (int i = 0; i < n; ++i) bits.push_back ((v >> i & 1) != 0); };
        const auto* d = static_cast<const juce::uint8*> (plain.getData());
        for (size_t i = 0; i < plain.getSize();)
        {
            size_t back = 0, length = 0;
            for (size_t b = 1; b <= juce::jmin ((size_t) 255, i); ++b)
            {
                size_t n = 0;
                while (n < b && n < 255 && i + n < plain.getSize() && d[i + n] == d[i + n - b]) ++n;
                if (n > length) { length = n; back = b; }
            }
            if (length > 3) { high (1, 1); high (8, 4); low (back, 8); low (length, 8); i += length; }
            else            { high (0, 1); low (1, 2); high (d[i], 8); ++i; }
        }
        juce::MemoryBlock out (8 + (bits.size() + 7) / 8, true);
        out.copyFrom ("BCFZ", 0, 4);
        const auto size = juce::ByteOrder::swapIfBigEndian ((juce::uint32) plain.getSize());
        out.copyFrom (&size, 4, 4);
        for (size_t i = 0; i < bits.size(); ++i) if (bits[i]) out[8 + i / 8] = (char) ((juce::uint8) out[8 + i / 8] | 0x80 >> (i & 7));
        return out;
    }

    void guitarPro7()
    {
        namespace GP = Aerion::GuitarPro;
        beginTest ("Guitar Pro 6, 7 and 8: what the file says, in each container");
        const auto plain = blockOf (gpif());
        juce::MemoryBlock zipped;
        {
            juce::ZipFile::Builder zip;
            zip.addEntry (new juce::MemoryInputStream (blockOf ("7"), true), 9, "VERSION", {});
            zip.addEntry (new juce::MemoryInputStream (plain, true), 9, "Content/score.gpif", {});
            juce::MemoryOutputStream out (zipped, false);
            zip.writeToStream (out, nullptr);
        }
        juce::String problem;
        for (auto& data : { zipped, sectors (plain), packed (sectors (plain)) })
        {
            const auto s = GP::read (data, problem);
            expect (s.has_value(), problem);
            if (! s) continue;
            expectEquals (s->title, juce::String ("A <b> & B"));
            expectEquals (s->artist, juce::String ("Nobody"));
            expect (s->bars.size() == 2 && s->bars[0].key == -1 && s->bars[0].minor && s->bars[0].opens && s->bars[0].marker == "Verse");
            expect (s->bars[1].numerator == 3 && s->bars[1].repeats == 2 && s->bars[1].endings == 3 && s->bars[1].feel == 8 && s->jumps[3] == 1 && s->signs[4] == 1);
            expect (s->tempos.size() == 2 && s->tempos[0].bpm == 120 && s->tempos[1].bpm == 90 && s->tempos[1].bar == 1 && std::abs (s->tempos[1].beat - 1.5) < 1.0e-9);
            expectEquals ((int) s->tracks.size(), 3);
            const auto& t = s->tracks[0];
            expect (t.strings == std::vector<int> { 64, 59, 55, 50, 45, 38 } && t.capo == 2 && t.program == 30 && t.colour == juce::Colour (10, 20, 30));
            expect (t.bars[0][0][0].chord == "D5" && t.bars[0][0][0].frets == std::vector<int> { 0, 0, 0, -1, -1, -1 });
            const auto text = told (t);
            for (auto* p : { "0:0+1 40[6.0]{pm lr}\"Hel-\"\"Good\"", "0:1+0.333 59[3.2]{h}", "{vib:2}", "{st ac:1 sl:1 si:1}", "0:2+2 66[2.5]{gr:-2,3,0,1 tr:2,16}", "{gh bend:0/0,30/200,60/200}", "1:0+1 66[2.5]~", "1:0+3 59[5.12]'x{harm:2 lift:19}" })
                expect (text.contains (p), juce::String (p) + " in " + text);
            expectEquals (s->tracks[1].clef, juce::String ("grand"));
            expect (s->tracks[1].strings.empty() && s->tracks[1].bars[0][0].size() == 2 && told (s->tracks[1]).startsWith ("0:0+3 64 0:0+3 67 0:0+3 36"), "both hands");
            expect (s->tracks[2].drums && s->tracks[2].bars[1][0].size() == 2 && s->tracks[2].bars[1][0][0].notes[0].pitch == 36 && s->tracks[2].bars[1][0][1].notes[0].pitch == 38, "a bar like the one before");
        }

        // Damaged: read or refused, never worse.
        juce::Random rng (7);
        int refused = 0;
        for (auto& data : { zipped, sectors (plain), packed (sectors (plain)) })
            for (int run = 0; run < 150; ++run)
            {
                auto broken = data;
                if (run % 3 == 0) broken.setSize ((size_t) rng.nextInt ((int) data.getSize()));
                else for (int k = 0; k < 4; ++k) broken[4 + rng.nextInt ((int) data.getSize() - 4)] = (char) rng.nextInt (256);
                if (const auto s = GP::read (broken, problem)) s->order(); else ++refused;
            }
        expect (refused > 100);
        juce::String deep ("<GPIF>");
        for (int i = 0; i < 100000; ++i) deep << "<a>";
        expect (! GP::read (sectors (blockOf (deep)), problem).has_value() && problem.contains ("damaged"));
    }

    void pedal()
    {
        beginTest ("the sustain pedal: pressed and lifted, in MusicXML and MIDI");
        auto s = sheetOf ({ { 0, 1, 60 }, { 1, 1, 64 }, { 2, 2, 67 }, { 4, 4, 72 } }, {}, 2, [] (auto&) {});
        s.parts[0].pedals = { { 0, kQuarter * 2 }, { kQuarter * 2, kQuarter * 4 }, { kQuarter * 5, kQuarter * 8 } };
        juce::String problem;
        const auto x = readMusicXml (blockOf (toMusicXml (s)), problem);
        expect (x.has_value(), problem);
        juce::String feet;
        if (x) for (auto& f : x->tracks[0].pedal) feet << f.bar << ":" << f.at << (f.down ? "+ " : "- ");
        expectEquals (feet, juce::String ("0:0+ 0:2- 0:2+ 0:4- 1:1+ 1:4- "));

        AudioEngineManager engine;
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionPedal", ".musicxml");
        file.replaceWithText (toMusicXml (s));
        auto* clip = engine.importMidiFile (file, nullptr, 0.0);
        file.deleteFile();
        expect (clip != nullptr);
        if (clip == nullptr) return;
        auto& list = clip->getSequence();
        auto told = [&] { juce::StringArray out; for (auto& p : pressesOf (list, 8.0)) out.add (juce::String (p.from, 2) + "-" + juce::String (p.to, 2)); return out.joinIntoString (" "); };
        expectEquals (told(), juce::String ("0.00-2.00 2.08-4.00 5.00-7.98"));
        bool down = false, up = false;
        const auto midi = toMidiFile (engine);
        for (int t = 0; t < midi.getNumTracks(); ++t)
            for (auto* e : *midi.getTrack (t)) { down = down || e->message.isSustainPedalOn(); up = up || e->message.isSustainPedalOff(); }
        expect (down && up, "the MIDI file has the pedal");

        pressPedal (list, 1.0, 3.0, nullptr);                // over the change: what lies outside stays
        expectEquals (told(), juce::String ("0.00-1.00 1.08-3.00 3.08-4.00 5.00-7.98"));
        liftPedal (list, 2.0, 6.0, nullptr);
        expectEquals (told(), juce::String ("0.00-1.00 1.08-2.00 6.08-7.98"));
    }

    void midi()
    {
        beginTest ("MIDI: tracks, tempo and bars as they are");
        AudioEngineManager engine;
        auto& edit = engine.getEdit();
        for (auto* t : te::getAudioTracks (edit))
            for (auto* c : juce::Array<te::Clip*> (t->getClips())) c->removeFromParent();
        engine.setTempoChange (0.0, 90.0, false);
        engine.setTimeSigAtBeat (0.0, 6, 8);
        auto add = [&] (const char* name, const char* tuning, std::vector<int> pitches, double from)
        {
            auto* track = engine.addMidiTrack();
            track->setName (name);
            track->state.setProperty (IDs::scoreTuning, tuning, nullptr);
            const auto start = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (from)), end = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (from + 12.0));
            auto clip = track->insertMIDIClip ({ start, end }, nullptr);
            for (int i = 0; i < (int) pitches.size(); ++i) clip->getSequence().addNote (pitches[(size_t) i], te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1), 80 + i, 0, nullptr);
            return clip;
        };
        auto lead = add ("Lead", "40 45 50 55 59 64", { 60, 62, 64 }, 6.0);
        lead->getSequence().getNotes()[1]->state.setProperty (IDs::scoreTechnique, "bend:0/0,60/200", nullptr);
        lead->getSequence().getNotes()[0]->state.setProperty (IDs::scoreLyric, "La", nullptr);
        add ("Kit", "drums", { 36, 38 }, 0.0);

        juce::MemoryOutputStream out;
        expect (toMidiFile (engine).writeTo (out));
        juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
        juce::MidiFile file;
        expect (file.readFrom (in));
        expectEquals (file.getNumTracks(), 3);
        if (file.getNumTracks() == 3)
        {
            juce::String notes, words;
            int channel = 0; bool bent = false;
            for (auto* e : *file.getTrack (1))
            {
                if (e->message.isNoteOn()) { notes << e->message.getNoteNumber() << "@" << juce::roundToInt (e->message.getTimeStamp()) << " "; channel = e->message.getChannel(); }
                bent = bent || (e->message.isPitchWheel() && e->message.getPitchWheelValue() > 12000);
                if (e->message.isTextMetaEvent()) words << e->message.getTextFromTextMetaEvent() << " ";
            }
            expectEquals (notes, juce::String ("60@2880 62@3360 64@3840 "));      // eighths, from the second bar on
            expect (bent && channel == 1);
            expectEquals (words, juce::String ("Lead La "));
            for (auto* e : *file.getTrack (2)) if (e->message.isNoteOn()) expectEquals (e->message.getChannel(), 10);
            bool tempo = false, bars = false;
            for (auto* e : *file.getTrack (0))
            {
                tempo = tempo || (e->message.isTempoMetaEvent() && std::abs (e->message.getTempoSecondsPerQuarterNote() - 60.0 / 90.0) < 1.0e-4);
                if (e->message.isTimeSignatureMetaEvent()) { int n = 0, d = 0; e->message.getTimeSignatureInfo (n, d); bars = bars || (n == 6 && d == 8); }
            }
            expect (tempo && bars);
        }
    }
};

static ScoreFileTests scoreFileTests;
