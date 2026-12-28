#pragma once

// View > Theme > Edit Theme: every colour of the theme in use, shown on the
// program while it is changed.

#include "ViewShared.h"
#include "../UI/Themes.h"

class ThemeEditorPanel : public juce::Component,
                         private juce::ListBoxModel,
                         private juce::ChangeListener
{
public:
    /** `use` puts a theme on the screen and remembers it by name. */
    ThemeEditorPanel (Theme::Palette now, std::function<void (const Theme::Palette&)> use)
        : palette (std::move (now)), onUse (std::move (use))
    {
        themeBox.setTitle ("Theme");
        themeBox.onChange = [this]
        {
            if (auto p = Theme::findTheme (themeBox.getText())) { palette = *p; useIt(); refresh(); }
        };
        addAndMakeVisible (themeBox);

        auto button = [this] (juce::TextButton& b, const char* text, const char* tip, std::function<void()> f)
        {
            b.setButtonText (text);
            b.setTooltip (tip);
            b.onClick = std::move (f);
            addAndMakeVisible (b);
        };
        button (copyButton,   "Copy",      "Makes a theme of your own from this one", [this] { makeOwn (Theme::freeThemeName ("My " + palette.name.replace ("Aerion ", {}))); refresh(); });
        button (renameButton, "Rename...", "Gives your theme another name", [this] { rename(); });
        button (deleteButton, "Delete",    "Moves your theme to the recycle bin", [this] { removeIt(); });
        button (importButton, "Import...", "Adds a theme from a file", [this] { importFile(); });
        button (exportButton, "Export...", "Saves this theme as a file to give away", [this] { exportFile(); });

        list.setModel (this);
        list.setRowHeight (28);
        list.setTitle ("Colours");
        list.setColour (juce::ListBox::backgroundColourId, Theme::bgPanel);
        addAndMakeVisible (list);

        picker.setColour (juce::ColourSelector::backgroundColourId, juce::Colours::transparentBlack);
        picker.addChangeListener (this);
        addAndMakeVisible (picker);

        warning.setColour (juce::Label::textColourId, Theme::textMain);
        warning.setFont (Theme::uiSize (10.0f));
        warning.setJustificationType (juce::Justification::topLeft);
        warning.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (warning);

        setSize (620, 560);
        refresh();
        list.selectRow (0);
    }

    ~ThemeEditorPanel() override   { picker.removeChangeListener (this); list.setModel (nullptr); }

    void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (28);
        themeBox.setBounds (top.removeFromLeft (190));
        for (auto* b : { &copyButton, &renameButton, &deleteButton, &importButton, &exportButton })
        {
            top.removeFromLeft (6);
            b->setBounds (top.removeFromLeft (b == &copyButton || b == &deleteButton ? 62 : 80));
        }
        r.removeFromTop (10);
        list.setBounds (r.removeFromLeft (270));
        r.removeFromLeft (14);
        picker.setBounds (r.removeFromTop (330));
        r.removeFromTop (10);
        warning.setBounds (r);
    }

    const Theme::Palette& getPalette() const   { return palette; }

    /** As if the colour of row `row` were picked (also for tests). */
    void setColourOf (int row, juce::Colour c)
    {
        if (colourAt (row) == c) return;
        if (palette.builtIn)   // Aerion's stay as they are: the change makes a copy
            makeOwn (Theme::freeThemeName ("My " + palette.name.replace ("Aerion ", {})));
        (row < numTokens ? palette.colours[(size_t) row] : palette.tracks[(size_t) (row - numTokens)]) = c;
        Theme::saveTheme (palette);
        useIt();
        refresh();
    }

private:
    static constexpr int numTokens = (int) std::tuple_size_v<decltype (Theme::Palette::colours)>;

    juce::Colour colourAt (int row) const
    {
        return row < numTokens ? palette.colours[(size_t) row] : palette.tracks[(size_t) (row - numTokens)];
    }

    void useIt()   { if (onUse) onUse (palette); }

    void makeOwn (const juce::String& name)
    {
        palette.name = name;
        palette.builtIn = false;
        Theme::saveTheme (palette);
        useIt();
    }

    void refresh()
    {
        themeBox.clear (juce::dontSendNotification);
        int id = 1;
        for (auto& p : Theme::builtInThemes()) themeBox.addItem (p.name, id++);
        const auto own = Theme::userThemes();
        if (! own.empty()) themeBox.addSeparator();
        for (auto& p : own) themeBox.addItem (p.name, id++);
        themeBox.setText (palette.name, juce::dontSendNotification);

        renameButton.setEnabled (! palette.builtIn);
        deleteButton.setEnabled (! palette.builtIn);

        const auto problems = Theme::problemsIn (palette);
        warning.setText (palette.builtIn && problems.isEmpty() ? juce::String ("Change a colour to start a theme of your own. Aerion's themes stay as they are.")
                         : problems.isEmpty()                  ? juce::String ("All text is easy to read.")
                                                               : problems.joinIntoString ("\n"),
                         juce::dontSendNotification);
        warning.setTooltip (warning.getText());
        list.updateContent();
        list.repaint();
        showSelected();
    }

    void showSelected()
    {
        if (const int row = list.getSelectedRow(); row >= 0)
            picker.setCurrentColour (colourAt (row), juce::dontSendNotification);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (const int row = list.getSelectedRow(); row >= 0)
            setColourOf (row, picker.getCurrentColour().withAlpha (1.0f));
    }

    //==========================================================================
    int getNumRows() override   { return numTokens + (int) palette.tracks.size(); }
    juce::String getNameForRow (int row) override
    {
        return row < numTokens ? juce::String (Theme::tokens[(size_t) row].name) : "Track: " + juce::String (Theme::trackPalette[row - numTokens].name);
    }
    void selectedRowsChanged (int) override   { showSelected(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows())) return;
        const juce::Rectangle<int> area (w, h);
        if (selected)
        {
            g.setColour (Theme::accent.withAlpha (0.2f));
            g.fillRoundedRectangle (area.toFloat().reduced (2.0f, 1.0f), 5.0f);
        }
        const auto swatch = juce::Rectangle<float> (10.0f, 5.0f, 26.0f, (float) h - 10.0f);
        g.setColour (colourAt (row));
        g.fillRoundedRectangle (swatch, 4.0f);
        g.setColour (Theme::textMuted.withAlpha (0.6f));
        g.drawRoundedRectangle (swatch, 4.0f, 1.0f);
        g.setFont (Theme::uiSize (10.5f));
        g.setColour (Theme::textMain);
        g.drawText (getNameForRow (row), area.withTrimmedLeft (46), juce::Justification::centredLeft);
        g.setFont (Theme::uiSize (9.0f));
        g.setColour (Theme::textMuted);
        g.drawText ("#" + colourAt (row).toDisplayString (false), area.withTrimmedRight (12), juce::Justification::centredRight);
    }

    //==========================================================================
    void rename()
    {
        nameWindow = std::make_unique<juce::AlertWindow> ("Rename Theme", "The new name:", juce::MessageBoxIconType::NoIcon, this);
        nameWindow->addTextEditor ("name", palette.name);
        nameWindow->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        nameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<ThemeEditorPanel> safe (this);
        nameWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result)
        {
            if (safe == nullptr) return;
            const auto name = juce::File::createLegalFileName (safe->nameWindow->getTextEditorContents ("name")).trim().substring (0, 40);
            safe->nameWindow.reset();
            if (result == 0 || name.isEmpty() || name == safe->palette.name) return;
            const auto old = Theme::fileForTheme (safe->palette.name);
            safe->palette.name = Theme::freeThemeName (name);
            if (Theme::saveTheme (safe->palette)) old.deleteFile();
            safe->useIt();
            safe->refresh();
        }));
    }

    void removeIt()
    {
        if (palette.builtIn || ! Theme::fileForTheme (palette.name).moveToTrash()) return;
        palette = Theme::builtInThemes().front();
        useIt();
        refresh();
    }

    void importFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import Theme", juce::File(), "*.aeriontheme");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
        {
            const auto f = c.getResult();
            if (f == juce::File()) return;
            std::optional<Theme::Palette> p;
            if (f.getSize() < 64 * 1024)
                if (auto xml = juce::parseXML (f)) p = Theme::Palette::fromXml (*xml);
            if (! p)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Import Theme", "This file is not an Aerion theme.");
                return;
            }
            palette = *p;
            makeOwn (Theme::freeThemeName (p->name));
            refresh();
        });
    }

    void exportFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Export Theme", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                                           .getChildFile (palette.name + ".aeriontheme"), "*.aeriontheme");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& c)
        {
            if (const auto f = c.getResult(); f != juce::File() && ! palette.toXml()->writeTo (f.withFileExtension ("aeriontheme")))
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Export Theme", "The file could not be written.");
        });
    }

    Theme::Palette palette;
    std::function<void (const Theme::Palette&)> onUse;
    juce::ComboBox themeBox;
    juce::TextButton copyButton, renameButton, deleteButton, importButton, exportButton;
    juce::ListBox list;
    juce::ColourSelector picker { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
 | juce::ColourSelector::showColourspace };
    juce::Label warning;
    std::unique_ptr<juce::AlertWindow> nameWindow;
    std::unique_ptr<juce::FileChooser> chooser;
};
