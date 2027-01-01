#include "Help.h"
#include "Pictures.h"
#include "MasteringPicture.h"
#include "HammerPicture.h"
#include "Riffs.h"
#include "UserPresets.h"

// The window of the Aetheris Suite's plugins: presets on top, a big picture to drag, a
// few big controls, and the rest behind "More".
namespace Devices
{
namespace
{
    constexpr int kPad = 12, kGap = 8, kHeaderH = 44, kBigW = 84, kBigH = 104, kCellW = 68, kCellH = 82, kTitleH = 20, kCheek = 20, kFaderW = 34;

    /** What a device's window shows first. */
    struct Face
    {
        juce::uint32 tint;
        int width, pictureH;
        const char* tiles;                // choices shown as a row of buttons
        const char* moreTiles;
        std::vector<const char*> main;    // the big controls; a null pointer starts another row
        bool keys = false, wheels = false;
        bool cheeks = false;              // an instrument: side pieces
        bool full = false;                // every control on the panel, no "More"
    };

    Face faceFor (const juce::String& id)
    {
        if (id == "eq")         return { 0xff63b3ed, 760, 290, nullptr, nullptr, { "out" } };
        if (id == "compressor") return { 0xfff6ad55, 760, 240, nullptr, nullptr, { "thr", "ratio", "att", "rel", "gain", "mix", "sc" } };
        if (id == "gate")       return { 0xff68d391, 700, 220, nullptr, nullptr, { "thr", "range", "att", "hold", "rel", "sc" } };
        if (id == "deesser")    return { 0xfff687b3, 640, 230, nullptr, nullptr, { "f", "thr", "range", "listen" } };
        if (id == "limiter")    return { 0xfffc8181, 640, 230, nullptr, nullptr, { "in", "ceil", "rel" } };
        if (id == "saturator")  return { 0xffed8936, 640, 210, "type", nullptr, { "drive", "tone", "mix", "out" } };
        if (id == "delay")      return { 0xff4fd1c5, 700, 230, nullptr, nullptr, { "sync", "note", "time", "fb", "pp", "duck", "mix" } };
        if (id == "reverb")     return { 0xff9f7aea, 700, 240, nullptr, nullptr, { "decay", "size", "pre", "damp", "mix" } };
        if (id == "ambience")   return { 0xff8fb4ff, 900, 298, "space", nullptr, { "decay", "size", "bloom", "shim", "mot", "pre", "duck", "freeze", "mix" }, false, false, true };
        if (id == "voidtide")   return { 0xffd58bf5, 900, 298, "tide", nullptr, { "sync", "note", "time", "fb", "scat", "blur", "sink", "hold", "duck", "mix" }, false, false, true };
        if (id == "mastering")  return { 0xffe8b84a, 900, 300, "style", nullptr, { "tone", "width", "dyn", "stab", "impact", "clarity", "vocal", "low", "high", "loud", "ceil" } };
        if (id == "modulation") return { 0xffb794f4, 680, 200, "type", nullptr, { "sync", "note", "rate", "depth", "fb", "spread", "mix" } };
        if (id == "pump")       return { 0xffd53f8c, 640, 220, nullptr, nullptr, { "note", "depth", "hold", "curve", "off" } };
        if (id == "utility")    return { 0xff90cdf4, 640, 230, nullptr, nullptr, { "gain", "pan", "width", "bass", "mono" } };
        if (id == "synth")      return { 0xff76a9fa, 960, 206, nullptr, nullptr, {}, true, true, true, true };
        if (id == "sampler")    return { 0xff4fd1c5, 820, 200, nullptr, nullptr, { "root", "shot", "loop", "rev", "a", "r", "cut", "gain" }, true, true, true };
        if (id == "drums")      return { 0xfff56565, 960, 406, "kit", nullptr, { "mk", "ms", "mt", "mc", "sbite", "cbite", "view", nullptr, "attack", "dyn", "hard", "wlay", "wdep", "wply", "close", "over", "room", "size", "punch", "bright", "drive", "gain" }, false, false, true };
        if (id == "bass")       return { 0xfff6ad55, 960, 210, nullptr, nullptr, { "strs", "fing", "mute", "grit", "comp", "bass", "mid", "treb", "gain" }, true, true, true };
        if (id == "guitar")     return { 0xffa78bfa, 960, 210, "play", "model", { "wood", "pick", "mute", "soft", "strum", "gl", "vib", "r", "mono", "tune", "twin", nullptr, "drive", "bass", "mid", "treb", "bon", "gon", "cab", "room", "gain" }, true, true, true };
        if (id == "celtic")     return { 0xff5fd0a5, 960, 262, "kind", nullptr, { "orn", "a", "r", "gl", "vib", "air", "warm", "bright", "tune", nullptr, "drone", "key", "fifth", "mist", "room", "size", "mono", "gain" }, true, true, true };
        if (id == "soundscape") return { 0xff7fd6c2, 960, 321, "world", nullptr, { "one", "range", "pace", "lead", "a", "r", "dist", "warm", "bright", "tune", "gain" }, true, true, true };
        if (id == "piano")      return { 0xffe3cfa4, 960, 270, "kind", nullptr, { "touch", "felt", "r", "reso", "mech", "warm", "bright", "width", "tune", nullptr, "drv", "trem", "rate", "room", "size", "gain" }, true, true, true };
        if (id == "amp")        return { 0xffecc94b, 860, 230, "model", "cab", { "gain", "bass", "mid", "treb", "pres", "depth", "vol", "room" } };
        if (id == "tuner")      return { 0xff48bb78, 600, 270, nullptr, nullptr, { "tun", "a4", "mute" } };
        return { 0xff63b3ed, 640, 0, nullptr, nullptr, {} };
    }

    std::unique_ptr<Picture> pictureFor (Device& d, juce::Colour t)
    {
        const juce::String id (d.info.id);
        if (auto* p = dynamic_cast<Equaliser*> (&d))  return std::make_unique<EqPicture> (*p, t);
        if (auto* p = dynamic_cast<Sampler*> (&d))    return std::make_unique<SamplePicture> (*p, t);
        if (auto* p = dynamic_cast<Drums*> (&d))      return std::make_unique<KitPicture> (*p, t);
        if (auto* p = dynamic_cast<Amp*> (&d))        return std::make_unique<AmpPicture> (*p, t);
        if (id == "compressor") return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::compressor);
        if (id == "gate")       return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::gate);
        if (id == "limiter")    return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::limiter);
        if (id == "deesser")    return std::make_unique<SibilancePicture> (d, t);
        if (id == "saturator")  return std::make_unique<SaturatorPicture> (d, t);
        if (id == "delay")      return std::make_unique<DelayPicture> (d, t);
        if (id == "reverb")     return std::make_unique<ReverbPicture> (d, t);
        if (auto* p = dynamic_cast<Ambience*> (&d))   return std::make_unique<SpacePicture> (*p, t);
        if (auto* p = dynamic_cast<Voidtide*> (&d))   return std::make_unique<TidePicture> (*p, t);
        if (auto* p = dynamic_cast<Mastering*> (&d))  return std::make_unique<MasteringPicture> (*p, t);
        if (id == "modulation") return std::make_unique<MotionPicture> (d, t);
        if (id == "pump")       return std::make_unique<PumpPicture> (d, t);
        if (id == "utility")    return std::make_unique<StereoPicture> (d, t);
        if (id == "synth")      return std::make_unique<SynthPicture> (d, t);
        if (id == "bass")       return std::make_unique<NeckPicture> (d, t, NeckPicture::bass());
        if (id == "guitar")     return std::make_unique<NeckPicture> (d, t, NeckPicture::guitar());
        if (id == "celtic")     return std::make_unique<HarpPicture> (d, t);
        if (auto* p = dynamic_cast<Soundscapes*> (&d)) return std::make_unique<WorldPicture> (*p, t);
        if (auto* p = dynamic_cast<Ivorygrave*> (&d))  return std::make_unique<HammerPicture> (*p, t);
        if (id == "tuner")      return std::make_unique<TunerPicture> (d, t);
        return {};
    }

    //==========================================================================
    class DeviceLook final : public juce::LookAndFeel_V4
    {
    public:
        explicit DeviceLook (juce::Colour t) : tint (t)
        {
            setColour (juce::Slider::textBoxTextColourId, Theme::textMain);
            setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            setColour (juce::Slider::textBoxHighlightColourId, Theme::active);
            setColour (juce::ComboBox::backgroundColourId, Theme::bgBase);
            setColour (juce::ComboBox::outlineColourId, Theme::border);
            setColour (juce::ComboBox::textColourId, Theme::textMain);
            setColour (juce::ComboBox::arrowColourId, Theme::textMuted);
            setColour (juce::PopupMenu::backgroundColourId, Theme::bgPanel);
            setColour (juce::PopupMenu::textColourId, Theme::textMain);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::active);
            setColour (juce::TooltipWindow::backgroundColourId, Theme::bgPanel);
            setColour (juce::TooltipWindow::textColourId, Theme::textMain);
            setColour (juce::TooltipWindow::outlineColourId, tint);
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override   { return uiFont (10.0f); }
        juce::Font getPopupMenuFont() override                  { return uiFont (11.0f); }
        juce::Font getLabelFont (juce::Label& l) override       { return uiFont (l.getHeight() > 17 ? 10.0f : 8.5f); }

        void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
        {
            // Lights up from zero for a control that goes both ways.
            const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
            const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
            Hardware::knob (g, area, start, end, zero, start + pos * (end - start), tint, s.isMouseOverOrDragging() || s.hasKeyboardFocus (true));
        }

        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s) override
        {
            const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
            const float cx = area.getCentreX();
            for (int i = 0; i <= 10; ++i) { g.setColour (juce::Colours::white.withAlpha (i % 5 == 0 ? 0.4f : 0.2f)); const float ty = area.getY() + area.getHeight() * (float) i / 10; g.drawLine (cx - 11, ty, cx + 11, ty, 1); }
            const auto slot = juce::Rectangle<float> (5, area.getHeight() + 6).withCentre (area.getCentre());
            g.setColour (juce::Colours::black); g.fillRoundedRectangle (slot, 2.5f);
            g.setColour (tint.withAlpha (0.85f)); g.fillRoundedRectangle (slot.withTop (pos).reduced (1.3f, 0), 1.5f);
            const auto cap = juce::Rectangle<float> (20, 14).withCentre ({ cx, pos });
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (cap.expanded (1).translated (0, 2.5f), 3);
            auto metal = juce::ColourGradient::vertical (juce::Colour (0xff9aa3b0), cap.getY(), juce::Colour (0xff2a2e35), cap.getBottom()); metal.addColour (0.45, juce::Colour (0xff4c535f)); metal.addColour (0.55, juce::Colour (0xff666e7a));
            g.setGradientFill (metal); g.fillRoundedRectangle (cap, 2.5f);
            g.setColour (s.isMouseOverOrDragging() || s.hasKeyboardFocus (true) ? tint.brighter (0.4f) : juce::Colours::white); g.fillRect (cap.getX() + 1, cap.getCentreY() - 0.8f, cap.getWidth() - 2, 1.6f);
        }

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            // A rocker switch with a lamp: which way it is shows without reading.
            const auto r = b.getLocalBounds().toFloat().reduced (2.0f);
            const bool on = b.getToggleState();
            g.setColour (juce::Colours::black); g.fillRoundedRectangle (r, 4);
            const auto half = on ? r.withTrimmedLeft (r.getWidth() * 0.5f) : r.withTrimmedRight (r.getWidth() * 0.5f);
            Hardware::vertical (g, juce::Colour (0xff6a7380), juce::Colour (0xff2b3038), half); g.fillRoundedRectangle (half.reduced (1.5f), 3);
            const auto rest = on ? r.withTrimmedRight (r.getWidth() * 0.5f) : r.withTrimmedLeft (r.getWidth() * 0.5f);
            Hardware::led (g, rest.getCentre(), tint, on ? 1.0f : 0.0f, juce::jmin (9.0f, r.getHeight() * 0.4f));
            g.setColour (over || b.hasKeyboardFocus (true) ? tint.brighter (0.3f) : juce::Colours::white.withAlpha (0.14f)); g.drawRoundedRectangle (r, 4, 1.2f);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
        {
            const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (r.translated (0, 1.5f), 5);
            if (on) Hardware::vertical (g, tint.brighter (0.25f), tint.darker (0.25f), r);
            else    Hardware::vertical (g, juce::Colour (down ? 0xff20242b : over ? 0xff505866 : 0xff434a56), juce::Colour (down ? 0xff343a44 : 0xff262a32), r);
            g.fillRoundedRectangle (r, 5);
            g.setColour (juce::Colours::white.withAlpha (on ? 0.35f : 0.13f)); g.drawLine (r.getX() + 5, r.getY() + 1, r.getRight() - 5, r.getY() + 1, 1);
            g.setColour (b.hasKeyboardFocus (true) ? tint.brighter (0.4f) : juce::Colours::black); g.drawRoundedRectangle (r, 5, 1.0f);
        }
        juce::Font getTextButtonFont (juce::TextButton&, int) override   { return uiFont (10.0f, true); }
        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
        {
            g.setColour (b.getToggleState() ? Theme::textOn (tint) : Theme::textMain); g.setFont (uiFont (10.0f, true));
            g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
        }
        const juce::Colour tint;
    };

    //==========================================================================
    class Control final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Control (const juce::String& device, juce::RangedAudioParameter& p, bool isBig, int cell = kCellW, bool isFader = false) : name (p.getName (40)), big (isBig), cellW (cell), fader (isFader)
        {
            const auto help = helpFor (device, p.getParameterID());
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p))
            {
                if (cell < kCellW && choice->choices.size() <= 4)   // on a full panel: a lamp for each
                {
                    items = choice->choices;
                    setTooltip (help); setTitle (name);
                    lampAttachment = std::make_unique<juce::ParameterAttachment> (p, [this] (float v) { chosen = juce::roundToInt (v); repaint(); });
                    lampAttachment->sendInitialUpdate();
                }
                else
                {
                    combo.addItemList (choice->choices, 1);
                    show (combo); combo.setTooltip (help);
                    comboAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (p, combo);
                }
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
            {
                show (button); button.setTooltip (help);
                buttonAttachment = std::make_unique<juce::ButtonParameterAttachment> (p, button);
            }
            else
            {
                slider.setSliderStyle (fader ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
                slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (big ? kBigW : fader ? kFaderW : cellW) - 2, big ? 19 : 16);
                show (slider); slider.setTooltip (help);
                sliderAttachment = std::make_unique<juce::SliderParameterAttachment> (p, slider);
                slider.setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
            }
        }
        int width() const   { return ! items.isEmpty() ? cellW : combo.isVisible() ? (big ? 104 : cellW) + (combo.getNumItems() > 12 ? 90 : 0) : big ? kBigW : fader ? kFaderW : cellW; }

        void paint (juce::Graphics& g) override
        {
            g.setColour (big ? Theme::textMain : Theme::textMuted); g.setFont (uiFont (big ? 9.5f : 8.5f, big));
            g.drawFittedText (name, 0, 0, getWidth(), big ? 16 : 14, juce::Justification::centred, 1, 0.75f);
            for (int i = 0; i < items.size(); ++i)
            {
                const auto l = lamp (i);
                Hardware::led (g, { l.getX() + 6, l.getCentreY() }, findColour (juce::TooltipWindow::outlineColourId), i == chosen ? 1.0f : 0.0f, 6);
                g.setColour (i == chosen ? juce::Colours::white : Theme::textMuted); g.setFont (uiFont (8.5f, i == chosen));
                g.drawFittedText (items[i], l.withTrimmedLeft (14).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            for (int i = 0; i < items.size(); ++i) if (lamp (i).contains (e.position)) lampAttachment->setValueAsCompleteGesture ((float) i);
        }
        void resized() override
        {
            auto r = getLocalBounds().withTrimmedTop (big ? 17 : 14);
            slider.setBounds (r);
            combo.setBounds (r.withSizeKeepingCentre (r.getWidth() - 6, big ? 28 : 22));
            button.setBounds (r.withSizeKeepingCentre (big ? 52 : 40, big ? 28 : 22));
        }
        void shorten (const juce::String& sectionTitle)
        {
            // "Kick Level" under the heading KICK is just "Level".
            if (name.startsWith (sectionTitle + " ")) name = name.substring (sectionTitle.length() + 1);
            if (fader) name = name.getLastCharacters (name.length() - (name.startsWith ("F ") ? 2 : 0)).substring (0, 3).trim();
        }

    private:
        juce::Rectangle<float> lamp (int i) const   { return { 0, 18 + (float) i * 15, (float) getWidth(), 15 }; }
        void show (juce::Component& c)   { c.setTitle (name); addAndMakeVisible (c); }
        juce::String name;
        const bool big;
        const int cellW;
        const bool fader;
        juce::Slider slider;
        juce::ComboBox combo;
        juce::ToggleButton button;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAttachment;
        std::unique_ptr<juce::ComboBoxParameterAttachment> comboAttachment;
        juce::StringArray items;   // lamps
        int chosen = 0;
        std::unique_ptr<juce::ParameterAttachment> lampAttachment;
        std::unique_ptr<juce::ButtonParameterAttachment> buttonAttachment;
    };

    /** A choice as a row of buttons, all in view. */
    class Tiles final : public juce::Component
    {
    public:
        Tiles (const juce::String& device, juce::RangedAudioParameter& p) : attachment (p, [this] (float v) { select (juce::roundToInt (v)); })
        {
            auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p);
            jassert (choice != nullptr);
            for (auto& item : choice->choices)
            {
                auto* b = buttons.add (new juce::TextButton (item));
                const int i = buttons.size() - 1;
                b->setTooltip (helpFor (device, p.getParameterID()));
                b->onClick = [this, i] { attachment.setValueAsCompleteGesture ((float) i); };
                addAndMakeVisible (b);
            }
            setTitle (p.getName (40));
            attachment.sendInitialUpdate();
        }
        void resized() override
        {
            const float w = ((float) getWidth() + 6) / (float) buttons.size();
            for (int i = 0; i < buttons.size(); ++i)
                buttons[i]->setBounds (juce::Rectangle<float> ((float) i * w, 0, w - 6, (float) getHeight()).toNearestInt());
        }
    private:
        void select (int n)   { for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == n, juce::dontSendNotification); }
        juce::OwnedArray<juce::TextButton> buttons;
        juce::ParameterAttachment attachment;
    };

    //==========================================================================
    /** The "?" page. */
    class HelpPage final : public juce::Component
    {
    public:
        HelpPage (const Device::Info& i, juce::Colour t)
        {
            setTitle (juce::String (i.name) + " help");
            text.setMultiLine (true); text.setReadOnly (true); text.setCaretVisible (false); text.setScrollbarsShown (true);
            text.setColour (juce::TextEditor::backgroundColourId, Theme::bgPanel);
            text.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            text.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (text);

            auto say = [&] (const juce::String& s, float size, bool bold, juce::Colour c) { text.setFont (uiFont (size, bold)); text.setColour (juce::TextEditor::textColourId, c); text.insertTextAtCaret (s); };
            auto head = [&] (const juce::String& s) { say ("\n" + s + "\n", 11.5f, true, t); };
            auto& h = helpFor (i.id);
            say (juce::String (i.name) + "\n", 16.0f, true, Theme::textMain);
            if (i.hasOwnName()) say (juce::String (i.kind) + "\n", 11.0f, true, t);
            say (juce::String (h.what) + "\n", 11.0f, false, Theme::textMain);
            head ("Getting started");
            int n = 0;
            for (auto* s : h.steps) say (juce::String (++n) + ".  " + s + "\n", 10.5f, false, Theme::textMain);
            if (! h.recipes.empty()) head ("Try this");
            for (auto& r : h.recipes) { say (juce::String (r.title) + ": ", 10.5f, true, Theme::textMain); say (juce::String (r.text) + "\n", 10.5f, false, Theme::textMain); }
            head ("Good to know");
            say ("Save keeps the settings as a preset of your own, for every project. Rest the mouse on any control to read what it does. Double-click a knob to reset it, or type a value below it. Every control is described in Help > User Manual, under the Aetheris Suite.\n", 10.5f, false, Theme::textMain);
            text.setCaretPosition (0);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bgPanel);
            const auto side = getLocalBounds().removeFromRight (kEmblemW).toFloat();
            Art::draw (g, "suite-emblem.png", juce::Rectangle<float> (104, 104).withCentre ({ side.getCentreX(), 70 }));
            g.setColour (Theme::textMuted); g.setFont (uiFont (9.0f, true).withExtraKerningFactor (0.16f));
            g.drawText ("AETHERIS SUITE", side.withY (128).withHeight (16), juce::Justification::centred);
        }
        void resized() override                   { text.setBounds (getLocalBounds().withTrimmedRight (kEmblemW).reduced (6)); }
    private:
        static constexpr int kEmblemW = 136;
        juce::TextEditor text;
    };

    //==========================================================================
    /** Beats & Riffs: styles on the left, their patterns on the right. */
    //==========================================================================
    /** Save the settings under a name of your own; load and delete the ones you have. */
    class PresetPage final : public juce::Component, private juce::ListBoxModel
    {
    public:
        PresetPage (Device& d, juce::Colour t) : device (d), tint (t)
        {
            setTitle ("My presets");
            name.setTitle ("Preset name"); name.setInputRestrictions (60); name.setTextToShowWhenEmpty ("Name, such as Snare Detonator", Theme::textMuted);
            name.setColour (juce::TextEditor::backgroundColourId, Theme::bgBase); name.setColour (juce::TextEditor::textColourId, Theme::textMain);
            name.setColour (juce::TextEditor::outlineColourId, Theme::border);    name.setColour (juce::TextEditor::focusedOutlineColourId, tint);
            name.setFont (uiFont (13.0f)); name.setIndents (10, 7);
            if (const int own = device.getCurrentProgram() - 1 - (int) device.getPresets().size(); own >= 0) name.setText (UserPresets::nameOf (device.info.id, own), false);
            name.onTextChange = [this] { nameChanged(); };
            name.onReturnKey  = [this] { store(); };
            keep.onClick   = [this] { store(); };
            folder.setTooltip ("Copy preset files from here to share them, or put files here to use them");
            folder.onClick = [this] { auto f = UserPresets::folderFor (device.info.id); f.createDirectory(); f.startAsProcess(); };
            list.setModel (this); list.setRowHeight (30); list.setOutlineThickness (0); list.setTitle ("My presets");
            list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            for (auto* c : std::initializer_list<juce::Component*> { &name, &keep, &folder, &list }) addAndMakeVisible (*c);
            nameChanged();
        }
        ~PresetPage() override   { list.setModel (nullptr); }

        std::function<void (int program)> onLoad;
        std::function<void()> onChange;
        void start()   { if (isShowing()) { name.grabKeyboardFocus(); name.selectAll(); } }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff0d0f13));
            g.setColour (tint.withAlpha (0.8f)); g.fillRect (0, 0, getWidth(), 1);
            g.setColour (failed ? Theme::meterRed : note.isEmpty() ? Theme::textMuted : tint.brighter (0.3f)); g.setFont (uiFont (10.0f));
            g.drawFittedText (note.isEmpty() ? "Saves every setting of this plugin. Your presets work in all your projects." : note, noteArea, juce::Justification::centredLeft, 1, 0.8f);
            if (getNumRows() == 0) { g.setColour (Theme::textMuted); g.setFont (uiFont (11.0f)); g.drawText ("No presets of your own yet.", list.getBounds(), juce::Justification::centred); }
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (16, 12); auto top = r.removeFromTop (30);
            keep.setBounds (top.removeFromRight (84)); top.removeFromRight (8); name.setBounds (top);
            auto line = r.removeFromTop (30).withTrimmedTop (4);
            folder.setBounds (line.removeFromRight (84)); line.removeFromRight (8); noteArea = line;
            r.removeFromTop (6); list.setBounds (r);
        }

    private:
        int first() const   { return 1 + (int) device.getPresets().size(); }
        void nameChanged()
        {
            const bool exists = UserPresets::indexOf (device.info.id, name.getText().trim()) >= 0;
            keep.setButtonText (exists ? "Replace" : "Save"); keep.setEnabled (name.getText().trim().isNotEmpty());
            say (exists ? "You have a preset with this name. Replace puts the settings you hear now in it." : juce::String());
        }
        void store()
        {
            const auto wanted = name.getText().trim();
            if (wanted.isEmpty()) return;
            const auto result = UserPresets::save (device, wanted);
            if (result.failed()) { say (result.getErrorMessage(), true); return; }
            armed = -1; list.updateContent(); list.selectRow (UserPresets::indexOf (device.info.id, wanted)); list.repaint();
            keep.setButtonText ("Replace");
            say ("Saved \"" + wanted + "\".");
            if (onChange) onChange();
        }
        void erase (int row)
        {
            if (! juce::isPositiveAndBelow (row, getNumRows())) return;
            const auto gone = UserPresets::nameOf (device.info.id, row);
            if (armed != row) { armed = row; list.repaint(); say ("Click Delete again to delete \"" + gone + "\"."); return; }
            armed = -1;
            const bool ok = UserPresets::remove (device.info.id, gone);
            list.deselectAllRows(); list.updateContent(); list.repaint(); nameChanged();
            say (ok ? "Deleted \"" + gone + "\". The sound you hear stays as it is." : "\"" + gone + "\" could not be deleted.", ! ok);
            if (onChange) onChange();
        }
        void say (const juce::String& s, bool bad = false)   { note = s; failed = bad; repaint(); }

        int getNumRows() override                      { return UserPresets::count (device.info.id); }
        juce::String getNameForRow (int row) override  { return UserPresets::nameOf (device.info.id, row); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            if (row >= getNumRows()) return;
            const bool now = device.getCurrentProgram() == first() + row;
            const auto box = juce::Rectangle<int> (0, 0, w, h).reduced (0, 2).toFloat();
            g.setColour (now ? tint.withAlpha (0.18f) : juce::Colours::white.withAlpha (0.045f)); g.fillRoundedRectangle (box, 5);
            if (now) { g.setColour (tint.withAlpha (0.9f)); g.drawRoundedRectangle (box.reduced (0.5f), 5, 1); }
            g.setColour (juce::Colours::white); g.setFont (uiFont (11.5f, now)); g.drawFittedText (getNameForRow (row), 12, 0, w - 12 - kDelete, h, juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (armed == row ? Theme::meterRed : Theme::textMuted); g.setFont (uiFont (10.0f, armed == row)); g.drawText ("Delete", w - kDelete, 0, kDelete - 12, h, juce::Justification::centredRight);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            if (e.x >= list.getVisibleRowWidth() - kDelete) { erase (row); return; }
            use (row);
        }
        void returnKeyPressed (int row) override   { use (row); }
        void deleteKeyPressed (int row) override   { erase (row); }
        void use (int row)
        {
            if (! juce::isPositiveAndBelow (row, getNumRows())) return;
            armed = -1;
            if (onLoad) onLoad (first() + row);
            name.setText (getNameForRow (row), false); nameChanged(); say ("Loaded \"" + getNameForRow (row) + "\"."); list.repaint();
        }

        static constexpr int kDelete = 76;
        Device& device;
        const juce::Colour tint;
        juce::TextEditor name;
        juce::TextButton keep { "Save" }, folder { "Open Folder" };
        juce::ListBox list;
        juce::String note;
        juce::Rectangle<int> noteArea;
        bool failed = false;
        int armed = -1;   // Delete was clicked once
    };

    class RiffPage final : public juce::Component, private juce::Timer
    {
    public:
        RiffPage (Device& d, juce::Colour t) : device (d), tint (t), instrument (Riffs::listFor (d.info.id))
        {
            setTitle ("Beats and riffs");
            for (auto& r : Riffs::all()) if (r.instrument == instrument) names.addIfNotAlreadyThere (r.style);
            styles.list.setModel (&styles); riffs.list.setModel (&riffs);
            styles.list.setTitle ("Styles"); riffs.list.setTitle ("Patterns");
            styles.list.setRowHeight (27); riffs.list.setRowHeight (40);
            for (auto* l : { &styles.list, &riffs.list }) { l->setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); l->setOutlineThickness (0); addAndMakeVisible (*l); }
            styles.count = [this] { return names.size(); };
            styles.draw = [this] (juce::Graphics& g, int row, juce::Rectangle<int> r, bool on) { drawStyle (g, row, r, on); };
            styles.name = [this] (int row) { return names[row]; };
            styles.chosen = [this] (int) { fill(); };
            riffs.count = [this] { return (int) shown.size(); };
            riffs.draw = [this] (juce::Graphics& g, int row, juce::Rectangle<int> r, bool on) { drawRiff (g, row, r, on); };
            riffs.name = [this] (int row) { return shown[(size_t) row]->name; };
            riffs.chosen = [this] (int row) { if (row >= 0) play(); };
            riffs.opened = [this] (int) { add(); };
            riffs.list.addMouseListener (this, true);

            stop.onClick = [this] { if (playing) halt(); else play(); };        stop.setTooltip ("Listen to the chosen pattern, or stop it");
            insert.onClick = [this] { add(); };                                 insert.setTooltip ("Put the pattern on this track, at the playhead. Press again to put another after it");
            insert.setEnabled (Riffs::addToTrack != nullptr);
            tempo.setTooltip ("Listen at your song's tempo, not the tempo the pattern was written for"); tempo.setClickingTogglesState (true);
            tempo.onClick = [this] { if (playing) play(); };
            for (int i = 0; i < 12; ++i) key.addItem ("Key: " + juce::MidiMessage::getMidiNoteName (i, true, false, 4), i + 2);
            key.addItem ("Key: as written", 1); key.setSelectedId (1, juce::dontSendNotification);
            key.setTitle ("Key"); key.setTooltip ("Move the riffs to the key of your song");
            key.onChange = [this] { if (playing) play(); };
            for (auto* c : std::initializer_list<juce::Component*> { &stop, &tempo, &insert }) addAndMakeVisible (*c);
            if (instrument != "drums") addAndMakeVisible (key);
            styles.list.updateContent(); styles.list.selectRow (0);
            startTimerHz (30);
        }
        ~RiffPage() override   { device.playLoop (nullptr); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff0d0f13));
            g.setColour (juce::Colours::white.withAlpha (0.04f)); g.fillRect (getLocalBounds().withWidth (kLeft));
            g.setColour (tint.withAlpha (0.8f)); g.fillRect (0, 0, getWidth(), 1);
            g.setColour (juce::Colour (0xff171a20)); g.fillRect (getLocalBounds().removeFromBottom (kBar));
            g.setColour (note.isEmpty() ? Theme::textMuted : tint.brighter (0.3f)); g.setFont (uiFont (10.0f));
            g.drawFittedText (note.isEmpty() ? "Click to listen. Double-click to add it to the track, or drag it to the Timeline." : note,
                              { textX, getHeight() - kBar, insert.getX() - textX - 10, kBar }, juce::Justification::centredLeft, 2, 0.85f);
        }
        void resized() override
        {
            auto r = getLocalBounds(); auto bar = r.removeFromBottom (kBar).reduced (12, 9);
            styles.list.setBounds (r.removeFromLeft (kLeft).reduced (6, 8)); riffs.list.setBounds (r.reduced (8, 8));
            stop.setBounds (bar.removeFromLeft (76)); bar.removeFromLeft (8);
            tempo.setBounds (bar.removeFromLeft (96)); bar.removeFromLeft (8);
            if (instrument != "drums") { key.setBounds (bar.removeFromLeft (126)); bar.removeFromLeft (8); }
            textX = bar.getX() + 6; insert.setBounds (bar.removeFromRight (120));
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() < 8) return;
            if (dynamic_cast<juce::ScrollBar*> (e.originalComponent) != nullptr) return;
            const auto at = e.getEventRelativeTo (&riffs.list).getMouseDownPosition();
            const int row = riffs.list.getRowContainingPosition (at.x, at.y);
            if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
            dragging = true; halt();
            const auto file = Riffs::fileFor (inKey (*shown[(size_t) row]));
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
        }
        void mouseDown (const juce::MouseEvent&) override   { dragging = false; }   // one drag per press

    private:
        static constexpr int kLeft = 176, kBar = 48;
        struct Rows final : juce::ListBoxModel
        {
            std::function<int()> count; std::function<void (juce::Graphics&, int, juce::Rectangle<int>, bool)> draw; std::function<juce::String (int)> name; std::function<void (int)> chosen, opened;
            juce::ListBox list;
            ~Rows() override   { list.setModel (nullptr); }
            int getNumRows() override   { return count ? count() : 0; }
            void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool on) override   { if (row < getNumRows()) draw (g, row, { 0, 0, w, h }, on); }
            juce::String getNameForRow (int row) override   { return row < getNumRows() ? name (row) : juce::String(); }
            void selectedRowsChanged (int row) override   { if (chosen) chosen (row); }
            void listBoxItemClicked (int row, const juce::MouseEvent& e) override   { if (opened && e.getNumberOfClicks() == 1 && again == row) chosen (row); again = row; }
            void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override   { if (opened) opened (row); }
            void returnKeyPressed (int row) override   { if (opened) opened (row); }
            int again = -1;
        };

        const Riffs::Riff* chosen() const   { const int i = riffs.list.getSelectedRow(); return juce::isPositiveAndBelow (i, (int) shown.size()) ? shown[(size_t) i] : nullptr; }
        Riffs::Riff inKey (const Riffs::Riff& r) const   { return key.getSelectedId() > 1 ? r.inKey (key.getSelectedId() - 2) : r; }
        void fill()
        {
            halt(); shown.clear(); riffs.list.deselectAllRows(); riffs.again = -1;
            for (auto& r : Riffs::all()) if (r.instrument == instrument && r.style == names[styles.list.getSelectedRow()]) shown.push_back (&r);
            riffs.list.updateContent(); riffs.list.scrollToEnsureRowIsOnscreen (0); riffs.list.repaint();
        }
        void play()
        {
            const auto* r = chosen(); if (r == nullptr) return;
            const auto moved = inKey (*r);
            auto l = std::make_shared<Device::Loop>();
            l->beats = moved.beats(); l->bpm = tempo.getToggleState() && device.hostBpm.load() > 0 ? device.hostBpm.load() : moved.bpm;
            for (auto& n : moved.notes) { l->events.push_back ({ n.beat, n.note, n.velocity }); l->events.push_back ({ juce::jmin (l->beats - 0.001, n.beat + n.length), n.note, 0.0f }); }
            std::stable_sort (l->events.begin(), l->events.end(), [] (auto& a, auto& b) { return a.beat < b.beat || (a.beat == b.beat && a.velocity <= 0 && b.velocity > 0); });
            device.playLoop (std::move (l)); playing = true; stop.setButtonText ("Stop"); say ({});
        }
        void halt()   { device.playLoop (nullptr); playing = false; stop.setButtonText ("Play"); riffs.list.repaint(); }
        void add()
        {
            const auto* r = chosen(); if (r == nullptr || Riffs::addToTrack == nullptr) return;
            halt();
            const auto file = Riffs::fileFor (inKey (*r));
            if (! file.existsAsFile())                         { say ("The pattern could not be written to disk."); return; }
            if (! Riffs::addToTrack (device, file))            { say ("This track cannot take MIDI clips. Put the plugin on a MIDI track."); return; }
            const double song = device.hostBpm.load();
            say ("Added \"" + r->name + "\" to the track." + (song > 0 && std::abs (song - r->bpm) > 0.04 * r->bpm ? " It was written for " + juce::String (r->bpm) + " BPM; your song runs at " + juce::String (juce::roundToInt (song)) + "." : juce::String()));
        }
        void say (const juce::String& s)   { note = s; repaint(); }
        void timerCallback() override      { if (playing) riffs.list.repaintRow (riffs.list.getSelectedRow()); }

        void drawStyle (juce::Graphics& g, int row, juce::Rectangle<int> r, bool on) const
        {
            if (on) { g.setColour (tint.withAlpha (0.18f)); g.fillRoundedRectangle (r.reduced (0, 1).toFloat(), 4); g.setColour (tint); g.fillRoundedRectangle (r.withWidth (3).reduced (0, 5).toFloat(), 1.5f); }
            g.setColour (on ? juce::Colours::white : Theme::textMain.withAlpha (0.8f)); g.setFont (uiFont (11.5f, on)); g.drawText (names[row], r.withTrimmedLeft (12), juce::Justification::centredLeft);
        }
        void drawRiff (juce::Graphics& g, int row, juce::Rectangle<int> area, bool on) const
        {
            const auto& r = *shown[(size_t) row];
            const auto box = area.reduced (0, 2).toFloat();
            g.setColour (on ? tint.withAlpha (0.16f) : juce::Colours::white.withAlpha (0.045f)); g.fillRoundedRectangle (box, 5);
            if (on) { g.setColour (tint.withAlpha (0.9f)); g.drawRoundedRectangle (box.reduced (0.5f), 5, 1); }
            auto words = area.reduced (12, 5).withWidth (210);
            g.setColour (juce::Colours::white); g.setFont (uiFont (11.5f, true)); g.drawFittedText (r.name, words.removeFromTop (16), juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (Theme::textMuted); g.setFont (uiFont (9.0f));
            juce::String info; info << r.bpm << " BPM  -  " << r.bars << (r.bars == 1 ? " bar" : " bars");
            if (r.beatsPerBar == 3.5) info << "  -  7/8"; else if (r.beatsPerBar == 3) info << "  -  3/4";
            if (r.root >= 0) info << "  -  " << juce::MidiMessage::getMidiNoteName (key.getSelectedId() > 1 ? key.getSelectedId() - 2 : r.root, true, false, 4);
            g.drawText (info, words, juce::Justification::centredLeft);

            // The notes, small.
            const auto view = box.withTrimmedLeft (232).reduced (0, 4).withTrimmedRight (10);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (view, 3);
            for (int b = 1; b < r.bars; ++b) { g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRect (view.getX() + view.getWidth() * (float) b / (float) r.bars, view.getY(), 1.0f, view.getHeight()); }
            int lo = 127, hi = 0; for (auto& n : r.notes) { lo = juce::jmin (lo, height (n.note)); hi = juce::jmax (hi, height (n.note)); }
            const float span = (float) juce::jmax (6, hi - lo), k = view.getWidth() / (float) r.beats();
            const double now = on && playing ? device.loopBeat.load() : -1.0;
            for (auto& n : r.notes)
            {
                const float y = view.getBottom() - 4 - (view.getHeight() - 8) * ((float) (height (n.note) - lo) + (span - (float) (hi - lo)) * 0.5f) / span;
                const bool lit = now >= n.beat && now < n.beat + juce::jmax (0.18, n.length);
                g.setColour (lit ? juce::Colours::white : tint.withAlpha (0.35f + 0.6f * n.velocity));
                g.fillRect (view.getX() + (float) n.beat * k, y - 1.2f, juce::jmax (2.0f, (float) (instrument == "drums" ? 0.12 : n.length * 0.92) * k), 2.4f);
            }
            if (now >= 0) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.fillRect (view.getX() + (float) now * k, view.getY(), 1.2f, view.getHeight()); }
        }
        /** Drums are stacked as on a kit: feet, snare, toms, cymbals. */
        int height (int n) const
        {
            if (instrument != "drums") return n;
            switch (n) { case 35: case 36: return 0; case 44: return 1; case 38: case 40: return 2; case 37: case 39: case 63: return 3; case 41: case 45: return 4; case 47: return 5; case 50: case 60: return 6; case 42: return 7; case 46: case 61: return 8; case 51: case 53: case 59: case 62: return 9; default: return 10; }
        }

        Device& device;
        const juce::Colour tint;
        const juce::String instrument;
        juce::StringArray names;
        std::vector<const Riffs::Riff*> shown;
        juce::ComboBox key;
        juce::TextButton stop { "Play" }, tempo { "Song tempo" }, insert { "Add to Track" };
        juce::String note;
        int textX = 0;
        bool playing = false, dragging = false;
        Rows styles, riffs;
    };

    //==========================================================================
    class DeviceEditor final : public juce::AudioProcessorEditor, private juce::AudioProcessorListener, private juce::AsyncUpdater
    {
    public:
        explicit DeviceEditor (Device& d) : juce::AudioProcessorEditor (d), device (d), face (faceFor (d.info.id)), look (juce::Colour (face.tint))
        {
            setLookAndFeel (&look);
            getProperties().set ("aerionFixedColours", true);   // hardware does not follow the program's theme
            page.cheeks = face.cheeks; page.tint = juce::Colour (face.tint); page.name = juce::String (device.info.name).toUpperCase(); if (device.info.hasOwnName()) page.kind = juce::String (device.info.kind).toUpperCase();
            addAndMakeVisible (page);

            UserPresets::refresh (device.info.id);
            presets.setTitle ("Preset"); presets.setTooltip ("Ready-made settings, and your own under My Presets.");
            fillPresets();
            save.setTooltip ("Save these settings as your own preset, for every project"); save.setTitle ("Save preset");
            save.setClickingTogglesState (true);
            save.onClick = [this] { showSaving (save.getToggleState()); };
            presets.onChange = [this] { if (const int i = presets.getSelectedId() - 1; i >= 0) load (i); };
            auto step = [this] (int by) { const int n = device.getNumPrograms(); load ((device.getCurrentProgram() + by + n) % n); presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification); };
            previous.onClick = [step] { step (-1); };   previous.setTooltip ("Previous preset"); previous.setTitle ("Previous preset");
            next.onClick     = [step] { step (1); };    next.setTooltip ("Next preset");         next.setTitle ("Next preset");
            more.setTooltip ("Show or hide the fine settings");
            more.onClick = [this] { device.showsEverything = ! device.showsEverything; build(); };
            question.setTooltip ("How to use this plugin"); question.setTitle ("Help");
            question.onClick = [this] { toggleHelp(); };
            for (auto* c : std::initializer_list<juce::Component*> { &previous, &presets, &next, &save, &more, &question }) page.addAndMakeVisible (*c);
            if (Riffs::listFor (device.info.id).isNotEmpty())
            {
                library.setButtonText (juce::String (device.info.id) == "soundscape" ? "Journeys" : face.keys ? "Riffs" : "Beats");
                library.setTooltip ("Beats & Riffs: ready-made patterns to listen to and add to your song");
                library.setClickingTogglesState (true);
                library.onClick = [this] { showRiffs (library.getToggleState()); };
                page.addAndMakeVisible (library);
            }

            if ((picture = pictureFor (device, juce::Colour (face.tint))) != nullptr)
            {
                picture->onSelection = [this] { build(); };
                page.addAndMakeVisible (*picture);
            }
            if (face.tiles != nullptr)     page.addAndMakeVisible (*(tiles = std::make_unique<Tiles> (device.info.id, *device.findParameter (face.tiles))));
            if (face.moreTiles != nullptr) page.addAndMakeVisible (*(moreTiles = std::make_unique<Tiles> (device.info.id, *device.findParameter (face.moreTiles))));
            if (face.keys)                 page.addAndMakeVisible (*(keys = std::make_unique<Keys> (device, juce::Colour (face.tint), face.wheels)));

            setResizable (true, true);
            build();
            device.addListener (this);
        }

        ~DeviceEditor() override
        {
            device.removeListener (this);
            cancelPendingUpdate();
            setLookAndFeel (nullptr);
        }

        void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }
        void parentHierarchyChanged() override   { placeCorner(); }
        void placeCorner()
        {
            if (resizableCorner == nullptr) return;
            // The corner is for a window of its own; the insert bar sets its own scale.
            auto* holder = getParentComponent();
            resizableCorner->toFront (false);
            resizableCorner->setVisible (holder != nullptr && holder->getParentComponent() != nullptr && holder->getParentComponent() == getTopLevelComponent());
        }
        void resized() override
        {
            placeCorner();   // JUCE may just have made a new one
            if (! base.isEmpty())
                page.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) base.getWidth(), (float) getHeight() / (float) base.getHeight()));
        }

    private:
        struct Page final : juce::Component
        {
            struct Box { juce::Rectangle<int> area; juce::String title; };
            std::vector<Box> boxes;
            bool cheeks = false;
            juce::Colour tint;
            juce::String name, kind;
            int version = 0, nameRight = 0;
            Hardware::Still panel;
            void paint (juce::Graphics& g) override
            {
                panel.paint (g, getWidth(), getHeight(), version, [this] (juce::Graphics& ig) { draw (ig); });
            }
            void draw (juce::Graphics& g)
            {
                using namespace Hardware;
                auto r = getLocalBounds().toFloat();
                brushed (g, r, Colour (0xff191c21));
                const auto top = r.withHeight ((float) kHeaderH);
                vertical (g, Colour (0xff101216), Colour (0xff15181c), top); g.fillRect (top);
                g.setColour (tint.withAlpha (0.85f)); g.fillRect (top.withTop (top.getBottom() - 1.5f));
                g.setGradientFill (juce::ColourGradient::vertical (tint.withAlpha (0.16f), top.getBottom(), tint.withAlpha (0.0f), top.getBottom() + 16)); g.fillRect (top.withY (top.getBottom()).withHeight (16));
                if (cheeks)   // black side pieces with a thin light let in
                    for (auto side : { r.withWidth ((float) kCheek), r.withLeft (r.getRight() - (float) kCheek) })
                    {
                        auto round = juce::ColourGradient::horizontal (Colour (0xff050506), side.getX(), Colour (0xff050506), side.getRight()); round.addColour (0.45, Colour (0xff23262c));
                        g.setGradientFill (round); g.fillRect (side);
                        const auto line = side.withSizeKeepingCentre (2, side.getHeight() - 60);
                        auto halo = juce::ColourGradient::horizontal (tint.withAlpha (0.0f), line.getCentreX() - 8, tint.withAlpha (0.0f), line.getCentreX() + 8); halo.addColour (0.5, tint.withAlpha (0.45f));
                        g.setGradientFill (halo); g.fillRect (line.expanded (7, 3)); g.setColour (tint.brighter (0.6f)); g.fillRoundedRectangle (line, 1);
                    }

                // Name plate, between the preset buttons and the right-hand ones.
                const auto plate = juce::Rectangle<float> (200, 24).withRightX ((float) nameRight - 40).withY (10);
                Art::draw (g, "suite-emblem.png", juce::Rectangle<float> (36, 36).withRightX ((float) nameRight).withY (3));
                g.setColour (juce::Colours::white.withAlpha (0.9f)); g.setFont (uiFont (13.0f, true).withExtraKerningFactor (0.10f)); g.drawFittedText (name, plate.withHeight (15).toNearestInt(), juce::Justification::centredRight, 1, 0.7f);
                g.setColour (tint); g.setFont (uiFont (7.5f, true).withExtraKerningFactor (0.18f)); g.drawText (kind.isEmpty() ? juce::String ("AETHERIS SUITE") : kind + "  -  AETHERIS SUITE", plate.withTrimmedTop (14), juce::Justification::centredRight);

                for (auto& b : boxes)
                {
                    well (g, b.area.toFloat());
                    if (b.title.isEmpty()) continue;
                    g.setColour (tint.brighter (0.2f)); g.setFont (uiFont (8.5f, true));
                    g.drawText (b.title.toUpperCase(), b.area.withHeight (kTitleH).reduced (8, 0), juce::Justification::centredLeft);
                }
            }
        };

        void load (int program)
        {
            device.setCurrentProgram (program);
            device.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
        }

        void fillPresets()
        {
            presets.clear (juce::dontSendNotification);
            const int builtIn = 1 + (int) device.getPresets().size(), total = device.getNumPrograms();
            for (int i = 0; i < total; ++i)
            {
                if (i == builtIn) presets.addSectionHeading ("My Presets");
                presets.addItem (device.getProgramName (i), i + 1);
            }
            presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification);
        }

        void showSaving (bool on)
        {
            if (on && help != nullptr) toggleHelp();
            if (on && riffs != nullptr) showRiffs (false);
            saving.reset();
            if (on)
            {
                page.addAndMakeVisible (*(saving = std::make_unique<PresetPage> (device, juce::Colour (face.tint))));
                saving->onLoad   = [this] (int program) { load (program); fillPresets(); };
                saving->onChange = [this]
                {
                    fillPresets();
                    device.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
                };
                saving->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH));
                saving->start();
            }
            save.setToggleState (on, juce::dontSendNotification);
        }

        void showRiffs (bool on)
        {
            if (on && help != nullptr) toggleHelp();
            if (on && saving != nullptr) showSaving (false);
            riffs.reset();
            if (on)
            {
                page.addAndMakeVisible (*(riffs = std::make_unique<RiffPage> (device, juce::Colour (face.tint))));
                riffs->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH));
            }
            library.setToggleState (on, juce::dontSendNotification);
        }

        void toggleHelp()
        {
            if (riffs != nullptr) showRiffs (false);
            if (saving != nullptr) showSaving (false);
            if (help != nullptr) help.reset();
            else
            {
                page.addAndMakeVisible (*(help = std::make_unique<HelpPage> (device.info, juce::Colour (face.tint))));
                help->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH));
            }
            question.setButtonText (help != nullptr ? "X" : "?");
        }

        Control& add (juce::RangedAudioParameter& p, bool big, int cell = kCellW, bool fader = false)
        {
            controls.push_back (std::make_unique<Control> (device.info.id, p, big, cell, fader));
            page.addAndMakeVisible (*controls.back());
            return *controls.back();
        }

        /** Every section on the panel, in rows as wide as the window. */
        int panelRows (int y, int left, int inner)
        {
            constexpr int cell = 53;
            struct Part { const Device::Section* section; int width; bool faders; };
            std::vector<std::vector<Part>> rows (1);
            int used = 0;
            for (auto& s : device.getSections())
            {
                const bool faders = s.title.endsWith ("Envelope");
                const int width = (int) s.parameters.size() * (faders ? kFaderW : cell) + 8;
                if (used > 0 && used + width > inner) { rows.emplace_back(); used = 0; }
                rows.back().push_back ({ &s, width, faders }); used += width + kGap;
            }
            for (auto& row : rows)
            {
                int spare = inner + kGap; for (auto& p : row) spare -= p.width + kGap;
                int x = left;
                for (size_t i = 0; i < row.size(); ++i)
                {
                    auto& p = row[i];
                    const int extra = juce::jmax (0, spare) / (int) (row.size() - i); spare -= extra;
                    const int width = p.width + extra, n = (int) p.section->parameters.size(), each = p.faders ? kFaderW : cell;
                    page.boxes.push_back ({ { x, y, width, kTitleH + kCellH + 6 }, p.section->title });
                    for (int k = 0; k < n; ++k)
                    {
                        auto& c = add (*p.section->parameters[(size_t) k], false, cell, p.faders);
                        c.shorten (p.section->title);
                        c.setBounds (x + (width * (2 * k + 1)) / (2 * n) - each / 2, y + kTitleH, each, kCellH);
                    }
                    x += width + kGap;
                }
                y += kTitleH + kCellH + 6 + kGap;
            }
            return y;
        }

        /** Lays everything out again, at the zoom the window has now. */
        void build()
        {
            float zoom = base.isEmpty() ? 1.0f : (float) getWidth() / (float) base.getWidth();
            controls.clear(); page.boxes.clear();
            const int w = face.width, side = kPad + (face.cheeks ? kCheek : 0), inner = w - 2 * side;
            int y = kHeaderH;
            if (tiles != nullptr)     { tiles->setBounds (side, y, inner, 30); y += 30 + kGap; }
            if (picture != nullptr)   { // With everything open, the keys must still fit on a small screen.
                                        const int h = keys != nullptr && device.showsEverything ? juce::jmin (190, face.pictureH) : face.pictureH;
                                        picture->setBounds (side, y, inner, h); y += h + kGap; }
            if (moreTiles != nullptr) { moreTiles->setBounds (side, y, inner, 28); y += 28 + kGap; }

            // The big controls: what is selected in the picture, then the rest.
            std::vector<juce::RangedAudioParameter*> shown, row;
            if (picture != nullptr) row = picture->getSelectedControls();
            auto place = [&]
            {
                if (row.empty()) return;
                int total = 0; const size_t first = controls.size();
                for (auto* p : row) { total += add (*p, true).width(); shown.push_back (p); }
                const float space = juce::jmin (26.0f, (float) (inner - 16 - total) / (float) juce::jmax (1, (int) row.size() - 1));
                float x = (float) side + ((float) inner - (float) total - space * (float) (row.size() - 1)) * 0.5f;
                page.boxes.push_back ({ { side, y, inner, kBigH + 14 }, {} });
                for (size_t i = first; i < controls.size(); ++i)
                {
                    controls[i]->setBounds (juce::roundToInt (x), y + 8, controls[i]->width(), kBigH);
                    x += (float) controls[i]->width() + space;
                }
                y += kBigH + 14 + kGap; row.clear();
            };
            for (auto* id : face.main) if (id == nullptr) place(); else row.push_back (device.findParameter (id));
            place();
            if (face.full) y = panelRows (y, side, inner);

            for (auto* id : { face.tiles, face.moreTiles }) if (id != nullptr) shown.push_back (device.findParameter (id));
            const bool perSelection = picture != nullptr && ! picture->getSelectedControls().empty();   // the rest is reached by selecting
            bool anyMore = false;
            if (! perSelection && ! face.full)
                for (auto& s : device.getSections()) for (auto* p : s.parameters) anyMore = anyMore || std::find (shown.begin(), shown.end(), p) == shown.end();
            if (anyMore && device.showsEverything)
            {
                int sx = side;
                for (auto& s : device.getSections())
                {
                    std::vector<juce::RangedAudioParameter*> rest;
                    for (auto* p : s.parameters) if (std::find (shown.begin(), shown.end(), p) == shown.end()) rest.push_back (p);
                    if (rest.empty()) continue;
                    const int sw = (int) rest.size() * kCellW + 8;
                    if (sx > side && sx + sw > w - side) { sx = side; y += kTitleH + kCellH + 6 + kGap; }
                    page.boxes.push_back ({ { sx, y, sw, kTitleH + kCellH + 6 }, s.title });
                    int cx = sx + 4;
                    for (auto* p : rest) { auto& c = add (*p, false); c.shorten (s.title); c.setBounds (cx, y + kTitleH, kCellW, kCellH); cx += kCellW; }
                    sx += sw + kGap;
                }
                y += kTitleH + kCellH + 6 + kGap;
            }
            if (keys != nullptr) { keys->setBounds (side, y, inner, 76); y += 76 + kGap; }

            previous.setBounds (side, 9, 28, 26); presets.setBounds (side + 32, 9, 178, 26); next.setBounds (side + 214, 9, 28, 26); save.setBounds (side + 248, 9, 48, 26);
            question.setBounds (w - side - 28, 9, 28, 26); library.setBounds (side + 304, 9, 76, 26);
            more.setVisible (anyMore); more.setButtonText (device.showsEverything ? "Less" : "More"); more.setBounds (w - side - 104, 9, 70, 26);

            base = { 0, 0, w, y - kGap + kPad };
            ++page.version; page.nameRight = (anyMore ? more.getX() : question.getX()) - 14;
            page.setBounds (base);
            if (auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())   // room for title bar and margin
                zoom = juce::jlimit (0.4f, zoom, (float) (screen->userArea.getHeight() - 80) / (float) base.getHeight());
            if (help != nullptr) { help->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH)); help->toFront (false); }
            if (saving != nullptr) { saving->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH)); saving->toFront (false); }
            if (riffs != nullptr) { riffs->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH)); riffs->toFront (false); }
            page.repaint();
            setResizeLimits (base.getWidth() / 3, base.getHeight() / 3, base.getWidth() * 2, base.getHeight() * 2);
            getConstrainer()->setFixedAspectRatio ((double) base.getWidth() / base.getHeight());
            setSize (juce::roundToInt ((float) base.getWidth() * zoom), juce::roundToInt ((float) base.getHeight() * zoom));
            resized();
        }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override   { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override
        {
            // Another window of the same plugin may have saved or deleted one.
            if (presets.getNumItems() != device.getNumPrograms() || presets.getText() != device.getProgramName (device.getCurrentProgram())) fillPresets();
        }

        Device& device;
        const Face face;
        DeviceLook look;
        Page page;
        juce::ComboBox presets;
        juce::TextButton previous { "<" }, next { ">" }, save { "Save" }, more { "More" }, question { "?" }, library;
        std::unique_ptr<Tiles> tiles, moreTiles;
        std::unique_ptr<Picture> picture;
        std::unique_ptr<Keys> keys;
        std::vector<std::unique_ptr<Control>> controls;
        std::unique_ptr<HelpPage> help;
        std::unique_ptr<RiffPage> riffs;
        std::unique_ptr<PresetPage> saving;
        juce::TooltipWindow tooltips { this, 500 };
        juce::Rectangle<int> base;
    };
}

juce::AudioProcessorEditor* Device::createEditor()   { return new DeviceEditor (*this); }
}
