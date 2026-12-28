#pragma once

// The Pitch + Timing Editor: the notes of an audio clip, drawn over how loud it
// is, to move, stretch and correct. The sound is AI/PitchTracker and AI/ClipPitch;
// this only shows the notes and changes them. Shown where the Piano Roll is, or in
// a window of its own.

#include "ViewShared.h"
#include "../AI/ClipPitch.h"
#include "../AI/ClipToMidi.h"
#include "../AI/AudioAnalysis.h"
#include "../UI/PanelWindow.h"
#include "../UI/CachedLayer.h"

class PitchEditor final : public juce::Component,
                          private juce::ScrollBar::Listener,
                          private juce::ValueTree::Listener,
                          private juce::AsyncUpdater,
                          private AudioEngineManager::Listener
{
public:
    using Notes = Aerion::AI::PitchNotes;
    using Edits = Aerion::AI::ClipPitch;
    enum Target { semitones = 1, key, chords };

    PitchEditor (tracktion::WaveAudioClip& c, AudioEngineManager& ae, Edits& p)
        : keepAlive (&c), clip (c), state (c.state), engine (ae), pitch (p)
    {
        setTitle ("Pitch Editor");
        setOpaque (true);
        setWantsKeyboardFocus (true);
        auto* layer = new CachedLayer (*this);
        layer->setUnderlay ([] { return Theme::bgBase; });
        layer->paintOverlay = [this] (juce::Graphics& g) { paintPlayhead (g); };
        setCachedComponentImage (layer);

        auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> click)
        {
            b.setColour (juce::TextButton::buttonColourId, Theme::surface);
            b.setTooltip (tip);
            b.setWantsKeyboardFocus (false);
            b.onClick = std::move (click);
            addAndMakeVisible (b);
        };
        button (onBtn, "Plays the clip with these edits, or as it was recorded", [this]
        {
            if (! canEdit()) return;
            Aerion::UndoStep::begin (engine.getUndoManager(), "Pitch Edits On / Off");
            Edits::setOn (clip, ! Edits::isOn (clip), &engine.getUndoManager());
            pitch.update();
        });
        button (correctBtn, "Pulls the chosen notes, or all, to a scale or the chords", [this] { showCorrectPitch(); });
        button (snapBtn, "Where a note lands when you drag it up or down. Hold Alt to move freely", [this] { showSnapMenu(); });
        button (detachBtn, "Opens the editor in a window of its own, or puts it back", [this] { if (onDetachRequested) onDetachRequested(); });
        onBtn.setButtonText ("EDITS");
        correctBtn.setButtonText ("CORRECT PITCH...");
        detachBtn.setButtonText ("DETACH");

        struct Setup { Value* v; const char* name; double low, high, step, normal; const char* unit; const char* tip; };
        for (auto& s : { Setup { &drift,   "Drift",   0.0, 100.0, 1.0, 0.0,   " %",  "How much slow wandering is taken out of a note" },
                         Setup { &vibrato, "Vibrato", 0.0, 200.0, 1.0, 100.0, " %",  "0 % is a straight note, 100 % as recorded" },
                         Setup { &glide,   "Glide",   0.0, 300.0, 1.0, 30.0,  " ms", "How long a note takes to reach the next one, when they touch" },
                         Setup { &gain,    "Gain",  -24.0, 12.0,  0.1, 0.0,   " dB", "Louder or softer" } })
        {
            auto& sl = s.v->slider;
            sl.setSliderStyle (juce::Slider::LinearBar);
            sl.setRange (s.low, s.high, s.step);
            sl.setDoubleClickReturnValue (true, s.normal);
            sl.setTextValueSuffix (s.unit);
            sl.setColour (juce::Slider::trackColourId, Theme::active.withAlpha (0.35f));
            sl.setColour (juce::Slider::textBoxTextColourId, Theme::textMain);
            sl.setTooltip (s.tip);
            sl.setTitle (s.name);
            sl.onDragStart = [this] { sliding = true; before = notes; };
            sl.onDragEnd   = [this] { sliding = false; commit ("Change Pitch Notes"); };
            sl.onValueChange = [this, v = s.v] { valueFrom (*v); };
            s.v->label.setText (s.name, juce::dontSendNotification);
            s.v->label.setFont (Theme::uiSize (10.0f));
            s.v->label.setColour (juce::Label::textColourId, Theme::textMuted);
            addAndMakeVisible (sl);
            addAndMakeVisible (s.v->label);
        }

        scroll.setAutoHide (false);
        scroll.addListener (this);
        addAndMakeVisible (scroll);

        if (auto* s = engine.getUserSettings()) snap = juce::jlimit (0, 2, s->getIntValue ("pitchEditor.snap", 1));
        updateSnapText();
        state.addListener (this);
        engine.addListener (this);
        reload();
        startAnalysis();
    }

    ~PitchEditor() override
    {
        if (correctBox != nullptr) correctBox->dismiss();
        engine.removeListener (this);
        state.removeListener (this);
    }

    tracktion::WaveAudioClip& getClip() const noexcept   { return clip; }
    std::function<void()> onDetachRequested;
    void showsDockButton()   { detachBtn.setButtonText ("DOCK"); }
    const Notes& getNotes() const noexcept               { return notes; }
    juce::Rectangle<float> getNoteBounds (int i) const   { return boundsOf (notes[(size_t) i]); }
    bool isReady() const noexcept                        { return curve != nullptr; }

    /** Every display frame. */
    void updatePlayhead (double seconds, bool)
    {
        const double at = seconds - timing.clipStart;
        const int x = at >= 0.0 && at < timing.clipLength ? juce::roundToInt (xOf (at)) : -10;
        if (const bool busy = pitch.isUpdating (clip); busy != shownBusy)
        {
            shownBusy = busy;
            repaint (0, 0, getWidth(), kToolbarH);
        }
        if (x == playheadX) return;
        auto* layer = dynamic_cast<CachedLayer*> (getCachedComponentImage());
        for (int old : { playheadX, x })
            if (layer != nullptr) layer->repaintOverlay ({ old - 1, kToolbarH, 4, getHeight() - kToolbarH });
        playheadX = x;
    }

    //== what the menus and tests use ==========================================
    void selectAll()
    {
        selected.clear();
        for (int i = 0; i < (int) notes.size(); ++i) selected.insert (i);
        selectionChanged();
    }

    /** Pulls the chosen notes, or all, to the target. */
    void correctPitch (float strength, float speed, Target target)
    {
        if (! canEdit() || notes.empty()) return;
        Aerion::AI::PitchTracker::correct (notes, chosen(), strength, speed, [&] (double p, double fileSeconds)
        {
            return nearest (p, fileSeconds, target);
        });
        commit ("Correct Pitch");
        selectionChanged();
    }

    void showCorrectPitch()
    {
        if (! isReady()) { correctWhenReady = true; return; }
        if (correctBox != nullptr || ! canEdit() || notes.empty()) return;
        auto panel = std::make_unique<CorrectPanel> (*this);
        correctBox = &juce::CallOutBox::launchAsynchronously (std::move (panel), correctBtn.getScreenBounds(), nullptr);
    }

    //== drawing ===============================================================
    void paint (juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("PitchEditor::paint");
        g.fillAll (Theme::bgBase);
        const auto area = grid();
        const auto colour = trackColour();

        // Rows, one per semitone, and what the clip's key allows.
        const auto keyNow = engine.getKeyAt (timing.clipStart + viewStart);
        for (int n = (int) std::floor (pitchAt ((float) area.getBottom())); n <= (int) std::ceil (pitchAt ((float) area.getY())); ++n)
        {
            const auto row = juce::Rectangle<float> ((float) area.getX(), yOf (n + 0.5f), (float) area.getWidth(), rowH);
            const bool black = juce::MidiMessage::isMidiNoteBlack (n);
            g.setColour (black ? Theme::bgBase.darker (0.18f) : Theme::bgPanel.withAlpha (0.35f));
            g.fillRect (row.withTrimmedBottom (1.0f).getIntersection (area.toFloat()));
            if (snap == 2 && keyNow.contains (n))
            {
                g.setColour (Theme::active.withAlpha (0.07f));
                g.fillRect (row.withTrimmedBottom (1.0f).getIntersection (area.toFloat()));
            }
        }

        {
            juce::Graphics::ScopedSaveState clipTo (g);
            g.reduceClipRegion (area);
            drawBeats (g, area);
            if (curve != nullptr)
            {
                drawLevel (g, area);
                for (int i = 0; i < (int) notes.size(); ++i) drawNote (g, area, i, colour);
            }
            if (marquee)
            {
                g.setColour (Theme::active.withAlpha (0.12f)); g.fillRect (*marquee);
                g.setColour (Theme::active.withAlpha (0.7f));  g.drawRect (*marquee);
            }
        }
        drawNames (g);

        // Toolbar, ruler and the strip with the values.
        g.setColour (Theme::bgPanel.darker (0.05f));
        g.fillRect (0, 0, getWidth(), kToolbarH);
        g.fillRect (0, getHeight() - kValuesH, getWidth(), kValuesH);
        g.setColour (Theme::border.withAlpha (0.4f));
        g.drawHorizontalLine (kToolbarH, 0.0f, (float) getWidth());
        g.drawHorizontalLine (getHeight() - kValuesH, 0.0f, (float) getWidth());

        const auto status = statusText();
        g.setFont (Theme::uiSize (10.0f));
        g.setColour (shownBusy ? Theme::active : Theme::textMuted);
        const int left = snapBtn.getRight() + 10;
        g.drawText (status, left, 0, juce::jmax (0, (detachBtn.isVisible() ? detachBtn.getX() : getWidth()) - left - 8), kToolbarH,
                    juce::Justification::centredLeft);

        if (message.isNotEmpty())
        {
            auto box = area.reduced (24, 12);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (12.0f));
            g.drawFittedText (message, box, notes.empty() ? juce::Justification::centred : juce::Justification::centredTop, 4);
        }
    }

    void resized() override
    {
        auto bar = getLocalBounds().removeFromTop (kToolbarH).reduced (4);
        detachBtn.setVisible (onDetachRequested != nullptr);
        if (detachBtn.isVisible()) detachBtn.setBounds (bar.removeFromRight (64));
        bar.removeFromLeft (kKeyW);
        onBtn.setBounds (bar.removeFromLeft (56));         bar.removeFromLeft (6);
        correctBtn.setBounds (bar.removeFromLeft (118));   bar.removeFromLeft (6);
        snapBtn.setBounds (bar.removeFromLeft (112));

        auto values = getLocalBounds().removeFromBottom (kValuesH).reduced (8, 6);
        const int each = juce::jmin (210, values.getWidth() / 4);
        for (auto* v : { &drift, &vibrato, &glide, &gain })
        {
            auto cell = values.removeFromLeft (each).withTrimmedRight (10);
            v->label.setBounds (cell.removeFromLeft (52));
            v->slider.setBounds (cell);
        }
        scroll.setBounds (kKeyW, getHeight() - kValuesH - kScrollH, getWidth() - kKeyW, kScrollH);
        if (! placed && getWidth() > 200 && isReady()) showAll();
        updateScroll();
    }

    //== mouse and keys ========================================================
    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto h = hitTest (e.getPosition());
        setMouseCursor (h.note < 0 ? juce::MouseCursor::NormalCursor
                      : e.mods.isAltDown() ? juce::MouseCursor::IBeamCursor
                      : h.edge != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        drag = Drag::none;
        if (curve == nullptr || ! grid().contains (e.getPosition())) return;
        const auto h = hitTest (e.getPosition());

        if (h.note >= 0 && selected.count (h.note) == 0)
        {
            if (! e.mods.isShiftDown() && ! e.mods.isCommandDown()) selected.clear();
            selected.insert (h.note);
            selectionChanged();
        }
        else if (h.note >= 0 && (e.mods.isShiftDown() || e.mods.isCommandDown()) && ! e.mods.isPopupMenu())
        {
            selected.erase (h.note);
            selectionChanged();
            return;
        }

        if (e.mods.isPopupMenu()) { showMenu (h.note, fileAt (clipAt ((float) e.x))); return; }
        if (h.note < 0)
        {
            if (! e.mods.isShiftDown()) { selected.clear(); selectionChanged(); }
            before = notes; selectedBefore = selected;
            drag = Drag::marquee;
            return;
        }
        if (! canEdit()) return;
        if (e.mods.isAltDown() && e.getNumberOfClicks() == 1) { splitAt (h.note, fileAt (clipAt ((float) e.x))); return; }
        before = notes;
        dragNote = h.note;
        dragEdge = h.edge;
        drag = h.edge != 0 ? Drag::edge : Drag::undecided;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag == Drag::none) return;
        if (drag == Drag::marquee)
        {
            marquee = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition());
            selected = selectedBefore;
            for (int i = 0; i < (int) notes.size(); ++i)
                if (boundsOf (notes[(size_t) i]).toNearestInt().intersects (*marquee)) selected.insert (i);
            selectionChanged();
            return;
        }
        if (drag == Drag::undecided)
        {
            if (e.getDistanceFromDragStart() < 4) return;
            // Up and down or left and right, never a bit of both by accident.
            drag = std::abs (e.getDistanceFromDragStartX()) > std::abs (e.getDistanceFromDragStartY()) ? Drag::time : Drag::pitch;
        }
        namespace PT = Aerion::AI::PitchTracker;
        notes = before;
        const auto& held = before[(size_t) dragNote];
        if (drag == Drag::pitch)
        {
            float d = -(float) e.getDistanceFromDragStartY() / rowH;
            if (snap != 0 && ! e.mods.isAltDown())
            {
                const auto fileTime = (held.newStart + held.newEnd) / 2.0;
                const double to = nearest (held.pitch() + d, fileTime, snap == 2 ? key : semitones);
                // Not far enough for another row: it stays exactly where it was.
                d = std::abs (d) < 0.35f ? 0.0f : (float) to - held.pitch();
            }
            for (int i : selected) notes[(size_t) i].shift = juce::jlimit (-36.0f, 36.0f, notes[(size_t) i].shift + d);
        }
        else
        {
            const double d = fileAt (clipAt ((float) e.x)) - fileAt (clipAt ((float) e.getMouseDownX()));
            if (drag == Drag::time) PT::moveInTime (notes, chosen(), d, curve->length);
            else PT::moveEdge (notes, dragNote, dragEdge < 0, (dragEdge < 0 ? held.newStart : held.newEnd) + d, curve->length);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        const auto was = std::exchange (drag, Drag::none);
        if (marquee) { marquee.reset(); repaint(); }
        if (was == Drag::pitch)     commit ("Move Notes in Pitch");
        else if (was == Drag::time) commit ("Move Notes in Time");
        else if (was == Drag::edge) commit ("Change Note Length");
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto h = hitTest (e.getPosition());
        if (h.note < 0 || ! canEdit() || e.mods.isAltDown()) return;
        auto& n = notes[(size_t) h.note];
        n.shift = (float) nearest (n.centre, (n.newStart + n.newEnd) / 2.0, snap == 2 ? key : semitones) - n.centre;
        drag = Drag::none;
        commit ("Tune Note");
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float d = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
        if (e.mods.isCommandDown())
        {
            const double at = clipAt ((float) e.x);
            perSecond = juce::jlimit (minPerSecond(), 1200.0, perSecond * std::pow (2.0, d * 1.5));
            viewStart = at - (e.x - kKeyW) / perSecond;
        }
        else if (e.mods.isAltDown())
        {
            const float at = pitchAt ((float) e.y);
            rowH = juce::jlimit (5.0f, 40.0f, rowH * std::pow (2.0f, d));
            topPitch = at + (float) (e.y - grid().getY()) / rowH;
        }
        else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
            viewStart -= d * 400.0 / perSecond;
        else
            topPitch += d * 120.0f / rowH;
        topPitch = juce::jlimit (12.0f, 132.0f, topPitch);
        updateScroll();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto code = k.getKeyCode();
        const auto mods = k.getModifiers();
        if (code == 'A' && mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown()) { selectAll(); return true; }
        if (selected.empty() || mods.isCommandDown() || mods.isAltDown()) return false;
        if (code == juce::KeyPress::escapeKey) { selected.clear(); selectionChanged(); return true; }

        const bool up = code == juce::KeyPress::upKey, down = code == juce::KeyPress::downKey;
        const bool left = code == juce::KeyPress::leftKey, right = code == juce::KeyPress::rightKey;
        const bool reset = code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey;
        if (! (up || down || left || right || reset)) return false;
        if (! canEdit()) return true;
        if (up || down)
        {
            for (int i : selected)
                notes[(size_t) i].shift = juce::jlimit (-36.0f, 36.0f, notes[(size_t) i].shift + (up ? 1.0f : -1.0f) * (mods.isShiftDown() ? 0.1f : 1.0f));
            commit ("Move Notes in Pitch");
        }
        else if (left || right)
        {
            Aerion::AI::PitchTracker::moveInTime (notes, chosen(), (left != timing.reversed ? -1.0 : 1.0) * (mods.isShiftDown() ? 0.001 : 0.01), curve->length);
            commit ("Move Notes in Time");
        }
        else resetSelected();
        return true;
    }

private:
    static constexpr int kToolbarH = 28, kRulerH = 18, kKeyW = 44, kValuesH = 32, kScrollH = 12;

    struct Value { juce::Slider slider; juce::Label label; };
    struct Hit { int note = -1, edge = 0; };   // edge: -1 start, 1 end, as played
    enum class Drag { none, undecided, pitch, time, edge, marquee };

    //== places ================================================================
    juce::Rectangle<int> grid() const
    {
        return getLocalBounds().withTrimmedTop (kToolbarH + kRulerH).withTrimmedBottom (kValuesH + kScrollH).withTrimmedLeft (kKeyW);
    }
    float  xOf (double clipSeconds) const   { return (float) (kKeyW + (clipSeconds - viewStart) * perSecond); }
    double clipAt (float x) const           { return viewStart + (x - kKeyW) / perSecond; }
    float  yOf (float heard) const          { return (float) grid().getY() + (topPitch - heard) * rowH; }
    float  pitchAt (float y) const          { return topPitch - (y - (float) grid().getY()) / rowH; }
    double minPerSecond() const             { return juce::jmin (300.0, juce::jmax (1.0, 0.95 * grid().getWidth()) / juce::jmax (0.1, timing.clipLength)); }

    /** The place in the file that plays at a place in the clip. */
    double fileAt (double clipSeconds) const
    {
        double a = 0.0, b = curve != nullptr ? curve->length : 0.0;
        const bool rising = ! timing.reversed;
        for (int i = 0; i < 40; ++i)
        {
            const double m = (a + b) / 2.0;
            if ((timing.toClipTime (m) < clipSeconds) == rising) a = m; else b = m;
        }
        return (a + b) / 2.0;
    }

    juce::Rectangle<float> boundsOf (const Aerion::AI::PitchNote& n) const
    {
        const float a = xOf (timing.toClipTime (n.newStart)), b = xOf (timing.toClipTime (n.newEnd));
        const float h = juce::jmax (6.0f, rowH * 0.86f);
        return { juce::jmin (a, b), yOf (n.pitch() + timing.pitch) - h / 2.0f, juce::jmax (2.0f, std::abs (b - a) - 1.0f), h };
    }

    Hit hitTest (juce::Point<int> p) const
    {
        if (! grid().contains (p)) return {};
        for (int i = (int) notes.size(); --i >= 0;)
        {
            const auto b = boundsOf (notes[(size_t) i]);
            if (! b.expanded (2.0f, 3.0f).contains (p.toFloat())) continue;
            const float edge = juce::jmin (6.0f, b.getWidth() / 4.0f);
            const int side = (float) p.x < b.getX() + edge ? -1 : (float) p.x > b.getRight() - edge ? 1 : 0;
            return { i, timing.reversed ? -side : side };
        }
        return {};
    }

    void showAll()
    {
        placed = true;
        viewStart = 0.0;
        perSecond = minPerSecond();
        float low = 200.0f, high = 0.0f;
        for (auto& n : notes)
        {
            const double at = timing.toClipTime (n.newStart);
            if (at > timing.clipLength || timing.toClipTime (n.newEnd) < 0.0) continue;
            low = juce::jmin (low, n.pitch()); high = juce::jmax (high, n.pitch());
        }
        if (high <= 0.0f) { low = 57.0f; high = 69.0f; }
        const float span = juce::jmax (10.0f, high - low + 5.0f);
        rowH = juce::jlimit (8.0f, 22.0f, (float) grid().getHeight() / span);
        topPitch = (low + high) / 2.0f + timing.pitch + (float) grid().getHeight() / rowH / 2.0f;
    }

    void updateScroll()
    {
        const double shown = grid().getWidth() / perSecond;
        viewStart = juce::jlimit (0.0, juce::jmax (0.0, timing.clipLength - shown * 0.9), viewStart);
        scroll.setRangeLimits (0.0, juce::jmax (shown, timing.clipLength + shown * 0.1), juce::dontSendNotification);
        scroll.setCurrentRange (viewStart, shown, juce::dontSendNotification);
    }

    void scrollBarMoved (juce::ScrollBar*, double v) override   { viewStart = v; repaint(); }

    //== parts of the picture ==================================================
    juce::Colour trackColour() const
    {
        auto* t = clip.getTrack();
        const auto c = t != nullptr ? t->getColour() : juce::Colour();
        return c.isTransparent() ? Theme::active : c;
    }

    void drawBeats (juce::Graphics& g, juce::Rectangle<int> area)
    {
        auto& tempo = clip.edit.tempoSequence;
        const auto beatAt = [&] (double s) { return tempo.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, timing.clipStart + s))).inBeats(); };
        const double perBeat = perSecond * 60.0 / juce::jmax (1.0, tempo.getBpmAt (tracktion::TimePosition::fromSeconds (timing.clipStart)));
        const int every = perBeat >= 14.0 ? 1 : perBeat >= 3.5 ? 4 : 16;
        const double last = beatAt (clipAt ((float) area.getRight()));
        for (double b = std::ceil (beatAt (viewStart) / every) * every; b <= last; b += every)
        {
            const auto time = tempo.toTime (tracktion::BeatPosition::fromBeats (b));
            const float x = xOf (time.inSeconds() - timing.clipStart);
            const bool bar = tempo.toBarsAndBeats (time).beats.inBeats() < 0.001;
            g.setColour (Theme::border.withAlpha (bar ? 0.7f : 0.28f));
            g.fillRect (x, (float) area.getY(), 1.0f, (float) area.getHeight());
        }
        // Past the end of the clip nothing plays.
        if (const float end = xOf (timing.clipLength); end < (float) area.getRight())
        {
            g.setColour (Theme::bgBase.withAlpha (0.65f));
            g.fillRect (end, (float) area.getY(), (float) area.getRight() - end, (float) area.getHeight());
        }
    }

    float levelAt (double fileSeconds) const
    {
        const int i = (int) std::lround (fileSeconds / curve->step);
        return i >= 0 && i < (int) curve->level.size() ? curve->level[(size_t) i] : 0.0f;
    }

    /** How loud the recording is, quietly behind the notes. */
    void drawLevel (juce::Graphics& g, juce::Rectangle<int> area)
    {
        const float middle = (float) area.getBottom() - 26.0f;
        juce::RectangleList<float> bars;
        for (int x = area.getX(); x < area.getRight(); x += 3)
        {
            const double at = clipAt ((float) x);
            if (at > timing.clipLength) break;
            const float h = juce::jmin (24.0f, 40.0f * std::sqrt (levelAt (Aerion::AI::PitchTracker::toSourceTime (notes, fileAt (at), curve->length))));
            if (h > 0.5f) bars.addWithoutMerging ({ (float) x, middle - h, 2.0f, 2.0f * h });
        }
        g.setColour (Theme::textMuted.withAlpha (0.16f));
        g.fillRectList (bars);
    }

    void drawNote (juce::Graphics& g, juce::Rectangle<int> area, int i, juce::Colour colour)
    {
        const auto& n = notes[(size_t) i];
        const auto b = boundsOf (n);
        if (b.getRight() < (float) area.getX() || b.getX() > (float) area.getRight()) return;
        const bool chosenNote = selected.count (i) > 0;
        const float alpha = Edits::isOn (clip) ? 1.0f : 0.45f;

        // Where it was sung, when it is somewhere else now.
        if (std::abs (n.shift) > 0.05f)
        {
            g.setColour (Theme::textMuted.withAlpha (0.5f));
            g.fillRect (b.withY (yOf (n.centre + timing.pitch) - 0.5f).withHeight (1.0f));
        }

        g.setColour (colour.withMultipliedSaturation (0.85f).withMultipliedBrightness (0.62f).withAlpha (0.85f * alpha));
        g.fillRoundedRectangle (b, 3.0f);

        const double perPixel = (n.end - n.start) / juce::jmax (1.0f, b.getWidth());
        const auto sourceAt = [&] (float x)
        {
            const double into = (x - b.getX()) * perPixel;
            return timing.reversed ? n.end - into : n.start + into;
        };
        const float from = juce::jmax (b.getX(), (float) area.getX() - 4.0f), to = juce::jmin (b.getRight(), (float) area.getRight() + 4.0f);
        juce::Path loud;
        const float mid = b.getCentreY();
        loud.startNewSubPath (from, mid);
        for (float x = from; x <= to; x += 3.0f)          loud.lineTo (x, mid - loudness (sourceAt (x)) * b.getHeight() * 0.46f);
        for (float x = to; x >= from; x -= 3.0f)          loud.lineTo (x, mid + loudness (sourceAt (x)) * b.getHeight() * 0.46f);
        loud.closeSubPath();
        g.setColour (colour.brighter (0.15f).withAlpha (0.8f * alpha));
        g.fillPath (loud);

        g.setColour (chosenNote ? Theme::textMain : colour.brighter (0.4f).withAlpha (0.8f * alpha));
        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, chosenNote ? 1.6f : 1.0f);

        juce::Path line;
        bool down = false;
        for (float x = from; x <= to; x += 2.0f)
        {
            const float p = Aerion::AI::PitchTracker::editedPitchAt (*curve, n, sourceAt (x));
            if (p <= 0.0f) { down = false; continue; }
            const juce::Point<float> at (x, yOf (p + timing.pitch));
            if (down) line.lineTo (at); else line.startNewSubPath (at);
            down = true;
        }
        g.setColour (Theme::bgBase.contrasting (1.0f).withAlpha (0.9f * alpha));
        g.strokePath (line, juce::PathStrokeType (1.3f));
    }

    float loudness (double fileSeconds) const   { return juce::jlimit (0.06f, 1.0f, 1.2f * std::sqrt (levelAt (fileSeconds))); }

    void drawNames (juce::Graphics& g)
    {
        const auto area = grid();
        g.setColour (Theme::bgPanel);
        g.fillRect (0, kToolbarH, kKeyW, getHeight() - kToolbarH - kValuesH);
        g.fillRect (kKeyW, kToolbarH, getWidth() - kKeyW, kRulerH);
        g.setFont (Theme::uiSize (juce::jlimit (7.0f, 9.0f, rowH * 0.62f)));
        juce::Graphics::ScopedSaveState s (g);
        {
            juce::Graphics::ScopedSaveState names (g);
            g.reduceClipRegion (0, area.getY(), kKeyW, area.getHeight());
            for (int n = (int) std::floor (pitchAt ((float) area.getBottom())); n <= (int) std::ceil (pitchAt ((float) area.getY())); ++n)
            {
                if (rowH < 11.0f && n % 12 != 0) continue;
                g.setColour (n % 12 == 0 ? Theme::textMain : Theme::textMuted);
                g.drawText (juce::MidiMessage::getMidiNoteName (n, true, true, 4), 0, juce::roundToInt (yOf ((float) n) - 8.0f), kKeyW - 6, 16,
                            juce::Justification::centredRight);
            }
        }
        g.reduceClipRegion (kKeyW, kToolbarH, getWidth() - kKeyW, kRulerH);
        g.setFont (Theme::uiSize (8.5f));
        g.setColour (Theme::textMuted);
        auto& tempo = clip.edit.tempoSequence;
        float free = 0.0f;
        const auto first = tempo.toBarsAndBeats (tracktion::TimePosition::fromSeconds (timing.clipStart + viewStart)).bars;
        for (int bar = first; bar < first + 4000; ++bar)
        {
            const auto t = tempo.toTime (tracktion::tempo::BarsAndBeats { bar }).inSeconds();
            const float x = xOf (t - timing.clipStart);
            if (x > (float) getWidth()) break;
            if (x < (float) kKeyW || x < free) continue;
            g.drawText (juce::String (bar + 1), (int) x + 3, kToolbarH, 40, kRulerH, juce::Justification::centredLeft);
            free = x + 34.0f;
        }
    }

    void paintPlayhead (juce::Graphics& g)
    {
        const auto area = grid();
        if (playheadX < area.getX() || playheadX >= area.getRight()) return;
        g.setColour (Theme::textMain.withAlpha (0.85f));
        g.fillRect ((float) playheadX, (float) kToolbarH, 1.5f, (float) (area.getBottom() - kToolbarH));
    }

    juce::String statusText() const
    {
        if (shownBusy)                                  return "Updating the sound...";
        if (! isReady())                                return {};
        if (! Edits::isOn (clip))                       return "Edits are off: the clip plays as recorded";
        if (selected.empty())                           return {};
        const auto& n = notes[(size_t) *selected.begin()];
        if (selected.size() > 1)                        return juce::String ((int) selected.size()) + " notes";
        const float heard = n.pitch() + timing.pitch;
        const int nearestNote = juce::roundToInt (heard), cents = juce::roundToInt ((heard - (float) nearestNote) * 100.0f);
        return juce::MidiMessage::getMidiNoteName (nearestNote, true, true, 4) + (cents == 0 ? juce::String() : (cents > 0 ? " +" : " ") + juce::String (cents) + " cents");
    }

    //== the notes =============================================================
    bool canEdit() const   { return isReady() && ! isClipTrackFrozenOrFreezing (engine, &clip); }

    std::vector<int> chosen() const
    {
        std::vector<int> v (selected.begin(), selected.end());
        if (v.empty())
            for (int i = 0; i < (int) notes.size(); ++i) v.push_back (i);
        return v;
    }

    /** The nearest pitch that fits, for a pitch and a place in the file. As heard:
        with the clip's own pitch change. */
    double nearest (double p, double fileSeconds, Target target) const
    {
        const double heard = p + timing.pitch;
        const double at = timing.clipStart + timing.toClipTime (fileSeconds);
        std::array<bool, 12> allowed;
        allowed.fill (target == semitones);
        if (target == chords)
            for (auto* c : engine.getChords())
                if (const auto r = c->getEditTimeRange(); at >= r.getStart().inSeconds() && at < r.getEnd().inSeconds())
                    if (const auto chord = Aerion::AI::Analysis::parseChord (c->getName()); chord && chord->isChord())
                        for (int n : Aerion::AI::Analysis::chordNotes (*chord)) allowed[(size_t) (n % 12)] = true;
        if (std::none_of (allowed.begin(), allowed.end(), [] (bool b) { return b; }))   // no chord there: the key
        {
            const auto k = engine.getKeyAt (at);
            for (int i = 0; i < 12; ++i) allowed[(size_t) i] = k.contains (i);
        }
        double best = heard, distance = 100.0;
        for (int n = (int) std::floor (heard) - 11; n <= (int) std::ceil (heard) + 11; ++n)
            if (n >= 0 && allowed[(size_t) (n % 12)] && std::abs (n - heard) < distance) { best = n; distance = std::abs (n - heard); }
        return best - timing.pitch;
    }

    void commit (const juce::String& name)
    {
        if (! canEdit()) { reload(); return; }
        auto& um = engine.getUndoManager();
        Aerion::UndoStep::begin (um, name);
        Edits::setNotes (clip, notes, &um);
        cancelPendingUpdate();
        pitch.update();
        repaint();
    }

    void splitAt (int note, double fileSeconds)
    {
        if (! Aerion::AI::PitchTracker::split (notes, note, fileSeconds, *curve)) return;
        selected = { note, note + 1 };
        commit ("Split Note");
        selectionChanged();
    }

    void resetSelected()
    {
        // Back in time only as far as the neighbours leave room.
        for (int i : chosen())
        {
            auto& n = notes[(size_t) i];
            const double a = juce::jmax (n.start, i > 0 ? notes[(size_t) i - 1].newEnd : 0.0);
            const double b = juce::jmin (n.end, i + 1 < (int) notes.size() ? notes[(size_t) i + 1].newStart : curve->length);
            const auto was = n;
            n.reset();
            if (b - a >= Aerion::AI::PitchTracker::minNote) { n.newStart = a; n.newEnd = b; }
            else                                            { n.newStart = was.newStart; n.newEnd = was.newEnd; }
        }
        commit ("Reset Notes");
        selectionChanged();
    }

    void showMenu (int note, double fileSeconds)
    {
        const bool edit = canEdit(), some = ! selected.empty();
        const bool row = some && selected.size() > 1 && *selected.rbegin() - *selected.begin() == (int) selected.size() - 1;
        juce::PopupMenu m;
        m.addItem (1, "Split Here", edit && note >= 0);
        m.addItem (2, "Join Notes", edit && row);
        m.addSeparator();
        m.addItem (3, "Correct Pitch...", edit);
        m.addItem (4, some ? "Reset Notes" : "Reset All Notes", edit);
        m.addItem (5, "Remove All Edits", edit && Edits::hasEdits (clip));
        m.addSeparator();
        m.addItem (6, "Select All");
        m.addItem (7, "Show All");
        m.showMenuAsync ({}, [safe = juce::Component::SafePointer<PitchEditor> (this), note, fileSeconds] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& p = *safe;
            if (r == 6) { p.selectAll(); return; }
            if (r == 7) { p.showAll(); p.updateScroll(); p.repaint(); return; }
            if (! p.canEdit()) return;
            if (r == 1 && note < (int) p.notes.size()) p.splitAt (note, fileSeconds);
            if (r == 2 && ! p.selected.empty() && *p.selected.rbegin() < (int) p.notes.size())
            {
                const int first = *p.selected.begin();
                Aerion::AI::PitchTracker::join (p.notes, first, *p.selected.rbegin(), *p.curve);
                p.selected = { first };
                p.commit ("Join Notes");
                p.selectionChanged();
            }
            if (r == 3) p.showCorrectPitch();
            if (r == 4) p.resetSelected();
            if (r == 5)
            {
                Aerion::UndoStep::begin (p.engine.getUndoManager(), "Remove Pitch Edits");
                Edits::removeEdits (p.clip, &p.engine.getUndoManager());
                p.pitch.update();
            }
        });
    }

    void showSnapMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Free", true, snap == 0);
        m.addItem (2, "To Semitones", true, snap == 1);
        m.addItem (3, "To the Key", true, snap == 2);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (snapBtn),
                         [safe = juce::Component::SafePointer<PitchEditor> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;
            safe->snap = r - 1;
            if (auto* s = safe->engine.getUserSettings()) s->setValue ("pitchEditor.snap", safe->snap);
            safe->updateSnapText();
            safe->repaint();
        });
    }
    void updateSnapText()   { snapBtn.setButtonText (snap == 0 ? "MOVE: FREE" : snap == 1 ? "MOVE: SEMITONES" : "MOVE: KEY"); }

    void selectionChanged()
    {
        const juce::ScopedValueSetter<bool> quiet (settingSliders, true);
        const auto which = chosen();
        const bool any = ! which.empty() && canEdit();
        for (auto* v : { &drift, &vibrato, &glide, &gain }) v->slider.setEnabled (any);
        if (! which.empty())
        {
            const auto& n = notes[(size_t) which.front()];
            drift.slider.setValue (n.drift * 100.0, juce::dontSendNotification);
            vibrato.slider.setValue (n.vibrato * 100.0, juce::dontSendNotification);
            glide.slider.setValue (n.transition * 1000.0, juce::dontSendNotification);
            gain.slider.setValue (n.gainDb, juce::dontSendNotification);
        }
        repaint();
    }

    void valueFrom (const Value& v)
    {
        if (settingSliders || ! canEdit()) return;
        for (int i : chosen())
        {
            auto& n = notes[(size_t) i];
            const float value = (float) v.slider.getValue();
            if (&v == &drift)        n.drift = value * 0.01f;
            else if (&v == &vibrato) n.vibrato = value * 0.01f;
            else if (&v == &glide)   n.transition = value * 0.001f;
            else                     n.gainDb = value;
        }
        if (sliding) repaint();
        else         commit ("Change Pitch Notes");
    }

    //== keeping up with the clip ==============================================
    void startAnalysis()
    {
        message = "Finding the notes...";
        const auto why = pitch.analyse (clip, [safe = juce::Component::SafePointer<PitchEditor> (this)] (Edits::Curve c, const juce::String& error)
        {
            if (safe == nullptr) return;
            safe->curve = c;
            safe->message = c == nullptr ? error : juce::String();
            safe->reload();
            if (c != nullptr && safe->notes.empty())
                safe->message = "Aerion found no notes in this recording.";
            else if (c != nullptr && c->looksPolyphonic())
                safe->message = "This sounds like several notes at once, or like drums. This editor follows one voice or instrument. "
                                "Try Analyse > Separate Stems first, or Convert to MIDI.";
            safe->placed = false;
            safe->resized();
            if (c != nullptr && std::exchange (safe->correctWhenReady, false)) safe->showCorrectPitch();
        });
        if (why.isNotEmpty()) message = why;
    }

    /** Everything from the clip again: after an undo, or a move in the Timeline. */
    void reload()
    {
        timing = Aerion::AI::ClipTiming::of (clip);
        notes = Edits::notesOf (clip);
        if (notes.empty() && curve != nullptr) notes = Aerion::AI::PitchTracker::findNotes (*curve);
        while (! selected.empty() && *selected.rbegin() >= (int) notes.size()) selected.erase (std::prev (selected.end()));
        onBtn.setColour (juce::TextButton::buttonColourId, Edits::isOn (clip) ? Theme::active.withAlpha (0.55f) : Theme::surface);
        updateScroll();
        selectionChanged();
    }

    void handleAsyncUpdate() override
    {
        if (drag != Drag::none || sliding) triggerAsyncUpdate();
        else                               reload();
    }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override   { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { triggerAsyncUpdate(); }
    void editStateChanged() override                                                     { triggerAsyncUpdate(); }   // key, chords, tempo

    //== Correct Pitch =========================================================
    class CorrectPanel final : public juce::Component
    {
    public:
        explicit CorrectPanel (PitchEditor& e) : editor (&e)
        {
            auto row = [this] (juce::Component& c, juce::Label& l, const char* text)
            {
                l.setText (text, juce::dontSendNotification);
                l.setFont (Theme::uiSize (10.5f));
                l.setColour (juce::Label::textColourId, Theme::textMain);
                c.setTitle (text);
                addAndMakeVisible (l); addAndMakeVisible (c);
            };
            row (target, targetLabel, "Pull to");
            row (strength, strengthLabel, "Strength");
            row (speed, speedLabel, "Speed");
            target.addItem ("The song's key", key);
            target.addItem ("The chords in the Chord Track", chords);
            target.addItem ("The nearest semitone", semitones);
            auto* s = e.engine.getUserSettings();
            target.setSelectedId (s != nullptr ? juce::jlimit (1, 3, s->getIntValue ("pitchEditor.target", key)) : (int) key, juce::dontSendNotification);
            for (auto [slider, name, normal] : { std::tuple { &strength, "pitchEditor.strength", 80 }, std::tuple { &speed, "pitchEditor.speed", 40 } })
            {
                slider->setSliderStyle (juce::Slider::LinearBar);
                slider->setRange (0.0, 100.0, 1.0);
                slider->setTextValueSuffix (" %");
                slider->setColour (juce::Slider::trackColourId, Theme::active.withAlpha (0.35f));
                slider->setValue (s != nullptr ? s->getIntValue (name, normal) : normal, juce::dontSendNotification);
            }
            strength.setTooltip ("100 % puts every note exactly on its pitch");
            speed.setTooltip ("Low keeps the slides and drift of the voice, high makes it hard and even");
            apply.setButtonText (e.selected.empty() ? juce::String ("Correct All Notes")
                                 : "Correct " + juce::String ((int) e.selected.size()) + (e.selected.size() == 1 ? " Note" : " Notes"));
            apply.onClick = [this]
            {
                if (editor == nullptr) return;
                if (auto* settings = editor->engine.getUserSettings())
                {
                    settings->setValue ("pitchEditor.target", target.getSelectedId());
                    settings->setValue ("pitchEditor.strength", (int) strength.getValue());
                    settings->setValue ("pitchEditor.speed", (int) speed.getValue());
                }
                editor->correctPitch ((float) strength.getValue() * 0.01f, (float) speed.getValue() * 0.01f, (Target) target.getSelectedId());
            };
            addAndMakeVisible (apply);
            setSize (300, 148);
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (10);
            for (auto [c, l] : { std::pair<juce::Component*, juce::Label*> { &target, &targetLabel }, { &strength, &strengthLabel }, { &speed, &speedLabel } })
            {
                auto r = b.removeFromTop (26);
                l->setBounds (r.removeFromLeft (70));
                c->setBounds (r);
                b.removeFromTop (6);
            }
            apply.setBounds (b.removeFromBottom (28));
        }

    private:
        juce::Component::SafePointer<PitchEditor> editor;
        juce::ComboBox target;
        juce::Slider strength, speed;
        juce::Label targetLabel, strengthLabel, speedLabel;
        juce::TextButton apply;
    };

    tracktion::Clip::Ptr keepAlive;
    tracktion::WaveAudioClip& clip;
    juce::ValueTree state;
    AudioEngineManager& engine;
    Edits& pitch;
    Edits::Curve curve;
    Aerion::AI::ClipTiming timing;
    Notes notes, before;
    std::set<int> selected, selectedBefore;
    juce::String message;
    bool correctWhenReady = false;

    double viewStart = 0.0, perSecond = 100.0;
    float  topPitch = 76.0f, rowH = 14.0f;
    bool   placed = false, shownBusy = false, sliding = false, settingSliders = false;
    int    snap = 1, playheadX = -10;

    Drag drag = Drag::none;
    int  dragNote = 0, dragEdge = 0;
    std::optional<juce::Rectangle<int>> marquee;

    juce::TextButton onBtn, correctBtn, snapBtn, detachBtn;
    Value drift, vibrato, glide, gain;
    juce::ScrollBar scroll { false };
    juce::Component::SafePointer<juce::CallOutBox> correctBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchEditor)
};

//==============================================================================
class PitchEditorWindow final : public Aerion::PanelWindow
{
public:
    PitchEditorWindow (tracktion::WaveAudioClip& clip, AudioEngineManager& ae, Aerion::AI::ClipPitch& pitch)
        : PanelWindow (clip.getName() + "   -   Pitch Editor", ae.getUserSettings(), "pitchEditor.window"),
          engine (ae), editor (std::make_unique<PitchEditor> (clip, ae, pitch))
    {
        editor->showsDockButton();
        setContentNonOwned (editor.get(), false);
        setResizeLimits (560, 320, 8000, 6000);
        place (1000, 540);
        editor->grabKeyboardFocus();
    }
    ~PitchEditorWindow() override   { clearContentComponent(); }

    PitchEditor& getEditor() const noexcept   { return *editor; }

private:
    AudioEngineManager& engine;
    std::unique_ptr<PitchEditor> editor;
    juce::VBlankAttachment displayClock { this, [this] (double) { if (isShowing()) editor->updatePlayhead (engine.getTransportPosition(), engine.isPlaying()); } };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchEditorWindow)
};
