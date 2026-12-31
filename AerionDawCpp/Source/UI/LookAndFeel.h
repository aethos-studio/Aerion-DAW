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
    MetalLookAndFeel()   { applyTheme(); }

    /** Takes the colours from the theme in use. */
    void applyTheme()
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
        setColour (juce::PopupMenu::backgroundColourId, Theme::menuFill.withAlpha ((juce::uint8) 0xfe));
        setColour (juce::PopupMenu::textColourId, Theme::textMain);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::active);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    //==========================================================================
    // Popup menus: a rounded panel, rounded highlights, a drawn check mark,
    // small-caps section headers and a chevron for submenus.

    static constexpr float kMenuRadius = 7.0f;

    juce::Font getPopupMenuFont() override       { return Theme::uiSize (10.5f); }
    int getPopupMenuBorderSize() override         { return 5; }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        // Where windows cannot be see-through (Linux), round corners would show the bare window.
        const float radius = juce::Desktop::canUseSemiTransparentWindows() ? kMenuRadius : 0.0f;
        g.setColour (Theme::menuFill);
        g.fillRoundedRectangle (r, radius);

        // A faint sheen along the top edge.
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.04f), 0.0f, 0.0f,
                                                 juce::Colours::transparentWhite, 0.0f, 36.0f, false));
        g.fillRoundedRectangle (r, radius);

        g.setColour (Theme::border.withAlpha (0.9f));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    /** Tooltip windows are never see-through: behind their round corners lies the same colour. */
    void drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height) override
    {
        g.fillAll (findColour (juce::TooltipWindow::backgroundColourId).withAlpha (1.0f));
        juce::LookAndFeel_V4::drawTooltip (g, text, width, height);
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& fullText, const juce::String& shortcutKeyDescription,
                            const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        // Aerion's menus put the shortcut after a tab (AerionKeymap::menuHint).
        const auto text = fullText.upToFirstOccurrenceOf ("\t", false, false);
        const auto shortcutKeyText = shortcutKeyDescription.isNotEmpty() ? shortcutKeyDescription : fullText.fromFirstOccurrenceOf ("\t", false, false);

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
                                                 : Theme::dense (juce::roundToInt (font.getHeight() * 1.9f));
        idealWidth = juce::GlyphArrangement::getStringWidthInt (font, text) + 12 + 22 + 12 + 24 + (text.containsChar ('\t') ? 18 : 0);   // room between a name and its shortcut
    }

    /** Tabs along the top, flat like the Browser's: the open one on a tinted plate. */
    void drawTabButton (juce::TabBarButton& tab, juce::Graphics& g, bool over, bool down) override
    {
        const auto area = tab.getActiveArea().toFloat().reduced (2.0f, 4.0f);
        const bool open = tab.isFrontTab();
        if (open || over || down)
        {
            g.setColour (open ? Theme::accent.withAlpha (0.2f) : Theme::textMuted.withAlpha (0.1f));
            g.fillRoundedRectangle (area, 5.0f);
        }
        g.setColour (open ? Theme::accent : Theme::textMain.withMultipliedAlpha (tab.isEnabled() ? 0.85f : 0.4f));
        g.setFont (Theme::uiSize (12.5f).withStyle (open ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText (tab.getButtonText(), area.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
    }
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics& g, int w, int h) override
    {
        g.setColour (Theme::border.withAlpha (0.7f));
        g.fillRect (0, h - 1, w, 1);
    }

    /** Message boxes: a small round badge beside the text. JUCE's own is a huge
        sign cut off by the corner. The text stays where JUCE measured it. */
    void drawAlertBox (juce::Graphics& g, juce::AlertWindow& alert,
                       const juce::Rectangle<int>& textArea, juce::TextLayout& textLayout) override
    {
        juce::ignoreUnused (textArea);
        const auto all = alert.getLocalBounds().toFloat();
        g.setColour (alert.findColour (juce::AlertWindow::backgroundColourId));
        g.fillRoundedRectangle (all, 4.0f);
        g.setColour (alert.findColour (juce::AlertWindow::outlineColourId));
        g.drawRoundedRectangle (all.reduced (0.5f), 4.0f, 1.0f);

        int indent = 0;
        if (alert.getAlertType() != juce::MessageBoxIconType::NoIcon)
        {
            indent = 80;
            const bool warning = alert.getAlertType() == juce::MessageBoxIconType::WarningIcon;
            const auto colour = warning ? Theme::recordRed : Theme::accent;
            const juce::Rectangle<float> badge (24.0f, 28.0f, 36.0f, 36.0f);
            g.setColour (colour.withAlpha (0.16f));
            g.fillEllipse (badge);
            g.setColour (colour);
            g.drawEllipse (badge.reduced (0.75f), 1.5f);
            g.setFont (Theme::uiSize (20.0f).withStyle (juce::Font::bold));
            g.drawText (warning ? "!" : alert.getAlertType() == juce::MessageBoxIconType::InfoIcon ? "i" : "?",
                        badge, juce::Justification::centred, false);
        }

        g.setColour (alert.findColour (juce::AlertWindow::textColourId));
        textLayout.draw (g, juce::Rectangle<int> (1 + indent, 30, alert.getWidth() - 2, alert.getHeight() - 2 - getAlertWindowButtonHeight() - 20).toFloat());
    }

    /** Minimise, Maximise / Restore and Close: flat, as tall as the title bar,
        with a thin glyph and a fill under the mouse (red for Close). */
    class WindowButton : public juce::Button
    {
    public:
        enum class Kind { minimise, maximise, close };

        WindowButton (const juce::String& name, Kind k) : juce::Button (name), kind (k)
        {
            setTooltip (name);
            setWantsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const bool closing = kind == Kind::close;
            if (over || down)
            {
                g.setColour (closing ? Theme::recordRed.withMultipliedBrightness (down ? 0.8f : 1.0f)
                                     : Theme::textMain.withAlpha (down ? 0.14f : 0.09f));
                g.fillRect (getLocalBounds());
            }

            auto* window = findParentComponentOfClass<juce::ResizableWindow>();
            const bool active = window == nullptr || window->isActiveWindow();
            g.setColour (closing && over ? juce::Colours::white
                                         : (over ? Theme::textMain : Theme::textMuted).withMultipliedAlpha (active || over ? 1.0f : 0.6f));

            // On whole pixels, so the straight glyphs stay crisp.
            const auto icon = getLocalBounds().withSizeKeepingCentre (10, 10).toFloat();
            if (kind == Kind::close)
            {
                g.drawLine ({ icon.getTopLeft(), icon.getBottomRight() }, 1.2f);
                g.drawLine ({ icon.getTopRight(), icon.getBottomLeft() }, 1.2f);
            }
            else if (kind == Kind::minimise)
            {
                g.fillRect (icon.getX(), icon.getY() + 5.0f, 10.0f, 1.0f);
            }
            else if (window != nullptr && window->isFullScreen())   // Restore: two windows
            {
                g.drawRect (icon.withTrimmedTop (2.0f).withTrimmedRight (2.0f), 1.0f);
                g.fillRect (icon.getX() + 2.0f, icon.getY(), 8.0f, 1.0f);
                g.fillRect (icon.getRight() - 1.0f, icon.getY(), 1.0f, 8.0f);
            }
            else
            {
                g.drawRect (icon, 1.0f);
            }
        }

    private:
        Kind kind;
    };

    juce::Button* createDocumentWindowButton (int buttonType) override
    {
        using Kind = WindowButton::Kind;
        if (buttonType == juce::DocumentWindow::closeButton)
            return new WindowButton ("Close", Kind::close);
        if (buttonType == juce::DocumentWindow::minimiseButton)
            return new WindowButton ("Minimise", Kind::minimise);
        if (buttonType == juce::DocumentWindow::maximiseButton)
            return new WindowButton ("Maximise", Kind::maximise);
        return nullptr;
    }

    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int w, int h,
                                        juce::Button* minimiseButton,
                                        juce::Button* maximiseButton,
                                        juce::Button* closeButton,
                                        bool positionOnLeft) override
    {
        const int buttonW = juce::jmax (36, juce::roundToInt ((float) h * 1.4f));
        int curX = positionOnLeft ? x : x + w - buttonW;

        for (auto* b : { closeButton, maximiseButton, minimiseButton })
            if (b != nullptr)
            {
                b->setBounds (curX, y, buttonW, h);
                curX += positionOnLeft ? buttonW : -buttonW;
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

