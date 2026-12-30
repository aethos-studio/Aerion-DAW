#include "ThemeTypefaces.h"

juce::Typeface::Ptr ThemeTypefaces::cinzelRegular()
{
    static juce::Typeface::Ptr face = juce::Typeface::createSystemTypefaceFor (
        BinaryData::CinzelRegular_ttf, (size_t) BinaryData::CinzelRegular_ttfSize);
    return face;
}

juce::Typeface::Ptr ThemeTypefaces::cinzelBold()
{
    static juce::Typeface::Ptr face = juce::Typeface::createSystemTypefaceFor (
        BinaryData::CinzelBold_ttf, (size_t) BinaryData::CinzelBold_ttfSize);
    return face;
}

#if JUCE_LINUX || JUCE_BSD
void ThemeTypefaces::registerInterfaceFonts()
{
    // JUCE finds an embedded typeface by its name for as long as it exists.
    static const juce::Typeface::Ptr faces[] {
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, (size_t) BinaryData::InterRegular_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf, (size_t) BinaryData::InterBold_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::JetBrainsMonoBold_ttf, (size_t) BinaryData::JetBrainsMonoBold_ttfSize)
    };
    juce::ignoreUnused (faces);
}
#endif
