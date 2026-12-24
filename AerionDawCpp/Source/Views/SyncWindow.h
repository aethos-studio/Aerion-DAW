#pragma once

// Audio › Timecode and Sync: the project's timecode (frame rate and start
// time) and MIDI Timecode out and in.

#include "ViewShared.h"

//==============================================================================
class SyncWindow : public juce::DocumentWindow
{
public:
    SyncWindow (AudioEngineManager& ae, std::function<void()> onClosed)
        : DocumentWindow ("Timecode and Sync", Theme::bgPanel, DocumentWindow::closeButton),
          closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (28);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        content = new Content (ae);
        setContentOwned (content, true);
        centreWithSize (Content::kWidth, Content::kHeight);
        setVisible (true);
        toFront (true);
    }

    void refresh() { if (content != nullptr) content->syncFromEngine(); }

    void closeButtonPressed() override
    {
        if (closed) closed();
    }

    struct Content : public juce::Component,
                     private juce::Timer
    {
        static constexpr int kWidth = 520, kHeight = 400;

        explicit Content (AudioEngineManager& ae) : audioEngine (ae)
        {
            using namespace Aerion::Timecode;

            styleCombo (rateBox);
            rateBox.setTitle ("Frame rate");
            for (int i = 0; i < kNumRates; ++i)
                rateBox.addItem (rateName ((Rate) i), i + 1);
            rateBox.onChange = [this]
            {
                if (updatingUi)
                    return;
                auto s = audioEngine.getTimecodeSettings();
                s.rate = rateFromInt (rateBox.getSelectedId() - 1);
                audioEngine.setTimecodeSettings (s);   // the start moves to the nearest valid label
                syncFromEngine();
            };
            addAndMakeVisible (rateBox);

            startEditor.setTitle ("Start time");
            startEditor.setColour (juce::TextEditor::backgroundColourId, Theme::bgBase);
            startEditor.setColour (juce::TextEditor::textColourId,       Theme::textMain);
            startEditor.setColour (juce::TextEditor::outlineColourId,    Theme::border);
            startEditor.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
            startEditor.setFont (Theme::uiSize (13.0f));
            startEditor.setJustification (juce::Justification::centredLeft);
            startEditor.setInputRestrictions (11, "0123456789:;.,");
            startEditor.onReturnKey = [this] { commitStart(); };
            startEditor.onFocusLost = [this] { commitStart(); };
            startEditor.onEscapeKey = [this] { startProblem.clear(); syncFromEngine(); };
            addAndMakeVisible (startEditor);

            for (auto* box : { &outBox, &inBox })
            {
                styleCombo (*box);
                addAndMakeVisible (*box);
            }
            outBox.setTitle ("Send MIDI Timecode to");
            inBox.setTitle ("Receive MIDI Timecode from");
            outBox.onChange = [this]
            {
                if (! updatingUi)
                    audioEngine.setMtcOutputPort (portFor (outBox, outPorts));
                syncFromEngine();
            };
            inBox.onChange = [this]
            {
                if (! updatingUi)
                    audioEngine.setMtcInputPort (portFor (inBox, inPorts));
                syncFromEngine();
            };

            followToggle.setButtonText ("Follow MTC");
            followToggle.setTitle ("Follow MIDI Timecode");
            followToggle.setTooltip ("Play, stop and locate with the timecode coming in on the receive port.");
            followToggle.setColour (juce::ToggleButton::textColourId,         Theme::textMain);
            followToggle.setColour (juce::ToggleButton::tickColourId,         Theme::accent);
            followToggle.setColour (juce::ToggleButton::tickDisabledColourId, Theme::textMuted);
            followToggle.onClick = [this]
            {
                if (! updatingUi)
                    audioEngine.setFollowMtc (followToggle.getToggleState());
                syncFromEngine();
            };
            addAndMakeVisible (followToggle);

            refreshButton.setButtonText ("REFRESH PORTS");
            refreshButton.setTitle ("Refresh MIDI ports");
            refreshButton.setColour (juce::TextButton::buttonColourId,  Theme::surface);
            refreshButton.setColour (juce::TextButton::textColourOffId, Theme::textMain);
            refreshButton.onClick = [this] { syncFromEngine(); };
            addAndMakeVisible (refreshButton);

            setSize (kWidth, kHeight);
            syncFromEngine();
            startTimer (1000);   // ports come and go; an undo can change the rate
        }

        void syncFromEngine()
        {
            juce::ScopedValueSetter<bool> guard (updatingUi, true);
            const auto tc = audioEngine.getTimecodeSettings();

            rateBox.setSelectedId ((int) tc.rate + 1, juce::dontSendNotification);
            if (! startEditor.hasKeyboardFocus (true))
                startEditor.setText (Aerion::Timecode::format (tc.start, tc.rate), juce::dontSendNotification);

            lastOutAvailable = audioEngine.getMidiOutputPortNames();
            lastInAvailable  = audioEngine.getMidiInputPortNames();
            populatePortBox (outBox, outPorts, lastOutAvailable, audioEngine.getMtcOutputPort());
            populatePortBox (inBox,  inPorts,  lastInAvailable,  audioEngine.getMtcInputPort());
            followToggle.setToggleState (audioEngine.isFollowingMtc(), juce::dontSendNotification);

            lastSettings = tc;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            using namespace Aerion::Timecode;
            g.fillAll (Theme::bgPanel);
            const auto tc = audioEngine.getTimecodeSettings();

            auto b = getLocalBounds().reduced (14);
            heading (g, b.removeFromTop (20), "PROJECT TIMECODE");
            note (g, b.removeFromTop (30),
                  "Saved with the project. Project time 0 shows as the start time, "
                  "such as 01:00:00:00 for a film reel. Changes can be undone.");
            b.removeFromTop (6);
            label (g, b.removeFromTop (kRowH), "Frame rate");
            b.removeFromTop (kRowGap);
            auto startRow = b.removeFromTop (kRowH);
            label (g, startRow, "Start time");
            if (startProblem.isNotEmpty())
            {
                g.setColour (Theme::meterYellow);
                g.setFont (Theme::uiSize (10.0f));
                g.drawText (startProblem, startRow.withTrimmedLeft (kLabelW + kFieldW + 10), juce::Justification::centredLeft);
            }

            b.removeFromTop (20);
            g.setColour (Theme::border.withAlpha (0.5f));
            g.drawHorizontalLine (b.getY(), (float) b.getX(), (float) b.getRight());
            b.removeFromTop (12);

            auto mtcHeader = b.removeFromTop (20);
            heading (g, mtcHeader, "MIDI TIMECODE (MTC)");
            note (g, b.removeFromTop (30),
                  "Ports and Follow MTC are settings of this computer and apply to every project.");
            b.removeFromTop (6);
            label (g, b.removeFromTop (kRowH), "Send to");
            b.removeFromTop (kRowGap);
            label (g, b.removeFromTop (kRowH), "Receive from");
            b.removeFromTop (kRowGap + kRowH + 10);

            // What is happening, in one or two lines.
            juce::StringArray lines;
            bool warn = false;
            const auto out = audioEngine.getMtcOutputPort();
            if (out.isEmpty())
                lines.add ("Not sending MTC.");
            else if (! canSendMtc (tc.rate))
            {
                lines.add ("Not sending: MTC goes out at 24, 25 or 30 fps only. "
                           "Set the frame rate to one of those to send it.");
                warn = true;
            }
            else if (! audioEngine.getMidiOutputPortNames().contains (out))
            {
                lines.add ("Not sending: " + out + " is not connected.");
                warn = true;
            }
            else
                lines.add ("Sending MTC at " + rateName (tc.rate) + " to " + out
                           + " while the transport plays.");

            const auto in = audioEngine.getMtcInputPort();
            if (! audioEngine.isFollowingMtc())
                lines.add ("Not following MTC.");
            else if (in.isEmpty())
            {
                lines.add ("Follow MTC is on, but no receive port is chosen.");
                warn = true;
            }
            else if (! audioEngine.getMidiInputPortNames().contains (in))
            {
                lines.add ("Not following: " + in + " is not connected.");
                warn = true;
            }
            else
                lines.add ("Following MTC from " + in + ": playback starts, stops and locates with it.");

            g.setColour (warn ? Theme::meterYellow : Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawFittedText (lines.joinIntoString ("\n"), b.removeFromTop (48), juce::Justification::topLeft, 4);
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (14);
            b.removeFromTop (20 + 30 + 6);
            rateBox.setBounds (fieldOf (b.removeFromTop (kRowH)).withWidth (220));
            b.removeFromTop (kRowGap);
            startEditor.setBounds (fieldOf (b.removeFromTop (kRowH)));

            b.removeFromTop (20 + 12);
            auto mtcHeader = b.removeFromTop (20);
            refreshButton.setBounds (mtcHeader.removeFromRight (112).withSizeKeepingCentre (112, 22));
            b.removeFromTop (30 + 6);
            outBox.setBounds (fieldOf (b.removeFromTop (kRowH)).withWidth (300));
            b.removeFromTop (kRowGap);
            inBox.setBounds (fieldOf (b.removeFromTop (kRowH)).withWidth (300));
            b.removeFromTop (kRowGap);
            followToggle.setBounds (fieldOf (b.removeFromTop (kRowH)).withWidth (160));
        }

    private:
        static constexpr int kRowH = 26, kRowGap = 8, kLabelW = 110, kFieldW = 130;

        void timerCallback() override
        {
            // Only when something changed, so an open window costs nothing.
            if (audioEngine.getTimecodeSettings() != lastSettings
                || audioEngine.getMidiOutputPortNames() != lastOutAvailable
                || audioEngine.getMidiInputPortNames()  != lastInAvailable)
                syncFromEngine();
        }

        void commitStart()
        {
            auto s = audioEngine.getTimecodeSettings();
            const auto text = startEditor.getText().trim();
            if (auto p = Aerion::Timecode::parse (text, s.rate))
            {
                startProblem.clear();
                s.start = *p;
                audioEngine.setTimecodeSettings (s);
                syncFromEngine();
            }
            else if (text != Aerion::Timecode::format (s.start, s.rate))
            {
                startProblem = Aerion::Timecode::isDropFrame (s.rate)
                                 ? "Not a 29.97 DF label (;00 and ;01 are skipped most minutes)."
                                 : "Not a valid time at " + Aerion::Timecode::rateShortName (s.rate) + " fps.";
                repaint();
            }
        }

        juce::Rectangle<int> fieldOf (juce::Rectangle<int> row) const
        {
            return row.withTrimmedLeft (kLabelW).withWidth (kFieldW);
        }

        static void heading (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text)
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
            g.drawText (text, r, juce::Justification::centredLeft);
        }

        static void note (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text)
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawFittedText (text, r, juce::Justification::topLeft, 2);
        }

        static void label (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text)
        {
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (11.0f));
            g.drawText (text, r.withWidth (kLabelW), juce::Justification::centredLeft);
        }

        static void styleCombo (juce::ComboBox& box)
        {
            box.setColour (juce::ComboBox::backgroundColourId, Theme::bgBase);
            box.setColour (juce::ComboBox::textColourId,       Theme::textMain);
            box.setColour (juce::ComboBox::outlineColourId,    Theme::border);
            box.setColour (juce::ComboBox::arrowColourId,      Theme::textMuted);
        }

        static juce::String portFor (const juce::ComboBox& box, const juce::StringArray& values)
        {
            const int idx = box.getSelectedItemIndex();
            return (idx > 0 && idx - 1 < values.size()) ? values[idx - 1] : juce::String();
        }

        static void populatePortBox (juce::ComboBox& box, juce::StringArray& valuesOut,
                                     const juce::StringArray& available, const juce::String& saved)
        {
            box.clear (juce::dontSendNotification);
            valuesOut.clear();
            box.addItem ("(None)", 1);
            int selectedId = 1, nextId = 2;

            for (const auto& port : available)
            {
                valuesOut.add (port);
                box.addItem (port, nextId);
                if (port == saved)
                    selectedId = nextId;
                ++nextId;
            }

            if (saved.isNotEmpty() && ! available.contains (saved))
            {
                valuesOut.add (saved);
                box.addItem (saved + " (disconnected)", nextId);
                selectedId = nextId;
            }

            box.setSelectedId (selectedId, juce::dontSendNotification);
        }

        AudioEngineManager& audioEngine;
        juce::ComboBox rateBox, outBox, inBox;
        juce::TextEditor startEditor;
        juce::ToggleButton followToggle;
        juce::TextButton refreshButton;
        juce::StringArray outPorts, inPorts, lastOutAvailable, lastInAvailable;
        juce::String startProblem;
        AudioEngineManager::TimecodeSettings lastSettings;
        bool updatingUi = false;
    };

private:
    Content* content = nullptr;
    std::function<void()> closed;
};
