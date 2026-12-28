#pragma once

// About dialog.

#include "ViewShared.h"
#include "../Updates/UpdateChecker.h"

//==============================================================================
// "About Aerion DAW" dialog. Hosts the vertical Aerion logo, version + credits,
// and (when ASIO is compiled in) the official Steinberg "ASIO compatible" logo
// + trademark attribution as required by Steinberg's brand guidelines.
class AboutDialog : public juce::Component
{
public:
    AboutDialog()
    {
        if (auto x = juce::XmlDocument::parse (juce::String::fromUTF8 (
                BinaryData::aerion_logo_ui_svg,
                BinaryData::aerion_logo_ui_svgSize)))
            aerionLogo = juce::Drawable::createFromSVG (*x);

       #if JUCE_WINDOWS && JUCE_ASIO
        if (auto x = juce::XmlDocument::parse (juce::String::fromUTF8 (
                BinaryData::asio_compatible_logo_svg,
                BinaryData::asio_compatible_logo_svgSize)))
            asioLogo = juce::Drawable::createFromSVG (*x);
       #endif

        setOpaque (true);
        setSize (440, 550);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);

        auto b = getLocalBounds().toFloat().reduced (24.0f);

        if (aerionLogo != nullptr)
        {
            auto logoArea = b.removeFromTop (160.0f);
            aerionLogo->drawWithin (g, logoArea, juce::RectanglePlacement::centred, 1.0f);
        }

        b.removeFromTop (8.0f);

        const auto regTF  = ThemeTypefaces::cinzelRegular();
        const auto boldTF = ThemeTypefaces::cinzelBold();

        juce::Font titleFont (boldTF != nullptr
            ? juce::FontOptions (boldTF).withHeight (22.0f)
            : juce::FontOptions().withHeight (22.0f).withStyle ("Bold"));
        titleFont.setExtraKerningFactor (0.10f);
        g.setFont (titleFont);
        g.setColour (Theme::textMain);
        {
            auto titleRow = b.removeFromTop (28.0f);
            g.drawText ("AERION DAW", titleRow.toNearestInt(),
                        juce::Justification::centred, false);
        }

        juce::Font versionFont (regTF != nullptr
            ? juce::FontOptions (regTF).withHeight (12.0f)
            : juce::FontOptions().withHeight (12.0f));
        versionFont.setExtraKerningFactor (0.18f);
        g.setFont (versionFont);
        g.setColour (Theme::accent);
        {
            auto versionRow = b.removeFromTop (18.0f);
            g.drawText (("v" + Updates::buildVersionText()).toUpperCase()
                            + juce::String::fromUTF8 (u8"   \u2014   AETHOS STUDIO LTD."),
                        versionRow.toNearestInt(),
                        juce::Justification::centred, false);
        }

        b.removeFromTop (16.0f);

        juce::Font bodyFont (regTF != nullptr
            ? juce::FontOptions (regTF).withHeight (12.5f)
            : juce::FontOptions().withHeight (12.5f));
        bodyFont.setExtraKerningFactor (0.06f);
        g.setFont (bodyFont);
        g.setColour (Theme::textMain.withAlpha (0.8f));
        {
            auto creditRow = b.removeFromTop (138.0f);
            g.drawMultiLineText (
                "Built with JUCE and Tracktion Engine.\n"
                "Audio I/O routed through ASIO, WASAPI, DirectSound,\n"
                "CoreAudio, ALSA, JACK and WinRT MIDI.\n"
                "Time-stretching by SoundTouch (LGPL 2.1, Olli Parviainen).\n"
                "Refract runs on ONNX Runtime (MIT, Microsoft),\n"
                "Basic Pitch (Apache 2.0, Spotify) and HTDemucs (MIT, Meta).\n"
                "Recordings by Karoryfer Samples and Versilian Studios (CC0).\n"
                "Everyone else is named in the manual, under Open source credits.",
                creditRow.getX(), (int) creditRow.getY() + 10,
                (int) creditRow.getWidth(), juce::Justification::centred);
        }

        // The names in the keymap presets and workspaces for their users.
        g.setFont (Theme::uiSize (8.5f));
        g.setColour (Theme::textMuted);
        g.drawFittedText ("Cubase, Pro Tools, Logic Pro, Ableton Live, Studio One and REAPER are trademarks of their owners, "
                          "who have no part in Aerion. The names only say whose users a preset is meant for.",
                          b.removeFromTop (40.0f).toNearestInt(), juce::Justification::centred, 3, 0.9f);

       #if JUCE_WINDOWS && JUCE_ASIO
        if (asioLogo != nullptr)
        {
            auto footer = getLocalBounds().toFloat().removeFromBottom (76.0f).reduced (24.0f, 8.0f);

            const float logoH = 30.0f;
            const float logoW = 88.0f;
            juce::Rectangle<float> logoBounds (footer.getCentreX() - logoW * 0.5f,
                                               footer.getY(),
                                               logoW, logoH);
            asioLogo->drawWithin (g, logoBounds,
                                  juce::RectanglePlacement::centred, 0.95f);

            juce::Font footerFont (regTF != nullptr
                ? juce::FontOptions (regTF).withHeight (10.0f)
                : juce::FontOptions().withHeight (10.0f));
            footerFont.setExtraKerningFactor (0.18f);
            g.setFont (footerFont);
            g.setColour (Theme::textMuted);
            g.drawText (juce::String::fromUTF8 (
                            u8"ASIO\u2122 - \u00A9 Steinberg Media Technologies GmbH"),
                        (int) footer.getX(),
                        (int) (logoBounds.getBottom() + 4.0f),
                        (int) footer.getWidth(), 16,
                        juce::Justification::centred);
        }
       #endif
    }

    // Show as a modal floating window. Closes when the user clicks outside or
    // presses Escape.
    static void launch()
    {
        auto* dialog = new AboutDialog();

        juce::DialogWindow::LaunchOptions opts;
        opts.content.setOwned (dialog);
        opts.dialogTitle = "About Aerion DAW";
        opts.dialogBackgroundColour = Theme::bgPanel;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = Theme::nativeTitleBars;
        opts.resizable = false;
        opts.launchAsync();
    }

private:
    std::unique_ptr<juce::Drawable> aerionLogo;
   #if JUCE_WINDOWS && JUCE_ASIO
    std::unique_ptr<juce::Drawable> asioLogo;
   #endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AboutDialog)
};
