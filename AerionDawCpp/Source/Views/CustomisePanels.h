#pragma once

// View > Customise: what the toolbar, transport, Inspector, Mixer strips and
// track headers show, and how Aerion behaves. Changes show at once.

#include "ViewShared.h"
#include "../Behaviour.h"
#include "../Workspace/Arrangement.h"

//==============================================================================
/** Two lists: what a place can show, and what it shows, in order. */
class ArrangementEditor : public juce::Component,
                          public juce::DragAndDropContainer
{
public:
    ArrangementEditor (Aerion::Arrangement::Place p, std::function<void (Aerion::Arrangement::Place)> changed)
        : place (p), onChanged (std::move (changed))
    {
        const auto& info = Aerion::Arrangement::infoOf (place);
        const bool canSearch = info.items.size() > 20;
        search.setTextToShowWhenEmpty ("Search", Theme::textMuted);
        search.setTitle ("Search what can be added");
        search.onTextChange = [this] { refresh(); };
        addChildComponent (search);
        search.setVisible (canSearch);

        for (auto* l : { &available, &shown }) addAndMakeVisible (*l);
        available.setTitle ("Can be added");
        shown.setTitle ("Shown");

        auto button = [this] (juce::TextButton& b, const juce::String& text, const juce::String& tip, std::function<void()> f)
        {
            b.setButtonText (text);
            b.setTooltip (tip);
            b.onClick = std::move (f);
            addAndMakeVisible (b);
        };
        button (addButton,    "Add",    "Shows the chosen one after the one chosen on the right", [this] { add (available.getSelectedId(), shown.getSelectedRow() + 1); });
        button (removeButton, "Remove", "Takes the chosen one away",                              [this] { remove (shown.getSelectedRow()); });
        button (upButton,     "Up",     "Moves it towards the start",                              [this] { move (-1); });
        button (downButton,   "Down",   "Moves it towards the end",                                [this] { move (1); });
        button (gapButton,    "Add Gap", "Starts a new group of buttons",                          [this] { insertToken ("-", shown.getSelectedRow() + 1); });
        gapButton.setVisible (info.gaps);
        button (resetButton,  "Reset",  "Aerion's own arrangement",
                [this] { Aerion::Arrangement::set (place, Aerion::Arrangement::infoOf (place).standard); this->changed(); });
        refresh();
    }

    void refresh()
    {
        const auto& info = Aerion::Arrangement::infoOf (place);
        std::vector<ItemList::Row> can, now;
        for (auto& item : info.items)
            if (! Aerion::Arrangement::shows (place, item.id) && item.name.containsIgnoreCase (search.getText().trim()))
                can.push_back ({ item.id, item.name, true });

        int part = 0;
        if (! info.parts.isEmpty()) now.push_back ({ {}, info.parts[0].toUpperCase(), false });
        for (auto& t : Aerion::Arrangement::get (place))
        {
            if (t == "|")      now.push_back ({ "|", info.parts[++part].toUpperCase(), false });
            else if (t == "-") now.push_back ({ "-", juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93 gap \xe2\x80\x93")), true });
            else               now.push_back ({ t, Aerion::Arrangement::findItem (place, t)->name, true });
        }
        available.setRows (std::move (can));
        shown.setRows (std::move (now));
        updateButtons();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto buttons = r.removeFromBottom (30);
        r.removeFromBottom (10);
        auto labels = r.removeFromTop (20);
        const int w = (r.getWidth() - 12) / 2;
        leftLabel  = labels.removeFromLeft (w);
        rightLabel = labels.withTrimmedLeft (12);
        auto l = r.removeFromLeft (w);
        if (search.isVisible())
        {
            search.setBounds (l.removeFromTop (28));
            l.removeFromTop (6);
        }
        available.setBounds (l);
        shown.setBounds (r.withTrimmedLeft (12));

        for (auto* b : { &addButton, &gapButton })
            if (b->isVisible()) { b->setBounds (buttons.removeFromLeft (84)); buttons.removeFromLeft (6); }
        for (auto* b : { &resetButton, &removeButton, &downButton, &upButton })
        {
            b->setBounds (buttons.removeFromRight (76));
            buttons.removeFromRight (6);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
        g.drawText ("CAN BE ADDED", leftLabel, juce::Justification::topLeft);
        g.drawText ("SHOWN, IN THIS ORDER", rightLabel, juce::Justification::topLeft);
    }

    //== What the buttons, double-clicks and drags do ==
    void add (const juce::String& id, int row)
    {
        if (id.isNotEmpty()) insertToken (id, row);
    }

    void remove (int row)
    {
        const int i = tokenOf (row);
        auto tokens = Aerion::Arrangement::get (place);
        if (i < 0 || i >= tokens.size() || tokens[i] == "|" || Aerion::Arrangement::infoOf (place).needed.contains (tokens[i])) return;
        tokens.remove (i);
        use (tokens);
    }

    void moveRow (int from, int before)
    {
        auto tokens = Aerion::Arrangement::get (place);
        const int a = tokenOf (from);
        int b = juce::jlimit (0, tokens.size(), tokenOf (before));
        if (a < 0 || a >= tokens.size() || tokens[a] == "|") return;
        const auto id = tokens[a];
        tokens.remove (a);
        if (b > a) --b;
        tokens.insert (b, id);
        use (tokens);
        shown.selectRow (rowOf (juce::jmin (b, Aerion::Arrangement::get (place).size() - 1)));
    }

private:
    //==========================================================================
    class ItemList : public juce::ListBox, private juce::ListBoxModel, public juce::DragAndDropTarget
    {
    public:
        struct Row { juce::String id, name; bool isItem = true; };

        ItemList (ArrangementEditor& o, bool canAdd) : owner (o), isSource (canAdd)
        {
            setModel (this);
            setRowHeight (26);
            setOutlineThickness (1);
            setColour (juce::ListBox::backgroundColourId, Theme::bgBase);
            setColour (juce::ListBox::outlineColourId, Theme::border);
        }
        ~ItemList() override   { setModel (nullptr); }

        void setRows (std::vector<Row> r)   { rows = std::move (r); updateContent(); repaint(); }
        juce::String getSelectedId() const  { const int i = getSelectedRow(); return juce::isPositiveAndBelow (i, (int) rows.size()) && rows[(size_t) i].isItem ? rows[(size_t) i].id : juce::String(); }

        int getNumRows() override   { return (int) rows.size(); }
        juce::String getNameForRow (int i) override   { return juce::isPositiveAndBelow (i, (int) rows.size()) ? rows[(size_t) i].name : juce::String(); }

        void paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (! juce::isPositiveAndBelow (i, (int) rows.size())) return;
            auto& row = rows[(size_t) i];
            if (selected && row.isItem)
            {
                g.setColour (Theme::accent.withAlpha (0.2f));
                g.fillRoundedRectangle (juce::Rectangle<int> (w, h).reduced (3, 1).toFloat(), 4.0f);
            }
            g.setColour (! row.isItem ? Theme::accent : row.id == "-" ? Theme::textMuted : Theme::textMain);
            g.setFont (row.isItem ? Theme::uiSize (12.0f) : Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (row.name, 12, 0, w - 24, h, juce::Justification::centredLeft, true);
        }
        void paintOverChildren (juce::Graphics& g) override
        {
            if (dropRow < 0) return;
            g.setColour (Theme::accent);
            if (isSource) g.drawRect (getLocalBounds(), 2);
            else          g.fillRect (4, juce::jlimit (0, getHeight() - 2, getRowPosition (dropRow, true).getY() - 1), getWidth() - 8, 2);
        }

        void selectedRowsChanged (int) override                                       { owner.updateButtons(); }
        void listBoxItemDoubleClicked (int i, const juce::MouseEvent&) override       { activate (i); }
        void returnKeyPressed (int i) override                                        { activate (i); }
        void deleteKeyPressed (int i) override                                        { if (! isSource) owner.remove (i); }
        void activate (int i)
        {
            if (! juce::isPositiveAndBelow (i, (int) rows.size()) || ! rows[(size_t) i].isItem) return;
            if (isSource) owner.add (rows[(size_t) i].id, owner.shown.getSelectedRow() + 1);
            else          owner.remove (i);
        }

        juce::var getDragSourceDescription (const juce::SparseSet<int>& chosen) override
        {
            return chosen.size() > 0 && rows[(size_t) chosen[0]].isItem ? juce::var (chosen[0]) : juce::var();
        }
        bool isInterestedInDragSource (const SourceDetails& d) override   { return dynamic_cast<ItemList*> (d.sourceComponent.get()) != nullptr; }
        void itemDragMove (const SourceDetails& d) override
        {
            dropRow = isSource ? 0 : juce::jlimit (0, getNumRows(), getInsertionIndexForPosition (d.localPosition.x, d.localPosition.y));
            repaint();
        }
        void itemDragExit (const SourceDetails&) override   { dropRow = -1; repaint(); }
        void itemDropped (const SourceDetails& d) override
        {
            const int at = std::exchange (dropRow, -1), from = (int) d.description;
            repaint();
            auto* source = dynamic_cast<ItemList*> (d.sourceComponent.get());
            if (source == nullptr || at < 0) return;
            if (source == this) { if (! isSource) owner.moveRow (from, at); }
            else if (isSource)  owner.remove (from);
            else                owner.add (source->rows[(size_t) from].id, at);
        }

    private:
        ArrangementEditor& owner;
        const bool isSource;
        std::vector<Row> rows;
        int dropRow = -1;
    };

    // The first heading has no token of its own.
    int headings() const              { return Aerion::Arrangement::infoOf (place).parts.isEmpty() ? 0 : 1; }
    int tokenOf (int row) const       { return row - headings(); }
    int rowOf (int token) const       { return token + headings(); }

    void insertToken (const juce::String& id, int row)
    {
        auto tokens = Aerion::Arrangement::get (place);
        int at = row <= 0 ? tokens.size() : juce::jlimit (0, tokens.size(), tokenOf (row));
        tokens.insert (at, id);
        use (tokens);
        shown.selectRow (rowOf (juce::jmin (at, Aerion::Arrangement::get (place).size() - 1)));
    }

    void move (int by)
    {
        const int row = shown.getSelectedRow();
        if (row >= 0) moveRow (row, by < 0 ? row - 1 : row + 2);
    }

    void use (const juce::StringArray& tokens)
    {
        Aerion::Arrangement::set (place, tokens.joinIntoString (" "));
        changed();
    }
    void changed()
    {
        refresh();
        if (onChanged) onChanged (place);
    }
    void updateButtons()
    {
        const auto id = shown.getSelectedId();
        addButton.setEnabled (available.getSelectedId().isNotEmpty());
        removeButton.setEnabled (id.isNotEmpty() && ! Aerion::Arrangement::infoOf (place).needed.contains (id));
        upButton.setEnabled (id.isNotEmpty() && tokenOf (shown.getSelectedRow()) > 0);
        downButton.setEnabled (id.isNotEmpty() && shown.getSelectedRow() < shown.getNumRows() - 1);
        resetButton.setEnabled (! Aerion::Arrangement::isStandard (place));
    }

    const Aerion::Arrangement::Place place;
    std::function<void (Aerion::Arrangement::Place)> onChanged;
    juce::TextEditor search;
    juce::TextButton addButton, removeButton, upButton, downButton, gapButton, resetButton;
    ItemList available { *this, true }, shown { *this, false };
    juce::Rectangle<int> leftLabel, rightLabel;
};

//==============================================================================
/** How Aerion acts: one list per choice, by what it is about. */
class BehaviourEditor : public juce::Component
{
public:
    explicit BehaviourEditor (std::function<void()> changed) : onChanged (std::move (changed))
    {
        for (auto& o : Aerion::Behaviour::options())
        {
            auto* box = boxes.add (new juce::ComboBox());
            for (int i = 0; i < (int) o.choices.size(); ++i) box->addItem (o.choices[(size_t) i].name, i + 1);
            box->setTitle (juce::String (o.section) + ": " + o.name);
            box->onChange = [this, &o, box]
            {
                const int i = box->getSelectedItemIndex();
                if (i < 0) return;
                Aerion::Behaviour::set (o.id, o.choices[(size_t) i].id);
                resetButton.setEnabled (! Aerion::Behaviour::values().empty());
                if (onChanged) onChanged();
            };
            content.addAndMakeVisible (box);
        }
        resetButton.setButtonText ("Reset");
        resetButton.setTooltip ("Everything as Aerion does it at first");
        resetButton.onClick = [this] { Aerion::Behaviour::values().clear(); refresh(); if (onChanged) onChanged(); };
        addAndMakeVisible (resetButton);
        view.setViewedComponent (&content, false);
        view.setScrollBarThickness (8);
        addAndMakeVisible (view);
        refresh();
    }

    void refresh()
    {
        auto& options = Aerion::Behaviour::options();
        for (int i = 0; i < boxes.size(); ++i)
            for (int c = 0; c < (int) options[(size_t) i].choices.size(); ++c)
                if (Aerion::Behaviour::get (options[(size_t) i].id) == options[(size_t) i].choices[(size_t) c].id)
                    boxes[i]->setSelectedItemIndex (c, juce::dontSendNotification);
        resetButton.setEnabled (! Aerion::Behaviour::values().empty());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto buttons = r.removeFromBottom (30);
        r.removeFromBottom (10);
        resetButton.setBounds (buttons.removeFromRight (76));
        view.setBounds (r);

        content.labels.clear();
        const int w = r.getWidth() - 12;
        int y = 0;
        juce::String section;
        auto& options = Aerion::Behaviour::options();
        for (int i = 0; i < boxes.size(); ++i)
        {
            auto& o = options[(size_t) i];
            if (section != o.section)
            {
                section = o.section;
                y += y > 0 ? 14 : 0;
                content.labels.push_back ({ section.toUpperCase(), { 0, y, w, 20 }, true });
                y += 26;
            }
            content.labels.push_back ({ o.name, { 0, y, 200, 28 }, false });
            boxes[i]->setBounds (208, y, w - 208, 28);
            y += 34;
        }
        content.setSize (w, y);
    }

private:
    struct Content : public juce::Component
    {
        struct Text { juce::String text; juce::Rectangle<int> area; bool heading; };
        std::vector<Text> labels;
        void paint (juce::Graphics& g) override
        {
            for (auto& l : labels)
            {
                g.setColour (l.heading ? Theme::accent : Theme::textMain);
                g.setFont (l.heading ? Theme::uiSize (9.5f).withStyle (juce::Font::bold) : Theme::uiSize (12.0f));
                g.drawText (l.text, l.area, juce::Justification::centredLeft, true);
            }
        }
    };
    std::function<void()> onChanged;
    Content content;
    juce::Viewport view;
    juce::OwnedArray<juce::ComboBox> boxes;
    juce::TextButton resetButton;
};

//==============================================================================
/** Both, as pages of one window. */
class CustomisePanel : public juce::Component
{
public:
    CustomisePanel (std::function<void (Aerion::Arrangement::Place)> arrangementChanged, std::function<void()> behaviourChanged)
    {
        tabs.setTabBarDepth (32);
        tabs.setOutline (0);
        tabs.setColour (juce::TabbedComponent::backgroundColourId, Theme::bgPanel);
        for (auto p : Aerion::Arrangement::kPlaces)
        {
            auto* page = new ArrangementEditor (p, arrangementChanged);
            pages.push_back (page);
            tabs.addTab (Aerion::Arrangement::infoOf (p).name, Theme::bgPanel, page, true);
        }
        behaviour = new BehaviourEditor (std::move (behaviourChanged));
        tabs.addTab ("Behaviour", Theme::bgPanel, behaviour, true);
        addAndMakeVisible (tabs);
        setSize (700, 560);
    }

    void showBehaviour()                       { tabs.setCurrentTabIndex (tabs.getNumTabs() - 1); }
    void showPlace (int place)                 { tabs.setCurrentTabIndex (place); }
    /** Something else changed the choices, such as another workspace. */
    void refresh()                             { for (auto* p : pages) p->refresh(); behaviour->refresh(); }
    void resized() override                    { tabs.setBounds (getLocalBounds().reduced (6)); }
    void paint (juce::Graphics& g) override    { g.fillAll (Theme::bgPanel); }

private:
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::vector<ArrangementEditor*> pages;
    BehaviourEditor* behaviour = nullptr;
};
