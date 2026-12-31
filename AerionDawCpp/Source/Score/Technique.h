#pragma once
#include <JuceHeader.h>
#include <optional>

// Playing techniques: what the Score writes beside a note, and how it then sounds.
namespace Aerion::Score
{
    struct CurvePoint
    {
        int at = 0;                       // 0..60 along the note
        float semitones = 0.0f;
        bool operator== (const CurvePoint& o) const   { return at == o.at && std::abs (semitones - o.semitones) < 0.001f; }
    };
    using Curve = std::vector<CurvePoint>;

    enum class Harmonic { none, natural, artificial, tapped, pinch, semi };
    enum class SlideTo { none, shift, legato };        // to the next note of the string; shift: which is picked again
    enum class SlideOut { none, down, up };
    enum class SlideIn { none, below, above };
    enum class Hand { none, tap, slap, pop };
    enum class GraceLink { none, slide, bend, hammer };

    struct Grace
    {
        int step = 0;                     // semitones from the note
        GraceLink link = GraceLink::none;
        bool dead = false, onBeat = false;
        bool operator== (const Grace& o) const        { return step == o.step && link == o.link && dead == o.dead && onBeat == o.onBeat; }
    };
    struct Trill
    {
        int step = 2, speed = 16;         // semitones; 16 = sixteenths
        bool operator== (const Trill& o) const        { return step == o.step && speed == o.speed; }
    };

    /** Everything that can be written beside one note. Kept on the note as text. */
    struct Technique
    {
        bool palmMute = false, letRing = false, ghost = false, staccato = false, fadeIn = false;
        bool hammer = false;              // on to the next note of the string, or off to it
        int accent = 0, vibrato = 0;      // 1 or 2: strong, wide
        int tremolo = 0;                  // picked again and again: 8, 16 or 32
        int stroke = 0;                   // chords: 1..6 down (from the low strings), -1..-6 up; larger is slower
        int pick = 0;                     // 1 down, -1 up: only written
        Hand hand = Hand::none;
        Harmonic harmonic = Harmonic::none;
        int harmonicLift = 0;             // semitones above the fretted note; 0: what the fret gives
        SlideTo slideTo = SlideTo::none;
        SlideOut slideOut = SlideOut::none;
        SlideIn slideIn = SlideIn::none;
        std::optional<Grace> grace;
        std::optional<Trill> trill;
        Curve bend, whammy;

        bool operator== (const Technique&) const;
        bool operator!= (const Technique& o) const    { return ! (*this == o); }
        bool isNone() const                           { return *this == Technique(); }
        /** Empty for a plain note. */
        juce::String toText() const;
        /** Leaves out what it does not know. */
        static Technique fromText (const juce::String&);
    };

    float valueAt (const Curve&, float at);
    /** How far a harmonic sounds above the fretted note. */
    int liftOf (const Technique&, int fret);

    struct Played
    {
        double start = 0.0, end = 1.0;    // seconds
        double quarter = 0.5;             // the length of a quarter note here
        int pitch = 60, velocity = 95;
        int string = -1, fret = 0;        // string 0 is the lowest; -1: unknown
        int voice = 0;
        bool dead = false;
        Technique technique;
    };

    /** For each note the one that follows on its string (without strings: the nearest
        pitch of the next chord in its voice), or -1. */
    std::vector<int> followers (const std::vector<Played>&);

    struct Sent { double at; juce::MidiMessage message; };
    /** The MIDI that plays these notes, in order. `touches`: for Aerion's own string
        instruments, which can treat each note by itself (Touch.h). Any other plugin
        gets the nearest thing in plain MIDI, bends within the usual two semitones. */
    std::vector<Sent> perform (const std::vector<Played>&, bool touches, int channel);
}
