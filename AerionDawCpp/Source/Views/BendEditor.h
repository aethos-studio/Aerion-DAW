#pragma once
#include "../Score/Technique.h"
#include "../UI/ThemeTokens.h"

/** Draws a bend or a move of the whammy bar along one note: points to drag, and
    the usual shapes as buttons. */
class BendEditor final : public juce::Component
{
public:
    using Curve = Aerion::Score::Curve;

    BendEditor (Curve c, bool isWhammy, std::function<void (const Curve&)> f) : curve (std::move (c)), whammy (isWhammy), onChange (std::move (f))
    {
        struct Shape { const char* name; Curve curve; };
        const std::vector<Shape> shapes = whammy
            ? std::vector<Shape> { { "Dip", { { 0, 0 }, { 30, -2 }, { 60, 0 } } }, { "Dive", { { 0, 0 }, { 60, -6 } } }, { "Raise", { { 0, 0 }, { 60, 2 } } }, { "Return", { { 0, -2 }, { 30, 0 }, { 60, 0 } } } }
            : std::vector<Shape> { { "Bend", { { 0, 0 }, { 30, 2 }, { 60, 2 } } }, { "Release", { { 0, 0 }, { 20, 2 }, { 35, 2 }, { 50, 0 }, { 60, 0 } } },
                                   { "Pre-Bend", { { 0, 2 }, { 60, 2 } } }, { "Pre-Release", { { 0, 2 }, { 25, 2 }, { 50, 0 }, { 60, 0 } } } };
        for (auto& s : shapes)
        {
            auto* b = buttons.add (new juce::TextButton (s.name));
            b->onClick = [this, shape = s.curve] { set (shape); };
        }
        buttons.add (new juce::TextButton ("None"))->onClick = [this] { set ({}); };
        for (auto* b : buttons)
        {
            b->setColour (juce::TextButton::buttonColourId, Theme::surface);
            addAndMakeVisible (b);
        }
        setTitle (whammy ? "Whammy bar" : "Bend");
        setSize (380, 232);
    }

    void resized() override
    {
        auto top = getLocalBounds().reduced (8).removeFromTop (22);
        const int w = top.getWidth() / buttons.size();
        for (auto* b : buttons) b->setBounds (top.removeFromLeft (w).reduced (2, 0));
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = grid();
        g.setFont (Theme::uiSize (8.0f));
        for (int half = lowest() * 2; half <= kTop * 2; ++half)       // half semitones: quarter tones
        {
            const float y = yOf ((float) half * 0.5f);
            const bool tone = half % 4 == 0;
            g.setColour (Theme::border.withAlpha (half == 0 ? 1.0f : tone ? 0.8f : 0.3f));
            g.fillRect (r.getX(), y - 0.5f, r.getWidth(), half == 0 ? 1.5f : 1.0f);
            if (tone)
            {
                g.setColour (Theme::textMuted);
                g.drawText (half == 0 ? juce::String ("0") : juce::String (std::abs (half) / 4) + (std::abs (half) == 4 ? " tone" : " tones"),
                            juce::Rectangle<float> (0.0f, y - 7.0f, r.getX() - 5.0f, 14.0f), juce::Justification::centredRight, false);
            }
        }
        for (int at = 0; at <= 60; at += 5)
        {
            g.setColour (Theme::border.withAlpha (at % 15 == 0 ? 0.8f : 0.3f));
            g.fillRect (xOf (at) - 0.5f, r.getY(), 1.0f, r.getHeight());
        }
        juce::Path p;
        p.startNewSubPath (r.getX(), yOf (Aerion::Score::valueAt (curve, 0.0f)));
        for (auto& c : curve) p.lineTo (xOf (c.at), yOf (c.semitones));
        p.lineTo (r.getRight(), yOf (Aerion::Score::valueAt (curve, 60.0f)));
        g.setColour (Theme::active);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const auto dot = juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ xOf (curve[i].at), yOf (curve[i].semitones) });
            g.setColour ((int) i == held ? Theme::textMain : Theme::active);
            g.fillEllipse (dot);
        }
        g.setColour (Theme::textMuted);
        g.drawText ("Click to add a point, drag to move it, right-click to remove it.", getLocalBounds().removeFromBottom (18), juce::Justification::centred, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        held = -1;
        if (! grid().expanded (8.0f).contains (e.position)) return;
        for (int i = 0; i < (int) curve.size(); ++i)
            if (e.position.getDistanceFrom ({ xOf (curve[(size_t) i].at), yOf (curve[(size_t) i].semitones) }) < 9.0f) held = i;
        if (e.mods.isPopupMenu())
        {
            if (held < 0) return;
            curve.erase (curve.begin() + held);
            held = -1;
            return tell();
        }
        if (held < 0)
        {
            const auto p = pointAt (e.position);
            auto it = std::lower_bound (curve.begin(), curve.end(), p.at, [] (auto& c, int at) { return c.at < at; });
            if (it != curve.end() && it->at == p.at) *it = p; else it = curve.insert (it, p);
            held = (int) (it - curve.begin());
        }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held < 0) return;
        auto p = pointAt (e.position);
        const int before = held > 0 ? curve[(size_t) held - 1].at + 1 : 0, after = held + 1 < (int) curve.size() ? curve[(size_t) held + 1].at - 1 : 60;
        p.at = juce::jlimit (juce::jmin (before, after), juce::jmax (before, after), p.at);
        curve[(size_t) held] = p;
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override   { if (std::exchange (held, -1) >= 0) tell(); }

    const Curve& getCurve() const   { return curve; }

private:
    static constexpr int kTop = 6;                                   // three whole tones
    int lowest() const   { return whammy ? -6 : 0; }
    juce::Rectangle<float> grid() const   { return getLocalBounds().toFloat().withTrimmedTop (42.0f).withTrimmedBottom (26.0f).withTrimmedLeft (52.0f).withTrimmedRight (16.0f); }
    float xOf (int at) const        { return grid().getX() + grid().getWidth() * (float) at / 60.0f; }
    float yOf (float s) const       { return juce::jlimit (grid().getY(), grid().getBottom(), grid().getBottom() - grid().getHeight() * (s - (float) lowest()) / (float) (kTop - lowest())); }
    Aerion::Score::CurvePoint pointAt (juce::Point<float> p) const
    {
        const auto r = grid();
        return { juce::jlimit (0, 60, juce::roundToInt ((p.x - r.getX()) / r.getWidth() * 12.0f) * 5),
                 juce::jlimit ((float) lowest(), (float) kTop, (float) juce::roundToInt (((r.getBottom() - p.y) / r.getHeight() * (float) (kTop - lowest()) + (float) lowest()) * 2.0f) * 0.5f) };
    }
    void set (Curve c)   { curve = std::move (c); tell(); }
    void tell()
    {
        repaint();
        const bool flat = std::all_of (curve.begin(), curve.end(), [] (auto& p) { return p.semitones == 0.0f; });
        if (onChange) onChange (flat ? Curve() : curve);
    }

    Curve curve;
    const bool whammy;
    int held = -1;
    std::function<void (const Curve&)> onChange;
    juce::OwnedArray<juce::TextButton> buttons;
};
