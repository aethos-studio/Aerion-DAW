#pragma once
#include <JuceHeader.h>

namespace Aerion
{
    /** One more value for a hash that tells whether a layout changed. It wraps
        around, which only unsigned numbers may do. */
    inline juce::int64 hashMix (juce::int64 h, juce::int64 v) noexcept
    {
        return (juce::int64) ((juce::uint64) h * 1000003u + (juce::uint64) v);
    }
    inline juce::int64 hashMix (juce::int64 h, juce::Rectangle<int> r) noexcept
    {
        return hashMix (hashMix (hashMix (hashMix (h, r.getX()), r.getY()), r.getWidth()), r.getHeight());
    }
}
