#pragma once

// The parts the Refract chat is made of: its buttons, the messages, the rows of
// its lists and the box to type in. AssistantPanel puts them together.

#include "ViewShared.h"
#include "../Assistant/Assistant.h"

namespace RefractChat
{
    inline const juce::Colour violet { 0xff9f7aea }, pink { 0xffed64a6 };

    /** Refract's colours, from left to right. */
    inline juce::ColourGradient spectrum (juce::Rectangle<float> r, float alpha = 1.0f)
    {
        juce::ColourGradient g (Theme::accent.withAlpha (alpha), r.getX(), r.getY(), pink.withAlpha (alpha), r.getRight(), r.getBottom(), false);
        g.addColour (0.55, violet.withAlpha (alpha));
        return g;
    }

    /** Refract's sign: the bars of a sound, cut at a slant, the lower part moved
        aside, as things look that stand half in water. */
    inline void drawMark (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const float size = juce::jmin (area.getWidth(), area.getHeight());
        const auto r = area.withSizeKeepingCentre (size, size);
        auto at = [&r] (float x, float y) { return r.getRelativePoint (x, y); };

        const float heights[] = { 0.42f, 0.78f, 1.0f, 0.62f, 0.34f };
        juce::Path bars;
        for (int i = 0; i < 5; ++i)
        {
            const auto bar = juce::Rectangle<float> (size * 0.12f, size * heights[i]).withCentre (at (0.12f + 0.175f * (float) i, 0.5f));
            bars.addRoundedRectangle (bar, bar.getWidth() * 0.5f);
        }

        const float gap = 0.035f, shift = 0.09f;   // the cut falls from left to right
        for (bool lower : { false, true })
        {
            const float edge = lower ? gap : -gap, far = lower ? 1.2f : -0.2f;
            juce::Path half;
            half.addQuadrilateral (at (-0.2f, 0.36f + edge).x, at (-0.2f, 0.36f + edge).y, at (1.2f, 0.64f + edge).x, at (1.2f, 0.64f + edge).y,
                                   at (1.2f, far).x, at (1.2f, far).y, at (-0.2f, far).x, at (-0.2f, far).y);
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (half);
            g.setGradientFill (spectrum (r, lower ? 0.6f : 1.0f));
            g.fillPath (bars, juce::AffineTransform::translation (lower ? size * shift : 0.0f, 0.0f));
        }
    }

    //==============================================================================
    class IconButton : public juce::Button
    {
    public:
        enum class Icon { chats, add, more, detach, dock, send, stop, remove, back };

        IconButton (Icon i, const juce::String& name) : juce::Button (name), icon (i) { setIcon (i, name); }

        void setIcon (Icon i, const juce::String& name)
        {
            icon = i;
            setTitle (name);
            setTooltip (name);
            repaint();
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (1.0f);
            const float alpha = isEnabled() ? 1.0f : 0.4f;
            auto ink = over || down || hasKeyboardFocus (false) ? Theme::textMain : Theme::textMuted;

            if (icon == Icon::send || icon == Icon::stop)
            {
                g.setGradientFill (spectrum (r, alpha * (down ? 0.75f : over ? 1.0f : 0.88f)));
                g.fillEllipse (r);
                ink = juce::Colours::white;
            }
            else if (over || down)
            {
                g.setColour (Theme::surface.brighter (down ? 0.2f : 0.08f));
                g.fillRoundedRectangle (r, 6.0f);
            }
            if (hasKeyboardFocus (false))
            {
                g.setColour (Theme::accent);
                g.drawRoundedRectangle (r, icon == Icon::send || icon == Icon::stop ? r.getHeight() * 0.5f : 6.0f, 1.0f);
            }

            g.setColour (ink.withMultipliedAlpha (alpha));
            const float size = r.getHeight() * (icon == Icon::remove ? 0.36f : 0.5f);
            const auto box = r.withSizeKeepingCentre (size, size);
            auto at = [&box] (float x, float y) { return box.getRelativePoint (x, y); };
            juce::Path p;
            auto line = [&] (std::initializer_list<juce::Point<float>> points)
            {
                bool first = true;
                for (auto pt : points) { if (first) p.startNewSubPath (pt); else p.lineTo (pt); first = false; }
            };

            switch (icon)
            {
                case Icon::chats:
                    p.addEllipse (box);
                    line ({ at (0.5f, 0.22f), at (0.5f, 0.52f), at (0.72f, 0.66f) });
                    break;
                case Icon::add:
                    line ({ at (0.5f, 0.0f), at (0.5f, 1.0f) });
                    line ({ at (0.0f, 0.5f), at (1.0f, 0.5f) });
                    break;
                case Icon::more:
                    for (float x : { 0.05f, 0.5f, 0.95f })
                        g.fillEllipse (juce::Rectangle<float> (2.6f, 2.6f).withCentre (at (x, 0.5f)));
                    return;
                case Icon::detach:
                    line ({ at (0.4f, 0.1f), at (0.0f, 0.1f), at (0.0f, 1.0f), at (0.9f, 1.0f), at (0.9f, 0.6f) });
                    line ({ at (0.4f, 0.6f), at (1.0f, 0.0f) });
                    line ({ at (0.62f, 0.0f), at (1.0f, 0.0f), at (1.0f, 0.38f) });
                    break;
                case Icon::dock:
                    p.addRoundedRectangle (box, 1.5f);
                    line ({ at (0.6f, 0.0f), at (0.6f, 1.0f) });
                    break;
                case Icon::send:
                    line ({ at (0.5f, 1.0f), at (0.5f, 0.02f) });
                    line ({ at (0.1f, 0.42f), at (0.5f, 0.02f), at (0.9f, 0.42f) });
                    break;
                case Icon::stop:
                    g.fillRoundedRectangle (box.reduced (box.getWidth() * 0.12f), 2.0f);
                    return;
                case Icon::remove:
                    line ({ at (0.0f, 0.0f), at (1.0f, 1.0f) });
                    line ({ at (1.0f, 0.0f), at (0.0f, 1.0f) });
                    break;
                case Icon::back:
                    line ({ at (0.6f, 0.0f), at (0.1f, 0.5f), at (0.6f, 1.0f) });
                    break;
            }
            g.strokePath (p, juce::PathStrokeType (icon == Icon::send ? 2.0f : 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

    private:
        Icon icon;
    };

    //==============================================================================
    /** A part of the chat that is as high as it needs to be at a width. */
    struct Block : juce::Component
    {
        virtual int fit (int width) = 0;   // takes the width, returns the height
    };

    /** What the user or Refract said. The text can be selected and copied. */
    class Message : public Block
    {
    public:
        using Kind = Aerion::Assistant::Entry::Kind;

        Message (Kind k, const juce::String& t) : kind (k)
        {
            text.setMultiLine (true, true);
            text.setReadOnly (true);
            text.setCaretVisible (false);
            text.setScrollbarsShown (false);
            text.setIndents (0, 0);
            text.setBorder ({});
            text.setLineSpacing (1.12f);
            for (auto id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId,
                             juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId })
                text.setColour (id, juce::Colours::transparentBlack);
            text.setFont (Theme::uiSize (11.5f));
            text.setColour (juce::TextEditor::textColourId, kind == Kind::problem ? Theme::meterYellow.brighter (0.2f) : Theme::textMain);
            text.setTitle (kind == Kind::user ? "You" : kind == Kind::problem ? "Problem" : "Refract");
            text.setText (t, false);
            addAndMakeVisible (text);
        }

        int fit (int width) override
        {
            const bool card = kind != Kind::assistant;
            const int padX = card ? 11 : 0, padY = card ? 8 : 0;
            const int most = kind == Kind::user ? juce::jmin (width - width / 8, 520) : width;

            text.setBounds (0, 0, most - 2 * padX, 100000);
            int inner = most - 2 * padX;
            if (kind == Kind::user)
            {
                float longest = 0.0f;
                for (auto& line : juce::StringArray::fromLines (text.getText()))
                    longest = juce::jmax (longest, juce::GlyphArrangement::getStringWidth (text.getFont(), line));
                inner = juce::jlimit (12, inner, (int) std::ceil (longest) + 6);
                text.setSize (inner, 100000);
            }
            const int height = text.getTextHeight() + 2;
            bubble = { kind == Kind::user ? width - inner - 2 * padX : 0, 0, inner + 2 * padX, height + 2 * padY };
            text.setBounds (bubble.reduced (padX, padY));
            return bubble.getHeight();
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = bubble.toFloat().reduced (0.5f);
            if (kind == Kind::user)
            {
                juce::Path p;   // the corner towards the user is sharp
                p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 11.0f, 11.0f, true, true, true, false);
                g.setGradientFill (spectrum (r, 0.2f));
                g.fillPath (p);
                g.setGradientFill (spectrum (r, 0.45f));
                g.strokePath (p, juce::PathStrokeType (1.0f));
            }
            else if (kind == Kind::problem)
            {
                g.setColour (Theme::meterYellow.withAlpha (0.09f));
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (Theme::meterYellow.withAlpha (0.4f));
                g.drawRoundedRectangle (r, 8.0f, 1.0f);
            }
        }

    private:
        Kind kind;
        juce::TextEditor text;
        juce::Rectangle<int> bubble;
    };

    /** What Refract did between two messages, the same things in a row counted. */
    class Steps : public Block
    {
    public:
        void add (const juce::String& step)
        {
            if (! lines.empty() && lines.back().first == step)
                ++lines.back().second;
            else
                lines.push_back ({ step, 1 });

            juce::StringArray all;
            for (auto& [name, count] : lines)
                all.add (label (name, count));
            setTitle ("Done: " + all.joinIntoString (", "));
            repaint();
        }

        int fit (int) override   { return (int) lines.size() * kLine + 10; }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (Theme::surface.withAlpha (0.55f));
            g.fillRoundedRectangle (r, 8.0f);
            g.setFont (Theme::uiSize (10.0f));

            auto rows = getLocalBounds().reduced (10, 5);
            for (auto& [name, count] : lines)
            {
                auto row = rows.removeFromTop (kLine);
                const auto tick = row.removeFromLeft (16).toFloat().withSizeKeepingCentre (9.0f, 7.0f).translated (-3.0f, 0.0f);
                juce::Path p;
                p.startNewSubPath (tick.getRelativePoint (0.0f, 0.5f));
                p.lineTo (tick.getRelativePoint (0.36f, 1.0f));
                p.lineTo (tick.getRelativePoint (1.0f, 0.0f));
                const bool stopped = name == "Stopped";
                g.setColour (stopped ? Theme::textMuted : Theme::meterGreen);
                if (stopped) g.fillRect (tick.withSizeKeepingCentre (6.0f, 6.0f));
                else         g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (Theme::textMuted);
                g.drawText (label (name, count), row, juce::Justification::centredLeft, true);
            }
        }

    private:
        static constexpr int kLine = 18;
        static juce::String label (const juce::String& name, int count)
        {
            return count > 1 ? name + " (" + juce::String (count) + ")" : name;
        }
        std::vector<std::pair<juce::String, int>> lines;
    };

    /** Refract at work: moving dots and what it is doing. */
    class Working : public Block, private juce::Timer
    {
    public:
        void setActivity (const juce::String& now)
        {
            if (activity != now) { activity = now; setTitle (now); repaint(); }
        }

        int fit (int) override                   { return 20; }
        void visibilityChanged() override        { if (isVisible()) startTimerHz (15); else stopTimer(); }

        void paint (juce::Graphics& g) override
        {
            const juce::Colour dots[] = { Theme::accent, violet, pink };
            for (int i = 0; i < 3; ++i)
            {
                const float wave = 0.5f + 0.5f * std::sin ((float) phase * 0.42f - (float) i * 0.9f);
                g.setColour (dots[i].withAlpha (0.35f + 0.65f * wave));
                g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ 5.0f + 9.0f * (float) i, (float) getHeight() * 0.5f + 1.5f - 3.0f * wave }));
            }
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawText (activity, getLocalBounds().withTrimmedLeft (34), juce::Justification::centredLeft, true);
        }

    private:
        void timerCallback() override   { if (isShowing()) { ++phase; repaint (0, 0, 32, getHeight()); } }
        juce::String activity;
        int phase = 0;
    };

    //==============================================================================
    struct Heading : Block
    {
        Heading (const juce::String& t) : text (t)   { setTitle (t); setInterceptsMouseClicks (false, false); }
        int fit (int) override   { return 22; }
        void paint (juce::Graphics& g) override
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText (text.toUpperCase(), getLocalBounds(), juce::Justification::centredLeft, true);
        }
        juce::String text;
    };

    /** The top of an empty chat. */
    struct Welcome : Block
    {
        Welcome()   { setInterceptsMouseClicks (false, false); }
        int fit (int) override   { return 112; }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            r.removeFromTop (8);
            drawMark (g, r.removeFromTop (46).toFloat());
            r.removeFromTop (6);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (14.0f).withStyle (juce::Font::bold));
            g.drawText ("What shall we work on?", r.removeFromTop (24), juce::Justification::centred, true);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("Pick an idea or type your own.", r.removeFromTop (18), juce::Justification::centred, true);
        }
    };

    struct Note : Block
    {
        Note (const juce::String& t) : text (t)   { setTitle (t); setInterceptsMouseClicks (false, false); }
        int fit (int) override   { return 44; }
        void paint (juce::Graphics& g) override
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawFittedText (text, getLocalBounds(), juce::Justification::topLeft, 3, 1.0f);
        }
        juce::String text;
    };

    /** A line of a list to click: an idea, or a chat with its date and a way to delete it. */
    class Row : public Block
    {
    public:
        Row (const juce::String& title, const juce::String& detail, std::function<void()> onClick, std::function<void()> onRemove = {})
            : button (title, detail), canRemove (onRemove != nullptr)
        {
            button.onClick = std::move (onClick);
            addAndMakeVisible (button);
            if (canRemove)
            {
                removeBtn.onClick = std::move (onRemove);
                removeBtn.setTitle ("Delete chat: " + title);
                addAndMakeVisible (removeBtn);
            }
        }

        int fit (int) override      { return button.detail.isEmpty() ? 32 : 42; }

        void resized() override
        {
            button.setBounds (getLocalBounds());
            button.right = canRemove ? 28 : 8;
            removeBtn.setBounds (getLocalBounds().removeFromRight (28).withSizeKeepingCentre (22, 22));
        }

    private:
        struct Face : juce::Button
        {
            Face (const juce::String& t, const juce::String& d) : juce::Button (t), detail (d)
            {
                setTitle (d.isEmpty() ? t : t + ", " + d);
                setTooltip (t);
            }

            void paintButton (juce::Graphics& g, bool over, bool down) override
            {
                const auto r = getLocalBounds().toFloat().reduced (0.5f);
                g.setColour (Theme::surface.withAlpha (over || down ? 1.0f : 0.6f).brighter (down ? 0.12f : 0.0f));
                g.fillRoundedRectangle (r, 8.0f);
                if (over || hasKeyboardFocus (false)) g.setGradientFill (spectrum (r, 0.7f));
                else                                  g.setColour (Theme::border.withAlpha (0.7f));
                g.drawRoundedRectangle (r, 8.0f, 1.0f);

                auto area = getLocalBounds().withTrimmedLeft (11).withTrimmedRight (right);
                if (detail.isNotEmpty())
                {
                    area.reduce (0, 4);
                    auto low = area.removeFromBottom (15);
                    g.setColour (Theme::textMuted);
                    g.setFont (Theme::uiSize (9.0f));
                    g.drawText (detail, low, juce::Justification::centredLeft, true);
                }
                g.setColour (Theme::textMain);
                g.setFont (Theme::uiSize (10.5f));
                g.drawText (getName(), area, juce::Justification::centredLeft, true);
            }

            juce::String detail;
            int right = 8;
        };

        Face button;
        bool canRemove;
        IconButton removeBtn { IconButton::Icon::remove, "Delete chat" };
    };

    //==============================================================================
    /** Blocks one below the other, scrolling. */
    class Column : public juce::Viewport
    {
    public:
        Column()
        {
            setViewedComponent (&content, false);
            setScrollBarsShown (true, false);
            setScrollBarThickness (6);
            getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, Theme::textMuted.withAlpha (0.35f));
        }

        void clear()   { blocks.clear(); }

        template <typename T> T& add (std::unique_ptr<T> block, int gapAbove = 8)
        {
            auto& b = *block;
            content.addAndMakeVisible (b);
            blocks.push_back ({ std::move (block), gapAbove });
            return b;
        }

        /** Places the blocks; `toEnd` shows the last one, else the place stays. */
        void arrange (bool toEnd)
        {
            const int width = juce::jmax (60, getWidth() - getScrollBarThickness() - 2);
            int y = 0;
            for (auto& [block, gap] : blocks)
            {
                if (! block->isVisible())
                    continue;
                y += y > 0 ? gap : 0;
                const int height = block->fit (width);
                block->setBounds (0, y, width, height);
                y += height;
            }
            content.setSize (width, y + 4);
            if (toEnd)
                setViewPosition (0, juce::jmax (0, content.getHeight() - getHeight()));
        }

        /** As add(), but in front of the last block. */
        template <typename T> T& insertBeforeLast (std::unique_ptr<T> block, int gapAbove)
        {
            jassert (! blocks.empty());
            auto& b = add (std::move (block), gapAbove);
            std::swap (blocks[blocks.size() - 1], blocks[blocks.size() - 2]);
            return b;
        }

        bool isAtEnd() const   { return getViewPositionY() + getHeight() >= content.getHeight() - 24; }

        void resized() override
        {
            const bool end = isAtEnd();
            juce::Viewport::resized();
            arrange (end && keepsEnd);
        }

        bool keepsEnd = false;   // a chat stays at its last message

    private:
        juce::Component content;
        std::vector<std::pair<std::unique_ptr<Block>, int>> blocks;
    };

    //==============================================================================
    /** The box to type in, with the model and the send button. It grows with the text. */
    class Composer : public juce::Component, private juce::TextEditor::Listener
    {
    public:
        Composer()
        {
            input.setTitle ("Message to Refract");
            input.setMultiLine (true, true);
            input.setReturnKeyStartsNewLine (false);
            input.setFont (Theme::uiSize (11.5f));
            input.setTextToShowWhenEmpty ("Ask Refract...", Theme::textMuted);
            input.setIndents (2, 2);
            input.setScrollBarThickness (8);
            for (auto id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId,
                             juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId })
                input.setColour (id, juce::Colours::transparentBlack);
            input.setColour (juce::TextEditor::textColourId, Theme::textMain);
            input.addListener (this);
            input.onFocus = [this] { repaint(); };
            for (auto* c : std::initializer_list<juce::Component*> { &input, &send, &model })
                addAndMakeVisible (c);
        }

        /** The height it would like at its width. */
        int getIdealHeight() const
        {
            return juce::jlimit (22, 118, input.getTextHeight() + 8) + 46;
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (9, 7);
            auto low = r.removeFromBottom (28);
            send.setBounds (low.removeFromRight (28));
            low.removeFromRight (6);
            model.setBounds (low.withSizeKeepingCentre (low.getWidth(), 22));
            r.removeFromBottom (4);
            input.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (r, 12.0f);
            if (input.hasKeyboardFocus (true)) g.setGradientFill (spectrum (r, 0.9f));
            else                               g.setColour (Theme::border);
            g.drawRoundedRectangle (r, 12.0f, 1.2f);
        }

        /** Return sends, Shift+Return starts a new line. */
        struct Input : juce::TextEditor
        {
            bool keyPressed (const juce::KeyPress& key) override
            {
                if (key == juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0))
                {
                    insertTextAtCaret ("\n");
                    return true;
                }
                return juce::TextEditor::keyPressed (key);
            }
            void focusGained (FocusChangeType t) override   { juce::TextEditor::focusGained (t); if (onFocus) onFocus(); }
            void focusLost (FocusChangeType t) override     { juce::TextEditor::focusLost (t);   if (onFocus) onFocus(); }
            std::function<void()> onFocus;
        };

        /** The model's name, to click for another. */
        struct ModelButton : juce::Button
        {
            ModelButton() : juce::Button ("Model")   { setTooltip ("Choose the model"); }
            void paintButton (juce::Graphics& g, bool over, bool down) override
            {
                const auto font = Theme::uiSize (9.5f);
                g.setFont (font);
                const int wide = juce::jmin (getWidth(), juce::GlyphArrangement::getStringWidthInt (font, getButtonText()) + 30);
                const auto r = getLocalBounds().withWidth (wide).toFloat().reduced (0.5f);
                g.setColour (Theme::surface.withAlpha (over || down ? 1.0f : 0.7f).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
                if (hasKeyboardFocus (false))
                {
                    g.setColour (Theme::accent);
                    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
                }
                g.setColour ((over ? Theme::textMain : Theme::textMuted).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
                g.drawText (getButtonText(), getLocalBounds().withWidth (wide).withTrimmedLeft (10).withTrimmedRight (18), juce::Justification::centredLeft, true);
                const float x = r.getRight() - 12.0f, y = r.getCentreY();
                juce::Path p;
                p.startNewSubPath (x - 3.0f, y - 1.5f);
                p.lineTo (x, y + 1.5f);
                p.lineTo (x + 3.0f, y - 1.5f);
                g.strokePath (p, juce::PathStrokeType (1.3f));
            }
        };

        Input input;
        IconButton send { IconButton::Icon::send, "Send" };
        ModelButton model;
        std::function<void()> onHeightChanged;

    private:
        void textEditorTextChanged (juce::TextEditor&) override
        {
            if (getIdealHeight() != getHeight() && onHeightChanged)
                onHeightChanged();
        }
    };

    /** "5 min ago", "Yesterday, 14:03", "3 Dec". */
    inline juce::String whenText (juce::Time t, juce::Time now = juce::Time::getCurrentTime())
    {
        const auto minutes = (now - t).inMinutes();
        if (minutes < 1.0)    return "Just now";
        if (minutes < 60.0)   return juce::String ((int) minutes) + " min ago";
        const auto dayOf = [] (juce::Time x) { return juce::Time (x.getYear(), x.getMonth(), x.getDayOfMonth(), 12, 0); };
        const int days = juce::roundToInt ((dayOf (now) - dayOf (t)).inDays());
        if (days == 0)        return "Today, " + t.formatted ("%H:%M");
        if (days == 1)        return "Yesterday, " + t.formatted ("%H:%M");
        return juce::String (t.getDayOfMonth()) + " " + t.getMonthName (true) + (t.getYear() != now.getYear() ? " " + juce::String (t.getYear()) : juce::String());
    }
}
