#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include "ThemeTokens.h"

/** A custom LookAndFeel that implements the "Metal" arctic theme for all
    standard JUCE widgets, including window title bar buttons.
*/
class MetalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MetalLookAndFeel()
    {
        auto scheme = getDarkColourScheme();
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::windowBackground, Theme::bgBase);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::widgetBackground, Theme::bgPanel);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::menuBackground, Theme::bgPanel);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::outline, Theme::border);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultText, Theme::textMain);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultFill, Theme::accent);
        scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::highlightedFill, Theme::active);
        setColourScheme (scheme);

        // Body UI uses the OS sans (Segoe UI / etc.). Cinzel is far too thin at small sizes.
        if (auto face = Theme::defaultSansSerifFaceName(); face.isNotEmpty())
            setDefaultSansSerifTypefaceName (face);

        setColour (juce::TextButton::buttonColourId, Theme::surface);
        setColour (juce::TextButton::textColourOffId, Theme::textMain);
        setColour (juce::ListBox::backgroundColourId, Theme::bgPanel);
        setColour (juce::Label::textColourId, Theme::textMain);

        // Not quite opaque, so the menu window is see-through and its rounded
        // corners show; drawPopupMenuBackground paints the real fill.
        setColour (juce::PopupMenu::backgroundColourId, kMenuFill.withAlpha ((juce::uint8) 0xfe));
        setColour (juce::PopupMenu::textColourId, Theme::textMain);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::active);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    //==========================================================================
    // Popup menus: a rounded panel, rounded highlights, a drawn check mark,
    // small-caps section headers and a chevron for submenus.

    static inline const juce::Colour kMenuFill { 0xff131820 };
    static constexpr float kMenuRadius = 7.0f;

    juce::Font getPopupMenuFont() override       { return Theme::uiSize (10.5f); }
    int getPopupMenuBorderSize() override         { return 5; }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        g.setColour (kMenuFill);
        g.fillRoundedRectangle (r, kMenuRadius);

        // A faint sheen along the top edge.
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.04f), 0.0f, 0.0f,
                                                 juce::Colours::transparentWhite, 0.0f, 36.0f, false));
        g.fillRoundedRectangle (r, kMenuRadius);

        g.setColour (Theme::border.withAlpha (0.9f));
        g.drawRoundedRectangle (r.reduced (0.5f), kMenuRadius, 1.0f);
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        if (isSeparator)
        {
            const auto line = area.reduced (10, 0).toFloat();
            g.setColour (Theme::border.withAlpha (0.7f));
            g.fillRect (line.withSizeKeepingCentre (line.getWidth(), 1.0f));
            return;
        }

        const auto row = area.reduced (4, 1).toFloat();
        const bool lit = isHighlighted && isActive;

        if (lit)
        {
            g.setGradientFill (juce::ColourGradient (Theme::active.brighter (0.12f), row.getX(), row.getY(),
                                                     Theme::active.darker (0.12f), row.getX(), row.getBottom(), false));
            g.fillRoundedRectangle (row, 4.5f);
        }

        const auto base = textColourToUse != nullptr ? *textColourToUse : Theme::textMain;
        const auto fg = ! isActive ? Theme::textMuted.withAlpha (0.45f)
                      : lit        ? juce::Colours::white
                                   : base;

        auto content = area.reduced (12, 0);
        const auto gutter = content.removeFromLeft (18).toFloat();

        if (icon != nullptr)
        {
            icon->drawWithin (g, gutter.withSizeKeepingCentre (14.0f, 14.0f), juce::RectanglePlacement::centred,
                              isActive ? 1.0f : 0.4f);
        }
        else if (isTicked)
        {
            const auto box = gutter.withSizeKeepingCentre (10.0f, 10.0f);
            juce::Path tick;
            tick.startNewSubPath (box.getX(), box.getY() + box.getHeight() * 0.55f);
            tick.lineTo (box.getX() + box.getWidth() * 0.38f, box.getBottom() - 1.0f);
            tick.lineTo (box.getRight(), box.getY() + 1.0f);
            g.setColour (lit ? juce::Colours::white : Theme::accent.withMultipliedAlpha (isActive ? 1.0f : 0.45f));
            g.strokePath (tick, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        content.removeFromLeft (4);

        if (hasSubMenu)
        {
            const auto arrow = content.removeFromRight (10).toFloat().withSizeKeepingCentre (4.0f, 8.0f);
            juce::Path chevron;
            chevron.startNewSubPath (arrow.getX(), arrow.getY());
            chevron.lineTo (arrow.getRight(), arrow.getCentreY());
            chevron.lineTo (arrow.getX(), arrow.getBottom());
            g.setColour (lit ? juce::Colours::white : Theme::textMuted);
            g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        auto font = getPopupMenuFont();

        if (shortcutKeyText.isNotEmpty())
        {
            g.setFont (font.withHeight (font.getHeight() * 0.88f));
            g.setColour (lit ? juce::Colours::white.withAlpha (0.75f) : Theme::textMuted.withAlpha (0.8f));
            g.drawText (shortcutKeyText, content, juce::Justification::centredRight, true);
        }

        g.setFont (font);
        g.setColour (fg);
        g.drawFittedText (text, content, juce::Justification::centredLeft, 1, 0.9f);
    }

    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area,
                                     const juce::String& sectionName) override
    {
        g.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold).withExtraKerningFactor (0.08f));
        g.setColour (Theme::textMuted.withAlpha (0.85f));
        g.drawFittedText (sectionName.toUpperCase(), area.reduced (12, 0).withTrimmedTop (3),
                          juce::Justification::centredLeft, 1);
    }

    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override
    {
        if (isSeparator)
        {
            idealWidth = 50;
            idealHeight = 9;
            return;
        }

        const auto font = getPopupMenuFont();
        idealHeight = standardMenuItemHeight > 0 ? standardMenuItemHeight
                                                 : juce::roundToInt (font.getHeight() * 1.9f);
        idealWidth = juce::GlyphArrangement::getStringWidthInt (font, text) + 12 + 22 + 12 + 24;
    }

    // Custom button for window decorations
    class WindowButton : public juce::Button
    {
    public:
        WindowButton (const juce::String& name, juce::Colour c) : juce::Button (name), color (c) {}
        void paintButton (juce::Graphics& g, bool isMouseOver, bool isMouseDown) override
        {
            // Use precise integer coordinates for maximum crispness
            auto b = getLocalBounds().toFloat().reduced (0.5f);   // the outline stays inside
            auto c = color;
            if (isMouseDown)      c = c.darker (0.3f);
            else if (isMouseOver) c = c.brighter (0.1f);

            // Subtle, sharp circle
            g.setColour (c.withAlpha (isMouseOver ? 0.95f : 0.75f));
            g.fillEllipse (b);

            // Hairline outline
            g.setColour (c.brighter (0.3f).withAlpha (0.4f));
            g.drawEllipse (b, 1.0f);

            // Modern, pixel-perfect icons
            g.setColour (Theme::bgBase.withAlpha (0.9f));
            auto iconArea = b.reduced (b.getWidth() * 0.32f);
            const float thickness = 1.0f; // Hairline thickness for elegance

            if (getName() == "close") {
                g.drawLine (iconArea.getX(), iconArea.getY(), iconArea.getRight(), iconArea.getBottom(), thickness);
                g.drawLine (iconArea.getRight(), iconArea.getY(), iconArea.getX(), iconArea.getBottom(), thickness);
            } else if (getName() == "min") {
                g.drawLine (iconArea.getX(), iconArea.getCentreY(), iconArea.getRight(), iconArea.getCentreY(), thickness);
            } else { // max
                g.drawRect (iconArea, thickness);
            }
        }
    private:
        juce::Colour color;
    };

    juce::Button* createDocumentWindowButton (int buttonType) override
    {
        if (buttonType == juce::DocumentWindow::closeButton)
            return new WindowButton ("close", Theme::accent); // Arctic Blue
        if (buttonType == juce::DocumentWindow::minimiseButton)
            return new WindowButton ("min", Theme::textMuted); // Steel Gray
        if (buttonType == juce::DocumentWindow::maximiseButton)
            return new WindowButton ("max", Theme::trackColours[3]); // Silver
        return nullptr;
    }

    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int w, int h,
                                        juce::Button* minimiseButton,
                                        juce::Button* maximiseButton,
                                        juce::Button* closeButton,
                                        bool positionOnLeft) override
    {
        // Make buttons significantly smaller and more compact (14x14 instead of default ~24x24)
        const int size = 14;
        const int gap = 8;
        // 14 px from the edge: clear of the corner Windows 11 rounds on every
        // top-level window (8 px at 100 %), at any display scale.
        const int edge = 14;
        int curX = positionOnLeft ? x + edge : x + w - size - edge;
        const int curY = y + (h - size) / 2;

        juce::Button* buttons[] = { closeButton, maximiseButton, minimiseButton };
        if (positionOnLeft) std::reverse (std::begin (buttons), std::end (buttons));

        for (auto* b : buttons)
        {
            if (b != nullptr)
            {
                b->setBounds (curX, curY, size, size);
                curX += positionOnLeft ? (size + gap) : -(size + gap);
            }
        }
    }

    juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
    {
        auto f = juce::LookAndFeel_V4::getTextButtonFont (b, buttonHeight);
        return f.withHeight (juce::jlimit (11.0f, 24.0f, f.getHeight() * Theme::kUiFontScale));
    }

    juce::Font getComboBoxFont (juce::ComboBox& c) override
    {
        auto f = juce::LookAndFeel_V4::getComboBoxFont (c);
        return f.withHeight (juce::jlimit (11.0f, 20.0f, f.getHeight() * Theme::kUiFontScale));
    }

    juce::Font getAlertWindowTitleFont() override
    {
        auto f = juce::LookAndFeel_V4::getAlertWindowTitleFont();
        return f.withHeight (f.getHeight() * Theme::kUiFontScale);
    }

    juce::Font getAlertWindowMessageFont() override
    {
        auto f = juce::LookAndFeel_V4::getAlertWindowMessageFont();
        return f.withHeight (f.getHeight() * Theme::kUiFontScale);
    }

    juce::Font getAlertWindowFont() override
    {
        auto f = juce::LookAndFeel_V4::getAlertWindowFont();
        return f.withHeight (f.getHeight() * Theme::kUiFontScale);
    }
};

