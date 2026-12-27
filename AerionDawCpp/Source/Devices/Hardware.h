#pragma once
#include <JuceHeader.h>
#include "../UI/ThemeTokens.h"

// Materials for the windows of the Aetheris Suite: brushed metal, wood, screws,
// screens, drum shells and cymbals. All drawn, nothing is a photo.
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

inline void wood (juce::Graphics& g, Rect r, Colour base, bool upright, int seed = 3)
{
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (r.toNearestInt());
    g.setColour (base); g.fillRect (r);
    juce::Random random (seed);
    const float across = upright ? r.getWidth() : r.getHeight(), along = upright ? r.getHeight() : r.getWidth();
    for (int i = 0; i < (int) (across * 1.1f); ++i)
    {
        const float at = random.nextFloat() * across, wave = 1.0f + 3.5f * random.nextFloat(), phase = 6.0f * random.nextFloat();
        juce::Path p;
        for (float t = 0; t <= along; t += 12)
        {
            const float o = at + wave * std::sin (t / along * 5.0f + phase);
            const Point q = upright ? Point (r.getX() + o, r.getY() + t) : Point (r.getX() + t, r.getY() + o);
            if (t == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        g.setColour ((random.nextInt (3) == 0 ? base.brighter (0.5f) : base.darker (0.9f)).withAlpha (0.05f + 0.16f * random.nextFloat()));
        g.strokePath (p, juce::PathStrokeType (0.5f + random.nextFloat()));
    }
}

inline void screw (juce::Graphics& g, Point c, float angle)
{
    const auto r = Rect (11, 11).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (r.expanded (1).translated (0, 1));
    vertical (g, Colour (0xffb4bcc8), Colour (0xff4c535e), r); g.fillEllipse (r);
    g.setColour (Colour (0xff20242b));
    g.drawLine ({ c.getPointOnCircumference (3.6f, angle), c.getPointOnCircumference (3.6f, angle + juce::MathConstants<float>::pi) }, 1.5f);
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

    // The grip, with ribs that turn with it.
    juce::Path grip;
    constexpr int kRibs = 24;
    for (int i = 0; i < kRibs * 2; ++i)
    {
        const auto p = c.getPointOnCircumference (i % 2 ? r * 0.955f : r, angle + juce::MathConstants<float>::pi * (float) i / kRibs);
        if (i == 0) grip.startNewSubPath (p); else grip.lineTo (p);
    }
    grip.closeSubPath();
    vertical (g, Colour (hot ? 0xff4c5361 : 0xff3c424d), Colour (0xff0d0f13), body); g.fillPath (grip);
    g.setColour (juce::Colours::black); g.strokePath (grip, juce::PathStrokeType (0.8f));

    const auto cap = body.reduced (r * 0.24f);
    vertical (g, Colour (0xff8d96a3), Colour (0xff343941), cap); g.fillEllipse (cap);
    vertical (g, Colour (0xff454c57), Colour (0xff6b7480), cap.reduced (r * 0.05f)); g.fillEllipse (cap.reduced (r * 0.05f));
    for (int i = 0; i < 4; ++i) { g.setColour (juce::Colours::white.withAlpha (0.05f)); g.drawEllipse (cap.reduced (r * (0.14f + 0.13f * (float) i)), 0.6f); }

    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawLine ({ c.getPointOnCircumference (r * 0.36f, angle), c.getPointOnCircumference (r * 0.97f, angle) }, juce::jmax (3.2f, r * 0.17f));
    g.setColour (juce::Colours::white);                  g.drawLine ({ c.getPointOnCircumference (r * 0.38f, angle), c.getPointOnCircumference (r * 0.94f, angle) }, juce::jmax (1.8f, r * 0.10f));
}

//==============================================================================
inline juce::Path ellipsePath (Point c, float rx, float ry)   { juce::Path p; p.addEllipse (Rect (rx * 2, ry * 2).withCentre (c)); return p; }

inline void chrome (juce::Graphics& g, Point a, Point b, float thick)
{
    const auto d = b - a; const float len = juce::jmax (0.01f, d.getDistanceFromOrigin());
    const Point n (-d.y / len * thick * 0.5f, d.x / len * thick * 0.5f);
    juce::ColourGradient cg (Colour (0xff23272e), a + n, Colour (0xff15181d), a - n, false);
    cg.addColour (0.3, Colour (0xffe8edf3)); cg.addColour (0.5, Colour (0xff8a93a0)); cg.addColour (0.8, Colour (0xff3a4048));
    g.setGradientFill (cg); g.drawLine ({ a, b }, thick);
}

/** A drum seen from the front and a little above: head, hoops, lugs, lacquered shell. */
struct Drum
{
    Point top;            // centre of the head
    float rx, ry, height;
    Colour shell;
    bool metalShell = false;

    bool headHas (Point p) const   { const auto q = p - top; return q.x * q.x / (rx * rx) + q.y * q.y / (ry * ry) < 0.80f; }
    bool has (Point p) const       { const auto q = p - top; return q.x * q.x / (rx * rx) + q.y * q.y / (ry * ry) < 1.15f || (std::abs (q.x) < rx && q.y > 0 && q.y < height + ry); }

    juce::Path side (float from, float to, float wider) const
    {
        juce::Path p; const float w = rx + wider;
        p.addCentredArc (top.x, top.y + from, w, ry + wider * 0.3f, 0, juce::MathConstants<float>::pi * 1.5f, juce::MathConstants<float>::halfPi, true);
        p.clear();
        p.startNewSubPath (top.x - w, top.y + from);
        for (int i = 0; i <= 32; ++i) { const float a = juce::MathConstants<float>::pi * (1.0f - (float) i / 32); p.lineTo (top.x + w * std::cos (a), top.y + from + (ry + wider * 0.3f) * std::sin (a)); }
        for (int i = 32; i >= 0; --i) { const float a = juce::MathConstants<float>::pi * (1.0f - (float) i / 32); p.lineTo (top.x + w * std::cos (a), top.y + to + (ry + wider * 0.3f) * std::sin (a)); }
        p.closeSubPath(); return p;
    }
    static juce::ColourGradient round (Colour c, float cx, float w, float shine)
    {
        auto cg = juce::ColourGradient::horizontal (c.darker (1.8f), cx - w, c.darker (2.2f), cx + w);
        cg.addColour (0.14, c.darker (0.4f)); cg.addColour (0.27, c.brighter (shine)); cg.addColour (0.34, c.brighter (shine * 0.35f)); cg.addColour (0.62, c.darker (0.25f)); cg.addColour (0.82, c.darker (0.9f)); cg.addColour (0.93, c.darker (0.5f));
        return cg;
    }
    void draw (juce::Graphics& g) const
    {
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.55f), top.translated (0, height + ry), juce::Colours::transparentBlack, top.translated (rx * 1.4f, height + ry), true));
        g.fillEllipse (Rect (rx * 2.8f, ry * 2.4f).withCentre (top.translated (0, height + ry * 0.7f)));

        const auto body = side (0, height, 0);
        g.setGradientFill (round (shell, top.x, rx, metalShell ? 1.3f : 0.75f)); g.fillPath (body);
        if (! metalShell)
        {
            juce::Graphics::ScopedSaveState s (g); g.reduceClipRegion (body);
            juce::Random random ((int) top.x);
            for (int i = 0; i < 46; ++i)
            {
                const float y = height * random.nextFloat();
                juce::Path p; p.addPath (side (y, y + 0.4f + 0.8f * random.nextFloat(), 0));
                g.setColour ((random.nextBool() ? juce::Colours::black : shell.brighter (0.8f)).withAlpha (0.10f)); g.fillPath (p);
            }
        }
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.0f), top.y + height * 0.5f, juce::Colours::black.withAlpha (0.45f), top.y + height + ry)); g.fillPath (body);

        // Lugs and rods round the front.
        for (int i = 0; i < 5; ++i)
        {
            const float a = juce::MathConstants<float>::pi * (0.10f + 0.20f * (float) i), x = top.x + rx * std::cos (a), y = top.y + ry * std::sin (a), narrow = 0.35f + 0.65f * std::sin (a);
            chrome (g, { x, y + 2 }, { x, y + height - 2 }, 2.2f * narrow);
            for (float at : { height * 0.28f, height * 0.72f })
            {
                const auto l = Rect (8.5f * narrow, juce::jmin (15.0f, height * 0.24f)).withCentre ({ x, y + at });
                g.setGradientFill (round (Colour (0xffaab3bf), x, l.getWidth() * 0.6f, 0.9f)); g.fillRoundedRectangle (l, 2.5f);
                g.setColour (juce::Colours::black.withAlpha (0.45f)); g.drawRoundedRectangle (l, 2.5f, 0.7f);
            }
        }
        for (float at : { height - 3.0f, -1.0f })
        {
            g.setGradientFill (round (Colour (0xffb4bdc9), top.x, rx + 3, 1.0f)); g.fillPath (side (at - 2, at + 5, 3));
            g.setColour (juce::Colours::black.withAlpha (0.4f)); g.strokePath (side (at - 2, at + 5, 3), juce::PathStrokeType (0.6f));
        }
        // Head: coated white, darker at the far edge, worn in the middle.
        g.setGradientFill (round (Colour (0xffc3cbd6), top.x, rx + 3, 0.9f)); g.fillPath (ellipsePath (top.translated (0, -2), rx + 3, ry + 1.6f));
        g.setColour (Colour (0xff1b1e24)); g.fillPath (ellipsePath (top.translated (0, -1.2f), rx - 0.6f, ry - 0.8f));
        juce::ColourGradient skin (Colour (0xfff3f0e8), top.translated (-rx * 0.25f, ry * 0.3f), Colour (0xff9a978f), top.translated (rx * 1.05f, -ry), true);
        skin.addColour (0.6, Colour (0xffd9d5cb)); g.setGradientFill (skin);
        g.fillPath (ellipsePath (top.translated (0, -0.4f), rx - 2, ry - 1.6f));
        g.setGradientFill (juce::ColourGradient (Colour (0xff6d675c).withAlpha (0.30f), top, Colour (0xff6d675c).withAlpha (0.0f), top.translated (rx * 0.45f, 0), true));
        g.fillPath (ellipsePath (top, rx * 0.5f, ry * 0.5f));
    }
};

/** A cymbal, from slightly above. It swings when hit. */
struct Cymbal
{
    Point centre;
    float rx, ry, tilt;
    Colour bronze;
    bool turnedEdge = false;   // a china

    juce::AffineTransform place (float swing) const   { return juce::AffineTransform::rotation (tilt + swing, centre.x, centre.y); }
    bool has (Point p) const      { p = p.transformedBy (place (0).inverted()); const auto q = p - centre; return q.x * q.x / (rx * rx) + q.y * q.y / (ry * ry) < 1.15f; }
    bool bellHas (Point p) const  { p = p.transformedBy (place (0).inverted()); const auto q = p - centre.translated (0, -ry * 0.22f); return q.x * q.x / (rx * rx) + q.y * q.y / (ry * ry) < 0.075f; }

    void draw (juce::Graphics& g, float swing, float lit, Colour glow) const
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (place (swing));
        const auto c = centre;
        if (lit > 0.02f)
        {
            g.setGradientFill (juce::ColourGradient (glow.withAlpha (0.55f * lit), c, glow.withAlpha (0.0f), c.translated (rx * 1.3f, 0), true));
            g.fillPath (ellipsePath (c, rx * 1.3f, ry * 2.4f));
        }
        g.setColour (Colour (0xff2a1e0c)); g.fillPath (ellipsePath (c.translated (0, 2.4f), rx, ry));
        juce::ColourGradient body (bronze.brighter (0.35f), c.translated (-rx, 0), bronze.darker (0.7f), c.translated (rx, 0), false);
        body.addColour (0.18, bronze.darker (0.45f)); body.addColour (0.34, bronze.brighter (0.9f)); body.addColour (0.45, bronze); body.addColour (0.64, bronze.darker (0.55f)); body.addColour (0.80, bronze.brighter (0.45f));
        g.setGradientFill (body); g.fillPath (ellipsePath (c, rx, ry));

        // Light lies on lathed metal in wedges from the middle.
        {
            juce::Graphics::ScopedSaveState s (g); g.reduceClipRegion (ellipsePath (c, rx, ry));
            for (auto [angle, wide, alpha] : { std::tuple { -2.35f, 0.22f, 0.50f }, { -2.02f, 0.10f, 0.35f }, { 0.75f, 0.20f, 0.38f }, { 1.10f, 0.10f, 0.25f }, { -0.7f, 0.25f, -0.32f }, { 2.5f, 0.25f, -0.32f } })
                for (int k = 3; --k >= 0;)
                {
                    const float w = wide * (0.4f + 0.3f * (float) k), a = angle + 0.6f * swing;
                    juce::Path p; p.startNewSubPath (c);
                    p.lineTo (c.x + 1.3f * rx * std::cos (a - w), c.y + 1.3f * ry * std::sin (a - w)); p.lineTo (c.x + 1.3f * rx * std::cos (a + w), c.y + 1.3f * ry * std::sin (a + w)); p.closeSubPath();
                    g.setColour ((alpha > 0 ? Colour (0xfffff3cf) : juce::Colours::black).withAlpha (std::abs (alpha) * 0.36f)); g.fillPath (p);
                }
            for (int i = 1; i < 16; ++i)
            {
                const float k = 0.28f + 0.72f * (float) i / 16.0f;
                g.setColour ((i % 2 ? juce::Colours::black : juce::Colours::white).withAlpha (0.10f));
                g.drawEllipse (Rect (rx * 2 * k, ry * 2 * k).withCentre (c), 0.6f);
            }
        }
        if (turnedEdge) { g.setColour (bronze.darker (0.9f).withAlpha (0.8f)); g.drawEllipse (Rect (rx * 1.62f, ry * 1.62f).withCentre (c), 2.0f); g.setColour (bronze.brighter (0.9f).withAlpha (0.7f)); g.drawEllipse (Rect (rx * 1.66f, ry * 1.68f).withCentre (c.translated (0, 1.2f)), 1.0f); }
        g.setColour (bronze.brighter (1.0f).withAlpha (0.75f)); g.drawEllipse (Rect (rx * 2, ry * 2).withCentre (c), 0.9f);

        const auto bell = Rect (rx * 0.42f, ry * 0.78f).withCentre (c.translated (0, -ry * 0.22f));
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillEllipse (bell.expanded (2.5f, 1.5f).translated (1, 1.5f));
        g.setGradientFill (juce::ColourGradient (bronze.brighter (1.4f), bell.getCentre().translated (-bell.getWidth() * 0.2f, -bell.getHeight() * 0.25f), bronze.darker (0.7f), bell.getBottomRight(), true)); g.fillEllipse (bell);
        chrome (g, bell.getCentre().translated (0, 1), bell.getCentre().translated (0, -10), 3.4f);
        g.setColour (Colour (0xff15171b)); g.fillEllipse (Rect (10, 5).withCentre (bell.getCentre().translated (0, -1.5f)));
        if (lit > 0.02f) { g.setColour (juce::Colours::white.withAlpha (0.28f * lit)); g.fillPath (ellipsePath (c, rx, ry)); }
    }
};

inline void stand (juce::Graphics& g, Point top, float floor, float spread = 30)
{
    const Point foot (top.x, floor - 16);
    for (float s : { -1.0f, 0.25f, 1.0f }) { chrome (g, foot.translated (0, -22), { top.x + s * spread, floor + (s == 0.25f ? 5.0f : 0.0f) }, 3.4f); g.setColour (Colour (0xff0c0d10)); g.fillEllipse (Rect (9, 5).withCentre ({ top.x + s * spread, floor + (s == 0.25f ? 5.0f : 0.0f) })); }
    chrome (g, top, foot, 4.2f);
    for (float k : { 0.38f, 0.70f }) { const auto j = Rect (9, 9).withCentre ({ top.x, top.y + (foot.y - top.y) * k }); vertical (g, Colour (0xffc3cad4), Colour (0xff3a4048), j); g.fillRoundedRectangle (j, 2); }
}

/** A recording room: panelled wall, lamps, wooden floor and a rug. */
inline void room (juce::Graphics& g, Rect r, float floor, Colour lamp)
{
    const auto wall = r.withBottom (floor);
    vertical (g, Colour (0xff17130f), Colour (0xff2d2219), wall); g.fillRect (wall);
    juce::Random random (11);
    const float slat = 15.0f;
    for (float x = r.getX(); x < r.getRight(); x += slat)
    {
        const auto s = Rect (x, wall.getY(), slat - 2.5f, wall.getHeight());
        const auto c = Colour (0xff5e432c).interpolatedWith (Colour (0xff785435), random.nextFloat());
        g.setGradientFill (juce::ColourGradient::horizontal (c.brighter (0.12f), s.getX(), c.darker (0.45f), s.getRight())); g.fillRect (s);
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (s.getRight(), s.getY(), 2.5f, s.getHeight());
    }
    for (float x : { 0.115f, 0.5f, 0.885f })   // sound panels, lit from above
    {
        const auto p = Rect (r.getWidth() * 0.20f, wall.getHeight() * 0.66f).withCentre ({ r.getX() + r.getWidth() * x, wall.getY() + wall.getHeight() * 0.42f });
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRect (p.translated (4, 5));
        vertical (g, Colour (0xff343b46), Colour (0xff1b1f26), p); g.fillRect (p);
        for (float y = p.getY() + 3; y < p.getBottom(); y += 6) for (float xx = p.getX() + 3; xx < p.getRight(); xx += 6) { g.setColour (juce::Colours::black.withAlpha (0.22f)); g.fillRect (xx, y, 2.0f, 2.0f); }
        g.setColour (Colour (0xff6e5138)); g.drawRect (p, 3);
    }
    vertical (g, juce::Colours::black.withAlpha (0.25f), juce::Colours::transparentBlack, wall); g.fillRect (wall);
    for (float x : { 0.115f, 0.5f, 0.885f })
    {
        const Point l (r.getX() + r.getWidth() * x, r.getY() - 8);
        juce::ColourGradient cone (lamp.withAlpha (0.62f), l, lamp.withAlpha (0.0f), l.translated (0, wall.getHeight() * 1.05f), true); cone.addColour (0.4, lamp.withAlpha (0.24f));
        g.setGradientFill (cone); g.fillEllipse (Rect (r.getWidth() * 0.32f, wall.getHeight() * 2.1f).withCentre (l));
    }

    // Floorboards run towards us.
    const auto ground = r.withTop (floor);
    vertical (g, Colour (0xff3a2616), Colour (0xff6b4527), ground); g.fillRect (ground);
    const Point far (r.getCentreX(), floor - ground.getHeight() * 2.2f);
    for (int i = -26; i <= 26; ++i)
    {
        const float x = r.getCentreX() + (float) i * 34;
        const float k = (floor - far.y) / (ground.getBottom() - far.y);
        g.setColour (juce::Colours::black.withAlpha (0.38f)); g.drawLine (far.x + (x - far.x) * k, floor, x, ground.getBottom(), 1.2f);
        if (i % 3 == 0) { juce::Path p; p.startNewSubPath (far.x + (x - far.x) * k, floor); p.lineTo (far.x + (x + 34 - far.x) * k, floor); p.lineTo (x + 34, ground.getBottom()); p.lineTo (x, ground.getBottom()); p.closeSubPath(); g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillPath (p); }
    }
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (r.getX(), floor - 7, r.getWidth(), 7.0f);
    g.setColour (Colour (0xff6e5138)); g.fillRect (r.getX(), floor - 7, r.getWidth(), 1.0f);
    const Point m (r.getCentreX(), floor + ground.getHeight() * 0.50f);
    for (auto [grow, c] : { std::pair { 1.0f, 0xff2a0f12 }, { 0.965f, 0xffa88a55 }, { 0.945f, 0xff5a171c }, { 0.80f, 0xffa88a55 }, { 0.785f, 0xff3f1115 } })
    {
        g.setColour (Colour ((juce::uint32) c).withMultipliedBrightness (0.85f)); g.fillPath (ellipsePath (m, r.getWidth() * 0.44f * grow, ground.getHeight() * 0.50f * grow));
    }
    g.setGradientFill (juce::ColourGradient (lamp.withAlpha (0.16f), m, lamp.withAlpha (0.0f), m.translated (r.getWidth() * 0.4f, 0), true)); g.fillRect (ground);
    juce::ColourGradient edge (juce::Colours::transparentBlack, r.getCentre(), juce::Colours::black.withAlpha (0.65f), r.getTopLeft().translated (-60, 0), true); edge.addColour (0.55, juce::Colours::transparentBlack);
    g.setGradientFill (edge); g.fillRect (r);
}
}
