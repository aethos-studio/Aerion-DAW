#include "GuitarPro.h"
#include "Sheet.h"
#include <unordered_map>

// Guitar Pro 6 (.gpx), 7 and 8 (.gp): the score is one XML document, "score.gpif", packed
// in a container of Guitar Pro's own or in a zip. Bars, voices, beats and notes stand in
// lists of their own and name each other by number.
namespace Aerion::GuitarPro
{
namespace
{
    using Xml = juce::XmlElement;
    struct Damaged {};
    constexpr size_t kMost = 256u << 20;      // unpacked

    //== The containers ========================================================
    /** The first four letters are "BCFZ": packed bit by bit. */
    juce::MemoryBlock unpack (const juce::uint8* data, size_t size)
    {
        if (size < 8) throw Damaged();
        const size_t length = juce::ByteOrder::littleEndianInt (data + 4), bits = size * 8;
        if (length > kMost) throw Damaged();
        size_t at = 64;
        auto bit = [&] { const int b = data[at >> 3] >> (7 - (at & 7)) & 1; ++at; return (size_t) b; };
        auto high = [&] (int n) { size_t v = 0; while (--n >= 0) v = v << 1 | bit(); return v; };
        auto low  = [&] (int n) { size_t v = 0; for (int i = 0; i < n; ++i) v |= bit() << i; return v; };

        std::vector<juce::uint8> out;
        out.reserve (juce::jmin (length, size * 16));
        while (out.size() < length && at < bits)
        {
            if (bit() != 0)                   // seen before: how far back, and how long
            {
                if (at + 4 > bits) break;
                const int n = (int) high (4);
                if (at + (size_t) n * 2 > bits) break;
                const size_t back = low (n), count = juce::jmin (back, low (n));
                if (back > out.size()) throw Damaged();
                const size_t from = out.size() - back;
                for (size_t i = 0; i < count; ++i) out.push_back (out[from + i]);
            }
            else
            {
                if (at + 2 > bits) break;
                const int n = (int) low (2);
                if (at + (size_t) n * 8 > bits) break;
                for (int i = 0; i < n; ++i) out.push_back ((juce::uint8) high (8));
            }
        }
        return { out.data(), juce::jmin (length, out.size()) };
    }

    /** "BCFS": files in sectors of 4096 bytes. */
    juce::MemoryBlock fileIn (const juce::MemoryBlock& whole, const juce::String& wanted)
    {
        constexpr size_t sector = 0x1000;
        if (whole.getSize() < 4 + sector) throw Damaged();
        const auto* data = static_cast<const juce::uint8*> (whole.getData()) + 4;
        const size_t size = whole.getSize() - 4;
        auto number = [&] (size_t at) -> size_t { return at + 4 <= size ? juce::ByteOrder::littleEndianInt (data + at) : 0; };
        for (size_t entry = sector; entry + 0x94 <= size; entry += sector)
        {
            if (number (entry) != 2) continue;
            const auto* name = reinterpret_cast<const char*> (data + entry + 4);
            if (juce::String::fromUTF8 (name, (int) strnlen (name, 127)) != wanted) continue;
            const size_t length = number (entry + 0x8c);
            if (length > size) throw Damaged();
            juce::MemoryBlock out;
            for (size_t list = entry + 0x94; out.getSize() < length; list += 4)
            {
                const size_t from = number (list) * sector;
                if (from == 0 || from >= size) break;
                out.append (data + from, juce::jmin (sector, size - from));
            }
            if (out.getSize() > length) out.setSize (length);
            return out;
        }
        throw Damaged();
    }

    std::unique_ptr<Xml> documentIn (const juce::MemoryBlock& data)
    {
        juce::MemoryBlock plain;
        const auto* bytes = static_cast<const juce::uint8*> (data.getData());
        if (data.getSize() > 4 && std::memcmp (bytes, "PK", 2) == 0)
        {
            juce::MemoryInputStream in (data, false);
            juce::ZipFile zip (in);
            const int index = zip.getIndexOfFileName ("Content/score.gpif");
            const auto* entry = zip.getEntry (index);
            if (entry == nullptr || entry->uncompressedSize > (juce::int64) kMost) throw Damaged();
            if (std::unique_ptr<juce::InputStream> s { zip.createStreamForEntry (index) }) s->readIntoMemoryBlock (plain, (juce::pointer_sized_int) kMost);
        }
        else plain = fileIn (std::memcmp (bytes, "BCFZ", 4) == 0 ? unpack (bytes, data.getSize()) : data, "score.gpif");

        // The parser calls itself for every level; the real thing has about ten, and no entities of its own.
        const auto* t = static_cast<const char*> (plain.getData());
        int depth = 0;
        for (size_t i = 0; i + 1 < plain.getSize(); ++i)
        {
            if (t[i] == '<' && t[i + 1] == '!' && i + 9 <= plain.getSize() && std::memcmp (t + i, "<![CDATA[", 9) == 0)
            {
                while (i + 2 < plain.getSize() && std::memcmp (t + i, "]]>", 3) != 0) ++i;
                continue;
            }
            if (t[i] == '<' && t[i + 1] == '!' && i + 3 < plain.getSize() && t[i + 2] != '-') throw Damaged();
            if (t[i] == '<' && t[i + 1] == '/') depth -= 2;
            if (t[i] == '<' && t[i + 1] != '?' && t[i + 1] != '!' && ++depth > 200) throw Damaged();
            if (t[i] == '/' && t[i + 1] == '>') --depth;
        }
        auto xml = juce::parseXML (juce::String::createStringFromData (t, (int) plain.getSize()));
        if (xml == nullptr || ! xml->hasTagName ("GPIF")) throw Damaged();
        return xml;
    }

    //== The document ==========================================================
    juce::String text (const Xml* e, const char* child)
    {
        const auto* c = e != nullptr ? e->getChildByName (child) : nullptr;
        return c != nullptr ? c->getAllSubText().trim() : juce::String();
    }
    std::vector<int> numbers (const juce::String& s)
    {
        std::vector<int> out;
        for (auto& t : juce::StringArray::fromTokens (s, " \t\r\n", {})) if (t.isNotEmpty()) out.push_back (t.getIntValue());
        return out;
    }
    /** What a <Property name="..."> holds. */
    const Xml* property (const Xml* e, const char* name)
    {
        if (const auto* all = e != nullptr ? e->getChildByName ("Properties") : nullptr)
            for (auto* p : all->getChildWithTagNameIterator ("Property")) if (p->getStringAttribute ("name") == name) return p;
        return nullptr;
    }
    bool has (const Xml* e, const char* name)                       { const auto* p = property (e, name); return p != nullptr && p->getChildByName ("Enable") != nullptr; }
    int extra (const Xml* e, int id, int otherwise)
    {
        if (const auto* all = e->getChildByName ("XProperties"))
            for (auto* p : all->getChildWithTagNameIterator ("XProperty")) if (p->getIntAttribute ("id") == id) return p->getFirstChildElement() != nullptr ? p->getFirstChildElement()->getAllSubText().getIntValue() : otherwise;
        return otherwise;
    }

    /** What sounds for each drum of Guitar Pro 6, by its variations. */
    int drumOf (int element, int variation)
    {
        static constexpr int drums[][3] { { 36, 36, 36 }, { 38, 40, 37 }, { 56, 56, 56 }, { 56, 56, 56 }, { 56, 56, 56 }, { 41, 41, 41 }, { 43, 43, 43 }, { 45, 45, 45 }, { 47, 47, 47 },
                                          { 50, 50, 50 }, { 42, 46, 46 }, { 44, 44, 44 }, { 57, 57, 57 }, { 49, 49, 49 }, { 55, 55, 55 }, { 51, 59, 53 }, { 52, 52, 52 } };
        return juce::isPositiveAndBelow (element, (int) std::size (drums)) ? drums[element][juce::jlimit (0, 2, variation)] : -1;
    }

    /** Semitones from the fretted note to a harmonic touched this many frets above it. */
    int liftAt (double frets)
    {
        static constexpr std::pair<double, int> nodes[] { { 2.4, 36 }, { 2.7, 34 }, { 3.2, 31 }, { 4, 28 }, { 5, 24 }, { 5.8, 34 }, { 7, 19 }, { 8.2, 36 }, { 9, 28 }, { 9.6, 34 }, { 12, 12 },
                                                          { 14.7, 34 }, { 16, 28 }, { 17, 36 }, { 19, 19 }, { 21.7, 34 }, { 24, 24 } };
        int lift = 12;
        double nearest = 0.6;
        for (auto& [at, up] : nodes) if (const double d = std::abs (at - frets); d < nearest) { nearest = d; lift = up; }
        return lift;
    }

    struct Reader
    {
        using List = std::unordered_map<int, const Xml*>;
        Song song;
        List bars, voices, beats, notes, rhythms;
        struct Part { int staves = 1; bool grand = false; std::vector<int> drums; std::unordered_map<int, std::pair<juce::String, std::vector<int>>> chords; };
        std::vector<Part> parts;
        size_t read = 0;
        bool words = false;

        void readFile (const juce::MemoryBlock& data)
        {
            const auto xml = documentIn (data);
            const auto* score = xml->getChildByName ("Score");
            song.title = text (score, "Title");
            song.artist = text (score, "Artist");

            auto list = [&] (List& l, const char* all, const char* one)
            {
                if (const auto* e = xml->getChildByName (all))
                    for (auto* c : e->getChildWithTagNameIterator (one)) l[c->getIntAttribute ("id", -1)] = c;
            };
            list (bars, "Bars", "Bar"); list (voices, "Voices", "Voice"); list (beats, "Beats", "Beat"); list (notes, "Notes", "Note"); list (rhythms, "Rhythms", "Rhythm");

            List tracks;
            list (tracks, "Tracks", "Track");
            const auto* master = xml->getChildByName ("MasterTrack");
            for (int id : numbers (text (master, "Tracks")))
                if (tracks.count (id) > 0 && parts.size() < 256) readTrack (*tracks[id]);

            if (const auto* all = xml->getChildByName ("MasterBars"))
                for (auto* m : all->getChildWithTagNameIterator ("MasterBar"))
                {
                    if (song.bars.size() >= 20000) throw Damaged();
                    readBar (*m);
                }
            if (song.bars.empty() || parts.empty()) throw Damaged();
            if (master != nullptr && master->getChildByName ("Anacrusis") != nullptr) moveUpbeat();
            if (words) { song.lyricTrack = -1; song.lyrics.clear(); }      // the beats have them already

            if (const auto* all = master != nullptr ? master->getChildByName ("Automations") : nullptr)
                for (auto* a : all->getChildWithTagNameIterator ("Automation"))
                {
                    const int bar = text (a, "Bar").getIntValue();
                    if (text (a, "Type") != "Tempo" || ! juce::isPositiveAndBelow (bar, (int) song.bars.size())) continue;
                    const auto value = juce::StringArray::fromTokens (text (a, "Value"), " ", {});
                    static constexpr double units[] { 1.0, 0.5, 1.0, 1.5, 2.0, 3.0 };     // the note that is counted, in quarters
                    const double bpm = value[0].getDoubleValue() * units[(size_t) juce::jlimit (0, 5, value[1].getIntValue())];
                    if (bpm > 0.0)
                        song.tempos.push_back ({ bar, juce::jlimit (0.0, 1.0, text (a, "Position").getDoubleValue()) * song.bars[(size_t) bar].length(), juce::jlimit (10, 999, juce::roundToInt (bpm)) });
                }
            std::stable_sort (song.tempos.begin(), song.tempos.end(), [] (auto& x, auto& y) { return x.bar != y.bar ? x.bar < y.bar : x.beat < y.beat; });
            if (song.tempos.empty() || song.tempos.front().bar > 0 || song.tempos.front().beat > 1.0e-6) song.tempos.insert (song.tempos.begin(), { 0, 0.0, 120 });

            for (auto& t : song.tracks)          // a keyboard or a voice has no strings
            {
                bool any = false, strings = false;
                for (auto& b : t.bars) for (auto& v : b) for (auto& beat : v) for (auto& n : beat.notes) { any = true; strings = strings || n.string > 0; }
                if ((any && ! strings) || std::all_of (t.strings.begin(), t.strings.end(), [] (int s) { return s == 0; })) t.strings.clear();
                if (! t.strings.empty() || t.drums) t.clef.clear();
            }
        }

        void readTrack (const Xml& e)
        {
            Track t;
            Part p;
            t.name = text (&e, "Name");
            if (const auto c = numbers (text (&e, "Color")); c.size() == 3)
                t.colour = juce::Colour ((juce::uint8) juce::jlimit (0, 255, c[0]), (juce::uint8) juce::jlimit (0, 255, c[1]), (juce::uint8) juce::jlimit (0, 255, c[2]));

            const Xml* about = &e;                // where the tuning stands: version 6 knows one staff only
            if (const auto* all = e.getChildByName ("Staves"))
            {
                p.staves = juce::jlimit (1, 8, all->getNumChildElements());
                if (const auto* first = all->getChildByName ("Staff")) about = first;
            }
            else if (const auto* i = e.getChildByName ("Instrument"); i != nullptr && i->getStringAttribute ("ref").endsWith ("-gs")) p.staves = 2;
            p.grand = p.staves > 1;

            if (const auto* midi = e.getChildByName ("GeneralMidi"))
            {
                t.program = juce::jlimit (0, 127, text (midi, "Program").getIntValue());
                t.drums = midi->getStringAttribute ("table") == "Percussion" || text (midi, "PrimaryChannel") == "9";
            }
            if (const auto* sounds = e.getChildByName ("Sounds"))
                if (const auto* sound = sounds->getChildByName ("Sound"))
                    t.program = juce::jlimit (0, 127, text (sound->getChildByName ("MIDI"), "Program").getIntValue());
            if (text (e.getChildByName ("MidiConnection"), "PrimaryChannel") == "9") t.drums = true;
            if (const auto* set = e.getChildByName ("InstrumentSet"))
            {
                t.drums = t.drums || text (set, "Type").equalsIgnoreCase ("drumKit");
                if (const auto* all = set->getChildByName ("Elements"))
                    for (auto* element : all->getChildWithTagNameIterator ("Element"))
                        if (const auto* ways = element->getChildByName ("Articulations"))
                            for (auto* way : ways->getChildWithTagNameIterator ("Articulation")) p.drums.push_back (text (way, "OutputMidiNumber").getIntValue());
            }

            const auto open = numbers (text (property (about, "Tuning"), "Pitches"));
            for (auto it = open.rbegin(); it != open.rend() && t.strings.size() < 12; ++it) t.strings.push_back (juce::jlimit (0, 127, *it));
            if (t.drums) t.strings.clear();
            t.capo = juce::jlimit (0, 24, text (property (about, "CapoFret"), "Fret").getIntValue());

            for (auto* name : { "DiagramCollection", "ChordCollection" })
                if (const auto* found = property (about, name))
                    if (const auto* items = found->getChildByName ("Items"))
                        for (auto* item : items->getChildWithTagNameIterator ("Item"))
                        {
                            const int id = item->getIntAttribute ("id", -1);
                            if (p.chords.count (id) > 0) continue;
                            auto& chord = p.chords[id];
                            chord.first = item->getStringAttribute ("name").trim();
                            if (const auto* d = item->getChildByName ("Diagram"))
                            {
                                chord.second.assign (t.strings.size(), -1);
                                const int base = d->getIntAttribute ("baseFret");
                                for (auto* f : d->getChildWithTagNameIterator ("Fret"))
                                    if (const int s = f->getIntAttribute ("string", -1), fret = base + f->getIntAttribute ("fret"); juce::isPositiveAndBelow (s, (int) chord.second.size()) && juce::isPositiveAndBelow (fret, 37))
                                        chord.second[(size_t) s] = fret;
                            }
                        }

            if (const auto* all = e.getChildByName ("Lyrics"); all != nullptr && song.lyricTrack < 0)
                for (auto* line : all->getChildWithTagNameIterator ("Line"))
                    if (const auto sung = text (line, "Text"); sung.isNotEmpty())
                    {
                        song.lyricTrack = (int) parts.size();
                        song.lyrics.push_back ({ juce::jmax (0, text (line, "Offset").getIntValue()), sung });
                    }
            parts.push_back (std::move (p));
            song.tracks.push_back (std::move (t));
        }

        void readBar (const Xml& m)
        {
            Bar b;
            const int index = (int) song.bars.size();
            const auto time = text (&m, "Time");
            b.numerator = time.upToFirstOccurrenceOf ("/", false, false).getIntValue();
            b.denominator = time.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if (b.numerator < 1 || b.numerator > 64 || b.denominator < 1 || b.denominator > 64 || ! juce::isPowerOfTwo (b.denominator)) throw Damaged();
            const auto* key = m.getChildByName ("Key");
            b.key = juce::jlimit (-7, 7, text (key, "AccidentalCount").getIntValue());
            b.minor = text (key, "Mode") == "Minor";
            if (const auto* r = m.getChildByName ("Repeat"))
            {
                b.opens = r->getStringAttribute ("start") == "true";
                if (r->getStringAttribute ("end") == "true") b.repeats = juce::jlimit (1, 99, r->getIntAttribute ("count", 2) - 1);
            }
            for (int n : numbers (text (&m, "AlternateEndings"))) if (n >= 1 && n <= 8) b.endings |= 1 << (n - 1);
            const auto feel = text (&m, "TripletFeel");
            b.feel = feel.startsWith ("Triplet") ? (feel.contains ("16") ? 16 : 8) : 0;
            if (const auto* s = m.getChildByName ("Section"))
            {
                b.marker = text (s, "Text");
                if (b.marker.isEmpty()) b.marker = text (s, "Letter");
            }
            if (const auto* d = m.getChildByName ("Directions"))
                for (auto* e : d->getChildIterator())
                {
                    static const juce::StringArray signs { "Coda", "DoubleCoda", "Segno", "SegnoSegno", "Fine" };
                    static const juce::StringArray jumps { "DaCapo", "DaCapoAlCoda", "DaCapoAlDoubleCoda", "DaCapoAlFine", "DaSegno", "DaSegnoAlCoda", "DaSegnoAlDoubleCoda", "DaSegnoAlFine",
                                                           "DaSegnoSegno", "DaSegnoSegnoAlCoda", "DaSegnoSegnoAlDoubleCoda", "DaSegnoSegnoAlFine", "DaCoda", "DaDoubleCoda" };
                    const auto name = e->getAllSubText().trim();
                    if (const int i = signs.indexOf (name); i >= 0 && e->hasTagName ("Target")) song.signs[(size_t) i] = index;
                    if (const int i = jumps.indexOf (name); i >= 0 && e->hasTagName ("Jump"))   song.jumps[(size_t) i] = index;
                }
            song.bars.push_back (b);

            const auto ids = numbers (text (&m, "Bars"));
            size_t next = 0;
            for (size_t k = 0; k < parts.size(); ++k)
            {
                auto& t = song.tracks[k];
                t.bars.emplace_back();
                for (int staff = 0; staff < parts[k].staves; ++staff, ++next)
                    if (next < ids.size())
                        if (const auto bar = bars.find (ids[next]); bar != bars.end()) readStaff (t, parts[k], *bar->second, staff, index);
            }
        }

        void readStaff (Track& t, const Part& p, const Xml& bar, int staff, int index)
        {
            if (index == 0 && staff == 0) t.clef = p.grand ? "grand" : text (&bar, "Clef").startsWith ("F") ? "bass" : "treble";
            if (const auto same = text (&bar, "SimileMark"); same.isNotEmpty())      // as the bar before, or the two before
            {
                const int from = index - (same == "Simple" ? 1 : 2);
                if (from >= 0 && staff == 0) t.bars[(size_t) index] = t.bars[(size_t) from];
                for (auto& v : t.bars[(size_t) index]) for (auto& b : v) for ([[maybe_unused]] auto& n : b.notes) count();
                return;
            }
            int number = -1;
            for (int id : numbers (text (&bar, "Voices")))
            {
                ++number;
                const auto voice = voices.find (id);
                if (voice == voices.end()) continue;
                auto& out = t.bars[(size_t) index][p.grand ? 0u : (size_t) (number & 1)];
                double start = 0.0;
                std::vector<std::pair<Note, bool>> graces;
                for (int b : numbers (text (voice->second, "Beats")))
                    if (const auto beat = beats.find (b); beat != beats.end()) start += readBeat (t, p, *beat->second, out, graces, start);
                std::stable_sort (out.begin(), out.end(), [] (auto& x, auto& y) { return x.start < y.start; });
            }
        }

        void count()                              { if (++read > 2000000) throw Damaged(); }

        double readBeat (const Track& t, const Part& p, const Xml& e, std::vector<Beat>& out, std::vector<std::pair<Note, bool>>& graces, double start)
        {
            using namespace Score;
            count();
            double length = 1.0;
            if (const auto* r = e.getChildByName ("Rhythm"))
                if (const auto found = rhythms.find (r->getIntAttribute ("ref", -1)); found != rhythms.end())
                {
                    static const juce::StringArray values { "Long", "DoubleWhole", "Whole", "Half", "Quarter", "Eighth", "16th", "32nd", "64th", "128th", "256th" };
                    const int v = values.indexOf (text (found->second, "NoteValue"));
                    if (v < 0) throw Damaged();
                    length = 16.0 / (1 << v);
                    if (const auto* dots = found->second->getChildByName ("AugmentationDot")) length *= 2.0 - std::pow (0.5, juce::jlimit (0, 4, dots->getIntAttribute ("count", 1)));
                    for (auto* tuplet : { "PrimaryTuplet", "SecondaryTuplet" })
                        if (const auto* x = found->second->getChildByName (tuplet))
                            if (const int n = x->getIntAttribute ("num"), d = x->getIntAttribute ("den"); n > 0 && d > 0 && n <= 64 && d <= 64) length *= (double) d / n;
                }

            Beat beat;
            beat.start = start; beat.length = length;
            if (const auto id = text (&e, "Chord"); id.isNotEmpty())
                if (const auto chord = p.chords.find (id.getIntValue()); chord != p.chords.end()) { beat.chord = chord->second.first; beat.frets = chord->second.second; }
            if (const auto* lines = e.getChildByName ("Lyrics"))
            {
                for (auto* line : lines->getChildWithTagNameIterator ("Line")) if (beat.words.size() < 8) beat.words.add (line->getAllSubText().trim());
                while (! beat.words.isEmpty() && beat.words[beat.words.size() - 1].isEmpty()) beat.words.remove (beat.words.size() - 1);
                words = words || ! beat.words.isEmpty();
            }

            // What is said of the whole beat belongs to each of its notes.
            Technique shared;
            static const juce::StringArray loud { "PPP", "PP", "P", "MP", "MF", "F", "FF", "FFF" };
            const int dynamic = loud.indexOf (text (&e, "Dynamic"));
            const int velocity = 15 + 16 * (dynamic >= 0 ? dynamic : 5);
            shared.fadeIn = text (&e, "Fadding") == "FadeIn";
            if (const auto speed = text (&e, "Tremolo"); speed.isNotEmpty()) shared.tremolo = speed == "1/2" ? 8 : speed == "1/4" ? 16 : 32;
            if (const auto* v = property (&e, "VibratoWTremBar")) shared.vibrato = text (v, "Strength") == "Wide" ? 2 : 1;
            if (has (&e, "Slapped")) shared.hand = Hand::slap;
            if (has (&e, "Popped"))  shared.hand = Hand::pop;
            if (const auto* stroke = property (&e, "PickStroke")) shared.pick = text (stroke, "Direction") == "Up" ? -1 : 1;
            auto strum = [&] (const char* name, int id, int usual)
            {
                if (const auto* brush = property (&e, name))
                {
                    const int ticks = extra (&e, id, usual);                // 480 to a quarter
                    const int slow = ticks <= 15 ? 1 : ticks <= 30 ? 2 : ticks <= 60 ? 3 : ticks <= 120 ? 4 : ticks <= 240 ? 5 : 6;
                    shared.stroke = text (brush, "Direction") == "Up" ? -slow : slow;
                }
            };
            strum ("Arpeggio", 687931393, 120);
            strum ("Brush", 687935489, 60);
            if (const auto* w = e.getChildByName ("Whammy"))
                shared.whammy = curve (w->getDoubleAttribute ("originValue"), w->getDoubleAttribute ("originOffset"), w->getDoubleAttribute ("middleValue"), w->getDoubleAttribute ("middleOffset1", 50.0),
                                       w->getDoubleAttribute ("middleOffset2", 50.0), w->getDoubleAttribute ("destinationValue"), w->getDoubleAttribute ("destinationOffset", 100.0), true);
            else if (has (&e, "WhammyBar")) shared.whammy = curveOf (e, "WhammyBar");

            const auto grace = text (&e, "GraceNotes");
            for (int id : numbers (text (&e, "Notes")))
                if (const auto note = notes.find (id); note != notes.end())
                {
                    count();
                    Note n;
                    n.velocity = velocity;
                    n.technique = shared;
                    if (readNote (t, p, *note->second, n)) beat.notes.push_back (std::move (n));
                }
            if (grace.isNotEmpty())                   // no time of its own: it stands beside a note of the next beat
            {
                graces.clear();
                for (auto& n : beat.notes) graces.push_back ({ std::move (n), grace == "OnBeat" });
                return 0.0;
            }
            if (beat.notes.empty()) return length;
            for (auto& [g, onBeat] : graces)
            {
                auto host = std::find_if (beat.notes.begin(), beat.notes.end(), [&, &small = g] (auto& n) { return n.string == small.string && ! n.technique.grace; });
                if (host == beat.notes.end()) host = std::find_if (beat.notes.begin(), beat.notes.end(), [] (auto& n) { return ! n.technique.grace; });
                if (host == beat.notes.end() || t.drums) continue;
                const auto& with = g.technique;
                Grace small;
                small.dead = g.dead;
                small.onBeat = onBeat;
                small.step = g.dead ? 0 : juce::jlimit (-36, 36, pitchOf (t, g) - pitchOf (t, *host));
                small.link = with.hammer ? GraceLink::hammer : with.slideTo != SlideTo::none ? GraceLink::slide : ! with.bend.empty() ? GraceLink::bend : GraceLink::none;
                host->technique.grace = small;
            }
            graces.clear();
            out.push_back (std::move (beat));
            return length;
        }

        static int pitchOf (const Track& t, const Note& n)   { return n.pitch >= 0 ? n.pitch : n.string > 0 ? t.strings[(size_t) n.string - 1] + t.capo + n.fret : 60; }

        /** 100 is a whole tone, and the whole length. */
        static Score::Curve curve (double from, double fromAt, double middle, double at1, double at2, double to, double toAt, bool hasMiddle)
        {
            Score::Curve c;
            auto add = [&] (double at, double value) { c.push_back ({ juce::roundToInt (juce::jlimit (0.0, 100.0, at) * 0.6), (float) (juce::jlimit (-600.0, 600.0, value) / 50.0) }); };
            add (0.0, from);
            if (fromAt > 0.0) add (fromAt, from);
            if (hasMiddle) { add (at1, middle); if (at2 > at1) add (at2, middle); }
            add (toAt, to);
            if (toAt < 100.0) add (100.0, to);
            std::stable_sort (c.begin(), c.end(), [] (auto& a, auto& b) { return a.at < b.at; });
            c.erase (std::unique (c.begin(), c.end()), c.end());
            if (std::all_of (c.begin(), c.end(), [] (auto& p) { return p.semitones == 0.0f; })) c.clear();
            return c;
        }
        static Score::Curve curveOf (const Xml& e, const juce::String& name)
        {
            auto value = [&] (const char* what, double otherwise)
            {
                const auto* p = property (&e, (name + what).toRawUTF8());
                const auto s = text (p, "Float");
                return s.isNotEmpty() ? s.getDoubleValue() : otherwise;
            };
            const double one = value ("MiddleOffset1", value ("MiddleOffset2", 50.0));
            return curve (value ("OriginValue", 0.0), value ("OriginOffset", 0.0), value ("MiddleValue", 0.0), one, value ("MiddleOffset2", one),
                          value ("DestinationValue", 0.0), value ("DestinationOffset", 100.0), property (&e, (name + "MiddleValue").toRawUTF8()) != nullptr);
        }

        bool readNote (const Track& t, const Part& p, const Xml& e, Note& n)
        {
            using namespace Score;
            auto& q = n.technique;
            n.string = 0;
            if (t.drums)
            {
                if (const auto* element = property (&e, "Element"))
                    n.pitch = drumOf (text (element, "Element").getIntValue(), text (property (&e, "Variation"), "Variation").getIntValue());
                else if (const auto way = text (&e, "InstrumentArticulation"); way.isNotEmpty())
                {
                    const int i = way.getIntValue();
                    n.pitch = juce::isPositiveAndBelow (i, (int) p.drums.size()) ? p.drums[(size_t) i] : i;
                }
                if (n.pitch <= 0)                         // drums written on strings: the fret is the drum
                    if (const auto fret = text (property (&e, "Fret"), "Fret"); fret.isNotEmpty()) n.pitch = fret.getIntValue();
                if (n.pitch <= 0 || n.pitch > 127) return false;
                n.fret = n.pitch;
            }
            else
            {
                const auto string = text (property (&e, "String"), "String");
                if (const int s = string.getIntValue(); string.isNotEmpty() && juce::isPositiveAndBelow (s, (int) t.strings.size()))
                {
                    n.string = (int) t.strings.size() - s;
                    n.fret = juce::jlimit (0, 99, text (property (&e, "Fret"), "Fret").getIntValue());
                }
                else
                {
                    if (const auto midi = text (property (&e, "Midi"), "Number"); midi.isNotEmpty()) n.pitch = midi.getIntValue();
                    else if (const auto* tone = property (&e, "Tone")) n.pitch = text (tone, "Step").getIntValue() + 12 * text (property (&e, "Octave"), "Number").getIntValue();
                    if (n.pitch < 0 || n.pitch > 127) return false;
                }
            }
            if (const auto own = text (&e, "Velocity"); own.isNotEmpty()) n.velocity = juce::jlimit (1, 127, own.getIntValue());
            if (const auto* tie = e.getChildByName ("Tie")) n.tied = tie->getStringAttribute ("destination") == "true";
            n.dead = has (&e, "Muted");
            q.ghost = text (&e, "AntiAccent").isNotEmpty();
            const int accent = text (&e, "Accent").getIntValue();
            q.staccato = (accent & 1) != 0;
            q.accent = accent & 4 ? 2 : accent & 8 ? 1 : 0;
            q.letRing = e.getChildByName ("LetRing") != nullptr;
            q.palmMute = has (&e, "PalmMuted");
            q.hammer = has (&e, "HopoOrigin");
            if (has (&e, "Tapped")) q.hand = Hand::tap;
            if (const auto v = text (&e, "Vibrato"); v.isNotEmpty()) q.vibrato = juce::jmax (q.vibrato, v == "Wide" ? 2 : 1);
            if (has (&e, "Bended")) q.bend = curveOf (e, "Bend");
            const int slide = text (property (&e, "Slide"), "Flags").getIntValue();
            q.slideTo  = slide & 1 ? SlideTo::shift : slide & 2 ? SlideTo::legato : SlideTo::none;
            q.slideOut = slide & (4 | 64) ? SlideOut::down : slide & (8 | 128) ? SlideOut::up : SlideOut::none;      // 64, 128: with the pick's edge
            q.slideIn  = slide & 16 ? SlideIn::below : slide & 32 ? SlideIn::above : SlideIn::none;
            if (const auto kind = text (property (&e, "HarmonicType"), "HType").toLowerCase(); kind.isNotEmpty() && kind != "noharmonic")
            {
                q.harmonic = kind == "natural" ? Harmonic::natural : kind == "tap" ? Harmonic::tapped : kind == "pinch" ? Harmonic::pinch : kind == "semi" ? Harmonic::semi : Harmonic::artificial;
                const double at = text (property (&e, "HarmonicFret"), "HFret").getDoubleValue();
                if (q.harmonic != Harmonic::natural || at != std::floor (at)) q.harmonicLift = liftAt (at);
            }
            if (const auto with = text (&e, "Trill"); with.isNotEmpty() && ! t.drums)
                if (const int step = with.getIntValue() - pitchOf (t, n); step != 0)
                {
                    const int ticks = extra (&e, 688062467, 120);
                    q.trill = Trill { juce::jlimit (-24, 24, step), ticks >= 120 ? 16 : ticks >= 60 ? 32 : 64 };
                }
            return true;
        }

        /** A short first bar: its notes lead into the second one. */
        void moveUpbeat()
        {
            double end = 0.0;
            for (auto& t : song.tracks) for (auto& v : t.bars.front()) for (auto& b : v) end = juce::jmax (end, b.start + b.length);
            if (const double late = song.bars.front().length() - end; end > 0.0 && late > 1.0e-6)
                for (auto& t : song.tracks) for (auto& v : t.bars.front()) for (auto& b : v) b.start += late;
        }
    };
}

bool isPacked (const juce::MemoryBlock& data)
{
    const auto* d = static_cast<const char*> (data.getData());
    return data.getSize() > 4 && (std::memcmp (d, "PK\3\4", 4) == 0 || std::memcmp (d, "BCFZ", 4) == 0 || std::memcmp (d, "BCFS", 4) == 0);
}

std::optional<Song> readPacked (const juce::MemoryBlock& data, juce::String& problem)
{
    try
    {
        Reader r;
        r.readFile (data);
        return std::move (r.song);
    }
    catch (const Damaged&)
    {
        problem = "The Guitar Pro file is damaged or locked, or Aerion cannot read this kind yet.";
        return {};
    }
}
}
