#include "KeyboardPlaying.h"

namespace Aerion
{
namespace
{
    bool takesText (juce::Component* c)
    {
        for (; c != nullptr; c = c->getParentComponent())
            if (auto* text = dynamic_cast<juce::TextInputTarget*> (c); text != nullptr && text->isTextInputActive())
                return true;
        return false;
    }
}

KeyboardPlaying::~KeyboardPlaying()
{
    show = nullptr;
    setOn (false);
}

int KeyboardPlaying::semitoneFor (int keyCode) noexcept
{
    switch (juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) keyCode))
    {
        case 'A': return 0;    case 'W': return 1;    case 'S': return 2;    case 'E': return 3;
        case 'D': return 4;    case 'F': return 5;    case 'T': return 6;    case 'G': return 7;
        case 'Y': case 'Z':    // the same place on QWERTY and QWERTZ keyboards
                  return 8;
        case 'H': return 9;    case 'U': return 10;   case 'J': return 11;   case 'K': return 12;
        case 'O': return 13;   case 'L': return 14;   case 'P': return 15;
        default:  return -1;
    }
}

void KeyboardPlaying::setOn (bool shouldBeOn)
{
    if (on == shouldBeOn)
        return;
    on = shouldBeOn;
    auto& desktop = juce::Desktop::getInstance();
    if (on)
    {
        desktop.addFocusChangeListener (this);
        listenTo (juce::Component::getCurrentlyFocusedComponent());
        startTimer (20);
    }
    else
    {
        stopTimer();
        endNotes();
        desktop.removeFocusChangeListener (this);
        listenTo (nullptr);
    }
    if (show) show();
}

void KeyboardPlaying::listenTo (juce::Component* c)
{
    if (listening == c && c != nullptr)
        return;
    if (listening != nullptr)
        listening->removeKeyListener (this);
    listening = c;
    if (c != nullptr)
        c->addKeyListener (this);   // the last one added is asked first
}

void KeyboardPlaying::globalFocusChanged (juce::Component* c)
{
    if (c == nullptr || takesText (c))
        endNotes();                  // another program, or a text field
    listenTo (c);
}

bool KeyboardPlaying::keyPressed (const juce::KeyPress& key, juce::Component* origin)
{
    if (! on || key.getModifiers().isAnyModifierKeyDown() || takesText (origin))
        return false;

    const int code = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    if (const int semitone = semitoneFor (code); semitone >= 0)
    {
        Sounding* free = nullptr;
        for (auto& s : sounding)
        {
            if (s.note >= 0 && s.keyCode == code) return true;   // held: the computer repeats it
            if (s.note < 0 && free == nullptr) free = &s;
        }
        const int note = octave * 12 + semitone;
        if (free != nullptr && note < 128)
        {
            *free = { code, note };
            if (noteOn) noteOn (note, (float) kVelocities[strength] / 127.0f);
        }
        return true;
    }

    if (code != 'X' && code != 'C' && code != 'V' && code != 'B')
        return false;
    endNotes();
    if (code == 'X')      octave = juce::jmax (0, octave - 1);
    else if (code == 'C') octave = juce::jmin (9, octave + 1);
    else                  strength = juce::jlimit (0, (int) std::size (kVelocities) - 1, strength + (code == 'V' ? -1 : 1));
    if (show) show();
    return true;
}

bool KeyboardPlaying::keyStateChanged (bool isKeyDown, juce::Component*)
{
    if (! isKeyDown)
        releaseKeys();
    return false;
}

void KeyboardPlaying::releaseKeys()
{
    for (auto& s : sounding)
        if (s.note >= 0 && ! isHeld (s.keyCode))
        {
            const int note = std::exchange (s.note, -1);
            if (noteOff) noteOff (note);
        }
}

void KeyboardPlaying::endNotes()
{
    for (auto& s : sounding)
        if (s.note >= 0)
        {
            const int note = std::exchange (s.note, -1);
            if (noteOff) noteOff (note);
        }
}

/** A key let go while another window was in front sends no message. */
void KeyboardPlaying::timerCallback()
{
    releaseKeys();
    if (const auto now = juce::Time::getMillisecondCounter(); now - lastShown > 500)
    {
        lastShown = now;
        if (show) show();
    }
}

juce::String KeyboardPlaying::describe() const
{
    auto name = [] (int note) { return juce::MidiMessage::getMidiNoteName (juce::jmin (127, note), true, true, 4); };
    return name (octave * 12) + " TO " + name (octave * 12 + 15) + ", VELOCITY " + juce::String (kVelocities[strength]);
}
}
