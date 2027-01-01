#pragma once

// Analyse > Break Down Song: who plays when, over the length of the recording,
// and below it in words which instruments were heard and how each part sits in
// the mix.

#include "ViewShared.h"
#include "../AI/SongBreakdown.h"

class SongBreakdownWindow : public juce::DocumentWindow
{
public:
    /** `onAsk`: opens the Refract chat; null when there is none. */
    SongBreakdownWindow (const Aerion::AI::SongBreakdown& b, std::function<void()> onAsk, std::function<void()> onClosed)
        : DocumentWindow ("Song Breakdown: " + b.clipName, Theme::bgPanel, DocumentWindow::closeButton),
          closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (28);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        setContentOwned (new Content (b, std::move (onAsk)), true);
        setResizable (true, false);
        setResizeLimits (480, 420, 1600, 1400);
        centreWithSize (720, 640);
        setVisible (true);
        toFront (true);
    }

    void closeButtonPressed() override   { if (closed) closed(); }   // the owner deletes this window

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey)
            return DocumentWindow::keyPressed (key);
        closeButtonPressed();
        return true;
    }

private:
    struct Content : public juce::Component
    {
        Content (const Aerion::AI::SongBreakdown& b, std::function<void()> onAsk) : song (b)
        {
            text.setMultiLine (true, true);
            text.setReadOnly (true);
            text.setCaretVisible (false);
            text.setFont (Theme::uiSize (12.5f));
            text.setTitle ("Song breakdown");
            text.setColour (juce::TextEditor::backgroundColourId, Theme::bgBase);
            text.setColour (juce::TextEditor::textColourId,       Theme::textMain);
            text.setColour (juce::TextEditor::outlineColourId,    Theme::border);
            text.setText (song.toText());
            text.setCaretPosition (0);
            addAndMakeVisible (text);

            copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (song.clipName + "\n" + song.toText()); copy.setButtonText ("Copied"); };
            addAndMakeVisible (copy);
            ask.onClick = std::move (onAsk);
            ask.setTooltip ("Opens the Refract chat, which can read this breakdown: \"how is the chorus built?\"");
            addChildComponent (ask);
            ask.setVisible (ask.onClick != nullptr);
            note.setText ("Instrument names are guesses. Times count from the start of the file.", juce::dontSendNotification);
            note.setFont (Theme::uiSize (11.0f));
            note.setColour (juce::Label::textColourId, Theme::textMuted);
            addAndMakeVisible (note);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            auto footer = r.removeFromBottom (28);
            copy.setBounds (footer.removeFromRight (90));
            footer.removeFromRight (8);
            if (ask.isVisible()) ask.setBounds (footer.removeFromRight (110));
            note.setBounds (footer);
            r.removeFromBottom (10);
            chart = r.removeFromTop (kRuler + kRow * (int) song.parts.size());
            r.removeFromTop (12);
            text.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bgPanel);
            auto area = chart;
            const auto names = area.removeFromLeft (74);
            auto x = [&] (double seconds) { return (float) area.getX() + (float) (seconds / juce::jmax (1.0, song.length)) * (float) area.getWidth(); };

            g.setColour (Theme::bgBase);
            g.fillRect (area.withTrimmedTop (kRuler));
            g.setFont (Theme::uiSize (10.0f));
            float free = (float) area.getX() - 1.0f;
            for (const auto& s : song.sections)
            {
                const float left = x (s.time.getStart());
                g.setColour (Theme::border);
                g.fillRect (left, (float) area.getY(), 1.0f, (float) area.getHeight());
                if (left < free || left > (float) area.getRight() - 30.0f)
                    continue;   // no room for its time
                const int t = juce::roundToInt (s.time.getStart());
                g.setColour (Theme::textMuted);
                g.drawText (juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2),
                            juce::Rectangle<float> (left + 3.0f, (float) area.getY(), 40.0f, (float) kRuler), juce::Justification::centredLeft, false);
                free = left + 34.0f;
            }

            int y = area.getY() + kRuler;
            for (const auto& p : song.parts)
            {
                g.setFont (Theme::uiSize (11.0f));
                g.setColour (p.plays.empty() ? Theme::textMuted : Theme::textMain);
                g.drawText (p.name, names.withY (y).withHeight (kRow), juce::Justification::centredLeft, true);
                g.setColour (Theme::accent.withAlpha (0.75f));
                for (const auto& span : p.plays)
                    g.fillRoundedRectangle (x (span.getStart()), (float) y + 4.0f, juce::jmax (2.0f, x (span.getEnd()) - x (span.getStart())), (float) kRow - 8.0f, 3.0f);
                y += kRow;
            }
        }

        static constexpr int kRuler = 18, kRow = 26;
        const Aerion::AI::SongBreakdown song;
        juce::Rectangle<int> chart;
        juce::TextEditor text;
        juce::Label note;
        juce::TextButton copy { "Copy Text" }, ask { "Ask Refract" };
    };

    std::function<void()> closed;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongBreakdownWindow)
};
