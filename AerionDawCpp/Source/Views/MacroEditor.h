#pragma once

// Edit > Macros > Edit Macros: a list of macros, the steps of the chosen one, and
// the actions that can be added to it.

#include "ViewShared.h"
#include "../Actions/Macros.h"
#include "CommandPalette.h"

class MacroEditor final : public juce::Component
{
public:
    /** `changed` gets the whole list after every change; `run` tries a macro and
        returns what to say about it. */
    MacroEditor (Aerion::MacroList list, const AerionKeymap& km,
                 std::function<void (const Aerion::MacroList&)> changedFn,
                 std::function<juce::String (const Aerion::Macro&)> runFn, std::function<void()> shortcutsFn)
        : macros (std::move (list)), keymap (km), changed (std::move (changedFn)), run (std::move (runFn))
    {
        for (auto [l, model, title] : { std::tuple { &macroList, &macroModel, "Macros" }, { &stepList, &stepModel, "Steps" }, { &actionList, &actionModel, "Actions" } })
        {
            l->setModel (model);
            l->setRowHeight (24);
            l->setTitle (title);
            l->setColour (juce::ListBox::backgroundColourId, Theme::bgBase);
            addAndMakeVisible (*l);
        }
        for (auto [l, text] : { std::pair { &macrosLabel, "MACROS" }, { &stepsLabel, "STEPS, FROM TOP TO BOTTOM" }, { &actionsLabel, "ACTIONS TO ADD" } })
        {
            l->setText (text, juce::dontSendNotification);
            l->setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            l->setColour (juce::Label::textColourId, Theme::textMuted);
            addAndMakeVisible (*l);
        }
        auto button = [this] (juce::TextButton& b, const char* text, const char* tip, std::function<void()> click)
        {
            b.setButtonText (text);
            b.setTooltip (tip);
            b.onClick = std::move (click);
            addAndMakeVisible (b);
        };
        button (newBtn,    "New",    "Makes an empty macro", [this] { addMacro(); });
        button (deleteBtn, "Delete", "Deletes the chosen macro", [this] { deleteMacro(); });
        button (upBtn,     "Up",     "Runs this step earlier", [this] { moveStep (-1); });
        button (downBtn,   "Down",   "Runs this step later", [this] { moveStep (1); });
        button (removeBtn, "Remove", "Takes this step out", [this] { removeStep(); });
        button (addBtn,    "Add Step", "Adds the chosen action after the chosen step", [this] { addStep(); });
        button (runBtn,    "Run",    "Runs the macro now. One undo takes it all back", [this]
        {
            if (auto* m = current()) say (run (*m));
        });
        button (keyBtn,    "Set Key...", "Gives the macro a keyboard shortcut", std::move (shortcutsFn));
        button (importBtn, "Import...", "Adds macros from a file", [this] { importFile(); });
        button (exportBtn, "Export...", "Saves all your macros to a file", [this] { exportFile(); });

        name.setTitle ("Macro name");
        name.setInputRestrictions (60);
        name.onTextChange = [this]
        {
            if (auto* m = current(); m != nullptr && name.getText().trim().isNotEmpty() && m->name != name.getText().trim())
            {
                m->name = name.getText().trim();
                tell();
                macroList.repaint();
            }
        };
        addAndMakeVisible (name);
        search.setTitle ("Find an action");
        search.setTextToShowWhenEmpty ("Find an action", Theme::textMuted);
        search.onTextChange = [this] { findActions(); };
        search.onReturnKey = [this] { addStep(); };
        addAndMakeVisible (search);
        status.setFont (Theme::uiSize (10.5f));
        status.setColour (juce::Label::textColourId, Theme::textMuted);
        addAndMakeVisible (status);

        findActions();
        macroList.updateContent();
        macroList.selectRow (0);
        showMacro();
        setSize (820, 500);
    }

    //== also for tests ========================================================
    const Aerion::MacroList& getMacros() const noexcept   { return macros; }
    void addMacro()
    {
        if ((int) macros.size() >= Aerion::Macros::maxMacros) return;
        macros.push_back (Aerion::Macro::create ("Macro " + juce::String ((int) macros.size() + 1)));
        tell();
        macroList.updateContent();
        macroList.selectRow ((int) macros.size() - 1);
        showMacro();
        if (isShowing()) { name.grabKeyboardFocus(); name.selectAll(); }
    }
    void setSearch (const juce::String& text)   { search.setText (text, juce::dontSendNotification); findActions(); }
    void addStep()
    {
        auto* m = current();
        const int row = actionList.getSelectedRow();
        if (m == nullptr || ! juce::isPositiveAndBelow (row, found.size()) || m->steps.size() >= Aerion::Macros::maxSteps) return;
        const int at = stepList.getSelectedRow() < 0 ? m->steps.size() : stepList.getSelectedRow() + 1;
        m->steps.insert (at, found[row]);
        stepsChanged (at);
    }
    void moveStep (int by)
    {
        auto* m = current();
        const int row = stepList.getSelectedRow();
        if (m == nullptr || ! juce::isPositiveAndBelow (row, m->steps.size()) || ! juce::isPositiveAndBelow (row + by, m->steps.size())) return;
        m->steps.move (row, row + by);
        stepsChanged (row + by);
    }
    void removeStep()
    {
        auto* m = current();
        const int row = stepList.getSelectedRow();
        if (m == nullptr || ! juce::isPositiveAndBelow (row, m->steps.size())) return;
        m->steps.remove (row);
        stepsChanged (juce::jmin (row, m->steps.size() - 1));
    }

    void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }

    void resized() override
    {
        auto b = getLocalBounds().reduced (12);
        auto bottom = b.removeFromBottom (28);
        importBtn.setBounds (bottom.removeFromLeft (84)); bottom.removeFromLeft (6);
        exportBtn.setBounds (bottom.removeFromLeft (84)); bottom.removeFromLeft (12);
        status.setBounds (bottom);
        b.removeFromBottom (10);

        auto left = b.removeFromLeft (200);   b.removeFromLeft (14);
        auto right = b.removeFromRight (270); b.removeFromRight (14);

        macrosLabel.setBounds (left.removeFromTop (20));
        auto row = left.removeFromBottom (28);
        newBtn.setBounds (row.removeFromLeft (97)); row.removeFromLeft (6); deleteBtn.setBounds (row);
        left.removeFromBottom (6);
        macroList.setBounds (left);

        name.setBounds (b.removeFromTop (28));
        b.removeFromTop (8);
        stepsLabel.setBounds (b.removeFromTop (20));
        row = b.removeFromBottom (28);
        runBtn.setBounds (row.removeFromLeft (row.getWidth() / 2 - 3)); row.removeFromLeft (6); keyBtn.setBounds (row);
        b.removeFromBottom (6);
        row = b.removeFromBottom (28);
        const int third = (row.getWidth() - 12) / 3;
        upBtn.setBounds (row.removeFromLeft (third)); row.removeFromLeft (6);
        downBtn.setBounds (row.removeFromLeft (third)); row.removeFromLeft (6);
        removeBtn.setBounds (row);
        b.removeFromBottom (6);
        stepList.setBounds (b);

        actionsLabel.setBounds (right.removeFromTop (20));
        search.setBounds (right.removeFromTop (28));
        right.removeFromTop (6);
        addBtn.setBounds (right.removeFromBottom (28));
        right.removeFromBottom (6);
        actionList.setBounds (right);
    }

private:
    struct Model final : juce::ListBoxModel
    {
        using Text = std::function<juce::String (int)>;
        Model (std::function<int()> r, Text t, Text n, std::function<void()> c, std::function<void()> u)
            : rows (std::move (r)), text (std::move (t)), note (std::move (n)), chosen (std::move (c)), used (std::move (u)) {}

        std::function<int()> rows;
        std::function<juce::String (int)> text, note;
        std::function<void()> chosen, used;

        int getNumRows() override                         { return rows ? rows() : 0; }
        juce::String getNameForRow (int row) override     { return text (row); }
        void selectedRowsChanged (int) override           { if (chosen) chosen(); }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override   { if (used) used(); }
        void returnKeyPressed (int) override              { if (used) used(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row >= getNumRows()) return;
            if (selected) { g.setColour (Theme::active.withAlpha (0.35f)); g.fillRoundedRectangle (1.0f, 1.0f, (float) w - 2.0f, (float) h - 2.0f, 3.0f); }
            auto area = juce::Rectangle<int> (w, h).reduced (8, 0);
            g.setFont (Theme::uiSize (9.5f));
            g.setColour (Theme::textMuted);
            if (const auto n = note ? note (row) : juce::String(); n.isNotEmpty())
                g.drawText (n, area.removeFromRight (juce::jmin (90, w / 3)), juce::Justification::centredRight, true);
            g.setFont (Theme::uiSize (11.0f));
            g.setColour (Theme::textMain);
            g.drawText (text (row), area, juce::Justification::centredLeft, true);
        }
    };

    Aerion::Macro* current()
    {
        const int row = macroList.getSelectedRow();
        return juce::isPositiveAndBelow (row, (int) macros.size()) ? &macros[(size_t) row] : nullptr;
    }

    void showMacro()
    {
        auto* m = current();
        name.setText (m != nullptr ? m->name : juce::String(), juce::dontSendNotification);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &name, &deleteBtn, &upBtn, &downBtn, &removeBtn, &addBtn, &runBtn, &keyBtn })
            c->setEnabled (m != nullptr);
        stepList.updateContent();
        stepList.selectRow (m != nullptr ? m->steps.size() - 1 : -1);
        stepList.repaint();
        exportBtn.setEnabled (! macros.empty());
        say (macros.empty() ? "A macro runs several actions with one key. Click New to make one." : "");
    }

    void stepsChanged (int select)
    {
        tell();
        stepList.updateContent();
        stepList.selectRow (select);
        stepList.repaint();
        macroList.repaint();
    }

    void deleteMacro()
    {
        const int row = macroList.getSelectedRow();
        if (current() == nullptr) return;
        auto remove = [safe = juce::Component::SafePointer<MacroEditor> (this), id = current()->id]
        {
            if (safe == nullptr) return;
            auto& list = safe->macros;
            list.erase (std::remove_if (list.begin(), list.end(), [&] (auto& m) { return m.id == id; }), list.end());
            safe->tell();
            safe->macroList.updateContent();
            safe->macroList.repaint();
            safe->showMacro();
        };
        if (current()->steps.isEmpty()) { remove(); return; }
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Delete Macro",
            "Delete \"" + macros[(size_t) row].name + "\"? This cannot be undone.", "Delete", "Cancel", this,
            juce::ModalCallbackFunction::create ([remove] (int ok) { if (ok != 0) remove(); }));
    }

    void findActions()
    {
        found.clear();
        const auto actions = AerionActionCatalog::actions();
        for (int i : CommandSearch::find (actions, search.getText().trim()))
            if (Aerion::Macros::canBeStep (actions[i].id)) { found.add (actions[i].id); }
        actionList.updateContent();
        actionList.selectRow (0);
        actionList.repaint();
    }

    void tell()   { if (changed) changed (macros); }
    void say (const juce::String& text)   { status.setText (text, juce::dontSendNotification); }

    void exportFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Export Macros", juce::File(), "*.aerionmacros");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<MacroEditor> (this)] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (safe == nullptr || f == juce::File()) return;
                const bool ok = Aerion::Macros::toXml (safe->macros)->writeTo (f.withFileExtension ("aerionmacros"));
                safe->say (ok ? "Saved to " + f.withFileExtension ("aerionmacros").getFileName() + "." : juce::String ("The file could not be written."));
            });
    }

    void importFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import Macros", juce::File(), "*.aerionmacros");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<MacroEditor> (this)] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (safe == nullptr || f == juce::File()) return;
                const auto xml = f.getSize() < 4 * 1024 * 1024 ? juce::XmlDocument::parse (f) : nullptr;
                juce::StringArray dropped;
                const auto list = xml != nullptr ? Aerion::Macros::fromXml (*xml, &dropped) : std::nullopt;
                if (! list) { safe->say ("This is not a macro file."); return; }
                Aerion::Macros::merge (safe->macros, *list);
                safe->tell();
                safe->macroList.updateContent();
                safe->macroList.selectRow ((int) safe->macros.size() - 1);
                safe->showMacro();
                safe->say (juce::String ((int) list->size()) + (list->size() == 1 ? " macro added." : " macros added.")
                            + (dropped.isEmpty() ? juce::String() : " Left out, as this Aerion cannot run them in a macro: " + dropped.joinIntoString (", ")));
            });
    }

    Aerion::MacroList macros;
    const AerionKeymap& keymap;
    std::function<void (const Aerion::MacroList&)> changed;
    std::function<juce::String (const Aerion::Macro&)> run;
    juce::StringArray found;

    Model macroModel { [this] { return (int) macros.size(); }, [this] (int r) { return macros[(size_t) r].name; },
                       [this] (int r) { return AerionKeymap::menuText (keymap.get (macros[(size_t) r].id)); }, [this] { showMacro(); }, {} };
    Model stepModel  { [this] { auto* m = current(); return m != nullptr ? m->steps.size() : 0; },
                       [this] (int r) { return juce::String (r + 1) + ".  " + Aerion::Macros::nameOf (current()->steps[r]); }, {}, {}, {} };
    Model actionModel { [this] { return found.size(); }, [this] (int r) { return Aerion::Macros::nameOf (found[r]); },
                        [this] (int r) { return AerionKeymap::menuText (keymap.get (found[r])); }, {}, [this] { addStep(); } };
    juce::ListBox macroList, stepList, actionList;
    juce::Label macrosLabel, stepsLabel, actionsLabel, status;
    juce::TextEditor name, search;
    juce::TextButton newBtn, deleteBtn, upBtn, downBtn, removeBtn, addBtn, runBtn, keyBtn, importBtn, exportBtn;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MacroEditor)
};
