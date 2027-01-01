// Detect Chords (Milestone 7, step 7): chords from synthesized audio and from
// notes, placing them on a clip, the cache format, and the undoable markers.

#include <JuceHeader.h>
#include "../AI/AudioAnalysis.h"
#include "../AI/ClipAnalysis.h"
#include "../AudioEngine.h"
#include "../ProjectData.h"
#include "../UI/LiveChord.h"
#include "../KeyboardTouch.h"
#include "../Devices/Device.h"

namespace
{
    namespace A = Aerion::AI::Analysis;

    // I–V–vi–IV in C: C, G, Am, F, two seconds each, as triads in two octaves.
    const std::vector<std::vector<int>> progression { { 48, 60, 64, 67 }, { 43, 59, 62, 67 },
                                                      { 45, 60, 64, 69 }, { 41, 60, 65, 69 } };
    const juce::StringArray progressionNames { "C", "G", "Am", "F" };

    /** Each chord for `chordSeconds`, notes with `harmonics` overtones at
        1/h^power: power 2 is soft (a few harmonics, as an electric piano has),
        power 1 bright (a sawtooth-like pad or a guitar). */
    std::vector<float> synthesize (double rate, double chordSeconds,
                                   const std::vector<std::vector<int>>& chords = progression,
                                   int harmonics = 4, double power = 2.0)
    {
        const int per = (int) (chordSeconds * rate);
        std::vector<float> out ((size_t) per * chords.size(), 0.0f);
        for (size_t k = 0; k < chords.size(); ++k)
            for (int pitch : chords[k])
            {
                const double hz = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
                for (int i = 0; i < per; ++i)
                {
                    const double t = i / rate;
                    const double env = std::exp (-t * 1.5) * juce::jmin (1.0, t * 200.0);
                    double v = 0.0;
                    for (int h = 1; h <= harmonics; ++h)
                        if (hz * h < rate * 0.45)
                            v += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / std::pow ((double) h, power);
                    out[k * (size_t) per + (size_t) i] += (float) (0.08 * env * v);
                }
            }
        return out;
    }

    std::vector<A::TimedNote> progressionNotes (double chordSeconds, const std::vector<std::vector<int>>& chords = progression)
    {
        std::vector<A::TimedNote> notes;
        for (size_t k = 0; k < chords.size(); ++k)
            for (int pitch : chords[k])
                notes.push_back ({ pitch, k * chordSeconds, chordSeconds * 0.95, 0.8f });
        return notes;
    }

    A::ChordSegment segment (double start, double end, int root, A::ChordQuality q = A::ChordQuality::major, int bass = -1)
    {
        A::ChordSegment c;
        c.start = start;  c.end = end;  c.root = root;  c.quality = q;  c.bass = bass;
        c.score = root < 0 ? 0.0f : 0.9f;
        return c;
    }

    /** The chord names, no-chord stretches left out. */
    juce::String names (const std::vector<A::ChordSegment>& chords)
    {
        juce::StringArray out;
        for (const auto& c : chords)
            if (c.isChord())
                out.add (A::chordName (c));
        return out.joinIntoString (" ");
    }

    /** The notes of `q` on `root`: the bass (`bass` semitones above the root,
        in octave 2) and every chord note in octave 4. */
    std::vector<int> voicing (int root, A::ChordQuality q, bool withOptional, int bassInterval = 0)
    {
        const auto shape = A::chordShape (q);
        const int notes = shape.required | (withOptional ? shape.optional : 0);
        std::vector<int> pitches { 36 + (root + bassInterval) % 12 };
        for (int i = 0; i < 12; ++i)
            if ((notes >> i) & 1)
                pitches.push_back (60 + root + i);
        return pitches;
    }
}

class ChordDetectionTests final : public juce::UnitTest
{
public:
    ChordDetectionTests() : juce::UnitTest ("Detect Chords", "Aerion") {}

    void expectProgression (const std::vector<A::ChordSegment>& chords, double chordSeconds, double tolerance)
    {
        std::vector<A::ChordSegment> real;
        for (const auto& c : chords)
            if (c.isChord())
                real.push_back (c);
        juce::String found;
        for (const auto& c : chords)
            found << A::chordName (c) << "@" << juce::String (c.start, 2) << " ";
        expectEquals ((int) real.size(), 4, found);
        for (int i = 0; i < juce::jmin (4, (int) real.size()); ++i)
        {
            expectEquals (A::chordName (real[(size_t) i]), progressionNames[i], found);
            if (i > 0)
                expectWithinAbsoluteError (real[(size_t) i].start, i * chordSeconds, tolerance);
        }
    }

    void runTest() override
    {
        beginTest ("the chord being played: every type, settling, letting go");
        {
            using Live = Aerion::LiveChord;
            auto notes = [] (std::initializer_list<int> list) { Live::Notes n; for (int i : list) n.set ((size_t) i); return n; };
            for (int root = 0; root < 12; ++root)
                for (int q = 0; q < A::numChordQualities; ++q)
                {
                    const auto shape = A::chordShape ((A::ChordQuality) q);
                    Live::Notes held;
                    for (int i = 0; i < 12; ++i) if (((shape.required | shape.optional) >> i) & 1) held.set ((size_t) (48 + root + i));
                    expect (Live::nameOf (held).isNotEmpty(), A::chordName (root, (A::ChordQuality) q) + " has no name");
                }
            expectEquals (Live::nameOf (notes ({ 57, 60, 64, 67 })), juce::String ("Am7"));
            expectEquals (Live::nameOf (notes ({ 48, 57, 64, 67 })), juce::String ("C6"));
            expectEquals (Live::nameOf (notes ({ 54, 62, 69 })), juce::String ("D/F#"));
            expectEquals (Live::nameOf (notes ({ 40, 47, 52 })), juce::String ("E5"));
            for (auto& none : { notes ({}), notes ({ 60 }), notes ({ 48, 60 }), notes ({ 60, 64 }), notes ({ 60, 61, 62 }) })
                expect (Live::nameOf (none).isEmpty(), Live::nameOf (none) + " for no chord");

            Live live;
            expect (live.update (notes ({ 60 }), 1.0));
            live.update (notes ({ 60, 64 }), 1.02);
            live.update (notes ({ 60, 64, 67 }), 1.04);
            expect (live.getName().isEmpty(), "named before the fingers were down");
            live.update (notes ({ 60, 64, 67 }), 1.10);
            expectEquals (live.getName(), juce::String ("C"));
            live.update (notes ({ 60, 64 }), 2.0);
            live.update ({}, 2.1);
            expectEquals (live.getName(), juce::String ("C"), "renamed while letting go");
            expect (! live.isSounding());
            expect (! live.update ({}, 11.0));
            expect (live.update ({}, 12.3) && live.getName().isEmpty());
        }

        beginTest ("MIDI keyboard touch");
        {
            using Aerion::KeyboardTouch;
            for (auto t : { KeyboardTouch::light, KeyboardTouch::normal, KeyboardTouch::heavy })
            {
                expectEquals (Aerion::withTouch (0, t), 0);
                expectEquals (Aerion::withTouch (127, t), 127);
                for (int v = 1; v < 127; ++v)
                {
                    const int now = Aerion::withTouch (v, t);
                    expect (now >= 1 && now < 127 && now <= Aerion::withTouch (v + 1, t));
                    expect (t == KeyboardTouch::normal ? now == v : t == KeyboardTouch::light ? now >= v : now <= v);
                }
            }
        }

        beginTest ("played notes, touch and key marks in the engine");
        {
            AudioEngineManager engine;
            const auto touch = engine.getKeyboardTouch(); const bool guide = engine.isKeyGuideOn();
            expect (engine.getPlayedNotes().none());
            engine.playKey (nullptr, 60, 0.5f); engine.playKey (nullptr, 64, 0.5f); engine.playKey (nullptr, 67, 0.5f);
            expectEquals (Aerion::LiveChord::nameOf (engine.getPlayedNotes()), juce::String ("C"));
            for (int n : { 60, 64, 67 }) engine.releaseKey (n);
            expect (engine.getPlayedNotes().none());

            // A note from a real device, as its driver calls it.
            for (auto& d : engine.getEngine().getDeviceManager().getMidiInDevices())
                if (auto* in = dynamic_cast<tracktion::PhysicalMidiInputDevice*> (d.get()); in != nullptr && in->isEnabled())
                {
                    struct Heard : juce::MidiKeyboardState::Listener
                    {
                        void handleNoteOn (juce::MidiKeyboardState*, int, int, float v) override { velocity = juce::roundToInt (v * 127.0f); }
                        void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override {}
                        int velocity = 0;
                    } heard;
                    in->keyboardState.addListener (&heard);
                    engine.setKeyboardTouch (Aerion::KeyboardTouch::light);
                    static_cast<juce::MidiInputCallback*> (in)->handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (1, 50, (juce::uint8) 40));
                    expect (engine.getPlayedNotes()[50]);
                    expectEquals (heard.velocity, Aerion::withTouch (40, Aerion::KeyboardTouch::light));
                    static_cast<juce::MidiInputCallback*> (in)->handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOff (1, 50));
                    expect (! engine.getPlayedNotes()[50]);
                    in->keyboardState.removeListener (&heard);
                    logMessage ("checked with " + in->getName());
                    break;
                }

            engine.setKeyGuide (true);
            engine.setProjectKey (AudioEngineManager::ProjectKey (9, true));   // A minor: the white keys
            expectEquals (Devices::Device::keyGuide(), 9 * 4096 + 0xab5);
            engine.setKeyGuide (false);
            expectEquals (Devices::Device::keyGuide(), 0);
            engine.setKeyGuide (guide); engine.setKeyboardTouch (touch);
        }

        beginTest ("chord names");
        {
            expectEquals (A::chordName (9, true), juce::String ("Am"));
            expectEquals (A::chordName (6, false), juce::String ("F#"));
            expectEquals (A::chordName (10, false), juce::String ("Bb"));
            expectEquals (A::chordName (-1, false), juce::String ("N.C."));
            expectEquals (A::chordName (0, A::ChordQuality::major7), juce::String ("Cmaj7"));
            expectEquals (A::chordName (6, A::ChordQuality::halfDiminished7), juce::String ("F#m7b5"));
            expectEquals (A::chordName (0, A::ChordQuality::major, 4), juce::String ("C/E"));
            expectEquals (A::chordName (9, A::ChordQuality::minor7, 7), juce::String ("Am7/G"));
            expectEquals (A::chordName (10, A::ChordQuality::diminished7), juce::String ("Bbdim7"));
            expectEquals (A::chordName (3, A::ChordQuality::sixNine), juce::String ("Eb6/9"));
            expectEquals (A::chordName (2, A::ChordQuality::minorMajor7), juce::String ("Dm(maj7)"));
            expectEquals (A::chordName (7, A::ChordQuality::dominant7sharp9), juce::String ("G7#9"));
            expect (A::isMinorQuality (A::ChordQuality::minor7));
            expect (A::isMinorQuality (A::ChordQuality::halfDiminished7));
            expect (! A::isMinorQuality (A::ChordQuality::dominant7sharp9));   // has the major third
            expect (! A::isMinorQuality (A::ChordQuality::sus4));
        }

        beginTest ("reading chord names: every type, root and bass as Aerion writes them, and other people's spellings");
        {
            for (int root = 0; root < 12; ++root)
                for (int q = 0; q < A::numChordQualities; ++q)
                    for (int bass = -1; bass < 12; ++bass)
                    {
                        const auto written = A::chordName (root, (A::ChordQuality) q, bass);
                        const auto read = A::parseChord (written);
                        if (! read || A::chordName (*read) != written || read->root != root || (int) read->quality != q)
                            expect (false, written);
                    }
            const std::pair<const char*, const char*> spellings[] {
                { "CM7", "Cmaj7" }, { "Cma7", "Cmaj7" }, { "CMaj7", "Cmaj7" }, { "C-7", "Cm7" }, { "Cmin7", "Cm7" }, { "Cmi7", "Cm7" }, { "Bb", "Bb" }, { "A#", "Bb" },
                { "Db-", "C#m" }, { "am", "Am" }, { "CM", "C" }, { "C major", "C" }, { "A minor", "Am" }, { "C+", "Caug" }, { "Bo7", "Bdim7" }, { "Gsus", "Gsus4" },
                { "D7(b9)/F#", "D7b9/F#" }, { "D7-9", "D7b9" }, { "CmM7", "Cm(maj7)" }, { "C-maj7", "Cm(maj7)" }, { "C69", "C6/9" }, { "C6/9/E", "C6/9/E" },
                { "Cadd2", "Cadd9" }, { "Cmadd9", "Cmadd9" }, { "E7sus", "E7sus4" }, { "C/C", "C" }, { "B#", "C" }, { "Cb", "B" }, { "C maj 9", "Cmaj9" }, { "n.c.", "N.C." } };
            for (auto [text, meant] : spellings)
            {
                const auto read = A::parseChord (text);
                expectEquals (read ? A::chordName (*read) : juce::String ("unread"), juce::String (meant), text);
            }
            expectEquals (A::chordName (*A::parseChord (juce::String (juce::CharPointer_UTF8 ("F\xe2\x99\xaf\xc3\xb8")))), juce::String ("F#m7b5"));
            expectEquals (A::chordName (*A::parseChord (juce::String (juce::CharPointer_UTF8 ("E\xe2\x99\xad\xce\x94")))), juce::String ("Ebmaj7"));
            for (auto* text : { "", "Verse", "Chorus", "H", "C/", "C/X", "Cfoo", "riff 2", "Bridge", "Drop", "C7b13x" })
                expect (! A::parseChord (text), text);
        }

        beginTest ("a chord's notes are its own, above its bass, in a comfortable range; a key's chords");
        {
            for (int root = 0; root < 12; ++root)
                for (int q = 0; q < A::numChordQualities; ++q)
                {
                    const auto c = segment (0, 1, root, (A::ChordQuality) q, (root + 7) % 12);
                    const auto notes = A::chordNotes (c);
                    const auto shape = A::chordShape (c.quality);
                    int heard = 0;
                    for (size_t i = 1; i < notes.size(); ++i)
                        heard |= 1 << (notes[i] - root + 120) % 12;
                    expectEquals (heard, shape.required | shape.optional, A::chordName (c));
                    expectEquals (notes.front() % 12, (root + 7) % 12);
                    expect (notes.front() >= 40 && notes[1] >= 52 && notes.back() <= 90, A::chordName (c));
                }
            juce::StringArray c, am;
            for (const auto& x : A::chordsOfKey (0, false, false))  c.add (A::chordName (x));
            for (const auto& x : A::chordsOfKey (9, true, true))    am.add (A::chordName (x));
            expectEquals (c.joinIntoString (" "), juce::String ("C Dm Em F G Am Bdim"));
            expectEquals (am.joinIntoString (" "), juce::String ("Am7 Bm7b5 Cmaj7 Dm7 E7 Fmaj7 G7"));
        }

        beginTest ("every chord type on every root, from notes, with and without its optional notes");
        {
            int wrong = 0;
            juce::String firstWrong;
            for (int q = 0; q < A::numChordQualities; ++q)
                for (int root = 0; root < 12; ++root)
                    for (bool withOptional : { true, false })
                    {
                        const auto quality = (A::ChordQuality) q;
                        if (! withOptional && A::chordShape (quality).optional == 0)
                            continue;
                        const auto found = names (A::chordsFromChroma (A::chromaFramesFromNotes (
                            progressionNotes (2.0, { voicing (root, quality, withOptional) }))));
                        const auto expected = A::chordName (root, quality);
                        if (found != expected && wrong++ == 0)
                            firstWrong = expected + (withOptional ? "" : " (no optional notes)") + " read as " + found;
                    }
            expectEquals (wrong, 0, firstWrong);
        }

        beginTest ("a 16-bar chord sheet from notes reads as written: triads, inversions, sevenths, ninths, a 13th, altered and diminished");
        {
            const std::vector<std::tuple<int, std::vector<int>, int>> sheet {
                { 0, { 0,4,7 }, 0 }, { 0, { 0,4,7 }, 4 }, { 5, { 0,4,7 }, 5 }, { 7, { 0,4,7 }, 11 },
                { 9, { 0,3,7,10 }, 9 }, { 2, { 0,3,7,10 }, 2 }, { 7, { 0,4,7,10 }, 7 }, { 0, { 0,4,7,11 }, 0 },
                { 5, { 0,4,7,11 }, 9 }, { 11, { 0,3,6,10 }, 11 }, { 4, { 0,3,4,7,10 }, 4 }, { 9, { 0,2,3,7,10 }, 9 },
                { 2, { 0,2,4,7,9,10 }, 2 }, { 7, { 0,5,7 }, 7 }, { 10, { 0,3,6,9 }, 10 }, { 0, { 0,2,4,7,9 }, 0 } };
            std::vector<A::TimedNote> notes;
            for (size_t i = 0; i < sheet.size(); ++i)
            {
                const auto& [root, iv, bass] = sheet[i];
                notes.push_back ({ 36 + bass, i * 2.0, 1.9, 90 / 127.0f });
                for (int x : iv)
                    notes.push_back ({ 60 + root + x, i * 2.0, 1.9, 90 / 127.0f });
            }
            expectEquals (names (A::chordsFromChroma (A::chromaFramesFromNotes (notes))),
                          juce::String ("C C/E F G/B Am7 Dm7 G7 Cmaj7 Fmaj7/A Bm7b5 E7#9 Am9 D13 Gsus4 Bbdim7 C6/9"));
        }

        beginTest ("inversions from notes: the bass note makes a slash chord");
        {
            using Q = A::ChordQuality;
            const std::vector<std::vector<int>> chords { voicing (0, Q::major, false, 4),      // C/E
                                                         voicing (7, Q::major, false, 4),      // G/B
                                                         voicing (9, Q::minor7, true, 10),     // Am7/G
                                                         voicing (2, Q::dominant7, true, 4),   // D7/F#
                                                         voicing (5, Q::major7, true, 4),      // Fmaj7/A
                                                         voicing (11, Q::diminished7, false, 0) };  // Bdim7, B in the bass
            expectEquals (names (A::chordsFromChroma (A::chromaFramesFromNotes (progressionNotes (2.0, chords)))),
                          juce::String ("C/E G/B Am7/G D7/F# Fmaj7/A Bdim7"));
        }

        beginTest ("notes shared by two chords: the bass decides (C6 or Am7, Csus2 or Gsus4)");
        {
            const std::vector<std::vector<int>> chords { { 36, 60, 64, 67, 69 }, { 45, 60, 64, 67, 69 },
                                                         { 36, 60, 62, 67 },     { 43, 60, 62, 67 } };
            expectEquals (names (A::chordsFromChroma (A::chromaFramesFromNotes (progressionNotes (2.0, chords)))),
                          juce::String ("C6 Am7 Csus2 Gsus4"));
        }

        beginTest ("a melody note over a triad for a quarter of the chord adds no extension");
        {
            auto notes = progressionNotes (2.0, { { 36, 60, 64, 67 } });
            notes.push_back ({ 71, 0.5, 0.5, 1.0f });   // B: would make Cmaj7
            notes.push_back ({ 74, 1.0, 0.5, 1.0f });   // D: would make Cadd9
            expectEquals (names (A::chordsFromChroma (A::chromaFramesFromNotes (notes))), juce::String ("C"));
        }

        beginTest ("sevenths and an inversion in synthesized audio: Dm7 G7 Cmaj7 Am7 C/E");
        {
            constexpr double rate = 44100.0;
            const std::vector<std::vector<int>> chords { { 38, 62, 65, 69, 72 }, { 43, 59, 62, 65, 67 },
                                                         { 36, 60, 64, 67, 71 }, { 45, 60, 64, 67, 69 },
                                                         { 40, 60, 64, 67 } };
            for (double power : { 2.0, 1.0 })
            {
                const auto audio = synthesize (rate, 2.0, chords, power < 1.5 ? 8 : 4, power);
                const auto frames = A::chromaFrames (audio.data(), (int) audio.size(), rate);
                expectEquals (names (A::chordsFromChroma (frames)), juce::String ("Dm7 G7 Cmaj7 Am7 C/E"),
                              power < 1.5 ? "bright tone" : "soft tone");
            }
        }

        beginTest ("a loud melody over the chords adds no extensions; a melody alone is no chord");
        {
            constexpr double rate = 44100.0;
            // A plucked pentatonic line, one note a beat, three times as loud as
            // each chord note: over F it plays G and D (Fadd9, F6), over C A and D.
            const int phrase[] { 69, 72, 74, 76, 74, 72, 69, 67 };
            const int beat = (int) (0.5 * rate);
            std::vector<float> melody ((size_t) beat * 16, 0.0f);
            for (int k = 0; k < 16; ++k)
            {
                const double hz = 440.0 * std::pow (2.0, (phrase[k % 8] - 69) / 12.0);
                for (int i = 0; i < (int) (beat * 0.8); ++i)
                {
                    const double t = i / rate;
                    melody[(size_t) (k * beat + i)] += (float) (0.24 * std::exp (-t * 3.0) * juce::jmin (1.0, t * 100.0)
                                                                * std::sin (juce::MathConstants<double>::twoPi * hz * t));
                }
            }
            auto mix = synthesize (rate, 2.0, { { 45, 57, 60, 64 }, { 41, 53, 57, 60 }, { 48, 48, 52, 55 }, { 43, 55, 59, 62 } }, 3, 1.0);
            for (size_t i = 0; i < mix.size() && i < melody.size(); ++i)
                mix[i] += melody[i];
            auto frames = A::chromaFrames (mix.data(), (int) mix.size(), rate);
            expectEquals (names (A::chordsFromChroma (frames)), juce::String ("Am F C G"));

            frames = A::chromaFrames (melody.data(), (int) melody.size(), rate);
            expectEquals (names (A::chordsFromChroma (frames)), juce::String());
        }

        beginTest ("triads in bright synthesized audio stay triads: the overtones are no sevenths or ninths");
        {
            constexpr double rate = 44100.0;
            const auto audio = synthesize (rate, 2.0, progression, 10, 1.0);
            const auto frames = A::chromaFrames (audio.data(), (int) audio.size(), rate);
            expectProgression (A::chordsFromChroma (frames), 2.0, 0.35);
        }

        beginTest ("I-V-vi-IV in synthesized audio reads C G Am F, changes within 0.35 s");
        {
            constexpr double rate = 44100.0;
            const auto audio = synthesize (rate, 2.0);
            const auto frames = A::chromaFrames (audio.data(), (int) audio.size(), rate);
            expectProgression (A::chordsFromChroma (frames), 2.0, 0.35);
        }

        beginTest ("the same progression from notes reads C G Am F, changes within 0.1 s");
        {
            expectProgression (A::chordsFromChroma (A::chromaFramesFromNotes (progressionNotes (2.0))), 2.0, 0.1);
        }

        beginTest ("a passing note shorter than the shortest chord does not make a chord");
        {
            auto notes = progressionNotes (2.0);
            notes.push_back ({ 66, 1.0, 0.15, 1.0f });   // F# for 150 ms over C major
            notes.push_back ({ 62, 1.0, 0.15, 1.0f });
            expectProgression (A::chordsFromChroma (A::chromaFramesFromNotes (notes)), 2.0, 0.1);
        }

        beginTest ("silence is no chord");
        {
            std::vector<A::TimedNote> notes { { 60, 0.0, 2.0, 1.0f }, { 64, 0.0, 2.0, 1.0f }, { 67, 0.0, 2.0, 1.0f },
                                              { 57, 4.0, 2.0, 1.0f }, { 60, 4.0, 2.0, 1.0f }, { 64, 4.0, 2.0, 1.0f } };
            const auto chords = A::chordsFromChroma (A::chromaFramesFromNotes (notes));
            juce::StringArray found;
            for (auto& c : chords)
                found.add (A::chordName (c));
            expectEquals (found.joinIntoString (" "), juce::String ("C N.C. Am"));
        }

        beginTest ("placing chords: cut to the clip, transposed, no-chord edges dropped, reversed clips flip");
        {
            using Aerion::AI::ClipAnalysis;
            using Q = A::ChordQuality;
            std::vector<A::ChordSegment> chords { segment (0.0, 1.0, -1), segment (1.0, 3.0, 0, Q::major, 4),
                                                  segment (3.0, 4.0, -1), segment (4.0, 6.0, 9, Q::minor7),
                                                  segment (6.0, 9.0, 7) };
            // File time 0 at clip time -0.5 (an offset of 0.5 s), clip 6 s long from 10 s, up 2 semitones.
            auto placed = ClipAnalysis::place (chords, [] (double t) { return t - 0.5; }, 10.0, 6.0, 2.0f);
            juce::StringArray names;
            for (auto& p : placed)
                names.add (p.name);
            expectEquals (names.joinIntoString (" "), juce::String ("D/F# N.C. Bm7 A"));
            if (placed.size() == 4)
            {
                expectWithinAbsoluteError (placed[0].start, 10.5, 1.0e-9);
                expectWithinAbsoluteError (placed[3].end, 16.0, 1.0e-9);   // cut at the clip's end
            }

            // Reversed: clip time = 9 - file time.
            placed = ClipAnalysis::place (chords, [] (double t) { return 9.0 - t; }, 0.0, 9.0, 0.0f);
            names.clear();
            for (auto& p : placed)
                names.add (p.name);
            expectEquals (names.joinIntoString (" "), juce::String ("G Am7 N.C. C/E"));
        }

        beginTest ("chords survive the analysis cache");
        {
            using Aerion::AI::ClipAnalysis;
            std::vector<A::ChordSegment> chords { segment (0.0, 2.0, 0), segment (2.0, 4.0, 9, A::ChordQuality::minor7, 7) };
            const auto back = ClipAnalysis::chordsFrom (juce::JSON::parse (juce::JSON::toString (ClipAnalysis::toVar (chords))));
            expect (back.has_value());
            if (back.has_value() && back->size() == 2)
            {
                expectEquals ((*back)[1].root, 9);
                expect ((*back)[1].quality == A::ChordQuality::minor7);
                expectEquals ((*back)[1].bass, 7);
                expectEquals ((*back)[0].bass, -1);
                expectWithinAbsoluteError ((*back)[1].start, 2.0, 1.0e-9);
            }
            expect (! ClipAnalysis::chordsFrom (juce::var ("nonsense")).has_value());
            // Results from before every chord type (major or minor only) are detected again.
            expect (! ClipAnalysis::chordsFrom (juce::JSON::parse ("[[0.0, 2.0, 0, false, 0.9]]")).has_value());
        }

        engineTests();
    }

    void engineTests()
    {
        beginTest ("chord markers replace earlier chord markers in the range, keep the user's, snap to beats, undo in one step");

        AudioEngineManager engine;
        engine.setTempo (120.0);   // a beat every 0.5 s
        auto& edit = engine.getEdit();
        edit.ensureMarkerTrack();
        auto* mt = edit.getMarkerTrack();
        expect (mt != nullptr);
        if (mt == nullptr)
            return;
        mt->insertNewClip (tracktion::TrackItem::Type::marker, "Verse",
                           { tracktion::TimePosition::fromSeconds (2.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);

        auto chordMarkers = [&]
        {
            juce::StringArray names;
            for (auto* c : mt->getClips())
                if (auto* m = dynamic_cast<tracktion::MarkerClip*> (c); m != nullptr && (bool) m->state.getProperty (IDs::chordMarker, false))
                    names.add (m->getName() + "@" + juce::String (m->getPosition().getStart().inSeconds(), 2));
            names.sort (true);
            return names.joinIntoString (" ");
        };

        const auto range = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (0.0), tracktion::TimePosition::fromSeconds (8.0));
        const std::vector<AudioEngineManager::ChordMarker> first { { 0.0, 2.1, "C" }, { 2.1, 4.0, "G" },
                                                                   { 4.0, 6.3, "Am" }, { 6.3, 8.0, "F" } };
        expectEquals (engine.writeChordMarkers (range, first), 4);
        // 2.1 s is 0.2 beats from beat 4 (2.0 s): snapped. 6.3 s is 0.4 beats from 6.5 s: kept.
        expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 F@6.30 G@2.00"));
        expectEquals (mt->getClips().size(), 5);

        engine.getUndoManager().beginNewTransaction();
        const std::vector<AudioEngineManager::ChordMarker> second { { 0.0, 4.0, "Dm" }, { 4.0, 8.0, "E" } };
        expectEquals (engine.writeChordMarkers (range, second), 2);
        expectEquals (chordMarkers(), juce::String ("Dm@0.00 E@4.00"));
        expectEquals (mt->getClips().size(), 3, "the user's Verse marker stays");

        engine.getUndoManager().undo();
        expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 F@6.30 G@2.00"));
        engine.getUndoManager().undo();
        expectEquals (chordMarkers(), juce::String());
        expectEquals (mt->getClips().size(), 1);

        beginTest ("Chord lane: add, rename, move a change, delete and clear, one undo each");
        {
            engine.writeChordMarkers (range, first);
            const auto before = chordMarkers();
            auto undoRestores = [&] { engine.getUndoManager().undo(); expectEquals (chordMarkers(), before); };

            engine.renameChord (*engine.getChords()[0], " Cmaj7 ");
            expectEquals (engine.getChords()[0]->getName(), juce::String ("Cmaj7"));
            undoRestores();

            // Dragging the change to G: C ends where G now starts, and G still ends at 4 s.
            engine.getUndoManager().beginNewTransaction();
            engine.setChordStart (*engine.getChords()[1], 2.5);
            engine.setChordStart (*engine.getChords()[1], 3.0);
            expectWithinAbsoluteError (engine.getChords()[0]->getPosition().getEnd().inSeconds(), 3.0, 1.0e-6);
            expectWithinAbsoluteError (engine.getChords()[1]->getPosition().getStart().inSeconds(), 3.0, 1.0e-6);
            expectWithinAbsoluteError (engine.getChords()[1]->getPosition().getEnd().inSeconds(), 4.0, 1.0e-6);
            engine.setChordStart (*engine.getChords()[1], 99.0);
            expect (engine.getChords()[1]->getPosition().getLength().inSeconds() > 0.0, "it cannot pass its own end");
            undoRestores();
            expectWithinAbsoluteError (engine.getChords()[0]->getPosition().getEnd().inSeconds(), 2.0, 1.0e-6);

            // Added inside C: C is cut short, and the new one stops at G.
            auto* added = engine.addChord (1.0, 3.0, "Em");
            expect (added != nullptr);
            if (added != nullptr)
                expectWithinAbsoluteError (added->getPosition().getEnd().inSeconds(), 2.0, 1.0e-6);
            expectWithinAbsoluteError (engine.getChords()[0]->getPosition().getEnd().inSeconds(), 1.0, 1.0e-6);
            undoRestores();

            engine.deleteChord (*engine.getChords()[2]);
            expectEquals ((int) engine.getChords().size(), 3);
            undoRestores();

            engine.clearChords();
            expectEquals (mt->getClips().size(), 1, "only the user's Verse marker is left");
            undoRestores();

            // C 0-2, G 2-4, Am 4-6.3, F 6.3-8 s. Two beats are a second.
            auto ids = [&] (std::vector<size_t> which)
            {
                std::vector<tracktion::EditItemID> out;
                for (auto i : which) out.push_back (engine.getChords()[i]->itemID);
                return out;
            };
            auto copied = engine.getChordsInBeats (ids ({ 0, 1 }));
            for (auto& ch : copied) ch.beat += 9.0;   // C at 4.5 s, G at 6.5 s to 8.5 s
            expectEquals ((int) engine.placeChords (copied, "Paste").size(), 2);
            expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 C@4.50 G@2.00 G@6.50"));
            expectWithinAbsoluteError (engine.getChords()[2]->getPosition().getEnd().inSeconds(), 4.5, 1.0e-6);
            undoRestores();

            auto small = engine.getChordsInBeats (ids ({ 0 }));
            small[0].beat = 5.0; small[0].length = 1.0;   // inside G: G goes on after it
            engine.placeChords (small, "Paste");
            expectEquals (chordMarkers(), juce::String ("Am@4.00 C@0.00 C@2.50 F@6.30 G@2.00 G@3.00"));
            undoRestores();

            const auto moving = ids ({ 1 });
            auto moved = engine.getChordsInBeats (moving);
            moved[0].beat -= 4.0;                         // G over C, and G's old place is free
            engine.placeChords (moved, "Move", moving);
            expectEquals (chordMarkers(), juce::String ("Am@4.00 F@6.30 G@0.00"));
            undoRestores();

            engine.renameChord (*engine.getChords()[3], "Outro riff");
            engine.renameChord (*engine.getChords()[1], "G7/B");
            engine.transposeChords (ids ({ 0, 1, 2, 3 }), -1);
            expectEquals (engine.getChords()[0]->getName() + " " + engine.getChords()[1]->getName() + " " + engine.getChords()[2]->getName() + " " + engine.getChords()[3]->getName(),
                          juce::String ("B F#7/Bb Ab" "m Outro riff"));

            auto* track = engine.addMidiTrack();
            auto addClip = [&] (const char* name, double end)
            {
                return track->insertMIDIClip (name, tracktion::TimeRange (tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (end)), nullptr);
            };
            addClip ("Empty", 2.0);
            addClip ("Empty but longer", 9.0);
            addClip ("Played", 2.0)->getSequence().addNote (60, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 90, 0, nullptr);
            auto has = [&] (const char* name) { for (auto* cl : track->getClips()) if (cl->getName() == name) return true; return false; };
            const int clipsBefore = track->getClips().size();
            const auto countTracks = [&] { return tracktion::getAudioTracks (engine.getEdit()).size(); };
            const int tracksBefore = countTracks();
            auto* onNew = engine.chordsToMidi (ids ({ 0, 1, 2, 3 }), nullptr);
            expect (onNew != nullptr && onNew->getSequence().getNumNotes() == 13 && countTracks() == tracksBefore + 1, "without a track, one is made");
            engine.getUndoManager().undo();
            expectEquals (countTracks(), tracksBefore, "track and notes are one undo step");

            auto* midi = engine.chordsToMidi (ids ({ 0, 1, 2, 3 }), track);
            expect (midi != nullptr);
            if (midi != nullptr)
            {
                expectWithinAbsoluteError (midi->getPosition().getEnd().inSeconds(), 6.3, 1.0e-6, "the unreadable one is left out");
                expectEquals (midi->getSequence().getNumNotes(), 4 + 5 + 4);
                expect (! has ("Empty") && has ("Empty but longer") && has ("Played"), "only an empty clip under the chords goes");
                engine.getUndoManager().undo();
                expectEquals (track->getClips().size(), clipsBefore, "one undo step");
            }
            for (int i = 0; i < 4 && chordMarkers() != before; ++i) engine.getUndoManager().undo();   // transposing and two names
            expectEquals (chordMarkers(), before);

            engine.setTempo (60.0);
            expectEquals (chordMarkers(), juce::String ("Am@8.00 C@0.00 F@12.60 G@4.00"), "chords stay on their bars");
            engine.setTempo (120.0);
            expectEquals (chordMarkers(), before);
            engine.clearChords();
        }

        beginTest ("Detect Chords on a MIDI clip reads its notes where they play");
        {
            auto* track = engine.addMidiTrack();
            expect (track != nullptr);
            if (track == nullptr)
                return;
            const auto clipRange = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (4.0),
                                                         tracktion::TimeDuration::fromSeconds (8.0));
            auto clip = track->insertMIDIClip ("Chords", clipRange, nullptr);
            expect (clip != nullptr);
            if (clip == nullptr)
                return;
            for (const auto& n : progressionNotes (2.0))   // 2 s = 4 beats at 120 BPM
                clip->getSequence().addNote (n.pitch, tracktion::BeatPosition::fromBeats (n.start * 2.0),
                                             tracktion::BeatDuration::fromBeats (n.length * 2.0), 100, 0, nullptr);

            Aerion::AI::InferenceService service;
            Aerion::AI::AnalysisCache cache (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("AerionChordTest"));
            Aerion::AI::ClipAnalysis analysis (service, cache);
            juce::StringArray names;
            double firstStart = -1.0;
            const bool started = analysis.start (*clip, Aerion::AI::ClipAnalysisKind::chords,
                [&] (const Aerion::AI::ClipAnalysisResult& r)
                {
                    expect (r.error.isEmpty(), r.error);
                    for (auto& p : r.placedChords)
                        names.add (p.name);
                    if (! r.placedChords.empty())
                        firstStart = r.placedChords.front().start;
                });
            expect (started);
            expectEquals (names.joinIntoString (" "), juce::String ("C G Am F"));
            expectWithinAbsoluteError (firstStart, 4.0, 0.05);
        }

        beginTest ("an imported .mid chord sheet reads as written, from the file to the clip's chords");
        {
            // 16 bars, one chord a bar: the bass in octave 2, the chord in octave 4.
            const std::vector<std::tuple<int, std::vector<int>, int>> sheet {
                { 0, { 0,4,7 }, 0 }, { 0, { 0,4,7 }, 4 }, { 5, { 0,4,7 }, 5 }, { 7, { 0,4,7 }, 11 },
                { 9, { 0,3,7,10 }, 9 }, { 2, { 0,3,7,10 }, 2 }, { 7, { 0,4,7,10 }, 7 }, { 0, { 0,4,7,11 }, 0 },
                { 5, { 0,4,7,11 }, 9 }, { 11, { 0,3,6,10 }, 11 }, { 4, { 0,3,4,7,10 }, 4 }, { 9, { 0,2,3,7,10 }, 9 },
                { 2, { 0,2,4,7,9,10 }, 2 }, { 7, { 0,5,7 }, 7 }, { 10, { 0,3,6,9 }, 10 }, { 0, { 0,2,4,7,9 }, 0 } };
            constexpr int ppq = 480;
            juce::MidiMessageSequence seq;
            for (size_t i = 0; i < sheet.size(); ++i)
            {
                const auto& [root, intervals, bass] = sheet[i];
                std::vector<int> pitches { 36 + bass };
                for (int x : intervals)
                    pitches.push_back (60 + root + x);
                for (int p : pitches)
                {
                    seq.addEvent (juce::MidiMessage::noteOn (1, p, (juce::uint8) 90), (double) i * 4 * ppq);
                    seq.addEvent (juce::MidiMessage::noteOff (1, p), ((double) i * 4 + 3.8) * ppq);
                }
            }
            seq.updateMatchedPairs();
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (ppq);
            mf.addTrack (seq);
            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("AerionChordSheet", ".mid");
            {
                juce::FileOutputStream out (file);
                mf.writeTo (out, 1);
            }

            auto* clip = engine.importMidiFile (file, nullptr, 0.0);
            expect (clip != nullptr);
            file.deleteFile();
            if (clip == nullptr)
                return;

            Aerion::AI::InferenceService service;
            Aerion::AI::AnalysisCache cache (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("AerionChordTest"));
            Aerion::AI::ClipAnalysis analysis (service, cache);
            juce::StringArray names;
            analysis.start (*clip, Aerion::AI::ClipAnalysisKind::chords,
                            [&] (const Aerion::AI::ClipAnalysisResult& r)
                            {
                                expect (r.error.isEmpty(), r.error);
                                for (auto& p : r.placedChords)
                                    names.add (p.name);
                            });
            expectEquals (names.joinIntoString (" "),
                          juce::String ("C C/E F G/B Am7 Dm7 G7 Cmaj7 Fmaj7/A Bm7b5 E7#9 Am9 D13 Gsus4 Bbdim7 C6/9"));
        }
    }
};

static ChordDetectionTests chordDetectionTests;
