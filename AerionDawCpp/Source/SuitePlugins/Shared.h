#pragma once
#include <JuceHeader.h>

/** What the VST3 versions of the suite share. They stand side by side in one folder:

        Aetheris Suite/Thunderhide.vst3, Grimroot.vst3, ...
        Aetheris Suite/Shared/Pictures/...
        Aetheris Suite/Shared/Sounds/...      or Sounds.txt, which says where they are:
                                              Aerion's own, when it is installed */
namespace Devices::Shared
{
    juce::File folder();
    juce::File sounds();
}
