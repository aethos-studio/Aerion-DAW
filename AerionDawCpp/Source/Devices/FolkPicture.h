#pragma once
#include "Celtic.h"
#include "FolkShapes.h"
#include "Art.h"

namespace Devices
{
/** Feywind's instruments other than the harp: which note is where in the picture,
    and what lights up when one sounds. HarpPicture holds one of these. Places are
    in the picture's own measure, FolkShapes::kW x kH. */
struct FolkPicture
{
    using P = juce::Point<float>;

    static juce::String artFor (int kind)
    {
        static constexpr const char* k[Celtic::numKinds] = { "", "fiddle", "whistle", "low-whistle", "flute", "pipes", "dulcimer", "zither", "drum" };
        return "folk-" + juce::String (k[juce::jlimit (0, Celtic::numKinds - 1, kind)]) + ".jpg";
    }
    static const char* hintFor (int kind)
    {
        switch (kind)
        {
            case Celtic::fiddle:   return "Click a string to play it. Further right is higher, past the fingerboard is the open string.";
            case Celtic::dulcimer: return "Click a string to play it. Further right is higher.";
            case Celtic::zither:   return "Sweep across the strings to play. They are tuned to the drone's key.";
            case Celtic::drum:     return "Hit near the rim for an open sound, further in for a damped one, in the middle with the hand.";
            case Celtic::flute:    return "Click a key to play its note. Hold Shift for an octave higher.";
            default:               return "Click a hole to cover it and all before it. Left of the holes: all open. Hold Shift for an octave higher.";
        }
    }

    /** The open strings of the zither: the scale of the drone's key. */
    static int zitherNote (int s, int key)
    {
        static constexpr int kMajor[] { 0, 2, 4, 5, 7, 9, 11 };
        const int step = FolkShapes::Zither::kOpen - 1 - s; return 36 + key + 12 * (step / 7) + kMajor[step % 7];
    }

    /** The note at a place, or -1. */
    static int noteAt (int kind, P p, int key, bool octave)
    {
        using namespace FolkShapes;
        const int up = octave ? 12 : 0;
        switch (kind)
        {
            case Celtic::fiddle:
            {
                if (p.x < Fiddle::nut - 10 || p.x > Fiddle::tail) return -1;
                int s = nearest (Fiddle::kStrings, 7.5f, p.y, [&] (int i) { return Fiddle::stringY (i, p.x); });
                if (s < 0) return -1;
                if (p.x < Fiddle::nut || p.x > Fiddle::boardEnd) return Fiddle::kOpen[s];
                int n = 1; while (n < Fiddle::kMost && p.x > Fiddle::stopX (n) + 4) ++n;
                return Fiddle::kOpen[s] + n;
            }
            case Celtic::dulcimer:
            {
                if (p.x < Dulcimer::nut - 20 || p.x > Dulcimer::bodyEnd) return -1;
                const int s = nearest (Dulcimer::kStrings, 9, p.y, [] (int i) { return Dulcimer::stringY (i); });
                if (s < 0) return -1;
                if (p.x < Dulcimer::nut || p.x > Dulcimer::fretX (Dulcimer::kFrets)) return Dulcimer::kOpen[s];
                int f = 1; while (p.x > Dulcimer::fretX (f)) ++f;
                return Dulcimer::kOpen[s] + Dulcimer::kSteps[f];
            }
            case Celtic::zither:
            {
                const int s = nearest (Zither::kOpen, 4, p.y, [] (int i) { return Zither::stringY (i); });
                return s >= 0 && p.x > Zither::startX (s) && p.x < Zither::endX (s) ? zitherNote (s, key) : -1;
            }
            case Celtic::drum:
                for (int k = 0; k < 2; ++k)
                    if (const float r = p.getDistanceFrom ({ kDrums[k].x, kDrums[k].y }) / kDrums[k].radius; r <= 1.03f)
                        return (k == 0 ? std::array { 48, 50, 52 } : std::array { 53, 57, 58 })[r > kDamped ? 0 : r > kHand ? 1 : 2];
                return -1;
            case Celtic::flute:
            {
                if (std::abs (p.y - Flute::mid) > 28 || p.x < Flute::joint || p.x > Flute::right) return -1;
                if (p.x < Flute::cup[0] - 20) return 73 + up;
                return Flute::note[(size_t) closest (Flute::cup, Flute::kCups, p.x)] + up;
            }
            case Celtic::pipes:
            {
                const P a (Pipes::topX, Pipes::topY), b (Pipes::endX, Pipes::endY); P on;
                const juce::Line<float> l (a, b); if (l.getDistanceFromPoint (p, on) > 18) return -1;
                const float t = a.getDistanceFrom (on) / l.getLength();
                if (t < Pipes::along[0] - 0.05f) return Pipes::note[0];
                return Pipes::note[closest (Pipes::along, Pipes::kHoles, t) + 1];
            }
            case Celtic::whistle: case Celtic::lowWhistle:
            {
                const auto& w = kind == Celtic::whistle ? kTin : kLow;
                if (std::abs (p.y - w.mid) > 30 || p.x < w.left || p.x > w.right) return -1;
                return w.lowest + up + kHoleNotes[p.x < w.hole[0] - 24 ? 0 : closest (w.hole, Whistle::kHoles, p.x) + 1];
            }
            default: return -1;
        }
    }

    /** What lights up for a note that sounds at `level`; `shake` runs with the time. */
    static void light (juce::Graphics& g, int kind, int note, float level, float shake, int key, juce::Colour tint)
    {
        using namespace FolkShapes;
        auto dot = [&] (float x, float y, float r, float a)
        {
            g.setGradientFill (juce::ColourGradient (tint.brighter (0.3f).withAlpha (0.75f * a), x, y, tint.withAlpha (0.0f), x + r * 2.1f, y, true)); g.fillEllipse (juce::Rectangle<float> (r * 4.2f, r * 4.2f).withCentre ({ x, y }));
            g.setColour (tint.interpolatedWith (juce::Colours::white, 0.35f).withAlpha (0.92f * a)); g.fillEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre ({ x, y }));
        };
        auto string = [&] (P from, P to, float swing)
        {
            juce::Path p; p.startNewSubPath (from); const float across = level * swing * std::sin (shake);
            p.quadraticTo ((from + to) * 0.5f + P (0, 2 * across), to);
            g.setColour (tint.brighter (0.5f).withAlpha (0.40f * level)); g.strokePath (p, juce::PathStrokeType (4.5f));
            g.setColour (juce::Colours::white.withAlpha (0.85f * level)); g.strokePath (p, juce::PathStrokeType (1.1f));
        };
        auto fold = [] (int n, int low, int high) { while (n < low) n += 12; while (n > high) n -= 12; return n; };
        switch (kind)
        {
            case Celtic::fiddle:
            {
                const int n = fold (note, Fiddle::kOpen[0], Fiddle::kOpen[3] + Fiddle::kMost); int s = 3; while (Fiddle::kOpen[s] > n) --s;
                const float x = Fiddle::stopX (n - Fiddle::kOpen[s]);
                string ({ x, Fiddle::stringY (s, x) }, { Fiddle::bridge, Fiddle::stringY (s, Fiddle::bridge) }, 3.2f);
                if (n > Fiddle::kOpen[s]) dot (x, Fiddle::stringY (s, x), 4.4f, level);
                break;
            }
            case Celtic::dulcimer:
            {
                // On the highest string that has the note; between two frets: the one below.
                const int n = fold (note, Dulcimer::kOpen[0], Dulcimer::kOpen[2] + 24); int s = 2, f = 0;
                while (s > 0 && Dulcimer::kOpen[s] > n) --s;
                while (f < Dulcimer::kFrets && Dulcimer::kSteps[f + 1] <= n - Dulcimer::kOpen[s]) ++f;
                const float y = Dulcimer::stringY (s), x = Dulcimer::fretX (f);
                string ({ x, y }, { Dulcimer::bridge, y }, 4.0f);
                if (f > 0) dot (juce::jmax (Dulcimer::fretX (f - 1) + 6, x - 9), y, 4.8f, level);
                break;
            }
            case Celtic::zither:
            {
                const int n = fold (note, zitherNote (Zither::kOpen - 1, key), zitherNote (0, key)); int s = 0;
                for (int i = 1; i < Zither::kOpen; ++i) if (std::abs (zitherNote (i, key) - n) < std::abs (zitherNote (s, key) - n)) s = i;
                string ({ Zither::startX (s), Zither::stringY (s) }, { Zither::endX (s), Zither::stringY (s) }, 2.4f);
                break;
            }
            case Celtic::drum:
            {
                const int piece = Celtic::drumPiece (note); const auto& d = kDrums[piece / 3];
                const float edge[3] = { 1.0f, kDamped, kHand }, r = d.radius * edge[piece % 3];
                g.setGradientFill (juce::ColourGradient (tint.withAlpha (0.50f * level), d.x, d.y, tint.withAlpha (0.06f * level), d.x + r, d.y, true)); g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ d.x, d.y }));
                const float wave = d.radius * (1 - level); g.setColour (juce::Colours::white.withAlpha (0.55f * level)); g.drawEllipse (juce::Rectangle<float> (2 * wave, 2 * wave).withCentre ({ d.x, d.y }), 1.6f);
                break;
            }
            case Celtic::flute:
            {
                const int n = fold (note, 60, 73);
                for (int i = 0; i < Flute::kCups; ++i) if (Flute::note[i] >= n) dot (Flute::cup[i], Flute::mid, 5.4f, level);
                break;
            }
            case Celtic::pipes:
            {
                const int n = fold (note, Pipes::note[Pipes::kHoles], Pipes::note[0]);
                for (int i = 0; i < Pipes::kHoles; ++i) if (n <= Pipes::note[i + 1]) dot (Pipes::topX + (Pipes::endX - Pipes::topX) * Pipes::along[i], Pipes::topY + (Pipes::endY - Pipes::topY) * Pipes::along[i], 3.9f, level);
                break;
            }
            case Celtic::whistle: case Celtic::lowWhistle:
            {
                const auto& w = kind == Celtic::whistle ? kTin : kLow; const char* fingers = kFingers[((note - w.lowest) % 12 + 12) % 12];
                for (int i = 0; i < Whistle::kHoles; ++i) if (fingers[i] != 'o') dot (w.hole[i], w.mid, w.size[i] * 0.9f, fingers[i] == 'h' ? 0.45f * level : level);
                break;
            }
            default: break;
        }
    }

private:
    template <typename Where> static int nearest (int count, float reach, float at, Where&& where)
    {
        int best = -1; for (int i = 0; i < count; ++i) if (const float d = std::abs (where (i) - at); d < reach) { reach = d; best = i; }
        return best;
    }
    static int closest (const float* places, int count, float at)
    {
        int best = 0; for (int i = 1; i < count; ++i) if (std::abs (places[i] - at) < std::abs (places[best] - at)) best = i;
        return best;
    }
};
}
