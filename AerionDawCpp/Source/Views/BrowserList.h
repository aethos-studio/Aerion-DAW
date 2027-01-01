#pragma once

// The Browser's list: rows that fold out, with a small drawn sign for each kind
// of plugin or file. What the rows are is up to the Browser.

#include "ViewShared.h"
#include "../Devices/Art.h"

namespace BrowserUI
{
    //==========================================================================
    /** What a plugin is for. The Browser lists plugins by it, whoever made them. */
    enum class Group { instruments, tone, dynamics, space, tools, other };

    inline const char* nameOf (Group g)
    {
        switch (g)
        {
            case Group::instruments: return "Instruments";
            case Group::tone:        return "Tone & Drive";
            case Group::dynamics:    return "Dynamics";
            case Group::space:       return "Space & Movement";
            case Group::tools:       return "Tools & Mastering";
            case Group::other:       break;
        }
        return "More Effects";
    }

    inline juce::Colour colourOf (Group g)
    {
        // Violet, amber, coral, cyan, green, slate.
        static constexpr int index[] = { 3, 1, 4, 5, 2, 11 };
        return Theme::inkOf (Theme::trackPalette[index[(int) g]].colour);
    }

    /** From what the plugin says about itself; from its name if it says nothing. */
    inline Group groupOf (const juce::PluginDescription& d)
    {
        if (d.isInstrument)
            return Group::instruments;
        if (d.name.containsWholeWordIgnoreCase ("tuner"))   // Aerion's is listed with the amps
            return Group::tools;

        static const std::pair<Group, std::vector<const char*>> words[] = {
            { Group::instruments, { "instrument", "synth", "sampler" } },
            { Group::tools,       { "mastering", "analyzer", "analyser", "restoration", "tools", "utility", "tuner", "meter", "network", "surround", "spatial" } },
            { Group::dynamics,    { "dynamics", "compressor", "limiter", "expander", "de-esser", "deesser", "gate", "transient" } },
            { Group::space,       { "reverb", "delay", "echo", "modulation", "chorus", "flanger", "phaser", "tremolo", "pitch shift" } },
            { Group::tone,        { "eq", "equalizer", "equaliser", "filter", "distortion", "saturation", "saturator", "overdrive", "amp" } }
        };
        // Whole words, so that a "Sequencer" is no EQ.
        auto find = [] (const juce::String& text) -> std::optional<Group>
        {
            for (auto& [group, list] : words)
                for (auto* w : list)
                    if (text.containsWholeWordIgnoreCase (w))
                        return group;
            return {};
        };
        if (auto g = find (d.category.replaceCharacter ('|', ' '))) return *g;
        if (auto g = find (d.name))                                return *g;
        return Group::other;
    }

    /** A few words beside the name of one of Aerion's own plugins. */
    inline juce::String shortTextFor (const juce::String& deviceId)
    {
        static const std::map<juce::String, const char*> texts {
            { "eq", "Shape the tone" },          { "compressor", "Even out levels" },   { "gate", "Silence the gaps" },
            { "deesser", "Soften sharp S" },     { "limiter", "Catch the peaks" },      { "pump", "Duck to the beat" },
            { "saturator", "Warmth and grit" },  { "delay", "Echoes in time" },         { "reverb", "Rooms and halls" },
            { "modulation", "Chorus and more" }, { "utility", "Gain and width" },       { "amp", "Amps and cabinets" },
            { "tuner", "Tune your guitar" },     { "synth", "Leads, pads, keys" },      { "sampler", "Play any sound" },
            { "drums", "Kits and pads" },        { "bass", "Electric bass" },         { "celtic", "Harp, pipes, whistles" },
            { "soundscape", "Cinematic worlds" }, { "ambience", "Vast, slow spaces" },
            { "guitar", "Electric guitar" },     { "piano", "Grand, upright, tines" },
                { "voidtide", "Echoes into clouds" },
            { "mastering", "Finish your song" } };
        const auto it = texts.find (deviceId);
        return it != texts.end() ? it->second : "";
    }

    //==========================================================================
    /** Draws the sign `id` as lines, in `box`. A plugin of another maker gets the
        sign of its group. */
    inline void drawSign (juce::Graphics& g, const juce::String& id, juce::Rectangle<float> box, juce::Colour colour)
    {
        juce::Path p;   // on a field of 16 x 16
        auto line = [&p] (std::initializer_list<juce::Point<float>> points)
        {
            bool first = true;
            for (auto pt : points) { if (first) p.startNewSubPath (pt); else p.lineTo (pt); first = false; }
        };
        auto wave = [&p] (float x0, float x1, float y, float height, float turns, float limit = 100.0f)
        {
            for (int i = 0; i <= 32; ++i)
            {
                const float t = (float) i / 32.0f;
                const float v = y - juce::jlimit (-limit, limit, height * std::sin (t * turns * juce::MathConstants<float>::twoPi));
                if (i == 0) p.startNewSubPath (x0, v); else p.lineTo (x0 + (x1 - x0) * t, v);
            }
        };
        auto bars = [&line] (float x, float step, std::initializer_list<float> halves)
        {
            for (auto h : halves) { line ({ { x, 8.0f - h }, { x, 8.0f + h } }); x += step; }
        };

        if (id == "eq" || id == "tone")
        {
            p.startNewSubPath (1, 11); p.cubicTo (4, 11, 4, 4, 7, 4); p.cubicTo (10, 4, 9, 9, 15, 9);
        }
        else if (id == "compressor" || id == "dynamics")
        {
            line ({ { 2, 14 }, { 8, 7 }, { 14, 4.5f } }); line ({ { 2, 2 }, { 2, 14 }, { 14, 14 } });
        }
        else if (id == "gate")        { bars (2, 3, { 0.4f, 5, 6, 5, 0.4f }); }
        else if (id == "deesser")     { p.startNewSubPath (11.5f, 4.5f); p.cubicTo (9, 1, 4, 3, 5, 6); p.cubicTo (6, 8.5f, 11, 7.5f, 11.5f, 10.5f); p.cubicTo (12, 14, 6, 15, 4.5f, 11.5f); }
        else if (id == "limiter")     { line ({ { 1.5f, 3 }, { 14.5f, 3 } }); bars (3, 2.5f, { 1.5f, 3, 2, 3, 1.5f }); }
        else if (id == "pump")        { for (float x : { 1.5f, 8.5f }) { p.startNewSubPath (x, 13); p.cubicTo (x + 1.5f, 5, x + 3, 4, x + 6, 4); p.lineTo (x + 6, 13); } }
        else if (id == "saturator")   { wave (1.5f, 14.5f, 8, 9, 1, 4.5f); }
        else if (id == "delay")       { bars (2.5f, 3.7f, { 6, 4.2f, 2.6f, 1.2f }); }
        else if (id == "reverb" || id == "space")
        {
            for (float r : { 3.5f, 7.0f, 10.5f })
                p.addCentredArc (2.5f, 13.5f, r, r, 0, 0, juce::MathConstants<float>::halfPi, true);
        }
        else if (id == "ambience")
        {
            // Rings on still water, and a light above.
            p.addEllipse (6.6f, 2.0f, 2.8f, 2.8f); p.addEllipse (5.5f, 9.6f, 5.0f, 1.8f); p.addEllipse (1.5f, 7.6f, 13.0f, 5.8f);
        }
        else if (id == "modulation")  { wave (1.5f, 14.5f, 8, 4.5f, 1); wave (1.5f, 14.5f, 8, -4.5f, 1); }
        else if (id == "utility" || id == "tools")
        {
            for (auto [y, x] : { std::pair { 4.0f, 10.5f }, { 8.0f, 5.0f }, { 12.0f, 9.0f } })
            {
                line ({ { 2, y }, { 14, y } }); line ({ { x, y - 1.7f }, { x, y + 1.7f } });
            }
        }
        else if (id == "amp")         { p.addRoundedRectangle (2, 2, 12, 12, 2); p.addEllipse (5, 5, 6, 6); }
        else if (id == "tuner")       { p.addCentredArc (8, 12, 6.5f, 6.5f, 0, -1.2f, 1.2f, true); line ({ { 8, 12 }, { 10, 6.5f } }); }
        else if (id == "synth" || id == "instruments")
        {
            p.addRoundedRectangle (2, 3, 12, 10, 1.5f); line ({ { 6, 3 }, { 6, 9 } }); line ({ { 10, 3 }, { 10, 9 } });
            line ({ { 6, 9 }, { 6, 13 } }); line ({ { 10, 9 }, { 10, 13 } });
        }
        else if (id == "sampler" || id == "audio")   { bars (2, 2.4f, { 1.2f, 3.5f, 6, 2.5f, 4.5f, 1.5f }); }
        else if (id == "drums")
        {
            p.addEllipse (2, 4.5f, 12, 4.5f); line ({ { 2, 6.75f }, { 2, 11 } }); line ({ { 14, 6.75f }, { 14, 11 } });
            p.startNewSubPath (2, 11); p.cubicTo (3, 14.3f, 13, 14.3f, 14, 11); line ({ { 8, 6 }, { 14, 1.5f } });
        }
        else if (id == "bass")        { for (float x : { 4.0f, 8.0f, 12.0f }) line ({ { x, 2 }, { x, 14 } }); line ({ { 2, 5 }, { 14, 5 } }); line ({ { 2, 10 }, { 14, 10 } }); }
        else if (id == "guitar")
        {
            // A body with two horns, and the neck.
            p.startNewSubPath (9.5f, 6.5f); p.cubicTo (7, 4.5f, 5.5f, 7, 6, 8); p.cubicTo (2.5f, 7.5f, 0.5f, 12, 2.5f, 13.7f); p.cubicTo (4.5f, 15.5f, 8.5f, 13.5f, 8, 10); p.cubicTo (9, 10.5f, 11.5f, 9, 9.5f, 6.5f);
            line ({ { 7, 9 }, { 14.5f, 1.5f } });
        }
        else if (id == "piano")
        {
            // A grand from above, and its keys.
            line ({ { 2, 10.5f }, { 2, 3 } }); p.startNewSubPath (2, 3); p.cubicTo (2, 0.8f, 6.5f, 0.8f, 7, 3.5f); p.cubicTo (7.5f, 6.5f, 14, 5, 14, 9); p.lineTo (14, 14); p.lineTo (2, 14); p.lineTo (2, 10.5f); p.lineTo (14, 10.5f);
            for (float x : { 5.0f, 8.0f, 11.0f }) line ({ { x, 10.5f }, { x, 14 } });
        }
        else if (id == "mastering")
        {
            // A crown.
            p.startNewSubPath (2.5f, 13); p.lineTo (1.5f, 4.5f); p.lineTo (5.2f, 8.2f); p.lineTo (8, 2.5f); p.lineTo (10.8f, 8.2f); p.lineTo (14.5f, 4.5f); p.lineTo (13.5f, 13); p.closeSubPath();
        }
        else if (id == "voidtide")
        {
            // Rings within rings, going away.
            p.addEllipse (1.2f, 1.2f, 13.6f, 13.6f); p.addEllipse (4.4f, 3.6f, 8.0f, 8.0f); p.addEllipse (6.6f, 5.2f, 3.8f, 3.8f);
        }
        else if (id == "soundscape")
        {
            // Two peaks and the moon.
            p.startNewSubPath (1.5f, 13.5f); p.lineTo (6, 5.5f); p.lineTo (9, 10.5f); p.lineTo (11, 7.5f); p.lineTo (14.5f, 13.5f); p.closeSubPath(); p.addEllipse (10.5f, 1.8f, 3.2f, 3.2f);
        }
        else if (id == "celtic")
        {
            // A harp: the pillar, the neck, the body and three strings.
            p.startNewSubPath (3, 14); p.lineTo (3, 2.5f); p.cubicTo (6, 6, 9, 1.5f, 13.5f, 3.5f); p.lineTo (3, 14);
            for (auto [x, top, foot] : { std::tuple { 5.5f, 3.9f, 11.5f }, { 8.0f, 3.7f, 9.0f }, { 10.5f, 3.2f, 6.5f } }) line ({ { x, top }, { x, foot } });
        }
        else if (id == "midi")        { line ({ { 2, 4 }, { 7, 4 } }); line ({ { 6, 8 }, { 11, 8 } }); line ({ { 9, 12 }, { 14, 12 } }); }
        else if (id == "folder")      { line ({ { 2, 13 }, { 2, 3.5f }, { 6.5f, 3.5f }, { 8, 5.5f }, { 14, 5.5f }, { 14, 13 }, { 2, 13 } }); }
        else                          { line ({ { 5, 2 }, { 5, 5.5f } }); line ({ { 11, 2 }, { 11, 5.5f } }); p.addRoundedRectangle (3, 5.5f, 10, 5, 2); line ({ { 8, 10.5f }, { 8, 14.5f } }); }

        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      juce::AffineTransform::scale (box.getWidth() / 16.0f, box.getHeight() / 16.0f).translated (box.getX(), box.getY()));
    }

    //==========================================================================
    struct Row
    {
        enum class Kind { section, item, child };

        Kind kind = Kind::item;
        juce::String key;              // the same row keeps its key when the list changes
        juce::String name, detail, tooltip, sign;
        juce::Colour colour;
        int depth = 0;
        bool opens = false, open = false;

        // What it stands for, if anything.
        std::optional<juce::PluginDescription> plugin;
        juce::String preset;
        juce::File file;
        int riff = -1;
    };

    //==========================================================================
    class List : public juce::ListBox, private juce::ListBoxModel
    {
    public:
        static constexpr int kRowH = 28;

        List()
        {
            setModel (this);
            setRowHeight (kRowH);
            setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
            setOutlineThickness (0);
            getViewport()->setScrollBarThickness (7);
            getViewport()->getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, Theme::textMuted.withAlpha (0.45f));
            addMouseListener (this, true);
        }
        ~List() override   { removeMouseListener (this); setModel (nullptr); }

        std::function<void (const Row&)> onToggle, onActivate, onSelect;
        std::function<void (const Row&, const juce::MouseEvent&)> onMenu;
        std::function<void (const Row&, const juce::MouseEvent&)> onDrag;

        const std::vector<Row>& getRows() const   { return rows; }

        void setRows (std::vector<Row> newRows)
        {
            setRowHeight (Theme::dense (kRowH));
            const auto key = selectedKey();
            rows = std::move (newRows);
            hover = -1;
            updateContent();

            int found = -1;
            for (int i = 0; i < (int) rows.size() && key.isNotEmpty(); ++i)
                if (rows[(size_t) i].key == key) { found = i; break; }
            const juce::ScopedValueSetter<bool> quiet (settingRows, true);
            if (found >= 0) selectRow (found, true, true);
            else            deselectAllRows();
            repaint();
        }

        const Row* getSelected() const   { return rowAt (getSelectedRow()); }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (auto* row = getSelected())
            {
                const bool left = key.isKeyCode (juce::KeyPress::leftKey), right = key.isKeyCode (juce::KeyPress::rightKey);
                if ((left || right) && ! key.getModifiers().isAnyModifierKeyDown())
                {
                    if (row->opens && row->open == left) { toggle (*row); return true; }
                    if (left)   // to the row this one belongs to
                        for (int i = getSelectedRow(); --i >= 0;)
                            if (rows[(size_t) i].depth < row->depth || rows[(size_t) i].kind < row->kind) { selectRow (i); break; }
                    return true;
                }
            }
            if (key == juce::KeyPress::escapeKey) { giveAwayKeyboardFocus(); return true; }
            // Delete and shortcuts belong to the song, not to this list.
            if (key.getModifiers().isAnyModifierKeyDown() || key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
                return false;
            return juce::ListBox::keyPressed (key);
        }

        void focusGained (FocusChangeType) override   { repaint(); }
        void focusLost (FocusChangeType) override     { repaint(); }

        void mouseMove (const juce::MouseEvent& e) override   { setHover (rowUnder (e, e.getPosition())); }
        void mouseExit (const juce::MouseEvent&) override     { setHover (-1); }
        void mouseDown (const juce::MouseEvent&) override     { dragStarted = false; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            // Once per press: the system's own drag goes on beside the mouse messages,
            // and starting it again would drop the file twice.
            if (dragStarted || e.getDistanceFromDragStart() < 8 || e.mods.isPopupMenu()
                || dynamic_cast<juce::ScrollBar*> (e.eventComponent) != nullptr)
                return;
            dragStarted = true;
            if (auto* row = rowAt (rowUnder (e, e.getMouseDownPosition())))
                if (onDrag) onDrag (Row (*row), e);
        }

    private:
        int getNumRows() override   { return (int) rows.size(); }
        const Row* rowAt (int i) const   { return juce::isPositiveAndBelow (i, (int) rows.size()) ? &rows[(size_t) i] : nullptr; }
        juce::String selectedKey() const   { auto* r = getSelected(); return r != nullptr ? r->key : juce::String(); }
        void toggle (const Row& r)   { if (onToggle) onToggle (Row (r)); }

        int rowUnder (const juce::MouseEvent& e, juce::Point<int> pos) const
        {
            const auto p = getLocalPoint (e.eventComponent, pos);
            return getRowContainingPosition (p.x, p.y);
        }
        void setHover (int row)
        {
            if (row == hover) return;
            const int old = hover;
            hover = row;
            repaintRow (old);
            repaintRow (row);
        }

        juce::String getNameForRow (int i) override
        {
            auto* r = rowAt (i);
            return r == nullptr ? juce::String() : r->name + (r->detail.isNotEmpty() ? ", " + r->detail : juce::String())
                                                       + (r->opens ? (r->open ? ", open" : ", closed") : "");
        }
        juce::String getTooltipForRow (int i) override   { auto* r = rowAt (i); return r != nullptr ? r->tooltip : juce::String(); }

        void listBoxItemClicked (int i, const juce::MouseEvent& e) override
        {
            auto* r = rowAt (i);
            if (r == nullptr || dragStarted) return;   // the end of a drag is no click
            if (e.mods.isPopupMenu()) { if (onMenu) onMenu (Row (*r), e); return; }
            // A heading or folder opens from anywhere on it, a plugin at its arrow.
            const bool isThing = r->plugin.has_value() || r->riff >= 0;
            if (r->opens && (! isThing || e.x < indentOf (*r) + 16) && e.getNumberOfClicks() == 1) toggle (*r);
        }
        void listBoxItemDoubleClicked (int i, const juce::MouseEvent& e) override
        {
            auto* r = rowAt (i);
            if (r == nullptr || e.mods.isPopupMenu()) return;
            if (r->opens && (! r->plugin || e.x < indentOf (*r) + 16)) return;   // the first click opened it
            if (onActivate) onActivate (Row (*r));
        }
        void returnKeyPressed (int i) override
        {
            if (auto* r = rowAt (i))
            {
                if (r->opens && ! r->plugin) toggle (*r);
                else if (onActivate) onActivate (Row (*r));
            }
        }
        void selectedRowsChanged (int i) override
        {
            if (! settingRows)
                if (auto* r = rowAt (i))
                    if (onSelect) onSelect (Row (*r));
        }

        static int indentOf (const Row& r)   { return 4 + juce::jmin (r.depth, 6) * 12; }

        void paintListBoxItem (int i, juce::Graphics& g, int width, int height, bool selected) override
        {
            auto* r = rowAt (i);
            if (r == nullptr) return;

            auto area = juce::Rectangle<int> (width, height);
            const bool section = r->kind == Row::Kind::section;

            if (section && i > 0)
            {
                g.setColour (Theme::border.withAlpha (0.55f));
                g.fillRect (area.removeFromTop (1).reduced (8, 0));
            }

            if (selected || i == hover)
            {
                const auto back = juce::Rectangle<float> (4.0f, 1.0f, (float) width - 8.0f, (float) height - 2.0f);
                g.setColour (selected ? Theme::accent.withAlpha (0.16f) : Theme::textMain.withAlpha (0.05f));
                g.fillRoundedRectangle (back, 6.0f);
                if (selected && hasKeyboardFocus (true))
                {
                    g.setColour (Theme::accent.withAlpha (0.8f));
                    g.drawRoundedRectangle (back.reduced (0.5f), 6.0f, 1.0f);
                }
            }

            area.removeFromLeft (indentOf (*r));
            area.removeFromRight (12);

            const auto arrow = area.removeFromLeft (14).toFloat().withSizeKeepingCentre (6.0f, 6.0f);
            if (r->opens)
            {
                juce::Path p;
                p.startNewSubPath (arrow.getX() + 1.0f, arrow.getY());
                p.lineTo (arrow.getRight() - 1.0f, arrow.getCentreY());
                p.lineTo (arrow.getX() + 1.0f, arrow.getBottom());
                g.setColour (i == hover ? Theme::textMain : Theme::textMuted);
                g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                              r->open ? juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, arrow.getCentreX(), arrow.getCentreY())
                                      : juce::AffineTransform());
            }

            if (r->sign.isNotEmpty())
            {
                const auto tile = area.removeFromLeft (20).toFloat().withSizeKeepingCentre (20.0f, 20.0f);
                g.setColour (r->colour.withAlpha (0.17f));
                g.fillRoundedRectangle (tile, 5.0f);
                drawSign (g, r->sign, tile.reduced (4.0f), r->colour);
                area.removeFromLeft (8);
            }
            else if (r->kind == Row::Kind::child)
            {
                g.setColour (r->colour.withAlpha (0.8f));
                g.fillEllipse (area.removeFromLeft (12).toFloat().withSizeKeepingCentre (4.0f, 4.0f));
                area.removeFromLeft (4);
            }

            const auto nameFont = section ? Theme::uiSize (10.5f).withStyle (juce::Font::bold) : Theme::uiSize (r->kind == Row::Kind::child ? 10.5f : 11.0f);
            const auto detailFont = Theme::uiSize (9.0f);
            const int nameW = juce::GlyphArrangement::getStringWidthInt (nameFont, r->name) + 2;
            const int detailW = juce::GlyphArrangement::getStringWidthInt (detailFont, r->detail) + 2;

            // The few words beside the name give way to it, but never as a stump.
            if (r->detail.isNotEmpty())
                if (const int room = area.getWidth() - nameW - 10; room >= juce::jmin (detailW, 48))
                {
                    g.setColour (Theme::textMuted.withAlpha (0.85f));
                    g.setFont (detailFont);
                    g.drawText (r->detail, area.removeFromRight (juce::jmin (room, detailW)), juce::Justification::centredRight, true);
                    area.removeFromRight (8);
                }

            g.setColour (section ? r->colour : r->kind == Row::Kind::child && ! selected ? Theme::textMain.withAlpha (0.82f) : Theme::textMain);
            g.setFont (nameFont);
            g.drawText (r->name, area, juce::Justification::centredLeft, true);
        }

        std::vector<Row> rows;
        int hover = -1;
        bool dragStarted = false, settingRows = false;
    };

    //==========================================================================
    /** One of the tabs across the top. */
    class TabButton : public juce::Button
    {
    public:
        explicit TabButton (const juce::String& name) : juce::Button (name)   { setTitle (name); }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (1.0f);
            const bool on = getToggleState();
            if (on || over || down)
            {
                g.setColour (on ? Theme::accent.withAlpha (0.18f) : Theme::textMain.withAlpha (down ? 0.1f : 0.05f));
                g.fillRoundedRectangle (r, 6.0f);
            }
            if (hasKeyboardFocus (false))
            {
                g.setColour (Theme::accent);
                g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
            }
            g.setColour (on ? Theme::accent : over ? Theme::textMain : Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
            g.drawFittedText (getName(), getLocalBounds().reduced (2, 0), juce::Justification::centred, 1, 0.8f);
        }
    };

    /** The Aetheris Suite's emblem and name: shows only its plugins while on. */
    class SuiteButton : public juce::Button
    {
    public:
        SuiteButton() : juce::Button ("Aetheris Suite")
        {
            setTitle ("Show only the Aetheris Suite");
            setTooltip ("Aerion's own plugins. Click to show only them, or every plugin again.");
            setClickingTogglesState (true);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = getToggleState();
            g.setColour (on ? Theme::accent.withAlpha (0.18f) : over || down ? Theme::surface.brighter (0.1f) : Theme::surface);
            g.fillRoundedRectangle (r, 6.0f);
            if (on || hasKeyboardFocus (false)) { g.setColour (Theme::accent.withAlpha (on ? 0.6f : 1.0f)); g.drawRoundedRectangle (r, 6.0f, 1.0f); }

            auto area = getLocalBounds().reduced (6, 2);
            const int size = area.getHeight();
            Devices::Art::draw (g, "suite-emblem.png", area.removeFromLeft (size).toFloat());
            area.removeFromLeft (8);
            g.setColour (on ? Theme::accent : Theme::textMain);
            g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
            g.drawFittedText ("Aetheris Suite", area.removeFromLeft (area.getWidth() * 6 / 10), juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (on ? Theme::accent : Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f));
            g.drawFittedText (on ? "Show all" : "Show only", area, juce::Justification::centredRight, 1, 0.8f);
        }
    };

    /** Looks for new plugins; lit while that goes on. */
    /** A plus, for adding a folder. */
    class AddButton : public juce::Button
    {
    public:
        AddButton() : juce::Button ("Add folder")
        {
            setTitle ("Add folder");
            setTooltip ("Add a folder: another disk, a cloud drive or the network");
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (over || down ? Theme::surface.brighter (0.1f) : Theme::surface);
            g.fillRoundedRectangle (r, 6.0f);
            if (hasKeyboardFocus (false)) { g.setColour (Theme::accent); g.drawRoundedRectangle (r, 6.0f, 1.0f); }
            g.setColour (over ? Theme::textMain : Theme::textMuted);
            g.fillRect (r.withSizeKeepingCentre (12.0f, 1.6f));
            g.fillRect (r.withSizeKeepingCentre (1.6f, 12.0f));
        }
    };

    class RescanButton : public juce::Button
    {
    public:
        RescanButton() : juce::Button ("Rescan plugins")   { setScanning (false); }

        void setScanning (bool now)
        {
            scanning = now;
            const juce::String text (now ? "Looking for plugins..." : "Rescan plugins");
            if (getTooltip() == text) return;
            setTitle (text);
            setTooltip (text);
            repaint();
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (over || down ? Theme::surface.brighter (0.1f) : Theme::surface);
            g.fillRoundedRectangle (r, 6.0f);
            if (hasKeyboardFocus (false)) { g.setColour (Theme::accent); g.drawRoundedRectangle (r, 6.0f, 1.0f); }

            const auto c = r.getCentre();
            juce::Path p;
            p.addCentredArc (c.x, c.y, 5.5f, 5.5f, 0.0f, 0.9f, 5.9f, true);
            g.setColour (scanning ? Theme::accent : over ? Theme::textMain : Theme::textMuted);
            g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto end = p.getCurrentPosition();
            juce::Path head;
            head.addTriangle (end.x - 3.6f, end.y - 0.6f, end.x + 1.4f, end.y - 3.4f, end.x + 1.4f, end.y + 2.4f);
            g.fillPath (head);
        }

    private:
        bool scanning = false;
    };
}
