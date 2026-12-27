#pragma once

// The Command Palette: type to find any action, Return runs it.

#include "ViewShared.h"
#include "../Actions/ActionRegistry.h"
#include "../Actions/CommandSearch.h"

//==============================================================================
/** Covers its parent while it is open, so a click anywhere else closes it. */
class CommandPalette : public juce::Component,
                       private juce::ListBoxModel,
                       private juce::KeyListener
{
public:
    CommandPalette (const Aerion::ActionRegistry& registryToUse, const AerionKeymap& keymapToUse)
        : registry (registryToUse), keymap (keymapToUse)
    {
        setTitle ("Command Palette");
        setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);

        search.setTitle ("Search commands");
        search.setFont (Theme::uiSize (15.0f));
        search.setTextToShowWhenEmpty ("Type a command", Theme::textMuted);
        search.setColour (juce::TextEditor::backgroundColourId, Theme::bgBase);
        search.setColour (juce::TextEditor::textColourId, Theme::textMain);
        search.setColour (juce::TextEditor::outlineColourId, Theme::border);
        search.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        search.setIndents (10, 8);
        search.onTextChange = [this] { updateResults(); };
        search.addKeyListener (this);
        addAndMakeVisible (search);

        list.setTitle ("Commands");
        list.setModel (this);
        list.setRowHeight (kRowH);
        list.setWantsKeyboardFocus (false);   // typing stays in the search box
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (list);
    }

    ~CommandPalette() override
    {
        search.removeKeyListener (this);
        list.setModel (nullptr);
    }

    void open()
    {
        if (isVisible())
            return;
        previousFocus = juce::Component::getCurrentlyFocusedComponent();
        search.setText ({}, false);
        updateResults();
        setVisible (true);
        toFront (false);
        if (auto* window = getTopLevelComponent(); window != nullptr && window != this)
            window->toFront (true);   // the key may have come from a detached panel
        search.grabKeyboardFocus();
    }

    /** Hides it and gives the keyboard back to where it was. */
    void close()
    {
        if (! isVisible())
            return;
        setVisible (false);
        if (previousFocus != nullptr && previousFocus->isShowing())
            previousFocus->grabKeyboardFocus();
        else if (auto* parent = getParentComponent())
            parent->grabKeyboardFocus();
        previousFocus = nullptr;
    }

    void setQuery (const juce::String& text)
    {
        search.setText (text, false);
        updateResults();
    }

    /** The commands listed now, best first (for tests). */
    juce::StringArray getListedIds() const
    {
        juce::StringArray ids;
        for (auto& r : results)
            ids.add (r.id);
        return ids;
    }

    /** Runs the selected command and closes. One that cannot run now leaves the
        palette open. */
    bool runSelected()
    {
        const int row = list.getSelectedRow();
        if (! juce::isPositiveAndBelow (row, (int) results.size()) || ! results[(size_t) row].enabled)
            return false;
        const auto id = results[(size_t) row].id;
        close();   // first, so the command finds the keyboard focus where it was
        return registry.perform (id);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = panelBounds().toFloat();
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 18, { 0, 6 }).drawForRectangle (g, panelBounds());
        g.setColour (Theme::bgPanel);
        g.fillRoundedRectangle (r, Theme::radiusL);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r.reduced (0.5f), Theme::radiusL, 1.0f);

        if (results.empty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f));
            g.drawText ("No command matches", list.getBounds().withHeight (kRowH * 2), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = panelBounds().reduced (kPad);
        search.setBounds (area.removeFromTop (38));
        area.removeFromTop (kPad);
        list.setBounds (area);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! panelBounds().contains (e.getPosition()))
            close();
    }

    using juce::Component::keyPressed;

private:
    static constexpr int kRowH = 30, kPad = 10;

    struct Result
    {
        juce::String id, name, section, key;
        bool enabled = false, ticked = false;
    };

    juce::Rectangle<int> panelBounds() const
    {
        const int w = juce::jmin (580, getWidth() - 40);
        const int h = juce::jmin (kPad * 3 + 38 + kRowH * 12, getHeight() - 80);
        return { (getWidth() - w) / 2, juce::jmin (72, getHeight() / 8), juce::jmax (0, w), juce::jmax (0, h) };
    }

    void updateResults()
    {
        results.clear();
        const auto& actions = registry.getActions();
        for (int i : CommandSearch::find (actions, search.getText().trim()))
        {
            const auto& a = actions.getReference (i);
            if (a.id == "app.commandPalette" || ! registry.has (a.id))
                continue;
            results.push_back ({ a.id, a.name, a.section, AerionKeymap::menuText (keymap.get (a.id)),
                                 registry.isEnabled (a.id), registry.isTicked (a.id) });
        }
        // While searching, what can run now comes first, so Return runs something.
        if (search.getText().trim().isNotEmpty())
            std::stable_partition (results.begin(), results.end(), [] (const Result& r) { return r.enabled; });
        list.updateContent();
        list.selectRow (0);
        list.repaint();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key, juce::Component*) override
    {
        const int code = key.getKeyCode();
        if (code == juce::KeyPress::escapeKey)   { close();       return true; }
        if (code == juce::KeyPress::returnKey)   { runSelected(); return true; }

        const int page = juce::jmax (1, list.getNumRowsOnScreen() - 1);
        const int step = code == juce::KeyPress::downKey     ? 1
                       : code == juce::KeyPress::upKey       ? -1
                       : code == juce::KeyPress::pageDownKey ? page
                       : code == juce::KeyPress::pageUpKey   ? -page : 0;
        if (step == 0)
            return false;
        if (! results.empty())
            list.selectRow (juce::jlimit (0, (int) results.size() - 1, list.getSelectedRow() + step));
        return true;
    }

    //== list ==================================================================
    int getNumRows() override   { return (int) results.size(); }

    juce::String getNameForRow (int row) override
    {
        if (! juce::isPositiveAndBelow (row, (int) results.size()))
            return {};
        const auto& r = results[(size_t) row];
        return r.name + ", " + r.section + (r.key.isNotEmpty() ? ", " + r.key : juce::String())
                 + (r.ticked ? ", on" : "") + (r.enabled ? "" : ", not available now");
    }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) results.size()))
            return;
        const auto& r = results[(size_t) row];
        auto area = juce::Rectangle<int> (width, height);
        if (selected)
        {
            g.setColour (Theme::active.withAlpha (0.35f));
            g.fillRoundedRectangle (area.toFloat(), Theme::radiusM);
        }

        const float alpha = r.enabled ? 1.0f : 0.4f;
        area.reduce (10, 0);
        g.setFont (Theme::uiSize (11.0f));
        g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
        g.drawText (r.key, area.removeFromRight (120), juce::Justification::centredRight, true);
        g.drawText (r.section, area.removeFromRight (100), juce::Justification::centredLeft, true);
        g.setFont (Theme::uiSize (12.5f));
        g.setColour ((r.ticked ? Theme::accent : Theme::textMain).withMultipliedAlpha (alpha));
        g.drawText (r.name + (r.ticked ? "  (on)" : ""), area, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        list.selectRow (row);
        // Later: closing would hide the list while it handles this click.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CommandPalette> (this)]
        {
            if (safe != nullptr && safe->isVisible())
                safe->runSelected();
        });
    }

    const Aerion::ActionRegistry& registry;
    const AerionKeymap& keymap;
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Result> results;
    juce::Component::SafePointer<juce::Component> previousFocus;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CommandPalette)
};
