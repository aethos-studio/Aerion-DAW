#pragma once
#include <JuceHeader.h>
#include <array>
#include <functional>

namespace Aerion
{
/** Plays notes with the letters of the computer's keyboard: A is C, W is C sharp,
    S is D and so on up to P. X and C change the octave, V and B the strength.

    While it is on it listens at whatever component has the keyboard, in every window
    of Aerion, ahead of shortcuts on the same letters. A text field keeps its keys. */
class KeyboardPlaying final : public juce::KeyListener,
                              private juce::FocusChangeListener,
                              private juce::Timer
{
public:
    KeyboardPlaying() = default;
    ~KeyboardPlaying() override;

    void setOn (bool);
    bool isOn() const noexcept       { return on; }
    /** Ends everything that sounds, for example before another track is played. */
    void endNotes();

    /** What to play; `noteOff` gets every note that `noteOn` got. */
    std::function<void (int note, float velocity)> noteOn;
    std::function<void (int note)> noteOff;
    /** Something to show changed, or may have been covered by something else. */
    std::function<void()> show;

    juce::String describe() const;   // "C3 TO D#4, VELOCITY 100"

    /** Semitones above the lowest key, or -1 for a key that plays nothing. */
    static int semitoneFor (int keyCode) noexcept;

    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    bool keyStateChanged (bool isKeyDown, juce::Component*) override;

    /** Tests: which keys are held. */
    std::function<bool (int keyCode)> isHeld = [] (int code) { return juce::KeyPress::isKeyCurrentlyDown (code); };

private:
    void globalFocusChanged (juce::Component*) override;
    void timerCallback() override;
    void listenTo (juce::Component*);
    void releaseKeys();

    struct Sounding { int keyCode = 0, note = -1; };
    std::array<Sounding, 16> sounding {};
    juce::Component::SafePointer<juce::Component> listening;
    bool on = false;
    int octave = 4;                  // A plays C3, MIDI note 48
    static constexpr int kVelocities[] = { 20, 40, 60, 80, 100, 127 };
    int strength = 4;
    juce::uint32 lastShown = 0;
};
}
