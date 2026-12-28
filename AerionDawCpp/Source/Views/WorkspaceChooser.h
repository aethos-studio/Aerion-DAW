#pragma once

// View > Workspace > For Users of Other DAWs: Aerion's own panels, buttons and
// keys, arranged the way users of another program expect them.

#include "ViewShared.h"
#include "../Workspace/Profile.h"

class WorkspaceChooser : public juce::Component
{
public:
    using Profile = Aerion::Workspace::Profile;
    using Part    = Aerion::Workspace::Part;

    /** `use` gets a profile holding only the parts that were ticked. `profiles`
        is a list to choose from, or one that came from a file. */
    WorkspaceChooser (std::vector<Profile> list, const juce::String& introduction, std::function<void (const Profile&)> use)
        : profiles (std::move (list)), intro (introduction), onUse (std::move (use))
    {
        for (int i = 0; i < (int) profiles.size(); ++i)
        {
            auto* b = tiles.add (new Tile (profiles[(size_t) i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (1);
            b->onClick = [this, i] { choose (i); };
            addAndMakeVisible (b);
        }
        for (auto p : { Part::panels, Part::buttons, Part::keys, Part::behaviour, Part::theme })
        {
            if (std::none_of (profiles.begin(), profiles.end(), [p] (auto& x) { return x.has (p); })) continue;
            auto* t = ticks.add (new juce::ToggleButton (Aerion::Workspace::getPartName (p)));
            t->setToggleState (true, juce::dontSendNotification);
            t->onClick = [this] { updateButtons(); };
            parts.push_back (p);
            addAndMakeVisible (t);
        }
        useButton.setButtonText ("Use This Workspace");
        useButton.onClick = [this]
        {
            onUse (chosenParts());
            close();
        };
        closeButton.setButtonText ("Keep Mine");
        closeButton.onClick = [this] { close(); };
        addAndMakeVisible (useButton);
        addAndMakeVisible (closeButton);

        tiles[0]->setToggleState (true, juce::dontSendNotification);
        choose (0);
        const int columns = juce::jmin (4, tiles.size()), rows = (tiles.size() + columns - 1) / columns;
        setSize (juce::jmax (480, columns * (kTileW + kGap) - kGap + 32), 68 + rows * (kTileH + kGap) + 24 + ticks.size() * 26 + 56);
    }

    Profile chosenParts() const
    {
        auto p = profiles[(size_t) chosen];
        for (int i = 0; i < ticks.size(); ++i)
            if (! ticks[i]->getToggleState())
                switch (parts[(size_t) i])
                {
                    case Part::panels:    p.layout.reset(); break;
                    case Part::buttons:   p.buttons.clear(); break;
                    case Part::keys:      p.keys.reset(); break;
                    case Part::behaviour: p.behaviour.reset(); break;
                    case Part::theme:     p.theme.reset(); break;
                }
        return p;
    }

    void choose (int i)
    {
        chosen = i;
        updateButtons();
    }
    void setTicked (Part p, bool on)
    {
        for (int i = 0; i < ticks.size(); ++i) if (parts[(size_t) i] == p) ticks[i]->setToggleState (on, juce::dontSendNotification);
        updateButtons();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        r.removeFromTop (36 + 16);
        const int columns = juce::jmin (4, tiles.size());
        for (int i = 0; i < tiles.size(); ++i)
            tiles[i]->setBounds (r.getX() + (i % columns) * (kTileW + kGap), r.getY() + (i / columns) * (kTileH + kGap), kTileW, kTileH);
        r.removeFromTop (((tiles.size() + columns - 1) / columns) * (kTileH + kGap) + 4);
        for (auto* t : ticks) t->setBounds (r.removeFromTop (26));
        auto buttons = r.removeFromBottom (30);
        useButton.setBounds (buttons.removeFromRight (170));
        buttons.removeFromRight (8);
        closeButton.setBounds (buttons.removeFromRight (110));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (12.0f));
        g.drawFittedText (intro, getLocalBounds().reduced (16).removeFromTop (40), juce::Justification::topLeft, 2, 1.0f);
    }

private:
    static constexpr int kTileW = 158, kTileH = 118, kGap = 10;

    /** A small drawing of where the panels are, with the name below. */
    struct Tile : public juce::Button
    {
        explicit Tile (const Profile& p) : juce::Button (p.name), profile (p) {}

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            using namespace Aerion::Workspace;
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (getToggleState() ? Theme::accent.withAlpha (0.16f) : over ? Theme::surface.brighter (0.06f) : Theme::surface);
            g.fillRoundedRectangle (r, 7.0f);
            g.setColour (getToggleState() || hasKeyboardFocus (true) ? Theme::accent : Theme::border);
            g.drawRoundedRectangle (r, 7.0f, getToggleState() ? 2.0f : 1.0f);

            auto text = r.removeFromBottom (26.0f);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
            g.drawFittedText (getName(), text.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);

            const auto picture = r.reduced (9.0f, 9.0f).withTrimmedBottom (-6.0f);
            g.setColour (Theme::bgBase);
            g.fillRect (picture);
            const auto geometry = profile.layout.value_or (Layout()).compute ({ 0, 0, 1400, 830 }, { 860 });
            for (auto& placed : geometry.panels)
            {
                const auto b = placed.bounds.toFloat().transformedBy (juce::AffineTransform::scale (picture.getWidth() / 1400.0f, picture.getHeight() / 830.0f)
                                                                          .translated (picture.getX(), picture.getY())).reduced (0.75f);
                const auto colour = placed.panel == Panel::timeline ? Theme::accent.withAlpha (0.55f)
                                  : isBar (placed.panel) ? Theme::textMuted.withAlpha (0.65f)
                                  : placed.panel == Panel::browser || placed.panel == Panel::inspector ? Theme::textMuted.withAlpha (0.3f)
                                                                                                      : Theme::meterYellow.withAlpha (0.4f);
                g.setColour (colour);
                g.fillRect (b);
            }
        }
        const Profile& profile;
    };

    void updateButtons()
    {
        for (int i = 0; i < ticks.size(); ++i) ticks[i]->setEnabled (profiles[(size_t) chosen].has (parts[(size_t) i]));
        bool any = false;
        for (int i = 0; i < ticks.size(); ++i) any = any || (ticks[i]->isEnabled() && ticks[i]->getToggleState());
        useButton.setEnabled (any);
    }
    void close()
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->closeButtonPressed();
    }

    const std::vector<Profile> profiles;
    juce::String intro;
    std::function<void (const Profile&)> onUse;
    int chosen = 0;
    juce::OwnedArray<Tile> tiles;
    juce::OwnedArray<juce::ToggleButton> ticks;
    std::vector<Part> parts;
    juce::TextButton useButton, closeButton;
};
