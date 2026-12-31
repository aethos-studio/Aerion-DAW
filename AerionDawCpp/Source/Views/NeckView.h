#pragma once
#include "ViewShared.h"
#include "../Score/ScaleFinder.h"

/** A fretboard or keyboard under the Score: what sounds, where a scale lies, and a click to write a note. */
class NeckView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Mark { int string = -1, pitch = 0; bool operator== (const Mark& o) const { return string == o.string && pitch == o.pitch; } };
    /** string: from the lowest, or -1 on the keyboard. */
    std::function<void (int string, int pitch)> onPick;

    NeckView()
    {
        setTitle ("Fretboard");
        setTooltip ("Click to write this note at the cursor, or to take it away");
        setMouseClickGrabsKeyboardFocus (false);
        setOpaque (true);
    }

    /** `open`: the open strings, lowest first; empty shows a keyboard. */
    void setStrings (const std::vector<int>& open)
    {
        if (open == strings) return;
        strings = open;
        setTitle (strings.empty() ? "Keyboard" : "Fretboard");
        repaint();
    }
    void setMarks (std::vector<Mark> m)                          { if (m == marks) return; marks = std::move (m); repaint(); }
    void setScale (Aerion::Score::RootedScale s)                 { if (s == scale) return; scale = s; repaint(); }
    const std::vector<Mark>& getMarks() const                    { return marks; }
    bool showsKeyboard() const                                   { return strings.empty(); }

    /** Where a note is drawn. */
    juce::Rectangle<float> boundsOf (int string, int pitch) const
    {
        if (! strings.empty())
        {
            const auto b = board();
            const int fret = pitch - strings[(size_t) string];
            const float gap = b.getHeight() / (float) strings.size(), y = b.getBottom() - ((float) string + 0.5f) * gap;
            const float x = fret == 0 ? b.getX() - kOpen * 0.5f : b.getX() + ((float) fret - 0.5f) * b.getWidth() / (float) kFrets;
            const float h = juce::jmin (18.0f, gap - 1.0f);
            return juce::Rectangle<float> (juce::jmin (h * 1.5f, b.getWidth() / (float) kFrets - 3.0f), h).withCentre ({ x, y });
        }
        const float w = whiteWidth();
        const int white = whitesBelow (pitch) - whitesBelow (kLow);
        const float h = (float) getHeight() - 6.0f;
        if (! isBlack (pitch)) return { 6.0f + (float) white * w, 3.0f, w, h };
        return { 6.0f + (float) white * w - w * 0.3f, 3.0f, w * 0.6f, h * 0.6f };
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgBase);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawHorizontalLine (0, 0.0f, (float) getWidth());
        if (strings.empty()) paintKeys (g); else paintFrets (g);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! onPick) return;
        if (strings.empty())
        {
            for (const bool black : { true, false })
                for (int p = kLow; p <= kHigh; ++p)
                    if (isBlack (p) == black && boundsOf (-1, p).contains (e.position)) return onPick (-1, p);
            return;
        }
        const auto b = board();
        if (e.position.y < b.getY() || e.position.y >= b.getBottom() || e.position.x > b.getRight() || e.position.x < b.getX() - kOpen) return;
        const int string = juce::jlimit (0, (int) strings.size() - 1, (int) ((b.getBottom() - e.position.y) / (b.getHeight() / (float) strings.size())));
        const int fret = e.position.x < b.getX() ? 0 : juce::jlimit (1, kFrets, 1 + (int) ((e.position.x - b.getX()) / (b.getWidth() / (float) kFrets)));
        onPick (string, strings[(size_t) string] + fret);
    }

private:
    static constexpr int kFrets = 24, kLow = 21, kHigh = 108;
    static constexpr float kOpen = 26.0f, kNames = 16.0f;

    static bool isBlack (int p)      { const int n = p % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    static int whitesBelow (int p)   { static constexpr int in[] { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 }; return p / 12 * 7 + in[p % 12]; }
    float whiteWidth() const         { return ((float) getWidth() - 12.0f) / (float) (whitesBelow (kHigh) - whitesBelow (kLow) + 1); }
    juce::Rectangle<float> board() const { return getLocalBounds().toFloat().withTrimmedLeft (kOpen + kNames).withTrimmedRight (8.0f).withTrimmedTop (4.0f).withTrimmedBottom (13.0f); }
    static juce::String nameOf (int pitch) { return juce::MidiMessage::getMidiNoteName (pitch, true, false, 4); }

    void paintFrets (juce::Graphics& g) const
    {
        const auto b = board();
        const float gap = b.getHeight() / (float) strings.size(), fretWidth = b.getWidth() / (float) kFrets;
        g.setColour (Theme::surface);
        g.fillRect (b);
        g.setFont (Theme::uiSize (8.0f));
        for (int f = 1; f <= kFrets; ++f)
        {
            const int place = f % 12;
            const auto cell = juce::Rectangle<float> (b.getX() + (float) (f - 1) * fretWidth, b.getY(), fretWidth, b.getHeight());
            if (place == 0 || place == 3 || place == 5 || place == 7 || place == 9)
            {
                g.setColour (Theme::textMuted.withAlpha (0.25f));
                for (const float at : place == 0 ? std::vector<float> { 0.3f, 0.7f } : std::vector<float> { 0.5f })
                    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ cell.getCentreX(), b.getY() + b.getHeight() * at }));
                g.setColour (Theme::textMuted);
                g.drawText (juce::String (f), juce::Rectangle<float> (cell.getX(), b.getBottom() + 1.0f, fretWidth, 11.0f), juce::Justification::centred, false);
            }
            g.setColour (Theme::border);
            g.fillRect (cell.getRight() - 0.5f, b.getY(), 1.0f, b.getHeight());
        }
        g.setColour (Theme::textMuted);
        g.fillRect (b.getX() - 1.5f, b.getY(), 3.0f, b.getHeight());
        for (int s = 0; s < (int) strings.size(); ++s)
        {
            const float y = b.getBottom() - ((float) s + 0.5f) * gap;
            g.setColour (Theme::textMuted.withAlpha (0.7f));
            const float thick = 1.0f + 1.2f * (1.0f - (float) s / (float) strings.size());
            g.fillRect (b.getX(), y - thick * 0.5f, b.getWidth(), thick);
            g.setColour (Theme::textMuted);
            g.drawText (nameOf (strings[(size_t) s]), juce::Rectangle<float> (0.0f, y - 6.0f, kNames, 12.0f), juce::Justification::centred, false);
        }
        if (scale.isValid())
            for (int s = 0; s < (int) strings.size(); ++s)
                for (int f = 0; f <= kFrets; ++f)
                    if (const int p = strings[(size_t) s] + f; scale.contains (p)) paintNote (g, boundsOf (s, p), p, false);
        for (auto& m : marks)
            if (m.string >= 0 && m.string < (int) strings.size() && m.pitch >= strings[(size_t) m.string] && m.pitch <= strings[(size_t) m.string] + kFrets)
                paintNote (g, boundsOf (m.string, m.pitch), m.pitch, true);
    }

    void paintNote (juce::Graphics& g, juce::Rectangle<float> r, int pitch, bool sounding) const
    {
        const bool root = scale.isValid() && (pitch - scale.root) % 12 == 0;
        const auto fill = sounding ? Theme::meterYellow : root ? Theme::accent : Theme::bgPanel;
        g.setColour (fill);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        if (! sounding && ! root) { g.setColour (Theme::accent.withAlpha (0.8f)); g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f); }
        g.setColour (sounding || root ? Theme::textOn (fill) : Theme::textMain);
        g.setFont (Theme::uiSize (juce::jmin (9.0f, r.getHeight() * 0.62f)));
        g.drawText (nameOf (pitch), r, juce::Justification::centred, false);
    }

    void paintKeys (juce::Graphics& g) const
    {
        auto sounds = [this] (int p) { return std::any_of (marks.begin(), marks.end(), [p] (const Mark& m) { return m.pitch == p; }); };
        for (const bool black : { false, true })
            for (int p = kLow; p <= kHigh; ++p)
            {
                if (isBlack (p) != black) continue;
                const auto r = boundsOf (-1, p);
                g.setColour (sounds (p) ? Theme::meterYellow : black ? juce::Colour (0xff1b1d21) : juce::Colour (0xffe9e9ea));
                g.fillRect (r.reduced (black ? 0.0f : 0.5f, 0.0f));
                const auto ink = black && ! sounds (p) ? juce::Colours::white : juce::Colours::black;
                if (scale.contains (p))
                {
                    const float d = juce::jmin (9.0f, r.getWidth() - 3.0f);
                    const auto dot = juce::Rectangle<float> (d, d).withCentre ({ r.getCentreX(), r.getBottom() - (black ? 8.0f : 21.0f) });
                    g.setColour (Theme::accent);
                    if ((p - scale.root) % 12 == 0) g.fillEllipse (dot); else g.drawEllipse (dot.reduced (1.0f), 1.6f);
                }
                if (p % 12 == 0)
                {
                    g.setColour (ink.withAlpha (0.7f));
                    g.setFont (Theme::uiSize (7.5f));
                    g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 4), r.withTop (r.getBottom() - 13.0f), juce::Justification::centred, false);
                }
            }
    }

    std::vector<int> strings;
    std::vector<Mark> marks;
    Aerion::Score::RootedScale scale;
};
