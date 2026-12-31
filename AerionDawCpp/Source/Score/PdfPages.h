#pragma once
#include <JuceHeader.h>

namespace Aerion
{
    /** A PDF whose pages are drawn with juce::Graphics, as shapes that stay sharp at
        any size. Text becomes shapes too, so no font has to be installed to read or
        print it. Colours are mixed with the white of the paper; pictures are left out. */
    class PdfPages
    {
    public:
        PdfPages (float widthInPoints, float heightInPoints, juce::String title) : width (widthInPoints), height (heightInPoints), name (std::move (title)) {}
        void addPage (const std::function<void (juce::Graphics&)>& draw);
        int size() const                       { return (int) pages.size(); }
        bool write (juce::OutputStream&) const;

    private:
        class Context;
        float width, height;
        juce::String name;
        std::vector<juce::MemoryBlock> pages;  // compressed
    };
}
