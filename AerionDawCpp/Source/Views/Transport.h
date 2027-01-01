#pragma once

// Bottom transport bar and the metronome settings popup.

#include "../UI/LiveChord.h"
#include "../Workspace/Arrangement.h"
#include "ViewShared.h"
#include "KeyMenu.h"

//==============================================================================
// Bottom transport bar. Left to right: audio status (sample rate, buffer, CPU)
// and recording time left; the transport buttons with the main and second
// time displays; then key, tempo, time signature and the master level.
// Narrow windows drop the second display, recording time, key and master.
class Transport : public juce::Component,
                  public juce::ValueTree::Listener
{
public:
    enum class TimeFormat { bars = 0, seconds, samples, timecode };

    /** The CHANNEL panel: opens the Plugin Overview for the selected track. */
    std::function<void()> onShowPluginOverview;
    /** The selected track's name for the CHANNEL panel (empty: none selected). */
    std::function<juce::String()> getChannelName;
    /** Time display menu › Timecode and Sync...: opens the Sync window. */
    std::function<void()> onShowTimecodeSettings;

    Transport(AudioEngineManager& ae, ProjectData& pd) : audioEngine(ae), projectData(pd)
    {
        projectData.getProjectTree().addListener (this);

        auto loadIcon = &Icons::load;
        icons[(int)Glyph::play]    = loadIcon (BinaryData::aerion_transport_play_svg,    BinaryData::aerion_transport_play_svgSize);
        icons[(int)Glyph::stop]    = loadIcon (BinaryData::aerion_transport_stop_svg,    BinaryData::aerion_transport_stop_svgSize);
        icons[(int)Glyph::record]  = loadIcon (BinaryData::aerion_transport_record_svg,  BinaryData::aerion_transport_record_svgSize);
        icons[(int)Glyph::rewind]  = loadIcon (BinaryData::aerion_transport_rewind_svg,  BinaryData::aerion_transport_rewind_svgSize);
        icons[(int)Glyph::forward] = loadIcon (BinaryData::aerion_transport_forward_svg, BinaryData::aerion_transport_forward_svgSize);
        icons[(int)Glyph::loop]    = loadIcon (BinaryData::aerion_transport_loop_svg,    BinaryData::aerion_transport_loop_svgSize);

        auto setupLabel = [this] (juce::Label& l)
        {
            l.setFont (lcdFont (12.5f));
            l.setJustificationType (juce::Justification::centred);
            l.setColour (juce::Label::textColourId, Theme::textMain);
            l.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            l.setEditable (true, false, false);
            l.setColour (juce::Label::textWhenEditingColourId, Theme::textMain);
            l.setColour (juce::Label::backgroundWhenEditingColourId, Theme::surface);
            addAndMakeVisible (l);
        };

        setupLabel (tempoLabel);
        tempoLabel.onTextChange = [this] {
            double bpm = tempoLabel.getText().getDoubleValue();
            if (bpm > 0) audioEngine.setTempo (bpm);
        };

        tempoLabel.setTitle ("Tempo, beats per minute");

        setupLabel (timeSigLabel);
        timeSigLabel.setTitle ("Time signature");
        timeSigLabel.onTextChange = [this] {
            juce::String s = timeSigLabel.getText();
            int n = s.upToFirstOccurrenceOf ("/", false, false).getIntValue();
            int d = s.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if (n > 0 && d > 0)
                audioEngine.setTimeSigAtPosition (audioEngine.getTransportPosition(), n, d);
        };

        if (auto* s = audioEngine.getUserSettings())
        {
            primaryFormat   = toFormat (s->getIntValue (kPrimaryFormatKey,   (int) TimeFormat::bars));
            secondaryFormat = toFormat (s->getIntValue (kSecondaryFormatKey, (int) TimeFormat::seconds));
        }

        setTitle ("Transport");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        // Like the Inspector: a click takes focus here. Otherwise JUCE hands it to
        // the first focusable child, its first button, and Space pressed that
        // instead of starting playback.
        setWantsKeyboardFocus (true);
    }

    ~Transport() override { projectData.getProjectTree().removeListener (this); }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { repaint(); }

    //==========================================================================
    // Time displays

    TimeFormat getPrimaryFormat() const noexcept    { return primaryFormat; }
    TimeFormat getSecondaryFormat() const noexcept  { return secondaryFormat; }

    void setTimeFormats (TimeFormat primary, TimeFormat secondary)
    {
        primaryFormat = primary;
        secondaryFormat = secondary;

        if (auto* s = audioEngine.getUserSettings())
        {
            s->setValue (kPrimaryFormatKey,   (int) primary);
            s->setValue (kSecondaryFormatKey, (int) secondary);
        }

        resized();
        repaint();
    }

    static juce::String formatName (TimeFormat f)
    {
        switch (f)
        {
            case TimeFormat::bars:     return "BARS";
            case TimeFormat::seconds:  return "TIME";
            case TimeFormat::samples:  return "SAMPLES";
            case TimeFormat::timecode: return "TIMECODE";
        }
        return {};
    }

    /** `seconds` in format `f`: "12.3.2.040" (bar.beat.16th.tick at 960 PPQ),
        "1:05.250" (or "1:02:05.250"), the sample count, or SMPTE timecode
        at the project's rate from its start time ("01:00:12:05"). */
    juce::String formatTime (TimeFormat f, double seconds)
    {
        seconds = juce::jmax (0.0, seconds);

        if (f == TimeFormat::timecode)
            return audioEngine.formatTimecode (seconds);

        if (f == TimeFormat::bars)
        {
            const auto bb = audioEngine.getEdit().tempoSequence.toBarsAndBeats (tracktion::TimePosition::fromSeconds (seconds));
            const double beats = bb.beats.inBeats();
            const double frac = beats - std::floor (beats);
            const double sixteenths = frac * 4.0;
            const int tick = juce::jlimit (0, 239, (int) ((sixteenths - std::floor (sixteenths)) * 240.0));
            return juce::String::formatted ("%d.%d.%d.%03d", bb.bars + 1, (int) std::floor (beats) + 1,
                                            (int) std::floor (sixteenths) + 1, tick);
        }

        if (f == TimeFormat::samples)
        {
            const double sr = audioEngine.getBufferInfo().sampleRate;
            return juce::String ((juce::int64) std::floor (seconds * (sr > 0.0 ? sr : 44100.0)));
        }

        const auto totalMs = (juce::int64) std::floor (seconds * 1000.0 + 0.5);
        const int ms = (int) (totalMs % 1000);
        const auto totalSecs = totalMs / 1000;
        const int secs = (int) (totalSecs % 60);
        const int mins = (int) ((totalSecs / 60) % 60);
        const int hours = (int) (totalSecs / 3600);
        return hours > 0 ? juce::String::formatted ("%d:%02d:%02d.%03d", hours, mins, secs, ms)
                         : juce::String::formatted ("%d:%02d.%03d", mins, secs, ms);
    }

    static juce::String formatRecordTime (double seconds)
    {
        if (seconds < 0.0)              return juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"));
        if (seconds < 3600.0)           return juce::String ((int) (seconds / 60.0)) + " min";
        if (seconds < 48.0 * 3600.0)    return juce::String (seconds / 3600.0, 1) + " h";
        return juce::String ((int) (seconds / 86400.0)) + " days";
    }

    //==========================================================================
    /** Which optional readouts fit; set by resized(). */
    bool isShowingSecondaryTime() const noexcept   { return showSecondary; }
    bool isShowingRecordTime() const noexcept      { return showRecordTime; }
    bool isShowingKey() const noexcept             { return showKey; }
    bool isShowingMaster() const noexcept          { return showMaster; }
    bool isShowingChannel() const noexcept         { return showChannel; }

    juce::Rectangle<int> getMasterBounds() const noexcept   { return masterBounds; }

    /** Every display frame: KEY shows the key at the playhead. */
    void syncKey()
    {
        if (showKey && ! (audioEngine.getKeyAt (audioEngine.getTransportPosition()) == shownKey))
            repaint (keyBounds);
    }

    /** Every display frame: CHORD names what is being played. */
    void syncChord (const std::bitset<128>& held, double seconds)
    {
        if (played.update (held, seconds) && showChord)
            repaint (chordBounds);
    }
    juce::String getPlayedChord() const   { return played.getName(); }
    /** A click on CHORD. */
    std::function<void()> onAddChord;

    /** Repaints only the master level (the meter tick during playback). */
    void repaintMasterMeter()
    {
        if (showMaster)
            repaint (masterBounds);
    }

    void resized() override
    {
        const int W = getWidth();
        const int panelY = (getHeight() - kPanelH) / 2;
        auto panel = [panelY] (int x, int w) { return juce::Rectangle<int> (x, panelY, w, kPanelH); };

        // Which readouts, and in which order, is up to the user (Workspace/Arrangement.h).
        namespace Arrange = Aerion::Arrangement;
        std::vector<juce::String> leftIds, rightIds;
        showSecondary = false;
        int part = 0;
        for (auto& id : Arrange::get (Arrange::Place::transport))
        {
            if (id == "|")                  ++part;
            else if (id == "secondaryTime") showSecondary = true;
            else                            (part == 0 ? leftIds : rightIds).push_back (id);
        }

        // Readouts beside each other share a panel; the channel and the master
        // have their own. Optional ones drop out, least useful first, until
        // everything fits with at least kGroupGap between groups.
        juce::StringArray dropped;
        auto runsOf = [&] (const std::vector<juce::String>& ids)
        {
            std::vector<Run> runs;
            for (auto& id : ids)
            {
                if (dropped.contains (id)) continue;
                const bool alone = id == "channel" || id == "master";
                if (runs.empty() || alone || runs.back().alone) runs.push_back ({ alone, {} });
                for (auto& c : cells()) if (id == c.id) runs.back().cells.push_back (c);
            }
            return runs;
        };
        auto widthOf = [] (const std::vector<Run>& runs)
        {
            int w = 0;
            for (auto& run : runs)
            {
                if (w > 0) w += kGap;
                for (auto& c : run.cells) w += c.width;
            }
            return w;
        };
        auto centreWidth = [&] { return kDockW + kGap + kPrimaryW + (showSecondary ? kSecondaryW : 0); };
        for (auto* id : { "secondaryTime", "recordTime", "chord", "channel", "key", "master", "" })
        {
            leftRuns  = runsOf (leftIds);
            rightRuns = runsOf (rightIds);
            if (2 * kMargin + widthOf (leftRuns) + centreWidth() + widthOf (rightRuns) + 2 * kGroupGap <= W)
                break;
            dropped.add (id);
            if (dropped.contains ("secondaryTime")) showSecondary = false;
        }

        for (auto& c : cells()) *c.bounds = {};
        auto place = [&] (std::vector<Run>& runs, int x)
        {
            for (auto& run : runs)
            {
                const int start = x;
                for (auto& c : run.cells) { *c.bounds = panel (x, c.width); x += c.width; }
                run.bounds = panel (start, x - start);
                x += kGap;
            }
        };
        place (leftRuns, kMargin);
        const int leftEnd    = kMargin + widthOf (leftRuns);
        const int rightStart = W - kMargin - widthOf (rightRuns);
        place (rightRuns, rightStart);
        showRecordTime = ! recordTimeBounds.isEmpty();
        showKey        = ! keyBounds.isEmpty();
        showChord      = ! chordBounds.isEmpty();
        showMaster     = ! masterBounds.isEmpty();
        showChannel    = ! channelBounds.isEmpty();

        tempoLabel.setVisible (! tempoBounds.isEmpty());
        timeSigLabel.setVisible (! timeSigBounds.isEmpty());
        timeSigLabel.setBounds (timeSigBounds.withTrimmedBottom (kCaptionH).reduced (3, 4));
        tempoLabel.setBounds (tempoBounds.withTrimmedBottom (kCaptionH).reduced (3, 4));

        // Centre: the dock and the time panel, centred in the bar when there is
        // room, else centred between the other two groups.
        const int lo = leftEnd + kGroupGap;
        const int hi = rightStart - kGroupGap - centreWidth();
        int cx = juce::jlimit (lo, juce::jmax (lo, hi), (W - centreWidth()) / 2);

        dockBounds = panel (cx, kDockW);
        int bx = cx + kDockPad;
        const int by = panelY + (kPanelH - kBtnS) / 2;
        for (auto* b : { &rewindBounds, &forwardBounds, &stopBounds, &playBounds, &recBounds, &loopBounds })
        {
            *b = { bx, by, kBtnS, kBtnS };
            bx += kBtnS + kBtnGap;
        }

        cx += kDockW + kGap;
        primaryBounds = panel (cx, kPrimaryW);
        secondaryBounds = showSecondary ? panel (cx + kPrimaryW, kSecondaryW) : juce::Rectangle<int>();

        auto button = [this] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r,
                              std::function<bool()> isOn = nullptr)
        {
            Accessibility::Control c;
            c.id = id;
            c.title = title;
            c.role = isOn != nullptr ? Accessibility::Role::toggle : Accessibility::Role::button;
            c.bounds = r;
            c.isOn = std::move (isOn);
            c.press = [this, centre = r.getCentre()] { Accessibility::clickAt (*this, centre); };
            return c;
        };

        std::vector<Accessibility::Control> controls {
            button ("rewind",  "Rewind",  rewindBounds),
            button ("forward", "Forward", forwardBounds),
            button ("stop",    "Stop",    stopBounds),
            button ("play",    "Play",    playBounds, [this] { return audioEngine.isPlaying(); }),
            button ("record",  "Record",  recBounds,  [this] { return audioEngine.isRecording(); }),
            button ("loop",    "Loop",    loopBounds, [this] { return audioEngine.isLooping(); }),
            button ("primaryTime", "Main time display: change format", primaryBounds) };

        if (showSecondary)
            controls.push_back (button ("secondaryTime", "Second time display: change format", secondaryBounds));
        if (showChord)
            controls.push_back (button ("chord", "Chord you play: add it to the song", chordBounds));
        if (showKey)
            controls.push_back (button ("key", "Project key", keyBounds));
        if (showChannel)
            controls.push_back (button ("channel", "Plugin Overview of the selected track", channelBounds));

        if (showMaster)
        {
            Accessibility::Control master;
            master.id = "masterVolume";
            master.title = "Master volume";
            master.role = Accessibility::Role::slider;
            master.bounds = masterBounds;
            master.range = { AudioEngineManager::kMinVolumeDb, 6.0 };
            master.step = 0.5; master.fineStep = 0.1; master.bigStep = 6.0; master.resetValue = 0.0;
            master.getValue = [this] { auto* m = audioEngine.getMasterTrack(); return m != nullptr ? (double) audioEngine.getTrackVolumeDb (m) : 0.0; };
            master.setValue = [this] (double v) { if (auto* m = audioEngine.getMasterTrack()) { audioEngine.setTrackVolumeDb (m, (float) v); repaint (masterBounds); } };
            master.valueText = [] (double v) { return juce::String (v, 1) + " dB"; };
            controls.push_back (master);
        }

        proxies.sync (controls);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        proxies.paintFocusRing (g);
    }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    void paint (juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("Transport::paint");

        Theme::fillBackgroundGradient (g, getLocalBounds());
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawLine (0.0f, 0.0f, (float)getWidth(), 0.0f);

        const double pos = audioEngine.getTransportPosition();

        for (auto* runs : { &leftRuns, &rightRuns })
            for (auto& run : *runs)
            {
                if (run.alone)
                {
                    if (run.cells.front().bounds == &masterBounds) drawMaster (g);
                    else                                           drawChannel (g);
                    continue;
                }
                drawDisplayPanel (g, run.bounds);
                for (size_t i = 0; i < run.cells.size(); ++i)
                {
                    drawCell (g, run.cells[i].bounds, pos);
                    if (i + 1 < run.cells.size()) drawPanelDivider (g, run.cells[i].bounds->getRight(), run.bounds);
                }
            }

        // -- Centre: transport buttons in one dock ------------------------------
        drawDock (g, dockBounds.toFloat());
        drawBtn (g, rewindBounds.toFloat(),  Glyph::rewind);
        drawBtn (g, forwardBounds.toFloat(), Glyph::forward);
        drawBtn (g, stopBounds.toFloat(),    Glyph::stop);
        drawBtn (g, playBounds.toFloat(),    Glyph::play,   audioEngine.isPlaying());
        drawBtn (g, recBounds.toFloat(),     Glyph::record, audioEngine.isRecording());
        drawBtn (g, loopBounds.toFloat(),    Glyph::loop,   audioEngine.getEdit().getTransport().looping);

        // -- Time displays: one panel, the second display after a hairline ----
        {
            const auto timePanel = showSecondary ? primaryBounds.getUnion (secondaryBounds) : primaryBounds;
            drawDisplayPanel (g, timePanel, hovered == &primaryBounds || hovered == &secondaryBounds);
            drawTimeDisplay (g, primaryBounds, primaryFormat, pos, 15.0f, Theme::accent);
            if (showSecondary)
            {
                drawPanelDivider (g, primaryBounds.getRight(), timePanel);
                drawTimeDisplay (g, secondaryBounds, secondaryFormat, pos, 11.0f, Theme::textMain.withAlpha (0.82f));
            }
        }
    }

    /** One readout of a shared panel. */
    void drawCell (juce::Graphics& g, const juce::Rectangle<int>* cell, double pos)
    {
        const auto bi = audioEngine.getBufferInfo();
        if (cell == &srBounds)
        {
            if (bi.hasDevice) drawValue (g, srBounds, juce::String (bi.sampleRate / 1000.0, 1) + " kHz", Theme::textMain, 10.5f);
            else              drawValue (g, srBounds, "No device", Theme::meterRed, 10.5f);
            drawCaption (g, srBounds, "SAMPLE RATE");
        }
        else if (cell == &bufBounds)
        {
            drawValue (g, bufBounds, juce::String (bi.blockSize) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "))
                                       + juce::String (bi.oneBlockMs, 1) + " ms", Theme::textMain, 10.5f);
            drawCaption (g, bufBounds, "BUFFER");
        }
        else if (cell == &cpuBounds)
        {
            const float cpu = juce::jlimit (0.0f, 1.0f, bi.cpuUsage);
            const auto cpuCol = cpu > 0.85f ? Theme::meterRed : cpu > 0.60f ? Theme::meterYellow : Theme::accent;
            const auto bar = cpuBounds.withTrimmedBottom (kCaptionH).toFloat().reduced (10.0f, 0.0f)
                                      .withSizeKeepingCentre ((float) cpuBounds.getWidth() - 20.0f, 4.0f).translated (0.0f, 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (cpuCol);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (bar.getHeight(), bar.getWidth() * cpu)), 2.0f);
            drawCaption (g, cpuBounds, "CPU " + juce::String (juce::roundToInt (cpu * 100.0f)) + "%");
        }
        else if (cell == &recordTimeBounds)
        {
            const auto nowMs = juce::Time::getMillisecondCounter();
            if (lastRecordTimeCheckMs == 0 || nowMs - lastRecordTimeCheckMs > 2000)
            {
                recordTimeSecs = audioEngine.getRecordTimeRemainingSeconds();
                lastRecordTimeCheckMs = nowMs;
            }

            const bool low = recordTimeSecs >= 0.0 && recordTimeSecs < 600.0;
            drawValue (g, recordTimeBounds, formatRecordTime (recordTimeSecs), low ? Theme::meterRed : Theme::textMain, 10.5f);
            drawCaption (g, recordTimeBounds, "RECORD LEFT");
        }
        else if (cell == &keyBounds)
        {
            if (hovered == &keyBounds)
            {
                g.setColour (Theme::accent.withAlpha (0.07f));
                g.fillRoundedRectangle (keyBounds.toFloat().reduced (2.0f), 5.0f);
            }

            shownKey = audioEngine.getKeyAt (audioEngine.getTransportPosition());
            const auto name = AudioEngineManager::getShortKeyName (shownKey);
            drawValue (g, keyBounds, name, Theme::textMain, name.length() > 4 ? 9.0f : 12.0f);
            drawCaption (g, keyBounds, "KEY", true);
        }
        else if (cell == &chordBounds)
        {
            const auto& name = played.getName();
            if (hovered == &chordBounds && name.isNotEmpty())
            {
                g.setColour (Theme::accent.withAlpha (0.12f));
                g.fillRoundedRectangle (chordBounds.toFloat().reduced (2.0f), 5.0f);
            }
            drawValue (g, chordBounds, name.isNotEmpty() ? name : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")),
                       name.isEmpty() ? Theme::textMuted : played.isSounding() ? Theme::accent : Theme::textMain,
                       name.length() > 5 ? 9.0f : 12.0f);
            drawCaption (g, chordBounds, hovered == &chordBounds && name.isNotEmpty() ? "+ ADD" : "CHORD");
        }
        else if (cell == &tempoBounds)
        {
            if (! tempoLabel.isBeingEdited())
                tempoLabel.setText (juce::String::formatted ("%.2f", audioEngine.getTempoAtPosition (pos)),
                                    juce::dontSendNotification);
            const int speed = audioEngine.getPracticeSpeed();   // of the Score's practice tools
            drawCaption (g, tempoBounds, speed == 100 ? juce::String ("TEMPO") : "AT " + juce::String (speed) + "%", speed != 100);
        }
        else if (cell == &timeSigBounds)
        {
            if (! timeSigLabel.isBeingEdited())
                timeSigLabel.setText (audioEngine.getTimeSigAtPosition (pos), juce::dontSendNotification);
            drawCaption (g, timeSigBounds, "TIME SIG");
        }
    }

    /** The selected track; opens its Plugin Overview. */
    void drawChannel (juce::Graphics& g)
    {
        drawDisplayPanel (g, channelBounds, hovered == &channelBounds);
        const auto name = getChannelName ? getChannelName() : juce::String();
        g.setColour (name.isNotEmpty() ? Theme::textMain : Theme::textMuted);
        g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
        g.drawFittedText (name.isNotEmpty() ? name : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")),
                          channelBounds.withTrimmedBottom (kCaptionH).reduced (8, 0).translated (0, 2),
                          juce::Justification::centred, 1, 0.8f);
        drawCaption (g, channelBounds, "CHANNEL", true);
    }

    /** A value in the upper part of a display cell. */
    static void drawValue (juce::Graphics& g, juce::Rectangle<int> cell, const juce::String& text,
                           juce::Colour colour, float pt)
    {
        g.setColour (colour);
        g.setFont (lcdFont (pt));
        g.drawFittedText (text, cell.withTrimmedBottom (kCaptionH).reduced (6, 0).translated (0, 2),
                          juce::Justification::centred, 1, 0.75f);
    }

    std::unique_ptr<juce::Drawable> icons[6];  // indexed by Glyph enum: play, stop, record, rewind, forward, loop

    enum class Glyph { play, stop, record, rewind, forward, loop };

    /** Digits that keep their width while they count: a monospace face. */
    static juce::Font lcdFont (float logicalPt)
    {
        return juce::Font (juce::FontOptions (Theme::monospacedFaceName(),
                                              logicalPt * Theme::kUiFontScale, juce::Font::bold));
    }

    /** The rounded tray the six transport buttons sit in. */
    static void drawDock (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (Theme::display.brighter (0.03f), r.getX(), r.getY(),
                                                 Theme::display.darker (0.1f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 8.0f, r.getRight() - 8.0f);
        g.setColour (Theme::border.withAlpha (0.55f));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    }

    void drawBtn (juce::Graphics& g, juce::Rectangle<float> b, Glyph k, bool active = false)
    {
        auto bc = b.reduced (1.0f);
        const bool isRecord = k == Glyph::record;
        const juce::Colour col = isRecord ? Theme::recordRed : Theme::accent;
        const bool hot = hovered != nullptr && hovered->toFloat() == b;

        if (active)
        {
            // A soft glow behind, a tinted face and a bright rim.
            g.setColour (col.withAlpha (0.10f));
            g.fillRoundedRectangle (bc.expanded (2.0f), 9.0f);
            g.setGradientFill (juce::ColourGradient (col.withAlpha (0.30f), bc.getX(), bc.getY(),
                                                     col.withAlpha (0.14f), bc.getX(), bc.getBottom(), false));
            g.fillRoundedRectangle (bc, 7.0f);
            g.setColour (col.withAlpha (0.65f));
            g.drawRoundedRectangle (bc.reduced (0.5f), 7.0f, 1.0f);
        }
        else if (hot)
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillRoundedRectangle (bc, 7.0f);
        }

        const auto iconCol = active   ? col.brighter (0.25f)
                           : isRecord ? Theme::recordRed.withAlpha (hot ? 1.0f : 0.8f)
                           : hot      ? Theme::textMain
                                      : Theme::textMuted.withAlpha (0.9f);

        if (auto* icon = icons[(int) k].get())
        {
            Icons::draw (g, *icon, bc.reduced (6.0f), iconCol);
            return;
        }

        float cx = bc.getCentreX(), cy = bc.getCentreY();
        g.setColour (iconCol);

        switch (k)
        {
            case Glyph::play: {
                juce::Path p;
                p.addTriangle (cx - 5.0f, cy - 7.0f, cx - 5.0f, cy + 7.0f, cx + 7.0f, cy);
                g.fillPath (p);
            } break;
            case Glyph::stop:
                g.fillRoundedRectangle (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f, 2.0f);
                break;
            case Glyph::record:
                g.fillEllipse (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
                break;
            case Glyph::rewind: {
                juce::Path p;
                p.addTriangle (cx - 2.0f, cy, cx + 7.0f, cy - 6.0f, cx + 7.0f, cy + 6.0f);
                p.addTriangle (cx - 9.0f, cy, cx - 2.0f, cy - 6.0f, cx - 2.0f, cy + 6.0f);
                g.fillPath (p);
            } break;
            case Glyph::forward: {
                juce::Path p;
                p.addTriangle (cx + 2.0f, cy, cx - 7.0f, cy - 6.0f, cx - 7.0f, cy + 6.0f);
                p.addTriangle (cx + 9.0f, cy, cx + 2.0f, cy - 6.0f, cx + 2.0f, cy + 6.0f);
                g.fillPath (p);
            } break;
            case Glyph::loop: {
                g.drawEllipse (cx - 7.5f, cy - 5.5f, 15.0f, 11.0f, 1.5f);
                juce::Path arrow;
                arrow.addTriangle (cx + 5.5f, cy - 7.5f, cx + 9.5f, cy - 1.5f, cx + 1.5f, cy - 1.5f);
                g.fillPath (arrow);
            } break;
        }
    }

    /** A recessed display: dark glass with a faint top highlight. */
    static void drawDisplayPanel (juce::Graphics& g, juce::Rectangle<int> b, bool hot = false)
    {
        const auto r = b.toFloat();
        g.setGradientFill (juce::ColourGradient (Theme::display.darker (0.6f * Theme::shade()), r.getX(), r.getY(),
                                                 Theme::display, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f * Theme::shade()));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 6.0f, r.getRight() - 6.0f);
        g.setColour (hot ? Theme::accent.withAlpha (0.55f) : Theme::border.withAlpha (0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
    }

    static void drawPanelDivider (juce::Graphics& g, int x, juce::Rectangle<int> panel)
    {
        g.setColour (Theme::border.withAlpha (0.45f));
        g.drawVerticalLine (x, (float) panel.getY() + 7.0f, (float) panel.getBottom() - 7.0f);
    }

    /** The caption under a value; `menu` adds a small chevron: click to choose. */
    static void drawCaption (juce::Graphics& g, juce::Rectangle<int> b, const juce::String& text, bool menu = false)
    {
        const auto font = Theme::uiSize (7.5f).withStyle (juce::Font::bold).withExtraKerningFactor (0.1f);
        g.setColour (Theme::textMuted.withAlpha (0.55f));
        g.setFont (font);
        const auto row = juce::Rectangle<int> (b.getX(), b.getBottom() - 12, b.getWidth(), 10);
        g.drawText (text, row, juce::Justification::centred);

        if (menu)
        {
            const float textW = juce::GlyphArrangement::getStringWidth (font, text);
            const float x = (float) row.getCentreX() + textW * 0.5f + 4.0f;
            const float y = (float) row.getCentreY();
            juce::Path chevron;
            chevron.startNewSubPath (x, y - 1.5f);
            chevron.lineTo (x + 3.0f, y + 1.5f);
            chevron.lineTo (x + 6.0f, y - 1.5f);
            g.strokePath (chevron, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();

        if (playBounds.contains(p)) audioEngine.play();
        if (stopBounds.contains(p)) audioEngine.stop();
        if (recBounds.contains(p))  audioEngine.record();

        if (rewindBounds.contains(p))
        {
            if (audioEngine.getTransportPosition() > 0.1)
                audioEngine.setTransportPosition(0.0);
            else
                audioEngine.setTransportPosition(juce::jmax(0.0, audioEngine.getTransportPosition() - 4.0));
        }

        if (forwardBounds.contains(p))
            audioEngine.setTransportPosition(audioEngine.getTransportPosition() + 4.0);

        if (loopBounds.contains(p)) {
            auto& t = audioEngine.getEdit().getTransport();
            t.looping = ! t.looping;
        }

        if (primaryBounds.contains (p))
            showFormatMenu (true);
        else if (showSecondary && secondaryBounds.contains (p))
            showFormatMenu (false);
        else if (showChord && chordBounds.contains (p))
        {
            if (onAddChord) onAddChord();
        }
        else if (showKey && keyBounds.contains (p))
            showKeyMenu();
        else if (showChannel && channelBounds.contains (p))
        {
            if (onShowPluginOverview) onShowPluginOverview();
            return;
        }
        else if (showMaster && masterBounds.contains (p))
        {
            if (auto* master = audioEngine.getMasterTrack())
            {
                draggingMaster = true;
                audioEngine.beginTrackParamGesture (master, AudioEngineManager::AutomationParamKind::Volume);
                setMasterFromX (e.x);
            }
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (draggingMaster)
            setMasterFromX (e.x);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! draggingMaster)
            return;

        draggingMaster = false;
        if (auto* master = audioEngine.getMasterTrack())
            audioEngine.endTrackParamGesture (master, AudioEngineManager::AutomationParamKind::Volume);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (showMaster && masterBounds.contains (e.getPosition()))
            if (auto* master = audioEngine.getMasterTrack())
            {
                audioEngine.setTrackVolumeDb (master, 0.0f);
                repaint (masterBounds);
            }
    }

private:
    // Layout: every panel is kPanelH tall; kGap inside a group, kGroupGap between groups.
    static constexpr int kPanelH = 38, kCaptionH = 12, kMargin = 10, kGap = 8, kGroupGap = 16;
    static constexpr int kBtnS = 30, kBtnGap = 4, kDockPad = 4;
    static constexpr int kDockW = 6 * kBtnS + 5 * kBtnGap + 2 * kDockPad;
    static constexpr int kSrW = 74, kBufW = 92, kCpuW = 60, kRecW = 78;
    static constexpr int kPrimaryW = 150, kSecondaryW = 112;
    static constexpr int kKeyW = 52, kChordW = 66, kTempoW = 76, kSigW = 58, kMasterW = 112, kChannelW = 120;
    static constexpr const char* kPrimaryFormatKey   = "transportPrimaryTimeFormat";
    static constexpr const char* kSecondaryFormatKey = "transportSecondaryTimeFormat";

    AudioEngineManager& audioEngine;
    ProjectData& projectData;
    juce::Rectangle<int> playBounds, stopBounds, recBounds, rewindBounds, forwardBounds, loopBounds, tempoBounds, timeSigBounds;
    juce::Rectangle<int> primaryBounds, secondaryBounds, recordTimeBounds, keyBounds, chordBounds, masterBounds, channelBounds;
    juce::Rectangle<int> srBounds, bufBounds, cpuBounds, dockBounds;

    struct Cell { const char* id; int width; juce::Rectangle<int>* bounds; };
    struct Run  { bool alone = false; std::vector<Cell> cells; juce::Rectangle<int> bounds; };   // readouts in one panel
    std::vector<Run> leftRuns, rightRuns;
    std::array<Cell, 10> cells()
    {
        return { { { "sampleRate", kSrW, &srBounds }, { "buffer", kBufW, &bufBounds }, { "cpu", kCpuW, &cpuBounds },
                   { "recordTime", kRecW, &recordTimeBounds }, { "channel", kChannelW, &channelBounds }, { "chord", kChordW, &chordBounds }, { "key", kKeyW, &keyBounds },
                   { "tempo", kTempoW, &tempoBounds }, { "timeSig", kSigW, &timeSigBounds }, { "master", kMasterW, &masterBounds } } };
    }
    bool showSecondary = true, showRecordTime = true, showKey = true, showChord = true, showMaster = true, showChannel = true;
    bool draggingMaster = false;
    TimeFormat primaryFormat = TimeFormat::bars, secondaryFormat = TimeFormat::seconds;
    double recordTimeSecs = -1.0;
    juce::uint32 lastRecordTimeCheckMs = 0;
    juce::Label tempoLabel, timeSigLabel;
    Accessibility::ProxyPool proxies { *this };
    Aerion::LiveChord played;

    static TimeFormat toFormat (int v)
    {
        return v == (int) TimeFormat::seconds  ? TimeFormat::seconds
             : v == (int) TimeFormat::samples  ? TimeFormat::samples
             : v == (int) TimeFormat::timecode ? TimeFormat::timecode
                                               : TimeFormat::bars;
    }

    void drawTimeDisplay (juce::Graphics& g, juce::Rectangle<int> b, TimeFormat f, double pos, float fontPt,
                          juce::Colour colour)
    {
        drawValue (g, b, formatTime (f, pos), colour, fontPt);
        drawCaption (g, b, f == TimeFormat::timecode
                              ? "TC " + Aerion::Timecode::rateShortName (audioEngine.getTimecodeSettings().rate)
                              : formatName (f), true);
    }

    void drawMaster (juce::Graphics& g)
    {
        auto* master = audioEngine.getMasterTrack();
        if (master == nullptr)
            return;

        drawDisplayPanel (g, masterBounds, hovered == &masterBounds);
        auto area = masterBounds.reduced (8, 6).toFloat();

        // Level: -60 .. 0 dBFS, green to red along the bar.
        const float peakDb = audioEngine.getTrackPeak (master);
        const float level = juce::jlimit (0.0f, 1.0f, (peakDb + 60.0f) / 60.0f);
        auto meter = area.removeFromTop (5.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRoundedRectangle (meter, 2.5f);
        if (level > 0.0f)
        {
            juce::ColourGradient grad (Theme::meterGreen, meter.getX(), 0.0f, Theme::meterRed, meter.getRight(), 0.0f, false);
            grad.addColour (0.80, Theme::meterGreen);
            grad.addColour (0.92, Theme::meterYellow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (meter.withWidth (juce::jmax (5.0f, meter.getWidth() * level)), 2.5f);
        }

        // Volume: a small fader on the Mixer's travel, up to +6 dB.
        area.removeFromTop (3.0f);
        auto track = area.removeFromTop (9.0f);
        const float db = audioEngine.getTrackVolumeDb (master);
        const float posNorm = AudioEngineManager::getFaderPosFromDb (db) / AudioEngineManager::getFaderPosFromDb (6.0f);
        const auto line = track.withSizeKeepingCentre (track.getWidth(), 2.0f);
        const float capX = line.getX() + juce::jlimit (0.0f, 1.0f, posNorm) * line.getWidth();
        g.setColour (Theme::border.brighter (0.2f));
        g.fillRoundedRectangle (line, 1.0f);
        g.setColour (Theme::accent.withAlpha (0.7f));
        g.fillRoundedRectangle (line.withRight (capX), 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (capX - 5.0f, track.getCentreY() - 4.0f, 10.0f, 10.0f);
        g.setColour (Theme::textMain);
        g.fillEllipse (capX - 4.5f, track.getCentreY() - 4.5f, 9.0f, 9.0f);

        drawCaption (g, masterBounds, "MASTER " + juce::String (db, 1));
    }

    //==========================================================================
    // Hover: which clickable area the pointer is over, for the highlight.
    const juce::Rectangle<int>* hovered = nullptr;

    const juce::Rectangle<int>* hitArea (juce::Point<int> p) const
    {
        for (auto* r : { &rewindBounds, &forwardBounds, &stopBounds, &playBounds, &recBounds, &loopBounds,
                         &primaryBounds, &secondaryBounds, &keyBounds, &chordBounds, &masterBounds, &channelBounds })
            if (r->contains (p))
                return r;
        return nullptr;
    }

    void setHovered (const juce::Rectangle<int>* r)
    {
        if (r == hovered)
            return;

        // The time and key panels span more than their own area; repaint them whole.
        auto areaOf = [this] (const juce::Rectangle<int>* a)
        {
            if (a == &primaryBounds || a == &secondaryBounds)
                return primaryBounds.getUnion (secondaryBounds);
            return *a;
        };

        if (hovered != nullptr) repaint (areaOf (hovered).expanded (3));
        hovered = r;
        if (hovered != nullptr) repaint (areaOf (hovered).expanded (3));
    }

public:
    void mouseMove (const juce::MouseEvent& e) override   { setHovered (hitArea (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override     { setHovered (nullptr); }

private:

    void setMasterFromX (int x)
    {
        auto* master = audioEngine.getMasterTrack();
        if (master == nullptr)
            return;

        const auto line = masterBounds.reduced (8, 0);
        const float norm = juce::jlimit (0.0f, 1.0f, (float) (x - line.getX()) / (float) juce::jmax (1, line.getWidth()));
        const float db = AudioEngineManager::getDbFromFaderPos (norm * AudioEngineManager::getFaderPosFromDb (6.0f));
        audioEngine.setTrackVolumeDb (master, db);
        repaint (masterBounds);
    }

    void showFormatMenu (bool primary)
    {
        const auto current = primary ? primaryFormat : secondaryFormat;
        const juce::String names[] = { "Bars and Beats", "Minutes and Seconds", "Samples",
                                       "Timecode (" + Aerion::Timecode::rateShortName (audioEngine.getTimecodeSettings().rate) + ")" };

        juce::PopupMenu m;
        m.addSectionHeader (primary ? "Main Time Display" : "Second Time Display");
        for (auto f : { TimeFormat::bars, TimeFormat::seconds, TimeFormat::samples, TimeFormat::timecode })
            m.addItem ((int) f + 1, names[(int) f], true, f == current);
        m.addSeparator();
        m.addItem (101, "Go to Timecode...");
        m.addItem (100, "Timecode and Sync...", onShowTimecodeSettings != nullptr);

        juce::Component::SafePointer<Transport> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (primary ? primaryBounds : secondaryBounds)),
                         [safe, primary] (int chosen)
                         {
                             if (chosen <= 0 || safe == nullptr)
                                 return;
                             if (chosen == 101)
                             {
                                 safe->showGoToTimecode();
                                 return;
                             }
                             if (chosen == 100)
                             {
                                 if (safe->onShowTimecodeSettings)
                                     safe->onShowTimecodeSettings();
                                 return;
                             }
                             const auto f = toFormat (chosen - 1);
                             if (primary) safe->setTimeFormats (f, safe->secondaryFormat);
                             else         safe->setTimeFormats (safe->primaryFormat, f);
                         });
    }

    /** Asks for a timecode label and moves the playhead there. A label
        before the project's start time, or not valid at its rate, is
        refused with the reason. */
    void showGoToTimecode (const juce::String& initial = {}, const juce::String& problem = {})
    {
        const auto tc = audioEngine.getTimecodeSettings();
        juce::String message = "Timecode at " + Aerion::Timecode::rateName (tc.rate)
                             + ". The project starts at " + Aerion::Timecode::format (tc.start, tc.rate) + ".";
        if (problem.isNotEmpty())
            message = problem + "\n\n" + message;

        auto* aw = new juce::AlertWindow ("Go to Timecode", message, juce::AlertWindow::NoIcon);
        aw->addTextEditor ("tc", initial.isNotEmpty() ? initial
                                                      : audioEngine.formatTimecode (audioEngine.getTransportPosition()));
        aw->addButton ("Go", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<Transport> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int result)
        {
            std::unique_ptr<juce::AlertWindow> owned (aw);
            if (safe == nullptr || result != 1)
                return;

            const auto text = owned->getTextEditorContents ("tc").trim();
            if (auto seconds = safe->audioEngine.parseTimecode (text))
            {
                safe->audioEngine.setTransportPosition (*seconds);
                safe->repaint();
                return;
            }

            // Ask again, with the reason, once this window has gone.
            juce::MessageManager::callAsync ([safe, text]
            {
                if (safe != nullptr)
                    safe->showGoToTimecode (text, "\"" + text + "\" is not a timecode in this project. "
                                                  "Type hours:minutes:seconds:frames, no earlier than the start time.");
            });
        }), false);
    }

    /** Changes the key at the playhead. */
    void showKeyMenu()
    {
        juce::PopupMenu m;
        const auto keys = audioEngine.getKeyChanges();
        if (keys.size() > 1)
            m.addSectionHeader ("Key at the playhead");
        Aerion::KeyMenu::addTo (m, audioEngine.getKeyAt (audioEngine.getTransportPosition()));

        juce::Component::SafePointer<Transport> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (keyBounds)),
                         [safe, at = audioEngine.getTransportPosition()] (int result)
                         {
                             const auto now = Aerion::KeyMenu::chosen (result);
                             if (! now || safe == nullptr)
                                 return;
                             auto& engine = safe->audioEngine;
                             auto& ts = engine.getEdit().tempoSequence;
                             const auto all = engine.getKeyChanges();
                             const int i = engine.getKeyIndexAt (ts.toBeats (tracktion::TimePosition::fromSeconds (at)).inBeats());
                             auto timeOf = [&] (int k) { return k < (int) all.size() ? ts.toTime (tracktion::BeatPosition::fromBeats (all[(size_t) k].beat)).inSeconds() : 1.0e9; };
                             const double from = timeOf (i), to = timeOf (i + 1);
                             engine.setKeyAtIndex (i, *now);
                             safe->repaint();
                             Aerion::KeyMenu::offerToTransposeChords (*safe, engine, all[(size_t) i].key, *now, from, to);
                         });
    }

    AudioEngineManager::ProjectKey shownKey;
};

//==============================================================================
// Metronome settings: click level, accent, when the click plays, and where it
// plays: with the playback, or on its own output pair (e.g. a headphone mix on
// outputs 3+4 for rehearsing to playback while only the players hear the click).
class MetronomeSettingsPopup : public juce::Component
{
public:
    /** Opens Audio Settings, where more output pairs can be turned on. */
    std::function<void()> onOpenAudioSettings;

    MetronomeSettingsPopup (AudioEngineManager& ae) : audioEngine (ae)
    {
        auto caption = [this] (juce::Label& l, const juce::String& text)
        {
            addAndMakeVisible (l);
            l.setText (text, juce::dontSendNotification);
            l.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold).withExtraKerningFactor (0.08f));
            l.setColour (juce::Label::textColourId, Theme::textMuted);
        };

        caption (levelLabel, "CLICK LEVEL");
        addAndMakeVisible (slider);
        slider.setRange (AudioEngineManager::kMinVolumeDb, AudioEngineManager::kMaxVolumeDb, 0.1);
        slider.setValue (audioEngine.getMetronomeVolumeDb());
        slider.setTextValueSuffix (" dB");
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 20);
        slider.setDoubleClickReturnValue (true, 0.0);
        slider.setTitle ("Click level");
        slider.onValueChange = [this] {
            audioEngine.setMetronomeVolumeDb ((float) slider.getValue());
        };

        addAndMakeVisible (accentToggle);
        accentToggle.setButtonText ("Accent downbeat");
        accentToggle.setToggleState (audioEngine.isMetronomeAccentEnabled(), juce::dontSendNotification);
        accentToggle.setColour (juce::ToggleButton::textColourId, Theme::textMain);
        accentToggle.onClick = [this] {
            audioEngine.setMetronomeAccentEnabled (accentToggle.getToggleState());
        };

        addAndMakeVisible (recordingOnlyToggle);
        recordingOnlyToggle.setButtonText ("Only while recording");
        recordingOnlyToggle.setToggleState (audioEngine.isMetronomeRecordingOnly(), juce::dontSendNotification);
        recordingOnlyToggle.setColour (juce::ToggleButton::textColourId, Theme::textMain);
        recordingOnlyToggle.onClick = [this] {
            audioEngine.setMetronomeRecordingOnly (recordingOnlyToggle.getToggleState());
        };

        caption (outputLabel, "CLICK OUTPUT");
        addAndMakeVisible (outputBox);
        outputBox.setTitle ("Click output");
        outputBox.addItem ("Main output (with playback)", 1);
        choices = audioEngine.getClickOutputChoices();
        for (int i = 0; i < choices.size(); ++i)
            outputBox.addItem (choices[i], i + 2);

        const auto current = audioEngine.getClickOutput();
        if (current.isNotEmpty() && ! choices.contains (current))
        {
            // Chosen before, but turned off now: the click is on the main output until it is back.
            outputBox.addItem (current + " (turned off)", 1000);
            outputBox.setItemEnabled (1000, false);
        }
        outputBox.setSelectedId (current.isEmpty() ? 1 : choices.contains (current) ? choices.indexOf (current) + 2 : 1,
                                 juce::dontSendNotification);
        outputBox.onChange = [this] {
            const int id = outputBox.getSelectedId();
            audioEngine.setClickOutput (id >= 2 && id < 1000 ? choices[id - 2] : juce::String());
        };

        addAndMakeVisible (hint);
        hint.setFont (Theme::uiSize (8.5f));
        hint.setColour (juce::Label::textColourId, Theme::textMuted);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setText (choices.isEmpty()
                        ? "Only the main output is on. To give the click its own outputs (e.g. 3+4 for headphones), turn them on in Audio Settings."
                        : "Pick another output pair to keep the click out of the main mix.",
                      juce::dontSendNotification);

        if (choices.isEmpty())
        {
            addAndMakeVisible (settingsButton);
            settingsButton.setButtonText ("Audio Settings...");
            settingsButton.onClick = [this] {
                auto open = onOpenAudioSettings;
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
                if (open)
                    open();
            };
        }

        setSize (260, choices.isEmpty() ? 266 : 236);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.drawHorizontalLine (dividerY, 10.0f, (float) getWidth() - 10.0f);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (12, 10);
        levelLabel.setBounds (b.removeFromTop (16));
        slider.setBounds (b.removeFromTop (26));
        b.removeFromTop (4);
        accentToggle.setBounds (b.removeFromTop (22));
        recordingOnlyToggle.setBounds (b.removeFromTop (22));

        b.removeFromTop (6);
        dividerY = b.getY();
        b.removeFromTop (8);

        outputLabel.setBounds (b.removeFromTop (16));
        outputBox.setBounds (b.removeFromTop (24));
        b.removeFromTop (4);
        hint.setBounds (b.removeFromTop (choices.isEmpty() ? 44 : 30));

        if (choices.isEmpty())
            settingsButton.setBounds (b.removeFromTop (24).removeFromLeft (130));
    }

private:
    AudioEngineManager& audioEngine;
    juce::StringArray  choices;
    juce::Label        levelLabel, outputLabel, hint;
    juce::Slider       slider;
    juce::ToggleButton accentToggle, recordingOnlyToggle;
    juce::ComboBox     outputBox;
    juce::TextButton   settingsButton;
    int dividerY = 0;
};
