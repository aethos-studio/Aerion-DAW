#pragma once

// Analyse > Convert to MIDI...: a preview of the notes Basic Pitch found in a
// clip, with sliders that change how notes are picked out of the model's output
// (re-run live, the model is not run again), and Create MIDI Track.

#include "ViewShared.h"
#include "../UI/Accessibility.h"
#include "../AI/ClipToMidi.h"

//==============================================================================
class ConvertToMidiDialog : public juce::DocumentWindow
{
public:
    using Settings  = Aerion::AI::BasicPitch::Settings;
    using Notes     = std::vector<AudioEngineManager::ConvertedNote>;
    using OnCreate  = std::function<void (const Notes&, const Settings&)>;

    ConvertToMidiDialog (Aerion::AI::MidiConversion conversion, Settings initial,
                         OnCreate onCreate, std::function<void()> onClosed)
        : DocumentWindow ("Convert to MIDI", Theme::bgPanel, DocumentWindow::closeButton),
          closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (28);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        content = new Content (std::move (conversion), initial);
        content->onCreate = [this, create = std::move (onCreate)] (const Notes& notes, const Settings& s)
        {
            if (create) create (notes, s);
            closeLater();
        };
        content->onCancel = [this] { closeLater(); };
        setContentOwned (content, true);
        setResizable (true, false);
        setResizeLimits (520, 380, 1600, 1100);
        centreWithSize (720, 460);
        setVisible (true);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        if (closed) closed();   // the owner deletes this window
    }

    /** From inside the content's own handlers: the window goes once they return. */
    void closeLater()
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ConvertToMidiDialog> (this)]
        {
            if (safe != nullptr)
                safe->closeButtonPressed();
        });
    }

    /** The window's content; public so AerionBench can render it. */
    struct Content : public juce::Component, private juce::Timer
    {
        Content (Aerion::AI::MidiConversion c, Settings initial)
            : conversion (std::move (c)), settings (initial)
        {
            setWantsKeyboardFocus (true);
            refresh();
        }

        std::function<void (const Notes&, const Settings&)> onCreate;
        std::function<void()> onCancel;

        static constexpr int kPad = 12, kSliderH = 34, kButtonW = 150, kButtonH = 26;

        // ------------------------------------------------------------------ sliders
        struct SliderSpec
        {
            juce::String id, title;
            juce::Range<double> range;
            double resetValue;
            std::function<double (const Settings&)> get;
            std::function<void (Settings&, double)> set;
            std::function<juce::String (double)> text;
        };

        static std::vector<SliderSpec> sliderSpecs()
        {
            auto percent = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
            return {
                { "noteSensitivity", "Note sensitivity", { 0.05, 0.95 }, 0.5,
                  [] (const Settings& s) { return 1.0 - s.onsetThreshold; },
                  [] (Settings& s, double v) { s.onsetThreshold = (float) (1.0 - v); }, percent },
                { "sustainSensitivity", "Sustain sensitivity", { 0.05, 0.95 }, 0.7,
                  [] (const Settings& s) { return 1.0 - s.frameThreshold; },
                  [] (Settings& s, double v) { s.frameThreshold = (float) (1.0 - v); }, percent },
                { "minLength", "Shortest note", { 20.0, 500.0 }, 127.7,
                  [] (const Settings& s) { return s.minNoteMs; },
                  [] (Settings& s, double v) { s.minNoteMs = v; },
                  [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; } },
            };
        }

        // ------------------------------------------------------------------ state
        void refresh()
        {
            notes = conversion.notes (settings);
            lowest = 127; highest = 0;
            for (const auto& n : notes)
            {
                lowest  = juce::jmin (lowest, n.pitch);
                highest = juce::jmax (highest, n.pitch);
            }
            noteLow = lowest;
            noteHigh = highest;
            if (notes.empty())
            {
                lowest = 48;
                highest = 72;
            }
            // At least two octaves, a little room above and below.
            lowest -= 2;
            highest += 2;
            if (highest - lowest < 24)
            {
                const int grow = 24 - (highest - lowest);
                lowest -= grow / 2;
                highest += grow - grow / 2;
            }
            lowest = juce::jlimit (0, 127, lowest);
            highest = juce::jlimit (lowest + 1, 127, highest);
            layout();
        }

        void setSetting (size_t index, double v)
        {
            const auto specs = sliderSpecs();
            if (index >= specs.size())
                return;
            specs[index].set (settings, specs[index].range.clipValue (v));
            repaint();
            startTimer (60);   // re-extract once the slider rests a moment
        }

        void timerCallback() override
        {
            stopTimer();
            refresh();
        }

        // ------------------------------------------------------------------ layout
        void resized() override   { layout(); }

        void layout()
        {
            auto b = getLocalBounds().reduced (kPad);
            headerArea = b.removeFromTop (24);
            infoArea = b.removeFromTop (18);
            b.removeFromTop (6);

            auto footer = b.removeFromBottom (kButtonH);
            createBtn = footer.removeFromRight (kButtonW);
            footer.removeFromRight (8);
            cancelBtn = footer.removeFromRight (90);
            footer.removeFromRight (16);
            bendsToggle = footer.removeFromLeft (130);
            b.removeFromBottom (10);

            auto sliderRow = b.removeFromBottom (kSliderH);
            b.removeFromBottom (10);
            sliderAreas.clear();
            const auto specs = sliderSpecs();
            const int w = (sliderRow.getWidth() - 16 * ((int) specs.size() - 1)) / (int) specs.size();
            for (size_t i = 0; i < specs.size(); ++i)
            {
                sliderAreas.push_back (sliderRow.removeFromLeft (w));
                sliderRow.removeFromLeft (16);
            }
            rollArea = b;

            std::vector<Accessibility::Control> controls;
            for (size_t i = 0; i < specs.size(); ++i)
            {
                Accessibility::Control c;
                c.id = specs[i].id;
                c.title = specs[i].title;
                c.role = Accessibility::Role::slider;
                c.bounds = sliderAreas[i];
                c.range = specs[i].range;
                c.step = (c.range.getLength()) / 90.0;
                c.fineStep = c.step / 5.0;
                c.bigStep = c.step * 10.0;
                c.resetValue = specs[i].resetValue;
                c.getValue = [this, i] { return sliderSpecs()[i].get (settings); };
                c.setValue = [this, i] (double v) { setSetting (i, v); };
                c.valueText = specs[i].text;
                controls.push_back (std::move (c));
            }
            {
                Accessibility::Control c;
                c.id = "pitchBends";
                c.title = "Pitch bends";
                c.role = Accessibility::Role::toggle;
                c.bounds = bendsToggle;
                c.press = [this] { togglePitchBends(); };
                c.isOn = [this] { return settings.pitchBends; };
                controls.push_back (std::move (c));
            }
            {
                Accessibility::Control c;
                c.id = "cancel";
                c.title = "Cancel";
                c.bounds = cancelBtn;
                c.press = [this] { if (onCancel) onCancel(); };
                controls.push_back (std::move (c));
            }
            {
                Accessibility::Control c;
                c.id = "create";
                c.title = "Create MIDI track";
                c.bounds = createBtn;
                c.press = [this] { create(); };
                controls.push_back (std::move (c));
            }
            proxies.sync (std::move (controls));
            repaint();
        }

        void togglePitchBends()
        {
            settings.pitchBends = ! settings.pitchBends;
            refresh();
        }

        void create()
        {
            if (! notes.empty() && onCreate)
                onCreate (notes, settings);
        }

        // ------------------------------------------------------------------ paint
        static void drawButton (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, bool strong, bool enabled = true)
        {
            const float alpha = enabled ? 1.0f : 0.4f;
            g.setColour ((strong ? Theme::accent.withAlpha (0.18f) : Theme::surface).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour ((strong ? Theme::accent : Theme::border).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (text, r, juce::Justification::centred, false);
        }

        static juce::String noteName (int pitch)
        {
            return juce::MidiMessage::getMidiNoteName (pitch, true, true, 4);   // middle C is C4, as in the piano roll
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bgPanel);

            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
            const juce::String heading ("CONVERT TO MIDI");
            auto header = headerArea;
            const int headingW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), heading) + 14;
            g.drawText (heading, header.removeFromLeft (headingW), juce::Justification::centredLeft, false);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (12.0f));
            g.drawText (conversion.clipName, header, juce::Justification::centredLeft, true);

            const juce::String dot (juce::CharPointer_UTF8 ("  \xc2\xb7  "));
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawText (notes.empty()
                            ? juce::String ("No notes at these settings. Raise the sensitivity or lower the shortest note.")
                            : juce::String ((int) notes.size()) + (notes.size() == 1 ? " note" : " notes")
                                  + dot + noteName (noteLow) + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 ")) + noteName (noteHigh)
                                  + dot + "Basic Pitch, on this computer",
                        infoArea, juce::Justification::centredLeft, true);

            paintRoll (g);

            const auto specs = sliderSpecs();
            for (size_t i = 0; i < specs.size() && i < sliderAreas.size(); ++i)
                paintSlider (g, sliderAreas[i], specs[i]);

            // Pitch bends toggle.
            {
                auto r = bendsToggle;
                auto box = r.removeFromLeft (16).withSizeKeepingCentre (14, 14).toFloat();
                g.setColour (Theme::surface);
                g.fillRoundedRectangle (box, 3.0f);
                g.setColour (settings.pitchBends ? Theme::accent : Theme::border);
                g.drawRoundedRectangle (box.reduced (0.5f), 3.0f, 1.0f);
                if (settings.pitchBends)
                {
                    g.setColour (Theme::accent);
                    g.fillRoundedRectangle (box.reduced (3.5f), 1.5f);
                }
                g.setColour (Theme::textMain);
                g.setFont (Theme::uiSize (10.0f));
                g.drawText ("Pitch bends", r.withTrimmedLeft (6), juce::Justification::centredLeft, false);
            }

            drawButton (g, cancelBtn, "CANCEL", false);
            drawButton (g, createBtn, "CREATE MIDI TRACK", true, ! notes.empty());
        }

        void paintRoll (juce::Graphics& g)
        {
            auto area = rollArea;
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (area.toFloat(), 4.0f);

            auto keys = area.removeFromLeft (34);
            const int rows = highest - lowest + 1;
            const float rowH = (float) area.getHeight() / (float) rows;
            const double length = juce::jmax (0.001, conversion.timing.clipLength);
            auto yFor = [&] (int pitch) { return (float) area.getBottom() - (float) (pitch - lowest + 1) * rowH; };

            // Black-key rows shaded, C rows labelled.
            for (int p = lowest; p <= highest; ++p)
            {
                const int pc = p % 12;
                const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                const auto row = juce::Rectangle<float> ((float) area.getX(), yFor (p), (float) area.getWidth(), rowH);
                if (black)
                {
                    g.setColour (Theme::surface.withAlpha (0.45f));
                    g.fillRect (row);
                }
                if (pc == 0)
                {
                    g.setColour (Theme::border.withAlpha (0.8f));
                    g.fillRect (row.getX(), row.getBottom() - 1.0f, row.getWidth(), 1.0f);
                    if (rowH * 12.0f >= 14.0f)
                    {
                        g.setColour (Theme::textMuted);
                        g.setFont (Theme::uiSize (8.5f));
                        g.drawText (noteName (p), juce::Rectangle<float> ((float) keys.getX(), row.getBottom() - 12.0f, (float) keys.getWidth() - 4.0f, 12.0f),
                                    juce::Justification::centredRight, false);
                    }
                }
            }

            for (const auto& n : notes)
            {
                const float x0 = (float) area.getX() + (float) (n.start / length) * (float) area.getWidth();
                const float x1 = (float) area.getX() + (float) ((n.start + n.length) / length) * (float) area.getWidth();
                const auto r = juce::Rectangle<float> (x0, yFor (n.pitch), juce::jmax (2.0f, x1 - x0), juce::jmax (2.0f, rowH - 1.0f));
                g.setColour (Theme::accent.withAlpha (0.35f + 0.65f * (float) n.velocity / 127.0f));
                g.fillRoundedRectangle (r, juce::jmin (2.0f, rowH * 0.3f));
                if (! n.pitchWheel.empty())
                {
                    g.setColour (Theme::meterYellow);
                    g.fillRect (r.withTop (r.getBottom() - 1.0f));
                }
            }

            g.setColour (Theme::border);
            g.drawRoundedRectangle (rollArea.toFloat().reduced (0.5f), 4.0f, 1.0f);
        }

        void paintSlider (juce::Graphics& g, juce::Rectangle<int> r, const SliderSpec& spec)
        {
            const double v = spec.get (settings);
            auto label = r.removeFromTop (16);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText (spec.title.toUpperCase(), label, juce::Justification::centredLeft, true);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText (spec.text (v), label, juce::Justification::centredRight, false);

            auto track = trackBounds (r);
            g.setColour (Theme::surface);
            g.fillRoundedRectangle (track, 2.0f);
            const float prop = (float) spec.range.getLength() > 0.0f ? (float) ((v - spec.range.getStart()) / spec.range.getLength()) : 0.0f;
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (track.withWidth (track.getWidth() * prop), 2.0f);
            const float cx = track.getX() + track.getWidth() * prop;
            g.setColour (Theme::textMain);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ cx, track.getCentreY() }));
        }

        static juce::Rectangle<float> trackBounds (juce::Rectangle<int> sliderArea)
        {
            auto r = sliderArea.withTrimmedTop (16).toFloat();
            return r.withSizeKeepingCentre (r.getWidth() - 12.0f, 4.0f);
        }

        void paintOverChildren (juce::Graphics& g) override   { proxies.paintFocusRing (g); }

        // ------------------------------------------------------------------ mouse
        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto pos = e.getPosition();
            dragging = -1;
            for (size_t i = 0; i < sliderAreas.size(); ++i)
                if (sliderAreas[i].contains (pos))
                {
                    dragging = (int) i;
                    if (e.getNumberOfClicks() >= 2)
                        setSetting (i, sliderSpecs()[i].resetValue);
                    else
                        dragTo (pos.x);
                    return;
                }
            if (bendsToggle.contains (pos)) { togglePitchBends(); return; }
            if (cancelBtn.contains (pos))   { if (onCancel) onCancel(); return; }
            if (createBtn.contains (pos))   { create(); return; }
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging >= 0)
                dragTo (e.getPosition().x);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging >= 0)
            {
                dragging = -1;
                stopTimer();
                refresh();
            }
        }

        void dragTo (int x)
        {
            const auto track = trackBounds (sliderAreas[(size_t) dragging]);
            const auto spec = sliderSpecs()[(size_t) dragging];
            const double prop = juce::jlimit (0.0, 1.0, (double) ((float) x - track.getX()) / (double) track.getWidth());
            setSetting ((size_t) dragging, spec.range.getStart() + prop * spec.range.getLength());
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::returnKey) { create(); return true; }
            if (key == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
            return false;
        }

        const Notes& getNotes() const noexcept         { return notes; }
        const Settings& getSettings() const noexcept   { return settings; }

        Aerion::AI::MidiConversion conversion;
        Settings settings;
        Notes notes;
        int lowest = 48, highest = 72, noteLow = 60, noteHigh = 60;
        int dragging = -1;
        juce::Rectangle<int> headerArea, infoArea, rollArea, bendsToggle, cancelBtn, createBtn;
        std::vector<juce::Rectangle<int>> sliderAreas;
        Accessibility::ProxyPool proxies { *this };
    };

private:
    Content* content = nullptr;
    std::function<void()> closed;
};
