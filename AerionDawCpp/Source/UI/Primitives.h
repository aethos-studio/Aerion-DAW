#pragma once
#include <JuceHeader.h>
#include <cmath>
#include "../AudioEngine.h"
#include "ThemeTokens.h"
#include "Icons.h"

inline void setFaderFromY (AudioEngineManager& audioEngine, tracktion::Track* t, juce::Rectangle<int> area, int y)
{
    if (! t) return;
    // Must match paintFader: same travel maps the same dB <-> pixel Y.
    int faderTop = area.getY() + 4;
    int faderH   = area.getHeight() - 24;
    float sPos = 1.0f - juce::jlimit (0.0f, 1.0f, (float) (y - faderTop) / (float) juce::jmax (1, faderH));
    audioEngine.setTrackVolumeDb (t, AudioEngineManager::getDbFromFaderPos (sPos));
}

/** Where paintFader draws the cap (13.5 x 36 px) for `db`, a little larger
    so it is easy to grab. Must match paintFader's layout. */
inline juce::Rectangle<int> faderCapBounds (juce::Rectangle<int> area, float db)
{
    const int faderTop = area.getY() + 4;
    const int faderH   = area.getHeight() - 24;
    const int capY = faderTop + (int) std::lround ((float) faderH * (1.0f - AudioEngineManager::getFaderPosFromDb (db)));
    return { area.getCentreX() - 10, capY - 20, 20, 40 };
}

/** A fader moved by its cap: only a press on the cap starts it, and the cap
    then follows the mouse by how far it moves, so it never jumps to the
    click. A press beside the cap, or a drag from another control passing
    over the fader, leaves the volume alone. */
struct FaderDrag
{
    tracktion::Track* track = nullptr;
    float startPos = 0.0f;
    int startY = 0;

    /** Starts a drag if `pos` is on `t`'s cap. */
    bool begin (AudioEngineManager& audioEngine, tracktion::Track* t, juce::Rectangle<int> area, juce::Point<int> pos)
    {
        track = nullptr;
        if (t == nullptr || area.getHeight() < 30)
            return false;

        const float db = audioEngine.getTrackVolumeDb (t);
        if (! faderCapBounds (area, db).contains (pos))
            return false;

        track = t;
        startPos = AudioEngineManager::getFaderPosFromDb (db);
        startY = pos.y;
        return true;
    }

    void drag (AudioEngineManager& audioEngine, juce::Rectangle<int> area, int y) const
    {
        if (track == nullptr)
            return;
        const float travel = (float) juce::jmax (1, area.getHeight() - 24);
        const float pos = juce::jlimit (0.0f, 1.0f, startPos - (float) (y - startY) / travel);
        audioEngine.setTrackVolumeDb (track, AudioEngineManager::getDbFromFaderPos (pos));
    }
};

/** A track toggle (M / S / R / A, MONO, FX) drawn as a letter button, the same
    in the Timeline, Mixer and Inspector. Longer labels are condensed to fit
    rather than cut off. */
inline void paintLetterButton (juce::Graphics& g, juce::Rectangle<int> b,
                               const juce::String& label, bool on, juce::Colour activeColour)
{
    const auto r = b.toFloat().reduced (0.5f);
    g.setColour (on ? activeColour : Theme::surface);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (on ? activeColour.brighter (0.25f) : Theme::border);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setColour (on ? juce::Colour (0xff0b0e13) : Theme::textMuted);
    g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
    g.drawFittedText (label, b.reduced (2, 0), juce::Justification::centred, 1, 0.6f);
}

inline juce::Rectangle<int> faderReadoutArea (juce::Rectangle<int> area)
{
    return area.withY (area.getBottom() - 16).withHeight (14);
}

/** The parts of paintFader that change while audio plays: both meters, the
    fader cap between them, and the peak readout. Repainting just these keeps
    meter animation cheap. Must match paintFader's layout. */
inline juce::RectangleList<int> faderLiveAreas (juce::Rectangle<int> area)
{
    juce::RectangleList<int> live;
    if (area.getHeight() < 30)
        return live;

    // Rail half-width (3) + meter gap (4) + meter width (8) + 1 px for
    // anti-aliasing. The fader cap (13.5 px wide) sits inside this column.
    constexpr int kHalfW = 3 + 4 + 8 + 1;
    live.add ({ area.getCentreX() - kHalfW, area.getY(), 2 * kHalfW, area.getHeight() });
    live.add (faderReadoutArea (area));
    return live;
}

inline void paintFader (juce::Graphics& g, juce::Rectangle<int> area,
                        AudioEngineManager& audioEngine,
                        tracktion::Track* track, juce::Colour tColor, bool isMaster,
                        juce::Drawable* faderKnobDrawable,
                        juce::Rectangle<int>* readoutAreaOut = nullptr,
                        bool masterK14ReferenceScale = false)
{
    if (area.getHeight() < 30) return;

    int faderTop = area.getY() + 4;
    int faderH   = area.getHeight() - 24;

    // The meters use the fader's scale, so a level reads the same on both:
    // a peak at 0 dB lines up with the 0 dB tick and with a fader cap at 0 dB.
    // (A separate, compressed meter scale put the same level a few pixels apart.)
    auto meterPosFromDb = [] (float db) -> float
    {
        return AudioEngineManager::getFaderPosFromDb (db);
    };

    int cx      = area.getCentreX();
    int track_w = 6;
    int track_x = cx - track_w / 2;

    int meter_w   = 8;
    int meter_gap = 4;
    int meter_lx  = track_x - meter_gap - meter_w;
    int meter_rx  = track_x + track_w + meter_gap;

    // Scale tick marks to the left of the left meter
    struct Tick { float db; const char* label; };
    static const Tick kTicks[] = {
        { -60.0f, "-inf" }, { -30.0f, "-30" }, { -18.0f, "-18" },
        { -12.0f, "-12"  }, {  -6.0f, "-6"  }, {   0.0f, "0"   }, { 6.0f, "+6" }
    };
    int tick_x2 = meter_lx - 1;
    int tick_x1 = tick_x2 - 5;
    auto faderYForLinearPos = [faderTop, faderH] (float pos01) -> int
    {
        return faderTop + (int) std::lround ((float) faderH * (1.0f - pos01));
    };
    g.setFont (Theme::uiSize (7.0f));
    for (auto& tick : kTicks)
    {
        // Tick labels should reflect the fader scale, not the compressed meter scale.
        float fPos = AudioEngineManager::getFaderPosFromDb (tick.db);
        int   tY   = faderYForLinearPos (fPos);
        bool  is0  = juce::approximatelyEqual (tick.db, 0.0f);
        g.setColour (is0 ? Theme::border.brighter (0.3f) : Theme::border.withAlpha (0.5f));
        g.drawHorizontalLine (tY, (float) tick_x1, (float) tick_x2);
        g.setColour (Theme::textMuted.withAlpha (0.6f));
        g.drawText (tick.label,
                    juce::Rectangle<int> (area.getX(), tY - 4, tick_x1 - area.getX(), 9),
                    juce::Justification::centredRight, false);
    }

    // Fader rail
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle ((float) track_x, (float) faderTop, (float) track_w, (float) faderH, 3.0f);

    // Filled up to the cap in the track's colour.
    {
        const int capAt = faderYForLinearPos (AudioEngineManager::getFaderPosFromDb (audioEngine.getTrackVolumeDb (track)));
        g.setColour (tColor.withAlpha (0.75f));
        g.fillRoundedRectangle ((float) track_x + 1.5f, (float) capAt, (float) track_w - 3.0f,
                                (float) juce::jmax (0, faderTop + faderH - capAt), 1.5f);
    }

    // 0dB tick on fader rail
    {
        float zeroPos = AudioEngineManager::getFaderPosFromDb (0.0f);
        int   zeroY   = faderYForLinearPos (zeroPos);
        g.setColour (Theme::border.withAlpha (0.5f));
        g.drawHorizontalLine (zeroY, (float) (track_x - 2), (float) (track_x + track_w + 2));
    }

    // Dual meters (same peak for L and R  -  no separate L/R API)
    float measuredPeak = audioEngine.getTrackPeak (track);
    float faderGainDb = audioEngine.getTrackVolumeDb (track);
    float peak = measuredPeak + faderGainDb;
    float pPos = meterPosFromDb (peak);
    bool  clip = peak > 0.0f;
    float measuredMaxPeak = audioEngine.getTrackMaxPeak (track);
    float maxPeak = measuredMaxPeak + faderGainDb;
    bool  clipping = maxPeak > 0.0f;

    const int   zeroMeterY   = faderYForLinearPos (meterPosFromDb (0.0f));
    const int   maxPeakY     = faderYForLinearPos (meterPosFromDb (maxPeak));

    auto drawMeter = [&] (int mx)
    {
        g.setColour (Theme::bgBase.darker (0.6f));
        g.fillRoundedRectangle ((float) mx, (float) faderTop, (float) meter_w, (float) faderH, 2.0f);
        g.setColour (Theme::border.withAlpha (0.55f));
        g.drawRoundedRectangle ((float) mx + 0.5f, (float) faderTop + 0.5f, (float) meter_w - 1.0f, (float) faderH - 1.0f, 2.0f, 1.0f);

        if (clip)
        {
            g.setColour (Theme::recordRed);
            g.fillRoundedRectangle ((float) mx, (float) faderTop, (float) meter_w, 5.0f, 1.5f);
        }

        if (pPos > 0.0f)
        {
            int mY = faderYForLinearPos (pPos);
            juce::ColourGradient mg (Theme::meterRed,   0, (float) faderTop,
                                     Theme::meterGreen, 0, (float) (faderTop + faderH), false);
            mg.addColour (0.17, Theme::meterYellow);
            mg.addColour (0.33, Theme::meterGreen);
            g.setGradientFill (mg);
            g.fillRoundedRectangle ((float) mx, (float) mY, (float) meter_w,
                                    (float) (faderTop + faderH - mY), 2.0f);
        }

        // 0 dB reference line (subtle) to make the top-end scale clearer.
        g.setColour (Theme::border.brighter (0.35f).withAlpha (0.55f));
        g.drawHorizontalLine (zeroMeterY, (float) mx + 1.0f, (float) (mx + meter_w - 1));

        // Optional K-14 staging overlay on master: reference at -14 dBFS + softer ticks.
        if (isMaster && masterK14ReferenceScale)
        {
            static constexpr float kK14[] = { -20.0f, -17.0f, -14.0f, -11.0f, -8.0f };
            for (float db : kK14)
            {
                const int y = faderYForLinearPos (meterPosFromDb (db));
                const bool ref = juce::approximatelyEqual (db, -14.0f);
                g.setColour ((ref ? Theme::textMain : Theme::textMuted).withAlpha (ref ? 0.85f : 0.35f));
                g.drawHorizontalLine (y, (float) mx + 0.5f, (float) (mx + meter_w - 0.5f));
            }
        }

        // Peak-hold marker line (cheap, but very readable).
        if (maxPeak > -90.0f)
        {
            g.setColour ((clipping ? Theme::recordRed : Theme::textMain).withAlpha (0.80f));
            g.drawHorizontalLine (maxPeakY, (float) mx + 1.0f, (float) (mx + meter_w - 1));
        }
    };

    drawMeter (meter_lx);
    drawMeter (meter_rx);

    // Fader cap: pin aerion_fader.svg (viewBox 18x48) so the white indicator (centre y=24)
    // lands exactly on the same Y as scale ticks (drawWithin/centred can drift vs tight SVG bounds).
    float db   = audioEngine.getTrackVolumeDb (track);
    float sPos = AudioEngineManager::getFaderPosFromDb (db);
    const int   capY  = faderYForLinearPos (sPos);
    // + 0.5: ticks and meter lines fill the pixel row [y, y + 1), so their
    // centre is half a pixel below y; the indicator must be centred there too.
    const float capYf = (float) capY + 0.5f;
    if (faderKnobDrawable != nullptr)
    {
        constexpr float kSvgW = 18.0f;
        constexpr float kSvgH = 48.0f;
        constexpr float kIndicatorX = kSvgW * 0.5f;
        constexpr float kIndicatorY = 24.0f; // centre of #fff line (y 23.25 + h 1.5 in aerion_fader.svg)
        constexpr float kDrawH = 36.0f;
        const float     scale  = kDrawH / kSvgH;
        // Uniform scale about origin then translate so SVG indicator (kIndicatorX, kIndicatorY) maps to (cx, capYf).
        // Do not use translation().scaled() — JUCE scales mat02/mat12 as well.
        const float tx = (float) cx - kIndicatorX * scale;
        const float ty = capYf - kIndicatorY * scale;

        // Drawn from a cached raster (the cap repaints with the meters on every
        // playback tick): whole-pixel origin, with the sub-pixel remainder baked
        // into the raster so the result matches drawing the SVG directly.
        const juce::Point<int> origin ((int) std::floor (tx), (int) std::floor (ty));
        const float fx = tx - (float) origin.x, fy = ty - (float) origin.y;
        const auto local = juce::AffineTransform (scale, 0.f, fx, 0.f, scale, fy);
        Icons::drawRasterised (g, *faderKnobDrawable, origin,
                               { (int) std::ceil (kSvgW * scale) + 2, (int) std::ceil (kDrawH) + 2 },
                               local, juce::roundToInt (fx * 100.0f) * 1000 + juce::roundToInt (fy * 100.0f));
    }

    // Peak-hold dB readout; nothing heard yet reads "-inf", not a number.
    juce::String dbText = maxPeak > -90.0f ? juce::String::formatted ("%+.1f", maxPeak)
                                           : juce::String ("-inf");

    auto readoutArea = faderReadoutArea (area);
    {
        const auto box = readoutArea.toFloat().withSizeKeepingCentre (juce::jmin (54.0f, (float) readoutArea.getWidth()), 14.0f);
        g.setColour (clipping ? Theme::recordRed.withAlpha (0.25f) : Theme::bgBase.darker (0.4f));
        g.fillRoundedRectangle (box, 3.0f);
    }
    g.setColour (clipping ? Theme::meterRed.brighter (0.2f) : Theme::textMuted);
    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
    g.drawText (dbText, readoutArea, juce::Justification::centred);
    if (readoutAreaOut) *readoutAreaOut = readoutArea;
}

