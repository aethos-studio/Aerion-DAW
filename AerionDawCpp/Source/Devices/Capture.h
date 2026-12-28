#pragma once
#include <JuceHeader.h>
#include <memory>

namespace Devices
{
/** A capture of a real amp or pedal: a .nam file, as made with Neural Amp
    Modeler, played by its author's open source library. It is trained at one
    sample rate; at any other one the sound is converted there and back. */
class Capture
{
public:
    /** Null if the file is no capture Aerion can play; `error` says why. */
    static std::unique_ptr<Capture> load (const juce::File&, juce::String& error);
    ~Capture();

    /** Not on the audio thread. `longest` is the most samples process() gets. */
    void prepare (double sampleRate, int longest);
    void process (float* samples, int n) noexcept;
    /** In samples, once prepared. */
    int getLatency() const noexcept;

    /** Brings captures of different makers to about the same level. */
    float trimDb = 0;
    /** The file says that a cabinet and microphone are part of it. */
    bool hasCabinet = false;

private:
    Capture();
    struct Inside;
    std::unique_ptr<Inside> inside;
};
}
