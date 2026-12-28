#pragma once

// The chord lane under the Timeline's ruler: drawing, selecting, moving,
// copying and hearing chords, and the picker that names them. The Timeline owns
// the space and passes the mouse on.
//
// A chord is a marker clip whose name is its value ("F#m7b5/E"); parseChord
// reads it. Being clips, chords stay on their bars when the tempo changes.

#include "../AudioEngine.h"
#include "../AI/AudioAnalysis.h"
#include "../UI/ThemeTokens.h"

//==============================================================================
/** Root, type and bass to click, or a name to type. The key's own chords come first. */
class ChordPicker : public juce::Component
{
public:
    /** Every choice, at once: the chord changes while the picker is open. */
    std::function<void (const juce::String&)> onChange;

    ChordPicker (const juce::String& name, AudioEngineManager::ProjectKey projectKey) : key (projectKey)
    {
        chord = Aerion::AI::Analysis::parseChord (name).value_or (none());
        addAndMakeVisible (text);
        text.setTitle ("Chord name");
        text.setFont (Theme::uiSize (15.0f));
        text.setInputRestrictions (24);
        text.setJustification (juce::Justification::centredLeft);
        text.setText (name, false);
        text.setSelectAllWhenFocused (true);
        text.onReturnKey = [this] { typed(); close(); };
        text.onFocusLost = [this] { typed(); };
        text.onEscapeKey = [this] { text.setText (sent, false); close(); };
        sent = name;
        setSize (kW, layOut());
    }

    void resized() override   { text.setBounds (kPad, kPad, getWidth() - 2 * kPad, 26); }

    void parentHierarchyChanged() override
    {
        if (isShowing())
            text.grabKeyboardFocus();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
        g.setColour (Theme::textMuted);
        for (auto& [title, y] : titles)
            g.drawText (title, kPad, y, getWidth() - 2 * kPad, 14, juce::Justification::centredLeft, false);

        g.setFont (Theme::uiSize (11.0f));
        for (size_t i = 0; i < cells.size(); ++i)
        {
            const auto& c = cells[i];
            const bool on = isOn (c);
            const auto r = c.area.toFloat().reduced (1.0f);
            g.setColour (on ? Theme::active : (int) i == hover ? Theme::surface.brighter (0.12f) : Theme::surface);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (on ? Theme::textOn (Theme::active) : Theme::textMain);
            g.drawFittedText (c.text, c.area.reduced (2, 0), juce::Justification::centred, 1, 0.8f);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override   { setHover (cellAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override     { setHover (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = cellAt (e.getPosition());
        if (i < 0)
            return;
        const auto& c = cells[(size_t) i];
        if (c.kind == Kind::whole)
            chord = c.chord;
        else
        {
            if (! chord.isChord())
                chord.root = 0;
            if (c.kind == Kind::root)
            {
                // The bass keeps its distance: C/E becomes D/F#.
                if (chord.bass >= 0)
                    chord.bass = (chord.bass + c.value - chord.root + 12) % 12;
                chord.root = c.value;
            }
            else if (c.kind == Kind::type)
                chord.quality = (Aerion::AI::Analysis::ChordQuality) c.value;
            else
                chord.bass = c.value == chord.root ? -1 : c.value;
        }
        send (Aerion::AI::Analysis::chordName (chord));
        text.setText (sent, false);
        repaint();
    }

private:
    enum class Kind { whole, root, type, bass };
    struct Cell { Kind kind; int value; Aerion::AI::Analysis::ChordSegment chord; juce::String text; juce::Rectangle<int> area; };
    static constexpr int kW = 372, kPad = 10;

    static Aerion::AI::Analysis::ChordSegment none()   { Aerion::AI::Analysis::ChordSegment c; c.root = 0; return c; }

    void typed()
    {
        const auto name = text.getText().trim();
        if (name.isEmpty() || name == sent)
            return;
        if (const auto read = Aerion::AI::Analysis::parseChord (name))
            chord = *read;
        send (name);
        repaint();
    }

    void send (const juce::String& name)
    {
        sent = name;
        if (onChange)
            onChange (name);
    }

    void close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    bool isOn (const Cell& c) const
    {
        switch (c.kind)
        {
            case Kind::whole: return chord.sameChord (c.chord);
            case Kind::root:  return chord.root == c.value;
            case Kind::type:  return chord.isChord() && (int) chord.quality == c.value;
            case Kind::bass:  return chord.isChord() && (chord.bass < 0 ? chord.root : chord.bass) == c.value;
        }
        return false;
    }

    int cellAt (juce::Point<int> p) const
    {
        for (size_t i = 0; i < cells.size(); ++i)
            if (cells[i].area.contains (p))
                return (int) i;
        return -1;
    }

    void setHover (int i)   { if (std::exchange (hover, i) != i) repaint(); }

    /** Places every cell and returns the height needed. */
    int layOut()
    {
        int y = kPad + 26 + 8;
        auto rows = [&] (const juce::String& title, std::vector<Cell> list, int columns)
        {
            titles.push_back ({ title, y });
            y += 16;
            const int w = (kW - 2 * kPad) / columns;
            for (size_t i = 0; i < list.size(); ++i)
            {
                list[i].area = { kPad + (int) i % columns * w, y + (int) i / columns * 24, w, 24 };
                cells.push_back (list[i]);
            }
            y += ((int) list.size() + columns - 1) / columns * 24 + 6;
        };

        std::vector<Cell> own;
        for (bool sevenths : { false, true })
            for (const auto& c : Aerion::AI::Analysis::chordsOfKey (key.root, key.minor, sevenths))
                own.push_back ({ Kind::whole, 0, c, Aerion::AI::Analysis::chordName (c), {} });
        rows ("CHORDS OF " + Aerion::AI::Analysis::keyName (key.root, key.minor).toUpperCase(), own, 7);

        std::vector<Cell> roots, types, basses;
        for (int i = 0; i < 12; ++i)
        {
            roots.push_back  ({ Kind::root, i, {}, Aerion::AI::Analysis::chordName (i, false), {} });
            basses.push_back ({ Kind::bass, i, {}, Aerion::AI::Analysis::chordName (i, false), {} });
        }
        for (int i = 0; i < Aerion::AI::Analysis::numChordQualities; ++i)
        {
            const auto suffix = Aerion::AI::Analysis::chordSuffix ((Aerion::AI::Analysis::ChordQuality) i);
            types.push_back ({ Kind::type, i, {}, suffix.isEmpty() ? juce::String ("major") : suffix == "m" ? juce::String ("minor") : suffix, {} });
        }
        rows ("ROOT", roots, 12);
        rows ("TYPE", types, 7);
        rows ("BASS", basses, 12);
        return y + 2;
    }

    AudioEngineManager::ProjectKey key;
    Aerion::AI::Analysis::ChordSegment chord;
    juce::TextEditor text;
    juce::String sent;
    std::vector<Cell> cells;
    std::vector<std::pair<juce::String, int>> titles;
    int hover = -1;
};

//==============================================================================
class ChordLane
{
public:
    using Chord = tracktion::MarkerClip;

    /** What the lane needs from the Timeline. */
    struct Host
    {
        juce::Component* view = nullptr;
        std::function<float (double)> timeToX;
        std::function<double (float)> xToTime;
        std::function<double (double)> snap;
        /** The MIDI track to write to and play: the selected one, or null. */
        std::function<tracktion::AudioTrack*()> midiTrack;
        /** Chords to MIDI made this track. */
        std::function<void (tracktion::Track&)> trackMade;
        /** The lane has a selection now; clips give theirs up. */
        std::function<void()> selected;
    };

    ChordLane (AudioEngineManager& ae, Host h) : engine (ae), host (std::move (h)) {}

    juce::Rectangle<int> area;   // set by the Timeline; empty while hidden

    //== Selection and commands ================================================
    std::vector<tracktion::EditItemID> getSelection() const
    {
        std::vector<tracktion::EditItemID> out;
        for (auto* c : engine.getChords())
            if (isSelected (*c))
                out.push_back (c->itemID);
        return out;
    }

    bool hasSelection() const    { return ! selection.empty() && ! getSelection().empty(); }
    bool canPaste() const        { return ! clipboard().empty(); }

    void clearSelection()
    {
        if (selection.empty())
            return;
        selection.clear();
        repaint();
    }

    void selectAll()
    {
        selection.clear();
        for (auto* c : engine.getChords())
            selection.push_back (c->itemID);
        claim();
    }

    void copy()                  { if (hasSelection()) clipboard() = engine.getChordsInBeats (getSelection()); }

    void remove()
    {
        engine.deleteChords (getSelection());
        selection.clear();
        repaint();
    }

    void paste (double seconds)
    {
        auto chords = clipboard();
        if (chords.empty())
            return;
        const double shift = beatAt (juce::jmax (0.0, seconds)) - chords.front().beat;
        for (auto& c : chords)
            c.beat += shift;
        selection = engine.placeChords (chords, "Paste Chords");
        claim();
    }

    void transpose (int semitones)
    {
        engine.transposeChords (hasSelection() ? getSelection() : allChords(), semitones);
        repaint();
    }

    /** The selected chords, or all, as notes on the selected MIDI track, or a new one. */
    void toMidi()
    {
        auto* track = host.midiTrack();
        juce::String problem;
        tracktion::MidiClip* written = nullptr;
        if (track != nullptr && (engine.isTrackFrozen (track) || engine.isTrackFreezing (track)))
            problem = "This track is frozen. Unfreeze it first.";
        else if (written = engine.chordsToMidi (hasSelection() ? getSelection() : allChords(), track); written == nullptr)
            problem = "There are no chords to write. A chord whose name Aerion cannot read is marked with a question mark in the lane.";
        if (problem.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Chords to MIDI", problem);
        else if (track == nullptr && host.trackMade)
            if (auto* made = written->getTrack())
                host.trackMade (*made);
        repaint();
    }

    void hear (const Chord& chord)
    {
        if (! engine.isPlaying())
            engine.playChord (chord.getName(), host.midiTrack());
    }

    //== Mouse =================================================================
    bool isEdgeAt (juce::Point<int> p) const   { return edgeAt (p) != nullptr; }

    juce::String getTooltip (juce::Point<int> p) const
    {
        if (! area.contains (p))
            return {};
        auto* c = chordAt (p);
        if (c == nullptr)
            return "Double-click to add a chord. Right-click for more.";
        if (! Aerion::AI::Analysis::parseChord (c->getName()))
            return "Aerion cannot read \"" + c->getName() + "\" as a chord, so it is kept as text. Double-click to change it.";
        return "Click to hear " + c->getName() + " on the selected MIDI track. Drag to move it, double-click to change it.";
    }

    void mouseDown (const juce::MouseEvent& e)
    {
        const auto p = e.getPosition();
        drag = Drag::none;
        auto* chord = chordAt (p);
        if (e.mods.isPopupMenu())
        {
            if (chord != nullptr && ! isSelected (*chord))
                select (*chord);
            showMenu (p);
            return;
        }
        if (auto* edge = edgeAt (p))
        {
            Aerion::UndoStep::begin (engine.getEdit().getUndoManager(), "Move Chord");
            grabbed = edge->itemID;
            drag = Drag::edge;
            return;
        }
        downX = p.x;
        if (chord == nullptr)
        {
            clearSelection();
            engine.setTransportPosition (juce::jmax (0.0, host.xToTime ((float) p.x)));
            drag = Drag::range;
            repaint();
            return;
        }

        grabbed = chord->itemID;
        if (e.mods.isShiftDown() && engine.findChord (anchor) != nullptr)
            selectBetween (startOf (*engine.findChord (anchor)), startOf (*chord));
        else if (e.mods.isCommandDown())
        {
            if (isSelected (*chord)) std::erase (selection, chord->itemID);
            else                     selection.push_back (chord->itemID);
            anchor = chord->itemID;
            claim();
        }
        else
        {
            if (! isSelected (*chord))
                select (*chord);
            drag = Drag::body;
            moveBeats = 0.0;
        }
    }

    void mouseDrag (const juce::MouseEvent& e)
    {
        auto* chord = engine.findChord (grabbed);
        if (drag == Drag::edge && chord != nullptr)
            engine.setChordStart (*chord, host.snap (juce::jmax (0.0, host.xToTime ((float) e.x))));
        else if (drag == Drag::range && std::abs (e.x - downX) > 3)
        {
            const double a = host.xToTime ((float) juce::jmin (downX, e.x)), b = host.xToTime ((float) juce::jmax (downX, e.x));
            selection.clear();
            for (auto* c : engine.getChords())
                if (startOf (*c) < b && c->getPosition().getEnd().inSeconds() > a)
                    selection.push_back (c->itemID);
            if (! selection.empty())
                anchor = selection.front();
            claim();
        }
        else if ((drag == Drag::body && std::abs (e.x - downX) > 3) || drag == Drag::move)
        {
            if (chord == nullptr)
                return;
            drag = Drag::move;
            const double start = startOf (*chord);
            const double to = host.snap (juce::jmax (0.0, start + host.xToTime ((float) e.x) - host.xToTime ((float) downX)));
            moveBeats = beatAt (to) - beatAt (start);
            if (const auto moving = engine.getChordsInBeats (getSelection()); ! moving.empty())
                moveBeats = juce::jmax (moveBeats, -moving.front().beat);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e)
    {
        const auto was = std::exchange (drag, Drag::none);
        if (was == Drag::body)
        {
            if (auto* chord = engine.findChord (grabbed))
            {
                select (*chord);
                engine.setTransportPosition (startOf (*chord));
                hear (*chord);
            }
        }
        else if (was == Drag::move && std::abs (moveBeats) > 1.0e-6)
        {
            const auto ids = getSelection();
            auto chords = engine.getChordsInBeats (ids);
            for (auto& c : chords)
                c.beat += moveBeats;
            const bool copies = e.mods.isAltDown();
            selection = engine.placeChords (chords, copies ? "Copy Chords" : "Move Chords",
                                            copies ? std::vector<tracktion::EditItemID>() : ids);
            anchor = selection.empty() ? tracktion::EditItemID() : selection.front();
        }
        moveBeats = 0.0;
        repaint();
    }

    /** Changes the chord there, or adds one for a bar. */
    void mouseDoubleClick (const juce::MouseEvent& e)
    {
        drag = Drag::none;
        auto* chord = chordAt (e.getPosition());
        if (chord == nullptr)
            chord = addAt (e.getPosition().x);
        if (chord != nullptr)
        {
            select (*chord);
            pick (*chord);
        }
        repaint();
    }

    //== Drawing ===============================================================
    /** The same root has the same colour throughout the song. */
    static juce::Colour colourOf (const juce::String& name)
    {
        const auto chord = Aerion::AI::Analysis::parseChord (name);
        return chord && chord->isChord() ? Theme::trackPalette[chord->root].colour : Theme::textMuted;
    }

    void paint (juce::Graphics& g) const
    {
        if (area.isEmpty() || ! g.clipRegionIntersects (area.withLeft (0)))
            return;

        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
        g.drawText ("CHORDS", area.withX (0).withWidth (area.getX() - 12), juce::Justification::centredRight, false);

        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area);
        g.setColour (Theme::bgBase.withAlpha (0.6f));
        g.fillRect (area);

        const auto chords = engine.getChords();
        if (chords.empty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("Double-click to add a chord", area.reduced (8, 0), juce::Justification::centredLeft, false);
        }
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const auto b = bounds (chords, i);
            if (b.getRight() < (float) area.getX())   continue;
            if (b.getX() > (float) area.getRight())   break;
            const bool on = isSelected (*chords[i]);
            drawChord (g, b, chords[i]->getName(), on, on && drag == Drag::move ? 0.35f : 1.0f);
        }
        if (drag == Drag::move)
            for (const auto& c : engine.getChordsInBeats (getSelection()))
            {
                const float x0 = xOfBeat (c.beat + moveBeats), x1 = xOfBeat (c.beat + c.length + moveBeats);
                drawChord (g, area.toFloat().withX (x0).withWidth (juce::jmax (1.0f, x1 - x0)).withTrimmedTop (2.0f).withTrimmedBottom (3.0f), c.name, true, 0.9f);
            }
    }

private:
    enum class Drag { none, edge, body, move, range };

    static std::vector<AudioEngineManager::ChordInBeats>& clipboard()
    {
        static std::vector<AudioEngineManager::ChordInBeats> c;   // kept from one project to the next
        return c;
    }

    void repaint() const                          { host.view->repaint(); }
    void claim()                                  { if (! selection.empty()) host.selected(); repaint(); }
    bool isSelected (const Chord& c) const        { return std::find (selection.begin(), selection.end(), c.itemID) != selection.end(); }
    static double startOf (const Chord& c)        { return c.getPosition().getStart().inSeconds(); }

    void select (const Chord& c)
    {
        selection = { c.itemID };
        anchor = c.itemID;
        claim();
    }

    void selectBetween (double a, double b)
    {
        selection.clear();
        for (auto* c : engine.getChords())
            if (startOf (*c) >= juce::jmin (a, b) - 1.0e-6 && startOf (*c) <= juce::jmax (a, b) + 1.0e-6)
                selection.push_back (c->itemID);
        claim();
    }

    std::vector<tracktion::EditItemID> allChords() const
    {
        std::vector<tracktion::EditItemID> out;
        for (auto* c : engine.getChords())
            out.push_back (c->itemID);
        return out;
    }

    double beatAt (double seconds) const
    {
        return engine.getEdit().tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)).inBeats();
    }

    float xOfBeat (double beat) const
    {
        return host.timeToX (engine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds());
    }

    /** A chord's block, up to the next chord. */
    juce::Rectangle<float> bounds (const std::vector<Chord*>& chords, size_t i) const
    {
        const float x0 = host.timeToX (startOf (*chords[i]));
        float x1 = host.timeToX (chords[i]->getPosition().getEnd().inSeconds());
        if (i + 1 < chords.size())
            x1 = juce::jmin (x1, host.timeToX (startOf (*chords[i + 1])));
        const auto a = area.toFloat();
        return { x0, a.getY() + 2.0f, juce::jmax (1.0f, x1 - x0), a.getHeight() - 5.0f };
    }

    Chord* chordAt (juce::Point<int> p) const
    {
        if (! area.contains (p))
            return nullptr;
        const auto chords = engine.getChords();
        for (size_t i = 0; i < chords.size(); ++i)
            if (const auto b = bounds (chords, i); (float) p.x >= b.getX() && (float) p.x < b.getRight())
                return chords[i];
        return nullptr;
    }

    /** The chord whose left edge is under `p`, for dragging the change. */
    Chord* edgeAt (juce::Point<int> p) const
    {
        if (! area.contains (p))
            return nullptr;
        const auto chords = engine.getChords();
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const auto b = bounds (chords, i);
            if ((float) p.x >= b.getX() - 4.0f && (float) p.x <= b.getX() + juce::jmin (4.0f, b.getWidth() * 0.4f))
                return chords[i];
        }
        return nullptr;
    }

    Chord* addAt (int x)
    {
        auto& ts = engine.getEdit().tempoSequence;
        const double start = host.snap (juce::jmax (0.0, host.xToTime ((float) x)));
        const auto at = tracktion::TimePosition::fromSeconds (start);
        const int beatsPerBar = juce::jmax (1, (int) ts.getTimeSigAt (at).numerator);
        const auto key = engine.getKeyAt (start);
        return engine.addChord (start, ts.toTime (ts.toBeats (at) + tracktion::BeatDuration::fromBeats (beatsPerBar)).inSeconds(),
                                Aerion::AI::Analysis::chordName (key.root, key.minor));
    }

    void pick (const Chord& chord)
    {
        const auto chords = engine.getChords();
        const auto it = std::find (chords.begin(), chords.end(), &chord);
        if (it == chords.end())
            return;
        auto picker = std::make_unique<ChordPicker> (chord.getName(), engine.getKeyAt (startOf (chord)));
        picker->onChange = [this, view = juce::Component::SafePointer<juce::Component> (host.view), id = chord.itemID] (const juce::String& name)
        {
            if (view == nullptr)
                return;
            if (auto* c = engine.findChord (id))
            {
                engine.renameChord (*c, name);
                hear (*c);
            }
            repaint();
        };
        const auto block = bounds (chords, (size_t) std::distance (chords.begin(), it)).getSmallestIntegerContainer().getIntersection (area);
        juce::CallOutBox::launchAsynchronously (std::move (picker), host.view->localAreaToGlobal (block), nullptr);
    }

    void showMenu (juce::Point<int> p)
    {
        const bool any = hasSelection(), some = ! engine.getChords().empty();
        auto* chord = chordAt (p);
        const auto id = chord != nullptr ? chord->itemID : tracktion::EditItemID();
        juce::PopupMenu menu, steps;
        for (int n : { 12, 7, 5, 4, 3, 2, 1, -1, -2, -3, -4, -5, -7, -12 })
            steps.addItem (100 + n, juce::String (n > 0 ? "Up " : "Down ") + juce::String (std::abs (n)) + (std::abs (n) == 1 ? " semitone" : " semitones"));
        menu.addItem (1, chord != nullptr ? "Change Chord..." : "Add Chord Here...");
        menu.addSeparator();
        menu.addItem (2, "Cut", any);
        menu.addItem (3, "Copy", any);
        menu.addItem (4, "Paste Here", canPaste());
        menu.addItem (5, "Delete", any);
        menu.addItem (6, "Select All Chords", some);
        menu.addSeparator();
        menu.addSubMenu (any ? "Transpose" : "Transpose All Chords", steps, some);
        menu.addItem (7, any ? "Selected Chords to MIDI" : "Chords to MIDI", some);
        menu.addSeparator();
        menu.addItem (8, "Clear All Chords", some);

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
            [this, view = juce::Component::SafePointer<juce::Component> (host.view), id, p] (int r)
            {
                if (view == nullptr || r == 0)
                    return;
                if (r == 1)
                {
                    auto* target = id.isValid() ? engine.findChord (id) : addAt (p.x);
                    if (target != nullptr) { select (*target); pick (*target); }
                }
                if (r == 2)   { copy(); remove(); }
                if (r == 3)   copy();
                if (r == 4)   paste (host.snap (host.xToTime ((float) p.x)));
                if (r == 5)   remove();
                if (r == 6)   selectAll();
                if (r == 7)   toMidi();
                if (r == 8)   engine.clearChords();
                if (r > 20)   transpose (r - 100);
                repaint();
            });
    }

    void drawChord (juce::Graphics& g, juce::Rectangle<float> b, const juce::String& name, bool on, float alpha) const
    {
        const bool readable = Aerion::AI::Analysis::parseChord (name).has_value();
        const auto colour = colourOf (name);
        const auto block = b.withTrimmedRight (b.getWidth() > 4.0f ? 1.0f : 0.0f);
        const float corner = juce::jmin (3.0f, block.getWidth() * 0.5f);
        g.setColour (Theme::bgBase.interpolatedWith (colour, on ? 0.75f : 0.45f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (block, corner);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.fillRect (block.withWidth (juce::jmin (2.0f, block.getWidth())));
        if (on && block.getWidth() > 3.0f)
        {
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (block.reduced (0.5f), corner, 1.0f);
        }

        // The name stays readable while the chord's start is scrolled off.
        const auto font = Theme::uiSize (10.0f).withStyle (readable ? juce::Font::bold : juce::Font::italic);
        const auto shown = readable ? name : name + " ?";
        const auto text = block.withLeft (juce::jmax (block.getX(), (float) area.getX())).reduced (6.0f, 0.0f);
        if (font.getStringWidthFloat (shown) <= text.getWidth())
        {
            g.setFont (font);
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.drawText (shown, text, juce::Justification::centredLeft, false);
        }
    }

    AudioEngineManager& engine;
    Host host;
    std::vector<tracktion::EditItemID> selection;
    tracktion::EditItemID anchor, grabbed;
    Drag drag = Drag::none;
    int downX = 0;
    double moveBeats = 0.0;
};
