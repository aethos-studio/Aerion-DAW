#pragma once
#include <JuceHeader.h>
#include <map>

// The rendered pictures of the suite (Resources/Suite, made by Tools/SuiteArt). They are
// embedded by AerionSuitePictures; only this function is needed from it.
namespace SuiteArt { extern const char* getNamedResource (const char* name, int& size); }

/** Pictures by file name, "kit-metal.jpg". Message thread only. */
namespace Devices::Art
{
/** Smaller by averaging, so fine lines stay clean. */
inline juce::Image shrink (juce::Image im, int w, int h)
{
    while (im.getWidth() >= w * 2 && im.getHeight() >= h * 2 && w > 0 && h > 0)
    {
        juce::Image half (im.getFormat(), im.getWidth() / 2, im.getHeight() / 2, false, juce::SoftwareImageType());
        const juce::Image::BitmapData a (im, juce::Image::BitmapData::readOnly); juce::Image::BitmapData b (half, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < b.height; ++y)
            for (int x = 0; x < b.width; ++x)
                for (int c = 0; c < b.pixelStride; ++c)   // colours are stored multiplied by alpha
                    b.getPixelPointer (x, y)[c] = (juce::uint8) ((a.getPixelPointer (2 * x, 2 * y)[c] + a.getPixelPointer (2 * x + 1, 2 * y)[c] + a.getPixelPointer (2 * x, 2 * y + 1)[c] + a.getPixelPointer (2 * x + 1, 2 * y + 1)[c] + 2) / 4);
        im = half;
    }
    return im;
}

/** Holds what is loaded until the program ends its windows. */
struct Store final : juce::DeletedAtShutdown
{
    ~Store() override   { clearSingletonInstance(); }
    std::map<juce::String, juce::Image> images;
    JUCE_DECLARE_SINGLETON_SINGLETHREADED_INLINE (Store, false)
};

inline juce::Image load (const juce::String& file)
{
    auto& all = Store::getInstance()->images;
    if (const auto found = all.find (file); found != all.end()) return found->second;
    int size = 0;
    const auto* data = SuiteArt::getNamedResource (file.replaceCharacters (".", "_").removeCharacters ("-").toRawUTF8(), size);
    jassert (data != nullptr);
    auto im = data != nullptr ? juce::SoftwareImageType().convert (juce::ImageFileFormat::loadFrom (data, (size_t) size)) : juce::Image();
    return all[file] = im;
}

/** Brightness as transparency: light to draw in any colour. */
inline juce::Image light (const juce::String& file)
{
    auto& all = Store::getInstance()->images; const auto key = "light:" + file;
    if (const auto found = all.find (key); found != all.end()) return found->second;
    const auto from = load (file); if (from.isNull()) return {};
    juce::Image to (juce::Image::SingleChannel, from.getWidth(), from.getHeight(), true, juce::SoftwareImageType());
    const juce::Image::BitmapData a (from, juce::Image::BitmapData::readOnly); juce::Image::BitmapData b (to, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < b.height; ++y) for (int x = 0; x < b.width; ++x) { const int v = a.getPixelPointer (x, y)[0]; *b.getPixelPointer (x, y) = (juce::uint8) (juce::jmax (0, v - 10) * 255 / 245); }
    return all[key] = to;
}

/** A picture at a size in pixels, kept for the next time. */
inline juce::Image fitted (const juce::String& file, int w, int h)
{
    auto& all = Store::getInstance()->images; const auto key = file + ":" + juce::String (w) + "x" + juce::String (h);
    if (const auto found = all.find (key); found != all.end()) return found->second;
    const auto from = load (file); if (from.isNull() || w <= 0 || h <= 0) return {};
    const auto near = shrink (from, w, h);
    juce::Image to (near.getFormat(), w, h, true, juce::SoftwareImageType());
    { juce::Graphics g (to); g.setImageResamplingQuality (juce::Graphics::highResamplingQuality); g.drawImage (near, { 0, 0, (float) w, (float) h }); }
    if (all.size() > 160) for (auto i = all.begin(); i != all.end();) i = i->first.containsChar (':') && i->first.contains ("knob") ? all.erase (i) : std::next (i);   // many zoom levels
    return all[key] = to;
}

inline float pixelScale (juce::Graphics& g)   { return juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); }

/** Draws it into `r`, which it fills. */
inline bool draw (juce::Graphics& g, const juce::String& file, juce::Rectangle<float> r)
{
    const float s = pixelScale (g);
    const auto im = fitted (file, juce::roundToInt (r.getWidth() * s), juce::roundToInt (r.getHeight() * s));
    if (im.isNull()) return false;
    g.drawImage (im, r); return true;
}
}
