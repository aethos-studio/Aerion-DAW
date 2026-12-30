#pragma once
#include <JuceHeader.h>

/** Takes out Tracktion's hosted audio interface after a test. Closes its device
    first: Tracktion leaves the device open, and it then reads its block size and
    sample rate from the freed interface. The next playback context allocated
    buffers of whatever size that memory held, up to gigabytes, which stalled the
    tests on GitHub for up to 39 minutes. */
inline void removeHostedAudio (tracktion::DeviceManager& dm)
{
    dm.deviceManager.closeAudioDevice();
    dm.removeHostedAudioDeviceInterface();
    jassert (dm.deviceManager.getCurrentAudioDevice() == nullptr);
}
