#include <JuceHeader.h>
#include "../Workspace/LayoutModel.h"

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
