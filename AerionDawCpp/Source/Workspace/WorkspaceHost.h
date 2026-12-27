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
        /** Shows and hides the insert bar; sits after the Mixer's tabs while the
            bar has an area of its own. */
        juce::Button* insertsButton = nullptr;

        void apply (juce::Rectangle<int> bounds, const Metrics& m)
        {
            metrics  = m;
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
                g.setColour (juce::Colour (0xff1a1f2b));
                g.fillRoundedRectangle (b, 3.0f);
                const float cx = b.getCentreX(), cy = b.getCentreY();
                const float w = info.growsForwards == info.collapsed ? 2.5f : -2.5f;   // where the panel's edge would go
                juce::Path arrow;
                arrow.addTriangle (cx - w, cy - 4.0f, cx + w, cy, cx - w, cy + 4.0f);
                g.setColour (isMouseOverOrDragging() ? juce::Colour (0xff63b3ed) : juce::Colour (0xff4a5568));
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

        struct Tab : public juce::TextButton
        {
            explicit Tab (Host& h)
            {
                styleTab (*this);
                onClick = [this, &h] { if (h.onTabClicked) h.onTabClicked (panel); };
            }
            Panel panel = Panel::mixer;
        };

        /** Same-width tabs with even gaps. */
        void layoutTabs()
        {
            constexpr int gap = 6;
            size_t next = 0;
            bool placedInserts = false;
            const bool insertsHaveTab = std::any_of (geometry.tabStrips.begin(), geometry.tabStrips.end(), [] (auto& s)
                { return std::find (s.tabs.begin(), s.tabs.end(), Panel::inserts) != s.tabs.end(); });
            for (auto& strip : geometry.tabStrips)
            {
                const bool withInserts = insertsButton != nullptr && ! insertsHaveTab && ! placedInserts;
                const int count = (int) strip.tabs.size() + (withInserts ? 1 : 0);
                auto r = strip.bounds.reduced (0, 3).withTrimmedLeft (8);
                const int width = juce::jlimit (24, 104, (r.getWidth() - gap * (count - 1)) / juce::jmax (1, count));
                for (auto p : strip.tabs)
                {
                    auto& tab = *tabs[next++];
                    tab.panel = p;
                    tab.setButtonText (getPanelName (p).toUpperCase());
                    tab.setTooltip (getPanelName (p) + ". Click again to fold the panel away");
                    tab.setToggleState (p == strip.active, juce::dontSendNotification);
                    tab.setBounds (r.removeFromLeft (width));
                    r.removeFromLeft (gap);
                }
                if (withInserts)
                {
                    insertsButton->setBounds (r.removeFromLeft (width));
                    placedInserts = true;
                }
            }
            if (insertsButton != nullptr) insertsButton->setVisible (placedInserts);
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
        std::vector<std::unique_ptr<Divider>> dividers;
        std::vector<std::unique_ptr<Tab>> tabs;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Host)
    };
}
