#pragma once

// Bottom transport bar and the metronome settings popup.

#include "ViewShared.h"

//==============================================================================
// Bottom transport bar. Left to right: audio status (sample rate, buffer, CPU)
// and recording time left; the transport buttons with the main and second
// time displays; then key, tempo, time signature and the master level.
// Narrow windows drop the second display, recording time, key and master.
class Transport : public juce::Component,
                  public juce::ValueTree::Listener
{
public:
    enum class TimeFormat { bars = 0, seconds, samples };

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
            l.setFont (Theme::uiSize (13.0f).withStyle (juce::Font::bold));
            l.setJustificationType (juce::Justification::centred);
            l.setColour (juce::Label::textColourId, Theme::accent);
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
        }
        return {};
    }

    /** `seconds` in format `f`: "12.3.2.040" (bar.beat.16th.tick at 960 PPQ),
        "1:05.250" (or "1:02:05.250") or the sample count. */
    juce::String formatTime (TimeFormat f, double seconds)
    {
        seconds = juce::jmax (0.0, seconds);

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

    juce::Rectangle<int> getMasterBounds() const noexcept   { return masterBounds; }

    /** Repaints only the master level (the meter tick during playback). */
    void repaintMasterMeter()
    {
        if (showMaster)
            repaint (masterBounds);
    }

    void resized() override
    {
        const int W = getWidth();
        const int panelH = 36;
        const int panelY = (getHeight() - panelH) / 2;

        // Optional readouts are dropped, least useful first, until the centre fits.
        const int buttonsW = 6 * kBtnS + 5 * kBtnGap;
        auto centreWidth = [&] { return buttonsW + 12 + kPrimaryW + (showSecondary ? 8 + kSecondaryW : 0); };
        auto leftEdge    = [&] { return showRecordTime ? 298 : 198; };
        auto rightWidth  = [&] { return 8 + 72 + 8 + 94 + 8 + (showKey ? 64 + 8 : 0) + (showMaster ? kMasterW + 8 : 0); };

        showSecondary = showRecordTime = showKey = showMaster = true;
        bool* dropOrder[] = { &showSecondary, &showRecordTime, &showKey, &showMaster };
        for (auto* flag : dropOrder)
        {
            if (W - rightWidth() - leftEdge() - 16 >= centreWidth())
                break;
            *flag = false;
        }

        // Right group, from the right edge.
        int x = W - 8;
        auto takeRight = [&] (int w) { x -= w; juce::Rectangle<int> r (x, panelY, w, panelH); x -= 8; return r; };

        masterBounds  = showMaster ? takeRight (kMasterW) : juce::Rectangle<int>();
        timeSigBounds = takeRight (72);
        timeSigLabel.setBounds (timeSigBounds.reduced (4, 8));
        tempoBounds   = takeRight (94);
        tempoLabel.setBounds (tempoBounds.reduced (4, 8));
        keyBounds     = showKey ? takeRight (64) : juce::Rectangle<int>();
        rightDividerX = x + 4;

        recordTimeBounds = showRecordTime ? juce::Rectangle<int> (198, panelY, 84, panelH) : juce::Rectangle<int>();

        // Centre group: buttons, then the time displays, centred between the sides.
        const int left = leftEdge();
        const int right = rightDividerX - 4;
        int cx = juce::jmax (left + 8, left + (right - left - centreWidth()) / 2);
        const int cy = (getHeight() - kBtnS) / 2;

        for (auto* b : { &rewindBounds, &forwardBounds, &stopBounds, &playBounds, &recBounds, &loopBounds })
        {
            *b = { cx, cy, kBtnS, kBtnS };
            cx += kBtnS + kBtnGap;
        }

        cx += 12 - kBtnGap;
        primaryBounds = { cx, panelY, kPrimaryW, panelH };
        cx += kPrimaryW + 8;
        secondaryBounds = showSecondary ? juce::Rectangle<int> (cx, panelY, kSecondaryW, panelH) : juce::Rectangle<int>();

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
        if (showKey)
            controls.push_back (button ("key", "Project key", keyBounds));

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

        double pos = audioEngine.getTransportPosition();
        const int H = getHeight();
        const int panelH = 36;
        const int panelY = (H - panelH) / 2;

        // -- Left: SR / Buffer / CPU --------------------------------------------
        {
            auto bi = audioEngine.getBufferInfo();
            juce::String srStr  = juce::String (bi.sampleRate / 1000.0, 1) + " kHz";
            juce::String bufStr = juce::String::formatted ("%d@%.1fms", bi.blockSize, bi.oneBlockMs);
            float cpu = juce::jlimit (0.0f, 1.0f, bi.cpuUsage);
            juce::Colour cpuCol = cpu > 0.85f ? Theme::meterRed
                                : cpu > 0.60f ? Theme::meterYellow
                                              : Theme::accent;

            g.setColour (Theme::textMuted.withAlpha (0.45f));
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText ("SR",  10, panelY + 2,  26, 12, juce::Justification::right);
            g.drawText ("BUF", 10, panelY + 18, 26, 12, juce::Justification::right);
            g.setColour (Theme::accent.withAlpha (0.9f));
            g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
            g.drawText (srStr,  40, panelY,      88, 17, juce::Justification::centredLeft);
            g.drawText (bufStr, 40, panelY + 17, 88, 17, juce::Justification::centredLeft);
            g.setColour (Theme::surface.withAlpha (0.7f));
            g.fillRoundedRectangle (130.0f, (float)(panelY + 5), 50.0f, 5.0f, 2.0f);
            g.setColour (cpuCol.withAlpha (0.85f));
            g.fillRoundedRectangle (130.0f, (float)(panelY + 5), 50.0f * cpu, 5.0f, 2.0f);
            g.setColour (Theme::textMuted.withAlpha (0.35f));
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText ("CPU", 130, panelY + 14, 50, 10, juce::Justification::centred);
        }

        drawSectionDivider (g, 190, panelY - 4, panelH + 8);

        // -- Recording time left ----------------------------------------------
        if (showRecordTime)
        {
            const auto nowMs = juce::Time::getMillisecondCounter();
            if (lastRecordTimeCheckMs == 0 || nowMs - lastRecordTimeCheckMs > 2000)
            {
                recordTimeSecs = audioEngine.getRecordTimeRemainingSeconds();
                lastRecordTimeCheckMs = nowMs;
            }

            const bool low = recordTimeSecs >= 0.0 && recordTimeSecs < 600.0;
            g.setColour (low ? Theme::meterRed : Theme::accent.withAlpha (0.9f));
            g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
            g.drawText (formatRecordTime (recordTimeSecs), recordTimeBounds.withHeight (22), juce::Justification::centred);
            drawCaption (g, recordTimeBounds, "RECORD LEFT");

            drawSectionDivider (g, 290, panelY - 4, panelH + 8);
        }

        // -- Center: Transport buttons (laid out in resized) --------------------
        drawBtn (g, rewindBounds.toFloat(),  Glyph::rewind);
        drawBtn (g, forwardBounds.toFloat(), Glyph::forward);
        drawBtn (g, stopBounds.toFloat(),    Glyph::stop);
        drawBtn (g, playBounds.toFloat(),    Glyph::play,   audioEngine.isPlaying());
        drawBtn (g, recBounds.toFloat(),     Glyph::record, audioEngine.isRecording());
        drawBtn (g, loopBounds.toFloat(),    Glyph::loop,   audioEngine.getEdit().getTransport().looping);

        // -- Time displays ------------------------------------------------------
        drawTimeDisplay (g, primaryBounds, primaryFormat, pos, 17.0f);
        if (showSecondary)
            drawTimeDisplay (g, secondaryBounds, secondaryFormat, pos, 12.0f);

        drawSectionDivider (g, rightDividerX, panelY - 4, panelH + 8);

        // -- Key ----------------------------------------------------------------
        if (showKey)
        {
            drawDisplayPanel (g, keyBounds);
            g.setColour (Theme::accent);
            g.setFont (Theme::uiSize (13.0f).withStyle (juce::Font::bold));
            g.drawText (AudioEngineManager::getKeyName (audioEngine.getProjectKey()),
                        keyBounds.withTrimmedBottom (10), juce::Justification::centred);
            drawCaption (g, keyBounds, "KEY");
        }

        // -- Tempo display ------------------------------------------------------
        drawDisplayPanel (g, tempoBounds);
        if (! tempoLabel.isBeingEdited())
            tempoLabel.setText (juce::String::formatted ("%.2f", audioEngine.getTempoAtPosition (pos)),
                                juce::dontSendNotification);
        drawCaption (g, tempoBounds, "TEMPO");

        // -- Time Sig display ---------------------------------------------------
        drawDisplayPanel (g, timeSigBounds);
        if (! timeSigLabel.isBeingEdited())
            timeSigLabel.setText (audioEngine.getTimeSigAtPosition (pos), juce::dontSendNotification);
        drawCaption (g, timeSigBounds, "TIME SIG");

        // -- Master level and volume -------------------------------------------
        if (showMaster)
            drawMaster (g);
    }

    std::unique_ptr<juce::Drawable> icons[6];  // indexed by Glyph enum: play, stop, record, rewind, forward, loop

    enum class Glyph { play, stop, record, rewind, forward, loop };

    void drawBtn (juce::Graphics& g, juce::Rectangle<float> b, Glyph k, bool active = false)
    {
        auto bc = b.reduced (2.0f);
        juce::Colour col = (k == Glyph::record) ? Theme::recordRed : Theme::active;

        g.setColour (active ? col.withAlpha (0.18f) : juce::Colour (0xff0c1018));
        g.fillRoundedRectangle (bc, 4.0f);
        g.setColour (active ? col.withAlpha (0.55f) : Theme::border.withAlpha (0.45f));
        g.drawRoundedRectangle (bc, 4.0f, 1.0f);

        if (auto* icon = icons[(int) k].get())
        {
            Icons::draw (g, *icon, bc.reduced (4.0f), active ? col : Theme::textMuted.withAlpha (0.85f));
            return;
        }

        float cx = bc.getCentreX(), cy = bc.getCentreY();
        g.setColour (active ? col : Theme::textMuted.withAlpha (0.75f));

        switch (k)
        {
            case Glyph::play: {
                juce::Path p;
                p.addTriangle (cx - 5.0f, cy - 7.0f, cx - 5.0f, cy + 7.0f, cx + 7.0f, cy);
                g.fillPath (p);
            } break;
            case Glyph::stop:
                g.fillRoundedRectangle (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f, 1.5f);
                break;
            case Glyph::record:
                g.setColour (active ? Theme::recordRed : Theme::recordRed.withAlpha (0.65f));
                g.fillEllipse (cx - 6.5f, cy - 6.5f, 13.0f, 13.0f);
                if (active) {
                    g.setColour (Theme::recordRed.withAlpha (0.18f));
                    g.fillEllipse (cx - 9.5f, cy - 9.5f, 19.0f, 19.0f);
                }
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

    static void drawDisplayPanel (juce::Graphics& g, juce::Rectangle<int> b)
    {
        g.setColour (juce::Colour (0xff050709));
        g.fillRoundedRectangle (b.toFloat(), 3.0f);
        g.setColour (Theme::border.withAlpha (0.7f));
        g.drawRoundedRectangle (b.toFloat(), 3.0f, 1.0f);
    }

    static void drawCaption (juce::Graphics& g, juce::Rectangle<int> b, const juce::String& text)
    {
        g.setColour (Theme::textMuted.withAlpha (0.45f));
        g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
        g.drawText (text, b.getX(), b.getBottom() - 11, b.getWidth(), 11, juce::Justification::centred);
    }

    static void drawSectionDivider (juce::Graphics& g, int x, int y, int h)
    {
        g.setColour (Theme::border.withAlpha (0.4f));
        g.drawLine ((float)x, (float)(y + 4), (float)x, (float)(y + h - 4), 1.0f);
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
        else if (showKey && keyBounds.contains (p))
            showKeyMenu();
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
    static constexpr int kBtnS = 34, kBtnGap = 8;
    static constexpr int kPrimaryW = 176, kSecondaryW = 128, kMasterW = 96;
    static constexpr const char* kPrimaryFormatKey   = "transportPrimaryTimeFormat";
    static constexpr const char* kSecondaryFormatKey = "transportSecondaryTimeFormat";

    AudioEngineManager& audioEngine;
    ProjectData& projectData;
    juce::Rectangle<int> playBounds, stopBounds, recBounds, rewindBounds, forwardBounds, loopBounds, tempoBounds, timeSigBounds;
    juce::Rectangle<int> primaryBounds, secondaryBounds, recordTimeBounds, keyBounds, masterBounds;
    int rightDividerX = 0;
    bool showSecondary = true, showRecordTime = true, showKey = true, showMaster = true;
    bool draggingMaster = false;
    TimeFormat primaryFormat = TimeFormat::bars, secondaryFormat = TimeFormat::seconds;
    double recordTimeSecs = -1.0;
    juce::uint32 lastRecordTimeCheckMs = 0;
    juce::Label tempoLabel, timeSigLabel;
    Accessibility::ProxyPool proxies { *this };

    static TimeFormat toFormat (int v)
    {
        return v == (int) TimeFormat::seconds ? TimeFormat::seconds
             : v == (int) TimeFormat::samples ? TimeFormat::samples
                                              : TimeFormat::bars;
    }

    void drawTimeDisplay (juce::Graphics& g, juce::Rectangle<int> b, TimeFormat f, double pos, float fontPt)
    {
        drawDisplayPanel (g, b);
        g.setColour (Theme::accent);
        g.setFont (Theme::uiSize (fontPt).withStyle (juce::Font::bold));
        g.drawFittedText (formatTime (f, pos), b.withTrimmedBottom (10).reduced (6, 0), juce::Justification::centred, 1, 0.8f);
        drawCaption (g, b, formatName (f));
    }

    void drawMaster (juce::Graphics& g)
    {
        auto* master = audioEngine.getMasterTrack();
        if (master == nullptr)
            return;

        drawDisplayPanel (g, masterBounds);
        auto area = masterBounds.reduced (6, 5).toFloat();

        // Level: -60 .. 0 dBFS.
        const float peakDb = audioEngine.getTrackPeak (master);
        const float level = juce::jlimit (0.0f, 1.0f, (peakDb + 60.0f) / 60.0f);
        auto meter = area.removeFromTop (5.0f);
        g.setColour (Theme::surface);
        g.fillRoundedRectangle (meter, 2.0f);
        g.setColour (peakDb > -0.5f ? Theme::meterRed : peakDb > -6.0f ? Theme::meterYellow : Theme::active);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * level), 2.0f);

        // Volume: a small fader on the Mixer's travel, up to +6 dB.
        area.removeFromTop (4.0f);
        auto track = area.removeFromTop (8.0f);
        const float db = audioEngine.getTrackVolumeDb (master);
        const float posNorm = AudioEngineManager::getFaderPosFromDb (db) / AudioEngineManager::getFaderPosFromDb (6.0f);
        const auto line = track.withSizeKeepingCentre (track.getWidth(), 2.0f);
        g.setColour (Theme::border.brighter (0.2f));
        g.fillRoundedRectangle (line, 1.0f);
        const float capX = line.getX() + juce::jlimit (0.0f, 1.0f, posNorm) * line.getWidth();
        g.setColour (Theme::textMain);
        g.fillEllipse (capX - 4.0f, track.getCentreY() - 4.0f, 8.0f, 8.0f);

        drawCaption (g, masterBounds, "MASTER " + juce::String (db, 1));
    }

    void setMasterFromX (int x)
    {
        auto* master = audioEngine.getMasterTrack();
        if (master == nullptr)
            return;

        const auto line = masterBounds.reduced (6, 0);
        const float norm = juce::jlimit (0.0f, 1.0f, (float) (x - line.getX()) / (float) juce::jmax (1, line.getWidth()));
        const float db = AudioEngineManager::getDbFromFaderPos (norm * AudioEngineManager::getFaderPosFromDb (6.0f));
        audioEngine.setTrackVolumeDb (master, db);
        repaint (masterBounds);
    }

    void showFormatMenu (bool primary)
    {
        const auto current = primary ? primaryFormat : secondaryFormat;
        const juce::String names[] = { "Bars and Beats", "Minutes and Seconds", "Samples" };

        juce::PopupMenu m;
        m.addSectionHeader (primary ? "Main Time Display" : "Second Time Display");
        for (auto f : { TimeFormat::bars, TimeFormat::seconds, TimeFormat::samples })
            m.addItem ((int) f + 1, names[(int) f], true, f == current);

        juce::Component::SafePointer<Transport> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (primary ? primaryBounds : secondaryBounds)),
                         [safe, primary] (int chosen)
                         {
                             if (chosen <= 0 || safe == nullptr)
                                 return;
                             const auto f = toFormat (chosen - 1);
                             if (primary) safe->setTimeFormats (f, safe->secondaryFormat);
                             else         safe->setTimeFormats (safe->primaryFormat, f);
                         });
    }

    void showKeyMenu()
    {
        const auto current = audioEngine.getProjectKey();
        juce::PopupMenu major, minor;
        for (int root = 0; root < 12; ++root)
        {
            const auto note = AudioEngineManager::getKeyName ({ root, false });
            major.addItem (1 + root,  note + " major", true, ! current.minor && current.root == root);
            minor.addItem (13 + root, note + " minor", true, current.minor && current.root == root);
        }

        juce::PopupMenu m;
        m.addSubMenu ("Major", major);
        m.addSubMenu ("Minor", minor);

        juce::Component::SafePointer<Transport> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (keyBounds)),
                         [safe] (int chosen)
                         {
                             if (chosen <= 0 || safe == nullptr)
                                 return;
                             safe->audioEngine.setProjectKey ({ (chosen - 1) % 12, chosen > 12 });
                             safe->repaint();
                         });
    }
};

//==============================================================================
// Small popup for metronome volume settings.
class MetronomeSettingsPopup : public juce::Component
{
public:
    MetronomeSettingsPopup (AudioEngineManager& ae) : audioEngine (ae)
    {
        addAndMakeVisible (slider);
        slider.setRange (AudioEngineManager::kMinVolumeDb, AudioEngineManager::kMaxVolumeDb, 0.1);
        slider.setValue (audioEngine.getMetronomeVolumeDb());
        slider.setTextValueSuffix (" dB");
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 20);
        slider.onValueChange = [this] {
            audioEngine.setMetronomeVolumeDb ((float) slider.getValue());
        };

        addAndMakeVisible (label);
        label.setText ("CLICK LEVEL", juce::dontSendNotification);
        label.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        label.setColour (juce::Label::textColourId, Theme::textMuted);

        addAndMakeVisible (accentToggle);
        accentToggle.setButtonText ("Accent downbeat");
        accentToggle.setToggleState (audioEngine.isMetronomeAccentEnabled(), juce::dontSendNotification);
        accentToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted);
        accentToggle.onStateChange = [this] {
            audioEngine.setMetronomeAccentEnabled (accentToggle.getToggleState());
        };

        setSize (210, 98);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (10);
        label.setBounds (b.removeFromTop (20));
        b.removeFromTop (4);
        slider.setBounds (b.removeFromTop (28));
        b.removeFromTop (6);
        accentToggle.setBounds (b.removeFromTop (22));
    }

private:
    AudioEngineManager& audioEngine;
    juce::Slider       slider;
    juce::Label        label;
    juce::ToggleButton accentToggle;
};
