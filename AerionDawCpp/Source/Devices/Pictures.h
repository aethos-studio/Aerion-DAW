#pragma once
#include "Effects.h"
#include "Instruments.h"
#include "Guitar.h"
#include "Soundscapes.h"
#include "Ambience.h"
#include "Voidtide.h"
#include "Ravenstring.h"
#include "Hardware.h"
#include "FolkPicture.h"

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
    /** Works on something that is neither a sound nor a setting. */
    virtual bool isBusy()     { return false; }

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
        if (! isShowing()) { quiet = 0; return; }
        float now = 0; int i = 1;
        for (auto* p : device.getParameters()) now += p->getValue() * (float) (i = (i * 31) % 997);
        const bool changed = std::exchange (seen, now) != now;
        quiet = changed || ! held.empty() || isMouseOver (true) || isBusy() || hasSound() ? 0 : quiet + 1;
        if (alwaysMoving && quiet > kRest)
        {
            // Nothing to show: it stands still, and looks twice a second
            // for what it is not told about, as a file that has loaded.
            if (quiet % 15 == 0) repaint();
            return;
        }
        tick();
        if (changed || isMoving()) repaint();
    }
    /** A sound goes in or out now, or a note is held. */
    bool hasSound()
    {
        for (auto& n : device.noteDown) if (n.load (std::memory_order_relaxed)) return true;
        const int at = device.momentPos.load (std::memory_order_acquire);
        if (std::exchange (lastMoment, at) == at) return false;   // the host has stopped it
        const auto& m = device.moments[(size_t) ((at - 1) & (Device::kMoments - 1))];
        return m.in.load (std::memory_order_relaxed) > kSilence || m.out.load (std::memory_order_relaxed) > kSilence;
    }
    static constexpr int kRest = 120;            // four seconds: everything has died away by then
    static constexpr float kSilence = 3.0e-5f;   // -90 dB
    int quiet = 0, lastMoment = -1;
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
/** The place the Ambient Reverb stands for. Its light is Decay and Size; sound
    leaves it in rings, shimmer rises from it, and Freeze turns it to ice. */
class SpacePicture final : public Picture
{
public:
    SpacePicture (Ambience& a, juce::Colour t) : Picture (a, t, true), space (a)   { setTitle ("The space"); }
    void mouseDown (const juce::MouseEvent& e) override   { grab ({ "decay", "size" }); mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto a = field(); putNorm ("decay", (e.position.x - a.getX()) / a.getWidth()); putNorm ("size", 1 - (e.position.y - a.getY()) / a.getHeight());
    }
    void mouseDoubleClick (const juce::MouseEvent&) override   { setOnce ("freeze", isOn ("freeze") ? 0.0f : 1.0f); }
private:
    struct Ring { float age = -1, strength = 0; };
    struct Mote { float x = 0, y = 0, size = 1, life = 0, whole = 1, turn = 0; };
    juce::Rectangle<float> field() const   { return getLocalBounds().toFloat().reduced (34, 38); }

    void tick() override
    {
        const float now = space.fill.load (std::memory_order_relaxed), dt = 1.0f / 30;
        clock += dt; ice += (isOn ("freeze") ? 0.08f : 0.12f) * ((isOn ("freeze") ? 1.0f : 0.0f) - ice);
        if (now > heard + 0.05f && sinceRing > 0.22f) { rings[(size_t) nextRing] = { 0, now }; nextRing = (nextRing + 1) % (int) rings.size(); sinceRing = 0; }
        sinceRing += dt; heard += (now > heard ? 0.6f : 0.10f) * (now - heard);
        const float lasts = 1.2f + 3.0f * norm ("decay");
        for (auto& r : rings) if (r.age >= 0 && ice < 0.5f) if ((r.age += dt / lasts) > 1) r.age = -1;
        const float shimmer = norm ("shim");
        for (auto& m : motes)
        {
            if ((m.life -= dt) <= 0) { m = { random.nextFloat(), 0.35f + 0.65f * random.nextFloat(), 0.4f + 0.6f * random.nextFloat(), 2 + 4 * random.nextFloat(), 1, random.nextFloat() * 6.28f }; m.whole = m.life; }
            const float move = (1 - ice) * (0.25f + norm ("mot"));
            m.y -= dt * (0.012f + 0.11f * shimmer * heard) * m.size * (1 - ice); m.x += dt * 0.014f * move * std::sin (clock * 0.7f + m.turn);
        }
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float high = r.getWidth() * 561.0f / 1564.0f;
        Art::draw (g, Ambience::places()[(size_t) index ("space")].picture, { r.getX(), r.getY() - 0.45f * juce::jmax (0.0f, high - r.getHeight()), r.getWidth(), high });

        const auto a = field(); const float decay = norm ("decay"), size = norm ("size"), shimmer = norm ("shim");
        const juce::Point<float> light (a.getX() + decay * a.getWidth(), a.getBottom() - size * a.getHeight());

        // Rings of sound: they lie in the place, so they are flat.
        for (auto& ring : rings)
            if (ring.age >= 0)
            {
                const float wide = (60 + 520 * (0.3f + 0.7f * size)) * (1 - std::pow (1 - ring.age, 1.8f)), alpha = ring.strength * std::pow (1 - ring.age, 1.5f);
                for (int k = 0; k < 3; ++k)
                {
                    const float w = wide - 16.0f * (float) k; if (w <= 4) continue;
                    g.setColour (tint.brighter (0.7f).withAlpha (alpha * (0.42f - 0.12f * (float) k)));
                    g.drawEllipse (juce::Rectangle<float> (2 * w, 0.62f * w).withCentre (light), 1.6f - 0.4f * (float) k);
                }
            }

        const auto dust = tint.interpolatedWith (juce::Colour (0xffffe2b0), 0.5f * shimmer).brighter (0.7f);
        for (auto& m : motes)
        {
            const float alpha = (0.18f + 0.35f * heard + 0.45f * shimmer) * juce::jmin (1.0f, 3 * m.life / m.whole, 4 * (1 - m.life / m.whole)), s = (1.3f + 1.5f * shimmer) * m.size;
            const juce::Point<float> p (r.getX() + m.x * r.getWidth(), r.getY() + m.y * r.getHeight());
            if (shimmer > 0.02f) { g.setColour (dust.withAlpha (0.20f * alpha)); g.fillEllipse (juce::Rectangle<float> (5 * s, 5 * s).withCentre (p)); }
            g.setColour (dust.withAlpha (juce::jlimit (0.0f, 1.0f, alpha))); g.fillEllipse (juce::Rectangle<float> (s, s).withCentre (p));
        }

        if (ice > 0.01f)
        {   // Frost from the edges, and everything stands still.
            juce::ColourGradient c (juce::Colour (0xffd8ecff).withAlpha (0.05f * ice), r.getCentreX(), r.getCentreY(), juce::Colour (0xffd8ecff).withAlpha (0.42f * ice), r.getX(), r.getY(), true);
            g.setGradientFill (c); g.fillRect (r);
            juce::Random edge (11);
            for (int i = 0; i < 90; ++i)
            {
                const bool side = i % 3 == 0; const float at = edge.nextFloat(), len = (18 + 60 * edge.nextFloat()) * ice, lean = 0.5f - edge.nextFloat();
                const bool far = edge.nextBool();
                juce::Point<float> p, q;
                if (side) { p = { far ? r.getRight() : r.getX(), r.getY() + at * r.getHeight() }; q = p.translated (far ? -len : len, lean * len); }
                else      { p = { r.getX() + at * r.getWidth(), far ? r.getBottom() : r.getY() }; q = p.translated (lean * len, far ? -len * 0.7f : len * 0.7f); }
                g.setColour (juce::Colours::white.withAlpha (0.20f * ice)); g.drawLine ({ p, q }, 0.9f);
                for (float t : { 0.35f, 0.6f, 0.8f })
                {
                    const auto m = p + (q - p) * t, d = (q - p) * (0.30f * (1 - t));
                    g.drawLine ({ m, m + juce::Point<float> (d.x * 0.6f - d.y * 0.8f, d.y * 0.6f + d.x * 0.8f) }, 0.7f); g.drawLine ({ m, m + juce::Point<float> (d.x * 0.6f + d.y * 0.8f, d.y * 0.6f - d.x * 0.8f) }, 0.7f);
                }
            }
        }

        const float glow = 42 + 46 * size + 26 * heard;
        juce::ColourGradient c (tint.brighter (0.8f).withAlpha (0.42f + 0.30f * heard), light.x, light.y, tint.withAlpha (0.0f), light.x + glow, light.y, true); c.addColour (0.25, tint.withAlpha (0.24f));
        g.setGradientFill (c); g.fillEllipse (juce::Rectangle<float> (2 * glow, 2 * glow).withCentre (light));
        g.setColour (juce::Colours::white.withAlpha (0.95f)); g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre (light));
        g.setColour (juce::Colours::white.withAlpha (0.6f)); g.drawEllipse (juce::Rectangle<float> (21, 21).withCentre (light), 1.2f);
        bubble (g, light.translated (0, light.y > r.getHeight() * 0.3f ? -26.0f : 26.0f), text ("decay") + "   size " + text ("size"));
        hint (g, isOn ("freeze") ? "Frozen: the sound stands still. Double-click to let it go." : "Drag sideways for a longer tail, up for a larger space. Double-click to freeze.");
    }

    Ambience& space;
    std::array<Ring, 6> rings {};
    std::array<Mote, 70> motes {};
    juce::Random random { 3 };
    float clock = 0, ice = 0, heard = 0, sinceRing = 1;
    int nextRing = 0;
};

//==============================================================================
/** Ring after ring in dark water, each an echo of the one before. A sound runs
    through them, one ring per echo, and leaves them glowing. */
class TidePicture final : public Picture
{
public:
    TidePicture (Voidtide& v, juce::Colour t) : Picture (v, t, true), tide (v)   { setTitle ("The echoes"); }
    void mouseDown (const juce::MouseEvent& e) override   { if (isOn ("sync")) grab ({ "note", "fb" }); else grab ({ "time", "fb" }); mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto a = field(); const float along = (e.position.x - a.getX()) / a.getWidth();
        if (isOn ("sync")) put ("note", (float) juce::jlimit (0, syncNames().size() - 1, juce::roundToInt (along * (float) (syncNames().size() - 1)))); else putNorm ("time", along);
        putNorm ("fb", 1 - (e.position.y - a.getY()) / a.getHeight());
    }
    void mouseDoubleClick (const juce::MouseEvent&) override   { setOnce ("hold", isOn ("hold") ? 0.0f : 1.0f); }
private:
    static constexpr int kRings = 9;
    struct Pulse { float age = -1, strength = 0; };
    struct Mote { float angle = 0, away = 1, depth = 0, turn = 0; };
    juce::Rectangle<float> field() const   { return getLocalBounds().toFloat().reduced (40, 40); }

    /** Where the picture has its rings (Tools/SuiteArt/Lands.h, "void-tide"): seen from 12, half as wide as 0.95 at 1. */
    juce::Rectangle<float> ring (float k, float radius = 6.35f) const
    {
        const float unit = (float) getWidth() * 0.5f / (0.95f * (22.0f + 14.0f * k)), high = (float) getWidth() * 660.0f / 1840.0f;
        const float y = -0.45f * juce::jmax (0.0f, high - (float) getHeight()) + 0.5f * high;
        return juce::Rectangle<float> (2 * radius * unit, 2 * radius * unit).withCentre ({ (float) getWidth() * 0.5f, y });
    }

    void tick() override
    {
        const float now = tide.fill.load (std::memory_order_relaxed), dt = 1.0f / 30, share = isOn ("hold") ? 1.0f : 0.0f;
        clock += dt; held += 0.1f * (share - held);
        double bpm = device.hostBpm.load (std::memory_order_relaxed); if (bpm <= 0) bpm = 120;
        const float each = (float) tide.seconds (bpm);
        // What goes in now: its attacks start a new pulse.
        const int m = (device.momentPos.load (std::memory_order_acquire) + Device::kMoments - 1) % Device::kMoments;
        const float in = device.moments[(size_t) m].in.load (std::memory_order_relaxed);
        if (in > 1.5f * slow + 0.01f && sincePulse > 0.12f) { pulses[(size_t) next] = { 0, juce::jlimit (0.3f, 1.0f, 1.0f + gainToDb (in) / 40.0f) }; next = (next + 1) % (int) pulses.size(); sincePulse = 0; }
        slow += 0.25f * (in - slow); sincePulse += dt; heard += (now > heard ? 0.5f : 0.12f) * (now - heard);
        for (auto& p : pulses) if (p.age >= 0) if ((p.age += dt / juce::jmax (0.06f, each)) > (float) kRings) p.age = -1;
        for (auto& q : motes)
        {
            q.depth += dt * (1 - held) * (0.25f + 0.9f * heard) * (0.5f + 0.5f * q.away); q.angle += dt * (1 - held) * q.turn * (0.1f + norm ("mot"));
            if (q.depth > (float) kRings) q = { random.nextFloat() * juce::MathConstants<float>::twoPi, 0.15f + 0.8f * random.nextFloat(), 0, 0.8f * (random.nextFloat() - 0.3f) };
        }
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const float high = r.getWidth() * 660.0f / 1840.0f, fb = norm ("fb"), scatter = norm ("scat"), blur = norm ("blur");
        Art::draw (g, "land-void-tide.jpg", { r.getX(), r.getY() - 0.45f * juce::jmax (0.0f, high - r.getHeight()), r.getWidth(), high });
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xb0060310), r.getY(), juce::Colour (0x00060310), r.getY() + 44)); g.fillRect (r.withHeight (44));   // behind the hint

        for (int k = kRings; --k >= 0;)
        {
            float light = 0.25f * heard * std::pow (juce::jmax (0.02f, fb), 0.5f * (float) k) + 0.45f * held;
            for (auto& p : pulses)
                if (p.age >= 0)
                {   // Scatter lights the ring earlier and several times over, Blur keeps it glowing.
                    const float late = p.age - (float) k, wide = 0.10f + 0.5f * blur;
                    float now = late >= 0 ? std::exp (-late / wide) : std::exp (late * 14);
                    if (scatter > 0.02f) for (int e = 1; e < 4; ++e) { const float x = late + scatter * 0.21f * (float) (e * (k + 1)) * 0.5f; if (x >= 0) now = juce::jmax (now, 0.6f * std::exp (-x / wide)); }
                    light += p.strength * now * std::pow (juce::jmax (0.02f, fb), 0.5f * (float) k);
                }
            light = juce::jlimit (0.0f, 1.0f, light); if (light < 0.01f) continue;
            const auto box = ring ((float) k); const float thick = box.getWidth() * 0.5f / 6.35f;
            const auto c = tint.interpolatedWith (juce::Colour (0xffffe6f7), 0.55f * light);
            juce::Path p; p.addCentredArc (box.getCentreX(), box.getCentreY(), box.getWidth() * 0.5f, box.getHeight() * 0.5f, 0, -2.42f, 2.42f, true);   // down to the water
            for (auto [w, alpha] : { std::pair { 3.4f, 0.10f }, { 2.0f, 0.16f }, { 1.05f, 0.30f }, { 0.22f, 0.95f } }) { g.setColour (c.withAlpha (alpha * light)); g.strokePath (p, juce::PathStrokeType (juce::jmax (0.8f, w * thick), juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        }
        for (auto& q : motes)
        {   // Dust that is carried off through the rings.
            const auto box = ring (q.depth, 6.0f * q.away); const auto p = box.getCentre().getPointOnCircumference (box.getWidth() * 0.5f, q.angle);
            const float s = 3.2f / (1 + 0.7f * q.depth), alpha = juce::jlimit (0.0f, 1.0f, (0.15f + 0.85f * heard) * juce::jmin (1.0f, q.depth * 3));
            g.setColour (tint.brighter (0.9f).withAlpha (alpha)); g.fillEllipse (juce::Rectangle<float> (s, s).withCentre (p));
        }

        const auto a = field(); const juce::Point<float> p (a.getX() + a.getWidth() * (isOn ("sync") ? (float) index ("note") / (float) (syncNames().size() - 1) : norm ("time")), a.getBottom() - fb * a.getHeight());
        handle (g, p);
        bubble (g, p.translated (0, p.y > r.getHeight() * 0.3f ? -26.0f : 26.0f), (isOn ("sync") ? text ("note") : text ("time")) + "   feedback " + text ("fb"));
        hint (g, isOn ("hold") ? "Held: the cloud goes round for ever. Double-click to let it go." : "Drag sideways for the time, up for more echoes. Double-click to hold the cloud.");
    }

    Voidtide& tide;
    std::array<Pulse, 8> pulses {};
    std::array<Mote, 80> motes = [] { std::array<Mote, 80> m; juce::Random x (9); for (auto& q : m) q = { x.nextFloat() * 6.28f, 0.15f + 0.8f * x.nextFloat(), x.nextFloat() * (float) kRings, 0.8f * (x.nextFloat() - 0.3f) }; return m; }();
    juce::Random random { 4 };
    float clock = 0, held = 0, heard = 0, slow = 0, sincePulse = 1;
    int next = 0;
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
    Keys (Device& d, juce::Colour t, bool withWheels) : Picture (d, t, false), wheels (withWheels), first (juce::String (d.info.id) == "bass" || juce::String (d.info.id) == "guitar" ? 24 : 36)   { setTitle ("Keyboard"); }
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
        const int guide = Device::keyGuide ? Device::keyGuide() : 0;
        auto mark = [&] (int n, float x, float y)   // a note of the song's key; the root is larger
        {
            if (((guide >> (n % 12)) & 1) == 0) return;
            const bool root = n % 12 == guide / 4096;
            const auto dot = juce::Rectangle<float> (root ? 9.0f : 6.0f, root ? 9.0f : 6.0f).withCentre ({ x, y });
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillEllipse (dot.expanded (1));
            g.setColour (root ? tint.brighter (0.2f) : tint.withMultipliedSaturation (0.8f)); g.fillEllipse (dot);
        };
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
            mark (n, k.getCentreX(), h * 0.68f);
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
                mark (n, k.getCentreX(), h * 0.60f - 14);
            }
        for (float x : { left(), r.getRight() - kSide })
        {
            const auto b = juce::Rectangle<float> (x + 2, 4, kSide - 5, h - 8);
            Hardware::vertical (g, juce::Colour (0xff353b46), juce::Colour (0xff181b21), b); g.fillRoundedRectangle (b, 4);
            g.setColour (Theme::textMain); g.setFont (uiFont (12.0f, true)); g.drawText (x > left() ? ">" : "<", b, juce::Justification::centred);
        }
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.6f), 0, juce::Colours::transparentBlack, 9)); g.fillRect (left(), 0.0f, r.getWidth(), 9.0f);
    }
    /** What draw() shows, to redraw only when it changed. */
    struct Shown
    {
        std::array<bool, 128> lit {};
        int first = -1, guide = 0;
        float bend = 0, mod = 0;
        bool operator== (const Shown&) const = default;
    };
    bool isMoving() override
    {
        Shown now { {}, first, Device::keyGuide ? Device::keyGuide() : 0, bend, mod };
        for (int n = 0; n < 128; ++n) now.lit[(size_t) n] = n == down || device.noteDown[(size_t) n].load (std::memory_order_relaxed);
        return std::exchange (shown, now) != now;
    }
    Shown shown;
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
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, device.getName(), (f.hasFileExtension ("nam") ? "This capture can't be played:\n" : "This audio file can't be read:\n") + f.getFileName());
        owner.repaint();
    }
    void choose (juce::Component& owner, Device& device, const juce::String& title, int slot, const juce::String& kinds = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3")
    {
        chooser = std::make_unique<juce::FileChooser> (title, device.getMediaFile (slot).getParentDirectory(), kinds);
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
                                                      Drums::crash, Drums::ride, Drums::rideBell, Drums::china, Drums::clap,
                                                      Drums::kick2, Drums::sideSnare, Drums::smallTom, Drums::floorTom, Drums::looseHat, Drums::crash2, Drums::sizzleCrash, Drums::sizzleRide, Drums::rideEdge, Drums::stack,
                                                      Drums::warLow, Drums::warMid, Drums::warHigh, Drums::warRim, Drums::thunder };
    static constexpr int kChipRows = 2, kPerRow = (Drums::numPieces + kChipRows - 1) / kChipRows;
    static constexpr float kChips = 66.0f;
    bool electronic() const   { return index ("kit") == Drums::electronic; }
    juce::String look() const   { return index ("kit") == Drums::metal ? "kit-metal" : "kit-rock"; }

    // The pictures are kArtW x kArtH and cover the stage; the numbers in kit-map.png say
    // which piece is where (Tools/SuiteArt/Kit.h): 1 + piece, and 40 + piece for heads and cymbals.
    static constexpr float kArtW = 1872, kArtH = 683;
    juce::AffineTransform scene() const
    {
        const float w = (float) getWidth(), h = (float) getHeight() - kChips, k = juce::jmax (w / kArtW, h / kArtH);
        return juce::AffineTransform::scale (k).translated ((w - kArtW * k) * 0.5f, (h - kArtH * k) * 0.5f);
    }
    static int mapAt (int x, int y)
    {
        const auto map = Art::load ("kit-map.png");
        return map.isNull() || ! map.getBounds().contains (x, y) ? 0 : map.getPixelAt (x, y).getRed();
    }
    /** What lights up and is outlined together. */
    static int group (int p)   { return p == Drums::rimshot || p == Drums::sideStick ? (int) Drums::snare : p == Drums::openHat || p == Drums::footHat || p == Drums::looseHat ? (int) Drums::closedHat : p == Drums::rideEdge ? (int) Drums::ride : p; }
    static int pieceOf (int id)   { return id >= 40 ? id - 40 : id > 0 ? id - 1 : -1; }

    /** Part of a layer: only where there is something in it. */
    struct Sprite { juce::Image image; juce::Rectangle<int> area; };   // area in half-size pixels
    static Sprite trim (const juce::Image& im)
    {
        if (im.isNull()) return {};
        juce::Rectangle<int> a; const juce::Image::BitmapData d (im, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < d.height; ++y)
        {
            int x0 = 0, x1 = d.width; auto on = [&] (int x) { return d.pixelFormat == juce::Image::SingleChannel ? *d.getPixelPointer (x, y) > 0 : d.getPixelColour (x, y).getAlpha() > 0; };
            while (x0 < x1 && ! on (x0)) ++x0;
            while (x1 > x0 && ! on (x1 - 1)) --x1;
            if (x1 > x0) a = a.isEmpty() ? juce::Rectangle<int> (x0, y, x1 - x0, 1) : a.getUnion ({ x0, y, x1 - x0, 1 });
        }
        return a.isEmpty() ? Sprite {} : Sprite { im.getClippedImage (a), a };
    }
    static juce::String spriteName (int p)
    {
        switch (p)
        {
            case Drums::china: return "china";       case Drums::ride: return "ride";               case Drums::crash: return "crash";
            case Drums::crash2: return "crash2";     case Drums::sizzleRide: return "ride2";         case Drums::sizzleCrash: return "crash3";
            case Drums::stack: return "stack";       case Drums::kick: return "kick";               case Drums::kick2: return "kick2";
            case Drums::snare: return "snare";       case Drums::sideSnare: return "snare2";        case Drums::lowTom: return "low";
            case Drums::midTom: return "mid";        case Drums::highTom: return "high";            case Drums::smallTom: return "small";
            case Drums::floorTom: return "floor";    default: return "hat";
        }
    }
    /** A cymbal at the size it is shown. */
    const Sprite& cymbal (int p, float scale)
    {
        if (std::exchange (spriteScale, scale) != scale || std::exchange (spriteLook, look()) != look()) sprites.clear();
        auto& s = sprites[p];
        if (s.image.isNull())
            s = trim (Art::fitted (look() + "-" + spriteName (p) + ".png", juce::roundToInt (kArtW * scale), juce::roundToInt (kArtH * scale)));
        return s;
    }
    const Sprite& glowOf (int p)
    {
        auto& s = glows[p];
        if (s.image.isNull()) s = trim (Art::light ("kit-glow-" + spriteName (p) + ".jpg"));
        return s;
    }
    /** A line round a piece, from the map. */
    const Sprite& outlineOf (int p) const
    {
        auto& s = outlines[p];
        if (s.image.isValid()) return s;
        const auto map = Art::load ("kit-map.png"); if (map.isNull()) return s;
        const int w = map.getWidth(), h = map.getHeight();
        std::vector<juce::uint8> in ((size_t) (w * h), 0);
        { const juce::Image::BitmapData d (map, juce::Image::BitmapData::readOnly); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const int q = pieceOf (d.getPixelPointer (x, y)[0]); in[(size_t) (y * w + x)] = q >= 0 && group (q) == p; } }
        juce::Image im (juce::Image::SingleChannel, w, h, true, juce::SoftwareImageType()); juce::Image::BitmapData d (im, juce::Image::BitmapData::writeOnly);
        for (int y = 2; y < h - 2; ++y) for (int x = 2; x < w - 2; ++x)
        {
            if (in[(size_t) (y * w + x)] != 0) continue;
            int near = 0; for (int j = -2; j <= 2; ++j) for (int i = -2; i <= 2; ++i) if (i * i + j * j <= 5) near += in[(size_t) ((y + j) * w + x + i)];
            *d.getPixelPointer (x, y) = (juce::uint8) juce::jmin (255, near * 40);
        }
        return s = trim (im);
    }

    juce::Rectangle<float> chip (int piece) const
    {
        int place = 0; while (kOrder[place] != piece) ++place;
        const float w = ((float) getWidth() - 16) / (float) kPerRow, h = (kChips - 6) / (float) kChipRows;
        return { 8 + (float) (place % kPerRow) * w + 1.5f, (float) getHeight() - kChips + 3 + (float) (place / kPerRow) * h, w - 3, h - 3 };
    }
    juce::Rectangle<float> pad (int piece) const
    {
        int place = 0; while (kOrder[place] != piece) ++place;
        const auto r = getLocalBounds().toFloat().reduced (14).withTrimmedTop (18);
        const float w = (r.getWidth() - 50) / 6, h = (r.getHeight() - 40) / 5;
        return { r.getX() + (float) (place % 6) * (w + 10), r.getY() + (float) (place / 6) * (h + 10), w, h };
    }
    int pieceAt (juce::Point<float> at) const
    {
        for (int i = 0; i < Drums::numPieces; ++i) if ((electronic() ? pad (i) : chip (i)).contains (at)) return i;
        if (electronic() || at.y > (float) getHeight() - kChips) return -1;
        const auto p = (at.transformedBy (scene().inverted()) * 0.5f).toInt();
        for (int reach : { 0, 2, 4 })   // thin edges are easy to miss
            for (auto o : { juce::Point<int> (0, 0), { reach, 0 }, { -reach, 0 }, { 0, reach }, { 0, -reach } })
                if (const int id = mapAt (p.x + o.x, p.y + o.y); id > 0)
                    if (const int q = pieceOf (id); juce::isPositiveAndBelow (q, (int) Drums::numPieces))
                        return id < 40 && q == Drums::snare ? (p.x < outlineOf (q).area.getCentreX() ? Drums::rimshot : Drums::sideStick) : q;   // its shell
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
        for (int k = 24; k <= 63; ++k) if (Drums::pieceFor (k) == piece) n += drums.noteHits[(size_t) k].load (std::memory_order_relaxed);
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
    /** A war drum has no picture of its own: it lights up the big drums of the kit. */
    float struck (int p) const
    {
        const float all = lit (Drums::thunder);
        switch (p)
        {
            case Drums::floorTom: return juce::jmax (lit (p), all, lit (Drums::warLow));
            case Drums::lowTom:   return juce::jmax (lit (p), all, juce::jmax (lit (Drums::warLow), lit (Drums::warMid)));
            case Drums::midTom:   return juce::jmax (lit (p), all, juce::jmax (lit (Drums::warMid), lit (Drums::warHigh)));
            case Drums::highTom: case Drums::smallTom: return juce::jmax (lit (p), lit (Drums::warHigh));
            case Drums::snare:    return juce::jmax (lit (p), lit (Drums::rimshot), juce::jmax (lit (Drums::sideStick), lit (Drums::warRim)));
            default:              return p == Drums::kick || p == Drums::kick2 ? juce::jmax (lit (p), all) : lit (p);
        }
    }
    float swing (int p, float most) const
    {
        const float t = (float) since[(size_t) p] / 30.0f;
        return t > 1.7f ? 0.0f : most * std::exp (-2.6f * t) * std::sin (t * 15.0f);
    }

    void drawPads (juce::Graphics& g)
    {
        still.paint (g, getWidth(), getHeight(), 100, [this] (juce::Graphics& ig)
        {
            Hardware::brushed (ig, getLocalBounds().toFloat(), juce::Colour (0xff14161a));
            for (int i = 0; i < Drums::numPieces; ++i)
            {
                const auto r = pad (i);
                Hardware::well (ig, r.expanded (3), 9);
                Hardware::vertical (ig, juce::Colour (0xff30343c), juce::Colour (0xff1a1d22), r); ig.fillRoundedRectangle (r, 7);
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
        const auto place = scene(); const auto whole = juce::Rectangle<float> (kArtW, kArtH).transformedBy (place);
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (getLocalBounds().withTrimmedBottom ((int) kChips));
            Art::draw (g, look() + ".jpg", whole);

            // What was hit lights up, and lights what is near it.
            const float k = whole.getWidth() / kArtW * 2;   // from half-size pixels
            auto at = [&] (juce::Rectangle<int> a) { return a.toFloat() * k + whole.getPosition(); };
            const auto hot = tint.interpolatedWith (juce::Colours::white, 0.45f);
            for (int p : { Drums::floorTom, Drums::lowTom, Drums::midTom, Drums::highTom, Drums::smallTom, Drums::sideSnare, Drums::snare, Drums::kick2, Drums::kick })
                if (const float l = struck (p); l > 0.02f)
                { const auto& s = glowOf (p); g.setColour (hot.withAlpha (juce::jmin (1.0f, l))); g.drawImage (s.image, at (s.area), juce::RectanglePlacement::stretchToFit, true); }

            const float pixels = Art::pixelScale (g), size = whole.getWidth() * pixels / kArtW;
            for (int p : { Drums::sizzleCrash, Drums::crash2, Drums::crash, Drums::china, Drums::sizzleRide, Drums::ride, Drums::stack, Drums::closedHat })
            {
                const auto& s = cymbal (p, size); if (s.image.isNull()) continue;
                const auto r = s.area.toFloat() / pixels + whole.getPosition();
                const float l = p == Drums::ride ? juce::jmax (lit (p), lit (Drums::rideBell), lit (Drums::rideEdge)) : p == Drums::closedHat ? juce::jmax (lit (p), lit (Drums::openHat), lit (Drums::footHat), lit (Drums::looseHat)) : lit (p);
                const float turn = p == Drums::ride ? (since[Drums::rideEdge] < juce::jmin (since[Drums::ride], since[Drums::rideBell]) ? swing (Drums::rideEdge, 0.09f) : swing (since[Drums::rideBell] < since[Drums::ride] ? (int) Drums::rideBell : p, 0.035f))
                                 : p == Drums::closedHat ? swing (since[Drums::looseHat] < since[Drums::openHat] ? Drums::looseHat : Drums::openHat, 0.03f) : p == Drums::sizzleRide ? swing (p, 0.035f) : p == Drums::stack ? swing (p, 0.05f) : swing (p, Drums::kinOf (p) == Drums::crash ? 0.12f : 0.10f);
                juce::Graphics::ScopedSaveState spin (g);
                if (turn != 0) g.addTransform (juce::AffineTransform::rotation (turn, r.getCentreX(), r.getCentreY()));
                g.setOpacity (1.0f); g.drawImage (s.image, r);
                if (l > 0.02f) { g.setColour (hot.withAlpha (0.55f * l)); g.drawImage (s.image, r, juce::RectanglePlacement::stretchToFit, true); }
            }
            for (int p : { over, selected })
                if (p >= 0 && p != Drums::clap && ! Drums::isWar (p) && (p == selected || group (p) != group (selected)))
                { const auto& s = outlineOf (group (p)); g.setColour (tint.withAlpha (p == selected ? 0.95f : 0.55f)); g.drawImage (s.image, at (s.area), juce::RectanglePlacement::stretchToFit, true); }
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.55f), 0, juce::Colours::transparentBlack, 34)); g.fillRect (0, 0, getWidth(), 34);   // for the hint
        }
        const auto bar = getLocalBounds().toFloat().removeFromBottom (kChips);
        Hardware::vertical (g, juce::Colour (0xff111317), juce::Colour (0xff0a0b0d), bar); g.fillRect (bar);
        for (int i = 0; i < Drums::numPieces; ++i)
        {
            const auto r = chip (i);
            Hardware::vertical (g, juce::Colour (0xff262a31), juce::Colour (0xff181b20), r); g.fillRoundedRectangle (r, 5);
            if (lit (i) > 0.02f) { g.setColour (tint.withAlpha (0.9f * lit (i))); g.fillRoundedRectangle (r, 5); }
            g.setColour (i == selected ? tint : i == over ? tint.withAlpha (0.6f) : juce::Colours::black); g.drawRoundedRectangle (r, 5, i == selected ? 2.0f : 1.0f);
            label (g, i, r.reduced (2, 1), false);
        }
        hint (g, over >= 0 ? juce::String (Drums::kNames[over]) + "  -  click to play, right-click for your own sound" : juce::String (Drums::hasRecordings() ? "Click the kit to play it. Drop your own sound on any drum." : "The recorded drums are not installed. These are calculated."));
    }
    Drums& drums;
    FileLoader loader;
    Hardware::Still still;   // the pads
    std::map<int, Sprite> sprites, glows;
    mutable std::map<int, Sprite> outlines;
    float spriteScale = 0;
    juce::String spriteLook;
    std::array<int, Drums::numPieces> hits {}, since = [] { std::array<int, Drums::numPieces> a; a.fill (1000); return a; }();
    std::array<float, Drums::numPieces> glow {};
    int selected = 0, over = -1;
    bool moving = false, wasMoving = false;
};

//==============================================================================
/** The bass guitar: play it on the neck. */
class NeckPicture final : public Picture
{
public:
    /** What differs between a bass and a guitar: also in the picture (Tools/SuiteArt/Gear.h). */
    struct Neck { const char *title, *art; const int* strings; int count, frets; float spread, wider, thick, thinner, pegs, pegStep; };
    static Neck bass()     { return { "Bass guitar", "bass.jpg", Bass::kStrings, 4, 15, 15.0f, 5.0f, 3.6f, 0.6f, 16.0f, 14.0f }; }
    static Neck guitar()   { return { "Guitar", "guitar.jpg", Ravenstring::kStrings, 6, 19, 10.0f, 2.6f, 2.9f, 0.36f, 10.0f, 11.0f }; }

    NeckPicture (Device& d, juce::Colour t, const Neck& n) : Picture (d, t, false), neck (n)   { setTitle (neck.title); hits = counts(); }
    ~NeckPicture() override   { play (-1, 0); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (noteAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override   { play (noteAt (e.position), strength (e)); }
    void mouseDrag (const juce::MouseEvent& e) override   { if (down >= 0) if (const int n = noteAt (e.position); n >= 0 && n != down) play (n, strength (e)); }
    void mouseUp (const juce::MouseEvent&) override       { play (-1, 0); }
private:
    static constexpr int kMost = 6;
    static constexpr float kNut = 86.0f, kNeckEnd = 0.70f;
    float neckRight() const   { return (float) getWidth() * kNeckEnd; }
    float fretX (float n) const
    {
        // Real frets stand closer together up the neck.
        const auto part = [] (float k) { return 1.0f - std::pow (2.0f, -k / 12.0f); };
        return kNut + (neckRight() - kNut) * part (n) / part ((float) neck.frets);
    }
    float midY() const                  { return (float) getHeight() * 0.54f; }
    float stringY (int s, float x) const   // 0 = low E, at the bottom as the player's audience sees it
    {
        const float spread = neck.spread + neck.wider * juce::jlimit (0.0f, 1.0f, (x - kNut) / ((float) getWidth() - kNut));
        return midY() + (0.5f * (float) (neck.count - 1) - (float) s) * spread;
    }
    int stringAt (juce::Point<float> p) const   { for (int s = 0; s < neck.count; ++s) if (std::abs (p.y - stringY (s, p.x)) < 0.5f * neck.spread + 2.0f) return s; return -1; }
    int noteAt (juce::Point<float> p) const
    {
        const int s = stringAt (p);
        if (s < 0 || p.x < 20) return -1;
        if (p.x < kNut || p.x > neckRight()) return neck.strings[s];   // the open string
        for (int f = 1; f <= neck.frets; ++f) if (p.x < fretX ((float) f)) return neck.strings[s] + f;
        return -1;
    }
    float strength (const juce::MouseEvent& e) const   { return juce::jlimit (0.45f, 1.0f, 0.6f + 0.4f * e.position.x / (float) getWidth()); }
    void play (int note, float velocity)
    {
        if (down >= 0) device.audition (down, 0);
        if ((down = note) >= 0) device.audition (note, velocity);
    }
    /** String and fret for a note, low on the neck. */
    std::pair<int, int> place (int note) const
    {
        for (int s = neck.count; --s >= 0;) if (note >= neck.strings[s]) return { s, juce::jmin (neck.frets, note - neck.strings[s]) };
        return { 0, 0 };
    }
    std::array<int, 128> counts() const   { std::array<int, 128> a; for (size_t i = 0; i < 128; ++i) a[i] = device.noteHits[i].load (std::memory_order_relaxed); return a; }
    void tick() override
    {
        const auto now = counts();
        for (size_t i = 0; i < 128; ++i) if (now[i] != hits[i]) { const auto [s, f] = place ((int) i); shake[(size_t) s] = 1; fret[(size_t) s] = f; note[(size_t) s] = (int) i; }
        hits = now; ++frame;
        moving = false;
        for (size_t s = 0; s < (size_t) neck.count; ++s)
        {
            shake[s] *= note[s] >= 0 && device.noteDown[(size_t) note[s]].load (std::memory_order_relaxed) ? 0.965f : 0.75f;
            moving = moving || shake[s] > 0.01f;
        }
    }
    bool isMoving() override   { return moving || std::exchange (wasMoving, moving); }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const bool acoustic = neck.count == 6 && index ("wood") != Ravenstring::electric;
        Art::draw (g, acoustic ? "guitar-acoustic.jpg" : neck.art, r);   // its frets and pegs are where fretX() and stringY() say
        for (int s = 0; s < neck.count; ++s)
        {
            const auto k = (size_t) s;
            const float thick = neck.thick - neck.thinner * (float) s, x0 = kNut - 4, x1 = (float) getWidth() - 40, a = shake[k];
            const float held = a > 0.02f && fret[k] > 0 ? fretX ((float) fret[k]) : x0;
            juce::Path p; p.startNewSubPath (neck.pegs + (float) (neck.count - 1 - s) * neck.pegStep, stringY (s, 0)); p.lineTo (x0, stringY (s, x0)); p.lineTo (held, stringY (s, held));
            const float wide = a * 4.2f * ((frame & 1) ? 1.0f : -1.0f);
            for (int i = 1; i <= 24; ++i) { const float t = (float) i / 24, x = held + (x1 - held) * t; p.lineTo (x, stringY (s, x) + wide * std::sin (t * juce::MathConstants<float>::pi)); }
            if (a > 0.02f)
            {
                juce::Path blur; for (int side : { -1, 1 }) for (int i = 0; i <= 24; ++i) { const float t = side < 0 ? (float) i / 24 : 1 - (float) i / 24, x = held + (x1 - held) * t, y = stringY (s, x) + (float) side * 4.6f * a * std::sin (t * juce::MathConstants<float>::pi); if (side < 0 && i == 0) blur.startNewSubPath (x, y); else blur.lineTo (x, y); }
                blur.closeSubPath(); g.setColour (tint.withAlpha (0.35f * juce::jmin (1.0f, a * 2))); g.fillPath (blur);
            }
            g.setColour (juce::Colours::black.withAlpha (0.45f)); g.strokePath (p, juce::PathStrokeType (thick), juce::AffineTransform::translation (0, 3.5f));
            g.setColour (juce::Colour (0xff6f757e)); g.strokePath (p, juce::PathStrokeType (thick)); g.setColour (juce::Colour (0xffe9eef4)); g.strokePath (p, juce::PathStrokeType (thick * 0.38f), juce::AffineTransform::translation (0, -thick * 0.18f));
            if (a > 0.04f)
            {
                const float fx = fret[k] > 0 ? (fretX ((float) fret[k] - 1) + held) * 0.5f : kNut - 16;
                const juce::Point<float> c (fx, stringY (s, fx));
                g.setColour (tint.withAlpha (0.35f * a)); g.fillEllipse (juce::Rectangle<float> (30, 30).withCentre (c)); g.setColour (tint.withAlpha (juce::jmin (1.0f, a * 1.5f))); g.fillEllipse (juce::Rectangle<float> (17, 17).withCentre (c));
                g.setColour (Theme::textOn (tint).withAlpha (juce::jmin (1.0f, a * 1.5f))); g.setFont (uiFont (8.0f, true)); g.drawText (juce::MidiMessage::getMidiNoteName (note[k], true, false, 4), juce::Rectangle<float> (24, 14).withCentre (c), juce::Justification::centred);
            }
        }
        hint (g, RecordingLibrary::installed() ? "Click the strings to play. Further right is harder." : "The recordings are not installed. These strings are calculated.");
    }
    std::array<int, 128> hits {};
    std::array<float, kMost> shake {};
    std::array<int, kMost> fret {}, note { -1, -1, -1, -1, -1, -1 };
    const Neck neck;
    int down = -1, frame = 0;
    bool moving = false, wasMoving = false;
};

//==============================================================================
/** The instrument that is chosen, to be played with the mouse. The harp stands by
    the water, its strings in the scale of the drone's key; the others are in
    FolkPicture.h. Notes that arrive shake strings and cover holes. */
class HarpPicture final : public Picture
{
public:
    HarpPicture (Device& d, juce::Colour t) : Picture (d, t, true)   { setTitle ("Instrument to play"); hits = counts(); }
    ~HarpPicture() override   { play (-1, 0); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor ((harp() ? stringAt (e.position, 5) : folkNote (e)) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override   { last = e.position; if (harp()) play (stringAt (e.position, 6), strength (e)); else sound (folkNote (e), strengthAt (e)); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! harp())
        {
            const auto from = std::exchange (last, e.position); const int steps = juce::jlimit (1, 24, (int) (from.getDistanceFrom (last) / 3));
            for (int i = 1; i <= steps; ++i) if (const int n = folkNote (e.withNewPosition (from + (last - from) * ((float) i / (float) steps))); n >= 0 && n != down && kind() != Celtic::drum) sound (n, strengthAt (e));
            return;
        }
        // every string the mouse has crossed since
        const auto from = std::exchange (last, e.position); const bool right = last.x >= from.x;
        for (int k = 0; k < kStrings; ++k)
        {
            const int s = right ? k : kStrings - 1 - k; const auto l = line (s); const float x = l.getStartX();
            if ((from.x < x) == (last.x < x)) continue;
            const float y = from.y + (last.y - from.y) * (x - from.x) / (last.x - from.x);
            if (y >= l.getStartY() - 8 && y <= l.getEndY() + 8) play (s, juce::jlimit (0.35f, 1.0f, 0.45f + std::abs (last.x - from.x) / 90.0f));
        }
    }
    void mouseUp (const juce::MouseEvent&) override       { play (-1, 0); }
private:
    int kind() const    { return index ("kind"); }
    bool harp() const   { return kind() == Celtic::harp; }
    int folkNote (const juce::MouseEvent& e) const
    {
        return FolkPicture::noteAt (kind(), { e.position.x * FolkShapes::kW / (float) getWidth(), e.position.y * FolkShapes::kH / (float) getHeight() }, index ("key"), e.mods.isShiftDown());
    }
    float strengthAt (const juce::MouseEvent& e) const   { return kind() == Celtic::drum ? 0.9f : juce::jlimit (0.5f, 1.0f, 0.6f + 0.4f * e.position.x / (float) getWidth()); }

    static constexpr int kStrings = 22;
    static float strength (const juce::MouseEvent& e)   { return e.mods.isShiftDown() ? 1.0f : 0.75f; }
    /** Where a point of the harp is, in the harp's own measure (Tools/SuiteArt/Lands.h, "fey-harp"). */
    juce::Point<float> at (float x, float y) const
    {
        const float unit = (float) getWidth() * 0.5f / 7.9f;
        return { (float) getWidth() * 0.5f + x * unit, (float) getHeight() * 0.5f - (2.05f + y - 3.9f) * unit };
    }
    /** From neck to body, the longest at the pillar. */
    juce::Line<float> line (int s) const
    {
        static constexpr float kNeck[][2] { { -1.10f, 2.50f }, { -0.80f, 2.93f }, { -0.10f, 2.80f }, { 0.55f, 3.00f }, { 1.28f, 3.62f } };
        const float x = -0.86f + 1.72f * (float) s / (kStrings - 1); int i = 0; while (i < 3 && x > kNeck[i + 1][0]) ++i;
        const float t = (x - kNeck[i][0]) / (kNeck[i + 1][0] - kNeck[i][0]), top = kNeck[i][1] + t * (kNeck[i + 1][1] - kNeck[i][1]);
        return { at (x, top - 0.08f), at (x, 0.10f + (0.98f - x) * 2.40f / 2.08f + 0.20f) };
    }
    int stringAt (juce::Point<float> p, float near) const
    {
        int best = -1; for (int s = 0; s < kStrings; ++s) { const auto l = line (s); if (const float d = std::abs (p.x - l.getStartX()); d < near && p.y >= l.getStartY() - 8 && p.y <= l.getEndY() + 8) { near = d; best = s; } }
        return best;
    }
    int noteOf (int s) const
    {
        static constexpr int kMajor[] { 0, 2, 4, 5, 7, 9, 11 };
        const int step = kStrings - 1 - s; return 48 + index ("key") + 12 * (step / 7) + kMajor[step % 7];
    }
    void play (int s, float velocity)   { sound (s >= 0 ? noteOf (s) : -1, velocity); }
    void sound (int note, float velocity)
    {
        if (down >= 0) device.audition (down, 0);
        down = note;
        if (down >= 0) device.audition (down, velocity);
    }
    std::array<int, 128> counts() const   { std::array<int, 128> a; for (size_t i = 0; i < 128; ++i) a[i] = device.noteHits[i].load (std::memory_order_relaxed); return a; }

    void tick() override
    {
        clock += 1.0f / 30; const auto now = counts();
        for (auto& s : shake) s *= 0.90f;
        for (size_t n = 0; n < 128; ++n)
            if (now[n] != hits[n]) glow[n] = 1;
            else { const bool on = Celtic::isHeld (kind()) && device.noteDown[n].load (std::memory_order_relaxed); glow[n] = on ? juce::jmax (0.8f, glow[n] * 0.98f) : glow[n] * (Celtic::isHeld (kind()) ? 0.70f : 0.90f); }
        if (! harp()) { hits = now; return; }
        for (int n = 0; n < 128; ++n) if (now[(size_t) n] != hits[(size_t) n])
        {
            int best = 0; for (int s = 1; s < kStrings; ++s) if (std::abs (noteOf (s) - n) < std::abs (noteOf (best) - n)) best = s;
            shake[(size_t) best] = 1; const auto l = line (best);
            for (int k = 0; k < 5; ++k) { auto& m = motes[next++ % motes.size()]; m = { l.getPointAlongLineProportionally (random.nextFloat()), { random.nextFloat() - 0.5f, -0.25f - 0.6f * random.nextFloat() }, 1, 1.4f + 1.8f * random.nextFloat() }; }
        }
        hits = now;
        for (auto& m : motes)
        {
            if (m.life > 0) { m.life -= 0.014f; m.p += m.go; m.go.x += 0.02f * (random.nextFloat() - 0.5f); }
            else if (random.nextFloat() < 0.006f) m = { { random.nextFloat() * (float) getWidth(), (float) getHeight() * (0.45f + 0.5f * random.nextFloat()) }, { 0.3f * (random.nextFloat() - 0.5f), -0.12f * random.nextFloat() }, 1, 1.0f + 1.2f * random.nextFloat() };
        }
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        if (! harp())
        {
            Art::draw (g, FolkPicture::artFor (kind()), r);
            juce::Graphics::ScopedSaveState s (g); g.addTransform (juce::AffineTransform::scale (r.getWidth() / FolkShapes::kW, r.getHeight() / FolkShapes::kH));
            const bool wind = Celtic::isHeld (kind()) && kind() != Celtic::fiddle; int loudest = 0;   // one fingering at a time
            for (int n = 1; n < 128; ++n) if (glow[(size_t) n] > glow[(size_t) loudest]) loudest = n;
            for (int n = 0; n < 128; ++n) if (glow[(size_t) n] > 0.03f && (! wind || n == loudest)) FolkPicture::light (g, kind(), n, glow[(size_t) n], clock * 60 + (float) n, index ("key"), tint);
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.6f), 0, juce::Colours::transparentBlack, 34)); g.fillRect (0.0f, 0.0f, FolkShapes::kW, 34.0f);   // for the hint
        }
        if (! harp()) { hint (g, RecordingLibrary::installed() ? FolkPicture::hintFor (kind()) : "The recorded instruments are not installed: you hear a calculated version."); return; }
        const float high = r.getWidth() * 561.0f / 1564.0f;
        Art::draw (g, "land-fey-harp.jpg", { r.getX(), r.getCentreY() - high * 0.5f, r.getWidth(), high });
        const float mist = 0.01f * get ("mist");
        for (int i = 0; i < 4; ++i)
        {
            const float wide = r.getWidth() * 0.8f, x = std::fmod (clock * (6.0f + 3.0f * (float) i) + 330.0f * (float) i, r.getWidth() + wide) - wide * 0.5f, y = r.getHeight() * (0.62f + 0.10f * (float) i);
            juce::ColourGradient c (tint.brighter (0.9f).withAlpha (0.04f + 0.20f * mist), 0, 0, tint.withAlpha (0.0f), 1, 0, true);
            juce::Graphics::ScopedSaveState s (g); g.addTransform (juce::AffineTransform::scale (wide * 0.5f, 26 + 26 * mist).translated (x, y)); g.setGradientFill (c); g.fillEllipse (-1, -1, 2, 2);
        }
        for (int s = 0; s < kStrings; ++s)
        {
            const auto l = line (s); const float a = shake[(size_t) s], swing = a * 2.6f * std::sin (clock * 60 + (float) s);
            juce::Path p; p.startNewSubPath (l.getStart()); p.quadraticTo (l.getPointAlongLineProportionally (0.5f).translated (swing, 0), l.getEnd());
            if (a > 0.03f) { g.setColour (tint.brighter (0.6f).withAlpha (0.35f * a)); g.strokePath (p, juce::PathStrokeType (5)); }
            const auto rest = s % 7 == 0 ? juce::Colour (0xffe8a08c) : juce::Colour (0xffe9dfc4);   // the root is marked, as on a real harp
            g.setColour (rest.interpolatedWith (juce::Colours::white, a).withAlpha (0.62f + 0.38f * a)); g.strokePath (p, juce::PathStrokeType (0.9f + 0.6f * a));
        }
        for (auto& m : motes) if (m.life > 0)
        {
            const float a = juce::jmin (1.0f, 2.2f * m.life, 6 * (1 - m.life));
            g.setColour (tint.brighter (0.9f).withAlpha (0.16f * a)); g.fillEllipse (juce::Rectangle<float> (4 * m.size, 4 * m.size).withCentre (m.p));
            g.setColour (juce::Colour (0xfff4ffe0).withAlpha (0.85f * a)); g.fillEllipse (juce::Rectangle<float> (m.size, m.size).withCentre (m.p));
        }
        hint (g, RecordingLibrary::installed() ? "Sweep across the strings to play. They are tuned to the drone's key." : "The recorded instruments are not installed: you hear a calculated version.");
    }
    struct Mote { juce::Point<float> p, go; float life = 0, size = 1; };
    std::array<Mote, 60> motes {};
    std::array<float, kStrings> shake {};
    std::array<float, 128> glow {};
    std::array<int, 128> hits {};
    juce::Point<float> last;
    float clock = 0; int down = -1; size_t next = 0;
    juce::Random random { 5 };
};

//==============================================================================
/** The world a soundscape plays in. The light in the air is Intensity and
    Motion; the layers stand along the bottom, each lit as loud as it is. */
class WorldPicture final : public Picture
{
public:
    WorldPicture (Soundscapes& s, juce::Colour t) : Picture (s, t, true), scape (s)   { setTitle ("The world, with its layers"); setWantsKeyboardFocus (false); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int now = layerAt (e.position); if (std::exchange (over, now) != now) repaint();
        setMouseCursor (now >= 0 ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    }
    void mouseExit (const juce::MouseEvent&) override   { over = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        layer = layerAt (e.position);
        if (layer >= 0) { const char* id = Soundscapes::kLayerIds[layer]; grab ({ id }); from = get (id); return; }
        grab ({ "mot", "int" }); mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (layer >= 0) { put (Soundscapes::kLayerIds[layer], juce::jlimit (0.0f, 200.0f, from + 200.0f * (float) e.getDistanceFromDragStartX() / (cell (layer).getWidth() - 18))); return; }   // the mark follows the mouse
        const auto a = air(); putNorm ("mot", (e.position.x - a.getX()) / a.getWidth()); putNorm ("int", 1 - (e.position.y - a.getY()) / a.getHeight());
    }
    void mouseUp (const juce::MouseEvent& e) override   { layer = -1; Picture::mouseUp (e); }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {   // off, and back as the world has it
        if (const int l = layerAt (e.position); l >= 0) { const char* id = Soundscapes::kLayerIds[l]; setOnce (id, get (id) > 0 ? 0.0f : 100.0f); }
    }
private:
    static constexpr float kStrip = 62;
    juce::Rectangle<float> air() const          { return getLocalBounds().toFloat().withTrimmedBottom (kStrip).reduced (26, 24); }
    juce::Rectangle<float> cell (int i) const   { const float w = ((float) getWidth() - 16) / (float) Soundscapes::numLayers; return { 8 + w * (float) i, (float) getHeight() - kStrip, w, kStrip - 6 }; }
    int layerAt (juce::Point<float> p) const    { for (int i = 0; i < Soundscapes::numLayers; ++i) if (cell (i).contains (p)) return i; return -1; }
    const Soundscapes::World& world() const     { return Soundscapes::worlds()[(size_t) index ("world")]; }

    void tick() override
    {
        clock += 1.0f / 30;
        for (int i = 0; i < Soundscapes::numLayers; ++i) shine[i] = juce::jmax (shine[i] * 0.88f, juce::jlimit (0.0f, 1.0f, 1.0f + gainToDb (scape.activity[(size_t) i].load (std::memory_order_relaxed)) / 42.0f));
        const auto& w = world(); const float move = 0.4f + 0.012f * get ("mot");
        if (w.thunder > 0) { flash *= 0.80f; if (random.nextFloat() < 0.004f + 0.02f * shine[Soundscapes::drums] * shine[Soundscapes::drums]) flash = 0.5f + 0.5f * random.nextFloat(); } else flash = 0;
        flicker += 0.35f * (random.nextFloat() - flicker);
        for (auto& p : bits)
        {
            if ((p.life -= 1.0f / 30) <= 0) { p = { random.nextFloat() * 1.1f - 0.05f, random.nextFloat(), 0.4f + 0.6f * random.nextFloat(), random.nextFloat() * 6.28f, 2 + 5 * random.nextFloat() }; p.whole = p.life; if (w.fire > 0) { p.x = (index ("world") == 5 ? 0.78f : 0.495f) + 0.05f * (random.nextFloat() - 0.5f); p.y = index ("world") == 5 ? 0.66f : 0.80f; p.life = p.whole = 1 + 2.5f * random.nextFloat(); } }
            if (w.rain > 0)      { p.x -= 0.003f * p.size; p.y += 0.055f * p.size; if (p.y > 1) { p.y = -0.05f; p.x = random.nextFloat() * 1.1f; } }
            else if (w.fire > 0) { p.y -= 0.0045f * p.size; p.x += 0.0012f * std::sin (clock * 2 + p.turn); }
            else if (index ("world") == 4) { p.y += 0.0022f * p.size * move; p.x += 0.0011f * std::sin (clock * 0.8f + p.turn) + 0.0008f; }
            else                 { p.y -= 0.0006f * p.size * move; p.x += 0.0010f * move * std::sin (clock * 0.5f + p.turn); }
        }
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        static constexpr const char* kFiles[Soundscapes::kWorlds] = { "land-highland-dawn.jpg", "land-sea-cliffs.jpg", "land-old-forest.jpg", "land-stone-circle.jpg", "land-winter-loch.jpg", "land-great-hall.jpg", "land-storm-ridge.jpg", "land-otherworld.jpg" };
        const int which = index ("world"); const auto& w = world(); const float force = 0.01f * get ("int");
        // The picture keeps its shape: when there is less room, the sky and the foreground are cut.
        const float high = r.getWidth() * 561.0f / 1564.0f;
        Art::draw (g, kFiles[which], { r.getX(), r.getY() - 0.45f * juce::jmax (0.0f, high - r.getHeight()), r.getWidth(), high });
        if (flash > 0.02f) { g.setColour (juce::Colour (0xffc9dcff).withAlpha (0.30f * flash)); g.fillRect (r); }
        // Mist drifts through, thicker when little is going on.
        for (int i = 0; i < 4; ++i)
        {
            const float wide = r.getWidth() * 0.9f, x = std::fmod (clock * (5.0f + 3.0f * (float) i) + 370.0f * (float) i, r.getWidth() + wide) - wide * 0.5f, y = r.getHeight() * (0.55f + 0.09f * (float) i);
            juce::ColourGradient c (juce::Colours::white.withAlpha (0.055f + 0.05f * (1 - force)), 0, 0, juce::Colours::transparentWhite, 1, 0, true);
            juce::Graphics::ScopedSaveState s (g); g.addTransform (juce::AffineTransform::scale (wide * 0.5f, 34).translated (x, y)); g.setGradientFill (c); g.fillEllipse (-1, -1, 2, 2);
        }
        for (auto& p : bits)
        {
            const float x = r.getX() + p.x * r.getWidth(), y = r.getY() + p.y * r.getHeight(), a = juce::jmin (1.0f, 3 * p.life / juce::jmax (0.1f, p.whole), 6 * (1 - p.life / juce::jmax (0.1f, p.whole)));
            if (w.rain > 0)      { g.setColour (juce::Colours::white.withAlpha (0.16f * p.size)); g.drawLine (x, y, x - 1.5f * p.size, y + 17 * p.size, 0.9f); }
            else if (w.fire > 0) { g.setColour (juce::Colour (0xffffa040).withAlpha (0.9f * a)); g.fillEllipse (juce::Rectangle<float> (2.2f * p.size, 2.2f * p.size).withCentre ({ x, y })); }
            else                 { const auto c = which == 4 ? juce::Colours::white : which == 7 ? juce::Colour (0xffa8f4ff) : juce::Colour (0xffffe9c0); const float size = (which == 4 ? 3.0f : 2.2f) * p.size;
                                   g.setColour (c.withAlpha ((which == 7 ? 0.75f : which == 4 ? 0.6f : 0.35f) * a)); g.fillEllipse (juce::Rectangle<float> (size, size).withCentre ({ x, y })); }
        }

        const auto a = air(); const juce::Point<float> light (a.getX() + norm ("mot") * a.getWidth(), a.getBottom() - norm ("int") * a.getHeight());
        {
            const float size = 46 + 60 * force + 5 * flicker * (float) (w.fire > 0);
            juce::ColourGradient c (tint.brighter (0.8f).withAlpha (0.55f), light.x, light.y, tint.withAlpha (0.0f), light.x + size, light.y, true); c.addColour (0.25, tint.withAlpha (0.28f));
            g.setGradientFill (c); g.fillEllipse (juce::Rectangle<float> (2 * size, 2 * size).withCentre (light));
            g.setColour (juce::Colours::white.withAlpha (0.95f)); g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre (light));
            g.setColour (juce::Colours::white.withAlpha (0.6f)); g.drawEllipse (juce::Rectangle<float> (21, 21).withCentre (light), 1.2f);
        }
        if (layer < 0 && isMouseButtonDown()) bubble (g, light.translated (0, -24), "Intensity " + text ("int") + "   Motion " + text ("mot"));

        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::transparentBlack, r.getBottom() - kStrip - 34, juce::Colours::black.withAlpha (0.80f), r.getBottom() - 12));
        g.fillRect (r.withTop (r.getBottom() - kStrip - 34));
        for (int i = 0; i < Soundscapes::numLayers; ++i)
        {
            const auto c = cell (i).reduced (5, 0); const float v = get (Soundscapes::kLayerIds[i]) / 200, lit = shine[i];
            const bool hot = i == over || i == layer;
            g.setColour (juce::Colours::white.withAlpha (v > 0 ? hot ? 1.0f : 0.86f : 0.40f)); g.setFont (uiFont (9.5f, true));
            g.drawText (hot ? text (Soundscapes::kLayerIds[i]) : juce::String (Soundscapes::kLayerNames[i]), c.withHeight (18), juce::Justification::centred);
            const auto bar = juce::Rectangle<float> (c.getX() + 4, c.getY() + 26, c.getWidth() - 8, 7);
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (bar.expanded (1), 4.5f);
            g.setColour (juce::Colours::white.withAlpha (0.14f)); g.fillRoundedRectangle (bar, 3.5f);
            if (v > 0)
            {
                const auto on = bar.withWidth (juce::jmax (7.0f, bar.getWidth() * v));
                g.setColour (tint.withAlpha (0.55f)); g.fillRoundedRectangle (on, 3.5f);
                g.setColour (tint.brighter (0.9f).withAlpha (0.9f * lit)); g.fillRoundedRectangle (on, 3.5f);
                if (lit > 0.05f) { g.setColour (tint.withAlpha (0.22f * lit)); g.fillRoundedRectangle (on.expanded (4), 7); }
            }
            g.setColour (juce::Colours::white.withAlpha (hot ? 1.0f : 0.75f)); g.fillRoundedRectangle (juce::Rectangle<float> (3, 13).withCentre ({ bar.getX() + bar.getWidth() * v, bar.getCentreY() }), 1.5f);
            g.setColour (juce::Colours::white.withAlpha (0.35f)); g.drawVerticalLine (juce::roundToInt (bar.getCentreX()), bar.getBottom() + 3, bar.getBottom() + 7);   // as the world has it
        }
        hint (g, ! RecordingLibrary::installed() ? "The recorded instruments are not installed: you hear a calculated version." : scape.loadingNow.load() ? "Loading the instruments..." : "Hold a chord. Drag the light: up for more power, right for more movement. Drag a layer left or right, double-click to mute it.");
    }
    struct Bit { float x = 0, y = 0, size = 1, turn = 0, life = 0, whole = 1; };
    Soundscapes& scape;
    std::array<Bit, 70> bits {};
    float shine[Soundscapes::numLayers] {}, clock = 0, flash = 0, flicker = 0, from = 0;
    int layer = -1, over = -1;
    juce::Random random { 11 };
};

//==============================================================================
/** Pedals, the amp and a cabinet with a microphone in front of it. */
class AmpPicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    AmpPicture (Amp& a, juce::Colour t) : Picture (a, t, true), amp (a)   { setTitle ("Amp and cabinet"); }
    void mouseMove (const juce::MouseEvent& e) override   { setMouseCursor (pedal (0).contains (e.position) || pedal (1).contains (e.position) || cabinet().contains (e.position) || (index ("model") == Amp::kCapture && head().contains (e.position)) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        what = pedal (0).contains (e.position) ? 0 : pedal (1).contains (e.position) ? 1 : cabinet().contains (e.position) ? 2 : -1;
        if (index ("model") == Amp::kCapture && head().contains (e.position)) { loader.choose (*this, amp, "Load a Capture of an Amp", Amp::captureSlot, "*.nam"); return; }
        if (what == 0 || what == 1) { id = what == 0 ? "gthr" : "bdrv"; grab ({ id }); from = norm (id); }
        if (what == 2)
        {
            if (index ("cab") == Amp::ownCab && (! amp.hasOwnCab() || e.mods.isPopupMenu())) { what = -1; loader.choose (*this, amp, "Load a Cabinet Impulse Response", 0); return; }
            if (hasMic()) { grab ({ "mic", "dist" }); mouseDrag (e); } else what = -1;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if ((what == 0 || what == 1) && e.mouseWasDraggedSinceMouseDown()) putNorm (id, from + (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 180.0f);
        if (what == 2) { const auto s = speaker(); putNorm ("mic", std::abs (e.position.x - s.getCentreX()) / (s.getWidth() * 0.5f)); putNorm ("dist", (e.position.y - s.getCentreY()) / (s.getHeight() * 0.62f)); }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int was = std::exchange (what, -1);
        Picture::mouseUp (e);
        if ((was == 0 || was == 1) && ! e.mouseWasDraggedSinceMouseDown()) { const char* on = was == 0 ? "gon" : "bon"; setOnce (on, isOn (on) ? 0.0f : 1.0f); }
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override       { return isSoundFile (f) || isCapture (f); }
    void filesDropped (const juce::StringArray& f, int, int) override       
    {
        if (isCapture (f)) { loader.open (*this, amp, juce::File (f[0]), Amp::captureSlot); if (amp.hasCapture()) setOnce ("model", (float) Amp::kCapture); return; }
        loader.open (*this, amp, juce::File (f[0]), Amp::cabSlot); if (amp.hasOwnCab()) setOnce ("cab", (float) Amp::ownCab);
    }

private:
    static bool isCapture (const juce::StringArray& f)   { return f.size() == 1 && juce::File (f[0]).hasFileExtension ("nam"); }
    bool hasMic() const   { return index ("cab") < Amp::ownCab; }
    juce::Rectangle<float> pedal (int i) const   { return { 18.0f + (float) i * 104.0f, 40, 92, (float) getHeight() - 62 }; }
    juce::Rectangle<float> head() const          { return { 236, 40, (float) getWidth() - 236 - (float) getHeight() - 34, (float) getHeight() - 62 }; }
    juce::Rectangle<float> cabinet() const       { return { (float) getWidth() - (float) getHeight() - 14, 30, (float) getHeight(), (float) getHeight() - 42 }; }

    juce::Rectangle<float> speaker() const       { const auto c = cabinet(); return juce::Rectangle<float> (c.getHeight() * 0.74f, c.getHeight() * 0.74f).withCentre (c.getCentre().translated (0, -6)); }

    void draw (juce::Graphics& g, juce::Rectangle<float>) override
    {
        using namespace Hardware;
        const auto whole = getLocalBounds().toFloat();
        Art::draw (g, "amp.jpg", whole);   // laid out like pedal(), head() and cabinet()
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
        g.setColour (juce::Colour (0xffff8a34).withAlpha (0.30f + 0.25f * norm ("gain") + 0.45f * heat));
        g.drawImage (Art::light ("amp-glow.jpg"), whole, juce::RectanglePlacement::stretchToFit, true);
        const auto badge = juce::Rectangle<float> (196, 22).withCentre ({ h.getCentreX(), h.getBottom() - 25 });
        g.setColour (juce::Colour (0xffe6eaf0)); g.setFont (uiFont (12.0f, true).withExtraKerningFactor (0.14f)); g.drawFittedText (badgeText(), badge.toNearestInt(), juce::Justification::centred, 1, 0.6f);
        led (g, { h.getRight() - 20, h.getBottom() - 25 }, juce::Colour (0xffff5a3c), 0.7f + 0.3f * heat, 9);

        const auto c = cabinet(), s = speaker();
        const int box = index ("cab");
        if (box == Amp::noCab) { g.setColour (juce::Colours::black.withAlpha (0.72f)); g.fillRect (c.expanded (4)); }
        if (hasMic())
        {
            const juce::Point<float> m (s.getCentreX() + norm ("mic") * s.getWidth() * 0.5f, s.getCentreY() + norm ("dist") * s.getHeight() * 0.62f);
            const auto body = juce::Rectangle<float> (29, 29).withCentre (m);
            g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), m.translated (4, 8), juce::Colours::transparentBlack, m.translated (4, 34), true)); g.fillEllipse (body.expanded (14).translated (4, 8));
            Art::draw (g, "mic.png", juce::Rectangle<float> (60, 100).withCentre (m.translated (0, 32)));
            g.setColour (tint); g.drawEllipse (body.expanded (1.5f), 2.0f);
        }
        juce::String below = text ("cab");
        if (box == Amp::ownCab) below = amp.hasOwnCab() ? amp.getMediaFile().getFileNameWithoutExtension() : amp.getMediaFile() != juce::File() ? "Missing: " + amp.getMediaFile().getFileName() : juce::String ("Click to load an IR");
        else if (hasMic()) below << (norm ("mic") < 0.33f ? ": bright" : norm ("mic") < 0.66f ? ": balanced" : ": dark");
        g.setColour (Theme::textMain); g.setFont (uiFont (9.5f, true)); g.drawFittedText (below, c.withTop (c.getBottom() - 19).withHeight (15).toNearestInt(), juce::Justification::centred, 1);
        if (index ("model") == Amp::kCapture) hint (g, amp.captureHasCab() && box != Amp::noCab ? "This capture has a cabinet of its own: set Cabinet to None." : "Click the amp to load a capture (.nam), or drop one here. Gain is how hard it is driven.");
        else hint (g, "Click a pedal to switch it on, drag it to adjust it. Drag the mic across the speaker: middle is bright, edge is dark.");
    }
    juce::String badgeText() const
    {
        if (index ("model") != Amp::kCapture) return text ("model").toUpperCase();
        const auto f = amp.getMediaFile (Amp::captureSlot);
        return amp.hasCapture() ? f.getFileNameWithoutExtension() : f != juce::File() ? "Missing: " + f.getFileName() : juce::String ("CLICK TO LOAD");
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
