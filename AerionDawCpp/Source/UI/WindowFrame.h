#pragma once
#include <JuceHeader.h>

// The border Windows 11 draws around a window with a drop shadow. Aerion's
// window has its own title bar, and when maximised it covers exactly the
// screen's work area, so that light 1-pixel border showed on the screen's
// edges. Elsewhere these do nothing.
namespace Aerion::WindowFrame
{
    /** No system border at all (maximised), or one in `colour` (windowed).
        Call whenever the window is shown, resized or maximised. */
    void setSystemBorder (juce::Component& window, bool show, juce::Colour colour);

    /** From now on, gives every title bar that Windows draws in this process
        these colours: the windows plugins open themselves (preset managers,
        dialogs) and the system's file dialogs. Windows with a title bar of
        Aerion's own are left alone. On Windows 10 the bar is dark instead. */
    void startColouringSystemTitleBars (juce::Colour background, juce::Colour text, juce::Colour border);
    void stopColouringSystemTitleBars();
}
