#pragma once
#include <JuceHeader.h>

namespace Aerion
{
    /** Audio > MIDI Keyboard Touch: how hard a MIDI keyboard has to be played. */
    enum class KeyboardTouch { light = -1, normal = 0, heavy = 1 };

    /** Bends a note's velocity. 0 and 127 stay, as control surfaces send those
        for their buttons, and a note never becomes silent. */
    inline int withTouch (int velocity, KeyboardTouch touch) noexcept
    {
        if (touch == KeyboardTouch::normal || velocity <= 0 || velocity >= 127) return velocity;
        const double bend = touch == KeyboardTouch::light ? 0.6 : 1.6;
        return juce::jlimit (1, 126, juce::roundToInt (127.0 * std::pow (velocity / 127.0, bend)));
    }
}
