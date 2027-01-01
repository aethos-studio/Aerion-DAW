#pragma once

// Screen-reader and keyboard access for controls a view paints itself.
//
// Most of Aerion's controls are drawn by their view and found by a rectangle
// test in its mouse handlers. An Accessibility::Proxy is an invisible child
// laid over one of them: it gives the control a title, a role and a value for
// screen readers, takes keyboard focus (Tab), and works the control from the
// keyboard (Space / Return press it; Up / Down, Page Up / Page Down and Home
// change a slider). An item, such as a clip, is selected by moving the focus to
// it; Return opens it and Shift+F10 its menu. Mouse input passes through to the
// view unchanged.

#include <JuceHeader.h>
#include "ThemeTokens.h"
#include <map>
#include <vector>

namespace Accessibility
{
    enum class Role { button, toggle, slider, item };

    struct Control
    {
        juce::String id;     // stable across layouts, so focus survives a resync
        juce::String title;
        Role role = Role::button;
        juce::Rectangle<int> bounds;

        std::function<void()> press;          // button, toggle; opens an item
        std::function<bool()> isOn;           // toggle; an item: is it selected
        std::function<void()> select;         // item, when the focus comes to it
        std::function<void()> showMenu;       // item

        std::function<double()> getValue;     // slider
        std::function<void (double)> setValue;
        juce::Range<double> range { 0.0, 1.0 };
        double step = 0.01, fineStep = 0.001, bigStep = 0.1, resetValue = 0.0;
        std::function<juce::String (double)> valueText;
    };

    /** Presses whatever `owner` draws at `point`, through its own mouse handlers. */
    inline void clickAt (juce::Component& owner, juce::Point<int> point, bool rightButton = false)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto pos = point.toFloat();
        auto event = [&] (juce::ModifierKeys mods)
        {
            return juce::MouseEvent (source, pos, mods, juce::MouseInputSource::defaultPressure,
                                     juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                     &owner, &owner, now, pos, now, 1, false);
        };

        owner.mouseDown (event (juce::ModifierKeys (rightButton ? juce::ModifierKeys::rightButtonModifier
                                                                : juce::ModifierKeys::leftButtonModifier)));
        owner.mouseUp (event ({}));
    }

    /** How far the focus ring reaches outside a proxy's bounds. JUCE repaints
        only a child's own rectangle when it moves or goes away, so anything
        that moves or removes a focused proxy repaints this margin as well. */
    inline constexpr int kFocusRingMargin = 4;

    class Proxy : public juce::Component
    {
    public:
        Proxy()
        {
            setInterceptsMouseClicks (false, false);
            setWantsKeyboardFocus (true);
        }

        void update (Control c)
        {
            const bool titleChanged = c.title != control.title;
            control = std::move (c);
            setTitle (control.title);

            const auto oldBounds = getBounds();
            setBounds (control.bounds);

            if (oldBounds != getBounds() && hasKeyboardFocus (false))
            {
                repaintFocusRingAt (oldBounds);
                repaintFocusRing();
            }

            if (titleChanged)
                if (auto* h = getAccessibilityHandler())
                    h->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
        }

        const Control& getControl() const noexcept { return control; }

        void press()
        {
            if (control.press != nullptr)
                control.press();

            notifyValueChanged();
        }

        void setValue (double v)
        {
            if (control.setValue == nullptr)
                return;

            control.setValue (control.range.clipValue (v));
            notifyValueChanged();
        }

        double getValue() const    { return control.getValue != nullptr ? control.getValue() : 0.0; }

        /** False while focus came from a mouse click: clicking a view that does
            not take focus itself hands it to its first proxy, and a ring there
            would mark a control nobody chose. Any key shows it again. */
        bool isFocusRingVisible() const noexcept   { return ringVisible && hasKeyboardFocus (false); }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (! ringVisible)
            {
                ringVisible = true;
                repaintFocusRing();
            }

            if (control.role == Role::item)
            {
                // Everything else, Space and the clip shortcuts included, goes on to the view.
                if (key == juce::KeyPress (juce::KeyPress::returnKey))
                {
                    press();
                    return true;
                }
                if (key == juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0) && control.showMenu != nullptr)
                {
                    const auto show = control.showMenu;
                    show();
                    return true;
                }
                return false;
            }

            if (control.role != Role::slider)
            {
                if (key.isKeyCode (juce::KeyPress::spaceKey) || key.isKeyCode (juce::KeyPress::returnKey))
                {
                    press();
                    return true;
                }

                return false;
            }

            const bool fine = key.getModifiers().isShiftDown();
            const double small = fine ? control.fineStep : control.step;

            if (key.isKeyCode (juce::KeyPress::upKey))        { setValue (getValue() + small); return true; }
            if (key.isKeyCode (juce::KeyPress::downKey))      { setValue (getValue() - small); return true; }
            if (key.isKeyCode (juce::KeyPress::pageUpKey))    { setValue (getValue() + control.bigStep); return true; }
            if (key.isKeyCode (juce::KeyPress::pageDownKey))  { setValue (getValue() - control.bigStep); return true; }
            if (key.isKeyCode (juce::KeyPress::homeKey))      { setValue (control.resetValue); return true; }

            return false;
        }

        void focusGained (FocusChangeType cause) override
        {
            ringVisible = cause != focusChangedByMouseClick;
            repaintFocusRing();

            // One that is part of a selection leaves the selection as it is.
            if (ringVisible && control.select != nullptr && (control.isOn == nullptr || ! control.isOn()))
            {
                const auto select = control.select;
                select();
            }
        }

        void focusLost (FocusChangeType) override   { repaintFocusRing(); }

        void repaintFocusRing()                     { repaintFocusRingAt (getBounds()); }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            juce::AccessibilityActions actions;
            juce::AccessibilityHandler::Interfaces interfaces;
            auto role = juce::AccessibilityRole::button;

            if (control.role == Role::slider)
            {
                role = juce::AccessibilityRole::slider;
                interfaces = juce::AccessibilityHandler::Interfaces { std::make_unique<ValueInterface> (*this) };
            }
            else
            {
                actions.addAction (juce::AccessibilityActionType::press, [this] { press(); });

                if (control.role == Role::item)
                {
                    role = juce::AccessibilityRole::listItem;
                    actions.addAction (juce::AccessibilityActionType::focus, [this] { grabKeyboardFocus(); });
                    if (control.showMenu != nullptr)
                        actions.addAction (juce::AccessibilityActionType::showMenu, [this] { if (const auto show = control.showMenu) show(); });
                }

                if (control.role == Role::toggle)
                {
                    role = juce::AccessibilityRole::toggleButton;
                    actions.addAction (juce::AccessibilityActionType::toggle, [this] { press(); });
                }
            }

            return std::make_unique<Handler> (*this, role, std::move (actions), std::move (interfaces));
        }

    private:
        struct Handler final : juce::AccessibilityHandler
        {
            Handler (Proxy& p, juce::AccessibilityRole role, juce::AccessibilityActions actions, Interfaces interfaces)
                : juce::AccessibilityHandler (p, role, std::move (actions), std::move (interfaces)), proxy (p) {}

            juce::AccessibleState getCurrentState() const override
            {
                auto state = juce::AccessibilityHandler::getCurrentState();

                if (proxy.control.role == Role::toggle)
                {
                    state = state.withCheckable();

                    if (proxy.control.isOn != nullptr && proxy.control.isOn())
                        state = state.withChecked();
                }
                else if (proxy.control.role == Role::item)
                {
                    state = state.withSelectable();

                    if (proxy.control.isOn != nullptr && proxy.control.isOn())
                        state = state.withSelected();
                }

                return state;
            }

            Proxy& proxy;
        };

        struct ValueInterface final : juce::AccessibilityValueInterface
        {
            explicit ValueInterface (Proxy& p) : proxy (p) {}

            bool isReadOnly() const override                        { return proxy.control.setValue == nullptr; }
            double getCurrentValue() const override                 { return proxy.getValue(); }
            void setValue (double v) override                       { proxy.setValue (v); }
            void setValueAsString (const juce::String& s) override  { proxy.setValue (s.getDoubleValue()); }

            juce::String getCurrentValueAsString() const override
            {
                return proxy.control.valueText != nullptr ? proxy.control.valueText (getCurrentValue())
                                                          : juce::String (getCurrentValue(), 2);
            }

            AccessibleValueRange getRange() const override
            {
                return { { proxy.control.range.getStart(), proxy.control.range.getEnd() }, proxy.control.step };
            }

            Proxy& proxy;
        };

        void notifyValueChanged()
        {
            if (auto* h = getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        }

        void repaintFocusRingAt (juce::Rectangle<int> area)
        {
            if (auto* parent = getParentComponent())
                parent->repaint (area.expanded (kFocusRingMargin));
        }

        Control control;
        bool ringVisible = false;
    };

    /** The proxies of one view, kept in step with its painted layout. */
    class ProxyPool
    {
    public:
        explicit ProxyPool (juce::Component& ownerToUse) : owner (ownerToUse) {}

        ~ProxyPool()
        {
            for (auto& [id, proxy] : proxies)
                owner.removeChildComponent (proxy.get());
        }

        /** Makes the proxies match `controls`. Their order is the Tab order;
            a view's second pool starts at a higher number than its first. */
        void sync (std::vector<Control> controls, int order = 1)
        {
            std::map<juce::String, std::unique_ptr<Proxy>> next;

            for (auto& c : controls)
            {
                auto it = proxies.find (c.id);
                std::unique_ptr<Proxy> proxy;

                if (it != proxies.end())
                {
                    proxy = std::move (it->second);
                    proxies.erase (it);
                }
                else
                {
                    proxy = std::make_unique<Proxy>();
                    owner.addAndMakeVisible (*proxy);
                }

                proxy->setExplicitFocusOrder (order++);
                const auto id = c.id;
                proxy->update (std::move (c));
                next[id] = std::move (proxy);
            }

            for (auto& [id, stale] : proxies)
            {
                if (stale->hasKeyboardFocus (false))
                    stale->repaintFocusRing();
                owner.removeChildComponent (stale.get());
            }

            proxies = std::move (next);
        }

        Proxy* find (const juce::String& id) const
        {
            auto it = proxies.find (id);
            return it != proxies.end() ? it->second.get() : nullptr;
        }

        Proxy* getFocused() const
        {
            for (auto& [id, proxy] : proxies)
                if (proxy->hasKeyboardFocus (false))
                    return proxy.get();

            return nullptr;
        }

        int size() const noexcept   { return (int) proxies.size(); }

        template <typename Fn>
        void forEach (Fn&& fn) const
        {
            for (auto& [id, proxy] : proxies)
                fn (*proxy);
        }

        /** Call from the owner's paintOverChildren(). */
        void paintFocusRing (juce::Graphics& g) const
        {
            if (auto* p = getFocused(); p != nullptr && p->isFocusRingVisible())
            {
                // Stays inside kFocusRingMargin, so moving the proxy clears it.
                const auto r = p->getBounds().toFloat();
                g.setColour (Theme::accent.withAlpha (0.22f));
                g.drawRoundedRectangle (r.expanded (2.5f), 5.0f, 2.0f);
                g.setColour (Theme::accent);
                g.drawRoundedRectangle (r.expanded (1.0f), 4.0f, 1.25f);
            }
        }

    private:
        juce::Component& owner;
        std::map<juce::String, std::unique_ptr<Proxy>> proxies;
    };
}
