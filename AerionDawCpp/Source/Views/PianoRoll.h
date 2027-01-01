#pragma once

// Piano Roll editor and its floating window.

#include "ViewShared.h"
#include "../UI/PanelWindow.h"
#include "../Actions/ActionRegistry.h"
#include <array>
#include <unordered_set>
#include "ChordLane.h"
#include "KeyMenu.h"
#include "ScoreEditor.h"

//==============================================================================
// Piano Roll editor  -  opens when the user double-clicks an existing MIDI clip.
class PianoRollEditor : public juce::Component,
                        public juce::ScrollBar::Listener,
                        public juce::ComboBox::Listener,
                        public juce::ValueTree::Listener,
                        private AudioEngineManager::Listener,
                        private ScoreHost
{
public:
    enum class PRDragMode { none, notes, velocity, ccLane, laneSplitter, marquee };

    struct DragNoteState
    {
        tracktion::MidiNote* note = nullptr;
        double start = 0.0;
        double length = 0.0;
        int noteNumber = 0;
    };

    struct CopiedNote
    {
        int note = 0;
        double start = 0.0;
        double length = 0.0;
        int velocity = 100;
        int colour = 0;
        juce::NamedValueSet score = {};   // its string, voice and so on, for the Score
    };

    std::function<void()> onDetachRequested;
    /** The Score wants another clip here; this editor goes. Called later, not from inside it. */
    std::function<void (tracktion::MidiClip&)> onOpenClip;
    /** In a window of its own, the same button docks the editor again. */
    void showsDockButton()   { detachBtn.setButtonText ("DOCK"); }
    /** The DOCK / DETACH button only shows when something handles it. */
    void setDetachHandler (std::function<void()> f)   { onDetachRequested = std::move (f); resized(); }

    /** Transport › Follow Playback, shared with the Timeline. */
    void setFollowPlayback (bool shouldFollow)
    {
        followPlayback = shouldFollow;
        followPlayheadInView = true;
        if (score != nullptr) score->setFollowPlayback (shouldFollow);
    }

    /** Called every display frame. Moves the playhead line and, with Follow
        Playback on, pages the view the same way Timeline::followPlayhead does,
        including leaving the user alone after they scroll the playhead away. */
    void updatePlayhead (double seconds, bool playing)
    {
        const double beat = midiClip.getContentBeatAtTime (tracktion::TimePosition::fromSeconds (seconds)).inBeats();

        updateTransportButtons (playing);
        if (isScoreShown())
        {
            playheadBeat = beat;
            score->updatePlayhead (seconds, playing);
            return;
        }

        const bool jumped = ! followWasPlaying
                         || seconds < followLastSeconds - 0.001
                         || seconds > followLastSeconds + 0.5;
        const bool scrolledByUser = viewBeat != followViewBeat;
        followWasPlaying  = playing;
        followLastSeconds = seconds;
        followViewBeat    = viewBeat;

        const double content = contentBeats();

        if (followPlayback && playing && beat >= 0.0 && beat <= content)
        {
            const auto ga = gridArea();
            const float x = beatToX (beat);

            if (x >= (float) ga.getX() && x < (float) ga.getRight())
            {
                followPlayheadInView = true;
            }
            else if (! jumped && (scrolledByUser || ! followPlayheadInView))
            {
                followPlayheadInView = false;
            }
            else
            {
                const double maxStart = juce::jmax (0.0, content - visibleBeats());
                viewBeat = juce::jlimit (0.0, maxStart, beat - 0.05 * visibleBeats());
                updateScrollRanges();
                followViewBeat = viewBeat;
                followPlayheadInView = true;
                repaint();
            }
        }

        playheadBeat = beat;
        const int x = juce::roundToInt (beatToX (beat));
        if (x != playheadX)
        {
            repaintPlayheadStrip (playheadX);
            playheadX = x;
            repaintPlayheadStrip (playheadX);
        }
    }

    /** STOP lights up briefly whenever playback stops, and when it is pressed;
        PLAY and REC follow the engine, whatever started or stopped it. */
    void updateTransportButtons (bool playing)
    {
        const bool recording = audioEngine.isRecording();
        if (shownPlaying && ! playing)
            flashStop();
        const bool stopLit = isStopLit();

        if (playing != shownPlaying || recording != shownRecording || stopLit != shownStopLit)
        {
            shownPlaying   = playing;
            shownRecording = recording;
            shownStopLit   = stopLit;
            repaint (0, 0, getWidth(), kToolbarH);
        }
    }

    void flashStop()         { stopLitAtMs = juce::Time::getMillisecondCounter(); stopWasLit = true; }
    bool isStopLit() const   { return stopWasLit && juce::Time::getMillisecondCounter() - stopLitAtMs < 250; }

    bool shownPlaying = false, shownRecording = false, shownStopLit = false, stopWasLit = false;
    juce::uint32 stopLitAtMs = 0;

    /** The playhead is drawn over the cached layer (paintPlayhead), so moving
        it redraws the strips from cached pixels without running paint(). */
    void repaintPlayheadStrip (int x)
    {
        if (auto* layer = dynamic_cast<CachedLayer*> (getCachedComponentImage()))
            layer->repaintOverlay (playheadStrip (x));
        else
            repaint (playheadStrip (x));
    }

    void paintPlayhead (juce::Graphics& g)
    {
        if (isScoreShown()) return;
        const auto ga = gridArea();
        const auto va = velocityArea();
        playheadX = juce::roundToInt (beatToX (playheadBeat));
        if (playheadX < kKeyW || playheadX >= ga.getRight())
            return;

        juce::Graphics::ScopedSaveState s (g);
        g.excludeClipRegion (ccTypeCombo.getBounds());
        g.setColour (Theme::textMain.withAlpha (0.85f));
        g.fillRect ((float) playheadX, (float) kToolbarH, 1.5f, (float) (va.getBottom() - kToolbarH));
    }

    /** What updatePlayhead repaints for a playhead at x (AerionBench measures it). */
    juce::Rectangle<int> getPlayheadStrip (int x) const    { return playheadStrip (x); }

    PianoRollEditor (tracktion::MidiClip& clip, tracktion::Edit& edit,
                     ProjectData& pd, AudioEngineManager& ae)
        : keepClipAlive (&clip), midiClip (clip), edit (edit), projectData (pd), audioEngine (ae)
    {
        registerActions();
        projectData.getProjectTree().addListener (this);
        midiClip.state.addListener (this);
        snapEnabled = projectData.getProjectTree().getProperty (IDs::snapEnabled);
        syncSnapInterval();

        addAndMakeVisible (hScroll);
        addAndMakeVisible (vScroll);
        hScroll.setAutoHide (false);
        vScroll.setAutoHide (false);
        hScroll.addListener (this);
        vScroll.addListener (this);
        audioEngine.addListener (this);
        loadScaleView();

        ccTypeCombo.addItem ("Pitch Bend", 1);
        ccTypeCombo.addItem ("CC1 Mod Wheel", 2);
        ccTypeCombo.addItem ("CC7 Volume", 3);
        ccTypeCombo.addItem ("CC10 Pan", 4);
        ccTypeCombo.addItem ("CC11 Expression", 5);
        ccTypeCombo.addItem ("CC64 Sustain", 6);
        ccTypeCombo.addItem ("Other CC...", 7);
        ccTypeCombo.addListener (this);
        addAndMakeVisible (ccTypeCombo);
        syncCCSelectorFromClipState();

        // Note duration dropdown — 1/1 through 1/128, plus triplet variants
        noteDurationCombo.addItem ("1/1", 1);
        noteDurationCombo.addItem ("1/1T", 2);
        noteDurationCombo.addItem ("1/2", 3);
        noteDurationCombo.addItem ("1/2T", 4);
        noteDurationCombo.addItem ("1/4", 5);      // default
        noteDurationCombo.addItem ("1/4T", 6);
        noteDurationCombo.addItem ("1/8", 7);
        noteDurationCombo.addItem ("1/8T", 8);
        noteDurationCombo.addItem ("1/16", 9);
        noteDurationCombo.addItem ("1/16T", 10);
        noteDurationCombo.addItem ("1/32", 11);
        noteDurationCombo.addItem ("1/32T", 12);
        noteDurationCombo.addItem ("1/64", 13);
        noteDurationCombo.addItem ("1/64T", 14);
        noteDurationCombo.addItem ("1/128", 15);
        noteDurationCombo.addItem ("1/128T", 16);
        noteDurationCombo.setSelectedId (5, juce::dontSendNotification);  // default 1/4
        noteDurationCombo.addListener (this);
        addAndMakeVisible (noteDurationCombo);

        // Zoom slider
        zoomSlider.setRange (20.0, 400.0, 1.0);
        zoomSlider.setValue (pxPerBeat);
        zoomSlider.setColour (juce::Slider::trackColourId, Theme::border.withAlpha (0.5f));
        zoomSlider.setColour (juce::Slider::thumbColourId, Theme::active);
        zoomSlider.onValueChange = [this] { pxPerBeat = zoomSlider.getValue(); updateScrollRanges(); repaint(); };
        addAndMakeVisible (zoomSlider);

        detachBtn.setColour (juce::TextButton::buttonColourId,  Theme::surface);
        detachBtn.setColour (juce::TextButton::textColourOffId, Theme::textMuted);
        detachBtn.onClick = [this] { if (onDetachRequested) onDetachRequested(); };
        addAndMakeVisible (detachBtn);

        scaleBtn.setColour (juce::TextButton::buttonColourId, Theme::surface);
        scaleBtn.setTooltip ("Scale: highlight it, show only its notes, or keep notes in it");
        scaleBtn.onClick = [this] { showScaleMenu(); };
        addAndMakeVisible (scaleBtn);
        updateKeys();

        scoreBtn.setColour (juce::TextButton::buttonColourId,   Theme::surface);
        scoreBtn.setColour (juce::TextButton::buttonOnColourId, Theme::active);
        scoreBtn.setColour (juce::TextButton::textColourOffId,  Theme::textMuted);
        scoreBtn.setTooltip ("Show the notes as notation and tablature, and write them there");
        scoreBtn.onClick = [this] { showScore (! isScoreShown()); };
        addAndMakeVisible (scoreBtn);
        if (auto* s = audioEngine.getUserSettings(); s != nullptr && s->getBoolValue (kScoreKey, false))
            showScore (true, false);

        setWantsKeyboardFocus (true);
        setTitle ("Piano Roll, " + midiClip.getName());
        setMouseCursor (juce::MouseCursor::NormalCursor);

        // Rendered into a cached layer with the playhead drawn over it, as the
        // Timeline is: playback redraws two playhead strips from cached pixels
        // instead of the notes and lanes under them. paint() fills every pixel.
        setOpaque (true);
        auto* layer = new CachedLayer (*this);
        layer->setUnderlay ([] { return Theme::bgBase; });
        layer->paintOverlay = [this] (juce::Graphics& g) { paintPlayhead (g); };
        setCachedComponentImage (layer);
    }

    ~PianoRollEditor() override
    {
        audioEngine.removeListener (this);
        projectData.getProjectTree().removeListener (this);
        midiClip.state.removeListener (this);
    }

    void comboBoxChanged (juce::ComboBox* box) override
    {
        if (box == &noteDurationCombo)
        {
            static const double kDurations[] = {
                4.0,        8.0/3.0,     // 1/1, 1/1T
                2.0,        4.0/3.0,     // 1/2, 1/2T
                1.0,        2.0/3.0,     // 1/4, 1/4T
                0.5,        1.0/3.0,     // 1/8, 1/8T
                0.25,       1.0/6.0,     // 1/16, 1/16T
                0.125,      1.0/12.0,    // 1/32, 1/32T
                0.0625,     1.0/24.0,    // 1/64, 1/64T
                0.03125,    1.0/48.0     // 1/128, 1/128T
            };
            int idx = box->getSelectedId() - 1;
            if (idx >= 0 && idx < 16)
            {
                defaultNoteLength = kDurations[idx];
                // Sync the snap grid to match note duration, but only for non-triplet values
                // (triplets are odd divisions that don't create clean grid lines)
                bool isTriplet = (idx % 2 == 1);  // odd indices are triplets
                if (!isTriplet)
                {
                    snapInterval = defaultNoteLength;
                    projectData.getProjectTree().setProperty (IDs::snapAdaptive, false, nullptr);   // a chosen grid
                    projectData.getProjectTree().setProperty (IDs::snapInterval, defaultNoteLength, nullptr);
                    repaint();
                }
            }
            return;
        }

        if (box != &ccTypeCombo) return;

        if (! canEditMidiClip())
        {
            syncCCSelectorFromClipState();
            return;
        }

        const int id = ccTypeCombo.getSelectedId();
        if (id == 7)
        {
            auto* alert = new juce::AlertWindow ("Custom CC number", "Enter controller number (0-127):", juce::AlertWindow::QuestionIcon);
            alert->addTextEditor ("cc", juce::String (ccCustomNumber), "CC");
            alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            juce::Component::SafePointer<PianoRollEditor> safe (this);
            alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe, alert] (int r) mutable
            {
                std::unique_ptr<juce::AlertWindow> owned (alert);
                if (safe == nullptr) return;
                safe->handleCustomCCAlert (r, owned->getTextEditorContents ("cc"));
            }), true);
            return;
        }

        int stored = 1;
        switch (id)
        {
            case 1: stored = -1; break;
            case 2: stored = 1;  break;
            case 3: stored = 7;  break;
            case 4: stored = 10; break;
            case 5: stored = 11; break;
            case 6: stored = 64; break;
            default: return;
        }
        midiClip.state.setProperty (IDs::pianoRollCC, stored, &edit.getUndoManager());
    }

    /** Called from modal dialog (must be public for non-member callback). */
    void handleCustomCCAlert (int result, juce::String ccText)
    {
        if (! canEditMidiClip())
        {
            syncCCSelectorFromClipState();
            repaint();
            return;
        }

        if (result == 1)
        {
            int v = juce::jlimit (0, 127, ccText.getIntValue());
            ccCustomNumber = v;
            midiClip.state.setProperty (IDs::pianoRollCC, v, &edit.getUndoManager());
        }
        else
            syncCCSelectorFromClipState();
        repaint();
    }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i) override
    {
        if (v == midiClip.state)
        {
            if (i == IDs::pianoRollCC)
                syncCCSelectorFromClipState();
            updateKeys();
            repaint();
            return;
        }

        if (v == projectData.getProjectTree())
        {
            if (i == IDs::snapEnabled)
                snapEnabled = v.getProperty (i);
            else if (i == IDs::snapInterval)
                syncSnapInterval();
            else if (i == IDs::snapAdaptive)
                syncSnapInterval();
        }

        repaint();
    }
    // Notes and controller points that come and go elsewhere, as with an undo.
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override        { updateRows(); repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { updateRows(); repaint(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override {}

    void paint (juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("PianoRollEditor::paint");

        prepareSelectionForPaint();

        g.fillAll (Theme::bgBase);
        if (isScoreShown())
        {
            drawToolbar (g);
            return;
        }
        auto ga = gridArea();
        auto ca = ccLaneArea();
        auto va = velocityArea();

        drawGrid (g, ga);
        drawCCLane (g, ca);
        drawVelocityLane (g, va);
        drawKeyChanges (g, ga);
        drawNotes (g, ga);
        drawPianoKeys (g);

        // Clip-length end marker (grid + CC + velocity stack)
        g.setColour (Theme::active.withAlpha (0.4f));
        float endX = beatToX (clipLengthBeats());
        if (endX > (float) kKeyW && endX < (float) ga.getRight())
            g.fillRect (endX, (float) kGridTop, 2.0f, (float) (va.getBottom() - kGridTop));

        // The playhead is not drawn here: the cached layer draws it on top (paintPlayhead).
    }

    void resized() override
    {
        hScroll.setBounds (getLocalBounds().removeFromBottom (kBottomScrollH).withTrimmedLeft (kKeyW));
        vScroll.setBounds (getLocalBounds().removeFromRight (14).withTrimmedTop (kGridTop).withTrimmedBottom (bottomStackH()));
        scoreBtn.setBounds (4, 4, 52, kToolbarH - 8);
        if (score != nullptr) score->setBounds (getLocalBounds().withTrimmedTop (kToolbarH));
        noteDurationCombo.setBounds (kKeyW + 16, 4, 108, kToolbarH - 8);
        zoomSlider.setBounds (kKeyW + 128, 4, 150, kToolbarH - 8);
        detachBtn.setBounds (getWidth() - 70, 4, 64, kToolbarH - 8);
        detachBtn.setVisible (onDetachRequested != nullptr);
        scaleBtn.setBounds (kKeyW + 420, 4, 96, kToolbarH - 8);
        scaleBtn.setVisible (! isScoreShown() && scaleBtn.getRight() < (detachBtn.isVisible() ? detachBtn.getX() : getWidth()));
        ccTypeCombo.setBounds (kKeyW + 2, ccLaneArea().getY() + 2, 118, 18);
        if (! notesShown && getHeight() > 0)
            showNotes();
        updateScrollRanges();
    }

    /** Opens on the clip's notes, or around middle C while there are none. */
    void showNotes()
    {
        notesShown = true;
        std::vector<int> notes;
        for (auto* n : midiClip.getSequence().getNotes())
            notes.push_back (n->getNoteNumber());
        std::sort (notes.begin(), notes.end());
        const int view = gridArea().getHeight();
        int middle = 60;
        if (! notes.empty())   // all of them if they fit, otherwise where most of them are
            middle = (rowOf[(size_t) notes.front()] - rowOf[(size_t) notes.back()] + 1) * kRowH <= view ? (notes.front() + notes.back()) / 2
                                                                                                        : notes[notes.size() / 2];
        scrollY = juce::jlimit (0, juce::jmax (0, (int) rows.size() * kRowH - view), rowOf[(size_t) middle] * kRowH + kRowH / 2 - view / 2);
    }

    void scrollBarMoved (juce::ScrollBar* bar, double v) override
    {
        if (bar == &hScroll) viewBeat = v;
        else                 scrollY  = (int) v;
        repaint();
    }

    juce::MouseCursor getMouseCursor() override
    {
        const auto pos = getMouseXYRelative();
        auto ga = gridArea();
        if (isScoreShown()) return juce::MouseCursor::NormalCursor;

        if (laneSplitterArea().contains (pos))
            return juce::MouseCursor::UpDownResizeCursor;

        if (ccLaneArea().contains (pos) || velocityArea().contains (pos))
            return juce::MouseCursor::PointingHandCursor;

        if (ga.contains (pos))
        {
            if (auto* note = getNoteAt (pos))
            {
                auto r = noteRect (note, ga);
                if (pos.x > r.getRight() - 6.0f)
                    return juce::MouseCursor::LeftRightResizeCursor;

                return juce::MouseCursor::DraggingHandCursor;
            }

            return juce::MouseCursor::NormalCursor;
        }

        return juce::MouseCursor::NormalCursor;
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        using Scope = Aerion::ActionRegistry::Scope;
        auto& km = audioEngine.getKeymap();
        if (isScoreShown() && score->keyPressed (key))
            return true;
        const juce::Component::SafePointer<PianoRollEditor> safe (this);   // an undo can take the clip away
        const bool used = actions.performKey (km, key, Scope::pianoRoll) || actions.performKey (km, key, Scope::main);
        if (safe != nullptr && isScoreShown()) score->selectionChanged();
        return used;
    }

    //== The Score =============================================================
    bool isScoreShown() const   { return score != nullptr && score->isVisible(); }
    ScoreEditor* getScore()     { return score.get(); }
    juce::Rectangle<int> getControllerLane() const   { return ccLaneArea(); }   // for tests
    const juce::String& getLastAnnouncement() const  { return lastAnnouncement; }   // for tests

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }

    void showScore (bool show, bool remember = true)
    {
        if (show && score == nullptr)
        {
            score.reset (new ScoreEditor (*this, midiClip, audioEngine));
            score->setFollowPlayback (followPlayback);
            addChildComponent (*score);
        }
        const bool focused = hasKeyboardFocus (true);
        if (score != nullptr) score->setVisible (show);
        scoreBtn.setToggleState (show, juce::dontSendNotification);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &hScroll, &vScroll, &ccTypeCombo, &noteDurationCombo, &zoomSlider })
            c->setVisible (! show);
        if (remember)
            if (auto* s = audioEngine.getUserSettings()) s->setValue (kScoreKey, show);
        updateRows();
        resized();
        repaint();
        if (focused) { if (show) score->grabKeyboardFocus(); else grabKeyboardFocus(); }
    }

    void focusGained (FocusChangeType) override
    {
        if (isScoreShown()) score->grabKeyboardFocus();
    }

    /** Runs a "pianoRoll." action, for the Command Palette and menus. */
    bool performAction (const juce::String& id)
    {
        const juce::Component::SafePointer<PianoRollEditor> safe (this);
        const bool ran = actions.perform (id);
        if (safe != nullptr && isScoreShown()) score->selectionChanged();
        return ran;
    }

private:
    juce::Array<tracktion::MidiNote*> scoreSelection() override                    { return getSelectedNotes(); }
    void setScoreSelection (const juce::Array<tracktion::MidiNote*>& n) override   { selectedNotes = n; if (score != nullptr) score->selectionChanged(); }
    bool canEditScore() override                                                   { return canEditMidiClip(); }
    void beginScoreUndo (const juce::String& name) override                        { beginUndo (name); }
    void scoreEdited() override                                                    { updateRows(); updateScrollRanges(); notifyMidiContentChanged(); }
    bool runPianoRollAction (const juce::String& id) override                      { return performAction (id); }
    void transposeScore (int semitones) override                                   { transposeSelectedNotes (semitones); }
    void openScoreClip (tracktion::MidiClip& other) override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PianoRollEditor> (this), clip = tracktion::Clip::Ptr (&other)]
        {
            if (auto* midi = dynamic_cast<tracktion::MidiClip*> (clip.get()); safe != nullptr && midi != nullptr && midi->getTrack() != nullptr && safe->onOpenClip != nullptr)
            {
                const auto open = safe->onOpenClip;    // it outlives the editor it is part of
                open (*midi);
            }
        });
    }

    void registerActions()
    {
        // Changes the notes, unless the track is frozen; the key stays used either way.
        auto edits = [this] (const char* id, std::function<void()> change)
        {
            actions.add (id, [this, change = std::move (change)] { if (canEditMidiClip()) change(); });
        };
        auto nudge = [this] (double direction) { nudgeSelectedNotes (direction * snapInterval * (snapEnabled ? 1.0 : 0.1)); };

        actions.add ("pianoRoll.score", [this] { showScore (! isScoreShown()); }, {}, [this] { return isScoreShown(); });
        actions.add ("pianoRoll.selectAll", [this] { selectAllNotes(); });
        actions.add ("pianoRoll.copy",      [this] { copySelection(); });
        actions.add ("pianoRoll.clearSel",  [this] { clearSelection(); });
        edits ("pianoRoll.cut",           [this] { cutSelection(); });
        edits ("pianoRoll.paste",         [this] { pasteClipboard(); });
        edits ("pianoRoll.duplicate",     [this] { duplicateSelection(); });
        edits ("pianoRoll.delete",        [this] { deleteSelectedNotes ("Delete MIDI notes"); });
        edits ("pianoRoll.nudgeLeft",     [this, nudge] { nudge (-1.0); announceSelection(); });
        edits ("pianoRoll.nudgeRight",    [this, nudge] { nudge (1.0); announceSelection(); });
        edits ("pianoRoll.transposeUp",   [this] { transposeSelectedNotes (1); announceSelection(); });
        edits ("pianoRoll.transposeDown", [this] { transposeSelectedNotes (-1); announceSelection(); });
        actions.add ("pianoRoll.previousNote", [this] { stepToNote (-1, false); });
        actions.add ("pianoRoll.nextNote",     [this] { stepToNote (1, false); });
        actions.add ("pianoRoll.addPrevious",  [this] { stepToNote (-1, true); });
        actions.add ("pianoRoll.addNext",      [this] { stepToNote (1, true); });
        actions.add ("pianoRoll.chordUp",      [this] { stepInChord (1); });
        actions.add ("pianoRoll.chordDown",    [this] { stepInChord (-1); });
        edits ("pianoRoll.quantize",      [this] { quantizeSelectedNotes(); });
        edits ("pianoRoll.snapToScale",   [this] { snapSelectionToScale(); });
        const std::pair<const char*, bool ScaleView::*> views[] { { "pianoRoll.highlightScale", &ScaleView::highlight }, { "pianoRoll.onlyScale", &ScaleView::only },
                                                                  { "pianoRoll.stayInScale", &ScaleView::stay }, { "pianoRoll.chordNotes", &ScaleView::chords } };
        for (auto [id, flag] : views)
            actions.add (id, [this, flag = flag] { toggleScaleView (flag); }, {}, [this, flag = flag] { return scaleView.*flag; });

        // The rest of Aerion's keys that also work here, on this clip's project.
        // The clip itself can go with an undo, and this editor with it.
        actions.add ("edit.undo", [this] { juce::Component::SafePointer<PianoRollEditor> safe (this); audioEngine.undo(); if (safe != nullptr) safe->repaint(); });
        actions.add ("edit.redo", [this] { juce::Component::SafePointer<PianoRollEditor> safe (this); audioEngine.redo(); if (safe != nullptr) safe->repaint(); });
        actions.add ("transport.playStop", [this]
        {
            if (audioEngine.isPlaying()) audioEngine.stop();
            else                         audioEngine.play();
            repaint();
        });
        actions.add ("transport.goToStart", [this]
        {
            const bool wasPlaying = audioEngine.isPlaying();
            audioEngine.setTransportPosition (0.0);
            if (wasPlaying)
                audioEngine.play();
            repaint();
        });
    }

    Aerion::ActionRegistry actions;

    //== Notes from the keyboard ===============================================
    // The note last stepped to is the cursor; it is also the selection, so the
    // other keys act on it.
    tracktion::MidiNote* noteCursor = nullptr;
    juce::String lastAnnouncement;
    static constexpr double kChordBeats = 0.02;   // notes this close start together

    /** The note the keys step from: the cursor while it is selected, otherwise a selected note. */
    tracktion::MidiNote* currentNote()
    {
        const auto selected = getSelectedNotes();
        return selected.contains (noteCursor) ? noteCursor : selected.getFirst();
    }

    /** To where the previous or next notes start, at the pitch nearest to this
        one. Without a selection: from the left edge of the view. */
    void stepToNote (int direction, bool extend)
    {
        const auto* from = currentNote();
        const double here = from != nullptr ? from->getStartBeat().inBeats() : viewBeat - (direction > 0 ? 2.0 * kChordBeats : 0.0);
        const int pitch   = from != nullptr ? from->getNoteNumber() : 60;

        tracktion::MidiNote* nearest = nullptr;   // in time
        for (auto* n : midiClip.getSequence().getNotes())
        {
            const double ahead = (n->getStartBeat().inBeats() - here) * direction;
            if (ahead > kChordBeats && (nearest == nullptr || ahead < (nearest->getStartBeat().inBeats() - here) * direction))
                nearest = n;
        }
        if (nearest == nullptr)
        {
            announce (from == nullptr ? "No notes" : direction > 0 ? "Last note" : "First note");
            return;
        }
        auto* to = nearest;
        for (auto* n : midiClip.getSequence().getNotes())
            if (std::abs ((n->getStartBeat() - nearest->getStartBeat()).inBeats()) <= kChordBeats
                && std::abs (n->getNoteNumber() - pitch) < std::abs (to->getNoteNumber() - pitch))
                to = n;
        goToNote (*to, extend);
    }

    /** To the next note up or down that starts with this one. */
    void stepInChord (int direction)
    {
        const auto* from = currentNote();
        if (from == nullptr)
            return stepToNote (1, false);

        tracktion::MidiNote* to = nullptr;
        for (auto* n : midiClip.getSequence().getNotes())
        {
            const int away = (n->getNoteNumber() - from->getNoteNumber()) * direction;
            if (away > 0 && std::abs ((n->getStartBeat() - from->getStartBeat()).inBeats()) <= kChordBeats
                && (to == nullptr || away < (to->getNoteNumber() - from->getNoteNumber()) * direction))
                to = n;
        }
        if (to != nullptr)
            goToNote (*to, false);
        else
            announce (direction > 0 ? "Highest note here" : "Lowest note here");
    }

    void goToNote (tracktion::MidiNote& note, bool extend)
    {
        if (extend) addToSelection (&note);
        else        selectOnly (&note);
        noteCursor = &note;

        // Into view, by no more than it takes.
        const double start = note.getStartBeat().inBeats();
        if (start < viewBeat || start + juce::jmin (note.getLengthBeats().inBeats(), visibleBeats() * 0.5) > viewBeat + visibleBeats())
            viewBeat = juce::jmax (0.0, start - visibleBeats() * 0.2);
        const int top = rowOf[(size_t) juce::jlimit (0, 127, note.getNoteNumber())] * kRowH, view = gridArea().getHeight();
        if (top < scrollY || top + kRowH > scrollY + view)
            scrollY = juce::jlimit (0, juce::jmax (0, (int) rows.size() * kRowH - view), top + kRowH / 2 - view / 2);
        updateScrollRanges();
        repaint();
        announceSelection();
    }

    /** "C4, bar 2 beat 3, 1 beat, velocity 90". */
    juce::String describeNote (const tracktion::MidiNote& note) const
    {
        auto& ts = edit.tempoSequence;
        const auto at = ts.toBarsAndBeats (ts.toTime (tracktion::BeatPosition::fromBeats (songBeatOf (note.getStartBeat().inBeats()))));
        const double length = note.getLengthBeats().inBeats();
        return noteName (note.getNoteNumber()) + ", bar " + juce::String (at.bars + 1) + " beat " + Aerion::Grid::beatsText (at.beats.inBeats() + 1.0)
             + ", " + Aerion::Grid::beatsText (length) + (std::abs (length - 1.0) < 0.005 ? " beat" : " beats") + ", velocity " + juce::String (note.getVelocity());
    }

    void announceSelection()
    {
        const auto selected = getSelectedNotes();
        if (auto* note = currentNote())
            announce (describeNote (*note) + (selected.size() > 1 ? ", " + juce::String (selected.size()) + " notes selected" : juce::String()));
    }

    void announce (const juce::String& text)
    {
        lastAnnouncement = text;
        juce::AccessibilityHandler::postAnnouncement (text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }

    //== The scale =============================================================
    /** How this user's Piano Rolls treat the scale; the same in every clip. */
    struct ScaleView { bool highlight = false, only = false, stay = false, chords = false; };
    ScaleView scaleView;

    /** The keys under the clip: the song's, or the clip's own. */
    struct KeySpan { double from = 0.0; AudioEngineManager::ProjectKey key; };   // in the clip's beats
    std::vector<KeySpan> keys { KeySpan() };
    bool usesScale = true;   // not on drums, unless this clip asks for it

    std::vector<int> rows;              // the notes shown, from the top
    std::array<int, 128> rowOf {};      // a hidden note has the row it would be next to

    void editStateChanged() override   { updateKeys(); if (score != nullptr) score->refresh(); repaint(); }

    void loadScaleView()
    {
        if (auto* s = audioEngine.getUserSettings())
        {
            const auto text = s->getValue ("pianoRoll.scale");
            scaleView = { text.contains ("highlight"), text.contains ("only"), text.contains ("stay"), text.contains ("chords") };
        }
    }

    void toggleScaleView (bool ScaleView::* flag)
    {
        scaleView.*flag = ! (scaleView.*flag);
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("pianoRoll.scale", juce::String (scaleView.highlight ? "highlight " : "") + (scaleView.only ? "only " : "")
                                              + (scaleView.stay ? "stay " : "") + (scaleView.chords ? "chords" : ""));
        updateKeys();
        repaint();
    }

    double songBeatOf (double clipBeat) const   { return midiClip.getContentStartBeat().inBeats() + clipBeat; }

    void updateKeys()
    {
        usesScale = ! AudioEngineManager::isDrumTrack (midiClip.getTrack()) || (bool) midiClip.state.getProperty (IDs::scaleOnDrums, false);
        keys.clear();
        if (const auto own = Aerion::Scales::Key::fromText (midiClip.state[IDs::clipKey].toString()))
            keys.push_back ({ -1.0e9, *own });
        else
        {
            auto& ts = edit.tempoSequence;
            const double start = ts.toBeats (midiClip.getPosition().getStart()).inBeats(), end = ts.toBeats (midiClip.getPosition().getEnd()).inBeats();
            for (const auto& k : audioEngine.getKeyChanges())
                if (keys.empty() || k.beat <= start + 1.0e-4)   // the last one before the clip
                    keys = { { -1.0e9, k.key } };
                else if (k.beat < end - 1.0e-4)
                    keys.push_back ({ k.beat - songBeatOf (0.0), k.key });
        }
        scaleBtn.setButtonText (AudioEngineManager::getShortKeyName (keys.front().key) + (keys.size() > 1 ? " +" : ""));
        const bool on = usesScale && (scaleView.highlight || scaleView.only || scaleView.stay || scaleView.chords);
        scaleBtn.setColour (juce::TextButton::textColourOffId, on ? Theme::accent : Theme::textMuted);
        updateRows();
    }

    const AudioEngineManager::ProjectKey& keyAt (double clipBeat) const
    {
        size_t i = keys.size() - 1;
        while (i > 0 && keys[i].from > clipBeat + 1.0e-4)
            --i;
        return keys[i].key;
    }

    bool showsOnlyScale() const   { return usesScale && scaleView.only; }
    /** With the other rows hidden there is nowhere else for a note to go. */
    bool staysInScale() const     { return usesScale && (scaleView.stay || scaleView.only); }

    /** Which notes have a row. One that holds a note always does. */
    void updateRows()
    {
        if (! rows.empty() && dragMode == PRDragMode::notes)
            return;   // rows must not come and go under the mouse
        std::array<bool, 128> show;
        show.fill (! showsOnlyScale());
        if (showsOnlyScale())
        {
            for (int n = 0; n < 128; ++n)
                for (const auto& k : keys)
                    show[(size_t) n] = show[(size_t) n] || k.key.contains (n);
            for (auto* n : midiClip.getSequence().getNotes())
                show[(size_t) juce::jlimit (0, 127, n->getNoteNumber())] = true;
        }
        std::vector<int> now;
        for (int n = 127; n >= 0; --n)
        {
            rowOf[(size_t) n] = (int) now.size();
            if (show[(size_t) n])
                now.push_back (n);
        }
        for (auto& r : rowOf)
            r = juce::jmin (r, (int) now.size() - 1);
        if (now == rows)
            return;
        // The same notes stay in view.
        const int middle = gridArea().getHeight() / 2;
        const int note = rows.empty() ? -1 : yToNote (kGridTop + middle);
        rows = std::move (now);
        if (note >= 0)
        {
            scrollY = juce::jlimit (0, juce::jmax (0, (int) rows.size() * kRowH - gridArea().getHeight()), rowOf[(size_t) note] * kRowH + kRowH / 2 - middle);
            vScroll.setRangeLimits (0, (int) rows.size() * kRowH);
            vScroll.setCurrentRange (scrollY, gridArea().getHeight(), juce::dontSendNotification);
        }
    }

    void snapSelectionToScale()
    {
        const auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;
        beginUndo ("Snap to Scale");
        for (auto* n : notes)
            n->setNoteNumber (keyAt (n->getStartBeat().inBeats()).nearest (n->getNoteNumber()), &edit.getUndoManager());
        updateRows();
        notifyMidiContentChanged();
        repaint();
    }

    void showScaleMenu()
    {
        juce::PopupMenu menu, own;
        const auto clipKey = Aerion::Scales::Key::fromText (midiClip.state[IDs::clipKey].toString());
        const bool drums = AudioEngineManager::isDrumTrack (midiClip.getTrack());
        menu.addSectionHeader (AudioEngineManager::getKeyName (keys.front().key) + (keys.size() > 1 ? ", then changes" : "") + (clipKey ? " (this clip only)" : ""));
        menu.addItem (1, "Highlight Scale", usesScale, scaleView.highlight);
        menu.addItem (2, "Show Only Scale Notes", usesScale, scaleView.only);
        menu.addItem (3, "Stay in Scale", usesScale && ! scaleView.only, staysInScale());
        menu.addItem (4, "Highlight Chord Notes", usesScale, scaleView.chords);
        menu.addSeparator();
        menu.addItem (5, "Snap Selected Notes to Scale", canEditMidiClip() && ! getSelectedNotes().isEmpty());
        menu.addSeparator();
        own.addItem (6, "Follow the Song", true, ! clipKey);
        own.addSeparator();
        Aerion::KeyMenu::addTo (own, clipKey);
        menu.addSubMenu ("Key of This Clip", own, canEditMidiClip());
        if (drums)
            menu.addItem (7, "Use the Scale on This Drum Clip", true, usesScale);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (scaleBtn), [safe = juce::Component::SafePointer<PianoRollEditor> (this)] (int r)
        {
            if (safe == nullptr || r == 0)
                return;
            static constexpr const char* ids[] { "pianoRoll.highlightScale", "pianoRoll.onlyScale", "pianoRoll.stayInScale", "pianoRoll.chordNotes", "pianoRoll.snapToScale" };
            if (r <= 5)
                safe->performAction (ids[r - 1]);
            else if (r == 7)
                safe->setClipProperty (IDs::scaleOnDrums, ! safe->usesScale, "Use Scale on Drums");
            else
                safe->setClipProperty (IDs::clipKey, r == 6 ? juce::var() : juce::var (Aerion::KeyMenu::chosen (r).value_or (Aerion::Scales::Key()).toText()), "Set Clip Key");
        });
    }

    void setClipProperty (const juce::Identifier& id, const juce::var& value, const juce::String& undoName)
    {
        beginUndo (undoName);
        if (value.isVoid())  midiClip.state.removeProperty (id, &edit.getUndoManager());
        else                 midiClip.state.setProperty (id, value, &edit.getUndoManager());
        updateKeys();
        notifyMidiContentChanged();
        repaint();
    }

    /** Shades the rows of the scale and of the chords, each where it applies. */
    void drawScale (juce::Graphics& g, juce::Rectangle<int> ga)
    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (ga);
        auto span = [&] (double from, double to, auto&& contains, auto&& colourOf)
        {
            const float x0 = juce::jmax ((float) ga.getX(), beatToX (from)), x1 = juce::jmin ((float) ga.getRight(), beatToX (to));
            if (x1 <= x0)
                return;
            for (int note : rows)
                if (const int y = noteToY (note); y + kRowH >= ga.getY() && y <= ga.getBottom() && contains (note))
                {
                    g.setColour (colourOf (note));
                    g.fillRect (x0, (float) y, x1 - x0, (float) kRowH - 1.0f);
                }
        };

        if (scaleView.highlight)
            for (size_t i = 0; i < keys.size(); ++i)
            {
                const auto& key = keys[i].key;
                const double to = i + 1 < keys.size() ? keys[i + 1].from : 1.0e9;
                span (keys[i].from, to, [&] (int) { return true; },
                      [&] (int n) { return n % 12 == key.root ? Theme::bgPanel.interpolatedWith (Theme::accent, 0.30f)
                                         : key.contains (n)   ? Theme::bgPanel.interpolatedWith (Theme::accent, 0.13f) : Theme::bgBase.darker (0.35f); });
            }

        if (scaleView.chords)
            for (auto* c : audioEngine.getChords())
                if (const auto chord = Aerion::AI::Analysis::parseChord (c->getName()); chord && chord->isChord())
                {
                    const auto shape = Aerion::AI::Analysis::chordShape (chord->quality);
                    auto& ts = edit.tempoSequence;
                    const double origin = songBeatOf (0.0);
                    const auto colour = ChordLane::colourOf (c->getName());
                    span (ts.toBeats (c->getPosition().getStart()).inBeats() - origin, ts.toBeats (c->getPosition().getEnd()).inBeats() - origin,
                          [&] (int n) { return (((shape.required | shape.optional) >> ((n - chord->root + 12) % 12)) & 1) != 0; },
                          [&] (int) { return colour.withAlpha (0.30f); });
                }
    }

    /** Where the key changes inside the clip. */
    void drawKeyChanges (juce::Graphics& g, juce::Rectangle<int> ga)
    {
        for (size_t i = 1; i < keys.size(); ++i)
        {
            const float x = beatToX (keys[i].from);
            if (x < (float) ga.getX() || x > (float) ga.getRight())
                continue;
            const auto name = AudioEngineManager::getShortKeyName (keys[i].key);
            const auto font = Theme::uiSize (8.0f).withStyle (juce::Font::bold);
            const juce::Rectangle<float> flag (x, (float) kGridTop, font.getStringWidthFloat (name) + 8.0f, 12.0f);
            g.setColour (Theme::accent);
            g.fillRect (x, (float) kToolbarH, 1.5f, (float) (ga.getBottom() - kToolbarH));
            g.fillRect (flag);
            g.setColour (Theme::textOn (Theme::accent));
            g.setFont (font);
            g.drawText (name, flag, juce::Justification::centred, false);
        }
    }

public:
    bool hasSelectedNotes()   { return ! getSelectedNotes().isEmpty(); }

    /** The toolbar's Quantize: the selected notes start on the nearest step in
        the song and keep their lengths. (Q also snaps where notes end.) */
    void quantizeStarts (double stepBeats, const Aerion::Grid::Feel& feel)
    {
        if (! canEditMidiClip() || stepBeats <= 0.0)
            return;
        const auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        beginUndo ("Quantize MIDI notes");
        const double origin = midiClip.getContentStartBeat().inBeats();
        for (auto* n : notes)
        {
            double start = Aerion::Grid::quantized (origin + n->getStartBeat().inBeats(), stepBeats, feel) - origin;
            while (start < 0.0)
                start += stepBeats;
            n->setStartAndLength (tracktion::BeatPosition::fromBeats (start), n->getLengthBeats(), &edit.getUndoManager());
        }
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void humanizeSelectedNotes()
    {
        const auto notes = getSelectedNotes();
        if (! canEditMidiClip() || notes.isEmpty())
            return;

        beginUndo ("Humanize Notes");
        juce::Random random;
        audioEngine.humanizeNotes (midiClip, notes, loosenessOf (projectData), random);
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    /** The grid step in use here. */
    double getSnapInterval() const   { return snapInterval; }

    void quantize()
    {
        if (canEditMidiClip())
            quantizeSelectedNotes();
    }

    void notifyMidiContentChanged()
    {
        if (isScoreShown()) score->mirrorRepeats();
        audioEngine.notifyEditContentChanged();
    }

    bool canEditMidiClip()
    {
        return ! isClipTrackFrozenOrFreezing (audioEngine, &midiClip);
    }

    void deleteSelectedNotes (const juce::String& transactionName)
    {
        if (! canEditMidiClip())
            return;

        auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        beginUndo (transactionName);
        for (auto* n : notes)
            midiClip.getSequence().removeNote (*n, &edit.getUndoManager());

        selectedNotes.clearQuick();
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void nudgeSelectedNotes (double delta)
    {
        if (! canEditMidiClip())
            return;

        auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        beginUndo ("Nudge MIDI notes");
        for (auto* n : notes)
        {
            const double start = n->getStartBeat().inBeats();
            const double len = n->getLengthBeats().inBeats();
            n->setStartAndLength (tracktion::BeatPosition::fromBeats (juce::jmax (0.0, start + delta)),
                                  tracktion::BeatDuration::fromBeats (len),
                                  &edit.getUndoManager());
        }
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void transposeSelectedNotes (int delta)
    {
        if (! canEditMidiClip())
            return;

        auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        // An octave stays one in any scale, and moves all the notes or none.
        const bool octave = std::abs (delta) == 12;
        if (octave)
            for (auto* n : notes)
                if (! juce::isPositiveAndBelow (n->getNoteNumber() + delta, 128)) return;

        beginUndo ("Transpose MIDI notes");
        for (auto* n : notes)
            n->setNoteNumber (staysInScale() && ! octave ? keyAt (n->getStartBeat().inBeats()).step (n->getNoteNumber(), delta)
                                             : juce::jlimit (0, 127, n->getNoteNumber() + delta), &edit.getUndoManager());
        updateRows();

        if (auto* first = notes.getFirst())
            setAuditionNote (first->getNoteNumber());
        notifyMidiContentChanged();
        repaint();
    }

    void quantizeSelectedNotes()
    {
        if (! canEditMidiClip())
            return;

        auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        beginUndo ("Quantize MIDI notes");
        const auto feel = quantizeFeelOf (projectData);
        const double origin = songBeatOf (0.0);   // the lines are the song's
        for (auto* n : notes)
        {
            const double s = origin + n->getStartBeat().inBeats();
            const double e = s + n->getLengthBeats().inBeats();
            const double ns = Aerion::Grid::nearestLine (s, snapInterval, feel);
            double ne = Aerion::Grid::nearestLine (e, snapInterval, feel);
            if (ne - ns < 1.0e-6)   // at least one step long
                ne = feel.swings (snapInterval) ? Aerion::Grid::nearestLine (ns + snapInterval * 1.01, snapInterval, feel) : ns + snapInterval;
            const double start = juce::jmax (0.0, s + feel.strength * (ns - s) - origin);
            const double end   = e + feel.strength * (ne - e) - origin;
            n->setStartAndLength (tracktion::BeatPosition::fromBeats (start),
                                  tracktion::BeatDuration::fromBeats (juce::jmax (0.01, end - start)),
                                  &edit.getUndoManager());
        }
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void copySelection()
    {
        auto notes = getSelectedNotes();
        noteClipboard.clearQuick();

        if (notes.isEmpty())
            return;

        double earliest = std::numeric_limits<double>::max();
        for (auto* n : notes)
            earliest = juce::jmin (earliest, n->getStartBeat().inBeats());

        for (auto* n : notes)
        {
            noteClipboard.add ({ n->getNoteNumber(),
                                 n->getStartBeat().inBeats() - earliest,
                                 n->getLengthBeats().inBeats(),
                                 (int) n->getVelocity(),
                                 0, scoreOf (*n) });
        }
    }

    void cutSelection()
    {
        if (! canEditMidiClip())
            return;

        copySelection();
        deleteSelectedNotes ("Cut MIDI notes");
    }

    static juce::NamedValueSet scoreOf (const tracktion::MidiNote& n)
    {
        juce::NamedValueSet out;
        for (auto& id : { IDs::scoreString, IDs::scoreVoice, IDs::scoreDead, IDs::scoreTechnique, IDs::scoreLyric })
            if (n.state.hasProperty (id)) out.set (id, n.state[id]);
        return out;
    }

    tracktion::MidiNote* insertCopiedNote (const CopiedNote& copied, double baseBeat)
    {
        if (! canEditMidiClip())
            return nullptr;

        const double start = juce::jmax (0.0, baseBeat + copied.start);

        auto* added = midiClip.getSequence().addNote (juce::jlimit (0, 127, copied.note),
            tracktion::BeatPosition::fromBeats (start),
            tracktion::BeatDuration::fromBeats (juce::jmax (0.03125, copied.length)),
            juce::jlimit (1, 127, copied.velocity), copied.colour, &edit.getUndoManager());
        if (added != nullptr)
            for (auto& p : copied.score)
                added->state.setProperty (p.name, p.value, &edit.getUndoManager());
        return added;
    }

    void pasteClipboard()
    {
        if (! canEditMidiClip())
            return;

        if (noteClipboard.isEmpty())
            return;

        beginUndo ("Paste MIDI notes");
        selectedNotes.clearQuick();

        const double pasteBeat = isScoreShown() ? score->getCursorBeat() : snapPlace (viewBeat);
        for (auto& copied : noteClipboard)
            if (auto* inserted = insertCopiedNote (copied, pasteBeat))
                selectedNotes.addIfNotAlreadyThere (inserted);
        if (isScoreShown())
        {
            double end = 0.0;
            for (auto& copied : noteClipboard) end = juce::jmax (end, pasteBeat + copied.start + copied.length);
            score->reachBeat (end);
        }

        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void duplicateSelection()
    {
        if (! canEditMidiClip())
            return;

        auto notes = getSelectedNotes();
        if (notes.isEmpty())
            return;

        juce::Array<CopiedNote> duplicateNotes;
        double earliest = std::numeric_limits<double>::max();
        double latest = 0.0;

        for (auto* n : notes)
        {
            const double start = n->getStartBeat().inBeats();
            const double end = start + n->getLengthBeats().inBeats();
            earliest = juce::jmin (earliest, start);
            latest = juce::jmax (latest, end);
        }

        for (auto* n : notes)
            duplicateNotes.add ({ n->getNoteNumber(),
                                  n->getStartBeat().inBeats() - earliest,
                                  n->getLengthBeats().inBeats(),
                                  (int) n->getVelocity(),
                                  0, scoreOf (*n) });

        beginUndo ("Duplicate MIDI notes");
        selectedNotes.clearQuick();
        for (auto& copied : duplicateNotes)
            if (auto* inserted = insertCopiedNote (copied, latest))
                selectedNotes.addIfNotAlreadyThere (inserted);

        noteClipboard = duplicateNotes;
        updateScrollRanges();
        notifyMidiContentChanged();
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();

        // Transport button clicks (toolbar)
        if (e.y < kToolbarH && e.x >= kKeyW)
        {
            if (prStopBounds.contains (e.getPosition()))      { audioEngine.stop(); flashStop(); shownStopLit = true; repaint(); return; }
            if (prPlayBounds.contains (e.getPosition()))      { if (audioEngine.isPlaying()) audioEngine.stop();
                                                                 else audioEngine.play();     repaint(); return; }
            if (prRecBounds.contains (e.getPosition()))       { audioEngine.record(); repaint(); return; }
            return;
        }

        auto ga = gridArea();
        auto ca = ccLaneArea();
        auto va = velocityArea();
        auto sp = laneSplitterArea();

        if (e.x < kKeyW)
        {
            if (e.y < ga.getBottom())   // below the keys: the lanes' empty corner
                setAuditionNote (yToNote (e.y));
            return;
        }

        if (! canEditMidiClip())
        {
            dragMode = PRDragMode::none;
            return;
        }

        if (sp.contains (e.getPosition()))
        {
            dragMode = PRDragMode::laneSplitter;
            splitterDragStartY = e.y;
            splitterStartCcH = laneH (kCCLaneH);
            splitterStartVelH = laneH (kVelocityLaneH);
            return;
        }

        if (ca.contains (e.getPosition()))
        {
            dragMode = PRDragMode::ccLane;
            beginUndo (e.mods.isRightButtonDown() ? "Delete Controller Point" : "Draw Controller");
            if (e.mods.isRightButtonDown())
                tryRemoveCCEventAt (e);
            else
                applyCCValueAt (e.x, e.y, true);
            return;
        }

        if (va.contains (e.getPosition()))
        {
            dragMode = PRDragMode::velocity;
            beginUndo ("Change Velocity");
            updateVelocityAt (e.x, e.y);
            return;
        }

        if (e.y < kGridTop) return;

        if (e.mods.isRightButtonDown())
        {
            if (auto* n = getNoteAt (e.getPosition()))
            {
                beginUndo ("Delete MIDI note");
                midiClip.getSequence().removeNote (*n, &edit.getUndoManager());
                selectedNotes.removeFirstMatchingValue (n);
                updateScrollRanges();
                notifyMidiContentChanged();
                repaint();
            }
            return;
        }

        if (auto* n = getNoteAt (e.getPosition()))
        {
            if (e.mods.isShiftDown())
            {
                toggleSelected (n);
                setAuditionNote (n->getNoteNumber());
                return;
            }

            if (! selectedNotes.contains (n))
                selectOnly (n);

            draggingNote = n;
            dragBeat0 = xToBeat (e.x);
            dragNote0 = yToNote (e.y);
            origStart = n->getStartBeat().inBeats();
            origNote  = n->getNoteNumber();
            origLen   = n->getLengthBeats().inBeats();
            resizing = (e.x > noteRect (n, ga).getRight() - 6);
            dragMode = PRDragMode::notes;
            dragNoteStates.clearQuick();

            juce::Array<tracktion::MidiNote*> notesToDrag;
            if (resizing)
                notesToDrag.add (n);
            else
                notesToDrag = getSelectedNotes();
            for (auto* selected : notesToDrag)
                dragNoteStates.add ({ selected,
                                      selected->getStartBeat().inBeats(),
                                      selected->getLengthBeats().inBeats(),
                                      selected->getNoteNumber() });

            beginUndo (resizing ? "Resize MIDI note" : "Move MIDI notes");
            setAuditionNote (n->getNoteNumber());
            return;
        }

        dragMode = PRDragMode::marquee;
        marqueeAnchor = e.getPosition();
        marqueeBounds = {};
        marqueeAdditive = e.mods.isShiftDown();
        marqueeBaseSelection = marqueeAdditive ? getSelectedNotes() : juce::Array<tracktion::MidiNote*>();
        if (! marqueeAdditive)
            selectedNotes.clearQuick();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragMode == PRDragMode::laneSplitter)
        {
            int dy = e.y - splitterDragStartY;
            int newCc = juce::jlimit (40, 200, splitterStartCcH + dy);
            int newVel = juce::jlimit (40, 200, splitterStartVelH - dy);
            if (newCc + newVel > 280)
            {
                const int over = newCc + newVel - 280;
                if (dy >= 0)
                    newVel = juce::jmax (40, newVel - over);
                else
                    newCc = juce::jmax (40, newCc - over);
            }
            kCCLaneH = newCc;
            lanesSetByHand = true;
            kVelocityLaneH = newVel;
            resized();
            repaint();
            return;
        }

        if (! canEditMidiClip())
        {
            dragMode = PRDragMode::none;
            draggingNote = nullptr;
            return;
        }

        if (dragMode == PRDragMode::ccLane)
        {
            if (! e.mods.isRightButtonDown())
                applyCCValueAt (e.x, e.y, false);
            return;
        }

        if (dragMode == PRDragMode::velocity)
        {
            updateVelocityAt (e.x, e.y);
            return;
        }

        if (dragMode == PRDragMode::marquee)
        {
            marqueeBounds = juce::Rectangle<int>::leftTopRightBottom (
                juce::jmin (marqueeAnchor.x, e.x), juce::jmin (marqueeAnchor.y, e.y),
                juce::jmax (marqueeAnchor.x, e.x), juce::jmax (marqueeAnchor.y, e.y));

            updateMarqueeSelection();
            repaint();
            return;
        }

        if (draggingNote == nullptr) return;
        float beat = xToBeat (e.x);
        int   note = yToNote (e.y);

        if (resizing)
        {
            double minLen = juce::jmin (defaultNoteLength, snapInterval) * 0.5;
            double newLen = juce::jmax (minLen, (double)(beat - origStart));
            draggingNote->setStartAndLength (
                tracktion::BeatPosition::fromBeats (origStart),
                tracktion::BeatDuration::fromBeats (snapBeat (newLen)),
                &edit.getUndoManager());
        }
        else
        {
            const double dBeat = snapBeat (beat - dragBeat0);
            const int dNote = note - dragNote0;

            for (auto& state : dragNoteStates)
            {
                if (state.note == nullptr)
                    continue;

                state.note->setStartAndLength (
                    tracktion::BeatPosition::fromBeats (juce::jmax (0.0, state.start + dBeat)),
                    tracktion::BeatDuration::fromBeats (state.length),
                    &edit.getUndoManager());
                int to = juce::jlimit (0, 127, state.noteNumber + dNote);
                if (dNote != 0 && staysInScale())
                    to = keyAt (state.note->getStartBeat().inBeats()).nearest (to);
                state.note->setNoteNumber (to, &edit.getUndoManager());
            }
        }
        setAuditionNote (note);
        updateScrollRanges();
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        const bool didMoveOrResizeNotes = (dragMode == PRDragMode::notes && draggingNote != nullptr);

        if (dragMode == PRDragMode::marquee)
        {
            if (canEditMidiClip()
                && marqueeBounds.getWidth() < 4 && marqueeBounds.getHeight() < 4 && ! marqueeAdditive)
                addNoteAt (marqueeAnchor);

            marqueeBounds = {};
            marqueeBaseSelection.clearQuick();
            marqueeAdditive = false;
        }

        draggingNote = nullptr;
        resizing = false;
        dragMode = PRDragMode::none;
        dragNoteStates.clearQuick();
        lastCCPaintBeat = -1.0e9;
        updateRows();
        if (didMoveOrResizeNotes)
            notifyMidiContentChanged();
        repaint();
    }

    void updateVelocityAt (int x, int y)
    {
        if (! canEditMidiClip())
            return;

        auto va = velocityArea();
        float vel  = juce::jlimit (0.0f, 1.0f, (float) (va.getBottom() - y) / (float) juce::jmax (1, va.getHeight()));
        int velInt = (int) (vel * 127.0f);

        for (auto* n : midiClip.getSequence().getNotes())
        {
            float nx = beatToX (n->getStartBeat().inBeats());
            if (std::abs (nx - (float)x) < 8.0f)
            {
                n->setVelocity (velInt, &edit.getUndoManager());
                repaint();
                break;
            }
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        // Zoom with Ctrl held (Cmd on macOS). Otherwise sideways for a
        // trackpad's sideways swipe or Shift with a wheel, and up and down.
        if (e.mods.isCommandDown())
        {
            zoomBy (1.0 + w.deltaY * 0.15);
            return;
        }

        const float sideways = w.deltaX + (e.mods.isShiftDown() ? w.deltaY : 0.0f);
        const float vertical = e.mods.isShiftDown() ? 0.0f : w.deltaY;

        viewBeat = juce::jmax (0.0, viewBeat - sideways * 2.0);
        scrollY = juce::jlimit (0, juce::jmax (0, (int) rows.size() * kRowH - gridArea().getHeight()),
                                scrollY - (int) (vertical * 40.0f));
        updateScrollRanges();
        repaint();
    }

    /** A trackpad pinch zooms in time. */
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override
    {
        zoomBy (scaleFactor);
    }

    void zoomBy (double factor)
    {
        pxPerBeat = juce::jlimit (20.0, 400.0, pxPerBeat * factor);
        zoomSlider.setValue (pxPerBeat, juce::dontSendNotification);
        updateScrollRanges();
        repaint();
    }

    bool   snapEnabled = true;
    double snapInterval = 1.0;

private:
    static constexpr int kKeyW = 44;
    static constexpr int kRowH = 12;
    static constexpr int kToolbarH = 28;  // note-duration dropdown strip
    static constexpr int kHdrH = 24;      // beat ruler height
    static constexpr int kGridTop = kToolbarH + kHdrH;  // = 52, where note grid begins
    static constexpr int kBottomScrollH = 14;
    static constexpr int kSplitterH = 4;

    // Cutting or deleting the clip removes it from its track, and Tracktion can
    // free it before the views hear of the removal and close this editor. Holding
    // a reference keeps the clip (and midiClip below) valid until the editor goes.
    const tracktion::Clip::Ptr keepClipAlive;
    tracktion::MidiClip& midiClip;
    tracktion::Edit&     edit;
    ProjectData&         projectData;
    AudioEngineManager&  audioEngine;

    juce::TextButton detachBtn { "DETACH" }, scaleBtn, scoreBtn { "SCORE" };
    std::unique_ptr<ScoreEditor> score;   // made when it is first shown
    static constexpr const char* kScoreKey = "pianoRoll.score";
    juce::Rectangle<int> prPlayBounds, prStopBounds, prRecBounds;

    juce::ScrollBar hScroll { false }, vScroll { true };
    juce::ComboBox  ccTypeCombo;
    juce::ComboBox  noteDurationCombo;
    juce::Slider    zoomSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    int ccCustomNumber = 17;
    int kCCLaneH = 80;
    int kVelocityLaneH = 80;

    double defaultNoteLength = 1.0;  // beats; 1.0 = quarter note (1/4)

    double viewBeat = 0.0;
    int    scrollY  = 0;
    bool   notesShown = false, lanesSetByHand = false;
    double pxPerBeat = 80.0;

    double playheadBeat = 0.0;
    int    playheadX    = kKeyW;
    bool   followPlayback       = false;
    bool   followPlayheadInView = true;
    bool   followWasPlaying     = false;
    double followLastSeconds    = 0.0;
    double followViewBeat       = 0.0;

    juce::Rectangle<int> playheadStrip (int x) const
    {
        return { x - 1, kToolbarH, 4, juce::jmax (0, velocityArea().getBottom() - kToolbarH) };
    }

    PRDragMode dragMode = PRDragMode::none;
    tracktion::MidiNote* draggingNote  = nullptr;
    juce::Array<tracktion::MidiNote*> selectedNotes;
    juce::Array<tracktion::MidiNote*> marqueeBaseSelection;

    // Worked out once per paint (prepareSelectionForPaint), so drawing looks
    // up the selection instead of searching it per key row and per note.
    std::unordered_set<tracktion::MidiNote*> paintSelection;
    std::array<bool, 128> highlightedPitches {};
    juce::Rectangle<int> marqueeBounds;
    juce::Point<int> marqueeAnchor;
    bool marqueeAdditive = false;
    int    auditionNote = -1;
    bool resizing = false;
    float  dragBeat0 = 0;
    int    dragNote0 = 0;
    double origStart = 0, origLen = 0;
    int    origNote  = 0;

    juce::Array<DragNoteState> dragNoteStates;

    juce::Array<CopiedNote> noteClipboard;

    int    splitterDragStartY = 0;
    int    splitterStartCcH = 80;
    int    splitterStartVelH = 80;
    double lastCCPaintBeat = -1.0e9;

    /** The lanes under the notes give way in a low panel, so that the notes keep most of it. */
    int laneH (int full) const noexcept
    {
        return lanesSetByHand ? full : juce::jlimit (juce::jmin (40, full), full, (getHeight() - kGridTop - kSplitterH - kBottomScrollH) * 22 / 100);
    }
    int bottomStackH() const noexcept { return laneH (kCCLaneH) + kSplitterH + laneH (kVelocityLaneH) + kBottomScrollH; }

    juce::Rectangle<int> gridArea() const
    {
        const int stack = bottomStackH();
        const int h = juce::jmax (40, getHeight() - kGridTop - stack);
        return { kKeyW, kGridTop, getWidth() - kKeyW - 14, h };
    }

    juce::Rectangle<int> ccLaneArea() const
    {
        auto g = gridArea();
        return { g.getX(), g.getBottom(), g.getWidth(), laneH (kCCLaneH) };
    }

    juce::Rectangle<int> laneSplitterArea() const
    {
        auto c = ccLaneArea();
        return { c.getX(), c.getBottom(), c.getWidth(), kSplitterH };
    }

    juce::Rectangle<int> velocityArea() const
    {
        auto s = laneSplitterArea();
        return { s.getX(), s.getBottom(), s.getWidth(), laneH (kVelocityLaneH) };
    }

    void syncCCSelectorFromClipState()
    {
        const int v = (int) midiClip.state.getProperty (IDs::pianoRollCC, 1);
        if (v == -1)
            ccTypeCombo.setSelectedId (1, juce::dontSendNotification);
        else if (v == 1)  ccTypeCombo.setSelectedId (2, juce::dontSendNotification);
        else if (v == 7)  ccTypeCombo.setSelectedId (3, juce::dontSendNotification);
        else if (v == 10) ccTypeCombo.setSelectedId (4, juce::dontSendNotification);
        else if (v == 11) ccTypeCombo.setSelectedId (5, juce::dontSendNotification);
        else if (v == 64) ccTypeCombo.setSelectedId (6, juce::dontSendNotification);
        else
        {
            ccCustomNumber = v;
            ccTypeCombo.setSelectedId (7, juce::dontSendNotification);
        }
    }

    int activeControllerType() const noexcept
    {
        const int stored = (int) midiClip.state.getProperty (IDs::pianoRollCC, 1);
        if (stored == -1)
            return tracktion::MidiControllerEvent::pitchWheelType;
        return stored;
    }

    bool isPitchMode() const noexcept { return (int) midiClip.state.getProperty (IDs::pianoRollCC, 1) == -1; }

    float ccValueToY (juce::Rectangle<int> ca, int rawValue) const
    {
        // Tracktion keeps every controller in 14 bits, as the pitch wheel has.
        const float n = juce::jlimit (0.0f, 1.0f, isPitchMode() ? (float) rawValue / 16383.0f : (float) (rawValue >> 7) / 127.0f);
        return (float) ca.getBottom() - 2.0f - n * (float) (ca.getHeight() - 4);
    }

    int yToCCValue (juce::Rectangle<int> ca, int y) const
    {
        const float t = juce::jlimit (0.0f, 1.0f,
                                    ((float) ca.getBottom() - (float) y) / (float) juce::jmax (1, ca.getHeight() - 4));
        if (isPitchMode())
            return (int) std::lround (t * 16383.0);
        return (int) std::lround (t * 127.0) << 7;
    }

    void applyCCValueAt (int x, int y, bool force)
    {
        if (! canEditMidiClip())
            return;

        auto ca = ccLaneArea();
        const double b = snapPlace ((double) xToBeat (x));
        if (! force && std::abs (b - lastCCPaintBeat) < 1.0e-7)
            return;

        const int v = yToCCValue (ca, y);
        auto& seq = midiClip.getSequence();
        auto* um = &edit.getUndoManager();
        const int type = activeControllerType();
        if (! force)                             // what the mouse passed over is drawn anew
            seq.removeControllersBetween (type, tracktion::BeatPosition::fromBeats (juce::jmin (b, lastCCPaintBeat) + (b > lastCCPaintBeat ? 1.0e-4 : -1.0e-4)),
                                          tracktion::BeatPosition::fromBeats (juce::jmax (b, lastCCPaintBeat) - 1.0e-4), um);
        tracktion::MidiControllerEvent* here = nullptr;
        for (auto* e : seq.getControllerEvents())
            if (e->getType() == type && std::abs (e->getBeatPosition().inBeats() - b) < 1.0e-4) here = e;
        if (here != nullptr) here->setControllerValue (v, um);
        else                 seq.addControllerEvent (tracktion::BeatPosition::fromBeats (b), type, v, um);
        lastCCPaintBeat = b;
        updateScrollRanges();
        repaint();
    }

    void tryRemoveCCEventAt (const juce::MouseEvent& e)
    {
        if (! canEditMidiClip())
            return;

        auto ca = ccLaneArea();
        const int ctype = activeControllerType();
        tracktion::MidiControllerEvent* hit = nullptr;
        float bestD = 1.0e9f;
        auto& seq = midiClip.getSequence();

        for (auto* ev : seq.getControllerEvents())
        {
            if (ev->getType() != ctype) continue;
            const float px = beatToX (ev->getBeatPosition().inBeats());
            const float py = ccValueToY (ca, ev->getControllerValue());
            const float d = std::hypot (px - (float) e.x, py - (float) e.y);
            if (d < 10.0f && d < bestD)
            {
                bestD = d;
                hit = ev;
            }
        }

        if (hit != nullptr)
        {
            seq.removeControllerEvent (*hit, &edit.getUndoManager());
            repaint();
        }
    }

    void drawCCLane (juce::Graphics& g, juce::Rectangle<int> ca)
    {
        g.setColour (Theme::bgBase.darker (0.08f));
        g.fillRect (ca);
        g.setColour (Theme::border.withAlpha (0.35f));
        g.drawRoundedRectangle (ca.toFloat().reduced (0.5f), 2.0f, 1.0f);

        const int ctype = activeControllerType();
        juce::Array<tracktion::MidiControllerEvent*> evs;
        for (auto* ev : midiClip.getSequence().getControllerEvents())
            if (ev->getType() == ctype)
                evs.add (ev);

        std::sort (evs.begin(), evs.end(),
                   [] (tracktion::MidiControllerEvent* a, tracktion::MidiControllerEvent* b) {
                       return a->getBeatPosition().inBeats() < b->getBeatPosition().inBeats();
                   });

        const int refVal = isPitchMode() ? 8192 : 64 << 7;
        g.setColour (Theme::border.withAlpha (0.25f));
        const float refY = ccValueToY (ca, refVal);
        g.drawHorizontalLine ((int) refY, (float) ca.getX(), (float) ca.getRight());

        if (! evs.isEmpty())
        {
            juce::Path path;
            bool first = true;
            float prevY = 0;

            for (auto* ev : evs)
            {
                const float x = beatToX (ev->getBeatPosition().inBeats());
                const float y = ccValueToY (ca, ev->getControllerValue());
                if (x < (float) ca.getX() - 4.0f || x > (float) ca.getRight() + 4.0f)
                    continue;

                if (first)
                {
                    path.startNewSubPath (x, y);
                    first = false;
                    prevY = y;
                }
                else if (isPitchMode())
                {
                    path.lineTo (x, y);
                    prevY = y;
                }
                else
                {
                    path.lineTo (x, prevY);
                    path.lineTo (x, y);
                    prevY = y;
                }
            }

            if (! path.isEmpty())
            {
                g.setColour (Theme::active.withAlpha (0.72f));
                g.strokePath (path, juce::PathStrokeType (1.6f));
            }

            g.setColour (Theme::active.withAlpha (0.95f));
            for (auto* ev : evs)
            {
                const float x = beatToX (ev->getBeatPosition().inBeats());
                const float y = ccValueToY (ca, ev->getControllerValue());
                if (x < (float) ca.getX() - 4.0f || x > (float) ca.getRight() + 4.0f)
                    continue;
                g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
            }
        }

        auto sp = laneSplitterArea();
        g.setColour (Theme::border.withAlpha (0.45f));
        g.fillRect (sp);
        g.setColour (Theme::textMuted.withAlpha (0.35f));
        g.drawHorizontalLine (sp.getCentreY(), (float) sp.getX() + 6.0f, (float) sp.getRight() - 6.0f);
    }

    double visibleBeats() const { return gridArea().getWidth() / pxPerBeat; }

    double clipLengthBeats() const
    {
        auto& ts = edit.tempoSequence;
        auto  t  = midiClip.getPosition().getLength();
        return ts.toBeats (midiClip.getPosition().getStart() + t).inBeats()
             - ts.toBeats (midiClip.getPosition().getStart()).inBeats();
    }

    double contentBeats() const
    {
        double mx = clipLengthBeats();
        for (auto* n : midiClip.getSequence().getNotes())
            mx = juce::jmax (mx, n->getEndBeat().inBeats());

        const int ctype = activeControllerType();
        for (auto* ev : midiClip.getSequence().getControllerEvents())
            if (ev->getType() == ctype)
                mx = juce::jmax (mx, ev->getBeatPosition().inBeats());

        return mx + 4.0;
    }

    float beatToX (double beat) const { return (float)kKeyW + (float)((beat - viewBeat) * pxPerBeat); }
    float xToBeat (int x)       const { return (float)((x - kKeyW) / pxPerBeat + viewBeat); }
    int   noteToY (int note)    const { return kGridTop + rowOf[(size_t) note] * kRowH - scrollY; }
    int   yToNote (int y)       const { return rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, (y - kGridTop + scrollY) / kRowH)]; }
    double snapBeat (double b)  const
    {
        if (! snapEnabled) return b;
        return std::round (b / snapInterval) * snapInterval;
    }

    /** A place in the clip on the song's grid: a clip need not start on a line. */
    double snapPlace (double b) const
    {
        if (! snapEnabled || snapInterval <= 0.0) return b;
        const double origin = songBeatOf (0.0);
        b = snapBeat (origin + b) - origin;
        while (b < -1.0e-6) b += snapInterval;
        return juce::jmax (0.0, b);
    }

    double snapBeatForInsert (double b) const
    {
        if (! snapEnabled || snapInterval <= 0.0)
            return b;

        constexpr double epsilon = 1.0e-6;
        const double origin = songBeatOf (0.0);
        return juce::jmax (0.0, std::floor ((origin + b + epsilon) / snapInterval) * snapInterval - origin);
    }

    juce::Rectangle<float> noteRect (tracktion::MidiNote* n, juce::Rectangle<int>) const
    {
        float x = beatToX (n->getStartBeat().inBeats());
        float y = (float) noteToY (n->getNoteNumber());
        float w = juce::jmax (3.0f, (float)(n->getLengthBeats().inBeats() * pxPerBeat) - 1.0f);
        return { x, y + 1.0f, w, (float) kRowH - 2.0f };
    }

    tracktion::MidiNote* getNoteAt (juce::Point<int> p) const
    {
        auto ga = gridArea();
        for (auto* n : midiClip.getSequence().getNotes())
            if (noteRect (n, ga).contains (p.toFloat()))
                return n;

        return nullptr;
    }

    /** The selection without notes that are no longer in the clip (undo,
        delete) or listed twice. */
    juce::Array<tracktion::MidiNote*> getSelectedNotes()
    {
        const auto& notes = midiClip.getSequence().getNotes();
        const std::unordered_set<tracktion::MidiNote*> inClip (notes.begin(), notes.end());
        std::unordered_set<tracktion::MidiNote*> seen;

        juce::Array<tracktion::MidiNote*> valid;
        for (auto* selected : selectedNotes)
            if (selected != nullptr && inClip.count (selected) > 0 && seen.insert (selected).second)
                valid.add (selected);

        selectedNotes = valid;
        return valid;
    }

    void prepareSelectionForPaint()
    {
        paintSelection.clear();
        highlightedPitches.fill (false);

        for (auto* n : getSelectedNotes())
        {
            paintSelection.insert (n);
            highlightedPitches[(size_t) juce::jlimit (0, 127, n->getNoteNumber())] = true;
        }

        if (juce::isPositiveAndBelow (auditionNote, 128))
            highlightedPitches[(size_t) auditionNote] = true;
    }

    bool isSelected (tracktion::MidiNote* note)
    {
        if (note == nullptr)
            return false;

        return getSelectedNotes().contains (note);
    }

    void clearSelection()
    {
        if (selectedNotes.isEmpty())
            return;

        selectedNotes.clearQuick();
        repaint();
    }

    void selectOnly (tracktion::MidiNote* note)
    {
        selectedNotes.clearQuick();
        if (note != nullptr)
            selectedNotes.add (note);
        repaint();
    }

    void addToSelection (tracktion::MidiNote* note)
    {
        if (note != nullptr)
            selectedNotes.addIfNotAlreadyThere (note);
        repaint();
    }

    void toggleSelected (tracktion::MidiNote* note)
    {
        if (note == nullptr)
            return;

        if (selectedNotes.contains (note))
            selectedNotes.removeFirstMatchingValue (note);
        else
            selectedNotes.add (note);

        repaint();
    }

    void selectAllNotes()
    {
        selectedNotes.clearQuick();
        for (auto* n : midiClip.getSequence().getNotes())
            selectedNotes.addIfNotAlreadyThere (n);
        repaint();
    }

    void beginUndo (const juce::String& name)
    {
        Aerion::UndoStep::begin (edit.getUndoManager(), name);
    }

    void setAuditionNote (int note)
    {
        auditionNote = juce::jlimit (0, 127, note);
        repaint();

        juce::Component::SafePointer<PianoRollEditor> safe (this);
        juce::Timer::callAfterDelay (140, [safe, note]
        {
            if (safe != nullptr && safe->auditionNote == note)
            {
                safe->auditionNote = -1;
                safe->repaint();
            }
        });
    }

    tracktion::MidiNote* findRecentlyAddedNote (int note, double start, double length)
    {
        tracktion::MidiNote* best = nullptr;
        double bestDelta = 1.0e9;

        for (auto* n : midiClip.getSequence().getNotes())
        {
            if (n == nullptr || n->getNoteNumber() != note)
                continue;

            const double delta = std::abs (n->getStartBeat().inBeats() - start)
                               + std::abs (n->getLengthBeats().inBeats() - length);
            if (delta < bestDelta)
            {
                best = n;
                bestDelta = delta;
            }
        }

        return best;
    }

    tracktion::MidiNote* addNoteAt (juce::Point<int> pos)
    {
        if (! canEditMidiClip())
            return nullptr;

        if (! gridArea().contains (pos))
            return nullptr;

        const double snapped = snapBeatForInsert (xToBeat (pos.x));
        const int note = staysInScale() ? keyAt (snapped).nearest (yToNote (pos.y)) : yToNote (pos.y);

        beginUndo ("Add MIDI note");
        midiClip.getSequence().addNote (note,
            tracktion::BeatPosition::fromBeats (snapped),
            tracktion::BeatDuration::fromBeats (defaultNoteLength),
            100, 0, &edit.getUndoManager());

        auto* added = findRecentlyAddedNote (note, snapped, defaultNoteLength);
        selectOnly (added);
        setAuditionNote (note);
        updateScrollRanges();
        notifyMidiContentChanged();
        return added;
    }

    void updateMarqueeSelection()
    {
        const auto selectionRect = marqueeBounds.getIntersection (gridArea()).toFloat();
        selectedNotes = marqueeBaseSelection;

        if (selectionRect.isEmpty())
            return;

        auto ga = gridArea();
        for (auto* n : midiClip.getSequence().getNotes())
            if (n != nullptr && noteRect (n, ga).intersects (selectionRect))
                selectedNotes.addIfNotAlreadyThere (n);

        getSelectedNotes();
    }

    /** The project's grid, or with the adaptive grid the step for this zoom. */
    void syncSnapInterval()
    {
        auto& tree = projectData.getProjectTree();
        snapInterval = (bool) tree.getProperty (IDs::snapAdaptive, false)
                         ? Aerion::Grid::adaptiveStep (pxPerBeat)
                         : (double) tree.getProperty (IDs::snapInterval, 1.0);
    }

    void updateScrollRanges()
    {
        syncSnapInterval();
        double total = contentBeats();
        hScroll.setRangeLimits (0.0, total);
        hScroll.setCurrentRange (viewBeat, visibleBeats(), juce::dontSendNotification);
        int totalH = (int) rows.size() * kRowH;
        int visH   = gridArea().getHeight();
        vScroll.setRangeLimits (0, totalH);
        vScroll.setCurrentRange (scrollY, visH, juce::dontSendNotification);
    }

    void drawToolbar (juce::Graphics& g)
    {
        g.setColour (Theme::bgPanel.darker (0.05f));
        g.fillRect (0, 0, getWidth(), kToolbarH);
        g.setColour (Theme::border.withAlpha (0.3f));
        g.drawHorizontalLine (kToolbarH, 0.0f, (float) getWidth());

        // Transport pills (drawn after toolbar background)
        const int tBtnX0 = kKeyW + 290;
        const int tBtnY  = (kToolbarH - 20) / 2;
        const int tBtnW  = 38, tBtnH = 20, tGap = 4;
        prStopBounds = { tBtnX0,              tBtnY, tBtnW, tBtnH };
        prPlayBounds = { tBtnX0 + tBtnW+tGap, tBtnY, tBtnW, tBtnH };
        prRecBounds  = { tBtnX0 + (tBtnW+tGap)*2, tBtnY, tBtnW, tBtnH };

        bool playing   = audioEngine.isPlaying();
        bool recording = audioEngine.isRecording();

        ::drawPill (g, prStopBounds, "STOP", isStopLit(), Theme::active);
        ::drawPill (g, prPlayBounds, "PLAY", playing,   Theme::active);
        ::drawPill (g, prRecBounds,  "REC",  recording, Theme::recordRed);
    }

public:
    /** A beat of the song, where it is in the clip, and its number in the Timeline's ruler. */
    struct BeatLine { double clipBeat; int bar, beat; };

    /** The beats in view. */
    std::vector<BeatLine> getBeatLines() const
    {
        std::vector<BeatLine> lines;
        auto& ts = edit.tempoSequence;
        const double origin = songBeatOf (0.0), from = origin + viewBeat, to = from + visibleBeats() + 1.0;
        auto at = [&ts] (int bar, int beat)
        {
            tracktion::tempo::BarsAndBeats bb;
            bb.bars = bar;
            bb.beats = tracktion::BeatDuration::fromBeats ((double) beat);
            return ts.toBeats (bb).inBeats();
        };
        for (int bar = juce::jmax (0, (int) ts.toBarsAndBeats (ts.toTime (tracktion::BeatPosition::fromBeats (from))).bars);; ++bar)
        {
            const double start = at (bar, 0);
            if (start > to) break;
            const int beats = juce::jmax (1, (int) ts.getTimeSigAt (tracktion::BeatPosition::fromBeats (start + 1.0e-6)).numerator);
            for (int beat = 0; beat < beats; ++beat)
                if (const double b = beat == 0 ? start : at (bar, beat); b >= from - 1.0e-6 && b <= to)
                    lines.push_back ({ b - origin, bar + 1, beat + 1 });
        }
        return lines;
    }

private:
    void drawGrid (juce::Graphics& g, juce::Rectangle<int> ga)
    {
        drawToolbar (g);

        // Row backgrounds
        for (int note : rows)
        {
            int y = noteToY (note);
            if (y + kRowH < ga.getY() || y > ga.getBottom()) continue;
            bool black = isBlackKey (note);
            g.setColour (black ? Theme::bgBase.darker (0.25f) : Theme::bgPanel.withAlpha (0.35f));
            g.fillRect (ga.getX(), y, ga.getWidth(), kRowH - 1);

            if (highlightedPitches[(size_t) note])
            {
                g.setColour (Theme::active.withAlpha (0.10f));
                g.fillRect (ga.getX(), y, ga.getWidth(), kRowH - 1);
            }

            if (note % 12 == 0)
            {
                g.setColour (Theme::border.withAlpha (0.6f));
                g.drawLine ((float) ga.getX(), (float) y, (float) ga.getRight(), (float) y, 1.0f);
            }
        }

        if (usesScale && (scaleView.highlight || scaleView.chords))
            drawScale (g, ga);

        // Ruler + beat lines
        g.setColour (Theme::bgPanel.darker (0.3f));
        g.fillRect (kKeyW, kToolbarH, getWidth() - kKeyW, kHdrH);

        const double origin = songBeatOf (0.0);
        const double lastBeat = viewBeat + visibleBeats() + 1.0;

        if (snapEnabled && snapInterval > 0.0)
        {
            // Draw the active snap grid separately from beat/bar lines. If a value
            // such as 1/128 is too dense at the current zoom, draw the closest
            // visible multiple and let zoom reveal the exact smaller divisions.
            double visibleSnapStep = snapInterval;
            while (visibleSnapStep * pxPerBeat < 4.0)
                visibleSnapStep *= 2.0;

            const double firstSnap = std::floor ((origin + viewBeat) / visibleSnapStep) * visibleSnapStep;
            for (double b = firstSnap; b <= origin + lastBeat; b += visibleSnapStep)
            {
                const float x = beatToX (b - origin);
                if (x < ga.getX() || x > ga.getRight())
                    continue;

                const bool isBeat = std::abs (b - std::round (b)) < 0.0001;
                if (isBeat)
                    continue; // Beat lines are drawn stronger below.

                g.setColour (Theme::border.brighter (0.35f)
                                 .withAlpha (visibleSnapStep == snapInterval ? 0.34f : 0.24f));
                g.drawLine (x, (float) kGridTop, x, (float) ga.getBottom(), 1.0f);
            }
        }

        float labelsFrom = 0.0f;   // where the last bar number ends
        for (auto& line : getBeatLines())
        {
            const float x = beatToX (line.clipBeat);
            if (x < ga.getX() || x > ga.getRight()) continue;

            const bool isBar = line.beat == 1;
            g.setColour (isBar ? Theme::border.brighter (0.2f) : Theme::border);
            g.drawLine (x, (float) kGridTop, x, (float) ga.getBottom(), 1.0f);
            if (x < labelsFrom || (! isBar && pxPerBeat < 30.0))
                continue;
            g.setColour (isBar ? Theme::textMain : Theme::textMuted);
            g.setFont (isBar ? Theme::uiSize (10.0f).boldened() : Theme::uiSize (9.0f));
            g.drawText (juce::String (line.bar) + "." + juce::String (line.beat), (int) x + 3, kToolbarH + 5, 36, 14, juce::Justification::left);
            labelsFrom = x + 30.0f;
        }
        g.setColour (Theme::border);
        g.drawLine ((float) kKeyW, (float) kGridTop, (float) kKeyW, (float) ga.getBottom());
    }

    void drawVelocityLane (juce::Graphics& g, juce::Rectangle<int> va)
    {
        g.setColour (Theme::bgBase.darker (0.1f));
        g.fillRect (va);
        g.setColour (Theme::border);
        g.drawHorizontalLine (va.getY(), (float) va.getX(), (float) va.getRight());
        
        g.setColour (Theme::active.withAlpha (0.6f));
        for (auto* n : midiClip.getSequence().getNotes())
        {
            float x = beatToX (n->getStartBeat().inBeats());
            if (x < (float) va.getX() || x > (float) va.getRight()) continue;
            
            float h = (n->getVelocity() / 127.0f) * (float) va.getHeight();
            g.fillRect (x - 2.0f, (float) va.getBottom() - h, 4.0f, h);
            g.fillEllipse (x - 3.0f, (float) va.getBottom() - h - 3.0f, 6.0f, 6.0f);
        }
    }

    void drawNotes (juce::Graphics& g, juce::Rectangle<int> ga)
    {
        for (auto* n : midiClip.getSequence().getNotes())
        {
            auto r = noteRect (n, ga);
            if (r.getRight() < (float) ga.getX() || r.getX() > (float) ga.getRight()) continue;
            if (r.getBottom() < (float) ga.getY() || r.getY() > (float) ga.getBottom()) continue;
            const bool selected = paintSelection.count (n) > 0;
            auto col = selected ? Theme::active.brighter (0.45f)
                                : (n == draggingNote) ? Theme::active.brighter (0.3f) : Theme::active;
            g.setColour (col);
            g.fillRoundedRectangle (r, 2.0f);
            g.setColour (selected ? juce::Colours::white.withAlpha (0.85f) : col.darker (0.4f));
            g.drawRoundedRectangle (r, 2.0f, selected ? 1.6f : 1.0f);
            if (r.getWidth() > 18.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.75f));
                g.setFont (Theme::uiSize (8.5f));
                g.drawText (noteName (n->getNoteNumber()), r.getX() + 3, r.getY(), (int) r.getWidth(), kRowH, juce::Justification::centredLeft);
            }
        }

        if (dragMode == PRDragMode::marquee && ! marqueeBounds.isEmpty())
        {
            auto r = marqueeBounds.getIntersection (ga).toFloat();
            g.setColour (Theme::active.withAlpha (0.12f));
            g.fillRect (r);
            g.setColour (Theme::active.withAlpha (0.75f));
            g.drawRect (r, 1.0f);
        }
    }

    void drawPianoKeys (juce::Graphics& g)
    {
        // The keys end where the note grid ends; below them, beside the
        // controller and velocity lanes, the column is left empty.
        const auto ga = gridArea();
        g.setColour (Theme::bgPanel);
        g.fillRect (0, ga.getBottom(), kKeyW, getHeight() - ga.getBottom());
        g.setColour (Theme::surface);
        g.fillRect (0, kGridTop, kKeyW, ga.getHeight());

        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (0, kGridTop, kKeyW + 2, ga.getHeight());

        for (int note : rows)
        {
            int y = noteToY (note);
            if (y + kRowH < kGridTop || y > ga.getBottom()) continue;
            bool black = isBlackKey (note);
            const bool selectedPitch = highlightedPitches[(size_t) note];

            if (!black)
            {
                g.setColour (selectedPitch ? Theme::active : juce::Colours::white.withAlpha (0.88f));
                g.fillRect (1, y + 1, kKeyW - 3, kRowH - 2);
                g.setColour (Theme::border.withAlpha (0.4f));
                g.drawRect (1, y + 1, kKeyW - 3, kRowH - 2);
                if (note % 12 == 0)
                {
                    g.setColour (selectedPitch ? juce::Colours::black : juce::Colour (0xbf080a0e));
                    g.setFont (Theme::uiSize (9.0f));
                    g.drawText ("C" + juce::String (note / 12 - 1), 3, y + 2, kKeyW - 8, kRowH - 4, juce::Justification::left);
                }
            }
            else
            {
                g.setColour (selectedPitch ? Theme::active : juce::Colour (0xff1a1a1a));
                g.fillRect (1, y + 1, kKeyW * 2 / 3, kRowH - 1);
            }
        }
        g.setColour (Theme::border);
        g.drawLine ((float) kKeyW, (float) kGridTop, (float) kKeyW, (float) ga.getBottom(), 1.5f);
    }

    static bool isBlackKey (int note) noexcept
    {
        int n = note % 12;
        return (n == 1 || n == 3 || n == 6 || n == 8 || n == 10);
    }

    static juce::String noteName (int note)
    {
        const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        return juce::String (names[note % 12]) + juce::String (note / 12 - 1);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollEditor)
};

/** Tells an open Piano Roll that its clip is gone: deleted itself, or with its
    track or folder. Moving the track also takes it out of the project for a
    moment, so that is looked at once the move is over. */
class PianoRollClipWatch : private juce::ValueTree::Listener,
                           private juce::AsyncUpdater
{
public:
    /** `onGone` may delete this object. */
    PianoRollClipWatch (tracktion::Clip& c, std::function<void()> gone)
        : clip (&c), track (c.getTrack()), editState (c.edit.state), state (c.state), onGone (std::move (gone))
    {
        state.addListener (this);
    }

    ~PianoRollClipWatch() override
    {
        cancelPendingUpdate();
        state.removeListener (this);
    }

private:
    void valueTreeParentChanged (juce::ValueTree& tree) override
    {
        if (tree != state)
            return;
        if (state.getParent().isValid())
            triggerAsyncUpdate();
        else
            tellOwner();   // now, while the clip object is still valid
    }

    void handleAsyncUpdate() override
    {
        if (state.isAChildOf (editState))
            track = clip->getTrack();
        else
            tellOwner();
    }

    void tellOwner()
    {
        auto callback = onGone;
        callback();
    }

    // Held until the owner has closed its editor, which refers to both.
    tracktion::Clip::Ptr clip;
    tracktion::Track::Ptr track;
    juce::ValueTree editState, state;
    std::function<void()> onGone;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollClipWatch)
};

/** A clip's Piano Roll in its own window. MainComponent owns it and deletes
    it when `onClose` asks, when its clip goes, and with the project. */
class PianoRollWindow : public Aerion::PanelWindow,
                        private juce::ValueTree::Listener
{
public:
    PianoRollWindow (tracktion::MidiClip& clip, tracktion::Edit& edit,
                     ProjectData& pd, AudioEngineManager& ae)
        : PanelWindow (titleFor (clip.getName()), ae.getUserSettings(), "pianoRoll.window"),
          clipState (clip.state), midiClip (&clip), audioEngine (ae)
    {
        clipState.addListener (this);
        editor.reset (new PianoRollEditor (clip, edit, pd, ae));
        editor->showsDockButton();
        followPlayback = isFollowPlaybackOn (ae);
        editor->setFollowPlayback (followPlayback);
        setContentNonOwned (editor.get(), false);
        setResizeLimits (560, 320, 8000, 6000);
        place (960, 560);
        editor->grabKeyboardFocus();
    }

    ~PianoRollWindow() override
    {
        clipState.removeListener (this);
        clearContentComponent();
    }

    /** The clip shown, or nullptr once it has been deleted. */
    tracktion::MidiClip* getClip() const noexcept   { return editor != nullptr ? midiClip : nullptr; }
    PianoRollEditor* getEditor() const noexcept     { return editor.get(); }

private:
    static juce::String titleFor (const juce::String& clipName)   { return clipName + "   -   Piano Roll"; }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i) override
    {
        if (v == clipState && i == tracktion::IDs::name)
            setName (titleFor (v[i].toString()));
    }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override {}
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override {}
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override {}

    void clipGone()
    {
        if (closing)
            return;

        closing = true;

        // Release the editor while the clip and its track are still alive.
        clearContentComponent();
        editor.reset();
        setVisible (false);

        closeButtonPressed();   // the owner deletes this window, later
    }

    void onDisplayFrame()
    {
        if (editor == nullptr || ! isShowing())
            return;

        const bool follow = isFollowPlaybackOn (audioEngine);
        if (follow != followPlayback)
        {
            followPlayback = follow;
            editor->setFollowPlayback (follow);
        }

        editor->updatePlayhead (audioEngine.getTransportPosition(), audioEngine.isPlaying());
    }

    juce::ValueTree clipState;
    tracktion::MidiClip* midiClip = nullptr;
    AudioEngineManager& audioEngine;
    PianoRollClipWatch clipWatch { *midiClip, [this] { clipGone(); } };
    std::unique_ptr<PianoRollEditor> editor;
    bool closing = false;
    bool followPlayback = true;
    juce::VBlankAttachment displayClock { this, [this] (double) { onDisplayFrame(); } };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollWindow)
};
