#pragma once
#include <JuceHeader.h>
#include "../UI/ThemeTokens.h"
#include "Art.h"

// Materials for the windows of the Aetheris Suite: dark metal, screens, lamps and
// knobs. The instruments themselves are rendered pictures (Art.h).
namespace Devices
{
/** The windows of the Aetheris Suite are dark hardware in every theme of the
    program around them: inside Devices, these names stand for fixed colours. */
namespace Theme
{
    using namespace ::Theme;
    inline const juce::Colour bgBase { 0xff080a0e }, bgPanel { 0xff11141a }, surface { 0xff1c212b }, border { 0xff2d3748 },
                              accent { 0xff63b3ed }, active { 0xff3182ce }, textMain { 0xfff0f4f8 }, textMuted { 0xff8a99a8 },
                              meterGreen { 0xff48bb78 }, meterYellow { 0xffecc94b }, meterRed { 0xfff56565 };
}
}

namespace Devices::Hardware
{
using Colour = juce::Colour;
using Rect = juce::Rectangle<float>;
using Point = juce::Point<float>;

/** A picture that is drawn once and kept, sharp at the size it is shown. */
class Still
{
public:
    template <typename Draw>
    void paint (juce::Graphics& g, int w, int h, int key, Draw&& draw)
    {
        const float scale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (image.isNull() || key != lastKey || w != lastW || h != lastH || std::abs (scale - lastScale) > 0.01f)
        {
            lastKey = key; lastW = w; lastH = h; lastScale = scale;
            image = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) w * scale)), juce::jmax (1, juce::roundToInt ((float) h * scale)), true);
            juce::Graphics ig (image);
            ig.addTransform (juce::AffineTransform::scale (scale));
            draw (ig);
        }
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (image, { 0, 0, (float) w, (float) h });
    }
private:
    juce::Image image;
    int lastKey = -1, lastW = 0, lastH = 0;
    float lastScale = 0;
};

inline void vertical (juce::Graphics& g, Colour a, Colour b, Rect r)     { g.setGradientFill (juce::ColourGradient::vertical (a, r.getY(), b, r.getBottom())); }

/** Fine horizontal lines, as left by a grinder. */
inline void brushed (juce::Graphics& g, Rect r, Colour base)
{
    vertical (g, base.brighter (0.10f), base.darker (0.25f), r); g.fillRect (r);
    juce::Random random (7);
    for (float y = r.getY(); y < r.getBottom(); y += 1.0f)
    {
        g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.012f + 0.03f * random.nextFloat()));
        g.fillRect (r.getX(), y, r.getWidth(), 0.7f);
    }
    g.setGradientFill (juce::ColourGradient::horizontal (juce::Colours::transparentWhite, r.getX(), juce::Colours::transparentWhite, r.getRight()));
    auto shine = juce::ColourGradient::horizontal (juce::Colours::white.withAlpha (0.0f), r.getX(), juce::Colours::white.withAlpha (0.0f), r.getRight());
    shine.addColour (0.32, juce::Colours::white.withAlpha (0.055f)); shine.addColour (0.55, juce::Colours::white.withAlpha (0.0f)); shine.addColour (0.8, juce::Colours::white.withAlpha (0.03f));
    g.setGradientFill (shine); g.fillRect (r);
}

/** An area let into the front panel. */
inline void well (juce::Graphics& g, Rect r, float round = 5)
{
    vertical (g, juce::Colours::black.withAlpha (0.38f), juce::Colours::black.withAlpha (0.16f), r); g.fillRoundedRectangle (r, round);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), round, 1);
    g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawLine (r.getX() + round, r.getBottom() + 0.5f, r.getRight() - round, r.getBottom() + 0.5f, 1);
}

/** The glass in front of a screen: bezel and reflection. */
inline void glass (juce::Graphics& g, Rect r, float round = 6)
{
    juce::Path sheen; sheen.startNewSubPath (r.getTopLeft()); sheen.lineTo (r.getX() + r.getWidth() * 0.46f, r.getY()); sheen.lineTo (r.getX() + r.getWidth() * 0.30f, r.getBottom()); sheen.lineTo (r.getBottomLeft()); sheen.closeSubPath();
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.045f), r.getY(), juce::Colours::white.withAlpha (0.0f), r.getBottom())); g.fillPath (sheen);
    g.setColour (juce::Colours::black); g.drawRoundedRectangle (r.reduced (1.2f), round, 2.6f);
    g.setColour (juce::Colours::white.withAlpha (0.16f)); g.drawLine (r.getX() + round, r.getBottom() - 0.6f, r.getRight() - round, r.getBottom() - 0.6f, 1);
}

inline void led (juce::Graphics& g, Point c, Colour on, float lit, float size = 7)
{
    if (lit > 0.05f) { g.setGradientFill (juce::ColourGradient (on.withAlpha (0.55f * lit), c, on.withAlpha (0.0f), c.translated (size * 1.7f, 0), true)); g.fillEllipse (Rect (size * 3.4f, size * 3.4f).withCentre (c)); }
    g.setColour (juce::Colours::black); g.fillEllipse (Rect (size + 2, size + 2).withCentre (c));
    g.setColour (on.darker (1.6f).interpolatedWith (on.brighter (0.3f), lit)); g.fillEllipse (Rect (size, size).withCentre (c));
    g.setColour (juce::Colours::white.withAlpha (0.25f + 0.4f * lit)); g.fillEllipse (Rect (size * 0.35f, size * 0.3f).withCentre (c.translated (-size * 0.15f, -size * 0.22f)));
}

/** A knob: scale, skirt, grip and metal cap. `lit` runs a light round the scale. */
inline void knob (juce::Graphics& g, Rect area, float start, float end, float zero, float angle, Colour tint, bool hot)
{
    const auto c = area.getCentre();
    const float outer = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f, r = outer * 0.70f;
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * (float) i / 10.0f;
        const bool passed = a >= juce::jmin (zero, angle) - 0.01f && a <= juce::jmax (zero, angle) + 0.01f;
        g.setColour (passed ? tint.brighter (hot ? 0.5f : 0.15f) : juce::Colours::white.withAlpha (0.28f));
        g.drawLine ({ c.getPointOnCircumference (outer * 0.83f, a), c.getPointOnCircumference (outer * (i % 5 == 0 ? 0.99f : 0.94f), a) }, passed ? 2.0f : 1.2f);
    }
    const auto body = Rect (r * 2, r * 2).withCentre (c);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), c.translated (0, r * 0.28f), juce::Colours::transparentBlack, c.translated (0, r * 1.5f), true));
    g.fillEllipse (body.expanded (r * 0.22f).translated (0, r * 0.24f));

    Art::draw (g, "knob.png", Rect (r * 2.02f, r * 2.02f).withCentre (c));
    if (hot) { g.setColour (tint.withAlpha (0.55f)); g.drawEllipse (body.reduced (0.5f), 1.2f); }

    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawLine ({ c.getPointOnCircumference (r * 0.36f, angle), c.getPointOnCircumference (r * 0.97f, angle) }, juce::jmax (3.2f, r * 0.17f));
    g.setColour (juce::Colours::white);                  g.drawLine ({ c.getPointOnCircumference (r * 0.42f, angle), c.getPointOnCircumference (r * 0.92f, angle) }, juce::jmax (1.8f, r * 0.09f));
}
}
