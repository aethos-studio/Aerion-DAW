#pragma once
#include "Pictures.h"
#include "Ivorygrave.h"

namespace Devices
{
/** The inside of the piano, seen from above: every hammer strikes its string, the string
    shivers, and the dampers and pedals move. The strings can be played with the mouse. */
class HammerPicture final : public Picture
{
public:
    HammerPicture (Ivorygrave& p, juce::Colour t) : Picture (p, t, false), piano (p)   { setTitle ("The inside of the piano"); for (int i = 0; i < 128; ++i) seen[(size_t) i] = p.noteHits[(size_t) i].load(); }
    ~HammerPicture() override   { play (-1, 0); }
    void mouseDown (const juce::MouseEvent& e) override   { play (noteAt (e.position), 0.35f + 0.6f * e.position.y / (float) getHeight()); }
    void mouseDrag (const juce::MouseEvent& e) override   { if (const int n = noteAt (e.position); n != down) play (n, 0.6f); }
    void mouseUp (const juce::MouseEvent&) override       { play (-1, 0); }

private:
    static constexpr int kFirst = Ivorygrave::kLowest, kCount = Ivorygrave::kHighest - Ivorygrave::kLowest + 1;
    static constexpr float kSide = 22.0f;
    float xOf (int note) const   { return kSide + ((float) (note - kFirst) + 0.5f) * ((float) getWidth() - 2 * kSide) / (float) kCount; }
    int noteAt (juce::Point<float> p) const
    {
        const int n = kFirst + (int) std::floor ((p.x - kSide) / (((float) getWidth() - 2 * kSide) / (float) kCount));
        return n >= kFirst && n < kFirst + kCount ? n : -1;
    }
    void play (int note, float velocity)
    {
        if (down >= 0) device.audition (down, 0);
        if ((down = note) >= 0) device.audition (note, velocity);
    }
    void tick() override
    {
        moving = false;
        for (int i = 0; i < kCount; ++i)
        {
            const auto n = (size_t) (kFirst + i);
            auto& s = strings[(size_t) i];
            if (const int hits = device.noteHits[n].load (std::memory_order_relaxed); hits != std::exchange (seen[n], hits)) { s.hammer = 1; s.swing = 1; }
            const bool open = device.noteDown[n].load (std::memory_order_relaxed) || piano.pedalNow.load() > 0.4f;
            s.hammer *= 0.72f;
            s.swing *= open ? 0.965f - 0.0008f * (float) i : 0.72f;
            const float lift = open ? 1.0f : 0.0f;
            s.lift += 0.45f * (lift - s.lift);
            moving = moving || s.hammer > 0.01f || s.swing > 0.02f || std::abs (lift - s.lift) > 0.01f;
        }
        for (auto [now, goal] : { std::pair { &pedals[0], piano.softNow.load() }, { &pedals[1], piano.keepNow.load() }, { &pedals[2], piano.pedalNow.load() } })
        {
            *now += 0.5f * (goal - *now);
            moving = moving || std::abs (goal - *now) > 0.01f;
        }
        phase += 1.9f;
    }

    bool isMoving() override   { return moving || std::exchange (wasMoving, moving); }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const int kind = index ("kind");
        const float w = r.getWidth(), h = r.getHeight(), strike = h * 0.70f, top = 14.0f;
        const auto wood = kind == Ivorygrave::grand ? juce::Colour (0xff14110f) : kind == Ivorygrave::upright ? juce::Colour (0xff3a2415) : juce::Colour (0xff15191d);
        const auto plate = kind == Ivorygrave::grand ? juce::Colour (0xffa98345) : kind == Ivorygrave::upright ? juce::Colour (0xff7d6a45) : juce::Colour (0xff59636c);
        g.setGradientFill (juce::ColourGradient::vertical (wood.brighter (0.25f), 0, wood.darker (0.5f), h)); g.fillRect (r);

        // The iron frame, and the soundboard seen through it.
        const auto frame = juce::Rectangle<float> (10, 8, w - 20, strike - 4);
        g.setGradientFill (juce::ColourGradient (plate.darker (0.75f), 0, 0, plate.darker (1.6f), w * 0.7f, h, false)); g.fillRoundedRectangle (frame, 7);
        g.setColour (plate.withAlpha (0.55f)); g.drawRoundedRectangle (frame.reduced (0.5f), 7, 1.2f);
        for (float at : { 0.215f, 0.43f, 0.66f, 0.86f })
        {
            juce::Path bar; bar.startNewSubPath (w * at, 8); bar.lineTo (w * at + 9, 8); bar.lineTo (w * at + 5, strike - 4); bar.lineTo (w * at - 4, strike - 4); bar.closeSubPath();
            g.setGradientFill (juce::ColourGradient (plate.brighter (0.15f), w * at - 4, 0, plate.darker (0.8f), w * at + 9, 0, false)); g.fillPath (bar);
        }

        for (int i = 0; i < kCount; ++i)
        {
            const auto& s = strings[(size_t) i];
            const float x = xOf (kFirst + i), high = (float) i / (float) kCount;
            const float y0 = kind == Ivorygrave::electric ? juce::jmap (high, strike - h * 0.34f, strike - h * 0.10f) : juce::jmap (std::sqrt (high), top, strike * 0.56f);
            const float thick = juce::jmap (high, 2.3f, 0.7f);
            const auto metal = kind == Ivorygrave::electric ? juce::Colour (0xffc8d2da) : i < 30 ? juce::Colour (0xffc07a45) : juce::Colour (0xffd5d8dc);
            const auto colour = metal.interpolatedWith (tint.brighter (0.5f), juce::jmin (1.0f, s.swing)).withAlpha (0.55f + 0.45f * juce::jmin (1.0f, s.swing));
            if (s.swing > 0.03f)
            {
                const float wide = 3.2f * s.swing * std::sin (phase + (float) i);
                juce::Path bow; bow.startNewSubPath (x, y0); bow.quadraticTo (x + wide * 2, 0.5f * (y0 + strike), x, strike + 4);
                g.setColour (tint.withAlpha (0.28f * s.swing)); g.strokePath (bow, juce::PathStrokeType (thick + 5 * s.swing));
                g.setColour (colour); g.strokePath (bow, juce::PathStrokeType (thick));
            }
            else { g.setColour (colour); g.fillRect (x - 0.5f * thick, y0, thick, strike + 4 - y0); }
            g.setColour (plate.brighter (0.5f)); g.fillEllipse (x - 1.7f, y0 - 1.7f, 3.4f, 3.4f);

            // A damper, off its string while the key or the pedal is down.
            if (kFirst + i < 90)
            {
                const auto d = juce::Rectangle<float> (x - 3.2f, strike - 20 - 6 * s.lift, 6.4f, 9);
                g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (d.translated (1, 2 + 2 * s.lift), 1.2f);
                g.setColour (juce::Colour (0xff23262b).interpolatedWith (tint, 0.25f * s.lift)); g.fillRoundedRectangle (d, 1.2f);
                g.setColour (juce::Colour (0xffb9b2a4)); g.fillRect (d.withTop (d.getBottom() - 2));
            }

            // The hammer.
            const float y = juce::jmap (s.hammer, strike + 19, strike + 1);
            g.setColour (juce::Colour (0xff8a6a42)); g.fillRect (x - 0.8f, y + 7, 1.6f, h - y - 24);
            const auto head = juce::Rectangle<float> (x - 3.3f, y, 6.6f, 9);
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xfff3efe4).interpolatedWith (tint, 0.6f * s.hammer), y, juce::Colour (0xffb5ac98), y + 9)); g.fillRoundedRectangle (head, 2.4f);
        }
        if (const float much = norm ("felt"); much > 0.01f && kind != Ivorygrave::electric)   // the strip of felt between them
        {
            g.setColour (juce::Colour (0xff7a1f2b).withAlpha (0.35f + 0.55f * much)); g.fillRoundedRectangle (12, strike - 4, w - 24, 3.0f + 5.0f * much, 2);
        }

        const auto rail = juce::Rectangle<float> (0, h - 22, w, 22);
        g.setGradientFill (juce::ColourGradient::vertical (wood.brighter (0.4f), rail.getY(), wood.darker (0.4f), rail.getBottom())); g.fillRect (rail);
        g.setFont (uiFont (8.5f));
        static const char* const kNames[] = { "SOFT", "KEEP", "SUSTAIN" };
        for (int i = 0; i < 3; ++i)
        {
            const auto p = juce::Rectangle<float> (26, 9).withCentre ({ w * 0.5f + (float) (i - 1) * 96 - 24, h - 11 + 2 * pedals[i] });
            g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (p.translated (0, 2), 4);
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xfff0d999), p.getY(), juce::Colour (0xff8a6a2c), p.getBottom())); g.fillRoundedRectangle (p, 4);
            g.setColour (Theme::textMain.interpolatedWith (tint, pedals[i]).withAlpha (0.6f + 0.4f * pedals[i])); g.drawText (kNames[i], p.withX (p.getRight() + 5).withWidth (52).withY (h - 16).withHeight (10), juce::Justification::centredLeft);
        }
        hint (g, "Click a string to play it");
    }

    struct Strung { float hammer = 0, swing = 0, lift = 0; };
    Ivorygrave& piano;
    std::array<Strung, (size_t) kCount> strings {};
    std::array<int, 128> seen {};
    float pedals[3] {}, phase = 0;
    int down = -1;
    bool moving = false, wasMoving = false;
};
}
