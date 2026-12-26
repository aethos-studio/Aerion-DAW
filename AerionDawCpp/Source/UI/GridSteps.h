#pragma once
#include <JuceHeader.h>

/** Grid and quantize steps, in beats (a quarter note is 1). One list for the
    toolbar, the Song menu and the Piano Roll. */
namespace Aerion::Grid
{
struct Step { const char* name; double beats; };

inline constexpr Step straight[] = {
    { "Bar", 4.0 }, { "1/2", 2.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 },
    { "1/32", 0.125 }, { "1/64", 0.0625 }, { "1/128", 0.03125 } };

inline constexpr Step triplets[] = {
    { "1/2T", 4.0 / 3.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8T", 1.0 / 3.0 }, { "1/16T", 1.0 / 6.0 }, { "1/32T", 1.0 / 12.0 } };

inline constexpr Step dotted[] = {
    { "1/2.", 3.0 }, { "1/4.", 1.5 }, { "1/8.", 0.75 }, { "1/16.", 0.375 } };

inline bool same (double a, double b)   { return std::abs (a - b) < 1.0e-4; }

template <typename Fn>
void forEach (Fn&& fn)
{
    int index = 0;
    for (auto& s : straight)  fn (s, index++);
    for (auto& s : triplets)  fn (s, index++);
    for (auto& s : dotted)    fn (s, index++);
}

inline juce::String nameOf (double beats)
{
    juce::String name;
    forEach ([&] (const Step& s, int) { if (same (s.beats, beats)) name = s.name; });
    return name.isNotEmpty() ? name : juce::String (beats, 3);
}

/** The step for a menu id made by addTo, or 0. */
inline double stepForId (int id, int baseId)
{
    double beats = 0.0;
    forEach ([&] (const Step& s, int i) { if (baseId + i == id) beats = s.beats; });
    return beats;
}

/** Adds every step, with ids from baseId (fewer than 20). */
inline void addTo (juce::PopupMenu& menu, int baseId, double current, bool withBar = true)
{
    int index = 0;
    for (auto& s : straight)
    {
        if (withBar || s.beats < 4.0)
            menu.addItem (baseId + index, s.name, true, same (s.beats, current));
        ++index;
    }
    menu.addSectionHeader ("Triplets");
    for (auto& s : triplets)
        menu.addItem (baseId + index++, s.name, true, same (s.beats, current));
    menu.addSectionHeader ("Dotted");
    for (auto& s : dotted)
        menu.addItem (baseId + index++, s.name, true, same (s.beats, current));
}

/** The finest straight step whose lines are at least `minPixels` apart. */
inline double adaptiveStep (double pixelsPerBeat, double minPixels = 14.0)
{
    double step = straight[0].beats;
    for (auto& s : straight)
        if (s.beats * pixelsPerBeat >= minPixels)
            step = s.beats;
    return step;
}
}
