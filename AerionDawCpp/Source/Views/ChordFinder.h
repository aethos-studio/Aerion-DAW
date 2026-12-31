#pragma once
#include "ViewShared.h"
#include "../Score/ChordShapes.h"

/** Every way to play a chord on these strings: hear one with a click, then write it or put it over the Score. */
class ChordFinder final : public juce::Component
{
public:
    using Chord = Aerion::AI::Analysis::ChordSegment;
    using Quality = Aerion::AI::Analysis::ChordQuality;

    std::function<void (const Aerion::Score::ChordFrets&)> onHear, onWrite;
    std::function<void (const juce::String& name, const Aerion::Score::ChordFrets&)> onName;

    ChordFinder (std::vector<int> openStrings, Chord first) : strings (std::move (openStrings))
    {
        namespace A = Aerion::AI::Analysis;
        for (int i = 0; i < 12; ++i) root.addItem (A::chordName (i, false), i + 1);
        for (int q = 0; q < A::numChordQualities; ++q) kind.addItem (q == 0 ? juce::String ("major") : q == 1 ? juce::String ("minor (m)") : A::chordSuffix ((Quality) q), q + 1);
        bass.addItem ("Root in the bass", 1);
        for (int i = 0; i < 12; ++i) bass.addItem ("Bass " + A::chordName (i, false), i + 2);
        root.setSelectedId (juce::jmax (0, first.root) + 1, juce::dontSendNotification);
        kind.setSelectedId ((int) first.quality + 1, juce::dontSendNotification);
        bass.setSelectedId (first.bass >= 0 && first.bass != first.root ? first.bass + 2 : 1, juce::dontSendNotification);
        for (auto* c : { &root, &kind, &bass }) { c->onChange = [this] { find(); }; addAndMakeVisible (*c); }
        write.onClick = [this] { if (onWrite && chosen < (int) shapes.size()) onWrite (shapes[(size_t) chosen]); };
        name.onClick  = [this] { if (onName && chosen < (int) shapes.size()) onName (A::chordName (chord()), shapes[(size_t) chosen]); };
        write.setTooltip ("Write the chord's notes at the cursor");
        name.setTooltip ("Put its name and diagram over the Score at the cursor, on the Chord Track");
        for (auto* b : { &write, &name }) addAndMakeVisible (*b);
        setSize (456, 330);
        find();
    }

    Chord chord() const
    {
        Chord c;
        c.root = root.getSelectedId() - 1;
        c.quality = (Quality) (kind.getSelectedId() - 1);
        c.bass = bass.getSelectedId() > 1 ? bass.getSelectedId() - 2 : -1;
        if (c.bass == c.root) c.bass = -1;
        return c;
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto top = r.removeFromTop (26);
        root.setBounds (top.removeFromLeft (80)); top.removeFromLeft (8);
        kind.setBounds (top.removeFromLeft (170)); top.removeFromLeft (8);
        bass.setBounds (top);
        auto bottom = r.removeFromBottom (26);
        name.setBounds (bottom.removeFromRight (150)); bottom.removeFromRight (8);
        write.setBounds (bottom.removeFromRight (110));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        for (int i = 0; i < (int) shapes.size(); ++i)
        {
            const auto r = cell (i).toFloat();
            const bool on = i == chosen;
            g.setColour (on ? Theme::active.withAlpha (0.25f) : Theme::surface);
            g.fillRoundedRectangle (r, 4.0f);
            if (on) { g.setColour (Theme::active); g.drawRoundedRectangle (r, 4.0f, 1.2f); }
            Aerion::Score::drawChordDiagram (g, r.reduced (9.0f, 8.0f), shapes[(size_t) i], Theme::textMain, Theme::uiSize (9.0f));
        }
        if (shapes.empty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (11.0f));
            g.drawFittedText ("This chord cannot be played on these strings.", getLocalBounds().reduced (20), juce::Justification::centred, 2);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) shapes.size(); ++i)
            if (cell (i).contains (e.getPosition()))
            {
                chosen = i;
                if (onHear) onHear (shapes[(size_t) i]);
                repaint();
            }
    }

private:
    juce::Rectangle<int> cell (int i) const   { return { 10 + (i % 6) * 73, 46 + (i / 6) * 118, 70, 112 }; }
    void find()
    {
        shapes = Aerion::Score::findShapes (chord(), strings, 12);
        chosen = 0;
        write.setEnabled (! shapes.empty());
        name.setEnabled (! shapes.empty());
        repaint();
    }

    std::vector<int> strings;
    std::vector<Aerion::Score::ChordFrets> shapes;
    int chosen = 0;
    juce::ComboBox root, kind, bass;
    juce::TextButton write { "Write Notes" }, name { "Add Above Score" };
};
