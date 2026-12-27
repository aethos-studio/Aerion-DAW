#pragma once
#include "Effects.h"
#include "Instruments.h"
#include "Guitar.h"
#include "../UI/ThemeTokens.h"

// The pictures in the windows of Aerion's own plugins: what the sound is doing,
// drawn so that it can be dragged. Everything here is also a knob, so nothing
// depends on the mouse.
namespace Devices
{
inline juce::Font uiFont (float size, bool bold = false)   { auto f = Theme::uiSize (size); f.setBold (bold); return f; }

/** Base: reaches settings by id, keeps drags as one undo step for the host,
    and redraws only while there is something to see. */
class Picture : public juce::Component, private juce::Timer
{
public:
    Picture (Device& d, juce::Colour t, bool moving) : device (d), tint (t), alwaysMoving (moving)   { startTimerHz (30); }
    ~Picture() override   { release(); }

    /** The controls to show under the picture changed (EQ band, drum pad). */
    std::function<void()> onSelection;
    virtual std::vector<juce::RangedAudioParameter*> getSelectedControls()   { return {}; }

    void paint (juce::Graphics& g) final
    {
        if (! isShowing())   // a snapshot: no timer has run
            for (int i = 0; i < 12; ++i) tick();
        const auto r = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient::vertical (Theme::bgBase.interpolatedWith (tint, 0.07f), 0, Theme::bgBase, r.getBottom()));
        g.fillRoundedRectangle (r, Theme::radiusL);
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (getLocalBounds().reduced (1));
            draw (g, r);
        }
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r.reduced (0.5f), Theme::radiusL, 1.0f);
    }

    void mouseUp (const juce::MouseEvent&) override   { release(); }

protected:
    virtual void draw (juce::Graphics&, juce::Rectangle<float>) = 0;
    virtual void tick() {}

    juce::RangedAudioParameter& param (const char* id) const   { auto* p = device.findParameter (id); jassert (p != nullptr); return *p; }
    float  get (const char* id) const     { auto& p = param (id); return p.convertFrom0to1 (p.getValue()); }
    float  norm (const char* id) const    { return param (id).getValue(); }
    bool   isOn (const char* id) const    { return norm (id) > 0.5f; }
    int    index (const char* id) const   { return juce::roundToInt (get (id)); }
    juce::String text (const char* id) const   { auto& p = param (id); return p.getText (p.getValue(), 32); }

    void grab (std::initializer_list<const char*> ids)
    {
        release();
        for (auto* id : ids) { held.push_back (&param (id)); held.back()->beginChangeGesture(); }
    }
    void release()   { for (auto* p : held) p->endChangeGesture(); held.clear(); }
    void putNorm (const char* id, float v)   { param (id).setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v)); repaint(); }
    void put (const char* id, float v)       { auto& p = param (id); putNorm (id, p.convertTo0to1 (p.getNormalisableRange().snapToLegalValue (v))); }
    void setOnce (const char* id, float v)   { grab ({ id }); put (id, v); release(); }

    void hint (juce::Graphics& g, const juce::String& s) const
    {
        g.setColour (Theme::textMain.withAlpha (isMouseOver (true) ? 0.9f : 0.65f));
        g.setFont (uiFont (9.5f));
        g.drawText (s, getLocalBounds().reduced (12, 7), juce::Justification::topLeft);
    }
    void handle (juce::Graphics& g, juce::Point<float> p, bool lit = true) const
    {
        g.setColour (tint.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (24, 24).withCentre (p));
        g.setColour (lit ? tint : Theme::surface); g.fillEllipse (juce::Rectangle<float> (13, 13).withCentre (p));
        g.setColour (juce::Colours::white); g.drawEllipse (juce::Rectangle<float> (13, 13).withCentre (p), 1.5f);
    }
    void bubble (juce::Graphics& g, juce::Point<float> at, const juce::String& s) const
    {
        const auto font = uiFont (9.5f, true);
        auto r = juce::Rectangle<float> (juce::GlyphArrangement::getStringWidth (font, s) + 14.0f, 20).withCentre (at)
                     .constrainedWithin (getLocalBounds().toFloat().reduced (4));
        g.setColour (Theme::bgPanel.withAlpha (0.92f)); g.fillRoundedRectangle (r, 5);
        g.setColour (tint);                             g.drawRoundedRectangle (r, 5, 1);
        g.setColour (Theme::textMain); g.setFont (font); g.drawText (s, r, juce::Justification::centred);
    }
    void area (juce::Graphics& g, const juce::Path& line, float bottom, float left, float right, juce::Colour c, float strength = 0.35f) const
    {
        auto filled = line;
        filled.lineTo (right, bottom); filled.lineTo (left, bottom); filled.closeSubPath();
        g.setGradientFill (juce::ColourGradient::vertical (c.withAlpha (strength), 0, c.withAlpha (0.03f), bottom));
        g.fillPath (filled);
        g.setColour (c); g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    Device& device;
    const juce::Colour tint;

private:
    void timerCallback() override
    {
        if (! isShowing()) return;
        tick();
        float now = 0; int i = 1;
        for (auto* p : device.getParameters()) now += p->getValue() * (float) (i = (i * 31) % 997);
        if (alwaysMoving || std::exchange (seen, now) != now) repaint();
    }
    const bool alwaysMoving;
    float seen = -1;
    std::vector<juce::RangedAudioParameter*> held;
};

//==============================================================================
/** The spectrum of what the device puts out. */
class Spectrum
{
public:
    explicit Spectrum (Device& d) : device (d)   { level.fill (-100.0f); }

    void update()
    {
        const int from = device.scopePos.load (std::memory_order_acquire);
        for (int i = 0; i < Device::kScopeSize; ++i)
            data[(size_t) i] = device.scope[(size_t) ((from + i) & (Device::kScopeSize - 1))].load (std::memory_order_relaxed);
        std::fill (data.begin() + Device::kScopeSize, data.end(), 0.0f);
        window.multiplyWithWindowingTable (data.data(), (size_t) Device::kScopeSize);
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        for (size_t i = 0; i < level.size(); ++i)
        {
            // Tilted up 3 dB an octave, so music looks about level.
            const float hz = juce::jmax (20.0f, (float) i * (float) device.getSampleRate() / (float) Device::kScopeSize);
            const float db = gainToDb (data[i] * 4.0f / (float) Device::kScopeSize) + 3.0f * std::log2 (hz / 1000.0f);
            level[i] += (db > level[i] ? 0.6f : 0.15f) * (db - level[i]);
        }
    }
    float at (float hz) const
    {
        const float bin = hz * (float) Device::kScopeSize / (float) juce::jmax (8000.0, device.getSampleRate());
        const int i = juce::jlimit (0, Device::kScopeSize / 2 - 2, (int) bin);
        return level[(size_t) i] + (bin - (float) (int) bin) * (level[(size_t) i + 1] - level[(size_t) i]);
    }
    static float xFor (float hz, float w)    { return w * std::log (hz / 20.0f) / std::log (1000.0f); }
    static float hzAt (float x, float w)     { return 20.0f * std::pow (1000.0f, x / w); }

    juce::Path path (juce::Rectangle<float> r) const
    {
        juce::Path p;
        for (float x = 0; x <= r.getWidth(); x += 2)
        {
            const float y = juce::jmap (juce::jlimit (-90.0f, 0.0f, at (hzAt (x, r.getWidth()))), -90.0f, 0.0f, r.getBottom(), 0.0f);
            if (x == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    }
    static void grid (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setFont (uiFont (8.0f));
        for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xFor (f, r.getWidth());
            g.setColour (Theme::border.withAlpha (0.45f)); g.drawVerticalLine (juce::roundToInt (x), 0, r.getBottom());
            g.setColour (Theme::textMuted.withAlpha (0.8f));
            g.drawText (f >= 1000 ? juce::String (f / 1000, 0) + "k" : juce::String (f, 0), juce::Rectangle<float> (x + 3, r.getBottom() - 14, 30, 12), juce::Justification::left);
        }
    }

private:
    Device& device;
    juce::dsp::FFT fft { 12 };
    juce::dsp::WindowingFunction<float> window { (size_t) Device::kScopeSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, (size_t) Device::kScopeSize * 2> data {};
    std::array<float, (size_t) Device::kScopeSize / 2 + 1> level {};
};

//==============================================================================
class EqPicture final : public Picture
{
public:
    EqPicture (Equaliser& e, juce::Colour t) : Picture (e, t, true), eq (e), spectrum (e)   { setTitle ("EQ curve"); }

    std::vector<juce::RangedAudioParameter*> getSelectedControls() override
    {
        auto& b = eq.getBands()[(size_t) selected];
        std::vector<juce::RangedAudioParameter*> v;
        for (juce::RangedAudioParameter* p : std::initializer_list<juce::RangedAudioParameter*> { b.on, b.freq, b.gain, b.q, b.slope }) if (p != nullptr) v.push_back (p);
        return v;
    }

    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (bandAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = bandAt (e.position);
        dragging = i >= 0;
        if (! dragging) return;
        if (std::exchange (selected, i) != i && onSelection) onSelection();
        auto& b = band();
        if (b.on != nullptr && ! b.on->get()) one (*b.on, 1.0f);   // moving a cut turns it on
        b.freq->beginChangeGesture(); if (b.gain) b.gain->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        auto& b = band();
        b.freq->setValueNotifyingHost (b.freq->convertTo0to1 (juce::jlimit (20.0f, 20000.0f, Spectrum::hzAt (e.position.x, (float) getWidth()))));
        if (b.gain) b.gain->setValueNotifyingHost (b.gain->convertTo0to1 (juce::jlimit (-18.0f, 18.0f, dbAt (e.position.y))));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (dragging, false)) { band().freq->endChangeGesture(); if (band().gain) band().gain->endChangeGesture(); }
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int i = bandAt (e.position); i >= 0)
        {
            auto& b = eq.getBands()[(size_t) i];
            if (b.gain) one (*b.gain, b.gain->convertTo0to1 (0.0f));
            if (b.on)   one (*b.on, 0.0f);
        }
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (const int i = bandAt (e.position); i >= 0)
            if (auto* q = eq.getBands()[(size_t) i].q)
                one (*q, juce::jlimit (0.0f, 1.0f, q->convertTo0to1 (q->get()) + w.deltaY * 0.25f));
    }

private:
    static constexpr float kRange = 20.0f;
    static juce::Colour colourOf (int i)   { static const juce::uint32 c[] = { 0xffa0aec0, 0xfff56565, 0xffed8936, 0xffecc94b, 0xff48bb78, 0xff63b3ed, 0xffb794f4 }; return juce::Colour (c[i]); }
    static void one (juce::RangedAudioParameter& p, float v)   { p.beginChangeGesture(); p.setValueNotifyingHost (v); p.endChangeGesture(); }
    Equaliser::Band& band()       { return eq.getBands()[(size_t) selected]; }
    float yFor (float db) const   { return (float) getHeight() * (0.5f - db / (2.0f * kRange)); }
    float dbAt (float y) const    { return (0.5f - y / (float) getHeight()) * 2.0f * kRange; }
    juce::Point<float> pointFor (int i) const
    {
        auto& b = eq.getBands()[(size_t) i];
        return { juce::jlimit (12.0f, (float) getWidth() - 12.0f, Spectrum::xFor (b.freq->get(), (float) getWidth())), yFor (b.gain ? b.gain->get() : 0.0f) };
    }
    int bandAt (juce::Point<float> p) const
    {
        int best = -1; float nearest = 18.0f;
        for (int i = 0; i < 7; ++i) if (const float d = pointFor (i).getDistanceFrom (p); d < nearest) { nearest = d; best = i; }
        return best;
    }
    void tick() override   { spectrum.update(); }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        Spectrum::grid (g, r);
        for (int db = -12; db <= 12; db += 6)
        {
            g.setColour (Theme::border.withAlpha (db == 0 ? 0.9f : 0.35f));
            g.drawHorizontalLine (juce::roundToInt (yFor ((float) db)), 0, r.getRight());
        }
        area (g, spectrum.path (r), r.getBottom(), 0, r.getRight(), Theme::textMuted.withAlpha (0.35f), 0.2f);

        juce::Path curve;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            const float y = yFor (juce::jlimit (-30.0f, 30.0f, eq.responseDb (Spectrum::hzAt ((float) x, r.getWidth()))));
            if (x == 0) curve.startNewSubPath (0, y); else curve.lineTo ((float) x, y);
        }
        auto filled = curve; filled.lineTo (r.getRight(), yFor (0)); filled.lineTo (0, yFor (0)); filled.closeSubPath();
        g.setColour (tint.withAlpha (0.18f)); g.fillPath (filled);
        g.setColour (juce::Colours::white.withAlpha (0.9f)); g.strokePath (curve, juce::PathStrokeType (2.2f));

        for (int i = 0; i < 7; ++i)
        {
            const auto p = pointFor (i);
            auto& b = eq.getBands()[(size_t) i];
            const bool on = b.on == nullptr || b.on->get();
            const auto c = colourOf (i);
            if (i == selected) { g.setColour (c.withAlpha (0.3f)); g.fillEllipse (juce::Rectangle<float> (32, 32).withCentre (p)); }
            const auto dot = juce::Rectangle<float> (20, 20).withCentre (p);
            g.setColour (on ? c : Theme::surface); g.fillEllipse (dot);
            g.setColour (on ? juce::Colours::white : c); g.drawEllipse (dot, 1.5f);
            g.setColour (on ? Theme::bgBase : c); g.setFont (uiFont (9.0f, true));
            g.drawText (juce::String (i + 1), dot, juce::Justification::centred);
        }
        if (dragging)
        {
            auto& b = band();
            auto say = b.freq->getCurrentValueAsText(); if (b.gain) say << "   " << b.gain->getCurrentValueAsText();
            bubble (g, pointFor (selected).translated (0, -28), say);
        }
        hint (g, "Drag a point: up is louder, right is higher. The wheel makes it wider; double-click resets it.");
    }

    Equaliser& eq;
    Spectrum spectrum;
    int selected = 3;
    bool dragging = false;
};

//==============================================================================
/** The level going by, with a line to drag. For the compressor, gate, limiter. */
class LevelPicture final : public Picture
{
public:
    enum class Kind { compressor, gate, limiter };
    LevelPicture (Device& d, juce::Colour t, Kind k) : Picture (d, t, true), kind (k), line (k == Kind::limiter ? "ceil" : "thr")   { setTitle ("Level"); }

    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (inCurve (e.position) || std::abs (e.position.y - yFor (get (line))) < 14 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const char* second = kind == Kind::compressor ? "ratio" : "range";
        dragged = kind != Kind::limiter && inCurve (e.position) ? second : kind == Kind::limiter && e.position.y > (float) getHeight() * 0.45f ? "in" : line;
        grab ({ dragged }); from = norm (dragged);
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged == line) put (line, dbAt (e.position.y));
        else                 putNorm (dragged, from + (juce::String (dragged) == "ratio" ? 1.0f : -1.0f) * (float) e.getDistanceFromDragStartY() / 160.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override   { dragged = nullptr; Picture::mouseUp (e); }

private:
    float curveW() const                         { return kind == Kind::limiter ? 0.0f : (float) getHeight(); }
    bool  inCurve (juce::Point<float> p) const   { return p.x > (float) getWidth() - curveW(); }
    float lowest() const                         { return kind == Kind::gate ? -80.0f : kind == Kind::limiter ? -30.0f : -60.0f; }
    float yFor (float db) const                  { return juce::jmap (juce::jlimit (lowest(), 0.0f, db), lowest(), 0.0f, (float) getHeight() - 4, 26.0f); }
    float dbAt (float y) const                   { return juce::jmap (y, (float) getHeight() - 4, 26.0f, lowest(), 0.0f); }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float w = r.getWidth() - curveW();
        g.setFont (uiFont (8.0f));
        for (float db = 0; db > lowest(); db -= kind == Kind::limiter ? 6.0f : 12.0f)
        {
            g.setColour (Theme::border.withAlpha (0.4f)); g.drawHorizontalLine (juce::roundToInt (yFor (db)), 0, w);
            g.setColour (Theme::textMuted.withAlpha (0.7f)); g.drawText (juce::String ((int) db), juce::Rectangle<float> (w - 30, yFor (db) + 1, 26, 11), juce::Justification::right);
        }

        constexpr int count = 320;
        const int head = device.momentPos.load (std::memory_order_acquire);
        const float drive = kind == Kind::limiter ? get ("in") : 0.0f;
        juce::Path in, out, cut;
        for (int i = 0; i < count; ++i)
        {
            auto& m = device.moments[(size_t) ((head - count + i) & (Device::kMoments - 1))];
            const float x = w * (float) i / (float) (count - 1);
            const float a = yFor (gainToDb (m.in.load (std::memory_order_relaxed)) + drive), b = yFor (gainToDb (m.out.load (std::memory_order_relaxed)));
            const float c = juce::jmin (0.75f * r.getHeight(), m.reduction.load (std::memory_order_relaxed) * (kind == Kind::gate ? 1.2f : 5.0f));
            if (i == 0) { in.startNewSubPath (x, a); out.startNewSubPath (x, b); cut.startNewSubPath (x, 0); cut.lineTo (x, c); }
            else        { in.lineTo (x, a); out.lineTo (x, b); cut.lineTo (x, c); }
        }
        area (g, in, r.getBottom(), 0, w, Theme::textMuted.withAlpha (0.45f), 0.25f);
        area (g, out, r.getBottom(), 0, w, tint, 0.45f);
        cut.lineTo (w, 0); cut.closeSubPath();
        g.setColour (Theme::meterYellow.withAlpha (0.35f)); g.fillPath (cut);

        const float y = yFor (get (line));
        g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (0.0f, y - 0.75f, w, 1.5f);
        handle (g, { 26, y });
        bubble (g, { 120, y }, juce::String (kind == Kind::limiter ? "Ceiling " : "Threshold ") + text (line));

        const float less = device.gainReductionDb.load (std::memory_order_relaxed);
        g.setColour (less > 0.1f ? Theme::meterYellow : Theme::textMuted);
        g.setFont (uiFont (15.0f, true));
        g.drawText ((less >= 0.05f ? "-" : "") + juce::String (std::abs (less), 1) + " dB", juce::Rectangle<float> (w - 130, 24, 98, 24), juce::Justification::right);

        if (curveW() > 0) drawCurve (g, r.withLeft (w));
        hint (g, kind == Kind::compressor ? "Loud parts above the line are turned down. Drag the line, and drag the curve for how much."
               : kind == Kind::gate       ? "Sound below the line is silenced. Drag the line up until the noise goes."
                                          : "Drag up from the bottom to make it louder. Nothing gets past the line.");
    }

    void drawCurve (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (Theme::bgPanel.withAlpha (0.8f)); g.fillRect (r);
        g.setColour (Theme::border); g.drawVerticalLine ((int) r.getX(), 0, r.getBottom());
        const auto box = r.reduced (14).withTrimmedTop (12);
        auto x = [&] (float db) { return juce::jmap (db, lowest(), 0.0f, box.getX(), box.getRight()); };
        auto y = [&] (float db) { return juce::jmap (juce::jlimit (lowest(), 0.0f, db), lowest(), 0.0f, box.getBottom(), box.getY()); };
        g.setColour (Theme::border); g.drawLine (x (lowest()), y (lowest()), x (0), y (0), 1.0f);
        auto outFor = [&] (float db)
        {
            if (kind == Kind::gate) return db >= get ("thr") ? db : db - get ("range");
            return db - Compressor::reductionFor (db - get ("thr"), 1.0f - 1.0f / get ("ratio"), get ("knee"));
        };
        juce::Path p;
        for (float db = lowest(); db <= 0.0f; db += 0.5f)
            if (db == lowest()) p.startNewSubPath (x (db), y (outFor (db))); else p.lineTo (x (db), y (outFor (db)));
        area (g, p, box.getBottom(), box.getX(), box.getRight(), tint);
        const float now = juce::jlimit (lowest(), 0.0f, gainToDb (device.moments[(size_t) ((device.momentPos.load() - 1) & (Device::kMoments - 1))].in.load()));
        if (now > lowest() + 1) handle (g, { x (now), y (outFor (now)) });
        const char* id = kind == Kind::compressor ? "ratio" : "range";
        bubble (g, { box.getCentreX(), box.getBottom() - 6 }, (kind == Kind::compressor ? "Ratio " : "Range ") + text (id));
    }

    const Kind kind;
    const char* const line;
    const char* dragged = nullptr;
    float from = 0;
};

//==============================================================================
class SibilancePicture final : public Picture
{
public:
    SibilancePicture (Device& d, juce::Colour t) : Picture (d, t, true), spectrum (d)   { setTitle ("Sibilance"); }
    void mouseDown (const juce::MouseEvent& e) override   { grab ({ "f", "thr" }); mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        put ("f", juce::jlimit (2000.0f, 12000.0f, Spectrum::hzAt (e.position.x, (float) getWidth())));
        put ("thr", juce::jlimit (-60.0f, 0.0f, dbAt (e.position.y)));
    }
private:
    float yFor (float db) const   { return juce::jmap (db, -60.0f, 0.0f, (float) getHeight() - 24, 30.0f); }
    float dbAt (float y) const    { return juce::jmap (y, (float) getHeight() - 24, 30.0f, -60.0f, 0.0f); }
    void tick() override          { spectrum.update(); }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        Spectrum::grid (g, r);
        area (g, spectrum.path (r), r.getBottom(), 0, r.getRight(), Theme::textMuted, 0.25f);
        const juce::Point<float> p (Spectrum::xFor (get ("f"), r.getWidth()), yFor (get ("thr")));
        const float less = device.gainReductionDb.load (std::memory_order_relaxed);
        g.setColour (tint.withAlpha (0.12f + juce::jmin (0.4f, less * 0.05f))); g.fillRect (p.x, 0.0f, r.getRight() - p.x, r.getBottom());
        g.setColour (tint); g.drawVerticalLine ((int) p.x, 0, r.getBottom()); g.fillRect (p.x, p.y - 1, r.getRight() - p.x, 2.0f);
        handle (g, p);
        bubble (g, p.translated (0, -24), text ("f") + "   " + text ("thr"));
        g.setColour (Theme::meterYellow); g.setFont (uiFont (15.0f, true));
        g.drawText ((less >= 0.05f ? "-" : "") + juce::String (std::abs (less), 1) + " dB", r.reduced (12, 24).removeFromTop (24), juce::Justification::right);
        hint (g, "Drag the point to where the harsh S sounds are. Lower catches more of them.");
    }
    Spectrum spectrum;
};

//==============================================================================
class SaturatorPicture final : public Picture
{
public:
    SaturatorPicture (Device& d, juce::Colour t) : Picture (d, t, false)   { setTitle ("Distortion"); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void mouseDown (const juce::MouseEvent&) override     { grab ({ "drive" }); from = norm ("drive"); }
    void mouseDrag (const juce::MouseEvent& e) override   { putNorm ("drive", from - (float) e.getDistanceFromDragStartY() / 200.0f); }
private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float push = dbToGain (get ("drive")), mid = r.getCentreY() + 6, high = r.getHeight() * 0.36f;
        const int kind = index ("type");
        g.setColour (Theme::border.withAlpha (0.6f)); g.drawHorizontalLine ((int) mid, 0, r.getRight());
        juce::Path clean, dirty;
        for (float x = 0; x <= r.getWidth(); x += 1.5f)
        {
            const float s = 0.8f * std::sin (x / r.getWidth() * juce::MathConstants<float>::twoPi * 2.0f);
            const float a = mid - s * high, b = mid - juce::jlimit (-1.15f, 1.15f, Saturator::shape (s * push, kind)) * high;
            if (x == 0) { clean.startNewSubPath (x, a); dirty.startNewSubPath (x, b); } else { clean.lineTo (x, a); dirty.lineTo (x, b); }
        }
        const float heat = norm ("drive");
        const auto c = tint.interpolatedWith (Theme::meterRed, heat);
        g.setColour (Theme::textMuted.withAlpha (0.6f)); g.strokePath (clean, juce::PathStrokeType (1.5f));
        g.setColour (c.withAlpha (0.2f)); g.strokePath (dirty, juce::PathStrokeType (10.0f));
        g.setColour (c); g.strokePath (dirty, juce::PathStrokeType (3.0f));
        bubble (g, { r.getCentreX(), r.getBottom() - 16 }, "Drive " + text ("drive"));
        hint (g, "Drag up for more dirt. Grey is the clean wave, colour is what comes out.");
    }
    float from = 0;
};

//==============================================================================
class DelayPicture final : public Picture
{
public:
    DelayPicture (Device& d, juce::Colour t) : Picture (d, t, false)   { setTitle ("Echoes"); }
    void mouseDown (const juce::MouseEvent& e) override   { if (isOn ("sync")) grab ({ "note", "fb" }); else grab ({ "time", "fb" }); mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float along = (e.position.x - kLeft) / ((float) getWidth() - kLeft);
        if (isOn ("sync"))
        {
            const double beats = along * kBeats;
            int best = 0;
            for (int i = 1; i < syncNames().size(); ++i) if (std::abs (syncBeats (i) - beats) < std::abs (syncBeats (best) - beats)) best = i;
            put ("note", (float) best);
        }
        else put ("time", along * 2000.0f);
        putNorm ("fb", ((float) getHeight() - 30 - e.position.y) / ((float) getHeight() - 70));
    }
private:
    static constexpr float kLeft = 40.0f, kBeats = 4.0f;
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const bool sync = isOn ("sync"), wide = isOn ("pp");
        const float w = r.getWidth() - kLeft, base = r.getBottom() - 30, tall = r.getHeight() - 70, mid = base - tall * 0.5f;
        g.setFont (uiFont (8.0f));
        for (int i = 0; i <= 4; ++i)
        {
            const float x = kLeft + w * (float) i / 4;
            g.setColour (Theme::border.withAlpha (0.5f)); g.drawVerticalLine ((int) x, 26, base);
            g.setColour (Theme::textMuted); g.drawText (sync ? (i == 0 ? "now" : juce::String (i) + (i == 1 ? " beat" : " beats")) : juce::String (i * 500) + " ms", juce::Rectangle<float> (x - 46, base + 4, 44, 12), juce::Justification::right);
        }
        const float step = juce::jmax (4.0f, w * (sync ? (float) syncBeats (index ("note")) / kBeats : get ("time") / 2000.0f)), fb = get ("fb") * 0.01f;
        auto bar = [&] (float x, float size, juce::Colour c, int side)
        {
            const float h = tall * size;
            const auto b = side == 0 ? juce::Rectangle<float> (x - 6, mid - h * 0.5f, 12, h) : side < 0 ? juce::Rectangle<float> (x - 6, mid - h * 0.5f, 12, h * 0.5f) : juce::Rectangle<float> (x - 6, mid, 12, h * 0.5f);
            g.setColour (c); g.fillRoundedRectangle (b, 5);
        };
        bar (kLeft, 1.0f, juce::Colours::white.withAlpha (0.9f), 0);
        float size = 0.85f; int n = 0;
        for (float x = kLeft + step; x < r.getRight() && size > 0.02f && n < 64; x += step, size *= fb, ++n)
            bar (x, size, tint.withAlpha (0.35f + 0.65f * size), wide ? (n % 2 ? 1 : -1) : 0);
        const juce::Point<float> p (juce::jmin (r.getRight() - 12, kLeft + step), base - tall * norm ("fb"));
        handle (g, p);
        bubble (g, p.translated (0, -24), (sync ? text ("note") : text ("time")) + "   repeats " + text ("fb"));
        if (wide) { g.setColour (Theme::textMuted); g.drawText ("L", 8, (int) (mid - tall * 0.3f), 20, 12, juce::Justification::left); g.drawText ("R", 8, (int) (mid + tall * 0.25f), 20, 12, juce::Justification::left); }
        hint (g, "White is your sound, colour is its echoes. Drag sideways for the time, up for more repeats.");
    }
};

//==============================================================================
class ReverbPicture final : public Picture
{
public:
    ReverbPicture (Device& d, juce::Colour t) : Picture (d, t, false)   { setTitle ("Reverb tail"); }
    void mouseDown (const juce::MouseEvent& e) override   { grab ({ "decay", "size" }); mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        putNorm ("decay", (e.position.x - kLeft - 20) / ((float) getWidth() - kLeft - 50));
        putNorm ("size", ((float) getHeight() - 40 - e.position.y) / ((float) getHeight() - 90));
    }
private:
    static constexpr float kLeft = 24.0f;
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        // A room seen from the front: bigger with Size.
        const float size = norm ("size"), base = r.getBottom() - 24;
        const auto front = r.reduced (4), back = juce::Rectangle<float> (r.getWidth() * (0.72f - 0.42f * size), r.getHeight() * (0.72f - 0.42f * size)).withCentre ({ r.getCentreX(), r.getCentreY() });
        g.setColour (tint.withAlpha (0.10f)); g.fillRect (back);
        g.setColour (tint.withAlpha (0.35f)); g.drawRect (back, 1.0f);
        g.drawLine ({ front.getTopLeft(), back.getTopLeft() }); g.drawLine ({ front.getTopRight(), back.getTopRight() });
        g.drawLine ({ front.getBottomLeft(), back.getBottomLeft() }); g.drawLine ({ front.getBottomRight(), back.getBottomRight() });

        // The tail: thin lines that die away, thicker while it is dense.
        const float gap = 4 + get ("pre") * 0.12f, end = kLeft + 20 + norm ("decay") * (r.getWidth() - kLeft - 50), tall = base - 40;
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (kLeft - 3, base - tall, 6, tall, 3);
        juce::Random random (5);
        const float bright = 1.0f - 0.6f * norm ("damp"), wet = 0.35f + 0.65f * norm ("mix");
        for (float x = kLeft + gap; x < r.getRight(); x += 4.0f)
        {
            const float fall = std::exp (-3.2f * (x - kLeft - gap) / juce::jmax (10.0f, end - kLeft - gap));
            const float h = tall * 0.9f * fall * (0.55f + 0.45f * random.nextFloat());
            if (h < 1) break;
            g.setColour (tint.withMultipliedBrightness (0.55f + 0.45f * bright * fall).withAlpha (wet)); g.fillRoundedRectangle (x, base - h, 2.5f, h, 1.2f);
        }
        const juce::Point<float> p (end, r.getBottom() - 40 - size * (r.getHeight() - 90));
        handle (g, p);
        bubble (g, p.translated (0, -24), text ("decay") + "   size " + text ("size"));
        hint (g, "Drag sideways for a longer tail, up for a bigger room.");
    }
};

//==============================================================================
class MotionPicture final : public Picture
{
public:
    MotionPicture (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Movement"); }
    void mouseDown (const juce::MouseEvent&) override
    {
        speed = isOn ("sync") ? "note" : "rate";
        grab ({ speed, "depth" }); x = norm (speed); y = norm ("depth");
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float way = isOn ("sync") ? -1.0f : 1.0f;   // shorter notes are faster
        putNorm (speed, x + way * (float) e.getDistanceFromDragStartX() / 400.0f); putNorm ("depth", y - (float) e.getDistanceFromDragStartY() / 200.0f);
    }
private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float mid = r.getCentreY() + 6, high = r.getHeight() * 0.34f * (0.06f + 0.94f * norm ("depth")), offset = 0.5f * norm ("spread");
        const float cycles = 1.0f + 5.0f * (isOn ("sync") ? 1.0f - norm ("note") : norm ("rate")), now = device.cycle.load (std::memory_order_relaxed);
        for (int side = 1; side >= 0; --side)
        {
            juce::Path p;
            for (float px = 0; px <= r.getWidth(); px += 2)
            {
                const float s = std::sin (juce::MathConstants<float>::twoPi * (now + (px / r.getWidth() - 0.5f) * cycles + (side ? offset : 0.0f)));
                if (px == 0) p.startNewSubPath (px, mid - s * high); else p.lineTo (px, mid - s * high);
            }
            g.setColour ((side ? Theme::textMuted : tint).withAlpha (side ? 0.6f : 1.0f)); g.strokePath (p, juce::PathStrokeType (side ? 1.8f : 3.0f));
        }
        g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawVerticalLine (getWidth() / 2, 24, r.getBottom() - 10);
        handle (g, { r.getCentreX(), mid - std::sin (juce::MathConstants<float>::twoPi * now) * high });
        bubble (g, { r.getCentreX(), r.getBottom() - 16 }, "Speed " + (isOn ("sync") ? text ("note") : text ("rate")) + "   depth " + text ("depth"));
        hint (g, "Drag sideways for speed, up for depth. Colour is the left side, grey the right.");
    }
    const char* speed = "rate";
    float x = 0, y = 0;
};

//==============================================================================
class PumpPicture final : public Picture
{
public:
    PumpPicture (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Volume shape"); }
    void mouseDown (const juce::MouseEvent& e) override   { grab ({ "depth", "hold", "curve" }); start = { norm ("hold"), norm ("curve") }; low = e.position.x < (float) getWidth() * 0.35f; mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (low) { putNorm ("depth", (e.position.y - 30) / ((float) getHeight() - 60)); put ("hold", juce::jlimit (0.0f, 60.0f, start.x * 60 + 100.0f * (float) e.getDistanceFromDragStartX() / (float) getWidth())); }
        else     putNorm ("curve", start.y + (float) e.getDistanceFromDragStartY() / 200.0f);
    }
private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float hold = get ("hold") * 0.01f, depth = norm ("depth"), bend = get ("curve"), top = 30, tall = r.getHeight() - 60;
        auto gainAt = [&] (float t) { return 1.0f - depth * (1.0f - std::pow (juce::jlimit (0.0f, 1.0f, (t - hold) / (1.0f - hold)), bend)); };
        juce::Path p;
        for (float x = 0; x <= r.getWidth(); x += 2) { const float y = top + tall * (1.0f - gainAt (x / r.getWidth())); if (x == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
        area (g, p, r.getBottom(), 0, r.getRight(), tint, 0.45f);
        if (const float t = device.cycle.load (std::memory_order_relaxed); t >= 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.4f)); g.drawVerticalLine ((int) (t * r.getWidth()), 0, r.getBottom());
            handle (g, { t * r.getWidth(), top + tall * (1.0f - gainAt (t)) });
        }
        handle (g, { juce::jmax (10.0f, hold * r.getWidth()), top + tall * depth });
        bubble (g, { r.getCentreX(), r.getBottom() - 16 }, "Every " + text ("note") + "   depth " + text ("depth"));
        hint (g, "The volume over one beat. Drag the left end down for more, the right part to bend it. Works while the song plays.");
    }
    juce::Point<float> start;
    bool low = true;
};

//==============================================================================
class StereoPicture final : public Picture
{
public:
    StereoPicture (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Stereo image"); setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        grab ({ "width" }); from = norm ("width"); way = e.position.x < (float) getWidth() * 0.5f ? -1.0f : 1.0f;
    }
    void mouseDrag (const juce::MouseEvent& e) override   { putNorm ("width", from + way * (float) e.getDistanceFromDragStartX() / 400.0f); }
private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const juce::Point<float> foot (r.getCentreX(), r.getBottom() - 18);
        const float reach = r.getHeight() - 50, open = juce::MathConstants<float>::pi * 0.25f * (isOn ("mono") ? 0.02f : get ("width") * 0.01f);
        juce::Path fan; fan.addPieSegment (juce::Rectangle<float> (2 * reach, 2 * reach).withCentre (foot), -open, open, 0);
        g.setColour (tint.withAlpha (0.14f)); g.fillPath (fan); g.setColour (tint.withAlpha (0.7f)); g.strokePath (fan, juce::PathStrokeType (1.5f));
        const int head = device.scopePos.load (std::memory_order_acquire);
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        for (int i = 0; i < 1400; ++i)
        {
            const auto k = (size_t) ((head - 1 - i) & (Device::kScopeSize - 1));
            const float m = device.scope[k].load (std::memory_order_relaxed), s = device.scopeSide[k].load (std::memory_order_relaxed);
            const auto p = foot.translated (juce::jlimit (-1.2f, 1.2f, (m >= 0 ? -s : s) * 1.6f) * reach, -juce::jmin (1.0f, std::abs (m) * 1.6f) * reach);
            g.fillRect (p.x, p.y, 1.6f, 1.6f);
        }
        g.setFont (uiFont (10.0f, true)); g.setColour (Theme::textMuted);
        g.drawText ("L", juce::Rectangle<float> (foot.x - reach - 30, foot.y - 22, 20, 16), juce::Justification::centred);
        g.drawText ("R", juce::Rectangle<float> (foot.x + reach + 10, foot.y - 22, 20, 16), juce::Justification::centred);
        bubble (g, { r.getCentreX(), 36 }, isOn ("mono") ? "Mono" : "Width " + text ("width"));
        hint (g, "Drag outwards for a wider sound. The dots show where the sound is.");
    }
    float from = 0, way = 1;
};

//==============================================================================
/** Keys to play with the mouse; they light up for notes from anywhere. */
class Keys final : public Picture
{
public:
    Keys (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Keyboard"); }
    ~Keys() override   { play (-1, 0); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.position.x < kSide)                         { first = juce::jmax (0, first - 12); return; }
        if (e.position.x > (float) getWidth() - kSide)    { first = juce::jmin (84, first + 12); return; }
        play (noteAt (e.position), strength (e));
    }
    void mouseDrag (const juce::MouseEvent& e) override   { if (down >= 0) if (const int n = noteAt (e.position); n >= 0 && n != down) play (n, strength (e)); }
    void mouseUp (const juce::MouseEvent&) override       { play (-1, 0); }

private:
    static constexpr float kSide = 26.0f;
    static constexpr int kWhites = 21;   // three octaves
    static int whiteNote (int i)   { static constexpr int s[] = { 0, 2, 4, 5, 7, 9, 11 }; return i / 7 * 12 + s[i % 7]; }
    static bool hasBlack (int i)   { const int k = i % 7; return k != 2 && k != 6; }
    float keyW() const             { return ((float) getWidth() - 2 * kSide) / kWhites; }
    static float strengthAt (float y, float h)   { return juce::jlimit (0.3f, 1.0f, 0.3f + 0.8f * y / h); }
    float strength (const juce::MouseEvent& e) const   { return strengthAt (e.position.y, (float) getHeight()); }
    int noteAt (juce::Point<float> p) const
    {
        const float w = keyW(), x = p.x - kSide;
        if (p.y < (float) getHeight() * 0.6f)
            for (int i = 0; i < kWhites; ++i)
                if (hasBlack (i) && std::abs (x - (float) (i + 1) * w) < w * 0.3f) return juce::jmin (127, first + whiteNote (i) + 1);
        const int i = (int) std::floor (x / w);
        return juce::isPositiveAndBelow (i, kWhites) ? juce::jmin (127, first + whiteNote (i)) : -1;
    }
    void play (int note, float velocity)
    {
        if (down >= 0) device.audition (down, 0);
        if ((down = note) >= 0) device.audition (note, velocity);
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float w = keyW(), h = r.getHeight();
        auto lit = [&] (int n) { return n < 128 && (n == down || device.noteDown[(size_t) n].load (std::memory_order_relaxed)); };
        for (int i = 0; i < kWhites; ++i)
        {
            const int n = first + whiteNote (i);
            const auto k = juce::Rectangle<float> (kSide + (float) i * w, 2, w - 1.5f, h - 4);
            g.setColour (lit (n) ? tint : juce::Colour (0xffe6ebf0)); g.fillRoundedRectangle (k, 3);
            if (n % 12 == 0) { g.setColour (Theme::bgPanel); g.setFont (uiFont (8.0f)); g.drawText ("C" + juce::String (n / 12 - 1), k.withTop (h - 16), juce::Justification::centred); }
        }
        for (int i = 0; i < kWhites; ++i)
            if (hasBlack (i))
            {
                const int n = first + whiteNote (i) + 1;
                g.setColour (lit (n) ? tint.darker (0.2f) : juce::Colour (0xff14181f));
                g.fillRoundedRectangle (kSide + (float) (i + 1) * w - w * 0.3f, 2, w * 0.6f, h * 0.58f, 2);
            }
        g.setColour (Theme::textMain); g.setFont (uiFont (13.0f, true));
        g.drawText ("<", juce::Rectangle<float> (0, 0, kSide, h), juce::Justification::centred);
        g.drawText (">", juce::Rectangle<float> (r.getRight() - kSide, 0, kSide, h), juce::Justification::centred);
    }
    int first = 36, down = -1;
};

//==============================================================================
/** A shape to drag: attack, decay with sustain, release. */
struct EnvelopeShape
{
    const char *a, *d, *s, *r;
    struct Points { juce::Point<float> start, top, knee, hold, end; };
};

class SynthPicture final : public Picture
{
public:
    SynthPicture (Device& d, juce::Colour t) : Picture (d, t, false)   { setTitle ("Synth"); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (cardAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        active = cardAt (e.position); part = -1;
        if (active == 0) { grab ({ "uni", "det" }); from = { norm ("det"), norm ("uni") }; }
        if (active == 1) { grab ({ "l2", "p2" }); from = { norm ("p2"), norm ("l2") }; }
        if (active == 2) { grab ({ "cut", "res" }); mouseDrag (e); }
        if (active >= 3)
        {
            const auto& env = active == 3 ? kFilterEnv : kAmpEnv;
            const auto p = points (env, inner (active));
            const float x = e.position.x;
            part = x < (p.top.x + p.knee.x) * 0.5f ? 0 : x < (p.hold.x + p.end.x) * 0.5f ? 1 : 2;
            if (part == 0) grab ({ env.a }); else if (part == 1) grab ({ env.d, env.s }); else grab ({ env.r });
            from = { part == 0 ? norm (env.a) : part == 1 ? norm (env.d) : norm (env.r), 0 };
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float dx = (float) e.getDistanceFromDragStartX(), dy = (float) e.getDistanceFromDragStartY();
        if (active == 0 && e.mouseWasDraggedSinceMouseDown()) { putNorm ("det", from.x + dx / 160); put ("uni", 1 + 6 * juce::jlimit (0.0f, 1.0f, from.y - dy / 130)); }
        if (active == 1 && e.mouseWasDraggedSinceMouseDown()) { put ("p2", std::round (-24 + 48 * juce::jlimit (0.0f, 1.0f, from.x + dx / 200))); putNorm ("l2", from.y - dy / 130); }
        if (active == 2) { const auto r = inner (2); putNorm ("cut", (e.position.x - r.getX()) / r.getWidth()); putNorm ("res", (r.getBottom() - e.position.y) / r.getHeight()); }
        if (active >= 3)
        {
            const auto& env = active == 3 ? kFilterEnv : kAmpEnv;
            const auto r = inner (active);
            const float move = dx / (r.getWidth() * 0.28f);
            if (part == 0) putNorm (env.a, from.x + move);
            if (part == 1) { putNorm (env.d, from.x + move); putNorm (env.s, (r.getBottom() - e.position.y) / r.getHeight()); }
            if (part == 2) putNorm (env.r, from.x + move);
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (active >= 0 && active < 2 && ! e.mouseWasDraggedSinceMouseDown())   // a click: the next wave
            setOnce (active == 0 ? "w1" : "w2", (float) ((index (active == 0 ? "w1" : "w2") + 1) % 4));
        active = -1;
        Picture::mouseUp (e);
    }

private:
    static constexpr EnvelopeShape kFilterEnv { "fa", "fd", "fs", "fr" }, kAmpEnv { "aa", "ad", "as", "ar" };
    juce::Rectangle<float> card (int i) const
    {
        const auto r = getLocalBounds().toFloat().reduced (10).withTrimmedTop (16);
        const float half = (r.getHeight() - 8) * 0.5f, w = (r.getWidth() - 16) / 3;
        if (i < 2)  return { r.getX(), r.getY() + (float) i * (half + 8), w, half };
        if (i == 2) return { r.getX() + w + 8, r.getY(), w, r.getHeight() };
        return { r.getX() + 2 * (w + 8), r.getY() + (float) (i - 3) * (half + 8), w, half };
    }
    juce::Rectangle<float> inner (int i) const   { return card (i).reduced (12, 8).withTrimmedTop (i >= 3 ? 22.0f : 16.0f); }
    int cardAt (juce::Point<float> p) const      { for (int i = 0; i < 5; ++i) if (card (i).contains (p)) return i; return -1; }

    EnvelopeShape::Points points (const EnvelopeShape& e, juce::Rectangle<float> r) const
    {
        EnvelopeShape::Points p;
        const float u = r.getWidth() * 0.28f, y = r.getBottom() - norm (e.s) * r.getHeight();
        p.start = r.getBottomLeft();
        p.top   = { r.getX() + 4 + norm (e.a) * u, r.getY() };
        p.knee  = { p.top.x + 4 + norm (e.d) * u, y };
        p.hold  = { p.knee.x + r.getWidth() * 0.1f, y };
        p.end   = { p.hold.x + 4 + norm (e.r) * u, r.getBottom() };
        return p;
    }
    void drawEnvelope (juce::Graphics& g, const EnvelopeShape& e, juce::Rectangle<float> r, juce::Colour c) const
    {
        const auto p = points (e, r);
        juce::Path line; line.startNewSubPath (p.start); line.lineTo (p.top);
        line.quadraticTo (p.top.x + (p.knee.x - p.top.x) * 0.25f, p.knee.y, p.knee.x, p.knee.y); line.lineTo (p.hold);
        line.quadraticTo (p.hold.x + (p.end.x - p.hold.x) * 0.25f, p.end.y, p.end.x, p.end.y);
        area (g, line, r.getBottom(), p.start.x, p.end.x, c);
        for (auto q : { p.top, p.knee, p.end }) handle (g, q);
    }
    static float wave (int kind, float t)
    {
        t -= std::floor (t);
        return kind == 0 ? 2 * t - 1 : kind == 1 ? (t < 0.5f ? 1.0f : -1.0f) : kind == 2 ? 4 * std::abs (t - 0.5f) - 1 : std::sin (t * juce::MathConstants<float>::twoPi);
    }
    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        static const char* names[] = { "OSCILLATOR 1", "OSCILLATOR 2", "FILTER", "FILTER OVER TIME", "VOLUME OVER TIME" };
        for (int i = 0; i < 5; ++i)
        {
            const auto c = card (i);
            g.setColour (Theme::surface.withAlpha (i == active ? 0.95f : 0.6f)); g.fillRoundedRectangle (c, 6);
            g.setColour (Theme::textMuted); g.setFont (uiFont (8.5f, true)); g.drawText (names[i], c.reduced (10, 5).removeFromTop (12), juce::Justification::left);
        }
        for (int o = 0; o < 2; ++o)
        {
            const auto r = inner (o);
            const char* id = o == 0 ? "w1" : "w2";
            const float size = o == 0 ? 1.0f : juce::jmax (0.05f, norm ("l2")), cycles = o == 0 ? 2.0f : 2.0f * std::pow (2.0f, get ("p2") / 12.0f);
            const int copies = o == 0 ? index ("uni") : 1;
            for (int k = copies; --k >= 0;)
            {
                juce::Path p; const float shift = (float) k * (0.01f + 0.05f * norm ("det"));
                for (float x = 0; x <= r.getWidth(); x += 1)
                {
                    const float y = r.getCentreY() - 0.46f * r.getHeight() * size * wave (index (id), x / r.getWidth() * cycles + shift);
                    if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + x, y);
                }
                g.setColour (tint.withAlpha (k == 0 ? 1.0f : 0.3f)); g.strokePath (p, juce::PathStrokeType (k == 0 ? 2.2f : 1.2f));
            }
            g.setColour (Theme::textMain); g.setFont (uiFont (9.0f));
            g.drawText (text (id) + (o == 0 ? (copies > 1 ? "  x" + juce::String (copies) : juce::String()) : "  " + text ("p2")), card (o).reduced (10, 5).removeFromTop (12), juce::Justification::right);
        }
        {
            const auto r = inner (2);
            const int kind = index ("ft");
            const double q = 0.6 + (kind == 1 ? 5.0 : 11.0) * norm ("res") * norm ("res"), f = get ("cut");
            const auto c = Svf::Coefficients::make (kind <= 1 ? Svf::Type::lowPass : kind == 2 ? Svf::Type::bandPass : Svf::Type::highPass, 96000.0, f, q);
            juce::Path p;
            for (float x = 0; x <= r.getWidth(); x += 2)
            {
                const double hz = param ("cut").convertFrom0to1 (x / r.getWidth());
                float db = 20.0f * (float) std::log10 (juce::jmax (1.0e-5, c.magnitudeAt (hz, 96000.0))); if (kind == 1) db *= 2;
                const float y = juce::jmap (juce::jlimit (-48.0f, 30.0f, db), -48.0f, 30.0f, r.getBottom(), r.getY());
                if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + x, y);
            }
            area (g, p, r.getBottom(), r.getX(), r.getRight(), tint);
            const juce::Point<float> h (r.getX() + norm ("cut") * r.getWidth(), r.getBottom() - norm ("res") * r.getHeight());
            handle (g, h); bubble (g, { r.getCentreX(), r.getBottom() - 8 }, text ("ft") + "   " + text ("cut"));
        }
        drawEnvelope (g, kFilterEnv, inner (3), Theme::meterYellow);
        drawEnvelope (g, kAmpEnv, inner (4), Theme::meterGreen);
        hint (g, "Click a wave to change it, drag anything to shape the sound, and play the keys below.");
    }
    int active = -1, part = -1;
    juce::Point<float> from;
};

//==============================================================================
inline bool isSoundFile (const juce::StringArray& files)   { return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }

/** Loads a file into a slot, from a drop or a file window. */
class FileLoader
{
public:
    void open (juce::Component& owner, Device& device, const juce::File& f, int slot)
    {
        if (! device.setMediaFile (f, slot))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, device.getName(), "This audio file can't be read:\n" + f.getFileName());
        owner.repaint();
    }
    void choose (juce::Component& owner, Device& device, const juce::String& title, int slot)
    {
        chooser = std::make_unique<juce::FileChooser> (title, device.getMediaFile (slot).getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, safe = juce::Component::SafePointer<juce::Component> (&owner), &device, slot] (const juce::FileChooser& c)
                              {
                                  if (safe != nullptr && c.getResult() != juce::File()) open (*safe, device, c.getResult(), slot);
                              });
    }
private:
    std::unique_ptr<juce::FileChooser> chooser;
};

class SamplePicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    SamplePicture (Sampler& s, juce::Colour t) : Picture (s, t, true), sampler (s)   { setTitle ("Sample"); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (sampler.getSample() == nullptr || loadBox().contains (e.position)) { loader.choose (*this, sampler, "Load a Sample", 0); return; }
        const float at = e.position.x / (float) getWidth();
        end = std::abs (at - norm ("start")) < std::abs (at - norm ("end")) ? "start" : "end";
        grab ({ end }); mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override   { if (end != nullptr) putNorm (end, e.position.x / (float) getWidth()); }
    void mouseUp (const juce::MouseEvent& e) override     { end = nullptr; Picture::mouseUp (e); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override       { return isSoundFile (f); }
    void fileDragEnter (const juce::StringArray&, int, int) override        { over = true; }
    void fileDragExit (const juce::StringArray&) override                   { over = false; }
    void filesDropped (const juce::StringArray& f, int, int) override       { over = false; loader.open (*this, sampler, juce::File (f[0]), 0); }
private:
    juce::Rectangle<float> loadBox() const   { return { (float) getWidth() - 100, 8, 92, 26 }; }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const auto sample = sampler.getSample();
        const auto file = sampler.getMediaFile();
        if (sample != nullptr)
        {
            const auto [a, b] = sampler.getRange();
            g.setColour (tint.withAlpha (0.12f)); g.fillRect (a * r.getWidth(), 0.0f, (b - a) * r.getWidth(), r.getHeight());
            const float mid = r.getCentreY() + 8, half = r.getHeight() * 0.38f;
            if (sample.get() != peaksOf || (int) peaks.size() != getWidth())
            {
                peaksOf = sample.get(); peaks.clear();
                for (int x = 0; x < getWidth(); ++x)
                {
                    const int from = (int) ((juce::int64) x * sample->length / getWidth());
                    peaks.push_back (sample->audio.findMinMax (0, from, juce::jmin (juce::jmax (1, sample->length / getWidth()), sample->length - from)));
                }
            }
            for (int x = 0; x < getWidth(); ++x)
            {
                const float at = (float) x / r.getWidth();
                g.setColour (at >= a && at <= b ? tint : Theme::border);
                g.drawVerticalLine (x, mid - peaks[(size_t) x].getEnd() * half, mid - peaks[(size_t) x].getStart() * half + 1);
            }
            for (float x : { norm ("start"), norm ("end") })
            {
                g.setColour (juce::Colours::white); g.fillRect (juce::jlimit (1.0f, r.getWidth() - 3, x * r.getWidth()) - 1, 0.0f, 2.0f, r.getHeight());
                handle (g, { juce::jlimit (12.0f, r.getWidth() - 12, x * r.getWidth()), r.getBottom() - 18 });
            }
            hint (g, file.getFileName() + "     Drag the ends to choose the part that plays.");
        }
        else
        {
            g.setColour (over ? tint : Theme::textMain); g.setFont (uiFont (15.0f, true));
            g.drawText (file != juce::File() ? "Missing: " + file.getFileName() : "Drop a sound here", r.withTrimmedBottom (24), juce::Justification::centred);
            g.setColour (Theme::textMuted); g.setFont (uiFont (10.0f)); g.drawText ("or click to choose one", r.withTrimmedTop (28), juce::Justification::centred);
        }
        g.setColour (Theme::surface); g.fillRoundedRectangle (loadBox(), 5); g.setColour (Theme::textMain); g.setFont (uiFont (9.5f, true)); g.drawText ("Load...", loadBox(), juce::Justification::centred);
        if (over) { g.setColour (tint); g.drawRect (r, 3); }
    }
    Sampler& sampler;
    FileLoader loader;
    const char* end = nullptr;
    const void* peaksOf = nullptr;
    std::vector<juce::Range<float>> peaks;
    bool over = false;
};

//==============================================================================
class PadsPicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    PadsPicture (Drums& d, juce::Colour t) : Picture (d, t, true), drums (d)
    {
        setTitle ("Drum pads");
        for (int i = 0; i < Drums::numPieces; ++i) hits[(size_t) i] = count (i);
    }
    std::vector<juce::RangedAudioParameter*> getSelectedControls() override
    {
        const juce::String id ("d" + juce::String (selected));
        return { drums.findParameter (id + "l"), drums.findParameter (id + "t"), drums.findParameter (id + "d") };
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = padAt (e.position);
        if (i < 0) return;
        if (std::exchange (selected, i) != i && onSelection) onSelection();
        if (e.mods.isPopupMenu()) { menu (i); return; }
        const auto r = pad (i);
        drums.audition (Drums::kNotes[i], juce::jlimit (0.35f, 1.0f, 1.1f - 0.75f * (e.position.y - r.getY()) / r.getHeight()));
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override       { return isSoundFile (f); }
    void fileDragMove (const juce::StringArray&, int x, int y) override     { over = padAt ({ (float) x, (float) y }); }
    void fileDragExit (const juce::StringArray&) override                   { over = -1; }
    void filesDropped (const juce::StringArray& f, int x, int y) override
    {
        over = -1;
        if (const int i = padAt ({ (float) x, (float) y }); i >= 0) loader.open (*this, drums, juce::File (f[0]), i);
    }
private:
    juce::Rectangle<float> pad (int i) const
    {
        // Laid out about as a kit is: metal above, drums below.
        static constexpr int kOrder[] = { Drums::crash, Drums::closedHat, Drums::openHat, Drums::ride, Drums::china, Drums::kick, Drums::snare, Drums::clap, Drums::highTom, Drums::lowTom };
        int place = 0; while (kOrder[place] != i) ++place;
        const auto r = getLocalBounds().toFloat().reduced (10).withTrimmedTop (18);
        const float w = (r.getWidth() - 32) / 5, h = (r.getHeight() - 8) / 2;
        return { r.getX() + (float) (place % 5) * (w + 8), r.getY() + (float) (place / 5) * (h + 8), w, h };
    }
    int padAt (juce::Point<float> p) const   { for (int i = 0; i < Drums::numPieces; ++i) if (pad (i).contains (p)) return i; return -1; }
    int count (int piece) const
    {
        int n = 0;
        for (int k = 35; k <= 59; ++k) if (Drums::pieceFor (k) == piece) n += drums.noteHits[(size_t) k].load (std::memory_order_relaxed);
        return n;
    }
    void menu (int i)
    {
        juce::PopupMenu m;
        m.addItem (1, "Load Your Own Sound...");
        m.addItem (2, "Back to the Kit's Sound", drums.getMediaFile (i) != juce::File());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe = juce::Component::SafePointer<PadsPicture> (this), i] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->loader.choose (*safe, safe->drums, juce::String ("Load a Sound for ") + Drums::kNames[i], i);
            if (r == 2) safe->drums.setMediaFile ({}, i);
        });
    }
    void tick() override
    {
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const int now = count (i);
            glow[(size_t) i] = std::exchange (hits[(size_t) i], now) != now ? 1.0f : glow[(size_t) i] * 0.82f;
        }
    }
    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const auto r = pad (i);
            const float lit = glow[(size_t) i];
            const bool own = drums.getMediaFile (i) != juce::File();
            const bool metal = i == Drums::crash || i == Drums::ride || i == Drums::china || i == Drums::closedHat || i == Drums::openHat;
            g.setGradientFill (juce::ColourGradient::vertical (Theme::surface.brighter (0.12f), r.getY(), Theme::surface.darker (0.25f), r.getBottom()));
            g.fillRoundedRectangle (r, 9);

            // What it is, drawn: a cymbal or a drum from above.
            const auto c = r.getCentre().translated (0, -9);
            const float size = juce::jmin (r.getWidth(), r.getHeight()) * (i == Drums::kick || i == Drums::crash || i == Drums::ride ? 0.58f : 0.48f);
            const auto body = juce::Rectangle<float> (size, size).withCentre (c);
            const auto paint = metal ? juce::Colour (0xffd6a84b) : juce::Colour (0xffe2e8f0);
            g.setColour (paint.withAlpha (0.18f + 0.5f * lit)); g.fillEllipse (body.expanded (6 * lit));
            g.setColour (paint.interpolatedWith (tint, 0.25f + lit * 0.5f)); g.drawEllipse (body.expanded (6 * lit), metal ? 1.5f : 4.0f);
            if (metal) { g.setColour (paint.withAlpha (0.4f)); g.drawEllipse (body.reduced (size * 0.17f), 1); g.drawEllipse (body.reduced (size * 0.3f), 1); g.fillEllipse (body.reduced (size * 0.42f)); }
            else       { g.setColour (paint.withAlpha (0.35f)); g.fillEllipse (body.reduced (size * 0.38f)); }

            g.setColour (Theme::textMain); g.setFont (uiFont (9.5f, true));
            g.drawFittedText (Drums::kNames[i], r.withTop (r.getBottom() - (own ? 31.0f : 21.0f)).withHeight (15).toNearestInt(), juce::Justification::centred, 1);
            if (own)
            {
                g.setColour (drums.isMissing (i) ? Theme::meterRed : tint); g.setFont (uiFont (8.0f));
                g.drawFittedText ((drums.isMissing (i) ? "Missing: " : "") + drums.getMediaFile (i).getFileNameWithoutExtension(), r.withTop (r.getBottom() - 17).withHeight (13).reduced (6, 0).toNearestInt(), juce::Justification::centred, 1);
            }
            g.setColour (i == over || i == selected ? tint : Theme::border); g.drawRoundedRectangle (r.reduced (0.75f), 9, i == over || i == selected ? 2.5f : 1.0f);
        }
        hint (g, "Click a pad to play it, higher is harder. Drop your own sound on it, or right-click.");
    }
    Drums& drums;
    FileLoader loader;
    std::array<int, Drums::numPieces> hits {};
    std::array<float, Drums::numPieces> glow {};
    int selected = 0, over = -1;
};

//==============================================================================
/** Pedals, the amp and a cabinet with a microphone in front of it. */
class AmpPicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    AmpPicture (Amp& a, juce::Colour t) : Picture (a, t, true), amp (a)   { setTitle ("Amp and cabinet"); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (pedal (0).contains (e.position) || pedal (1).contains (e.position) || cabinet().contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        what = pedal (0).contains (e.position) ? 0 : pedal (1).contains (e.position) ? 1 : cabinet().contains (e.position) ? 2 : -1;
        if (what == 0 || what == 1) { id = what == 0 ? "gthr" : "bdrv"; grab ({ id }); from = norm (id); }
        if (what == 2)
        {
            if (index ("cab") == Amp::ownCab && (! amp.hasOwnCab() || e.mods.isPopupMenu())) { what = -1; loader.choose (*this, amp, "Load a Cabinet Impulse Response", 0); return; }
            if (hasMic()) { grab ({ "mic", "dist" }); mouseDrag (e); } else what = -1;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if ((what == 0 || what == 1) && e.mouseWasDraggedSinceMouseDown()) putNorm (id, from - (float) e.getDistanceFromDragStartY() / 180.0f);
        if (what == 2) { const auto s = speaker(); putNorm ("mic", std::abs (e.position.x - s.getCentreX()) / (s.getWidth() * 0.5f)); putNorm ("dist", (e.position.y - s.getCentreY()) / (s.getHeight() * 0.62f)); }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int was = std::exchange (what, -1);
        Picture::mouseUp (e);
        if ((was == 0 || was == 1) && ! e.mouseWasDraggedSinceMouseDown()) { const char* on = was == 0 ? "gon" : "bon"; setOnce (on, isOn (on) ? 0.0f : 1.0f); }
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override       { return isSoundFile (f); }
    void filesDropped (const juce::StringArray& f, int, int) override       { loader.open (*this, amp, juce::File (f[0]), 0); if (amp.hasOwnCab()) setOnce ("cab", (float) Amp::ownCab); }

private:
    bool hasMic() const   { return index ("cab") < Amp::ownCab; }
    juce::Rectangle<float> pedal (int i) const   { return { 18.0f + (float) i * 104.0f, 40, 92, (float) getHeight() - 62 }; }
    juce::Rectangle<float> head() const          { return { 236, 40, (float) getWidth() - 236 - (float) getHeight() - 34, (float) getHeight() - 62 }; }
    juce::Rectangle<float> cabinet() const       { return { (float) getWidth() - (float) getHeight() - 14, 30, (float) getHeight(), (float) getHeight() - 42 }; }
    juce::Rectangle<float> speaker() const       { const auto c = cabinet(); return juce::Rectangle<float> (c.getHeight() * 0.74f, c.getHeight() * 0.74f).withCentre (c.getCentre().translated (0, -6)); }

    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        static const juce::Colour bodies[] = { juce::Colour (0xff3b4252), juce::Colour (0xff2f855a) };
        for (int i = 0; i < 2; ++i)
        {
            const auto r = pedal (i);
            const bool on = isOn (i == 0 ? "gon" : "bon");
            g.setGradientFill (juce::ColourGradient::vertical (bodies[i].brighter (0.2f), r.getY(), bodies[i].darker (0.5f), r.getBottom())); g.fillRoundedRectangle (r, 9);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r, 9, 1.5f);
            const auto led = juce::Rectangle<float> (9, 9).withCentre ({ r.getCentreX(), r.getY() + 13 });
            if (on) { g.setColour (Theme::meterRed.withAlpha (0.35f)); g.fillEllipse (led.expanded (5)); }
            g.setColour (on ? Theme::meterRed.brighter (0.3f) : juce::Colour (0xff3a1a1a)); g.fillEllipse (led);
            const char* p = i == 0 ? "gthr" : "bdrv";
            const auto knob = juce::Rectangle<float> (38, 38).withCentre ({ r.getCentreX(), r.getY() + 46 });
            const float a = juce::degreesToRadians (-140.0f + 280.0f * norm (p));
            g.setColour (juce::Colour (0xff11141a)); g.fillEllipse (knob); g.setColour (juce::Colours::white);
            g.drawLine ({ knob.getCentre().getPointOnCircumference (6, a), knob.getCentre().getPointOnCircumference (17, a) }, 2.5f);
            g.setFont (uiFont (8.5f)); g.drawText (i == 0 ? text (p) : "Drive " + text (p).upToFirstOccurrenceOf (".", false, false), r.withTop (r.getY() + 68).withHeight (14), juce::Justification::centred);
            g.setFont (uiFont (12.0f, true)); g.drawText (i == 0 ? "GATE" : "BOOST", r.withTop (r.getY() + 84).withHeight (18), juce::Justification::centred);
            const auto foot = juce::Rectangle<float> (26, 26).withCentre ({ r.getCentreX(), r.getBottom() - 20 });
            g.setColour (juce::Colour (0xffb8c0cc)); g.fillEllipse (foot); g.setColour (juce::Colour (0xff6b7280)); g.drawEllipse (foot.reduced (4), 1.5f);
        }

        // The amp: lights up with the signal.
        const auto h = head();
        const float heat = juce::jlimit (0.0f, 1.0f, 1.0f + gainToDb (device.moments[(size_t) ((device.momentPos.load() - 1) & (Device::kMoments - 1))].out.load()) / 40.0f);
        g.setColour (juce::Colour (0xff15181e)); g.fillRoundedRectangle (h, 9);
        g.setColour (juce::Colour (0xffcbd5e0).withAlpha (0.6f)); g.drawRoundedRectangle (h.reduced (4), 7, 1.2f);
        const auto window = h.reduced (16, 14).withTrimmedBottom (30);
        g.setColour (juce::Colour (0xff0a0c10)); g.fillRoundedRectangle (window, 5);
        const int tubes = juce::jmax (2, (int) (window.getWidth() / 34));
        for (int i = 0; i < tubes; ++i)
        {
            const auto t = juce::Rectangle<float> (17, window.getHeight() * 0.68f).withCentre ({ window.getX() + window.getWidth() * ((float) i + 0.5f) / (float) tubes, window.getCentreY() + 4 });
            const auto glow = juce::Colour (0xffff8c32).withAlpha (0.2f + 0.35f * norm ("gain") + 0.45f * heat);
            g.setGradientFill (juce::ColourGradient (glow, t.getCentre(), glow.withAlpha (0.0f), t.getCentre().translated (0, t.getHeight() * 0.75f), true)); g.fillRect (t.expanded (13, 10));
            g.setColour (juce::Colours::white.withAlpha (0.16f)); g.fillRoundedRectangle (t, 8); g.setColour (glow.withAlpha (0.9f)); g.fillRoundedRectangle (t.reduced (6, 9), 2);
        }
        g.setColour (tint); g.setFont (uiFont (14.0f, true)); g.drawFittedText (text ("model").toUpperCase(), h.withTop (h.getBottom() - 38).withHeight (26).reduced (10, 0).toNearestInt(), juce::Justification::centred, 1);

        // The cabinet and its microphone.
        const auto c = cabinet(), s = speaker();
        const int box = index ("cab");
        g.setColour (box == Amp::noCab ? Theme::surface.withAlpha (0.4f) : juce::Colour (0xff1a1d23)); g.fillRoundedRectangle (c, 8);
        if (box != Amp::noCab)
        {
            juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (c.reduced (6).toNearestInt());
            g.setColour (juce::Colours::white.withAlpha (0.045f));
            for (float x = c.getX() - c.getHeight(); x < c.getRight(); x += 6) { g.drawLine (x, c.getY(), x + c.getHeight(), c.getBottom()); g.drawLine (x + c.getHeight(), c.getY(), x, c.getBottom()); }
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillEllipse (s);
            const float move = 1.0f + 0.02f * heat;
            for (float k : { 0.94f, 0.72f, 0.52f }) { g.setColour (juce::Colour (0xff5a6473).withAlpha (0.6f)); g.drawEllipse (s.withSizeKeepingCentre (s.getWidth() * k * move, s.getHeight() * k * move), 1.5f); }
            g.setColour (juce::Colour (0xff3b4350)); g.fillEllipse (s.withSizeKeepingCentre (s.getWidth() * 0.28f * move, s.getHeight() * 0.28f * move));
        }
        g.setColour (Theme::border); g.drawRoundedRectangle (c, 8, 1.5f);
        if (hasMic())
        {
            const juce::Point<float> m (s.getCentreX() + norm ("mic") * s.getWidth() * 0.5f, s.getCentreY() + norm ("dist") * s.getHeight() * 0.62f);
            g.setColour (juce::Colour (0xffd1d5db)); g.fillRoundedRectangle (juce::Rectangle<float> (15, 26).withCentre (m.translated (0, 9)), 5);
            g.setColour (tint); g.fillEllipse (juce::Rectangle<float> (18, 18).withCentre (m)); g.setColour (juce::Colours::white); g.drawEllipse (juce::Rectangle<float> (18, 18).withCentre (m), 1.5f);
        }
        juce::String below = text ("cab");
        if (box == Amp::ownCab) below = amp.hasOwnCab() ? amp.getMediaFile().getFileNameWithoutExtension() : amp.getMediaFile() != juce::File() ? "Missing: " + amp.getMediaFile().getFileName() : juce::String ("Click to load an IR");
        else if (hasMic()) below << (norm ("mic") < 0.33f ? ": bright" : norm ("mic") < 0.66f ? ": balanced" : ": dark");
        g.setColour (Theme::textMain); g.setFont (uiFont (9.5f, true)); g.drawFittedText (below, c.withTop (c.getBottom() - 19).withHeight (15).toNearestInt(), juce::Justification::centred, 1);
        hint (g, "Click a pedal to switch it on, drag it to adjust it. Drag the mic across the speaker: middle is bright, edge is dark.");
    }
    Amp& amp;
    FileLoader loader;
    int what = -1;
    const char* id = "gthr";
    float from = 0;
};

//==============================================================================
class TunerPicture final : public Picture
{
public:
    TunerPicture (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Tuner"); }
private:
    void tick() override
    {
        if (++turn % 2) return;
        // Every second sample is enough up to the highest string, and four times less work.
        const int head = device.scopePos.load (std::memory_order_acquire), size = Device::kScopeSize, half = size / 2;
        const int by = device.getSampleRate() > 70000 ? 1 : 2;   // at high rates the window is already short
        juce::ignoreUnused (half);
        data.clear();
        for (int i = 0; i + by <= size; i += by)
        {
            float x = 0; for (int k = 0; k < by; ++k) x += device.scope[(size_t) ((head + i + k) & (size - 1))].load (std::memory_order_relaxed);
            data.push_back (x / (float) by);
        }
        const float hz = Tuner::findPitch (data.data(), (int) data.size(), device.getSampleRate() / by);
        if (hz <= 0) { if (++quiet > 20) heard = 0; return; }
        quiet = 0;
        const float note = 69.0f + 12.0f * std::log2 (hz / get ("a4"));
        heard = heard > 0 && std::abs (note - heard) < 0.6f ? heard + 0.3f * (note - heard) : note;
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const auto& strings = Tuner::tunings()[(size_t) juce::jlimit (0, (int) Tuner::tunings().size() - 1, index ("tun"))].strings;
        int target = juce::roundToInt (heard);
        if (heard > 0 && ! strings.empty())
            for (int best = 999; int s : strings) if (std::abs ((float) s - heard) < (float) best * 0.001f || best == 999) { best = (int) (std::abs ((float) s - heard) * 1000); target = s; }
        const float cents = heard > 0 ? (heard - (float) target) * 100.0f : 0;
        const bool good = heard > 0 && std::abs (cents) < 4;
        const auto c = heard <= 0 ? Theme::textMuted : good ? Theme::meterGreen : std::abs (cents) < 15 ? Theme::meterYellow : Theme::meterRed;

        const juce::Point<float> foot (r.getCentreX(), r.getBottom() + 60);
        const float reach = r.getHeight() + 14;
        for (int k = -50; k <= 50; k += 5)
        {
            const float a = juce::degreesToRadians ((float) k * 0.9f);
            g.setColour (std::abs (k) <= 5 ? Theme::meterGreen : Theme::border.brighter (0.3f));
            g.drawLine ({ foot.getPointOnCircumference (reach, a), foot.getPointOnCircumference (reach - (k % 25 == 0 ? 20.0f : 11.0f), a) }, k % 25 == 0 ? 3.0f : 1.5f);
        }
        if (heard > 0)
        {
            const float a = juce::degreesToRadians (juce::jlimit (-52.0f, 52.0f, cents) * 0.9f);
            g.setColour (c); g.drawLine ({ foot.getPointOnCircumference (reach * 0.55f, a), foot.getPointOnCircumference (reach - 4, a) }, 4.0f);
        }
        g.setColour (c); g.setFont (uiFont (54.0f, true));
        g.drawText (heard > 0 ? juce::MidiMessage::getMidiNoteName (target, true, false, 4) : "-", r.withTrimmedTop (r.getHeight() * 0.34f).withHeight (72), juce::Justification::centred);
        g.setFont (uiFont (12.0f, true));
        g.drawText (heard <= 0 ? "Play one string" : good ? "In tune" : juce::String (std::abs (cents), 0) + (std::abs (cents) > 100 ? " cents " : " cents ") + (cents < 0 ? "flat: tighten" : "sharp: loosen"),
                    r.withTop (r.getBottom() - 74).withHeight (20), juce::Justification::centred);
        const float w = 46, gap = 8, all = (float) strings.size() * (w + gap) - gap;
        for (size_t i = 0; i < strings.size(); ++i)
        {
            const auto b = juce::Rectangle<float> (r.getCentreX() - all * 0.5f + (float) i * (w + gap), r.getBottom() - 42, w, 28);
            const bool now = heard > 0 && strings[i] == target;
            g.setColour (now ? c.withAlpha (0.9f) : Theme::surface); g.fillRoundedRectangle (b, 6);
            g.setColour (now ? Theme::bgBase : Theme::textMain); g.setFont (uiFont (10.5f, true)); g.drawText (juce::MidiMessage::getMidiNoteName (strings[i], true, true, 4), b, juce::Justification::centred);
        }
    }
    std::vector<float> data;
    float heard = 0;
    int turn = 0, quiet = 0;
};
}
