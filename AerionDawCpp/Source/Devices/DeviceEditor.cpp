#include "Device.h"
#include "Effects.h"
#include "Instruments.h"
#include "../UI/ThemeTokens.h"

// The window of Aerion's own plugins: presets and a meter on top, a picture
// where one helps (EQ curve, sample), and the controls in their sections.
namespace Devices
{
namespace
{
    constexpr int kCellW = 68, kCellH = 82, kPad = 10, kGap = 8, kTitleH = 20, kHeaderH = 40;

    juce::Font small (float size, bool bold = false)   { auto f = Theme::uiSize (size); f.setBold (bold); return f; }

    class DeviceLook final : public juce::LookAndFeel_V4
    {
    public:
        DeviceLook()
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
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override   { return small (9.5f); }
        juce::Font getPopupMenuFont() override                  { return small (10.5f); }
        juce::Font getLabelFont (juce::Label&) override         { return small (8.5f); }

        void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
        {
            const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
            const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 3.0f;
            const auto centre = area.getCentre();
            const float angle = start + pos * (end - start);

            juce::Path track, value;
            track.addCentredArc (centre.x, centre.y, radius, radius, 0, start, end, true);
            g.setColour (Theme::border);
            g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Fills from zero for a control that goes both ways.
            const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
            value.addCentredArc (centre.x, centre.y, radius, radius, 0, juce::jmin (zero, angle), juce::jmax (zero, angle), true);
            g.setColour (s.isMouseOverOrDragging() || s.hasKeyboardFocus (true) ? Theme::accent.brighter (0.2f) : Theme::accent);
            g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour (Theme::surface);
            g.fillEllipse (juce::Rectangle<float> (radius * 1.5f, radius * 1.5f).withCentre (centre));
            g.setColour (Theme::textMain);
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.35f, angle), centre.getPointOnCircumference (radius * 0.72f, angle) }, 2.0f);
        }

        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            g.setColour (on ? Theme::active : Theme::bgBase);
            g.fillRoundedRectangle (r, Theme::radiusM);
            g.setColour (over || b.hasKeyboardFocus (true) ? Theme::accent : Theme::border);
            g.drawRoundedRectangle (r, Theme::radiusM, 1.0f);
            g.setColour (on ? juce::Colours::white : Theme::textMuted);
            g.setFont (small (9.0f, true));
            g.drawText (on ? "ON" : "OFF", r, juce::Justification::centred);
        }
    };

    //==========================================================================
    class Control final : public juce::Component
    {
    public:
        explicit Control (juce::RangedAudioParameter& p) : name (p.getName (40))
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p))
            {
                combo.addItemList (choice->choices, 1);
                show (combo);
                comboAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (p, combo);
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
            {
                show (button);
                buttonAttachment = std::make_unique<juce::ButtonParameterAttachment> (p, button);
            }
            else
            {
                slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
                slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, kCellW - 2, 16);
                show (slider);
                sliderAttachment = std::make_unique<juce::SliderParameterAttachment> (p, slider);
                slider.setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (Theme::textMuted);
            g.setFont (small (8.5f));
            g.drawFittedText (name, 0, 0, getWidth(), 14, juce::Justification::centred, 1, 0.75f);
        }

        void resized() override
        {
            auto r = getLocalBounds().withTrimmedTop (14);
            slider.setBounds (r);
            combo.setBounds (r.withSizeKeepingCentre (r.getWidth() - 4, 22));
            button.setBounds (r.withSizeKeepingCentre (40, 22));
        }

        void shorten (const juce::String& sectionTitle)
        {
            // "Kick Level" under the heading KICK is just "Level".
            if (name.startsWith (sectionTitle + " "))
                name = name.substring (sectionTitle.length() + 1);
        }

    private:
        void show (juce::Component& c)   { c.setTitle (name); addAndMakeVisible (c); }

        juce::String name;
        juce::Slider slider;
        juce::ComboBox combo;
        juce::ToggleButton button;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAttachment;
        std::unique_ptr<juce::ComboBoxParameterAttachment> comboAttachment;
        std::unique_ptr<juce::ButtonParameterAttachment> buttonAttachment;
    };

    //==========================================================================
    class ReductionMeter final : public juce::Component, private juce::Timer
    {
    public:
        explicit ReductionMeter (Device& d) : device (d)   { setInterceptsMouseClicks (false, false); startTimerHz (30); }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            const auto label = r.removeFromRight (56);
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (r, 3.0f);
            const float part = juce::jlimit (0.0f, 1.0f, shown / 24.0f);
            g.setColour (Theme::meterYellow);
            g.fillRoundedRectangle (r.reduced (2.0f).removeFromRight ((r.getWidth() - 4.0f) * part), 2.0f);
            g.setColour (Theme::textMuted);
            g.setFont (small (9.0f));
            g.drawText ((shown < 0.05f ? "" : "-") + juce::String (juce::jmax (0.0f, shown), 1) + " dB", label, juce::Justification::centredRight);
        }

    private:
        void timerCallback() override
        {
            const float now = device.gainReductionDb.load (std::memory_order_relaxed);
            const float next = now > shown ? now : shown + 0.35f * (now - shown);
            if (std::abs (next - shown) > 0.02f) { shown = next; repaint(); }
        }
        Device& device;
        float shown = 0;
    };

    //==========================================================================
    /** The EQ's curve over the live spectrum. Drag a point to move its band;
        the wheel changes how wide it is; double-click takes its gain away. */
    class EqGraph final : public juce::Component, private juce::Timer
    {
    public:
        explicit EqGraph (Equaliser& e) : eq (e)
        {
            setTitle ("EQ curve");
            level.fill (-100.0f);
            startTimerHz (30);
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (r, Theme::radiusM);
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (getLocalBounds().reduced (1));

            g.setFont (small (8.0f));
            for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                g.setColour (Theme::border.withAlpha (0.5f));
                g.drawVerticalLine (juce::roundToInt (xFor (f)), 0, r.getBottom());
                g.setColour (Theme::textMuted.withAlpha (0.7f));
                g.drawText (f >= 1000 ? juce::String (f / 1000, 0) + "k" : juce::String (f, 0),
                            juce::Rectangle<float> (xFor (f) + 3, r.getBottom() - 14, 30, 12), juce::Justification::left);
            }
            for (int db = -12; db <= 12; db += 6)
            {
                g.setColour (Theme::border.withAlpha (db == 0 ? 0.9f : 0.4f));
                g.drawHorizontalLine (juce::roundToInt (yFor ((float) db)), 0, r.getRight());
            }

            juce::Path spectrum;
            spectrum.startNewSubPath (0, r.getBottom());
            for (int x = 0; x < getWidth(); x += 2)
                spectrum.lineTo ((float) x, juce::jmap (juce::jlimit (-90.0f, 0.0f, levelAt (freqAt ((float) x))), -90.0f, 0.0f, r.getBottom(), 0.0f));
            spectrum.lineTo (r.getRight(), r.getBottom());
            g.setColour (Theme::textMuted.withAlpha (0.18f));
            g.fillPath (spectrum);

            juce::Path curve;
            for (int x = 0; x <= getWidth(); x += 2)
            {
                const float y = yFor (juce::jlimit (-30.0f, 30.0f, eq.responseDb (freqAt ((float) x))));
                if (x == 0) curve.startNewSubPath (0, y); else curve.lineTo ((float) x, y);
            }
            g.setColour (Theme::accent);
            g.strokePath (curve, juce::PathStrokeType (2.0f));

            auto& bands = eq.getBands();
            for (int i = 0; i < (int) bands.size(); ++i)
            {
                const auto p = pointFor (bands[(size_t) i]);
                const bool on = bands[(size_t) i].on == nullptr || bands[(size_t) i].on->get();
                g.setColour (on ? (i == active ? Theme::accent.brighter (0.4f) : Theme::active) : Theme::surface);
                g.fillEllipse (juce::Rectangle<float> (15, 15).withCentre (p));
                g.setColour (on ? juce::Colours::white : Theme::textMuted);
                g.drawEllipse (juce::Rectangle<float> (15, 15).withCentre (p), 1.0f);
                g.setFont (small (8.0f, true));
                g.drawText (juce::String (i + 1), juce::Rectangle<float> (15, 15).withCentre (p), juce::Justification::centred);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override   { setActive (bandAt (e.position)); }
        void mouseExit (const juce::MouseEvent&) override     { if (! dragging) setActive (-1); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            setActive (bandAt (e.position));
            dragging = active >= 0;
            if (! dragging) return;
            auto& b = band();
            b.freq->beginChangeGesture();
            if (b.gain) b.gain->beginChangeGesture();
            if (b.on != nullptr && ! b.on->get()) set (*b.on, 1.0f);   // moving a cut turns it on
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging) return;
            auto& b = band();
            b.freq->setValueNotifyingHost (b.freq->convertTo0to1 (juce::jlimit (20.0f, 20000.0f, freqAt (e.position.x))));
            if (b.gain) b.gain->setValueNotifyingHost (b.gain->convertTo0to1 (juce::jlimit (-18.0f, 18.0f, dbAt (e.position.y))));
            repaint();
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (! dragging) return;
            band().freq->endChangeGesture();
            if (band().gain) band().gain->endChangeGesture();
            dragging = false;
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const int i = bandAt (e.position); i >= 0)
            {
                auto& b = eq.getBands()[(size_t) i];
                if (b.gain) set (*b.gain, b.gain->convertTo0to1 (0.0f));
                if (b.on)   set (*b.on, 0.0f);
            }
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (const int i = bandAt (e.position); i >= 0)
                if (auto* q = eq.getBands()[(size_t) i].q)
                    set (*q, juce::jlimit (0.0f, 1.0f, q->convertTo0to1 (q->get()) + w.deltaY * 0.25f));
        }

    private:
        static constexpr float kRange = 20.0f;

        static void set (juce::RangedAudioParameter& p, float value)
        {
            p.beginChangeGesture(); p.setValueNotifyingHost (value); p.endChangeGesture();
        }
        Equaliser::Band& band()              { return eq.getBands()[(size_t) active]; }
        float xFor (float f) const           { return (float) getWidth() * std::log (f / 20.0f) / std::log (1000.0f); }
        float freqAt (float x) const         { return 20.0f * std::pow (1000.0f, x / (float) getWidth()); }
        float yFor (float db) const          { return (float) getHeight() * (0.5f - db / (2.0f * kRange)); }
        float dbAt (float y) const           { return (0.5f - y / (float) getHeight()) * 2.0f * kRange; }

        juce::Point<float> pointFor (const Equaliser::Band& b) const
        {
            return { juce::jlimit (9.0f, (float) getWidth() - 9.0f, xFor (b.freq->get())), yFor (b.gain ? b.gain->get() : 0.0f) };
        }
        int bandAt (juce::Point<float> p) const
        {
            int best = -1; float nearest = 14.0f;
            for (int i = 0; i < 7; ++i)
                if (const float d = pointFor (eq.getBands()[(size_t) i]).getDistanceFrom (p); d < nearest) { nearest = d; best = i; }
            return best;
        }
        void setActive (int i)
        {
            if (std::exchange (active, i) != i) repaint();
            setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }

        float levelAt (float f) const
        {
            const float bin = f * (float) Device::kScopeSize / (float) juce::jmax (8000.0, eq.getSampleRate());
            const int i = juce::jlimit (0, Device::kScopeSize / 2 - 2, (int) bin);
            return level[(size_t) i] + (bin - (float) (int) bin) * (level[(size_t) i + 1] - level[(size_t) i]);
        }

        void timerCallback() override
        {
            if (! isShowing()) return;
            const int from = eq.scopePos.load (std::memory_order_acquire);
            for (int i = 0; i < Device::kScopeSize; ++i)
                data[(size_t) i] = eq.scope[(size_t) ((from + i) & (Device::kScopeSize - 1))].load (std::memory_order_relaxed);
            std::fill (data.begin() + Device::kScopeSize, data.end(), 0.0f);
            window.multiplyWithWindowingTable (data.data(), (size_t) Device::kScopeSize);
            fft.performFrequencyOnlyForwardTransform (data.data(), true);
            for (size_t i = 0; i < level.size(); ++i)
            {
                // Tilted up 3 dB an octave, so music looks about level.
                const float hz = juce::jmax (20.0f, (float) i * (float) eq.getSampleRate() / (float) Device::kScopeSize);
                const float db = gainToDb (data[i] * 4.0f / (float) Device::kScopeSize) + 3.0f * std::log2 (hz / 1000.0f);
                level[i] += (db > level[i] ? 0.6f : 0.15f) * (db - level[i]);
            }
            repaint();
        }

        Equaliser& eq;
        juce::dsp::FFT fft { 12 };
        juce::dsp::WindowingFunction<float> window { (size_t) Device::kScopeSize, juce::dsp::WindowingFunction<float>::hann };
        std::array<float, (size_t) Device::kScopeSize * 2> data {};
        std::array<float, (size_t) Device::kScopeSize / 2 + 1> level {};
        int active = -1;
        bool dragging = false;
    };

    //==========================================================================
    class SampleView final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
    {
    public:
        explicit SampleView (Sampler& s) : sampler (s)
        {
            setTitle ("Sample");
            load.setButtonText ("Load...");
            load.setColour (juce::TextButton::buttonColourId, Theme::surface);
            load.onClick = [this] { choose(); };
            addAndMakeVisible (load);
            startTimerHz (10);
        }

        void resized() override   { load.setBounds (getWidth() - 74, 6, 68, 22); }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (r, Theme::radiusM);
            const auto sample = sampler.getSample();
            const auto file = sampler.getMediaFile();

            if (sample != nullptr)
            {
                const auto [a, b] = sampler.getRange();
                g.setColour (Theme::active.withAlpha (0.16f));
                g.fillRect (juce::Rectangle<float> (a * r.getWidth(), 0, (b - a) * r.getWidth(), r.getHeight()));
                const float mid = r.getCentreY(), half = r.getHeight() * 0.42f;
                for (int x = 0; x < getWidth(); ++x)
                {
                    const int from = (int) ((juce::int64) x * sample->length / getWidth());
                    const int count = juce::jmax (1, sample->length / getWidth());
                    const auto range = sample->audio.findMinMax (0, from, juce::jmin (count, sample->length - from));
                    const float at = (float) x / r.getWidth();
                    g.setColour (at >= a && at <= b ? Theme::accent : Theme::border);
                    g.drawVerticalLine (x, mid - range.getEnd() * half, mid - range.getStart() * half + 1.0f);
                }
            }

            g.setFont (small (10.0f));
            g.setColour (sample == nullptr && file != juce::File() ? Theme::meterRed : Theme::textMain);
            const auto text = sample != nullptr ? file.getFileName()
                            : file != juce::File() ? "Missing: " + file.getFileName()
                                                   : juce::String();
            g.drawText (text, getLocalBounds().reduced (10, 6).removeFromTop (22).withTrimmedRight (76), juce::Justification::centredLeft);
            if (sample == nullptr)
            {
                g.setColour (Theme::textMuted);
                g.drawText ("Drop an audio file here, or click Load", getLocalBounds(), juce::Justification::centred);
            }
            g.setColour (over ? Theme::accent : Theme::border);
            g.drawRoundedRectangle (r.reduced (0.5f), Theme::radiusM, over ? 2.0f : 1.0f);
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
        }
        void fileDragEnter (const juce::StringArray&, int, int) override   { over = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override              { over = false; repaint(); }
        void filesDropped (const juce::StringArray& files, int, int) override   { over = false; open (juce::File (files[0])); }

    private:
        void choose()
        {
            chooser = std::make_unique<juce::FileChooser> ("Load a Sample", sampler.getMediaFile().getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<SampleView> (this)] (const juce::FileChooser& c)
                                  {
                                      if (safe != nullptr && c.getResult() != juce::File())
                                          safe->open (c.getResult());
                                  });
        }
        void open (const juce::File& f)
        {
            if (! sampler.setMediaFile (f))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Sampler", "This audio file can't be read:\n" + f.getFileName());
            repaint();
        }
        void timerCallback() override
        {
            const auto range = sampler.getRange();
            const auto* now = sampler.getSample().get();
            if (range != lastRange || now != lastSample) { lastRange = range; lastSample = now; repaint(); }
        }

        Sampler& sampler;
        juce::TextButton load;
        std::unique_ptr<juce::FileChooser> chooser;
        std::pair<float, float> lastRange { -1.0f, -1.0f };
        const void* lastSample = nullptr;
        bool over = false;
    };

    //==========================================================================
    class DeviceEditor final : public juce::AudioProcessorEditor, private juce::AudioProcessorListener, private juce::AsyncUpdater
    {
    public:
        explicit DeviceEditor (Device& d) : juce::AudioProcessorEditor (d), device (d)
        {
            setLookAndFeel (&look);
            addAndMakeVisible (page);

            for (int i = 0; i < device.getNumPrograms(); ++i)
                presets.addItem (device.getProgramName (i), i + 1);
            presets.setTitle ("Preset");
            presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification);
            presets.onChange = [this]
            {
                if (const int i = presets.getSelectedId() - 1; i >= 0)
                {
                    device.setCurrentProgram (i);
                    device.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
                }
            };
            page.addAndMakeVisible (presets);

            if (device.showsGainReduction)
                page.addAndMakeVisible (*(meter = std::make_unique<ReductionMeter> (device)));

            int pictureH = 0;
            if (auto* eq = dynamic_cast<Equaliser*> (&device))    { picture = std::make_unique<EqGraph> (*eq); pictureH = 190; }
            if (auto* s = dynamic_cast<Sampler*> (&device))       { picture = std::make_unique<SampleView> (*s); pictureH = 120; }
            if (picture != nullptr)
                page.addAndMakeVisible (*picture);

            const int width = layOut (kHeaderH + (pictureH > 0 ? pictureH + kGap : 0));
            presets.setBounds (kPad, 9, 170, 24);
            if (meter != nullptr)   meter->setBounds (kPad + 186, 14, juce::jmax (90, width - 2 * kPad - 186), 14);
            if (picture != nullptr) picture->setBounds (kPad, kHeaderH, width - 2 * kPad, pictureH);

            base = page.getLocalBounds();
            setResizable (true, false);
            setResizeLimits (base.getWidth() / 3, base.getHeight() / 3, base.getWidth() * 2, base.getHeight() * 2);
            getConstrainer()->setFixedAspectRatio ((double) base.getWidth() / base.getHeight());
            setSize (base.getWidth(), base.getHeight());
            device.addListener (this);
        }

        ~DeviceEditor() override
        {
            device.removeListener (this);
            cancelPendingUpdate();
            setLookAndFeel (nullptr);
        }

        void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }
        void resized() override
        {
            if (! base.isEmpty())
                page.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) base.getWidth(), (float) getHeight() / (float) base.getHeight()));
        }

    private:
        struct Page final : juce::Component
        {
            struct Box { juce::Rectangle<int> area; juce::String title; };
            std::vector<Box> boxes;
            juce::String summary;
            void paint (juce::Graphics& g) override
            {
                for (auto& b : boxes)
                {
                    g.setColour (Theme::surface.withAlpha (0.55f));
                    g.fillRoundedRectangle (b.area.toFloat(), Theme::radiusM);
                    g.setColour (Theme::textMuted);
                    g.setFont (small (8.5f, true));
                    g.drawText (b.title.toUpperCase(), b.area.withHeight (kTitleH).reduced (8, 0), juce::Justification::centredLeft);
                }
            }
        };

        /** Sections side by side, wrapped into rows of about the same length.
            Returns the page's width. */
        int layOut (int top)
        {
            auto widthOf = [] (const Device::Section& s) { return juce::jmax (1, (int) s.parameters.size()) * kCellW + 8; };
            int total = 0, widest = 0;
            for (auto& s : device.getSections()) { total += widthOf (s) + kGap; widest = juce::jmax (widest, widthOf (s)); }
            const int limit = juce::jmax (widest, total <= 700 ? total : juce::jlimit (640, 900, total / (total > 2200 ? 3 : 2) + 60));

            int x = kPad, y = top, right = 0;
            for (auto& s : device.getSections())
            {
                const int w = widthOf (s);
                if (x > kPad && x + w > kPad + limit) { x = kPad; y += kTitleH + kCellH + 6 + kGap; }
                page.boxes.push_back ({ { x, y, w, kTitleH + kCellH + 6 }, s.title });
                int cx = x + 4;
                for (auto* p : s.parameters)
                {
                    controls.push_back (std::make_unique<Control> (*p));
                    controls.back()->shorten (s.title);
                    controls.back()->setBounds (cx, y + kTitleH, kCellW, kCellH);
                    page.addAndMakeVisible (*controls.back());
                    cx += kCellW;
                }
                x += w + kGap;
                right = juce::jmax (right, x - kGap);
            }
            const int width = juce::jmax (right + kPad, device.showsGainReduction ? 400 : 200);
            page.setBounds (0, 0, width, y + kTitleH + kCellH + 6 + kPad);
            return width;
        }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override   { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override   { presets.setSelectedId (device.getCurrentProgram() + 1, juce::dontSendNotification); }

        Device& device;
        DeviceLook look;
        Page page;
        juce::ComboBox presets;
        std::unique_ptr<ReductionMeter> meter;
        std::unique_ptr<juce::Component> picture;
        std::vector<std::unique_ptr<Control>> controls;
        juce::Rectangle<int> base;
    };
}

juce::AudioProcessorEditor* Device::createEditor()   { return new DeviceEditor (*this); }
}
