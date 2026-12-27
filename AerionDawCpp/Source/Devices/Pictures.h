#pragma once
#include "Effects.h"
#include "Instruments.h"
#include "Guitar.h"
#include "Hardware.h"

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
        Hardware::glass (g, r, Theme::radiusL);
    }

    void mouseUp (const juce::MouseEvent&) override   { release(); }

protected:
    virtual void draw (juce::Graphics&, juce::Rectangle<float>) = 0;
    virtual void tick() {}
    /** For a picture that moves only now and then. */
    virtual bool isMoving()   { return alwaysMoving; }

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
        g.setFont (uiFont (9.5f));
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawText (s, getLocalBounds().reduced (12, 7).translated (0, 1), juce::Justification::topLeft);
        g.setColour (Theme::textMain.withAlpha (isMouseOver (true) ? 1.0f : 0.8f)); g.drawText (s, getLocalBounds().reduced (12, 7), juce::Justification::topLeft);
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
        if (std::exchange (seen, now) != now || isMoving()) repaint();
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
/** Keys to play with the mouse; they light up for notes from anywhere. With
    wheels: pitch, which springs back, and modulation. */
class Keys final : public Picture
{
public:
    Keys (Device& d, juce::Colour t, bool withWheels) : Picture (d, t, true), wheels (withWheels), first (juce::String (d.info.id) == "bass" ? 24 : 36)   { setTitle ("Keyboard"); }
    ~Keys() override   { play (-1, 0); if (bend != 0) device.audition (Device::kPitchWheel, 0); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        wheel = -1;
        for (int i = 0; wheels && i < 2; ++i) if (slot (i).expanded (4).contains (e.position)) { wheel = i; mouseDrag (e); return; }
        const float x = e.position.x - left();
        if (x < 0) return;
        if (x < kSide)                                    { first = juce::jmax (0, first - 12); return; }
        if (e.position.x > (float) getWidth() - kSide)    { first = juce::jmin (84, first + 12); return; }
        play (noteAt (e.position), strength (e));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (wheel >= 0)
        {
            const auto r = slot (wheel);
            const float v = juce::jlimit (0.0f, 1.0f, (r.getBottom() - 8 - e.position.y) / (r.getHeight() - 16));
            if (wheel == 0) device.audition (Device::kPitchWheel, bend = 2 * v - 1); else device.audition (Device::kModWheel, mod = v);
            return;
        }
        if (down >= 0) if (const int n = noteAt (e.position); n >= 0 && n != down) play (n, strength (e));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        play (-1, 0);
        if (std::exchange (wheel, -1) == 0) device.audition (Device::kPitchWheel, bend = 0);
    }

private:
    static constexpr float kSide = 24.0f;
    static constexpr int kWhites = 28;   // four octaves
    float left() const   { return wheels ? 74.0f : 0.0f; }
    juce::Rectangle<float> slot (int i) const   { return { 10.0f + (float) i * 32, 6, 22, (float) getHeight() - 12 }; }
    static int whiteNote (int i)   { static constexpr int s[] = { 0, 2, 4, 5, 7, 9, 11 }; return i / 7 * 12 + s[i % 7]; }
    static bool hasBlack (int i)   { const int k = i % 7; return k != 2 && k != 6; }
    float keyW() const             { return ((float) getWidth() - left() - 2 * kSide) / kWhites; }
    float strength (const juce::MouseEvent& e) const   { return juce::jlimit (0.3f, 1.0f, 0.3f + 0.8f * e.position.y / (float) getHeight()); }
    int noteAt (juce::Point<float> p) const
    {
        const float w = keyW(), x = p.x - left() - kSide;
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
        g.fillAll (juce::Colour (0xff0b0c0f));
        const float w = keyW(), h = r.getHeight(), x0 = left() + kSide;
        for (int i = 0; wheels && i < 2; ++i)
        {
            const auto s = slot (i);
            g.setColour (juce::Colours::black); g.fillRoundedRectangle (s, 5);
            const auto face = s.reduced (3, 2);
            auto roll = juce::ColourGradient::vertical (juce::Colour (0xff0e1013), face.getY(), juce::Colour (0xff0a0b0d), face.getBottom()); roll.addColour (0.45, juce::Colour (0xff4a515d));
            g.setGradientFill (roll); g.fillRoundedRectangle (face, 4);
            const float at = i == 0 ? 0.5f + 0.5f * bend : mod, y = face.getBottom() - 8 - at * (face.getHeight() - 16);
            for (float k = -6; k <= 6; ++k) if (const float ly = y + k * 9; face.reduced (0, 2).contains (face.getCentreX(), ly)) { g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (face.getX(), ly, face.getWidth(), 1.6f); }
            g.setColour (tint); g.fillRoundedRectangle (face.getX() + 1, y - 2, face.getWidth() - 2, 4, 1.5f);
        }
        auto lit = [&] (int n) { return n < 128 && (n == down || device.noteDown[(size_t) n].load (std::memory_order_relaxed)); };
        for (int i = 0; i < kWhites; ++i)
        {
            const int n = first + whiteNote (i);
            const bool on = lit (n);
            const auto k = juce::Rectangle<float> (x0 + (float) i * w, -3, w - 1.2f, h - (on ? 1.0f : 3.0f));
            g.setColour (juce::Colours::black); g.fillRoundedRectangle (k.translated (0, 2), 3);
            auto ivory = juce::ColourGradient::vertical (juce::Colour (0xffb9b7b0), 0, juce::Colour (0xfff7f5ef), h); ivory.addColour (0.18, juce::Colour (0xffe9e7e0));
            g.setGradientFill (ivory); g.fillRoundedRectangle (k, 3);
            if (on) { g.setGradientFill (juce::ColourGradient::vertical (tint.withAlpha (0.25f), 0, tint.withAlpha (0.85f), h)); g.fillRoundedRectangle (k, 3); }
            else    { g.setColour (juce::Colour (0xffc9c6bd)); g.fillRect (k.getX() + 1, k.getBottom() - 4, k.getWidth() - 2, 3.0f); }
            if (n % 12 == 0) { g.setColour (juce::Colour (0xff4c4f55)); g.setFont (uiFont (8.0f)); g.drawText ("C" + juce::String (n / 12 - 1), k.withTop (h - 20), juce::Justification::centred); }
        }
        for (int i = 0; i < kWhites; ++i)
            if (hasBlack (i))
            {
                const int n = first + whiteNote (i) + 1;
                const bool on = lit (n);
                const auto k = juce::Rectangle<float> (x0 + (float) (i + 1) * w - w * 0.3f, -3, w * 0.6f, h * 0.60f + (on ? 3.0f : 0.0f));
                g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (k.translated (2, 3), 2.5f);
                g.setColour (juce::Colour (0xff08090b)); g.fillRoundedRectangle (k, 2.5f);
                Hardware::vertical (g, juce::Colour (0xff1c1f24), on ? tint.darker (0.3f) : juce::Colour (0xff3d434d), k); g.fillRoundedRectangle (k.reduced (2, 0).withTrimmedBottom (6), 2);
            }
        for (float x : { left(), r.getRight() - kSide })
        {
            const auto b = juce::Rectangle<float> (x + 2, 4, kSide - 5, h - 8);
            Hardware::vertical (g, juce::Colour (0xff353b46), juce::Colour (0xff181b21), b); g.fillRoundedRectangle (b, 4);
            g.setColour (Theme::textMain); g.setFont (uiFont (12.0f, true)); g.drawText (x > left() ? ">" : "<", b, juce::Justification::centred);
        }
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.6f), 0, juce::Colours::transparentBlack, 9)); g.fillRect (left(), 0.0f, r.getWidth(), 9.0f);
    }
    const bool wheels;
    int first, down = -1, wheel = -1;
    float bend = 0, mod = 0;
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
/** The drum kit in its room, or the pads of the electronic kit. */
class KitPicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    KitPicture (Drums& d, juce::Colour t) : Picture (d, t, false), drums (d)
    {
        setTitle ("Drum kit");
        for (int i = 0; i < Drums::numPieces; ++i) hits[(size_t) i] = count (i);
    }
    std::vector<juce::RangedAudioParameter*> getSelectedControls() override
    {
        const juce::String id ("d" + juce::String (selected));
        return { drums.findParameter (id + "l"), drums.findParameter (id + "t"), drums.findParameter (id + "d") };
    }
    void mouseMove (const juce::MouseEvent& e) override   { setHover (pieceAt (e.position)); }
    void mouseExit (const juce::MouseEvent&) override     { setHover (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = pieceAt (e.position);
        if (i < 0) return;
        if (std::exchange (selected, i) != i && onSelection) onSelection();
        repaint();
        if (e.mods.isPopupMenu()) { menu (i); return; }
        // Harder towards the edge of a chip's or pad's top, and in the middle of a drum.
        const auto r = electronic() ? pad (i) : chip (i);
        drums.audition (Drums::kNotes[i], r.contains (e.position) ? juce::jlimit (0.35f, 1.0f, 1.1f - 0.75f * (e.position.y - r.getY()) / r.getHeight()) : 0.88f);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override       { return isSoundFile (f); }
    void fileDragMove (const juce::StringArray&, int x, int y) override     { setHover (pieceAt ({ (float) x, (float) y })); }
    void fileDragExit (const juce::StringArray&) override                   { setHover (-1); }
    void filesDropped (const juce::StringArray& f, int x, int y) override
    {
        setHover (-1);
        if (const int i = pieceAt ({ (float) x, (float) y }); i >= 0) loader.open (*this, drums, juce::File (f[0]), i);
    }
private:
    static constexpr int kOrder[Drums::numPieces] = { Drums::kick, Drums::snare, Drums::rimshot, Drums::sideStick, Drums::closedHat, Drums::openHat, Drums::footHat, Drums::highTom, Drums::midTom, Drums::lowTom,
                                                      Drums::crash, Drums::ride, Drums::rideBell, Drums::china, Drums::clap };
    static constexpr float kChips = 44.0f;
    bool electronic() const   { return index ("kit") == Drums::electronic; }
    float floorY() const      { return ((float) getHeight() - kChips) * 0.70f; }

    // The scene is laid out for 900 x 356 and moved as one.
    juce::AffineTransform scene() const   { const float k = juce::jmin ((float) getWidth() / 900.0f, ((float) getHeight() - kChips) / 356.0f); return juce::AffineTransform::scale (k).translated (((float) getWidth() - 900 * k) * 0.5f, ((float) getHeight() - kChips - 356 * k) * 0.5f); }
    juce::Colour shell() const                { return index ("kit") == Drums::metal ? juce::Colour (0xff2b2f38) : juce::Colour (0xff8e1f1c); }
    Hardware::Drum drum (int p) const
    {
        switch (p)
        {
            case Drums::highTom: return { { 512, 112 }, 50, 19, 58, shell() };
            case Drums::midTom:  return { { 390, 112 }, 54, 20, 64, shell() };
            case Drums::lowTom:  return { { 250, 194 }, 70, 24, 94, shell() };
            default:             return { { 634, 192 }, 60, 20, 36, juce::Colour (0xff9aa3ae), true };
        }
    }
    Hardware::Cymbal cymbal (int p) const
    {
        const auto bronze = index ("kit") == Drums::metal ? juce::Colour (0xffc99b45) : juce::Colour (0xffb98a3a);
        switch (p)
        {
            case Drums::crash: return { { 640, 62 }, 92, 20, -0.13f, bronze };
            case Drums::ride:  return { { 254, 84 }, 100, 24, 0.12f, bronze.darker (0.12f) };
            case Drums::china: return { { 96, 74 }, 74, 17, 0.20f, bronze.brighter (0.1f), true };
            default:           return { { 772, 158 }, 62, 13, -0.03f, bronze.brighter (0.08f) };
        }
    }
    static constexpr float kKickR = 84.0f;
    static juce::Point<float> kick()   { return { 450, 254 }; }

    juce::Rectangle<float> chip (int piece) const
    {
        int place = 0; while (kOrder[place] != piece) ++place;
        const float w = ((float) getWidth() - 16) / (float) Drums::numPieces;
        return { 8 + (float) place * w + 1.5f, (float) getHeight() - kChips + 3, w - 3, kChips - 10 };
    }
    juce::Rectangle<float> pad (int piece) const
    {
        int place = 0; while (kOrder[place] != piece) ++place;
        const auto r = getLocalBounds().toFloat().reduced (14).withTrimmedTop (18);
        const float w = (r.getWidth() - 40) / 5, h = (r.getHeight() - 20) / 3;
        return { r.getX() + (float) (place % 5) * (w + 10), r.getY() + (float) (place / 5) * (h + 10), w, h };
    }
    int pieceAt (juce::Point<float> at) const
    {
        for (int i = 0; i < Drums::numPieces; ++i) if ((electronic() ? pad (i) : chip (i)).contains (at)) return i;
        if (electronic() || at.y > (float) getHeight() - kChips) return -1;
        const auto p = at.transformedBy (scene().inverted());
        // Front to back.
        for (int c : { Drums::crash, Drums::closedHat, Drums::china }) if (cymbal (c).has (p)) return c == Drums::closedHat && p.y > cymbal (c).centre.y + 7 ? Drums::openHat : c;
        if (cymbal (Drums::ride).bellHas (p)) return Drums::rideBell;
        if (cymbal (Drums::ride).has (p)) return Drums::ride;
        if (const auto s = drum (Drums::snare); s.has (p)) return s.headHas (p) ? Drums::snare : p.x < s.top.x ? Drums::rimshot : Drums::sideStick;
        for (int d : { Drums::lowTom, Drums::highTom, Drums::midTom }) if (drum (d).has (p)) return d;
        if (p.getDistanceFrom (kick()) < kKickR + 8) return Drums::kick;
        if (juce::Rectangle<float> (744, 288, 56, 52).contains (p)) return Drums::footHat;
        return -1;
    }
    void setHover (int i)
    {
        if (std::exchange (over, i) == i) return;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    int count (int piece) const
    {
        int n = 0;
        for (int k = 35; k <= 59; ++k) if (Drums::pieceFor (k) == piece) n += drums.noteHits[(size_t) k].load (std::memory_order_relaxed);
        return n;
    }
    void menu (int i)
    {
        juce::PopupMenu m;
        m.addSectionHeader (Drums::kNames[i]);
        m.addItem (1, "Load Your Own Sound...");
        m.addItem (2, "Back to the Kit's Sound", drums.getMediaFile (i) != juce::File());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe = juce::Component::SafePointer<KitPicture> (this), i] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->loader.choose (*safe, safe->drums, juce::String ("Load a Sound for ") + Drums::kNames[i], i);
            if (r == 2) { safe->drums.setMediaFile ({}, i); safe->repaint(); }
        });
    }
    void tick() override
    {
        moving = false;
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const auto k = (size_t) i;
            const int now = count (i);
            if (std::exchange (hits[k], now) != now) { glow[k] = 1; since[k] = 0; }
            else { glow[k] *= 0.80f; ++since[k]; }
            moving = moving || since[k] < (Drums::isMetal (i) ? 50 : 14);
        }
    }
    bool isMoving() override   { return moving || std::exchange (wasMoving, moving); }

    float lit (int p) const    { return glow[(size_t) p]; }
    float swing (int p, float most) const
    {
        const float t = (float) since[(size_t) p] / 30.0f;
        return t > 1.7f ? 0.0f : most * std::exp (-2.6f * t) * std::sin (t * 15.0f);
    }

    void drawKick (juce::Graphics& g) const
    {
        const auto c = kick(); const float r = kKickR;
        const auto paint = shell();
        // The shell goes back into the room; its top shows.
        juce::Path back; back.addEllipse (juce::Rectangle<float> (r * 1.86f, r * 1.86f).withCentre (c.translated (0, -20)));
        g.setGradientFill (Hardware::Drum::round (paint, c.x, r, 0.7f)); g.fillPath (back);
        for (float s : { -1.0f, 1.0f }) Hardware::chrome (g, { c.x + s * r * 0.90f, c.y + 20 }, { c.x + s * (r + 24), c.y + r + 1 }, 4.0f);
        const auto hoop = juce::Rectangle<float> (r * 2 + 12, r * 2 + 12).withCentre (c);
        g.setGradientFill (Hardware::Drum::round (paint.interpolatedWith (juce::Colour (0xff3a2616), 0.25f), c.x, r + 6, 0.9f)); g.fillEllipse (hoop);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawEllipse (hoop, 1.2f);
        const auto head = juce::Rectangle<float> (r * 2 - 6, r * 2 - 6).withCentre (c);
        g.setColour (juce::Colour (0xffaab3bf)); g.drawEllipse (head.expanded (1.5f), 2.5f);
        juce::ColourGradient skin (juce::Colour (0xff2c3037), c.translated (-r * 0.35f, -r * 0.5f), juce::Colour (0xff0a0b0e), c.translated (r * 0.7f, r * 0.8f), true);
        g.setGradientFill (skin); g.fillEllipse (head);
        for (int i = 0; i < 10; ++i)   // claws
        {
            const float a = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / 10.0f;
            Hardware::chrome (g, c.getPointOnCircumference (r + 7, a), c.getPointOnCircumference (r - 8, a), 6.0f);
        }
        const auto hole = juce::Rectangle<float> (30, 30).withCentre (c.translated (34, 32));
        g.setColour (juce::Colours::black); g.fillEllipse (hole); g.setColour (juce::Colour (0xff828b97)); g.drawEllipse (hole, 2.2f);
        g.setColour (juce::Colour (0xffd8dde4)); g.setFont (uiFont (17.0f, true).withExtraKerningFactor (0.22f));
        g.drawText ("AETHERIS", head.withHeight (30).withCentre (c.translated (0, -16)), juce::Justification::centred);
        g.setColour (tint); g.fillRect (c.x - 32, c.y + 1, 64.0f, 2.0f);
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.13f), head.getY(), juce::Colours::transparentWhite, c.y)); g.fillEllipse (head.withTrimmedBottom (r * 0.8f).reduced (14, 0));
    }

    void drawStage (juce::Graphics& g) const
    {
        const auto r = getLocalBounds().toFloat().withTrimmedBottom (kChips);
        Hardware::room (g, r, floorY(), index ("kit") == Drums::metal ? juce::Colour (0xffb9d2ff) : juce::Colour (0xffffc47a));
        g.addTransform (scene());
        using namespace Hardware;
        stand (g, cymbal (Drums::china).centre, 312); stand (g, cymbal (Drums::ride).centre.translated (-50, 4), 318); stand (g, cymbal (Drums::crash).centre.translated (30, 0), 300);
        // Toms sit on a post in the kick; the floor tom has legs.
        chrome (g, { 450, 180 }, { 450, 140 }, 8); chrome (g, { 414, 146 }, { 486, 146 }, 6);
        for (float x : { -60.0f, 0.0f, 60.0f }) chrome (g, { 250 + x, 220 }, { 250 + x * 1.12f, 326 - std::abs (x) * 0.12f }, 4);
        drum (Drums::midTom).draw (g); drum (Drums::highTom).draw (g); drum (Drums::lowTom).draw (g);
        const auto k = kick();
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), k.translated (0, kKickR + 4), juce::Colours::transparentBlack, k.translated (140, kKickR + 4), true)); g.fillEllipse (juce::Rectangle<float> (280, 34).withCentre (k.translated (0, kKickR + 4)));
        drawKick (g);
        stand (g, { 634, 226 }, 324, 40); drum (Drums::snare).draw (g);
        stand (g, { 772, 160 }, 316, 34);
        const auto plate = juce::Rectangle<float> (758, 304, 30, 36);   // hi-hat pedal
        juce::Path board; board.startNewSubPath (764, 304); board.lineTo (782, 304); board.lineTo (791, 340); board.lineTo (755, 340); board.closeSubPath();
        vertical (g, Colour (0xffa9b2be), Colour (0xff3c424c), plate); g.fillPath (board); g.setColour (juce::Colours::black.withAlpha (0.5f)); for (float y = 311; y < 338; y += 6) g.fillRect (763.0f, y, 20.0f, 1.6f);
    }

    void drawPads (juce::Graphics& g)
    {
        still.paint (g, getWidth(), getHeight(), 100, [this] (juce::Graphics& ig)
        {
            Hardware::brushed (ig, getLocalBounds().toFloat(), juce::Colour (0xff23272f));
            for (int i = 0; i < Drums::numPieces; ++i)
            {
                const auto r = pad (i);
                Hardware::well (ig, r.expanded (3), 9);
                Hardware::vertical (ig, juce::Colour (0xff4a505c), juce::Colour (0xff282c34), r); ig.fillRoundedRectangle (r, 7);
                ig.setColour (juce::Colours::white.withAlpha (0.12f)); ig.drawRoundedRectangle (r.reduced (1), 7, 1.2f);
            }
        });
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const auto r = pad (i);
            if (lit (i) > 0.02f) { g.setGradientFill (juce::ColourGradient (tint.withAlpha (0.95f * lit (i)), r.getCentre(), tint.withAlpha (0.15f * lit (i)), r.getTopLeft(), true)); g.fillRoundedRectangle (r, 7); }
            label (g, i, r.reduced (8, 7), true);
            Hardware::led (g, r.getTopRight().translated (-13, 13), tint, juce::jmax (lit (i), i == selected ? 1.0f : 0.0f));
            if (i == selected || i == over) { g.setColour (tint.withAlpha (i == selected ? 1.0f : 0.5f)); g.drawRoundedRectangle (r, 7, 2); }
        }
        hint (g, "Click a pad to play it, higher is harder. Drop your own sound on it, or right-click.");
    }
    /** Its name, or the user's own file. */
    void label (juce::Graphics& g, int i, juce::Rectangle<float> r, bool big) const
    {
        const bool own = drums.getMediaFile (i) != juce::File();
        g.setColour (juce::Colours::white); g.setFont (uiFont (big ? 10.0f : 8.5f, true));
        g.drawFittedText (Drums::kNames[i], (big ? r.removeFromBottom (own ? 28.0f : 15.0f).withHeight (15) : own ? r.withTrimmedBottom (r.getHeight() * 0.48f) : r).toNearestInt(), big ? juce::Justification::bottomLeft : juce::Justification::centred, 2, 0.8f);
        if (! own) return;
        g.setColour (drums.isMissing (i) ? Theme::meterRed.brighter (0.4f) : tint.brighter (0.4f)); g.setFont (uiFont (8.0f));
        const auto name = (drums.isMissing (i) ? "Missing: " : "") + drums.getMediaFile (i).getFileNameWithoutExtension();
        const auto at = big ? pad (i).reduced (8, 6).removeFromBottom (13) : chip (i).reduced (3, 2).removeFromBottom (13);
        g.drawFittedText (name, at.toNearestInt(), big ? juce::Justification::left : juce::Justification::centred, 1, 0.8f);
    }

    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        if (electronic()) { drawPads (g); return; }
        still.paint (g, getWidth(), getHeight(), index ("kit"), [this] (juce::Graphics& ig) { drawStage (ig); });
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (getLocalBounds().withTrimmedBottom ((int) kChips));
            g.addTransform (scene());
            auto ring = [&] (int p) { return p == selected ? 0.9f : p == over ? 0.5f : 0.0f; };
            for (int p : { Drums::lowTom, Drums::midTom, Drums::highTom, Drums::snare })
            {
                const auto d = drum (p);
                const float l = p == Drums::snare ? juce::jmax (lit (p), lit (Drums::rimshot), lit (Drums::sideStick)) : lit (p);
                const float outline = p == Drums::snare ? juce::jmax (ring (p), ring (Drums::rimshot), ring (Drums::sideStick)) : ring (p);
                if (l > 0.02f)
                {
                    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (l), d.top, tint.withAlpha (0.55f * l), d.top.translated (d.rx, 0), true)); g.fillPath (Hardware::ellipsePath (d.top, d.rx - 2, d.ry - 2));
                    g.setColour (juce::Colours::white.withAlpha (0.8f * l)); g.drawEllipse (juce::Rectangle<float> (d.rx * 2, d.ry * 2).withCentre (d.top) .reduced (d.rx * l * 0.5f, d.ry * l * 0.5f), 1.5f);
                }
                if (outline > 0) { g.setColour (tint.withAlpha (outline)); g.drawEllipse (juce::Rectangle<float> (d.rx * 2 + 8, d.ry * 2 + 5).withCentre (d.top.translated (0, -1.5f)), 2.2f); }
            }
            const auto head = juce::Rectangle<float> (kKickR * 2 - 6, kKickR * 2 - 6).withCentre (kick());
            if (lit (Drums::kick) > 0.02f) { g.setGradientFill (juce::ColourGradient (tint.brighter (0.5f).withAlpha (0.75f * lit (Drums::kick)), kick(), tint.withAlpha (0.0f), kick().translated (kKickR, 0), true)); g.fillEllipse (head.expanded (3 * lit (Drums::kick))); }
            if (ring (Drums::kick) > 0) { g.setColour (tint.withAlpha (ring (Drums::kick))); g.drawEllipse (head.expanded (10), 2.2f); }

            // The hi-hat's gap shows how it was last played.
            auto hat = cymbal (Drums::closedHat);
            const bool open = since[Drums::openHat] < juce::jmin (since[Drums::closedHat], since[Drums::footHat]) && since[Drums::openHat] < 60;
            const float hatLit = juce::jmax (lit (Drums::closedHat), lit (Drums::openHat), lit (Drums::footHat));
            auto lower = hat; lower.centre.y += open ? 13.0f : 6.0f; lower.tilt = 0.02f; lower.bronze = hat.bronze.darker (0.5f); lower.draw (g, 0, 0, tint);
            Hardware::chrome (g, hat.centre, hat.centre.translated (0, -34), 3);
            hat.draw (g, open ? swing (Drums::openHat, 0.05f) : 0.0f, hatLit, tint);
            for (int p : { Drums::china, Drums::ride, Drums::crash })
            {
                const float l = p == Drums::ride ? juce::jmax (lit (p), lit (Drums::rideBell)) : lit (p);
                const float s = p == Drums::ride ? swing (since[Drums::rideBell] < since[p] ? (int) Drums::rideBell : p, 0.05f) : swing (p, p == Drums::crash ? 0.17f : 0.14f);
                cymbal (p).draw (g, s, l, tint);
            }
            for (int p : { Drums::china, Drums::ride, Drums::crash, Drums::closedHat })
            {
                const float o = p == Drums::ride ? juce::jmax (ring (p), ring (Drums::rideBell)) : p == Drums::closedHat ? juce::jmax (ring (p), ring (Drums::openHat), ring (Drums::footHat)) : ring (p);
                const auto c = cymbal (p);
                if (o > 0) { juce::Path e = Hardware::ellipsePath (c.centre, c.rx + 4, c.ry + 3); e.applyTransform (c.place (0)); g.setColour (tint.withAlpha (o)); g.strokePath (e, juce::PathStrokeType (2.2f)); }
            }
        }
        const auto bar = getLocalBounds().toFloat().removeFromBottom (kChips);
        Hardware::vertical (g, juce::Colour (0xff20242c), juce::Colour (0xff0f1115), bar); g.fillRect (bar);
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const auto r = chip (i);
            Hardware::vertical (g, juce::Colour (0xff3b414c), juce::Colour (0xff23272e), r); g.fillRoundedRectangle (r, 5);
            if (lit (i) > 0.02f) { g.setColour (tint.withAlpha (0.9f * lit (i))); g.fillRoundedRectangle (r, 5); }
            g.setColour (i == selected ? tint : i == over ? tint.withAlpha (0.6f) : juce::Colours::black); g.drawRoundedRectangle (r, 5, i == selected ? 2.0f : 1.0f);
            label (g, i, r.reduced (2, 1), false);
        }
        hint (g, over >= 0 ? juce::String (Drums::kNames[over]) + "  -  click to play, right-click for your own sound" : juce::String (Drums::hasRecordings() ? "Click the kit to play it. Drop your own sound on any drum." : "The recorded drums are not installed. These are calculated."));
    }
    Drums& drums;
    FileLoader loader;
    Hardware::Still still;
    std::array<int, Drums::numPieces> hits {}, since = [] { std::array<int, Drums::numPieces> a; a.fill (1000); return a; }();
    std::array<float, Drums::numPieces> glow {};
    int selected = 0, over = -1;
    bool moving = false, wasMoving = false;
};

//==============================================================================
/** The bass guitar: play it on the neck. */
class BassPicture final : public Picture
{
public:
    BassPicture (Device& d, juce::Colour t) : Picture (d, t, false)   { setTitle ("Bass guitar"); hits = counts(); }
    ~BassPicture() override   { play (-1, 0); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (noteAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override   { play (noteAt (e.position), strength (e)); }
    void mouseDrag (const juce::MouseEvent& e) override   { if (down >= 0) if (const int n = noteAt (e.position); n >= 0 && n != down) play (n, strength (e)); }
    void mouseUp (const juce::MouseEvent&) override       { play (-1, 0); }
private:
    static constexpr int kFrets = 15;
    static constexpr float kNut = 86.0f, kNeckEnd = 0.70f;
    float neckRight() const   { return (float) getWidth() * kNeckEnd; }
    float fretX (float n) const
    {
        // Real frets stand closer together up the neck.
        const auto part = [] (float k) { return 1.0f - std::pow (2.0f, -k / 12.0f); };
        return kNut + (neckRight() - kNut) * part (n) / part ((float) kFrets);
    }
    float midY() const                  { return (float) getHeight() * 0.54f; }
    float stringY (int s, float x) const   // 0 = low E, at the bottom as the player's audience sees it
    {
        const float spread = 15.0f + 5.0f * juce::jlimit (0.0f, 1.0f, (x - kNut) / ((float) getWidth() - kNut));
        return midY() + (1.5f - (float) s) * spread;
    }
    int stringAt (juce::Point<float> p) const   { for (int s = 0; s < 4; ++s) if (std::abs (p.y - stringY (s, p.x)) < 9.5f) return s; return -1; }
    int noteAt (juce::Point<float> p) const
    {
        const int s = stringAt (p);
        if (s < 0 || p.x < 20) return -1;
        if (p.x < kNut || p.x > neckRight()) return Bass::kStrings[s];   // the open string
        for (int f = 1; f <= kFrets; ++f) if (p.x < fretX ((float) f)) return Bass::kStrings[s] + f;
        return -1;
    }
    float strength (const juce::MouseEvent& e) const   { return juce::jlimit (0.45f, 1.0f, 0.6f + 0.4f * e.position.x / (float) getWidth()); }
    void play (int note, float velocity)
    {
        if (down >= 0) device.audition (down, 0);
        if ((down = note) >= 0) device.audition (note, velocity);
    }
    /** String and fret for a note, low on the neck. */
    static std::pair<int, int> place (int note)
    {
        for (int s = 4; --s >= 0;) if (note >= Bass::kStrings[s]) return { s, juce::jmin (kFrets, note - Bass::kStrings[s]) };
        return { 0, 0 };
    }
    std::array<int, 128> counts() const   { std::array<int, 128> a; for (size_t i = 0; i < 128; ++i) a[i] = device.noteHits[i].load (std::memory_order_relaxed); return a; }
    void tick() override
    {
        const auto now = counts();
        for (size_t i = 0; i < 128; ++i) if (now[i] != hits[i]) { const auto [s, f] = place ((int) i); shake[(size_t) s] = 1; fret[(size_t) s] = f; note[(size_t) s] = (int) i; }
        hits = now; ++frame;
        moving = false;
        for (size_t s = 0; s < 4; ++s)
        {
            shake[s] *= note[s] >= 0 && device.noteDown[(size_t) note[s]].load (std::memory_order_relaxed) ? 0.965f : 0.75f;
            moving = moving || shake[s] > 0.01f;
        }
    }
    bool isMoving() override   { return moving || std::exchange (wasMoving, moving); }

    void drawGuitar (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        using namespace Hardware;
        wood (g, r, Colour (0xff2a1c13), false, 21);
        g.setGradientFill (juce::ColourGradient (Colour (0xffffc47a).withAlpha (0.28f), { r.getWidth() * 0.62f, 0 }, juce::Colours::transparentBlack, { r.getWidth() * 0.62f, r.getHeight() * 2.2f }, true)); g.fillRect (r);

        // The body comes in from the right; its horns reach over the neck.
        const float x = neckRight() - 26, m = midY(), w = r.getRight();
        juce::Path body; body.startNewSubPath (w + 30, m - 135);
        body.cubicTo (x + 120, m - 120, x + 110, m - 78, x - 6, m - 92); body.cubicTo (x - 58, m - 96, x - 52, m - 52, x + 8, m - 47);
        body.lineTo (x + 14, m + 47); body.cubicTo (x - 26, m + 50, x - 22, m + 88, x + 30, m + 84); body.cubicTo (x + 110, m + 74, x + 140, m + 125, w + 30, m + 140); body.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillPath (body, juce::AffineTransform::translation (-3, 7));
        juce::ColourGradient burst (Colour (0xffd98a2b), { x + 190, m }, Colour (0xff1c0b06), { x - 20, m - 100 }, true); burst.addColour (0.45, Colour (0xffb04a17)); burst.addColour (0.75, Colour (0xff55180c));
        g.setGradientFill (burst); g.fillPath (body);
        g.setColour (juce::Colours::white.withAlpha (0.22f)); g.strokePath (body, juce::PathStrokeType (1.4f));
        juce::Path guard; guard.startNewSubPath (x + 34, m - 42); guard.cubicTo (x + 90, m - 60, x + 160, m - 58, x + 178, m - 40); guard.lineTo (x + 178, m + 44); guard.cubicTo (x + 140, m + 74, x + 70, m + 66, x + 36, m + 44); guard.closeSubPath();
        vertical (g, Colour (0xff24272d), Colour (0xff101216), r); g.fillPath (guard); g.setColour (Colour (0xffd9d5cb).withAlpha (0.6f)); g.strokePath (guard, juce::PathStrokeType (1.2f));

        // Head, nut and neck.
        juce::Path head; head.startNewSubPath (kNut, m - 32); head.lineTo (kNut - 22, m - 38); head.lineTo (-10, m - 48); head.lineTo (-10, m + 46); head.lineTo (kNut - 20, m + 38); head.lineTo (kNut, m + 32); head.closeSubPath();
        vertical (g, Colour (0xffc79a5e), Colour (0xff7d5529), r); g.fillPath (head); g.setColour (juce::Colours::black.withAlpha (0.4f)); g.strokePath (head, juce::PathStrokeType (1));
        juce::Path neck; neck.startNewSubPath (kNut, m - 32); neck.lineTo (neckRight(), m - 38); neck.lineTo (neckRight(), m + 38); neck.lineTo (kNut, m + 32); neck.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillPath (neck, juce::AffineTransform::translation (0, 6));
        { juce::Graphics::ScopedSaveState s (g); g.reduceClipRegion (neck); wood (g, { kNut, m - 40, neckRight() - kNut, 80 }, Colour (0xff3a2117), false, 5); g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.10f), m - 38, juce::Colours::black.withAlpha (0.35f), m + 38)); g.fillRect (r); }
        for (int f : { 3, 5, 7, 9, 12, 15 })
            for (float o : f == 12 ? std::initializer_list<float> { -20, 20 } : std::initializer_list<float> { 0 })
            {
                const auto dot = Rect (10, 10).withCentre ({ (fretX ((float) f - 1) + fretX ((float) f)) * 0.5f, m + o });
                g.setGradientFill (juce::ColourGradient (juce::Colours::white, dot.getTopLeft(), Colour (0xff9fb0b8), dot.getBottomRight(), false)); g.fillEllipse (dot);
            }
        for (int f = 1; f <= kFrets; ++f) { const float fx = fretX ((float) f), h = 32 + 6 * (fx - kNut) / (neckRight() - kNut); chrome (g, { fx, m - h }, { fx, m + h }, 3.0f); }
        g.setColour (Colour (0xffece6d6)); g.fillRect (kNut - 5, m - 32, 6.0f, 64.0f);
        for (int s = 0; s < 4; ++s) { const Point peg (16.0f + (float) (3 - s) * 14, stringY (s, 0)); g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (Rect (15, 15).withCentre (peg.translated (1, 2))); vertical (g, Colour (0xffe6ebf1), Colour (0xff59616d), Rect (13, 13).withCentre (peg)); g.fillEllipse (Rect (13, 13).withCentre (peg)); }

        // Pickups, bridge and knobs.
        for (float px : { x + 74, x + 142 })
        {
            const auto p = Rect (22, 84).withCentre ({ px, m });
            g.setColour (juce::Colours::black); g.fillRoundedRectangle (p.expanded (1).translated (0, 2), 5); vertical (g, Colour (0xff3b3f47), Colour (0xff15171b), p); g.fillRoundedRectangle (p, 5);
            for (int s = 0; s < 4; ++s) for (float o : { -4.0f, 4.0f }) { g.setColour (Colour (0xffb9c1cc)); g.fillEllipse (Rect (5, 5).withCentre ({ px + o, stringY (s, px) })); }
        }
        const auto bridge = Rect (34, 92).withCentre ({ w - 40, m });
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (bridge.translated (0, 3), 3); vertical (g, Colour (0xffd5dbe3), Colour (0xff68717d), bridge); g.fillRoundedRectangle (bridge, 3);
        for (int s = 0; s < 4; ++s) { const auto b = Rect (22, 11).withCentre ({ w - 40, stringY (s, w - 40) }); vertical (g, Colour (0xfff4f6f9), Colour (0xff7d8693), b); g.fillRoundedRectangle (b, 2); g.setColour (juce::Colours::black.withAlpha (0.4f)); g.drawRoundedRectangle (b, 2, 0.7f); }
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        still.paint (g, getWidth(), getHeight(), 0, [&] (juce::Graphics& ig) { drawGuitar (ig, r); });
        for (int s = 0; s < 4; ++s)
        {
            const auto k = (size_t) s;
            const float thick = 3.6f - 0.6f * (float) s, x0 = kNut - 4, x1 = (float) getWidth() - 40, a = shake[k];
            const float held = a > 0.02f && fret[k] > 0 ? fretX ((float) fret[k]) : x0;
            juce::Path p; p.startNewSubPath (16.0f + (float) (3 - s) * 14, stringY (s, 0)); p.lineTo (x0, stringY (s, x0)); p.lineTo (held, stringY (s, held));
            const float wide = a * 4.2f * ((frame & 1) ? 1.0f : -1.0f);
            for (int i = 1; i <= 24; ++i) { const float t = (float) i / 24, x = held + (x1 - held) * t; p.lineTo (x, stringY (s, x) + wide * std::sin (t * juce::MathConstants<float>::pi)); }
            if (a > 0.02f)
            {
                juce::Path blur; for (int side : { -1, 1 }) for (int i = 0; i <= 24; ++i) { const float t = side < 0 ? (float) i / 24 : 1 - (float) i / 24, x = held + (x1 - held) * t, y = stringY (s, x) + (float) side * 4.6f * a * std::sin (t * juce::MathConstants<float>::pi); if (side < 0 && i == 0) blur.startNewSubPath (x, y); else blur.lineTo (x, y); }
                blur.closeSubPath(); g.setColour (tint.withAlpha (0.35f * juce::jmin (1.0f, a * 2))); g.fillPath (blur);
            }
            g.setColour (juce::Colours::black.withAlpha (0.45f)); g.strokePath (p, juce::PathStrokeType (thick), juce::AffineTransform::translation (0, 3.5f));
            g.setColour (juce::Colour (0xff8b8175)); g.strokePath (p, juce::PathStrokeType (thick)); g.setColour (juce::Colour (0xfff2ece0)); g.strokePath (p, juce::PathStrokeType (thick * 0.38f), juce::AffineTransform::translation (0, -thick * 0.18f));
            if (a > 0.04f)
            {
                const float fx = fret[k] > 0 ? (fretX ((float) fret[k] - 1) + held) * 0.5f : kNut - 16;
                const juce::Point<float> c (fx, stringY (s, fx));
                g.setColour (tint.withAlpha (0.35f * a)); g.fillEllipse (juce::Rectangle<float> (30, 30).withCentre (c)); g.setColour (tint.withAlpha (juce::jmin (1.0f, a * 1.5f))); g.fillEllipse (juce::Rectangle<float> (17, 17).withCentre (c));
                g.setColour (Theme::textOn (tint).withAlpha (juce::jmin (1.0f, a * 1.5f))); g.setFont (uiFont (8.0f, true)); g.drawText (juce::MidiMessage::getMidiNoteName (note[k], true, false, 4), juce::Rectangle<float> (24, 14).withCentre (c), juce::Justification::centred);
            }
        }
        hint (g, RecordingLibrary::installed() ? "Click the strings to play. Further right is harder." : "The recorded bass is not installed. This one is calculated.");
    }
    Hardware::Still still;
    std::array<int, 128> hits {};
    std::array<float, 4> shake {};
    std::array<int, 4> fret {}, note { -1, -1, -1, -1 };
    int down = -1, frame = 0;
    bool moving = false, wasMoving = false;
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
    juce::Rectangle<float> tubeWindow() const    { return head().reduced (22, 20).withTrimmedBottom (28); }

    /** What does not move: covering, grille, speaker and pedal boxes. */
    void drawRig (juce::Graphics& g) const
    {
        using namespace Hardware;
        const auto r = getLocalBounds().toFloat();
        wood (g, r, Colour (0xff2b1d14), false, 9);
        g.setGradientFill (juce::ColourGradient (Colour (0xffffc47a).withAlpha (0.22f), { r.getCentreX(), 0 }, juce::Colours::transparentBlack, { r.getCentreX(), r.getHeight() * 1.9f }, true)); g.fillRect (r);
        auto leather = [&] (Rect b)
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (b.translated (2, 6).expanded (2), 11);
            vertical (g, Colour (0xff2c2f35), Colour (0xff121317), b); g.fillRoundedRectangle (b, 10);
            juce::Graphics::ScopedSaveState s (g); juce::Path clip; clip.addRoundedRectangle (b, 10); g.reduceClipRegion (clip);
            juce::Random random (4);
            for (int i = 0; i < (int) (b.getWidth() * b.getHeight() / 14); ++i) { g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.05f + 0.07f * random.nextFloat())); g.fillEllipse (b.getX() + random.nextFloat() * b.getWidth(), b.getY() + random.nextFloat() * b.getHeight(), 2.4f, 1.5f); }
            for (auto p : { b.getTopLeft(), b.getTopRight(), b.getBottomLeft(), b.getBottomRight() }) { const auto m = Rect (30, 30).withCentre (p); vertical (g, Colour (0xffc9d0d9), Colour (0xff59616d), m); g.fillEllipse (m); }
        };
        leather (head());
        g.setColour (Colour (0xffd9c48a).withAlpha (0.8f)); g.drawRoundedRectangle (head().reduced (13), 5, 1.6f);
        vertical (g, Colour (0xff17130f), Colour (0xff070605), tubeWindow()); g.fillRect (tubeWindow());
        g.setColour (juce::Colours::black); g.drawRect (tubeWindow().expanded (1.5f), 2);

        static const Colour bodies[] = { Colour (0xff4b5468), Colour (0xff1f8a55) };
        for (int i = 0; i < 2; ++i)
        {
            const auto p = pedal (i);
            g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (p.translated (2, 6).expanded (1), 9);
            for (float s : { -1.0f, 1.0f }) { const auto jack = Rect (10, 18).withCentre ({ p.getCentreX() + s * (p.getWidth() * 0.5f + 3), p.getY() + 60 }); vertical (g, Colour (0xffdde2e8), Colour (0xff5b636e), jack); g.fillRoundedRectangle (jack, 2); }
            g.setGradientFill (Drum::round (bodies[i], p.getCentreX(), p.getWidth() * 0.62f, 0.45f)); g.fillRoundedRectangle (p, 8);
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.18f), p.getY(), juce::Colours::black.withAlpha (0.30f), p.getBottom())); g.fillRoundedRectangle (p, 8);
            g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawRoundedRectangle (p.reduced (1), 7, 1);
            for (float x : { p.getX() + 9, p.getRight() - 9 }) screw (g, { x, p.getBottom() - 10 }, x);
            g.setColour (juce::Colours::white); g.setFont (uiFont (13.0f, true).withExtraKerningFactor (0.08f)); g.drawText (i == 0 ? "GATE" : "BOOST", p.withTop (p.getY() + 90).withHeight (18), juce::Justification::centred);
            const auto foot = Rect (30, 30).withCentre ({ p.getCentreX(), p.getBottom() - 27 });
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (foot.expanded (2).translated (0, 2));
            vertical (g, Colour (0xff747d89), Colour (0xffc9d0d9), foot); g.fillEllipse (foot); vertical (g, Colour (0xfff2f5f8), Colour (0xff747d89), foot.reduced (5)); g.fillEllipse (foot.reduced (5));
        }

        const auto c = cabinet(), s = speaker();
        if (index ("cab") == Amp::noCab) { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (c, 10); return; }
        leather (c);
        const auto cloth = c.reduced (11);
        vertical (g, Colour (0xff24262b), Colour (0xff101114), cloth); g.fillRoundedRectangle (cloth, 4);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.fillEllipse (s.expanded (3));
        g.setGradientFill (juce::ColourGradient (Colour (0xff2b2e34), s.getCentre(), Colour (0xff0b0c0e), { s.getCentreX(), s.getBottom() }, true)); g.fillEllipse (s);
        for (float k : { 0.98f, 0.90f, 0.86f, 0.82f }) { g.setColour (Colour (0xff5a6473).withAlpha (0.45f)); g.drawEllipse (s.withSizeKeepingCentre (s.getWidth() * k, s.getHeight() * k), 1.6f); }
        const auto dome = s.withSizeKeepingCentre (s.getWidth() * 0.30f, s.getHeight() * 0.30f);
        g.setGradientFill (juce::ColourGradient (Colour (0xff7d8693), dome.getCentre().translated (-5, -7), Colour (0xff1d2025), dome.getBottomRight(), true)); g.fillEllipse (dome);
        {   // The cloth lies over it.
            juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (cloth.toNearestInt());
            for (float x = cloth.getX() - cloth.getHeight(); x < cloth.getRight(); x += 5) { g.setColour (Colour (0xffb9b09a).withAlpha (0.10f)); g.drawLine (x, cloth.getY(), x + cloth.getHeight(), cloth.getBottom(), 1); g.setColour (juce::Colours::black.withAlpha (0.24f)); g.drawLine (x + cloth.getHeight(), cloth.getY(), x, cloth.getBottom(), 1); }
        }
        g.setColour (Colour (0xffd9c48a).withAlpha (0.8f)); g.drawRoundedRectangle (cloth, 4, 1.6f);
    }
    juce::Rectangle<float> speaker() const       { const auto c = cabinet(); return juce::Rectangle<float> (c.getHeight() * 0.74f, c.getHeight() * 0.74f).withCentre (c.getCentre().translated (0, -6)); }

    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        using namespace Hardware;
        still.paint (g, getWidth(), getHeight(), index ("cab"), [this] (juce::Graphics& ig) { drawRig (ig); });
        for (int i = 0; i < 2; ++i)
        {
            const auto r = pedal (i);
            const char* p = i == 0 ? "gthr" : "bdrv";
            led (g, { r.getCentreX(), r.getY() + 14 }, Theme::meterRed.brighter (0.3f), isOn (i == 0 ? "gon" : "bon") ? 1.0f : 0.0f, 8);
            const float reach = juce::degreesToRadians (140.0f);
            knob (g, juce::Rectangle<float> (50, 50).withCentre ({ r.getCentreX(), r.getY() + 47 }), -reach, reach, -reach, -reach + 2 * reach * norm (p), juce::Colours::white, what == i);
            g.setColour (juce::Colours::white); g.setFont (uiFont (8.5f)); g.drawText (i == 0 ? text (p) : "Drive " + text (p).upToFirstOccurrenceOf (".", false, false), r.withTop (r.getY() + 74).withHeight (14), juce::Justification::centred);
        }

        // The amp: its tubes light up with the signal.
        const auto h = head();
        const float heat = juce::jlimit (0.0f, 1.0f, 1.0f + gainToDb (device.moments[(size_t) ((device.momentPos.load() - 1) & (Device::kMoments - 1))].out.load()) / 40.0f);
        const auto window = tubeWindow();
        const int tubes = juce::jmax (2, (int) (window.getWidth() / 44));
        {
            juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (window.toNearestInt());
            for (int i = 0; i < tubes; ++i)
            {
                const auto t = juce::Rectangle<float> (22, window.getHeight() * 0.80f).withCentre ({ window.getX() + window.getWidth() * ((float) i + 0.5f) / (float) tubes, window.getBottom() - window.getHeight() * 0.40f });
                const auto glow = juce::Colour (0xffff8c32).withAlpha (0.22f + 0.30f * norm ("gain") + 0.45f * heat);
                g.setGradientFill (juce::ColourGradient (glow, t.getCentre(), glow.withAlpha (0.0f), t.getCentre().translated (0, t.getHeight() * 0.85f), true)); g.fillRect (t.expanded (18, 14));
                g.setColour (glow.withAlpha (0.95f)); g.fillRoundedRectangle (t.reduced (8.5f, t.getHeight() * 0.24f), 2);
                g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff8f98a5), t.getCentreY(), juce::Colour (0xff2e333b), t.getCentreY() + 8)); g.drawRect (t.reduced (5, t.getHeight() * 0.20f), 1.4f);   // the plate
                auto bulb = juce::ColourGradient::horizontal (juce::Colours::white.withAlpha (0.34f), t.getX(), juce::Colours::white.withAlpha (0.16f), t.getRight()); bulb.addColour (0.25, juce::Colours::white.withAlpha (0.10f)); bulb.addColour (0.7, juce::Colours::white.withAlpha (0.03f));
                g.setGradientFill (bulb); g.fillRoundedRectangle (t, 10);
                g.setColour (juce::Colour (0xffc9d2dd).withAlpha (0.35f)); g.fillRoundedRectangle (t.withHeight (t.getHeight() * 0.16f).reduced (2, 1), 7);   // silvered top
                g.setColour (juce::Colour (0xff15110d)); g.fillRect (t.withTop (t.getBottom() - 7).expanded (1, 0));
            }
            for (float y = window.getY() + 5; y < window.getBottom(); y += 11) { g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (window.getX(), y + 1.5f, window.getWidth(), 1.5f); g.setColour (juce::Colour (0xffb9a26a).withAlpha (0.55f)); g.fillRect (window.getX(), y, window.getWidth(), 1.4f); }
        }
        const auto badge = juce::Rectangle<float> (juce::jmin (h.getWidth() - 30, 210.0f), 24).withCentre ({ h.getCentreX(), h.getBottom() - 25 });
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (badge.translated (0, 2), 3);
        vertical (g, juce::Colour (0xffe9cf86), juce::Colour (0xff8a6a28), badge); g.fillRoundedRectangle (badge, 3);
        g.setColour (juce::Colour (0xff221a0a)); g.drawRoundedRectangle (badge.reduced (2), 2, 0.8f); g.setFont (uiFont (12.0f, true).withExtraKerningFactor (0.12f)); g.drawFittedText (text ("model").toUpperCase(), badge.toNearestInt(), juce::Justification::centred, 1);
        led (g, { h.getRight() - 20, h.getBottom() - 25 }, juce::Colour (0xffff5a3c), 0.7f + 0.3f * heat, 9);

        const auto c = cabinet(), s = speaker();
        const int box = index ("cab");
        if (hasMic())
        {
            const juce::Point<float> m (s.getCentreX() + norm ("mic") * s.getWidth() * 0.5f, s.getCentreY() + norm ("dist") * s.getHeight() * 0.62f);
            g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillEllipse (juce::Rectangle<float> (34, 30).withCentre (m.translated (5, 9)));
            chrome (g, m.translated (0, 12), m.translated (10, 60), 9);
            const auto body = juce::Rectangle<float> (26, 26).withCentre (m);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe3e8ee), body.getTopLeft().translated (6, 5), juce::Colour (0xff474e58), body.getBottomRight(), true)); g.fillEllipse (body);
            { juce::Graphics::ScopedSaveState state (g); juce::Path clip; clip.addEllipse (body); g.reduceClipRegion (clip); g.setColour (juce::Colours::black.withAlpha (0.38f)); for (float o = -26; o < 26; o += 4) { g.drawLine (m.x + o, m.y - 14, m.x + o + 26, m.y + 14, 0.8f); g.drawLine (m.x + o + 26, m.y - 14, m.x + o, m.y + 14, 0.8f); } }
            g.setColour (tint); g.drawEllipse (body.expanded (1.5f), 2.0f);
        }
        juce::String below = text ("cab");
        if (box == Amp::ownCab) below = amp.hasOwnCab() ? amp.getMediaFile().getFileNameWithoutExtension() : amp.getMediaFile() != juce::File() ? "Missing: " + amp.getMediaFile().getFileName() : juce::String ("Click to load an IR");
        else if (hasMic()) below << (norm ("mic") < 0.33f ? ": bright" : norm ("mic") < 0.66f ? ": balanced" : ": dark");
        g.setColour (Theme::textMain); g.setFont (uiFont (9.5f, true)); g.drawFittedText (below, c.withTop (c.getBottom() - 19).withHeight (15).toNearestInt(), juce::Justification::centred, 1);
        hint (g, "Click a pedal to switch it on, drag it to adjust it. Drag the mic across the speaker: middle is bright, edge is dark.");
    }
    Amp& amp;
    FileLoader loader;
    Hardware::Still still;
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
