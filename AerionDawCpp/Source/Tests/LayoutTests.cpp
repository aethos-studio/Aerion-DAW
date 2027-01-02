#include <JuceHeader.h>
#include "../Workspace/LayoutModel.h"
#include "../UI/WindowPlace.h"
#include "../Workspace/WorkspaceHost.h"
#include "../Views/Mixer.h"

using namespace Aerion::Workspace;

namespace
{
    // The fixed layout of v0.5.6 (MainComponent::resized), kept as the reference
    // that Aerion's own layout must still match.
    struct OldState
    {
        bool inspectorFolded = false, browserFolded = false, panelFolded = false, pianoRoll = false, inserts = false;
        int mixerHeight = 0, insertBarHeight = 120;   // 0: never resized
    };

    struct OldResult { juce::Rectangle<int> toolbar, transport, inspector, inspectorStrip, browser, browserStrip, timeline, tabs, resizer, panel, bar, barResizer; };

    OldResult oldLayout (juce::Rectangle<int> bounds, int windowH, const OldState& s, const Metrics& m)
    {
        OldResult r;
        r.toolbar   = bounds.removeFromTop (m.toolbar);
        r.transport = bounds.removeFromBottom (m.transport);
        auto left = bounds.removeFromLeft ((s.inspectorFolded ? 0 : 260) + 14);
        r.inspector = left.removeFromLeft (s.inspectorFolded ? 0 : 260);
        r.inspectorStrip = left;
        auto right = bounds.removeFromRight ((s.browserFolded ? 0 : 270) + 14);
        // As it was: the arrow at the window's edge.
        r.browserStrip = right.removeFromRight (14);
        r.browser = right;

        auto centre = bounds;
        const int wanted = s.mixerHeight > 0 ? s.mixerHeight : juce::roundToInt ((float) windowH * (320.0f / 858.0f));
        int bottomH = juce::jlimit (100, juce::jmax (140, windowH - 400), wanted);
        int barH = 0;
        if (s.inserts)
        {
            const int room = centre.getHeight() - 28 - 160;
            barH = juce::jlimit (m.insertsMin, juce::jmax (m.insertsMin, room - 4 - (s.panelFolded ? 0 : 104)), s.insertBarHeight);
            if (! s.panelFolded)
                bottomH = juce::jlimit (100, juce::jmax (100, room - barH - 8), bottomH);
            auto area = centre.removeFromBottom (barH + 8);
            r.barResizer = area.removeFromTop (8);
            r.bar = area;
        }
        auto bottom = centre.removeFromBottom ((s.panelFolded ? 0 : bottomH + 8) + 28);
        r.tabs = bottom.removeFromTop (28);
        if (! s.panelFolded) { r.resizer = bottom.removeFromTop (8); r.panel = bottom; }
        r.timeline = centre;
        return r;
    }

    Layout layoutFor (const OldState& s)
    {
        Layout l;
        l.setFolded (Panel::inspector, s.inspectorFolded);
        l.setFolded (Panel::browser, s.browserFolded);
        l.setActive (s.pianoRoll ? Panel::pianoRoll : Panel::mixer);
        l.setFolded (Panel::mixer, s.panelFolded);
        l.setSize (Panel::mixer, s.mixerHeight);
        l.setHidden (Panel::inserts, ! s.inserts);
        l.setSize (Panel::inserts, s.insertBarHeight);
        return l;
    }

    const Geometry::Divider* dividerNextTo (const Geometry& g, juce::Rectangle<int> bounds)
    {
        for (auto& d : g.dividers) if (d.bounds == bounds) return &d;
        return nullptr;
    }
}

struct LayoutTests : public juce::UnitTest
{
    LayoutTests() : juce::UnitTest ("Workspace layout", "Aerion") {}

    using Side = Layout::Side;

    /** Everything lies inside the window and nothing overlaps. */
    bool isTidy (const Layout& l, juce::Rectangle<int> window, const Metrics& m)
    {
        const auto g = l.compute (window, m);
        std::vector<juce::Rectangle<int>> all;
        for (auto& p : g.panels)    all.push_back (p.bounds);
        for (auto& t : g.tabStrips) all.push_back (t.bounds);
        for (auto& d : g.dividers)  all.push_back (d.bounds);
        int area = 0;
        for (size_t i = 0; i < all.size(); ++i)
        {
            if (! window.contains (all[i]) || all[i].isEmpty()) return false;
            area += all[i].getWidth() * all[i].getHeight();
            for (size_t j = i + 1; j < all.size(); ++j)
                if (all[i].intersects (all[j])) return false;
        }
        return area == window.getWidth() * window.getHeight() && g.find (Panel::timeline).has_value();
    }

    static juce::String text (const Layout& l)   { return l.toTree().toXmlString(); }

    void runTest() override
    {
        const Metrics base { 860, 42, 60, 122 };

        beginTest ("Aerion's own layout matches v0.5.6");
        {
            int compared = 0, wrong = 0;
            for (int w : { 900, 1024, 1400, 1920, 3840 })
                for (int h : { 600, 720, 860, 1080, 1440, 2160 })
                    for (int flags = 0; flags < 32; ++flags)
                        for (int mixer : { 0, 100, 240, 480, 2000 })
                            for (int bar : { 122, 200, 500, 3000 })
                            {
                                OldState s { (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, (flags & 8) != 0, (flags & 16) != 0, mixer, bar };
                                if (! s.inserts && bar != 122) continue;
                                auto m = base;
                                m.windowHeight = h;
                                const juce::Rectangle<int> area (0, 28, w, h - 28);   // under the menu bar
                                const auto old = oldLayout (area, h, s, m);
                                const auto g = layoutFor (s).compute (area, m);

                                // Two known differences: the browser's arrow is on its inner edge, as the
                                // inspector's is, and a folded panel leaves an over-tall insert bar 4 px more.
                                const bool atLimit = s.panelFolded && s.inserts && old.bar.getHeight() < bar;
                                auto same = [&] (std::optional<juce::Rectangle<int>> is, juce::Rectangle<int> was)
                                {
                                    return was.isEmpty() ? ! is.has_value() : is == was;
                                };
                                bool ok = same (g.find (Panel::toolbar), old.toolbar) && same (g.find (Panel::transport), old.transport)
                                       && same (g.find (Panel::inspector), old.inspector)
                                       && dividerNextTo (g, old.inspectorStrip) != nullptr
                                       && same (g.find (Panel::browser), old.browser.translated (old.browser.isEmpty() ? 0 : 14, 0))
                                       && g.tabStrips.size() == 1;
                                if (! atLimit)
                                    ok = ok && same (g.find (Panel::timeline), old.timeline) && g.tabStrips[0].bounds == old.tabs
                                            && same (g.find (s.pianoRoll ? Panel::pianoRoll : Panel::mixer), old.panel)
                                            && same (g.find (Panel::inserts), old.bar)
                                            && (old.resizer.isEmpty() || dividerNextTo (g, old.resizer) != nullptr)
                                            && (old.barResizer.isEmpty() || dividerNextTo (g, old.barResizer) != nullptr);
                                ++compared;
                                if (! ok && ++wrong <= 3)
                                    logMessage ("differs at " + juce::String (w) + "x" + juce::String (h) + ", state " + juce::String (flags)
                                                + ", mixer " + juce::String (mixer) + ", bar " + juce::String (bar));
                            }
            logMessage (juce::String (compared) + " layouts compared");
            expectEquals (wrong, 0);
        }

        beginTest ("Tabs, folding and windows");
        {
            Layout l;
            expect (l.isShown (Panel::mixer) && ! l.isShown (Panel::pianoRoll) && ! l.isShown (Panel::inserts));
            l.clickTab (Panel::pianoRoll);
            expect (l.isShown (Panel::pianoRoll) && ! l.isShown (Panel::mixer));
            l.clickTab (Panel::pianoRoll);   // again: folds it away, the tabs stay
            expect (l.isFolded (Panel::mixer) && ! l.isShown (Panel::pianoRoll));
            expectEquals ((int) l.compute ({ 0, 0, 1400, 832 }, base).tabStrips.size(), 1);
            l.clickTab (Panel::mixer);
            expect (l.isShown (Panel::mixer));

            l.setFloating (Panel::mixer, true);
            expect (! l.isShown (Panel::mixer));
            const auto g = l.compute ({ 0, 0, 1400, 832 }, base);
            expectEquals ((int) g.tabStrips[0].tabs.size(), 2);   // its tab stays, to bring it forward
            l.setFloating (Panel::mixer, false);
            expect (l.isShown (Panel::mixer));

            // Showing and hiding from the menu: folds an area of its own, hides one tab of several.
            l.toggle (Panel::inspector);
            expect (l.isFolded (Panel::inspector) && ! l.isShown (Panel::inspector));
            l.toggle (Panel::inspector);
            expect (l.isShown (Panel::inspector));
            expect (l.move (Panel::browser, Panel::mixer, Side::tab));
            l.toggle (Panel::browser);
            expect (! l.isShown (Panel::browser) && l.isShown (Panel::mixer));
            l.toggle (Panel::browser);
            expect (l.isShown (Panel::browser) && ! l.isShown (Panel::mixer));

            l.setHidden (Panel::timeline, true);
            l.setFolded (Panel::timeline, true);
            l.setFloating (Panel::timeline, true);
            expect (l.isShown (Panel::timeline));
        }

        beginTest ("Dividers");
        {
            Layout l;
            l.setHidden (Panel::inserts, false);
            const juce::Rectangle<int> window (0, 28, 1400, 1052);
            auto m = base;
            m.windowHeight = 1080;
            const auto before = l.compute (window, m);
            const auto mixer = *before.find (Panel::mixer), bar = *before.find (Panel::inserts), timeline = *before.find (Panel::timeline);

            // Above the insert bar: the bar grows by what the Mixer loses.
            for (auto& d : before.dividers) if (d.bounds.getBottom() == bar.getY()) l.drag (d, -50, m);
            auto after = l.compute (window, m);
            expectEquals (after.find (Panel::inserts)->getHeight(), bar.getHeight() + 50);
            expectEquals (after.find (Panel::mixer)->getHeight(), mixer.getHeight() - 50);
            expect (after.find (Panel::timeline) == timeline);

            // Above the Mixer: the Timeline gives way.
            for (auto& d : after.dividers) if (d.bounds.getBottom() == after.find (Panel::mixer)->getY()) { l.drag (d, -30, m); break; }
            after = l.compute (window, m);
            expectEquals (after.find (Panel::mixer)->getHeight(), mixer.getHeight() - 20);
            expectEquals (after.find (Panel::timeline)->getHeight(), timeline.getHeight() - 30);

            // Beside the inspector.
            for (auto& d : after.dividers) if (d.bounds.getX() == 260) l.drag (d, 40, m);
            expectEquals (l.compute (window, m).find (Panel::inspector)->getWidth(), 300);
            for (auto& d : after.dividers) if (d.bounds.getX() == 260) l.toggleFold (d.node);
            expect (l.isFolded (Panel::inspector));
        }

        beginTest ("The Mixer brings a chosen track's strip to the middle");
        {
            AudioEngineManager engine; engine.createNewProject();
            while (engine.getMixerTracks().size() < 30) engine.addAudioTrack();
            ProjectData data; data.syncWithEngine (engine.getEdit());
            const auto tracks = engine.getMixerTracks();
            Mixer mixer (engine, data);
            mixer.setBounds (0, 0, 1000, 320);
            mixer.centreTrack (tracks[15]);
            expectEquals (mixer.getScrollX(), 0, "nothing moves while it is not shown");
            mixer.addToDesktop (0); mixer.setVisible (true);
            const int step = Mixer::kStripW + Mixer::kStripGap;
            const int middle = (1000 - 2 * Mixer::kMargin - Mixer::kStripW - Mixer::kMasterGap) / 2;   // of the strips' place
            auto placeOf = [&] (int i) { return i * step + Mixer::kStripW / 2 - mixer.getScrollX(); };
            expect (std::abs (placeOf (15) - middle) <= 1, "opened: " + juce::String (placeOf (15)) + " of " + juce::String (middle));
            mixer.centreTrack (tracks[8]);  expect (std::abs (placeOf (8) - middle) <= 1, "to the left");
            mixer.centreTrack (tracks[22]); expect (std::abs (placeOf (22) - middle) <= 1, "to the right");
            mixer.centreTrack (tracks[0]);  expectEquals (mixer.getScrollX(), 0, "the first strip stays at the edge");
            mixer.centreTrack (tracks[29]); const int end = mixer.getScrollX(); expect (end > 0 && placeOf (29) < 2 * middle, "the last one can be seen");
            mixer.centreTrack (nullptr);    expectEquals (mixer.getScrollX(), end, "no track, no move");
            mixer.removeFromDesktop();
        }

        beginTest ("Moving panels");
        {
            const juce::Rectangle<int> window (0, 0, 1920, 1052);
            auto m = base;
            m.windowHeight = 1080;

            Layout l;
            expect (l.move (Panel::browser, Panel::mixer, Side::tab));
            expect (l.isActive (Panel::browser) && isTidy (l, window, m));
            expect (l.move (Panel::mixer, Panel::inspector, Side::below));
            auto g = l.compute (window, m);
            expect (g.find (Panel::mixer)->getY() > g.find (Panel::inspector)->getY() && g.find (Panel::mixer)->getX() == g.find (Panel::inspector)->getX());
            expect (isTidy (l, window, m));
            expect (l.moveToEdge (Panel::pianoRoll, Side::right) && isTidy (l, window, m));
            expectEquals (l.compute (window, m).find (Panel::pianoRoll)->getRight(), window.getRight());

            expect (l.moveToEdge (Panel::transport, Side::above) && isTidy (l, window, m));
            expectEquals (l.compute (window, m).find (Panel::transport)->getY(), 0);

            // Not allowed, and nothing changes.
            const auto was = text (l);
            expect (! l.move (Panel::mixer, Panel::timeline, Side::tab));
            expect (! l.move (Panel::timeline, Panel::mixer, Side::left));
            expect (! l.move (Panel::mixer, Panel::mixer, Side::left));
            expect (! l.move (Panel::transport, Panel::mixer, Side::below));
            expect (! l.moveToEdge (Panel::toolbar, Side::left));
            expectEquals (text (l), was);
        }

        beginTest ("The insert bar out of the Mixer's tabs, below it");
        {
            const juce::Rectangle<int> window (0, 0, 1920, 1052);
            auto m = base;
            m.windowHeight = 1080;

            Layout l;
            l.setSize (Panel::mixer, 606);
            expect (l.move (Panel::inserts, Panel::mixer, Side::tab));
            expect (l.isShown (Panel::inserts) && ! l.isShown (Panel::mixer));
            auto above = l;
            expect (above.move (Panel::inserts, Panel::timeline, Side::below));
            expect (above.isShown (Panel::inserts) && above.isShown (Panel::mixer));

            // Dragged onto the bottom edge of its own panel.
            const auto own = *l.compute (window, m).find (Panel::inserts);
            const auto drop = l.findDrop (Panel::inserts, { own.getCentreX(), own.getBottom() - 30 }, window, m);
            expect (drop && drop->describe (Panel::inserts) == "Inserts: below Mixer");
            if (drop) expect (l.apply (Panel::inserts, *drop));
            expect (l.isStacked (Panel::inserts) && isTidy (l, window, m));
            const auto g = l.compute (window, m);
            expect (g.find (Panel::mixer) && g.find (Panel::inserts) && ! g.find (Panel::pianoRoll));
            if (g.find (Panel::mixer) && g.find (Panel::inserts))
                expect (g.find (Panel::inserts)->getY() >= g.find (Panel::mixer)->getBottom() && g.find (Panel::inserts)->getHeight() >= m.insertsMin);
        }

        beginTest ("Dropping a dragged panel");
        {
            const juce::Rectangle<int> window (0, 28, 1400, 832);
            Layout l;
            const auto g = l.compute (window, base);
            const auto timeline = *g.find (Panel::timeline), mixer = *g.find (Panel::mixer), inspector = *g.find (Panel::inspector);

            auto drop = l.findDrop (Panel::browser, mixer.getCentre(), window, base);
            expect (drop && drop->target == Panel::mixer && drop->side == Side::tab);
            expectEquals (drop->describe (Panel::browser), juce::String ("Browser: tab with Mixer"));
            drop = l.findDrop (Panel::browser, g.tabStrips[0].bounds.getCentre(), window, base);
            expect (drop && drop->side == Side::tab);

            // The preview is where it then really is.
            drop = l.findDrop (Panel::browser, { inspector.getCentreX(), inspector.getBottom() - 30 }, window, base);
            expect (drop && drop->target == Panel::inspector && drop->side == Side::below);
            auto after = l;
            expect (after.apply (Panel::browser, *drop) && after.compute (window, base).find (Panel::browser) == drop->preview);

            // The Timeline takes no tabs: its middle goes to the nearest side.
            drop = l.findDrop (Panel::inspector, timeline.getCentre().translated (40, 0), window, base);
            expect (! drop || drop->side != Side::tab);

            // Edges of the window, inside the bars.
            drop = l.findDrop (Panel::mixer, { 5, 400 }, window, base);
            expect (drop && ! drop->target && drop->side == Side::left);
            expectEquals (drop->preview.getX(), 0);
            drop = l.findDrop (Panel::browser, { 700, window.getBottom() - 70 }, window, base);
            expect (drop && drop->side == Side::below);

            // Bars go to the top or the bottom.
            drop = l.findDrop (Panel::transport, { 700, 100 }, window, base);
            expect (drop && drop->side == Side::above && drop->preview.getY() == window.getY());

            // Nowhere to go: onto itself, or outside the window.
            expect (! l.findDrop (Panel::inspector, inspector.getCentre(), window, base));
            expect (! l.findDrop (Panel::inspector, { -20, 300 }, window, base));
            expect (! l.findDrop (Panel::timeline, mixer.getCentre(), window, base));
            // Out of its own tabs is fine, onto them is not.
            expect (! l.findDrop (Panel::pianoRoll, mixer.getCentre(), window, base));
            drop = l.findDrop (Panel::mixer, { mixer.getX() + 30, mixer.getCentreY() }, window, base);
            expect (drop && drop->target == Panel::pianoRoll && drop->side == Side::left);

            // At any place, in any window, a drop that is offered works.
            auto random = getRandom();
            int bad = 0, offered = 0;
            for (int run = 0; run < 300; ++run)
            {
                Layout moved;
                const juce::Rectangle<int> w (0, 28, random.nextInt ({ 1000, 3000 }), random.nextInt ({ 600, 1600 }));
                auto m = base;
                m.windowHeight = w.getBottom();
                for (int step = 0; step < 12; ++step)
                {
                    const auto p = getAllPanels()[(size_t) random.nextInt ((int) getAllPanels().size())];
                    const auto d = moved.findDrop (p, { random.nextInt (w.getWidth()), w.getY() + random.nextInt (w.getHeight()) }, w, m);
                    if (! d) continue;
                    ++offered;
                    if (! moved.apply (p, *d) || moved.compute (w, m).find (p) != d->preview || ! isTidy (moved, w, m)) ++bad;
                }
            }
            expect (offered > 500, juce::String (offered));
            expectEquals (bad, 0);
        }

        beginTest ("Panels in their own windows leave no empty strip beside others");
        {
            const juce::Rectangle<int> window (0, 0, 1400, 832);
            Layout l;
            l.setFloating (Panel::browser, true);
            const auto g = l.compute (window, base);
            expect (! g.find (Panel::browser).has_value() && isTidy (l, window, base));
            expectEquals (g.find (Panel::timeline)->getRight(), window.getRight());
            expect (l.move (Panel::browser, Panel::mixer, Side::tab));
            l.setFloating (Panel::browser, true);   // its tab stays
            expectEquals ((int) l.compute (window, base).tabStrips[0].tabs.size(), 3);

            expect (Layout().isStacked (Panel::inserts) && ! Layout().isStacked (Panel::mixer) && ! Layout().isStacked (Panel::browser));
        }

        beginTest ("Dragging tabs and grips with the mouse");
        {
            juce::Component window;
            window.setSize (1400, 860);
            const auto area = window.getLocalBounds().withTrimmedTop (28);
            std::map<Panel, std::unique_ptr<juce::Component>> panels;
            for (auto p : getAllPanels()) window.addAndMakeVisible (*(panels[p] = std::make_unique<juce::Component>()));

            Host host (window);
            host.getComponent = [&] (Panel p) { return panels[p].get(); };
            std::optional<Panel> dropped, floated, menu, clicked;
            host.onChange         = [&] { host.apply (area, base); };
            host.onDropped        = [&] (Panel p, const Layout& l) { dropped = p; host.layout = l; host.apply (area, base); };
            host.onDroppedOutside = [&] (Panel p, juce::Point<int>) { floated = p; };
            host.canFloat         = [] (Panel p) { return ! isBar (p); };
            host.onMenu           = [&] (Panel p, juce::Component&) { menu = p; };
            host.onTabClicked     = [&] (Panel p) { clicked = p; };
            host.apply (area, base);

            auto mouse = [&] (juce::Component& c, juce::Point<int> from, juce::Point<int> to, juce::ModifierKeys mods)
            {
                const auto now = juce::Time::getCurrentTime();
                auto event = [&] (juce::Point<int> at, bool moved)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), c.getLocalPoint (&window, at).toFloat(), mods,
                                             0, 0, 0, 0, 0, &c, &c, now, c.getLocalPoint (&window, from).toFloat(), now, 1, moved);
                };
                c.mouseDown (event (from, false));
                if (to != from) { c.mouseDrag (event ((from + to) / 2, true)); c.mouseDrag (event (to, true)); }
                c.mouseUp (event (to, to != from));
            };
            auto find = [&] (const juce::String& name) -> juce::Component*
            {
                for (auto* c : window.getChildren())
                    if (c->isVisible() && (c->getTitle() == name || (dynamic_cast<juce::TextButton*> (c) != nullptr && dynamic_cast<juce::TextButton*> (c)->getButtonText() == name)))
                        return c;
                return nullptr;
            };
            auto drag = [&] (const juce::String& name, juce::Point<int> to, bool right = false)
            {
                dropped = floated = menu = clicked = {};
                auto* c = find (name);
                expect (c != nullptr, name);
                if (c != nullptr) mouse (*c, c->getBounds().getCentre(), to, right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier);
            };

            // The Browser into the Mixer's tabs, by its grip.
            drag ("Move Browser", panels[Panel::mixer]->getBounds().getCentre());
            expect (dropped == Panel::browser && panels[Panel::browser]->isVisible() && ! panels[Panel::mixer]->isVisible());
            expect (find ("Move Browser") == nullptr && find ("BROWSER") != nullptr);

            // ... and out again by its tab, below the Inspector.
            const auto inspector = panels[Panel::inspector]->getBounds();
            drag ("BROWSER", { inspector.getCentreX(), inspector.getBottom() - 30 });
            expect (dropped == Panel::browser && panels[Panel::browser]->getX() == inspector.getX()
                    && panels[Panel::browser]->getY() > panels[Panel::inspector]->getY());

            // The transport to the top.
            drag ("Move Transport", { 700, 200 });
            expect (dropped == Panel::transport && panels[Panel::transport]->getY() == area.getY());

            // Outside the window: a window of its own, except for bars.
            drag ("MIXER", { 700, 1200 });
            expect (floated == Panel::mixer && ! dropped);
            drag ("Move Toolbar", { 700, 1200 });
            expect (! floated && ! dropped);

            // A click is no drag, a right-click is the menu, and nowhere is nowhere.
            const auto was = text (host.layout);
            drag ("Move Inspector", find ("Move Inspector")->getBounds().getCentre());
            expect (! dropped);
            drag ("MIXER", find ("MIXER")->getBounds().getCentre(), true);
            expect (menu == Panel::mixer && ! clicked && ! dropped);
            drag ("Move Inspector", panels[Panel::inspector]->getBounds().getCentre());
            expect (! dropped && text (host.layout) == was);
        }

        beginTest ("Windows whose monitor is gone come back");
        {
            using Aerion::WindowPlace::reachable;
            const std::vector<juce::Rectangle<int>> one { { 0, 0, 1920, 1040 } }, two { { 0, 0, 1920, 1040 }, { 1920, 0, 2560, 1400 } };
            const juce::Rectangle<int> onSecond (2400, 200, 1100, 520);
            expect (reachable (onSecond, two) == onSecond);
            expect (one[0].contains (reachable (onSecond, one)));
            expect (one[0].contains (reachable ({ 1900, 1000, 3000, 2000 }, one)));   // larger than the screen
            const juce::Rectangle<int> halfOut (1500, 300, 800, 500), titleAbove (300, -200, 800, 500);
            expect (reachable (halfOut, one) == halfOut);
            expect (one[0].contains (reachable (titleAbove, one)));   // its title bar cannot be reached
            expect (reachable (onSecond, {}) == onSecond);
        }

        beginTest ("Any series of changes leaves a layout that works and can be saved");
        {
            auto random = getRandom();
            const auto& all = getAllPanels();
            int bad = 0;
            for (int run = 0; run < 2000; ++run)
            {
                Layout l;
                for (int step = 0; step < 25; ++step)
                {
                    const auto a = all[(size_t) random.nextInt ((int) all.size())], b = all[(size_t) random.nextInt ((int) all.size())];
                    const auto side = (Side) random.nextInt (5);
                    switch (random.nextInt (8))
                    {
                        case 0: l.setHidden (a, random.nextBool()); break;
                        case 1: l.setFloating (a, random.nextBool()); break;
                        case 2: l.setFolded (a, random.nextBool()); break;
                        case 3: l.clickTab (a == Panel::timeline || isBar (a) ? Panel::mixer : a); break;
                        case 4: l.moveToEdge (a, side); break;
                        default: l.move (a, b, side); break;
                    }
                    auto m = base;
                    m.windowHeight = 4000;
                    if (! isTidy (l, { 0, 0, 6000, 3972 }, m)) { if (++bad <= 2) logMessage (text (l)); break; }
                    const auto copy = Layout::fromTree (juce::ValueTree::fromXml (text (l)));
                    if (! copy || text (*copy) != text (l)) { ++bad; break; }
                }
            }
            expectEquals (bad, 0);
        }

        beginTest ("Layouts that cannot be used are refused");
        {
            auto parse = [] (const char* xml) { return Layout::fromTree (juce::ValueTree::fromXml (juce::String (xml))); };
            expect (! Layout::fromTree ({}));
            expect (! parse ("<LAYOUT version='2'><COLUMN><AREA><PANEL id='timeline'/></AREA></COLUMN></LAYOUT>"));
            expect (! parse ("<LAYOUT version='1'/>"));
            expect (! parse ("<LAYOUT version='1'><COLUMN><AREA><PANEL id='mixer'/></AREA></COLUMN></LAYOUT>"));   // no Timeline
            expect (! parse ("<LAYOUT version='1'><COLUMN><AREA><PANEL id='timeline' hidden='1'/></AREA></COLUMN></LAYOUT>"));
            expect (! parse ("<LAYOUT version='1'><COLUMN><AREA><PANEL id='timeline'/></AREA><AREA><PANEL id='mixer'/></AREA><AREA><PANEL id='mixer'/></AREA></COLUMN></LAYOUT>"));
            expect (! parse ("<LAYOUT version='1'><COLUMN><AREA><PANEL id='timeline'/></AREA><WHAT/></COLUMN></LAYOUT>"));

            // Panels it does not know are left out; ones it does not mention are added, hidden.
            auto l = parse ("<LAYOUT version='1'><COLUMN><AREA><PANEL id='timeline'/></AREA><AREA><PANEL id='fromTheFuture'/><PANEL id='mixer'/></AREA></COLUMN></LAYOUT>");
            expect (l.has_value() && l->isShown (Panel::mixer) && l->getState (Panel::browser).hidden);
        }

        beginTest ("Workspaces saved by v0.5.6");
        {
            const auto l = Layout::fromLegacy ({ true, false, true, true, 480, true });
            expect (l.isFolded (Panel::inspector) && ! l.isFolded (Panel::browser));
            expect (l.getState (Panel::mixer).floating && l.isActive (Panel::pianoRoll) && l.isShown (Panel::inserts));
            expectEquals (l.getSize (Panel::mixer), 480);
            expectEquals (text (Layout::fromLegacy ({ false, false, false, false, 0, false })), text (Layout()));
        }
    }
};

static LayoutTests layoutTests;
