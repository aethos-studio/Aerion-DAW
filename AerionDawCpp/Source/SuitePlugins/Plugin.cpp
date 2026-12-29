#include "../Devices/Device.h"

// One plugin of the Aetheris Suite as a VST3; CMakeLists.txt says which.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return Devices::create (AETHERIS_DEVICE).release();
}
