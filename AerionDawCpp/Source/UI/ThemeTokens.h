#pragma once
#include <JuceHeader.h>

// Centralized design tokens for Aerion's dark theme.
// This is intentionally lightweight and header-only for now.
namespace Theme
{
    // Window title bars: on Windows and Linux Aerion draws its own, so plugin
    // windows and dialogs match the main window; macOS keeps the system's.
   #if JUCE_MAC
    inline constexpr bool nativeTitleBars = true;
   #else
    inline constexpr bool nativeTitleBars = false;
   #endif

    // ---- Color tokens -------------------------------------------------------
    inline const juce::Colour bgBase        = juce::Colour::fromString ("#ff080a0e"); // Deep charcoal
    inline const juce::Colour bgPanel       = juce::Colour::fromString ("#ff11141a"); // Panel base
    inline const juce::Colour surface       = juce::Colour::fromString ("#ff1c212b"); // Raised surface
    inline const juce::Colour border        = juce::Colour::fromString ("#ff2d3748"); // Divider/border
    inline const juce::Colour accent        = juce::Colour::fromString ("#ff63b3ed"); // Accent (soft)
    inline const juce::Colour active        = juce::Colour::fromString ("#ff3182ce"); // Active (primary)
    inline const juce::Colour textMain      = juce::Colour::fromString ("#fff0f4f8"); // Primary text
    inline const juce::Colour textMuted     = juce::Colour::fromString ("#ff8a99a8"); // Muted text
    inline const juce::Colour playhead      = juce::Colour::fromString ("#ffebf8ff");
    inline const juce::Colour meterGreen    = juce::Colour::fromString ("#ff48bb78");
    inline const juce::Colour meterYellow   = juce::Colour::fromString ("#ffecc94b");
    inline const juce::Colour meterRed      = juce::Colour::fromString ("#fff56565");
    inline const juce::Colour recordRed     = juce::Colour::fromString ("#ffe53e3e");

    // The colours a track can have (see AudioEngineManager::getTrackColour).
    // Tracks start with the first; new folders take the others in this order, so
    // neighbours are far apart in hue.
    struct TrackColour { const char* name; juce::Colour colour; };

    inline const TrackColour trackPalette[] = {
        { "Blue",   juce::Colour (0xff3b8ad9) },
        { "Amber",  juce::Colour (0xffdb9c3a) },
        { "Green",  juce::Colour (0xff4caf6e) },
        { "Violet", juce::Colour (0xff8e6fd8) },
        { "Coral",  juce::Colour (0xffdc665a) },
        { "Cyan",   juce::Colour (0xff3bb4c4) },
        { "Pink",   juce::Colour (0xffd0639e) },
        { "Lime",   juce::Colour (0xff97b545) },
        { "Indigo", juce::Colour (0xff5a6fd6) },
        { "Orange", juce::Colour (0xffd67b3a) },
        { "Teal",   juce::Colour (0xff2f9c86) },
        { "Slate",  juce::Colour (0xff7c8ea3) }
    };
    inline constexpr int numTrackColours = (int) (sizeof (trackPalette) / sizeof (trackPalette[0]));

    inline const juce::Colour masterColour = juce::Colour (0xffc3cfdc);   // Frosted silver

    /** Text that reads well on `background`. */
    inline juce::Colour textOn (juce::Colour background)
    {
        return background.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff0b0e13) : juce::Colours::white;
    }

    // ---- Geometry tokens ----------------------------------------------------
    inline constexpr float radiusS = 3.0f;
    inline constexpr float radiusM = 4.0f;
    inline constexpr float radiusL = 6.0f;

    // ---- Typography tokens --------------------------------------------------
    /** Fallback system UI face for body copy (Cinzel is reserved for splash/branding only). */
    inline juce::String defaultSansSerifFaceName()
    {
       #if JUCE_WINDOWS
        return "Segoe UI";
       #elif JUCE_MAC
        return "Helvetica Neue";
       #elif JUCE_LINUX || JUCE_BSD
        return "DejaVu Sans";
       #else
        return {};
       #endif
    }

    /** Multiply logical point sizes so body copy stays readable (HiDPI + thin themes). */
    inline constexpr float kUiFontScale = 1.25f;

    /** Readable UI body font: system sans at a logical size (scaled). Prefer this over raw
        juce::Font (pt) so menu bars, panels, and timeline stay consistent. */
    inline juce::Font uiSize (float logicalPt)
    {
        const float h = logicalPt * kUiFontScale;
        juce::FontOptions opt = juce::FontOptions().withHeight (h);
        if (auto name = defaultSansSerifFaceName(); name.isNotEmpty())
            opt = opt.withName (name);
        return juce::Font (opt);
    }

    inline juce::Font fontLabel (float h)
    {
        return uiSize (h);
    }

    inline juce::Font fontLabelBold (float h)
    {
        auto f = uiSize (h);
        f.setBold (true);
        return f;
    }

    // ---- Branding / window titles -------------------------------------------
    /** Suffix for main-window and menu-bar titles: " — Aerion DAW". */
    inline juce::String productTitleSuffix()
    {
        return juce::String::fromUTF8 (u8" \u2014 Aerion DAW");
    }

    /** Full window title, e.g. "My Song — Aerion DAW" or "*My Song* — Aerion DAW". */
    inline juce::String windowTitle (const juce::String& projectName)
    {
        return projectName + productTitleSuffix();
    }

    // ---- Drawing primitives -------------------------------------------------
    inline void drawRoundedPanel (juce::Graphics& g,
                                  juce::Rectangle<float> b,
                                  juce::Colour color = surface,
                                  float alpha = 1.0f,
                                  float r = radiusM)
    {
        g.setColour (color.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (b, r);
        g.setColour (border.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (b, r, 1.0f);
    }

    /** Lightweight UI (View -> Lightweight UI), for weak machines: decorative
        gradients become flat fills and meters and the playhead update less
        often. Set by MainComponent from the user setting. */
    inline bool& lightweightUi()
    {
        static bool enabled = false;
        return enabled;
    }

    /** A decorative top-to-bottom gradient over `area`: flat (the two colours
        mixed) in Lightweight UI, and cheap in the software renderer either way. */
    inline void fillVerticalGradient (juce::Graphics& g, juce::Rectangle<int> area,
                                      juce::Colour top, juce::Colour bottom)
    {
        if (lightweightUi())
        {
            g.setColour (top.interpolatedWith (bottom, 0.5f));
            g.fillRect (area);
            return;
        }

        juce::ColourGradient cg (top, 0.0f, (float) area.getY(), bottom, 0.0f, (float) area.getBottom(), false);

        const bool software = dynamic_cast<juce::LowLevelGraphicsSoftwareRenderer*> (&g.getInternalContext()) != nullptr;
        if (! software || area.getHeight() <= 1)
        {
            g.setGradientFill (cg);
            g.fillRect (area);
            return;
        }

        // The software renderer computes a gradient per pixel, which cost ~6 ms
        // for a full-window fill. This gradient only spans a few dozen distinct
        // colours top to bottom, so fill each run of equal rows as one solid
        // rectangle instead, limited to the rows being repainted.
        const auto rows = g.getClipBounds().getIntersection (area);
        if (rows.isEmpty())
            return;

        auto colourAtRow = [&] (int y)
        {
            return cg.getColourAtPosition ((double) (y - area.getY()) / (double) (area.getHeight() - 1));
        };

        int runStart = rows.getY();
        auto runColour = colourAtRow (runStart);

        for (int y = rows.getY() + 1; y <= rows.getBottom(); ++y)
        {
            const auto c = y < rows.getBottom() ? colourAtRow (y) : juce::Colour();
            if (y == rows.getBottom() || c != runColour)
            {
                g.setColour (runColour);
                g.fillRect (area.getX(), runStart, area.getWidth(), y - runStart);
                runStart = y;
                runColour = c;
            }
        }
    }

    /** The page background: subtle depth, slightly lighter towards the top. */
    inline void fillBackgroundGradient (juce::Graphics& g, juce::Rectangle<int> area)
    {
        fillVerticalGradient (g, area, bgBase.brighter (0.10f), bgBase.darker (0.05f));
    }

    /** The background gradient's middle colour, for areas that scroll and so
        cannot have a background fixed to the screen. */
    inline juce::Colour backgroundMid()
    {
        return bgBase.brighter (0.10f).interpolatedWith (bgBase.darker (0.05f), 0.5f);
    }
}

