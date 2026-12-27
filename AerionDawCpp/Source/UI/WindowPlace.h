#pragma once
#include <juce_graphics/juce_graphics.h>
#include <limits>
#include <vector>

namespace Aerion::WindowPlace
{
    /** Where a window can be reached. It stays where it is while enough of its title
        bar is on a screen to drag it; otherwise (its monitor is gone) it moves
        wholly onto the nearest one. */
    inline juce::Rectangle<int> reachable (juce::Rectangle<int> window, const std::vector<juce::Rectangle<int>>& screens)
    {
        const auto title = window.withHeight (30);
        const juce::Rectangle<int>* nearest = nullptr;
        double best = std::numeric_limits<double>::max();
        for (auto& s : screens)
        {
            const auto seen = title.getIntersection (s);
            if (seen.getWidth() >= juce::jmin (120, window.getWidth()) && seen.getHeight() >= 20) return window;
            const double far = (double) window.getCentre().getDistanceFrom (s.getConstrainedPoint (window.getCentre()));
            if (far < best) { best = far; nearest = &s; }
        }
        if (nearest == nullptr) return window;
        return window.withSize (juce::jmin (window.getWidth(), nearest->getWidth()), juce::jmin (window.getHeight(), nearest->getHeight()))
                     .constrainedWithin (*nearest);
    }
}
