#pragma once

// Audio > Local AI Models...: the models Local AI features use, with their size,
// licences and state. Models included with Aerion need nothing; one that is not
// would get Download / Cancel / Update / Remove, and be downloaded only from
// here or when a feature asks for it.

#include "ViewShared.h"
#include "../UI/Accessibility.h"
#include "../UI/Dialogs.h"
#include "../AI/ModelRegistry.h"
#include "../AI/OnnxRuntime.h"

//==============================================================================
class ModelManagerWindow : public juce::DocumentWindow
{
public:
    ModelManagerWindow (Aerion::AI::ModelRegistry& registry, std::function<void()> onClosed, std::function<void (bool)> onChoice = {})
        : DocumentWindow ("Refract Models", Theme::bgPanel, DocumentWindow::closeButton),
          closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (28);
        setColour (DocumentWindow::textColourId, Theme::textMain);
        content = new Content (registry);
        content->onChoice = std::move (onChoice);
        setContentOwned (content, true);
        setResizable (true, false);
        setResizeLimits (480, 320, 1200, 1000);
        centreWithSize (580, 420);
        setVisible (true);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        if (closed) closed();   // the owner deletes this window
    }

    /** Refract (Aerion's name for its local AI tools) is a choice in the Windows installer, unticked unless chosen. */
    static juce::String notInstalledMessage()
    {
        return "Refract is not installed. To add it, run the Aerion DAW installer again "
               "and tick Refract on the Components page.";
    }

    /** A disk image has no components to tick, so on macOS Refract comes with
        Aerion but stays off until it is turned on in this window. */
   #if JUCE_MAC
    static inline bool chosenHere = true;
   #else
    static inline bool chosenHere = false;
   #endif
    static inline bool turnedOn = false;
    static constexpr const char* turnedOnKey = "refract.on";

    /** Why Local AI cannot run here, found without loading ONNX Runtime;
        empty when it should work. */
    static juce::String runtimeProblem()
    {
        const auto problem = missing();
        return problem.isEmpty() && chosenHere && ! turnedOn
                   ? juce::String ("Refract is off. Turn it on in Audio > Refract Models.") : problem;
    }

    /** The same, but whether or not it is turned on. */
    static juce::String missing()
    {
        using Aerion::AI::OnnxRuntime;
        if (! OnnxRuntime::isCompiledIn())
            return "This build of Aerion has no Refract.";
       #if JUCE_MAC && ! JUCE_ARM
        return "Refract needs a Mac with Apple silicon.";
       #else
        if (OnnxRuntime::isLoaded())
            return OnnxRuntime::load().available ? juce::String() : OnnxRuntime::load().error;
        if (! OnnxRuntime::expectedLibrary().existsAsFile())
            return notInstalledMessage();
        return {};
       #endif
    }

    /** The window's content; public so AerionBench can render it. */
    struct Content : public juce::Component, private juce::ChangeListener
    {
        using Registry = Aerion::AI::ModelRegistry;
        using Status   = Aerion::AI::ModelStatus;

        explicit Content (Registry& r) : registry (r)
        {
            setWantsKeyboardFocus (true);
            registry.addChangeListener (this);
        }

        ~Content() override   { registry.removeChangeListener (this); }

        /** Turned on or off here (macOS). */
        std::function<void (bool)> onChoice;

        bool offersChoice() const   { return chosenHere && missing().isEmpty(); }

        void toggleChoice()
        {
            turnedOn = ! turnedOn;
            if (onChoice) onChoice (turnedOn);
            layout();
        }

        static constexpr int kRowH = 74, kPad = 12, kButtonW = 96, kButtonH = 24;

        struct Row
        {
            juce::String id;
            juce::Rectangle<int> area, primary, secondary;   // secondary: Remove (when ready)
        };

        void changeListenerCallback (juce::ChangeBroadcaster*) override   { layout(); }
        void resized() override                                          { layout(); }

        juce::String primaryText (const juce::String& id) const
        {
            switch (registry.status (id))
            {
                case Status::missing:     return "DOWNLOAD";
                case Status::downloading: return "CANCEL";
                case Status::outdated:    return "UPDATE";
                case Status::ready:
                case Status::included:    return {};
            }
            return {};
        }

        void pressPrimary (const juce::String& id)
        {
            if (registry.status (id) == Status::downloading)
                registry.cancelDownload (id);
            else if (canDownload (id) && ! registry.isReady (id))
                registry.download (id);
            layout();
        }

        void pressRemove (const juce::String& id)
        {
            const auto* m = registry.find (id);
            if (m == nullptr) return;
            juce::Component::SafePointer<Content> safe (this);
            Dialogs::confirm ("Remove " + m->name + "?",
                              m->feature + " will ask to download it again ("
                                  + juce::File::descriptionOfSizeInBytes (m->size) + ") the next time it is used.",
                              "Remove", "Cancel",
                              [safe, id] (bool yes)
                              {
                                  if (yes && safe != nullptr)
                                  {
                                      safe->registry.remove (id);
                                      safe->layout();
                                  }
                              });
        }

        bool canDownload (const juce::String& id) const
        {
            const auto* m = registry.find (id);
            return m != nullptr && m->url.isNotEmpty();
        }

        bool anyDownloadable() const
        {
            for (const auto& m : registry.getModels())
                if (m.url.isNotEmpty())
                    return true;
            return false;
        }

        void layout()
        {
            rows.clear();
            auto b = getLocalBounds().reduced (kPad);
            choiceBtn = offersChoice() ? b.withHeight (28).removeFromRight (110).withSizeKeepingCentre (110, kButtonH) : juce::Rectangle<int>();
            b.removeFromTop (28 + 40);                          // header and pledge
            footerArea = b.removeFromBottom (40);
            b.removeFromBottom (6);
            listArea = b;

            std::vector<Accessibility::Control> controls;
            for (const auto& m : registry.getModels())
            {
                if (b.getHeight() < kRowH)
                    break;
                Row row;
                row.id = m.id;
                row.area = b.removeFromTop (kRowH);
                b.removeFromTop (6);

                auto right = row.area.reduced (10, 0).removeFromRight (kButtonW);
                auto buttons = right.withSizeKeepingCentre (kButtonW, kButtonH * 2 + 6);
                const auto st = registry.status (m.id);
                if (st == Status::ready)
                    row.secondary = buttons.withSizeKeepingCentre (kButtonW, kButtonH);
                else if (st != Status::included && canDownload (m.id))
                    row.primary = buttons.withSizeKeepingCentre (kButtonW, kButtonH);

                const auto id = m.id;
                if (! row.primary.isEmpty())
                {
                    Accessibility::Control c;
                    c.id = "primary:" + id;
                    const auto st2 = registry.status (id);
                    c.title = (st2 == Status::downloading ? "Cancel download of " : st2 == Status::outdated ? "Update " : "Download ") + m.name;
                    c.bounds = row.primary;
                    c.press = [this, id] { pressPrimary (id); };
                    controls.push_back (std::move (c));
                }
                if (! row.secondary.isEmpty())
                {
                    Accessibility::Control c;
                    c.id = "remove:" + id;
                    c.title = "Remove " + m.name;
                    c.bounds = row.secondary;
                    c.press = [this, id] { pressRemove (id); };
                    controls.push_back (std::move (c));
                }
                rows.push_back (std::move (row));
            }

            openFolderBtn = footerArea.removeFromRight (110).withSizeKeepingCentre (110, kButtonH);
            {
                Accessibility::Control c;
                c.id = "openFolder";
                c.title = "Show models folder";
                c.bounds = openFolderBtn;
                c.press = [this] { showFolder(); };
                controls.push_back (std::move (c));
            }

            if (! choiceBtn.isEmpty())
            {
                Accessibility::Control c;
                c.id = "choice";
                c.title = turnedOn ? "Turn Refract off" : "Turn Refract on";
                c.bounds = choiceBtn;
                c.press = [this] { toggleChoice(); };
                controls.push_back (std::move (c));
            }

            proxies.sync (std::move (controls));
            repaint();
        }

        juce::File shownFolder() const
        {
            if (! anyDownloadable() && registry.getBundledFolder() != juce::File())
                return registry.getBundledFolder();
            return Registry::defaultFolder();
        }

        void showFolder()
        {
            auto dir = shownFolder();
            if (! dir.isDirectory())
            {
                if (dir != Registry::defaultFolder())
                    return;
                dir.createDirectory();
            }
            dir.revealToUser();
        }

        static void drawButton (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, bool strong)
        {
            g.setColour (strong ? Theme::accent.withAlpha (0.18f) : Theme::surface);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (strong ? Theme::accent : Theme::border);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (text, r, juce::Justification::centred, false);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bgPanel);
            auto b = getLocalBounds().reduced (kPad);

            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
            g.drawText ("REFRACT MODELS", b.removeFromTop (28), juce::Justification::centredLeft);
            if (! choiceBtn.isEmpty())
                drawButton (g, choiceBtn, turnedOn ? "TURN OFF" : "TURN ON", ! turnedOn);

            const bool off = offersChoice() && ! turnedOn;
            const auto problem = off ? juce::String() : runtimeProblem();
            g.setFont (Theme::uiSize (11.0f));
            g.setColour (problem.isNotEmpty() ? Theme::meterYellow : Theme::textMuted);
            g.drawFittedText (problem.isNotEmpty()
                                  ? problem
                                  : off ? "Refract is off. Turning it on adds Convert to MIDI, Separate Stems, Break Down Song and the Refract chat. "
                                          "The models run on this computer; the chat goes online only after you give it an API key."
                                  : "Models run on this computer. Your audio never leaves it, and nothing runs until you use a feature.",
                              b.removeFromTop (40), juce::Justification::topLeft, 2);

            if (rows.empty())
                g.drawText ("No models are available yet.", listArea, juce::Justification::centred);

            for (const auto& row : rows)
                paintRow (g, row);

            // Footer: where models live.
            auto f = footerArea.withTrimmedRight (openFolderBtn.getWidth() + 8);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.5f));
            g.drawFittedText (anyDownloadable()
                                  ? "Downloaded models are kept in " + Registry::defaultFolder().getFullPathName()
                                        + ", not in your projects."
                                  : "These models are installed with Aerion, in " + shownFolder().getFullPathName()
                                        + ". Nothing is downloaded.",
                              f, juce::Justification::centredLeft, 2);
            drawButton (g, openFolderBtn, "SHOW FOLDER", false);
        }

        void paintRow (juce::Graphics& g, const Row& row)
        {
            const auto* m = registry.find (row.id);
            if (m == nullptr) return;
            const auto st = registry.status (row.id);

            g.setColour (Theme::surface);
            g.fillRoundedRectangle (row.area.toFloat(), 5.0f);

            auto r = row.area.reduced (10, 8);
            r.removeFromRight (kButtonW + 10);

            auto line1 = r.removeFromTop (18);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
            const auto nameW = juce::jmin (line1.getWidth() / 2,
                                           juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), m->name) + 12);
            g.drawText (m->name, line1.removeFromLeft (nameW), juce::Justification::centredLeft, true);
            g.setColour (Theme::accent);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText (m->feature, line1, juce::Justification::centredLeft, true);

            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            const auto licence = m->codeLicence == m->weightsLicence ? m->codeLicence
                                                                     : "code " + m->codeLicence + ", weights " + m->weightsLicence;
            const juce::String dot (juce::CharPointer_UTF8 ("  \xc2\xb7  "));
            g.drawText (juce::File::descriptionOfSizeInBytes (m->size) + dot + licence
                            + (m->source.isNotEmpty() ? dot + m->source : juce::String()),
                        r.removeFromTop (16), juce::Justification::centredLeft, true);

            auto line3 = r.removeFromTop (18);
            const auto error = registry.lastError (row.id);
            if (st == Status::downloading)
            {
                const auto p = registry.downloadProgress (row.id);
                auto bar = line3.removeFromLeft (juce::jmin (220, line3.getWidth() - 50)).withSizeKeepingCentre (juce::jmin (220, line3.getWidth() - 50), 6);
                g.setColour (Theme::bgPanel);
                g.fillRoundedRectangle (bar.toFloat(), 3.0f);
                if (p > 0.0)
                {
                    g.setColour (Theme::accent);
                    g.fillRoundedRectangle (bar.toFloat().withWidth ((float) bar.getWidth() * (float) juce::jlimit (0.0, 1.0, p)), 3.0f);
                }
                g.setColour (Theme::textMuted);
                g.drawText (p >= 0.0 ? juce::String (juce::roundToInt (p * 100.0)) + " %" : "...",
                            line3.withTrimmedLeft (8), juce::Justification::centredLeft, false);
            }
            else if (error.isNotEmpty())
            {
                g.setColour (Theme::meterYellow);
                g.drawFittedText (error, line3.withHeight (r.getHeight() + line3.getHeight()), juce::Justification::topLeft, 2);
            }
            else
            {
                const bool ok = st == Status::ready || st == Status::included;
                const bool absent = ! ok && ! canDownload (row.id);   // bundled, but not in this copy
                g.setColour (ok ? Theme::meterGreen : absent ? Theme::meterYellow : Theme::textMuted);
                g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
                g.drawText (absent ? juce::String ("NOT INSTALLED. RUN THE INSTALLER AND TICK REFRACT")
                                   : Aerion::AI::describe (st).toUpperCase(),
                            line3, juce::Justification::centredLeft, true);
            }

            if (! row.primary.isEmpty())
                drawButton (g, row.primary, primaryText (row.id), st != Status::downloading);
            if (! row.secondary.isEmpty())
            {
                drawButton (g, row.secondary, "REMOVE", false);
            }
        }

        void paintOverChildren (juce::Graphics& g) override   { proxies.paintFocusRing (g); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto pos = e.getPosition();
            if (openFolderBtn.contains (pos)) { showFolder(); return; }
            if (choiceBtn.contains (pos))     { toggleChoice(); return; }

            for (const auto& row : rows)
            {
                if (row.primary.contains (pos))   { pressPrimary (row.id); return; }
                if (row.secondary.contains (pos)) { pressRemove (row.id);  return; }
            }
        }

        Registry& registry;
        std::vector<Row> rows;
        juce::Rectangle<int> listArea, footerArea, openFolderBtn, choiceBtn;
        Accessibility::ProxyPool proxies { *this };
    };

private:
    Content* content = nullptr;
    std::function<void()> closed;
};
