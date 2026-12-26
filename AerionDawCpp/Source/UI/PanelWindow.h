#pragma once
#include <JuceHeader.h>
#include "ThemeTokens.h"
#include "WindowFrame.h"

namespace Aerion
{
/** A panel in a window of its own (Mixer, Piano Roll, Plugin Overview): a
    normal window with Minimise, Maximise and Close, its own taskbar button,
    and the size and place it had last time, maximised or not. */
class PanelWindow : public juce::DocumentWindow
{
public:
    static constexpr int kTitleBarH = 30;

    /** `boundsKey` is where `settings` (may be null) keeps the window's place. */
    PanelWindow (const juce::String& title, juce::PropertiesFile* settingsToUse, juce::String boundsKey)
        : DocumentWindow (title, Theme::bgBase, DocumentWindow::allButtons, true),
          settings (settingsToUse), key (std::move (boundsKey))
    {
        setUsingNativeTitleBar (Theme::nativeTitleBars);
        setTitleBarHeight (kTitleBarH);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        setResizable (true, false);
    }

    ~PanelWindow() override
    {
        if (settings != nullptr && placed)
            settings->setValue (key, getWindowStateAsString());
    }

    /** Asked for by the Close button. Called later, never from inside the
        button's own click, so the owner may delete this window in it. */
    std::function<void()> onClose;

    /** Keys the panel itself does not use, so Aerion's shortcuts also work here. */
    std::function<bool (const juce::KeyPress&)> onUnhandledKey;

    /** Shows the window where it was last time, or centred at this size. */
    void place (int defaultWidth, int defaultHeight)
    {
        centreWithSize (defaultWidth, defaultHeight);
        if (settings != nullptr)
        {
            const auto saved = settings->getValue (key);
            if (saved.isNotEmpty())
                restoreWindowStateFromString (saved);
        }
        placed = true;
        setVisible (true);
        updateSystemBorder();
    }

    /** Restores the window if it is minimised, and brings it to the front. */
    void bringForward()
    {
        if (isMinimised())
            setMinimised (false);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PanelWindow> (this)]
        {
            if (safe != nullptr && safe->onClose != nullptr)
            {
                auto close = safe->onClose;   // outlives the window it closes
                close();
            }
        });
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        return (onUnhandledKey != nullptr && onUnhandledKey (k)) || DocumentWindow::keyPressed (k);
    }

    void resized() override
    {
        DocumentWindow::resized();
        updateSystemBorder();
    }

private:
    void updateSystemBorder()   { WindowFrame::setSystemBorder (*this, ! isFullScreen(), Theme::border); }

    juce::PropertiesFile* settings;
    juce::String key;
    bool placed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PanelWindow)
};
}
