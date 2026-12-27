#pragma once

// Right-hand Browser panel (files, plugins, cloud, assistant).

#include "ViewShared.h"
#include "../Devices/Riffs.h"

//==============================================================================
// Right-hand placeholder browser.
class Browser : public juce::Component,
                public juce::ChangeListener,
                private juce::ScrollBar::Listener
{
public:
    Browser (AudioEngineManager& ae) : audioEngine (ae),
                                       thumb (512, formatManager, thumbCache)
    {
        formatManager.registerBasicFormats();
        thumb.addChangeListener (this);

        currentDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects");
        if (! currentDir.isDirectory())
            currentDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        if (! currentDir.isDirectory())
            currentDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        refreshFileCache();

        searchBox.setTitle ("Search plugins");
        searchBox.setTextToShowWhenEmpty ("Search plugins", Theme::textMuted.withAlpha (0.8f));
        searchBox.setFont (Theme::uiSize (11.0f));
        searchBox.setIndents (28, 0);
        searchBox.setJustification (juce::Justification::centredLeft);
        searchBox.setColour (juce::TextEditor::backgroundColourId,     Theme::bgBase);
        searchBox.setColour (juce::TextEditor::textColourId,           Theme::textMain);
        searchBox.setColour (juce::TextEditor::outlineColourId,        Theme::border);
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        searchBox.onTextChange = [this] { scrollBar.setCurrentRangeStart (0.0); repaint(); };
        // Esc clears the search first, then leaves the box.
        searchBox.onEscapeKey  = [this]
        {
            if (searchBox.isEmpty()) giveAwayKeyboardFocus();
            else                     searchBox.setText ({}, true);
        };
        addAndMakeVisible (searchBox);

        scrollBar.setAutoHide (true);
        scrollBar.addListener (this);
        addAndMakeVisible (scrollBar);
    }

    ~Browser() override
    {
        scrollBar.removeListener (this);
        thumb.removeChangeListener (this);
    }

    void resized() override
    {
        searchBox.setBounds (8, 38, getWidth() - 16, 26);
        const auto list = listArea();
        scrollBar.setBounds (list.withLeft (getWidth() - 9).withWidth (7));
        if (assistant != nullptr)
            assistant->setBounds (getLocalBounds().withTrimmedTop (33).reduced (1, 0).withTrimmedBottom (1));
    }

    /** Filters the plugin list as if `text` were typed (for tests). */
    void setSearchText (const juce::String& text)   { searchBox.setText (text, true); }

    /** The plugins the list shows now: sorted by maker and name, and, when
        something is typed, only those whose name, maker, category or format
        contain every word of it. */
    static juce::Array<juce::PluginDescription> filterPlugins (juce::Array<juce::PluginDescription> types, const juce::String& search)
    {
        const auto words = juce::StringArray::fromTokens (search.trim(), " ", {});
        for (int i = types.size(); --i >= 0;)
        {
            const auto& d = types.getReference (i);
            const auto text = d.name + " " + d.descriptiveName + " " + d.manufacturerName + " " + d.category + " " + d.pluginFormatName;
            for (auto& w : words)
                if (w.isNotEmpty() && ! text.containsIgnoreCase (w))
                {
                    types.remove (i);
                    break;
                }
        }

        std::sort (types.begin(), types.end(), [] (const auto& a, const auto& b)
        {
            if (const int maker = a.manufacturerName.compareIgnoreCase (b.manufacturerName); maker != 0)
                return maker < 0;
            return a.name.compareIgnoreCase (b.name) < 0;
        });
        return types;
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (listArea().contains (e.getPosition()))
            scrollBar.setCurrentRangeStart (scrollBar.getCurrentRangeStart() - wheel.deltaY * 180.0);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }

    enum class Tab { plugins, files, cloud, assistant };

    /** Offers the Assistant tab. The panel belongs to the caller; null while it
        is in a window of its own. */
    void setAssistant (juce::Component* panel)
    {
        if (assistant != nullptr)
            removeChildComponent (assistant);
        assistant = panel;
        assistantOffered = true;
        if (assistant != nullptr)
            addChildComponent (assistant);
        else if (tab == Tab::assistant)
            tab = Tab::plugins;
        showTab (tab);
    }
    void showAssistant()   { showTab (Tab::assistant); }

    /** Opens the ready-made MIDI patterns in the Files tab. */
    void showBeatsAndRiffs()
    {
        if (! isInLibrary()) beforeLibrary = currentDir;
        currentDir = Devices::Riffs::writeLibrary();
        selectedFile = juce::File();
        refreshFileCache();
        showTab (Tab::files);
    }

    /** Takes the tab away again. */
    void removeAssistant()
    {
        setAssistant (nullptr);
        assistantOffered = false;
        showTab (tab);
    }

    /** The Assistant tab was clicked while the panel is in its own window. */
    std::function<void()> onAssistantWindowWanted;

    std::function<void (const juce::PluginDescription&)> onPluginPicked;
    std::function<void (const juce::File&)>              onFilePicked;
    std::function<void (const juce::File&)>              onFileDoubleClicked;
    std::function<void()>                                onRescanRequested;

    void setDriveClient (GoogleDriveClient* client)
    {
        driveClient = client;
        if (driveClient != nullptr)
        {
            driveClient->onLoginStateChanged = [this] (bool) { repaint(); };
            driveClient->onFilesListed = [this] (juce::Array<GoogleDriveClient::DriveFile> files)
            {
                driveFiles    = std::move (files);
                driveLoading  = false;
                repaint();
            };
        }
    }

    void setDriveFiles (juce::Array<GoogleDriveClient::DriveFile> files)
    {
        driveFiles = std::move (files);
        driveLoading = false;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        Theme::fillBackgroundGradient (g, getLocalBounds());
        g.setColour (Theme::border.withAlpha (0.7f));
        g.drawRect (getLocalBounds(), 1);

        auto header = getLocalBounds().removeFromTop(32);
        Theme::fillVerticalGradient (g, header, Theme::surface.brighter (0.08f), Theme::surface.darker (0.06f));
        g.setColour(Theme::border);
        g.drawLine(0.0f, 32.0f, (float)getWidth(), 32.0f);

        // Rescan button (Plugins tab only).
        if (tab == Tab::plugins)
        {
            rescanBtn = header.removeFromRight (60).reduced (4, 6);
            bool scanning = audioEngine.isScanningPlugins();
            g.setColour (scanning ? Theme::active.withAlpha (0.2f) : Theme::surface);
            g.fillRoundedRectangle (rescanBtn.toFloat(), 3.0f);
            g.setColour (scanning ? Theme::active : Theme::border);
            g.drawRoundedRectangle (rescanBtn.toFloat(), 3.0f, 1.0f);
            g.setColour (scanning ? Theme::active : Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
            g.drawText (scanning ? "SCANNING" : "RESCAN", rescanBtn, juce::Justification::centred);
        }
        else
        {
            rescanBtn = {};
        }

        // Each tab as wide as its name needs, the space left over shared out.
        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        struct TabHeader { juce::Rectangle<int>* bounds; const char* label; Tab tab; };
        std::vector<TabHeader> tabs { { &pluginsTabBounds, "Plugins", Tab::plugins }, { &filesTabBounds, "Files", Tab::files },
                                      { &cloudTabBounds, "Cloud", Tab::cloud } };
        assistantTabBounds = {};
        if (assistantOffered)
            tabs.push_back ({ &assistantTabBounds, "Refract", Tab::assistant });
        int textW = 0;
        for (auto& t : tabs)
            textW += juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t.label);
        const int spare = juce::jmax (0, header.getWidth() - textW) / (int) tabs.size();
        for (auto& t : tabs)
            *t.bounds = &t == &tabs.back() ? header
                                           : header.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t.label) + spare);

        for (auto& [bounds, label, t] : tabs)
        {
            const auto b = *bounds;
            bool active = (tab == t);
            g.setColour (active ? Theme::active : Theme::textMuted);
            g.drawText (label, b, juce::Justification::centred);
            if (active)
                g.fillRect ((float)b.getX(), (float)(b.getBottom() - 2), (float)b.getWidth(), 2.0f);
        }

        rowBounds.clearQuick();
        rowDescs.clearQuick();
        rowFiles.clearQuick();

        if (tab == Tab::plugins) paintPluginList (g);
        else if (tab == Tab::files) paintFileList (g);
        else if (tab == Tab::cloud) paintCloudTab (g);

        // Waveform preview strip at the bottom (files tab only)
        if (tab == Tab::files)
        {
            auto pa = getLocalBounds().removeFromBottom (kPreviewH);
            g.setColour (Theme::bgPanel.darker (0.08f));
            g.fillRect (pa);
            g.setColour (Theme::border);
            g.drawLine (0.0f, (float) pa.getY(), (float) getWidth(), (float) pa.getY(), 1.0f);

            if (selectedFile.existsAsFile() && thumb.isFullyLoaded() && thumb.getTotalLength() > 0.0)
            {
                auto wa = pa.reduced (8, 10);
                auto wf = wa.withTrimmedBottom (14);
                g.setColour (juce::Colours::black.withAlpha (0.65f));
                thumb.drawChannels (g, wf, 0.0, thumb.getTotalLength(), 1.0f);

                g.setColour (Theme::textMain.withAlpha (1.0f));
                thumb.drawChannels (g, wf, 0.0, thumb.getTotalLength(), 1.0f);
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    g.addTransform (juce::AffineTransform::translation (0.0f, -1.0f));
                    thumb.drawChannels (g, wf, 0.0, thumb.getTotalLength(), 1.0f);
                }
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    g.addTransform (juce::AffineTransform::translation (0.0f,  1.0f));
                    thumb.drawChannels (g, wf, 0.0, thumb.getTotalLength(), 1.0f);
                }
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (9.0f));
                g.drawText (selectedFile.getFileName(), wa.withTop (wa.getBottom() - 13),
                            juce::Justification::centred);
            }
            else if (selectedFile.existsAsFile() && selectedFile.hasFileExtension ("mid;midi"))
            {
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (11.0f));
                g.drawText ("MIDI file: double-click or drag to import", pa, juce::Justification::centred);
            }
            else if (selectedFile.existsAsFile())
            {
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (11.0f));
                g.drawText ("Loading preview...", pa, juce::Justification::centred);
            }
            else
            {
                g.setColour (Theme::textMuted.withAlpha (0.5f));
                g.setFont (Theme::uiSize (11.0f));
                g.drawText ("Click an audio file to preview", pa, juce::Justification::centred);
            }
        }
    }

    void paintPluginList (juce::Graphics& g)
    {
        auto& fm    = audioEngine.getEngine().getPluginManager().pluginFormatManager;
        auto& known = audioEngine.getEngine().getPluginManager().knownPluginList;
        const auto all = known.getTypes();
        const auto list = listArea();

        g.setFont (Theme::uiSize (11.0f));

        if (all.isEmpty())
        {
            int y = list.getY();
            setContentHeight (0);
            g.setColour (Theme::textMuted);
            g.drawText (audioEngine.isScanningPlugins() ? "Scanning plugins..." : "No plugins found.",
                        12, y, getWidth() - 16, 22, juce::Justification::centredLeft);
            y += 22;
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (juce::String::formatted ("Formats registered: %d", fm.getNumFormats()),
                        12, y, getWidth() - 16, 18, juce::Justification::centredLeft);
            y += 18;
            for (int i = 0; i < fm.getNumFormats(); ++i)
                if (auto* fmt = fm.getFormat (i))
                {
                    g.drawText ("  " + fmt->getName(), 12, y, getWidth() - 16, 16, juce::Justification::centredLeft);
                    y += 16;
                }
            return;
        }

        const auto types = filterPlugins (all, searchBox.getText());

        if (types.isEmpty())
        {
            setContentHeight (0);
            g.setColour (Theme::textMuted);
            g.drawText ("No plugins match \"" + searchBox.getText().trim() + "\".",
                        list.withHeight (22).reduced (12, 0), juce::Justification::centredLeft);
            return;
        }

        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (list);

        constexpr int kMakerH = 20, kRowH = 22;
        const int top = list.getY() - scrollOffset();
        int y = top;
        const juce::String* maker = nullptr;

        for (auto& d : types)
        {
            if (maker == nullptr || ! maker->equalsIgnoreCase (d.manufacturerName))
            {
                maker = &d.manufacturerName;
                if (y + kMakerH > list.getY() && y < list.getBottom())
                {
                    g.setColour (Theme::textMuted);
                    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                    g.drawText (d.manufacturerName.isEmpty() ? juce::String ("OTHER") : d.manufacturerName.toUpperCase(),
                                12, y, getWidth() - 28, kMakerH, juce::Justification::centredLeft);
                }
                y += kMakerH;
            }

            const juce::Rectangle<int> row (8, y, getWidth() - 20, kRowH);
            y += kRowH;

            // Only the visible part of a row takes the mouse.
            const auto visible = row.getIntersection (list);
            if (visible.isEmpty())
                continue;

            rowBounds.add (visible);
            rowDescs.add (d);

            auto text = row.withTrimmedLeft (12).withTrimmedRight (6);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (d.pluginFormatName, text.removeFromRight (42), juce::Justification::centredRight);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (11.0f));
            g.drawText (d.name, text, juce::Justification::centredLeft, true);
        }

        setContentHeight (y - top);
    }

    void paintFileList (juce::Graphics& g)
    {
        // Path strip.
        juce::Rectangle<int> path (8, 38, getWidth() - 16, 20);
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f));
        const auto library = Devices::Riffs::libraryFolder();
        g.drawText (currentDir == library ? juce::String ("Beats & Riffs")
                    : isInLibrary()       ? "Beats & Riffs / " + currentDir.getRelativePathFrom (library).replaceCharacter ('\\', '/').replace ("/", " / ")
                                          : currentDir.getFullPathName(), path, juce::Justification::centredLeft);

        const auto list = listArea();
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (list);

        const int top = list.getY() - scrollOffset();
        int y = top;
        g.setFont (Theme::uiSize (11.0f));

        if (! isInLibrary())
        {
            const juce::Rectangle<int> r (8, y, getWidth() - 20, 26);
            rowBounds.add (r.getIntersection (list));
            rowFiles.add (Devices::Riffs::libraryFolder());
            rowDescs.add ({});
            g.setColour (Theme::accent.withAlpha (0.16f));
            g.fillRoundedRectangle (r.reduced (0, 2).toFloat(), 4.0f);
            g.setColour (Theme::textMain);
            g.drawText ("Beats & Riffs", r.withTrimmedLeft (12), juce::Justification::centredLeft);
            g.setColour (Theme::textMuted);
            g.drawText (">", r.withTrimmedRight (8), juce::Justification::centredRight);
            y += 28;
        }

        // Up directory entry.
        if (currentDir.getParentDirectory() != currentDir)
        {
            juce::Rectangle<int> r (8, y, getWidth() - 20, 22);
            rowBounds.add (r.getIntersection (list));
            rowFiles.add (parentFolder());
            rowDescs.add ({});

            paintSelection (g, r, parentFolder());
            g.setColour (Theme::active);
            g.drawText ("..", r.withTrimmedLeft (12), juce::Justification::centredLeft);
            y += 22;
        }

        for (auto& f : cachedFileChildren)
        {
            const juce::Rectangle<int> r (8, y, getWidth() - 20, 22);
            y += 22;
            if (! r.intersects (list))
                continue;

            rowBounds.add (r.getIntersection (list));
            rowFiles.add (f);
            rowDescs.add ({});

            paintSelection (g, r, f);
            g.setColour (f.isDirectory() ? Theme::active : Theme::textMain);
            g.drawText ((f.isDirectory() ? juce::String ("[D] ") : juce::String ("    ")) + f.getFileName(),
                        r.withTrimmedLeft (12), juce::Justification::centredLeft);
        }

        setContentHeight (y - top);
    }

    // Compact "chip" shown under the cursor while dragging a plugin or file,
    // instead of a snapshot of the whole browser panel.
    juce::ScaledImage makeDragChip (const juce::String& label)
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint (getScreenBounds().getCentre());
        const float scale = display != nullptr ? juce::jmax (1.0f, (float) display->scale) : 1.0f;
        const auto font = Theme::uiSize (11.0f).withStyle (juce::Font::bold);
        const int textW = (int) font.getStringWidth (label);
        const int w = juce::jlimit (110, 280, textW + 44), h = 30;

        // The same chip as a plugin dragged in the insert bar: shadow, face, grip, name.
        juce::Image img (juce::Image::ARGB, juce::roundToInt (w * scale), juce::roundToInt (h * scale), true);
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto r = juce::Rectangle<float> (2.0f, 1.0f, (float) w - 4.0f, (float) h - 5.0f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRoundedRectangle (r.translated (0.0f, 2.5f), 8.0f);
            g.setGradientFill (juce::ColourGradient (Theme::surface.brighter (0.12f), 0.0f, r.getY(),
                                                     Theme::surface.darker (0.1f), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.2f);

            const auto c = juce::Point<float> (r.getX() + 13.0f, r.getCentreY());
            g.setColour (Theme::accent.withAlpha (0.9f));
            for (int row = -1; row <= 1; ++row)
                for (int col = 0; col < 2; ++col)
                    g.fillEllipse (juce::Rectangle<float> (2.2f, 2.2f).withCentre (c.translated ((float) col * 4.0f, (float) row * 4.0f)));
            g.setColour (Theme::textMain);
            g.setFont (font);
            g.drawText (label, r.withTrimmedLeft (26.0f).withTrimmedRight (10.0f), juce::Justification::centredLeft, true);
        }
        return juce::ScaledImage (img, (double) scale);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        // Once per press: the system's own drag goes on beside the mouse messages,
        // and starting it again would drop the file twice.
        if (dragStarted || e.getDistanceFromDragStart() < 8) return;
        dragStarted = true;

        for (int i = 0; i < rowBounds.size(); ++i)
        {
            if (! rowBounds[i].contains (e.getMouseDownPosition()))
                continue;

            if (tab == Tab::plugins && i < rowDescs.size())
            {
                // Internal JUCE drag so Timeline/Mixer can receive it with position data
                auto* ddc = juce::DragAndDropContainer::findParentDragContainerFor (this);
                if (ddc != nullptr)
                {
                    juce::String payload = "PLUGIN:" + rowDescs[i].createIdentifierString();
                    ddc->startDragging (payload, this, makeDragChip (rowDescs[i].name), true);
                }
                return;
            }

            if (tab == Tab::files && i < rowFiles.size())
            {
                auto& f = rowFiles.getReference (i);
                if (f.existsAsFile() && ! f.isDirectory())
                {
                    // Start internal drag so Timeline can show ghost preview
                    auto* ddc = juce::DragAndDropContainer::findParentDragContainerFor (this);
                    if (ddc != nullptr)
                        ddc->startDragging ("AUDIOFILE:" + f.getFullPathName(), this, makeDragChip (f.getFileName()),
                                            dynamic_cast<juce::DocumentWindow*> (ddc) != nullptr);   // out of a window of its own

                    // Also start external drag for dropping into other apps/OS
                    juce::DragAndDropContainer::performExternalDragDropOfFiles (
                        { f.getFullPathName() }, false, this);
                }
                return;
            }
            break;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < rowBounds.size(); ++i)
        {
            if (rowBounds[i].contains (e.getPosition()))
            {
                if (tab == Tab::files && i < rowFiles.size())
                {
                    const auto f = rowFiles[i];
                    if (f.isDirectory())
                    {
                        // Folders open on double-click; a single click selects them.
                        currentDir = f;
                        selectedFile = juce::File();
                        scrollBar.setCurrentRangeStart (0.0);
                        refreshFileCache();
                        repaint();
                    }
                    else if (f.existsAsFile())
                    {
                        if (onFileDoubleClicked) onFileDoubleClicked (f);
                    }
                }
                return;
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStarted = false;
        if (pluginsTabBounds.contains (e.getPosition())) { showTab (Tab::plugins); return; }
        if (filesTabBounds.contains   (e.getPosition())) { showTab (Tab::files);   return; }
        if (cloudTabBounds.contains   (e.getPosition())) { showTab (Tab::cloud);   return; }

        if (assistantTabBounds.contains (e.getPosition()))
        {
            if (assistant != nullptr)          showTab (Tab::assistant);
            else if (onAssistantWindowWanted)  onAssistantWindowWanted();
            return;
        }

        if (tab == Tab::cloud || tab == Tab::assistant)
        {
            return;
        }

        if (! rescanBtn.isEmpty() && rescanBtn.contains (e.getPosition()))
        {
            if (onRescanRequested) onRescanRequested();
            repaint();
            return;
        }

        if (tab == Tab::plugins && e.mods.isPopupMenu())
        {
            for (int i = 0; i < rowBounds.size(); ++i)
            {
                if (! rowBounds[i].contains (e.getPosition()))
                    continue;

                if (i >= rowDescs.size())
                    return;

                juce::PluginDescription desc = rowDescs.getReference (i);
                if (desc.pluginFormatName == "Aerion")
                    return;   // part of Aerion: nothing to delete

                juce::PopupMenu m;
                const bool scanning = audioEngine.isScanningPlugins();
                m.addItem (1, "Delete from Plugin Browser", ! scanning);

                auto screenPos = juce::Desktop::getMousePosition();
                m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
                                 [this, desc] (int r)
                                 {
                                     if (r != 1)
                                         return;

                                     auto msg = "This removes the plugin from the browser list only.\n"
                                                "It will appear again after a manual RESCAN if it still exists on disk.";

                                     juce::Component::SafePointer<Browser> safe (this);
                                     juce::AlertWindow::showOkCancelBox (juce::AlertWindow::WarningIcon,
                                                                        "Delete plugin",
                                                                        msg + juce::String ("\n\n") + desc.name,
                                                                        "Delete", "Cancel",
                                                                        this,
                                                                        juce::ModalCallbackFunction::create ([safe, desc] (int result)
                                                                        {
                                                                            if (safe == nullptr || result == 0)
                                                                                return;

                                                                            safe->audioEngine.deletePluginFromBrowserList (desc);
                                                                            safe->repaint();
                                                                        }));
                                 });
                return;
            }
        }

        for (int i = 0; i < rowBounds.size(); ++i)
            if (rowBounds[i].contains (e.getPosition()))
            {
                if (tab == Tab::plugins)
                {
                    // Do not insert on single-click — use drag-and-drop to a track or mixer strip.
                    repaint();
                }
                else {
                    const auto f = rowFiles[i];
                    if (f == Devices::Riffs::libraryFolder() && ! isInLibrary()) {
                        showBeatsAndRiffs();
                    } else if (f.isDirectory()) {
                        selectedFile = f;   // opened by mouseDoubleClick
                        repaint();
                    } else {
                        if (f != selectedFile) {
                            selectedFile = f;
                            if (f.hasFileExtension ("mid;midi"))
                                thumb.clear();
                            else
                                thumb.setSource (new juce::FileInputSource (f));
                        }
                        if (onFilePicked) onFilePicked (f);
                        repaint();
                    }
                }
                return;
            }
    }

    void paintCloudTab (juce::Graphics& g)
    {
        int y = 60;
        int W = getWidth();

        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (14.0f).withStyle (juce::Font::bold));
        g.drawText ("CLOUD SYNC", 0, y, W, 22, juce::Justification::centred);
        y += 30;
        
        g.setFont (Theme::uiSize (12.0f));
        g.drawText ("Coming Soon", 0, y, W, 20, juce::Justification::centred);
        
        y += 40;
        g.setFont (Theme::uiSize (10.0f));
        g.drawText ("Google Drive integration", 0, y, W, 18, juce::Justification::centred);
        y += 14;
        g.drawText ("is currently inactive for", 0, y, W, 18, juce::Justification::centred);
        y += 14;
        g.drawText ("further tuning.", 0, y, W, 18, juce::Justification::centred);
    }

    /** The magnifier in the search box, and nothing in the way of its text. */
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! searchBox.isVisible())
            return;

        const auto box = searchBox.getBounds().toFloat();
        const juce::Point<float> c (box.getX() + 14.0f, box.getCentreY() - 1.0f);
        g.setColour (searchBox.hasKeyboardFocus (true) ? Theme::accent : Theme::textMuted);
        g.drawEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (c), 1.4f);
        g.drawLine ({ c.translated (3.0f, 3.0f), c.translated (6.5f, 6.5f) }, 1.6f);
    }

private:
    static constexpr int kPreviewH = 80;

    bool isInLibrary() const
    {
        const auto library = Devices::Riffs::libraryFolder();
        return currentDir == library || currentDir.isAChildOf (library);
    }
    /** One folder up; from the library, back to where the user was. */
    juce::File parentFolder() const
    {
        return currentDir == Devices::Riffs::libraryFolder() && beforeLibrary.isDirectory() ? beforeLibrary : currentDir.getParentDirectory();
    }

    void showTab (Tab t)
    {
        tab = t;
        searchBox.setVisible (tab == Tab::plugins);
        scrollBar.setVisible (tab != Tab::assistant);
        if (assistant != nullptr)
            assistant->setVisible (tab == Tab::assistant);
        scrollBar.setCurrentRangeStart (0.0);
        setContentHeight (0);   // the next paint measures the new list
        resized();
        repaint();
    }

    /** Where the rows of the current tab go; they scroll inside it. */
    juce::Rectangle<int> listArea() const
    {
        return getLocalBounds().withTrimmedTop (tab == Tab::plugins ? 72 : 64)
                               .withTrimmedBottom (tab == Tab::files ? kPreviewH : 4);
    }

    int scrollOffset() const   { return juce::roundToInt (scrollBar.getCurrentRangeStart()); }

    /** Called while painting, once the rows are laid out. */
    void setContentHeight (int height)
    {
        const double visible = juce::jmax (1, listArea().getHeight());
        scrollBar.setRangeLimits (0.0, juce::jmax (visible, (double) height), juce::dontSendNotification);
        scrollBar.setCurrentRange (scrollBar.getCurrentRangeStart(), visible, juce::sendNotificationAsync);
    }

    void scrollBarMoved (juce::ScrollBar*, double) override   { repaint(); }

    juce::TextEditor searchBox;
    juce::ScrollBar  scrollBar { true };

    void paintSelection (juce::Graphics& g, juce::Rectangle<int> row, const juce::File& f) const
    {
        if (f != selectedFile)
            return;

        g.setColour (Theme::active.withAlpha (0.16f));
        g.fillRoundedRectangle (row.toFloat(), 3.0f);
    }

    void refreshFileCache()
    {
        cachedFileChildren.clearQuick();

        juce::Array<juce::File> children;
        currentDir.findChildFiles (children, juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles, false);

        std::sort (children.begin(), children.end(), [] (const juce::File& a, const juce::File& b) {
            if (a.isDirectory() != b.isDirectory()) return a.isDirectory();
            return a.getFileName().compareIgnoreCase (b.getFileName()) < 0;
        });

        for (auto& f : children)
            if (f.isDirectory() || f.hasFileExtension ("wav;mp3;aif;aiff;flac;ogg;mid;midi"))
                cachedFileChildren.add (f);
    }

    AudioEngineManager& audioEngine;
    Tab                  tab { Tab::plugins };
    juce::File           currentDir, beforeLibrary;
    juce::Array<juce::File> cachedFileChildren;
    juce::File           selectedFile;

    juce::AudioFormatManager  formatManager;
    juce::AudioThumbnailCache thumbCache { 10 };
    juce::AudioThumbnail      thumb;

    GoogleDriveClient*                        driveClient         = nullptr;
    juce::Array<GoogleDriveClient::DriveFile> driveFiles;
    bool                                      driveLoading        = false;
    juce::Rectangle<int>                      loginBtnBounds;
    juce::Rectangle<int>                      driveRefreshBtnBounds;
    juce::Array<juce::Rectangle<int>>         driveRowBounds;

    juce::Component* assistant = nullptr;
    bool assistantOffered = false;
    bool dragStarted = false;
    juce::Rectangle<int> rescanBtn, pluginsTabBounds, filesTabBounds, cloudTabBounds, assistantTabBounds;
    juce::Array<juce::Rectangle<int>>    rowBounds;
    juce::Array<juce::PluginDescription> rowDescs;
    juce::Array<juce::File>              rowFiles;
};
