#include "Help.h"
#include "Pictures.h"

// The window of Aerion's own plugins: presets on top, a big picture to drag, a
// few big controls, and the rest behind "More".
namespace Devices
{
namespace
{
    constexpr int kPad = 12, kGap = 8, kHeaderH = 44, kBigW = 84, kBigH = 104, kCellW = 68, kCellH = 82, kTitleH = 20;

    /** What a device's window shows first. */
    struct Face
    {
        juce::uint32 tint;
        int width, pictureH;
        const char* tiles;                // choices shown as a row of buttons
        const char* moreTiles;
        std::vector<const char*> main;    // the big controls
        bool keys = false;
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
        if (id == "modulation") return { 0xffb794f4, 680, 200, "type", nullptr, { "sync", "note", "rate", "depth", "fb", "spread", "mix" } };
        if (id == "pump")       return { 0xffd53f8c, 640, 220, nullptr, nullptr, { "note", "depth", "hold", "curve", "off" } };
        if (id == "utility")    return { 0xff90cdf4, 640, 230, nullptr, nullptr, { "gain", "pan", "width", "bass", "mono" } };
        if (id == "synth")      return { 0xff76a9fa, 850, 270, nullptr, nullptr, { "det", "l2", "sub", "cut", "res", "ar", "mono", "gain" }, true };
        if (id == "sampler")    return { 0xff4fd1c5, 760, 190, nullptr, nullptr, { "root", "shot", "loop", "rev", "a", "r", "cut", "gain" }, true };
        if (id == "drums")      return { 0xfff56565, 780, 290, "kit", nullptr, { "room", "drive", "gain" } };
        if (id == "amp")        return { 0xffecc94b, 860, 230, "model", "cab", { "gain", "bass", "mid", "treb", "pres", "depth", "vol", "room" } };
        if (id == "tuner")      return { 0xff48bb78, 600, 270, nullptr, nullptr, { "tun", "a4", "mute" } };
        return { 0xff63b3ed, 640, 0, nullptr, nullptr, {} };
    }

    std::unique_ptr<Picture> pictureFor (Device& d, juce::Colour t)
    {
        const juce::String id (d.info.id);
        if (auto* p = dynamic_cast<Equaliser*> (&d))  return std::make_unique<EqPicture> (*p, t);
        if (auto* p = dynamic_cast<Sampler*> (&d))    return std::make_unique<SamplePicture> (*p, t);
        if (auto* p = dynamic_cast<Drums*> (&d))      return std::make_unique<PadsPicture> (*p, t);
        if (auto* p = dynamic_cast<Amp*> (&d))        return std::make_unique<AmpPicture> (*p, t);
        if (id == "compressor") return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::compressor);
        if (id == "gate")       return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::gate);
        if (id == "limiter")    return std::make_unique<LevelPicture> (d, t, LevelPicture::Kind::limiter);
        if (id == "deesser")    return std::make_unique<SibilancePicture> (d, t);
        if (id == "saturator")  return std::make_unique<SaturatorPicture> (d, t);
        if (id == "delay")      return std::make_unique<DelayPicture> (d, t);
        if (id == "reverb")     return std::make_unique<ReverbPicture> (d, t);
        if (id == "modulation") return std::make_unique<MotionPicture> (d, t);
        if (id == "pump")       return std::make_unique<PumpPicture> (d, t);
        if (id == "utility")    return std::make_unique<StereoPicture> (d, t);
        if (id == "synth")      return std::make_unique<SynthPicture> (d, t);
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
            const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
            const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 3.0f, thick = radius > 26 ? 4.5f : 3.0f;
            const auto centre = area.getCentre();
            const float angle = start + pos * (end - start);
            const bool hot = s.isMouseOverOrDragging() || s.hasKeyboardFocus (true);
            const auto stroke = juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

            juce::Path track, value;
            track.addCentredArc (centre.x, centre.y, radius, radius, 0, start, end, true);
            g.setColour (Theme::border); g.strokePath (track, stroke);
            // Fills from zero for a control that goes both ways.
            const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
            value.addCentredArc (centre.x, centre.y, radius, radius, 0, juce::jmin (zero, angle), juce::jmax (zero, angle), true);
            g.setColour (hot ? tint.brighter (0.25f) : tint); g.strokePath (value, stroke);

            const auto cap = juce::Rectangle<float> (radius * 1.52f, radius * 1.52f).withCentre (centre);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillEllipse (cap.translated (0, 2.0f));
            g.setGradientFill (juce::ColourGradient::vertical (Theme::surface.brighter (hot ? 0.32f : 0.2f), cap.getY(), Theme::surface.darker (0.35f), cap.getBottom())); g.fillEllipse (cap);
            g.setColour (Theme::border); g.drawEllipse (cap, 1.0f);
            g.setColour (juce::Colours::white);
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.3f, angle), centre.getPointOnCircumference (radius * 0.68f, angle) }, thick * 0.7f);
        }

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            // A switch: which way it is shows without reading.
            const auto r = b.getLocalBounds().toFloat().reduced (2.0f);
            const bool on = b.getToggleState();
            const float round = r.getHeight() * 0.5f;
            g.setColour (on ? tint : Theme::bgBase); g.fillRoundedRectangle (r, round);
            g.setColour (over || b.hasKeyboardFocus (true) ? tint.brighter (0.3f) : Theme::border); g.drawRoundedRectangle (r, round, 1.2f);
            const auto knob = juce::Rectangle<float> (r.getHeight() - 6, r.getHeight() - 6).withCentre ({ on ? r.getRight() - round : r.getX() + round, r.getCentreY() });
            g.setColour (on ? juce::Colours::white : Theme::textMuted); g.fillEllipse (knob);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
        {
            const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            g.setColour (on ? tint : down ? Theme::border : over ? Theme::surface.brighter (0.15f) : Theme::surface); g.fillRoundedRectangle (r, 6);
            g.setColour (b.hasKeyboardFocus (true) ? tint.brighter (0.4f) : on ? tint : Theme::border); g.drawRoundedRectangle (r, 6, 1.0f);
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
    class Control final : public juce::Component
    {
    public:
        Control (const juce::String& device, juce::RangedAudioParameter& p, bool isBig) : name (p.getName (40)), big (isBig)
        {
            const auto help = helpFor (device, p.getParameterID());
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p))
            {
                combo.addItemList (choice->choices, 1);
                show (combo); combo.setTooltip (help);
                comboAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (p, combo);
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
            {
                show (button); button.setTooltip (help);
                buttonAttachment = std::make_unique<juce::ButtonParameterAttachment> (p, button);
            }
            else
            {
                slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
                slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (big ? kBigW : kCellW) - 2, big ? 19 : 16);
                show (slider); slider.setTooltip (help);
                sliderAttachment = std::make_unique<juce::SliderParameterAttachment> (p, slider);
                slider.setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
            }
        }
        int width() const   { return combo.isVisible() ? (big ? 104 : kCellW) + (combo.getNumItems() > 12 ? 90 : 0) : big ? kBigW : kCellW; }

        void paint (juce::Graphics& g) override
        {
            g.setColour (big ? Theme::textMain : Theme::textMuted); g.setFont (uiFont (big ? 9.5f : 8.5f, big));
            g.drawFittedText (name, 0, 0, getWidth(), big ? 16 : 14, juce::Justification::centred, 1, 0.75f);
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
        }

    private:
        void show (juce::Component& c)   { c.setTitle (name); addAndMakeVisible (c); }
        juce::String name;
        const bool big;
        juce::Slider slider;
        juce::ComboBox combo;
        juce::ToggleButton button;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAttachment;
        std::unique_ptr<juce::ComboBoxParameterAttachment> comboAttachment;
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
            say (juce::String (h.what) + "\n", 11.0f, false, Theme::textMain);
            head ("Getting started");
            int n = 0;
            for (auto* s : h.steps) say (juce::String (++n) + ".  " + s + "\n", 10.5f, false, Theme::textMain);
            if (! h.recipes.empty()) head ("Try this");
            for (auto& r : h.recipes) { say (juce::String (r.title) + ": ", 10.5f, true, Theme::textMain); say (juce::String (r.text) + "\n", 10.5f, false, Theme::textMain); }
            head ("Good to know");
            say ("Rest the mouse on any control to read what it does. Double-click a knob to reset it, or type a value below it. Every control is described in Help > User Manual, under Aerion's own plugins.\n", 10.5f, false, Theme::textMain);
            text.setCaretPosition (0);
        }
        void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }
        void resized() override                   { text.setBounds (getLocalBounds().reduced (6)); }
    private:
        juce::TextEditor text;
    };

    //==========================================================================
    class DeviceEditor final : public juce::AudioProcessorEditor, private juce::AudioProcessorListener, private juce::AsyncUpdater
    {
    public:
        explicit DeviceEditor (Device& d) : juce::AudioProcessorEditor (d), device (d), face (faceFor (d.info.id)), look (juce::Colour (face.tint))
        {
            setLookAndFeel (&look);
            addAndMakeVisible (page);

            for (int i = 0; i < device.getNumPrograms(); ++i) presets.addItem (device.getProgramName (i), i + 1);
            presets.setTitle ("Preset"); presets.setTooltip ("Ready-made settings. A good place to start.");
            presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification);
            presets.onChange = [this] { if (const int i = presets.getSelectedId() - 1; i >= 0) load (i); };
            auto step = [this] (int by) { const int n = device.getNumPrograms(); load ((device.getCurrentProgram() + by + n) % n); presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification); };
            previous.onClick = [step] { step (-1); };   previous.setTooltip ("Previous preset"); previous.setTitle ("Previous preset");
            next.onClick     = [step] { step (1); };    next.setTooltip ("Next preset");         next.setTitle ("Next preset");
            more.setTooltip ("Show or hide the fine settings");
            more.onClick = [this] { device.showsEverything = ! device.showsEverything; build(); };
            question.setTooltip ("How to use this plugin"); question.setTitle ("Help");
            question.onClick = [this] { toggleHelp(); };
            for (auto* c : std::initializer_list<juce::Component*> { &previous, &presets, &next, &more, &question }) page.addAndMakeVisible (*c);

            if ((picture = pictureFor (device, juce::Colour (face.tint))) != nullptr)
            {
                picture->onSelection = [this] { build(); };
                page.addAndMakeVisible (*picture);
            }
            if (face.tiles != nullptr)     page.addAndMakeVisible (*(tiles = std::make_unique<Tiles> (device.info.id, *device.findParameter (face.tiles))));
            if (face.moreTiles != nullptr) page.addAndMakeVisible (*(moreTiles = std::make_unique<Tiles> (device.info.id, *device.findParameter (face.moreTiles))));
            if (face.keys)                 page.addAndMakeVisible (*(keys = std::make_unique<Keys> (device, juce::Colour (face.tint))));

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
            void paint (juce::Graphics& g) override
            {
                for (auto& b : boxes)
                {
                    g.setColour (Theme::surface.withAlpha (0.5f)); g.fillRoundedRectangle (b.area.toFloat(), Theme::radiusL);
                    g.setColour (Theme::textMuted); g.setFont (uiFont (8.5f, true));
                    g.drawText (b.title.toUpperCase(), b.area.withHeight (kTitleH).reduced (8, 0), juce::Justification::centredLeft);
                }
            }
        };

        void load (int program)
        {
            device.setCurrentProgram (program);
            device.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
        }

        void toggleHelp()
        {
            if (help != nullptr) help.reset();
            else
            {
                page.addAndMakeVisible (*(help = std::make_unique<HelpPage> (device.info, juce::Colour (face.tint))));
                help->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH));
            }
            question.setButtonText (help != nullptr ? "X" : "?");
        }

        Control& add (juce::RangedAudioParameter& p, bool big)
        {
            controls.push_back (std::make_unique<Control> (device.info.id, p, big));
            page.addAndMakeVisible (*controls.back());
            return *controls.back();
        }

        /** Lays everything out again, at the zoom the window has now. */
        void build()
        {
            float zoom = base.isEmpty() ? 1.0f : (float) getWidth() / (float) base.getWidth();
            controls.clear(); page.boxes.clear();
            const int w = face.width, inner = w - 2 * kPad;
            int y = kHeaderH;
            if (tiles != nullptr)     { tiles->setBounds (kPad, y, inner, 30); y += 30 + kGap; }
            if (picture != nullptr)   { // With everything open, the keys must still fit on a small screen.
                                        const int h = keys != nullptr && device.showsEverything ? juce::jmin (190, face.pictureH) : face.pictureH;
                                        picture->setBounds (kPad, y, inner, h); y += h + kGap; }
            if (moreTiles != nullptr) { moreTiles->setBounds (kPad, y, inner, 28); y += 28 + kGap; }

            // The big controls: what is selected in the picture, then the rest.
            std::vector<juce::RangedAudioParameter*> shown, row;
            if (picture != nullptr) row = picture->getSelectedControls();
            for (auto* id : face.main) row.push_back (device.findParameter (id));
            int total = 0; const size_t first = controls.size();
            for (auto* p : row) { total += add (*p, true).width(); shown.push_back (p); }
            const float space = juce::jmin (26.0f, (float) (inner - 16 - total) / (float) juce::jmax (1, (int) row.size() - 1));
            float x = (float) kPad + ((float) inner - (float) total - space * (float) (row.size() - 1)) * 0.5f;
            page.boxes.push_back ({ { kPad, y, inner, kBigH + 14 }, {} });
            for (size_t i = first; i < controls.size(); ++i)
            {
                controls[i]->setBounds (juce::roundToInt (x), y + 8, controls[i]->width(), kBigH);
                x += (float) controls[i]->width() + space;
            }
            y += kBigH + 14 + kGap;

            for (auto* id : { face.tiles, face.moreTiles }) if (id != nullptr) shown.push_back (device.findParameter (id));
            const bool perSelection = picture != nullptr && ! picture->getSelectedControls().empty();   // the rest is reached by selecting
            bool anyMore = false;
            if (! perSelection)
                for (auto& s : device.getSections()) for (auto* p : s.parameters) anyMore = anyMore || std::find (shown.begin(), shown.end(), p) == shown.end();
            if (anyMore && device.showsEverything)
            {
                int sx = kPad;
                for (auto& s : device.getSections())
                {
                    std::vector<juce::RangedAudioParameter*> rest;
                    for (auto* p : s.parameters) if (std::find (shown.begin(), shown.end(), p) == shown.end()) rest.push_back (p);
                    if (rest.empty()) continue;
                    const int sw = (int) rest.size() * kCellW + 8;
                    if (sx > kPad && sx + sw > w - kPad) { sx = kPad; y += kTitleH + kCellH + 6 + kGap; }
                    page.boxes.push_back ({ { sx, y, sw, kTitleH + kCellH + 6 }, s.title });
                    int cx = sx + 4;
                    for (auto* p : rest) { auto& c = add (*p, false); c.shorten (s.title); c.setBounds (cx, y + kTitleH, kCellW, kCellH); cx += kCellW; }
                    sx += sw + kGap;
                }
                y += kTitleH + kCellH + 6 + kGap;
            }
            if (keys != nullptr) { keys->setBounds (kPad, y, inner, 76); y += 76 + kGap; }

            previous.setBounds (kPad, 9, 28, 26); presets.setBounds (kPad + 32, 9, 230, 26); next.setBounds (kPad + 266, 9, 28, 26);
            question.setBounds (w - kPad - 28, 9, 28, 26);
            more.setVisible (anyMore); more.setButtonText (device.showsEverything ? "Less" : "More"); more.setBounds (w - kPad - 104, 9, 70, 26);

            base = { 0, 0, w, y - kGap + kPad };
            page.setBounds (base);
            if (auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())   // room for title bar and margin
                zoom = juce::jlimit (0.4f, zoom, (float) (screen->userArea.getHeight() - 80) / (float) base.getHeight());
            if (help != nullptr) { help->setBounds (page.getLocalBounds().withTrimmedTop (kHeaderH)); help->toFront (false); }
            page.repaint();
            setResizeLimits (base.getWidth() / 3, base.getHeight() / 3, base.getWidth() * 2, base.getHeight() * 2);
            getConstrainer()->setFixedAspectRatio ((double) base.getWidth() / base.getHeight());
            setSize (juce::roundToInt ((float) base.getWidth() * zoom), juce::roundToInt ((float) base.getHeight() * zoom));
            resized();
        }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override   { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override   { presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification); }

        Device& device;
        const Face face;
        DeviceLook look;
        Page page;
        juce::ComboBox presets;
        juce::TextButton previous { "<" }, next { ">" }, more { "More" }, question { "?" };
        std::unique_ptr<Tiles> tiles, moreTiles;
        std::unique_ptr<Picture> picture;
        std::unique_ptr<Keys> keys;
        std::vector<std::unique_ptr<Control>> controls;
        std::unique_ptr<HelpPage> help;
        juce::TooltipWindow tooltips { this, 500 };
        juce::Rectangle<int> base;
    };
}

juce::AudioProcessorEditor* Device::createEditor()   { return new DeviceEditor (*this); }
}
