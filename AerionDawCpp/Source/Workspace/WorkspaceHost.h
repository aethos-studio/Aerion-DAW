#pragma once
#include <JuceHeader.h>
#include "LayoutModel.h"
#include "../UI/ThemeTokens.h"

namespace Aerion::Workspace
{
    /** Puts the main window's panels where a Layout says, with the dividers and
        tabs between them. The panels belong to the owner; the rest is made here. */
    class Host
    {
    public:
        explicit Host (juce::Component& p) : parent (p) {}

        Layout layout;

        /** The component that shows a panel, or null. */
        std::function<juce::Component* (Panel)> getComponent;
        std::function<void (Panel)> onTabClicked;
        /** The user moved or folded something: lay out again. */
        std::function<void()> onChange;
        /** A divider was let go. */
        std::function<void()> onResized;
        /** A dragged panel was let go: this is the layout with it in its new place. */
        std::function<void (Panel, const Layout&)> onDropped;
        /** ... or outside the window, for a window of its own, if canFloat says so. */
        std::function<void (Panel, juce::Point<int> screenPosition)> onDroppedOutside;
        std::function<bool (Panel)> canFloat;
        /** A right-click on a panel's tab or grip. */
        std::function<void (Panel, juce::Component&)> onMenu;
        /** Shows and hides the insert bar; sits after the Mixer's tabs while the
            bar has an area of its own. */
        juce::Button* insertsButton = nullptr;

        void apply (juce::Rectangle<int> bounds, const Metrics& m)
        {
            metrics  = m;
            area     = bounds;
            geometry = layout.compute (bounds, m);

            for (auto p : getAllPanels())
            {
                auto* c = getComponent (p);
                if (c == nullptr || c->getParentComponent() != &parent) continue;   // in a window of its own
                const auto place = geometry.find (p);
                if (place) c->setBounds (*place);
                c->setVisible (place.has_value());
            }

            match (dividers, geometry.dividers.size(), [this] { return std::make_unique<Divider> (*this); });
            for (size_t i = 0; i < geometry.dividers.size(); ++i) dividers[i]->show (geometry.dividers[i]);

            size_t count = 0;
            for (auto& strip : geometry.tabStrips) count += strip.tabs.size();
            match (tabs, count, [this] { return std::make_unique<Tab> (*this); });
            layoutTabs();
            layoutGrips();
        }

        const Geometry& getGeometry() const   { return geometry; }
        bool isShown (Panel p) const          { return geometry.find (p).has_value(); }

        static void styleTab (juce::TextButton& b)
        {
            b.setColour (juce::TextButton::buttonColourId,   Theme::surface);
            b.setColour (juce::TextButton::buttonOnColourId, Theme::active.withAlpha (0.25f));
            b.setColour (juce::TextButton::textColourOnId,   Theme::active);
            b.setColour (juce::TextButton::textColourOffId,  Theme::textMuted);
        }

    private:
        /** Between two panels: drag it to resize them. Beside a panel it is a thin
            strip with an arrow, and a click folds the panel away. */
        struct Divider : public juce::Component
        {
            explicit Divider (Host& h) : host (h) { setRepaintsOnMouseActivity (true); }

            void show (const Geometry::Divider& d)
            {
                info = d;
                setBounds (d.bounds);
                setMouseCursor (! d.besideRow ? juce::MouseCursor::UpDownResizeCursor
                                : d.collapsed ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
                setTitle (d.besideRow ? (d.collapsed ? "Show panel" : "Fold panel") : "Resize panel");
                repaint();
            }

            void paint (juce::Graphics& g) override
            {
                if (info.besideRow) paintArrow (g);
                else                paintGrip (g);
            }

            void paintGrip (juce::Graphics& g)
            {
                const bool lit = isMouseOverOrDragging();
                const auto b = getLocalBounds().toFloat();
                g.setColour (lit ? Theme::active.withAlpha (0.12f) : Theme::bgBase);
                g.fillRect (b);
                g.setColour (lit ? Theme::active.withAlpha (0.7f) : Theme::border.brighter (0.15f));
                g.fillRect (b.withSizeKeepingCentre (b.getWidth(), 1.0f));

                // The grip: a pill with three dots.
                const auto c = b.getCentre();
                const auto pill = juce::Rectangle<float> (44.0f, 6.0f).withCentre (c);
                g.setColour (lit ? Theme::active.withAlpha (0.35f) : Theme::surface);
                g.fillRoundedRectangle (pill, 3.0f);
                g.setColour (lit ? Theme::active : Theme::border.brighter (0.3f));
                g.drawRoundedRectangle (pill.reduced (0.5f), 3.0f, 1.0f);
                g.setColour (lit ? Theme::textMain : Theme::textMuted);
                for (int i = -1; i <= 1; ++i)
                    g.fillEllipse (juce::Rectangle<float> (2.5f, 2.5f).withCentre (c.translated ((float) i * 7.0f, 0.0f)));
            }

            void paintArrow (juce::Graphics& g)
            {
                const auto b = getLocalBounds().toFloat();
                g.setColour (Theme::surface);
                g.fillRoundedRectangle (b, 3.0f);
                const float cx = b.getCentreX(), cy = b.getCentreY();
                const float w = info.growsForwards == info.collapsed ? 2.5f : -2.5f;   // where the panel's edge would go
                juce::Path arrow;
                arrow.addTriangle (cx - w, cy - 4.0f, cx + w, cy, cx - w, cy + 4.0f);
                g.setColour (isMouseOverOrDragging() ? Theme::accent : Theme::textMuted.withAlpha (0.6f));
                g.fillPath (arrow);
            }

            void mouseDown (const juce::MouseEvent&) override   { atStart = info; }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (! e.mouseWasDraggedSinceMouseDown() || atStart.collapsed) return;
                // Measured on the parent: this strip moves under the mouse.
                const auto moved = e.getEventRelativeTo (&host.parent);
                host.layout.drag (atStart, atStart.besideRow ? moved.getDistanceFromDragStartX() : moved.getDistanceFromDragStartY(), host.metrics);
                if (host.onChange) host.onChange();
            }

            void mouseUp (const juce::MouseEvent& e) override
            {
                if (e.mouseWasDraggedSinceMouseDown() && ! atStart.collapsed)
                {
                    if (host.onResized) host.onResized();
                }
                else if (info.besideRow || info.collapsed)
                {
                    host.layout.toggleFold (info.node);
                    if (host.onChange) host.onChange();
                }
            }

            Host& host;
            Geometry::Divider info, atStart;
        };

        /** Moves a panel: what its tab and its grip have in common. */
        struct Mover
        {
            /** True once the mouse has gone far enough to mean a drag. */
            bool drag (Host& h, Panel p, juce::Component& c, const juce::MouseEvent& e)
            {
                if (menu) return true;
                if (! dragging && e.getDistanceFromDragStart() > 6)
                {
                    dragging = true;
                    c.beginDragAutoRepeat (50);   // notices Escape while the mouse is still
                }
                if (dragging) h.dragTo (p, e.getScreenPosition());
                return dragging;
            }
            bool down (Host& h, Panel p, juce::Component& c, const juce::MouseEvent& e)
            {
                dragging = false;
                menu = e.mods.isPopupMenu();
                if (menu && h.onMenu) h.onMenu (p, c);
                return menu;
            }
            /** True if it was a drag or a menu, and not a click. */
            bool up (Host& h, Panel p, const juce::MouseEvent& e)
            {
                const bool was = dragging || menu;
                if (std::exchange (dragging, false)) h.endDrag (p, e.getScreenPosition());
                menu = false;
                return was;
            }
            bool dragging = false, menu = false;
        };

        struct Tab : public juce::TextButton
        {
            explicit Tab (Host& h) : host (h)
            {
                styleTab (*this);
                onClick = [this] { if (host.onTabClicked) host.onTabClicked (panel); };
            }
            void mouseDown (const juce::MouseEvent& e) override   { if (! mover.down (host, panel, *this, e)) TextButton::mouseDown (e); }
            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (mover.drag (host, panel, *this, e)) setState (buttonNormal);
                else                                    TextButton::mouseDrag (e);
            }
            void mouseUp (const juce::MouseEvent& e) override
            {
                // The drop can give this tab to another panel.
                if (! mover.up (host, panel, e)) TextButton::mouseUp (e);
            }
            Host& host;
            Mover mover;
            Panel panel = Panel::mixer;
        };

        /** Where a panel without a tab is picked up: a short bar at its top, or dots
            at the left end of the toolbar and the transport. */
        struct Grip : public juce::Component, public juce::SettableTooltipClient
        {
            explicit Grip (Host& h) : host (h)
            {
                setRepaintsOnMouseActivity (true);
                setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            }
            void show (Panel p, juce::Rectangle<int> panelBounds)
            {
                panel = p;
                setBounds (isBar (p) ? panelBounds.removeFromLeft (10).withSizeKeepingCentre (10, 28)
                                     : panelBounds.removeFromTop (9).withSizeKeepingCentre (juce::jmin (64, panelBounds.getWidth()), 9));
                setTooltip ("Drag to move the " + getPanelName (p) + ". Right-click for more places");
                setTitle ("Move " + getPanelName (p));
            }
            void paint (juce::Graphics& g) override
            {
                const auto b = getLocalBounds().toFloat();
                g.setColour (isMouseOverOrDragging() ? Theme::active : Theme::textMuted.withAlpha (0.35f));
                if (isBar (panel))
                    for (int i = -1; i <= 1; ++i)
                        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (b.getCentre().translated (0.0f, (float) i * 7.0f)));
                else
                    g.fillRoundedRectangle (b.withSizeKeepingCentre (juce::jmin (34.0f, b.getWidth()), 3.0f), 1.5f);
            }
            void mouseDown (const juce::MouseEvent& e) override   { mover.down (host, panel, *this, e); }
            void mouseDrag (const juce::MouseEvent& e) override   { mover.drag (host, panel, *this, e); }
            void mouseUp   (const juce::MouseEvent& e) override   { mover.up (host, panel, e); }
            Host& host;
            Mover mover;
            Panel panel = Panel::inspector;
        };

        /** Over everything while a panel is dragged: where it would go, and in words. */
        struct Preview : public juce::Component
        {
            Preview()   { setInterceptsMouseClicks (false, false); }

            void show (juce::Rectangle<int> newPlace, const juce::String& newText)
            {
                if (place == newPlace && text == newText) return;
                repaint (place.getUnion (label()).expanded (2));
                place = newPlace;
                text = newText;
                repaint (place.getUnion (label()).expanded (2));
            }
            juce::Rectangle<int> label() const
            {
                if (text.isEmpty()) return {};
                const int w = juce::GlyphArrangement::getStringWidthInt (juce::Font (Theme::uiSize (13.0f)), text) + 28;
                const auto around = place.isEmpty() ? getLocalBounds() : place;
                return around.withSizeKeepingCentre (w, 30).constrainedWithin (getLocalBounds());
            }
            void paint (juce::Graphics& g) override
            {
                if (! place.isEmpty())
                {
                    const auto b = place.toFloat().reduced (2.0f);
                    g.setColour (Theme::active.withAlpha (0.22f));
                    g.fillRoundedRectangle (b, 4.0f);
                    g.setColour (Theme::active);
                    g.drawRoundedRectangle (b, 4.0f, 2.0f);
                }
                if (text.isEmpty()) return;
                const auto l = label();
                g.setColour (Theme::bgBase.withAlpha (0.94f));
                g.fillRoundedRectangle (l.toFloat(), 6.0f);
                g.setColour (Theme::active);
                g.drawRoundedRectangle (l.toFloat().reduced (0.5f), 6.0f, 1.0f);
                g.setColour (Theme::textMain);
                g.setFont (Theme::uiSize (13.0f));
                g.drawText (text, l, juce::Justification::centred, false);
            }
            juce::Rectangle<int> place;
            juce::String text;
        };

        void dragTo (Panel p, juce::Point<int> screenPosition)
        {
            if (cancelled) return;
            if (juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::escapeKey))
            {
                cancelled = true;
                preview.setVisible (false);
                return;
            }
            if (! preview.isVisible())
            {
                preview.place = {};
                preview.text = {};
                parent.addAndMakeVisible (preview);
                preview.setBounds (parent.getLocalBounds());
                preview.toFront (false);
            }
            const auto at = parent.getLocalPoint (nullptr, screenPosition);
            outside = ! parent.getLocalBounds().expanded (12).contains (at) && canFloat && canFloat (p);
            drop = outside ? std::nullopt : layout.findDrop (p, at, area, metrics);
            preview.show (drop ? drop->preview : juce::Rectangle<int>(),
                          drop ? drop->describe (p) : outside ? getPanelName (p) + ": a window of its own" : juce::String());
        }

        void endDrag (Panel p, juce::Point<int> screenPosition)
        {
            if (! cancelled) dragTo (p, screenPosition);
            preview.setVisible (false);
            const auto d = std::exchange (drop, std::nullopt);
            const bool out = std::exchange (outside, false);
            if (std::exchange (cancelled, false)) return;
            if (out)
            {
                if (onDroppedOutside) onDroppedOutside (p, screenPosition);
            }
            else if (auto moved = layout; d && moved.apply (p, *d) && onDropped)
                onDropped (p, moved);
        }

        void layoutGrips()
        {
            std::vector<Geometry::Placement> loose;
            for (auto& placed : geometry.panels)
                if (placed.panel != Panel::timeline
                    && std::none_of (geometry.tabStrips.begin(), geometry.tabStrips.end(),
                                     [&placed] (auto& s) { return std::find (s.tabs.begin(), s.tabs.end(), placed.panel) != s.tabs.end(); }))
                    loose.push_back (placed);
            match (grips, loose.size(), [this] { return std::make_unique<Grip> (*this); });
            for (size_t i = 0; i < loose.size(); ++i) grips[i]->show (loose[i].panel, loose[i].bounds);
        }

        /** Same-width tabs with even gaps. */
        void layoutTabs()
        {
            constexpr int gap = 6;
            size_t next = 0;
            // The button for the insert bar: beside the Mixer or the Piano Roll if one has a tab.
            auto& strips = geometry.tabStrips;
            auto stripWith = [&strips] (std::initializer_list<Panel> any)
            {
                return std::find_if (strips.begin(), strips.end(), [&any] (auto& s)
                    { return std::find_first_of (s.tabs.begin(), s.tabs.end(), any.begin(), any.end()) != s.tabs.end(); });
            };
            auto insertsStrip = strips.end();
            if (insertsButton != nullptr && stripWith ({ Panel::inserts }) == strips.end())
                if (insertsStrip = stripWith ({ Panel::mixer, Panel::pianoRoll }); insertsStrip == strips.end())
                    insertsStrip = strips.begin();
            for (auto& strip : strips)
            {
                const bool withInserts = insertsStrip != strips.end() && &strip == &*insertsStrip;
                const int count = (int) strip.tabs.size() + (withInserts ? 1 : 0);
                auto r = strip.bounds.reduced (0, 3).withTrimmedLeft (8);
                const int width = juce::jlimit (24, 104, (r.getWidth() - gap * (count - 1)) / juce::jmax (1, count));
                for (auto p : strip.tabs)
                {
                    auto& tab = *tabs[next++];
                    tab.panel = p;
                    tab.setButtonText (getPanelName (p).toUpperCase());
                    tab.setTooltip (getPanelName (p) + ". Click again to fold the panel away, drag to move it");
                    tab.setToggleState (p == strip.active, juce::dontSendNotification);
                    tab.setBounds (r.removeFromLeft (width));
                    r.removeFromLeft (gap);
                }
                if (withInserts)
                    insertsButton->setBounds (r.removeFromLeft (width));
            }
            if (insertsButton != nullptr) insertsButton->setVisible (insertsStrip != strips.end());
        }

        /** One component per item. Spare ones are hidden, not deleted: this can
            run inside one's own click. */
        template <typename T, typename Make>
        void match (std::vector<std::unique_ptr<T>>& pool, size_t count, Make make)
        {
            while (pool.size() < count)
            {
                pool.push_back (make());
                parent.addAndMakeVisible (*pool.back());
            }
            for (size_t i = 0; i < pool.size(); ++i) pool[i]->setVisible (i < count);
        }

        juce::Component& parent;
        Metrics metrics;
        Geometry geometry;
        juce::Rectangle<int> area;
        std::optional<Layout::Drop> drop;
        bool outside = false, cancelled = false;
        Preview preview;
        std::vector<std::unique_ptr<Divider>> dividers;
        std::vector<std::unique_ptr<Tab>> tabs;
        std::vector<std::unique_ptr<Grip>> grips;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Host)
    };
}
