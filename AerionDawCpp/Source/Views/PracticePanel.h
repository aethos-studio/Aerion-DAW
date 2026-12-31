#pragma once
#include "ViewShared.h"
#include "../Score/ScaleFinder.h"
#include "../Score/SpeedTrainer.h"

/** The speed of playback, and the trainer that raises it. The project's tempo stays as it is. */
class PracticePanel final : public juce::Component, private juce::Timer
{
public:
    using Plan = Aerion::Score::SpeedTrainer::Plan;
    /** Loops the passage and starts. Returns why it could not. */
    std::function<juce::String (Plan)> onStart;

    PracticePanel (AudioEngineManager& e, const juce::String& passage) : engine (e), what (passage)
    {
        auto row = [this] (juce::Slider& s, const char* title, double low, double high, double step, double value, const char* suffix)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
            s.setRange (low, high, step);
            s.setTextValueSuffix (suffix);
            s.setValue (value, juce::dontSendNotification);
            s.setTitle (title);
            addAndMakeVisible (s);
        };
        const auto plan = read();
        row (speed, "Speed", 25, 150, 1, engine.getPracticeSpeed(), "%");
        row (from,  "Start at", 25, 150, 5, plan.from, "%");
        row (to,    "Go up to", 25, 150, 5, plan.to, "%");
        row (step,  "Faster by", 1, 25, 1, plan.step, "%");
        row (every, "After", 1, 16, 1, plan.every, "x");
        speed.setDoubleClickReturnValue (true, 100.0);
        speed.onValueChange = [this] { engine.stopSpeedTrainer(); engine.setPracticeSpeed (juce::roundToInt (speed.getValue())); refresh(); };
        normal.onClick = [this] { engine.stopSpeedTrainer(); engine.setPracticeSpeed (100); refresh(); };
        go.onClick = [this]
        {
            problem.clear();
            if (engine.getSpeedTrainer().isRunning()) { engine.stopSpeedTrainer(); engine.stop(); }
            else
            {
                const auto p = Plan { (int) from.getValue(), (int) to.getValue(), (int) step.getValue(), (int) every.getValue() }.limited();
                if (auto* s = engine.getUserSettings())
                    s->setValue ("score.trainer", juce::StringArray { juce::String (p.from), juce::String (p.to), juce::String (p.step), juce::String (p.every) }.joinIntoString (" "));
                if (onStart) problem = onStart (p);
            }
            refresh();
        };
        addAndMakeVisible (normal);
        addAndMakeVisible (go);
        setSize (360, 262);
        refresh();
        startTimerHz (10);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        r.removeFromTop (18);
        auto top = r.removeFromTop (26);
        normal.setBounds (top.removeFromRight (70).reduced (0, 2));
        top.removeFromRight (6);
        speed.setBounds (top);
        r.removeFromTop (34);
        for (auto* s : { &from, &to, &step, &every }) s->setBounds (r.removeFromTop (26).withTrimmedLeft (78));
        r.removeFromTop (8);
        go.setBounds (r.removeFromTop (26).removeFromLeft (110));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        const auto strong = Theme::uiSize (10.5f).withStyle (juce::Font::bold);
        const auto plain = Theme::uiSize (10.0f);
        g.setColour (Theme::textMain);
        g.setFont (strong);
        g.drawText ("Playback speed", 12, 8, 200, 18, juce::Justification::centredLeft);
        g.drawText ("Speed trainer", 12, from.getY() - 24, 110, 18, juce::Justification::centredLeft);
        g.setColour (Theme::textMuted);
        g.setFont (plain);
        g.drawFittedText (what, 122, from.getY() - 24, getWidth() - 134, 18, juce::Justification::centredRight, 1);
        for (auto* s : { &from, &to, &step, &every })
            g.drawText (s->getTitle(), 12, s->getY(), 78, s->getHeight(), juce::Justification::centredLeft);
        g.setColour (problem.isNotEmpty() ? Theme::meterYellow : Theme::textMuted);
        g.drawFittedText (problem.isNotEmpty() ? problem : status, go.getRight() + 10, go.getY() - 4, getWidth() - go.getRight() - 20, 34, juce::Justification::centredLeft, 2);
    }

private:
    Plan read() const
    {
        Plan p;
        auto* s = engine.getUserSettings();
        const auto parts = juce::StringArray::fromTokens (s != nullptr ? s->getValue ("score.trainer") : juce::String(), " ", {});
        if (parts.size() == 4) p = { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue(), parts[3].getIntValue() };
        return p.limited();
    }
    void refresh()
    {
        const auto& t = engine.getSpeedTrainer();
        const bool on = t.isRunning();
        if (! speed.isMouseButtonDown()) speed.setValue (engine.getPracticeSpeed(), juce::dontSendNotification);
        go.setButtonText (on ? "Stop" : "Start");
        juce::String now;
        if (on)
            now = juce::String (t.getSpeed()) + "%" + (t.isAtGoal() ? juce::String (", at the goal") : t.timesLeft() == 1 ? juce::String (", faster next time") : ", faster after " + juce::String (t.timesLeft()) + " more times");
        if (now != status) { status = now; repaint(); }
        if (problem.isNotEmpty()) repaint();
    }
    void timerCallback() override   { refresh(); }

    AudioEngineManager& engine;
    juce::String what, status, problem;
    juce::Slider speed, from, to, step, every;
    juce::TextButton normal { "Normal" }, go { "Start" };
};

/** Which scales the notes belong to, and every other scale to look at. */
class ScalePanel final : public juce::Component
{
public:
    using RootedScale = Aerion::Score::RootedScale;
    std::function<void (RootedScale)> onShow;       // an invalid one: hide it
    std::function<void (RootedScale)> onSetKey;

    ScalePanel (std::vector<Aerion::Score::ScaleMatch> found, RootedScale first, const juce::String& of) : matches (std::move (found)), what (of)
    {
        for (int i = 0; i < 12; ++i) root.addItem (juce::MidiMessage::getMidiNoteName (i, true, false, 4), i + 1);
        const auto& all = Aerion::Score::namedScales();
        for (int i = 0; i < (int) all.size(); ++i) scale.addItem (all[(size_t) i].name, i + 1);
        root.setTitle ("Root");
        scale.setTitle ("Scale");
        for (auto* c : { &root, &scale }) { c->onChange = [this] { show(); }; addAndMakeVisible (*c); }
        hide.onClick = [this] { if (onShow) onShow ({}); };
        key.onClick = [this] { if (onSetKey) onSetKey (chosen()); };
        key.setTooltip ("Makes this the song's key where the cursor is");
        for (auto* b : { &hide, &key }) addAndMakeVisible (*b);
        if ((int) matches.size() > kRows) matches.resize ((size_t) kRows);
        if (! first.isValid()) first = matches.empty() ? RootedScale { 0, 0 } : matches.front().scale;
        choose (first);
        setSize (330, 86 + juce::jmax (1, (int) matches.size()) * kRowH + 36);
    }

    void choose (RootedScale s)
    {
        root.setSelectedId (s.root + 1, juce::dontSendNotification);
        scale.setSelectedId (s.scale + 1, juce::dontSendNotification);
        key.setEnabled (canBeKey());
        repaint();
    }
    RootedScale chosen() const   { return { root.getSelectedId() - 1, scale.getSelectedId() - 1 }; }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto top = r.removeFromTop (26);
        root.setBounds (top.removeFromLeft (70)); top.removeFromLeft (8);
        scale.setBounds (top);
        auto bottom = r.removeFromBottom (26);
        key.setBounds (bottom.removeFromRight (100)); bottom.removeFromRight (8);
        hide.setBounds (bottom.removeFromRight (100));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        g.setFont (Theme::uiSize (10.0f));
        g.setColour (Theme::textMuted);
        g.drawFittedText (matches.empty() ? "There are no notes to find a scale for." : "Scales that fit " + what, 12, 44, getWidth() - 24, 18, juce::Justification::centredLeft, 1);
        for (int i = 0; i < (int) matches.size(); ++i)
        {
            const auto r = rowBounds (i);
            const auto& m = matches[(size_t) i];
            if (m.scale == chosen())
            {
                g.setColour (Theme::active.withAlpha (0.25f));
                g.fillRoundedRectangle (r.toFloat(), 3.0f);
            }
            g.setColour (Theme::textMain);
            g.drawText (nameOf (m.scale), r.reduced (6, 0), juce::Justification::centredLeft);
            g.setColour (Theme::textMuted);
            g.drawText (m.outside == 0 ? juce::String ("every note") : juce::String (m.outside) + (m.outside == 1 ? " note outside" : " notes outside"), r.reduced (6, 0), juce::Justification::centredRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) matches.size(); ++i)
            if (rowBounds (i).contains (e.getPosition())) { choose (matches[(size_t) i].scale); show(); }
    }

    static juce::String nameOf (RootedScale s)
    {
        return juce::MidiMessage::getMidiNoteName (s.root, true, false, 4) + " " + Aerion::Score::namedScales()[(size_t) s.scale].name;
    }

private:
    static constexpr int kRows = 8, kRowH = 21;
    juce::Rectangle<int> rowBounds (int i) const   { return { 10, 66 + i * kRowH, getWidth() - 20, kRowH - 1 }; }
    bool canBeKey() const                          { const auto s = chosen(); return s.isValid() && Aerion::Score::namedScales()[(size_t) s.scale].key >= 0; }
    void show()                                    { key.setEnabled (canBeKey()); repaint(); if (onShow) onShow (chosen()); }

    std::vector<Aerion::Score::ScaleMatch> matches;
    juce::String what;
    juce::ComboBox root, scale;
    juce::TextButton hide { "Hide Scale" }, key { "Set as Key" };
};
