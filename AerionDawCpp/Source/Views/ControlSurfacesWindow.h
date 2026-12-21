#pragma once

// Audio > Control Surfaces...: Mackie Control Universal (MCU) and XT extender
// configuration (enable/disable, MIDI input/output ports, extender count).

#include "ViewShared.h"

//==============================================================================
class ControlSurfacesWindow : public juce::DocumentWindow
{
public:
    ControlSurfacesWindow (AudioEngineManager& ae, std::function<void()> onClosed)
        : DocumentWindow ("Control Surfaces", Theme::bgPanel, DocumentWindow::closeButton),
          closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (28);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        content = new Content (ae);
        setContentOwned (content, true);
        centreWithSize (520, 440);
        setVisible (true);
        toFront (true);
    }

    void refresh() { if (content != nullptr) content->syncFromEngine(); }

    void closeButtonPressed() override
    {
        if (closed) closed();
    }

private:
    struct Content : public juce::Component
    {
        explicit Content (AudioEngineManager& ae) : audioEngine (ae)
        {
            styleCombo (xtCountBox);
            xtCountBox.setTitle ("Mackie Control XT extenders");
            xtCountBox.addItem ("None (8 channels)",       1);
            xtCountBox.addItem ("1 XT Extender (16 ch)",   2);
            xtCountBox.addItem ("2 XT Extenders (24 ch)",  3);
            xtCountBox.addItem ("3 XT Extenders (32 ch)",  4);
            xtCountBox.onChange = [this]
            {
                if (updatingUi)
                    return;
                audioEngine.setMackieExtenderCount (juce::jmax (0, xtCountBox.getSelectedId() - 1));
                syncFromEngine();
            };
            addAndMakeVisible (xtCountBox);

            for (int i = 0; i <= AudioEngineManager::kMaxMackieExtenders; ++i)
            {
                auto row = std::make_unique<UnitControls>();
                styleCombo (row->inputBox);
                styleCombo (row->outputBox);
                row->inputBox.setTitle  ("MIDI input, unit "  + juce::String (i + 1));
                row->outputBox.setTitle ("MIDI output, unit " + juce::String (i + 1));

                row->inputBox.onChange = [this, i]
                {
                    if (updatingUi)
                        return;
                    const int idx = unitRows[(size_t) i]->inputBox.getSelectedItemIndex();
                    const auto port = (idx > 0 && idx - 1 < unitRows[(size_t) i]->inputPortValues.size())
                                        ? unitRows[(size_t) i]->inputPortValues[idx - 1]
                                        : juce::String();
                    audioEngine.setMackieUnitMidiInput (i, port);
                    syncFromEngine();
                };

                row->outputBox.onChange = [this, i]
                {
                    if (updatingUi)
                        return;
                    const int idx = unitRows[(size_t) i]->outputBox.getSelectedItemIndex();
                    const auto port = (idx > 0 && idx - 1 < unitRows[(size_t) i]->outputPortValues.size())
                                        ? unitRows[(size_t) i]->outputPortValues[idx - 1]
                                        : juce::String();
                    audioEngine.setMackieUnitMidiOutput (i, port);
                    syncFromEngine();
                };

                addChildComponent (row->inputBox);
                addChildComponent (row->outputBox);
                unitRows.push_back (std::move (row));
            }

            setSize (520, 440);
            syncFromEngine();
        }

        void syncFromEngine()
        {
            juce::ScopedValueSetter<bool> guard (updatingUi, true);

            const int xtCount = audioEngine.getMackieExtenderCount();
            xtCountBox.setSelectedId (xtCount + 1, juce::dontSendNotification);

            const auto units   = audioEngine.getMackieControlUnits();
            const auto inputs  = audioEngine.getControlSurfaceMidiInputs();
            const auto outputs = audioEngine.getControlSurfaceMidiOutputs();

            for (int i = 0; i < (int) unitRows.size(); ++i)
            {
                auto& row = *unitRows[(size_t) i];
                const bool visible = i < units.size();
                row.inputBox.setVisible (visible);
                row.outputBox.setVisible (visible);

                if (! visible)
                    continue;

                const auto& u = units[i];
                populatePortBox (row.inputBox,  row.inputPortValues,  inputs,  u.midiInput);
                populatePortBox (row.outputBox, row.outputPortValues, outputs, u.midiOutput);
            }

            resized();
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bgPanel);

            auto b = getLocalBounds().reduced (14);
            auto header = b.removeFromTop (28);

            const bool enabled = audioEngine.isMackieControlEnabled();
            enableBtn  = header.removeFromRight (96).reduced (0, 2);
            header.removeFromRight (8);
            refreshBtn = header.removeFromRight (104).reduced (0, 2);

            drawActionButton (g, refreshBtn, "REFRESH PORTS", false);
            drawActionButton (g, enableBtn, enabled ? "ENABLED" : "DISABLED", enabled);

            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
            g.drawText ("MACKIE CONTROL (MCU)", header, juce::Justification::centredLeft);

            b.removeFromTop (6);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawFittedText ("Connect a Mackie Control Universal surface (and up to three XT extenders) for "
                              "motorised fader, pan, mute, solo, record-arm and transport control.",
                              b.removeFromTop (30), juce::Justification::topLeft, 2);

            b.removeFromTop (8);
            auto xtRow = b.removeFromTop (26);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (11.0f));
            g.drawText ("XT Extenders", xtRow.removeFromLeft (120), juce::Justification::centredLeft);

            b.removeFromTop (12);
            const auto units = audioEngine.getMackieControlUnits();
            for (int i = 0; i < units.size() && i < (int) unitRows.size(); ++i)
            {
                auto card = b.removeFromTop (68);
                b.removeFromTop (8);

                g.setColour (Theme::surface);
                g.fillRoundedRectangle (card.toFloat(), 4.0f);
                g.setColour (enabled ? Theme::border.brighter (0.15f) : Theme::border);
                g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 4.0f, 1.0f);

                auto inner = card.reduced (10, 6);
                auto titleRow = inner.removeFromTop (20);
                const int chStart = i * 8 + 1;
                const int chEnd   = chStart + 7;
                const juce::String unitTitle = (i == 0 ? juce::String ("Main MCU")
                                                       : "XT Extender " + juce::String (i))
                                             + "  (Ch " + juce::String (chStart) + "-" + juce::String (chEnd) + ")";

                g.setColour (enabled ? Theme::accent : Theme::textMuted);
                g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
                g.drawText (unitTitle, titleRow.removeFromLeft (240), juce::Justification::centredLeft);

                const auto& u = units[i];
                juce::String status;
                if (! enabled)
                    status = "Surface disabled";
                else if (u.midiInput.isEmpty() && u.midiOutput.isEmpty())
                    status = "Select MIDI In & Out";
                else if (u.inputConnected && (u.midiOutput.isEmpty() || u.outputConnected))
                    status = "Connected";
                else
                    status = "Port disconnected";

                g.setColour (status == "Connected" ? Theme::accent : Theme::textMuted);
                g.setFont (Theme::uiSize (9.5f));
                g.drawText (status, titleRow, juce::Justification::centredRight);

                inner.removeFromTop (6);
                const int halfW = (inner.getWidth() - 12) / 2;
                auto left  = inner.removeFromLeft (halfW);
                inner.removeFromLeft (12);
                auto right = inner;

                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (10.0f));
                g.drawText ("In",  left.removeFromLeft (24),  juce::Justification::centredLeft);
                g.drawText ("Out", right.removeFromLeft (28), juce::Justification::centredLeft);
            }
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (14);
            b.removeFromTop (28 + 6 + 30 + 8);

            auto xtRow = b.removeFromTop (26);
            xtRow.removeFromLeft (120);
            xtCountBox.setBounds (xtRow.removeFromLeft (220));

            b.removeFromTop (12);
            const auto units = audioEngine.getMackieControlUnits();
            for (int i = 0; i < (int) unitRows.size(); ++i)
            {
                if (i >= units.size())
                    continue;

                auto card = b.removeFromTop (68);
                b.removeFromTop (8);
                auto inner = card.reduced (10, 6);
                inner.removeFromTop (20 + 6);

                const int halfW = (inner.getWidth() - 12) / 2;
                auto left  = inner.removeFromLeft (halfW);
                inner.removeFromLeft (12);
                auto right = inner;

                left.removeFromLeft (24);
                right.removeFromLeft (28);
                unitRows[(size_t) i]->inputBox.setBounds  (left);
                unitRows[(size_t) i]->outputBox.setBounds (right);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (enableBtn.contains (e.getPosition()))
            {
                audioEngine.setMackieControlEnabled (! audioEngine.isMackieControlEnabled());
                syncFromEngine();
                return;
            }

            if (refreshBtn.contains (e.getPosition()))
            {
                syncFromEngine();
                return;
            }
        }

    private:
        struct UnitControls
        {
            juce::ComboBox inputBox, outputBox;
            juce::StringArray inputPortValues, outputPortValues;
        };

        static void styleCombo (juce::ComboBox& box)
        {
            box.setColour (juce::ComboBox::backgroundColourId, Theme::bgBase);
            box.setColour (juce::ComboBox::textColourId,       Theme::textMain);
            box.setColour (juce::ComboBox::outlineColourId,    Theme::border);
            box.setColour (juce::ComboBox::arrowColourId,      Theme::textMuted);
        }

        static void populatePortBox (juce::ComboBox& box, juce::StringArray& valuesOut,
                                     const juce::StringArray& available, const juce::String& saved)
        {
            box.clear (juce::dontSendNotification);
            valuesOut.clear();

            box.addItem ("(None)", 1);
            int selectedId = 1;
            int nextId = 2;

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

        static void drawActionButton (juce::Graphics& g, juce::Rectangle<int> r,
                                      const juce::String& text, bool active)
        {
            g.setColour (active ? Theme::accent.withAlpha (0.25f) : Theme::surface);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (active ? Theme::accent : Theme::border);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
            g.setColour (active ? Theme::accent : Theme::textMain);
            g.setFont (Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (text, r, juce::Justification::centred, false);
        }

        AudioEngineManager& audioEngine;
        juce::ComboBox xtCountBox;
        std::vector<std::unique_ptr<UnitControls>> unitRows;
        juce::Rectangle<int> enableBtn, refreshBtn;
        bool updatingUi = false;
    };

    Content* content = nullptr;
    std::function<void()> closed;
};
