#include "LayoutModel.h"

namespace Aerion::Workspace
{
    namespace
    {
        struct Info { Panel panel; const char* id; const char* name; };
        constexpr Info infos[] = {
            { Panel::toolbar,   "toolbar",   "Toolbar" },   { Panel::transport, "transport", "Transport" },
            { Panel::timeline,  "timeline",  "Timeline" },  { Panel::inspector, "inspector", "Inspector" },
            { Panel::browser,   "browser",   "Browser" },   { Panel::mixer,     "mixer",     "Mixer" },
            { Panel::pianoRoll, "pianoRoll", "Piano Roll" },{ Panel::inserts,   "inserts",   "Inserts" } };

        const Info& infoOf (Panel p)
        {
            for (auto& i : infos) if (i.panel == p) return i;
            jassertfalse;
            return infos[0];
        }

        Node area (std::vector<PanelState> panels, int size = 0)
        {
            Node n;
            n.panels = std::move (panels);
            n.size = size;
            return n;
        }

        Node split (Node::Type type, std::vector<Node> children, int size = 0)
        {
            Node n;
            n.type = type;
            n.children = std::move (children);
            n.size = size;
            return n;
        }

        bool isBarArea (const Node& n)   { return n.isArea() && ! n.panels.empty() && isBar (n.panels.front().panel); }

        bool anyVisible (const Node& n)
        {
            if (n.isArea())
                return std::any_of (n.panels.begin(), n.panels.end(), [] (auto& p) { return ! p.hidden; });
            return std::any_of (n.children.begin(), n.children.end(), anyVisible);
        }

        /** Panels in windows of their own leave a tab to bring them back, but beside
            other panels, where only an arrow would be left, they leave nothing. */
        bool takesRoom (const Node& n, bool inRow)
        {
            if (n.isArea())
                return std::any_of (n.panels.begin(), n.panels.end(), [inRow] (auto& p) { return ! p.hidden && ! (inRow && p.floating); });
            return std::any_of (n.children.begin(), n.children.end(),
                                [&n] (auto& c) { return takesRoom (c, n.type == Node::Type::row); });
        }

        const PanelState* activePanel (const Node& n)
        {
            if (juce::isPositiveAndBelow (n.active, (int) n.panels.size()) && ! n.panels[(size_t) n.active].hidden)
                return &n.panels[(size_t) n.active];
            for (auto& p : n.panels)
                if (! p.hidden) return &p;
            return nullptr;
        }

        /** Something of it can be seen, apart from its tabs. */
        bool hasContent (const Node& n)
        {
            if (n.collapsed) return false;
            if (! n.isArea()) return std::any_of (n.children.begin(), n.children.end(),
                                                  [] (auto& c) { return hasContent (c); });
            auto* p = activePanel (n);
            return p != nullptr && ! p->floating;
        }

        /** The Mixer and the Piano Roll always have a tab, and so do panels that share an area. */
        bool hasTabs (const Node& n)
        {
            if (! n.isArea() || isBarArea (n)) return false;
            int visible = 0;
            for (auto& p : n.panels)
            {
                if (p.hidden) continue;
                ++visible;
                if (p.panel == Panel::mixer || p.panel == Panel::pianoRoll) return true;
            }
            return visible > 1 || (visible == 1 && activePanel (n)->floating);
        }

        bool isInserts (const Node& n)   { return n.isArea() && n.panels.size() == 1 && n.panels.front().panel == Panel::inserts; }

        int countNodes (const Node& n)
        {
            int count = 1;
            for (auto& c : n.children) count += countNodes (c);
            return count;
        }

        struct Computer
        {
            const Metrics& metrics;
            Geometry& out;

            void place (const Node& n, int index, juce::Rectangle<int> r, bool tabsDone = false)
            {
                if (n.isArea()) placeArea (n, index, r, tabsDone);
                else            placeSplit (n, index, r);
            }

            void addTabs (const Node& n, int index, juce::Rectangle<int> r)
            {
                Geometry::TabStrip strip { index, r, {}, activePanel (n)->panel };
                for (auto& p : n.panels)
                    if (! p.hidden) strip.tabs.push_back (p.panel);
                out.tabStrips.push_back (std::move (strip));
            }

            void placeArea (const Node& n, int index, juce::Rectangle<int> r, bool tabsDone)
            {
                auto* p = activePanel (n);
                if (p == nullptr) return;
                if (! tabsDone && hasTabs (n))
                    addTabs (n, index, r.removeFromTop (Layout::kTabH));
                if (! p->floating)
                    out.panels.push_back ({ p->panel, r });
            }

            struct Item { const Node* node; int index; int size = 0, chrome = 0; bool content = false, tabs = false, bar = false; };

            /** The children that take up room, and which of them stretches (-1: none). */
            std::vector<Item> itemsOf (const Node& n, int index, int& flex) const
            {
                const bool row = n.type == Node::Type::row;
                std::vector<Item> items;
                int next = index + 1;
                flex = -1;
                for (auto& c : n.children)
                {
                    if (takesRoom (c, row))
                    {
                        if (c.contains (Panel::timeline)) flex = (int) items.size();
                        Item it { &c, next };
                        it.bar     = isBarArea (c);
                        it.content = hasContent (c);
                        if (! it.bar)
                        {
                            // Above and below, a folded panel leaves its tabs; beside, its arrow.
                            it.tabs   = ! row && (hasTabs (c) || (c.isArea() && c.collapsed));
                            it.chrome = row ? (int) Layout::kFoldStripW
                                            : (it.tabs ? (int) Layout::kTabH : 0)
                                                + (it.content || ! c.isArea() ? (int) Layout::kDividerH : 0);
                        }
                        items.push_back (it);
                    }
                    next += countNodes (c);
                }
                for (int i = 0; i < (int) items.size() && flex < 0; ++i)   // no Timeline here: the first panel that can stretch does
                    if (items[(size_t) i].content && ! items[(size_t) i].bar) flex = i;
                return items;
            }

            int barHeight (const Node& n) const   { return n.panels.front().panel == Panel::toolbar ? metrics.toolbar : metrics.transport; }

            /** The least width or height that shows everything in it, without an area's own tabs. */
            int least (const Node& n, bool width) const
            {
                if (isBarArea (n)) return width ? 0 : barHeight (n);
                if (n.isArea())
                {
                    if (! hasContent (n)) return width ? (int) Layout::kMinPanelW : 0;
                    switch (activePanel (n)->panel)
                    {
                        // The inspector and the browser are drawn for at least their default width.
                        case Panel::inspector: return width ? 260 : (int) Layout::kMinPanelH;
                        case Panel::browser:   return width ? 270 : (int) Layout::kMinPanelH;
                        case Panel::timeline:  return width ? (int) Layout::kMinTimelineW : (int) Layout::kMinTimelineH;
                        case Panel::inserts:   return width ? (int) Layout::kMinPanelW : metrics.insertsMin;
                        default:               return width ? (int) Layout::kMinPanelW : (int) Layout::kMinPanelH;
                    }
                }

                int flex = -1, total = 0;
                const auto items = itemsOf (n, 0, flex);
                const bool along = (n.type == Node::Type::row) == width;
                for (int i = 0; i < (int) items.size(); ++i)
                {
                    auto& it = items[(size_t) i];
                    const int inside = it.content || i == flex || ! along ? least (*it.node, width) : 0;
                    // One that stretches, or sits in a row, has its tabs inside.
                    const int tabs = ! width && (i == flex || ! along) && hasTabs (*it.node) ? (int) Layout::kTabH : 0;
                    if (along) total += inside + tabs + (i == flex ? 0 : it.chrome);
                    else       total = juce::jmax (total, inside + tabs);
                }
                return total;
            }

            int wantedSize (const Node& n, bool row) const
            {
                if (isBarArea (n)) return barHeight (n);
                if (row)
                    return juce::jmax (least (n, true), n.size > 0 ? n.size : n.contains (Panel::inspector) ? 260 : n.contains (Panel::browser) ? 270 : 420);
                if (isInserts (n)) return juce::jmax (metrics.insertsMin, n.size);
                const int wanted = n.size > 0 ? n.size : juce::roundToInt ((float) metrics.windowHeight * Layout::kDefaultShare);
                return juce::jmax (least (n, false), juce::jmin (juce::jmax (140, metrics.windowHeight - 400), wanted));
            }

            void placeSplit (const Node& n, int index, juce::Rectangle<int> r)
            {
                const bool row = n.type == Node::Type::row;
                int flex = -1;
                auto items = itemsOf (n, index, flex);
                if (items.empty()) return;

                int used = 0;
                for (int i = 0; i < (int) items.size(); ++i)
                {
                    auto& it = items[(size_t) i];
                    if (i == flex) continue;
                    it.size = it.content ? wantedSize (*it.node, row) : 0;
                    used += it.size + it.chrome;
                }

                // Too little room: the panels give way before the Timeline does, and the insert bar last.
                const int total = row ? r.getWidth() : r.getHeight();
                const int stretching = flex < 0 ? 0 : least (*items[(size_t) flex].node, row)
                                                        + (! row && hasTabs (*items[(size_t) flex].node) ? (int) Layout::kTabH : 0);
                int excess = used + stretching - total;
                for (int pass = 0; pass < 2; ++pass)
                    for (int i = (int) items.size(); --i >= 0 && excess > 0;)
                    {
                        auto& it = items[(size_t) i];
                        if (i == flex || it.bar || ! it.content || isInserts (*it.node) != (pass == 1)) continue;
                        const int give = juce::jmin (excess, juce::jmax (0, it.size - least (*it.node, row)));
                        it.size -= give;
                        excess  -= give;
                    }

                auto placeItem = [&] (int i, bool before)
                {
                    auto& it = items[(size_t) i];
                    const int length = it.size + it.chrome;
                    auto b = row ? (before ? r.removeFromLeft (length) : r.removeFromRight (length))
                                 : (before ? r.removeFromTop (length)  : r.removeFromBottom (length));
                    if (it.bar) { place (*it.node, it.index, b); return; }

                    if (it.tabs && ! before)
                        addTabs (*it.node, it.index, b.removeFromTop (Layout::kTabH));

                    if (row || it.content || ! it.node->isArea())
                    {
                        Geometry::Divider d;
                        d.node = it.index;
                        d.besideRow = row;
                        d.growsForwards = before;
                        d.collapsed = ! it.content;
                        d.size = it.size;
                        const int width = row ? (int) Layout::kFoldStripW : (int) Layout::kDividerH;
                        d.bounds = row ? (before ? b.removeFromRight (width)  : b.removeFromLeft (width))
                                       : (before ? b.removeFromBottom (width) : b.removeFromTop (width));
                        const int toFlex = before ? i + 1 : i - 1;
                        if (toFlex != flex && juce::isPositiveAndBelow (toFlex, (int) items.size()))
                            if (auto& other = items[(size_t) toFlex]; other.content && ! other.bar)
                            {
                                d.neighbour = other.index;
                                d.neighbourSize = other.size;
                            }
                        out.dividers.push_back (d);
                    }

                    if (it.tabs && before)
                        addTabs (*it.node, it.index, b.removeFromTop (Layout::kTabH));
                    if (it.content)
                        place (*it.node, it.index, b, it.tabs);
                };

                const int last = flex < 0 ? (int) items.size() : flex;
                for (int i = 0; i < last; ++i)                         placeItem (i, true);
                for (int i = (int) items.size(); --i > last;)          placeItem (i, false);
                if (flex >= 0) place (*items[(size_t) flex].node, items[(size_t) flex].index, r);
            }
        };
    }

    //==========================================================================
    juce::String getPanelId (Panel p)     { return infoOf (p).id; }
    juce::String getPanelName (Panel p)   { return infoOf (p).name; }
    bool isBar (Panel p)                  { return p == Panel::toolbar || p == Panel::transport; }

    std::optional<Panel> panelFromId (const juce::String& id)
    {
        for (auto& i : infos) if (id == i.id) return i.panel;
        return {};
    }

    const std::vector<Panel>& getAllPanels()
    {
        static const auto all = [] { std::vector<Panel> v; for (auto& i : infos) v.push_back (i.panel); return v; }();
        return all;
    }

    bool Node::contains (Panel p) const
    {
        return std::any_of (panels.begin(), panels.end(), [p] (auto& s) { return s.panel == p; })
            || std::any_of (children.begin(), children.end(), [p] (auto& c) { return c.contains (p); });
    }

    std::optional<juce::Rectangle<int>> Geometry::find (Panel p) const
    {
        for (auto& placed : panels) if (placed.panel == p) return placed.bounds;
        return {};
    }

    //==========================================================================
    Layout::Layout()
    {
        root = split (Node::Type::column, {
            area ({ { Panel::toolbar } }),
            split (Node::Type::row, {
                area ({ { Panel::inspector } }),
                split (Node::Type::column, {
                    area ({ { Panel::timeline } }),
                    area ({ { Panel::mixer }, { Panel::pianoRoll } }),
                    area ({ { Panel::inserts, true } }) }),
                area ({ { Panel::browser } }) }),
            area ({ { Panel::transport } }) });
    }

    Geometry Layout::compute (juce::Rectangle<int> bounds, const Metrics& metrics) const
    {
        Geometry g;
        Computer { metrics, g }.place (root, 0, bounds);
        return g;
    }

    //==========================================================================
    namespace
    {
        template <typename N>
        N* searchArea (N& n, Panel p)
        {
            if (n.isArea()) return n.contains (p) ? &n : nullptr;
            for (auto& c : n.children)
                if (auto* found = searchArea (c, p)) return found;
            return nullptr;
        }
    }

    Node* Layout::findArea (Panel p)               { return searchArea (root, p); }
    const Node* Layout::findArea (Panel p) const   { return searchArea (root, p); }

    Node* Layout::findParent (Node& in, const Node* child)
    {
        for (auto& c : in.children)
        {
            if (&c == child) return &in;
            if (auto* found = findParent (c, child)) return found;
        }
        return nullptr;
    }

    const Node* Layout::findParent (const Node& in, const Node* child) const
    {
        for (auto& c : in.children)
        {
            if (&c == child) return &in;
            if (auto* found = findParent (c, child)) return found;
        }
        return nullptr;
    }

    Node* Layout::nodeAt (int index)
    {
        std::function<Node* (Node&)> visit = [&] (Node& n) -> Node*
        {
            if (index-- == 0) return &n;
            for (auto& c : n.children)
                if (auto* found = visit (c)) return found;
            return nullptr;
        };
        return index < 0 ? nullptr : visit (root);
    }

    const PanelState& Layout::getState (Panel p) const
    {
        for (auto& s : findArea (p)->panels) if (s.panel == p) return s;
        jassertfalse;   // every panel is always somewhere in the tree
        return findArea (p)->panels.front();
    }

    bool Layout::isFolded (Panel p) const   { return findArea (p)->collapsed; }
    int  Layout::getSize (Panel p) const    { return findArea (p)->size; }

    bool Layout::isActive (Panel p) const
    {
        auto* s = activePanel (*findArea (p));
        return s != nullptr && s->panel == p;
    }

    bool Layout::isShown (Panel p) const
    {
        const auto g = compute ({ 0, 0, 4000, 4000 }, { 4000 });
        return g.find (p).has_value();
    }

    bool Layout::isStacked (Panel p) const
    {
        auto* a = findArea (p);
        auto* parent = findParent (root, a);
        return a->panels.size() == 1 && parent != nullptr && parent->type == Node::Type::column;
    }

    void Layout::setHidden (Panel p, bool hidden)
    {
        if (p == Panel::timeline) return;
        for (auto& s : findArea (p)->panels) if (s.panel == p) s.hidden = hidden;
    }

    void Layout::setFloating (Panel p, bool floating)
    {
        if (p == Panel::timeline || isBar (p)) return;
        for (auto& s : findArea (p)->panels) if (s.panel == p) s.floating = floating;
    }

    void Layout::setFolded (Panel p, bool folded)
    {
        if (p != Panel::timeline && ! isBar (p)) findArea (p)->collapsed = folded;
    }

    void Layout::setSize (Panel p, int size)   { findArea (p)->size = juce::jlimit (0, 10000, size); }

    void Layout::setActive (Panel p)
    {
        auto* a = findArea (p);
        for (int i = 0; i < (int) a->panels.size(); ++i)
            if (a->panels[(size_t) i].panel == p) a->active = i;
    }

    void Layout::reveal (Panel p)
    {
        setHidden (p, false);
        setFolded (p, false);
        setActive (p);
    }

    void Layout::toggle (Panel p)
    {
        if (p == Panel::timeline) return;
        if (! isShown (p)) { reveal (p); return; }
        const auto& others = findArea (p)->panels;
        const bool shares = std::any_of (others.begin(), others.end(), [p] (auto& s) { return s.panel != p && ! s.hidden; });
        if (shares || isBar (p)) setHidden (p, true);
        else                     setFolded (p, true);
    }

    void Layout::clickTab (Panel p)
    {
        auto* a = findArea (p);
        a->collapsed = isActive (p) && ! a->collapsed;
        setActive (p);
    }

    void Layout::toggleFold (int node)
    {
        if (auto* n = nodeAt (node); n != nullptr && ! n->contains (Panel::timeline))
            n->collapsed = ! n->collapsed;
    }

    void Layout::drag (const Geometry::Divider& d, int distance, const Metrics& m)
    {
        auto* n = nodeAt (d.node);
        if (n == nullptr || d.collapsed) return;
        Geometry unused;
        const Computer computer { m, unused };
        auto minimum = [&] (const Node& node) { return computer.least (node, d.besideRow); };

        const int change = d.growsForwards ? distance : -distance;
        n->size = juce::jlimit (minimum (*n), 10000, d.size + change);
        if (auto* other = nodeAt (d.neighbour))
            other->size = juce::jlimit (minimum (*other), 10000, d.neighbourSize - change);
    }

    //==========================================================================
    PanelState Layout::take (Panel p)
    {
        auto* a = findArea (p);
        auto it = std::find_if (a->panels.begin(), a->panels.end(), [p] (auto& s) { return s.panel == p; });
        const auto state = *it;
        const int at = (int) (it - a->panels.begin());
        a->panels.erase (it);
        // Without the tab that showed, the first one shows: the Mixer, rather than an empty Piano Roll.
        if (a->active == at)     a->active = 0;
        else if (a->active > at) --a->active;
        return state;   // the area may now be empty, until tidy()
    }

    void Layout::tidy()
    {
        std::function<void (Node&, bool)> clean = [&] (Node& n, bool isRoot)
        {
            for (auto& c : n.children) clean (c, false);
            n.children.erase (std::remove_if (n.children.begin(), n.children.end(),
                                              [] (auto& c) { return c.isArea() ? c.panels.empty() : c.children.empty(); }),
                              n.children.end());

            // A split inside one of the same direction belongs to it.
            for (size_t i = 0; i < n.children.size();)
            {
                if (n.children[i].type != n.type || n.isArea()) { ++i; continue; }
                auto inner = std::move (n.children[i].children);
                n.children.erase (n.children.begin() + (std::ptrdiff_t) i);
                n.children.insert (n.children.begin() + (std::ptrdiff_t) i, inner.begin(), inner.end());
                i += inner.size();
            }

            if (! isRoot && ! n.isArea() && n.children.size() == 1)
            {
                auto only = std::move (n.children.front());
                only.size = n.size;   // its own was measured in the other direction
                n = std::move (only);
            }
        };
        clean (root, true);
        clean (root, true);   // removing a split can leave two of the same direction together
    }

    bool Layout::move (Panel p, Panel target, Side side)
    {
        if (p == target || p == Panel::timeline || isBar (p) || isBar (target)) return false;
        if (side == Side::tab && target == Panel::timeline) return false;

        const auto before = root;
        auto state = take (p);
        state.hidden = state.floating = false;

        auto* a = findArea (target);
        if (side == Side::tab)
        {
            a->panels.push_back (state);
            a->active = (int) a->panels.size() - 1;
            a->collapsed = false;
        }
        else
        {
            const auto direction = side == Side::left || side == Side::right ? Node::Type::row : Node::Type::column;
            const bool first = side == Side::left || side == Side::above;
            auto* parent = findParent (root, a);
            if (parent != nullptr && parent->type == direction)
            {
                const auto at = (a - parent->children.data()) + (first ? 0 : 1);
                parent->children.insert (parent->children.begin() + at, area ({ state }));
            }
            else
            {
                auto old = *a;
                const int size = old.size;
                old.size = 0;
                *a = split (direction, first ? std::vector<Node> { area ({ state }), old } : std::vector<Node> { old, area ({ state }) }, size);
            }
        }
        tidy();
        if (isValid()) return true;
        jassertfalse;
        root = before;
        return false;
    }

    juce::String Layout::Drop::describe (Panel moved) const
    {
        const auto name = getPanelName (moved);
        if (! target)
            return name + (side == Side::left  ? ": left edge of the window" : side == Side::right ? ": right edge of the window"
                         : side == Side::above ? ": top of the window" : ": bottom of the window");
        const auto other = getPanelName (*target);
        return name + (side == Side::tab   ? ": tab with " + other
                     : side == Side::left  ? ": left of " + other  : side == Side::right ? ": right of " + other
                     : side == Side::above ? ": above " + other    : ": below " + other);
    }

    bool Layout::apply (Panel p, const Drop& d)
    {
        return d.target ? move (p, *d.target, d.side) : moveToEdge (p, d.side);
    }

    std::optional<Layout::Drop> Layout::findDrop (Panel p, juce::Point<int> at, juce::Rectangle<int> bounds, const Metrics& metrics) const
    {
        if (p == Panel::timeline || ! bounds.contains (at)) return {};
        const auto now = compute (bounds, metrics);

        Drop drop;
        if (isBar (p))
            drop.side = at.y < bounds.getCentreY() ? Side::above : Side::below;
        else
        {
            // Everything between the bars.
            auto inner = bounds;
            for (auto& placed : now.panels)
                if (isBar (placed.panel))
                {
                    if (placed.bounds.getCentreY() < bounds.getCentreY()) inner.setTop (juce::jmax (inner.getY(), placed.bounds.getBottom()));
                    else                                                  inner.setBottom (juce::jmin (inner.getBottom(), placed.bounds.getY()));
                }

            constexpr int edge = 22;
            if      (at.x < inner.getX() + edge)      drop.side = Side::left;
            else if (at.x >= inner.getRight() - edge) drop.side = Side::right;
            else if (at.y < inner.getY() + edge / 2)       drop.side = Side::above;
            else if (at.y >= inner.getBottom() - edge / 2) drop.side = Side::below;
            else
            {
                for (auto& strip : now.tabStrips)
                    if (strip.bounds.contains (at)) { drop.target = strip.active; drop.side = Side::tab; }
                for (auto& placed : now.panels)
                {
                    if (! placed.bounds.contains (at)) continue;
                    const auto b = placed.bounds.toFloat();
                    const float x = ((float) at.x - b.getX()) / b.getWidth(), y = ((float) at.y - b.getY()) / b.getHeight();
                    const float nearest = juce::jmin (x, 1.0f - x, y, 1.0f - y);
                    drop.target = placed.panel;
                    drop.side = nearest > 0.28f && placed.panel != Panel::timeline ? Side::tab
                              : nearest == x ? Side::left : nearest == 1.0f - x ? Side::right
                              : nearest == y ? Side::above : Side::below;
                }
                if (! drop.target) return {};
                if (*drop.target == p)
                {
                    // Out of its own tabs, next to the ones that stay; otherwise it is there already.
                    if (drop.side == Side::tab) return {};
                    drop.target.reset();
                    for (auto& s : findArea (p)->panels)
                        if (s.panel != p && ! s.hidden) { drop.target = s.panel; break; }
                    if (! drop.target) return {};
                }
                else if (drop.side == Side::tab && findArea (p) == findArea (*drop.target))
                    return {};
            }
        }

        auto trial = *this;
        if (! trial.apply (p, drop)) return {};
        const auto then = trial.compute (bounds, metrics);
        const auto place = then.find (p), timeline = then.find (Panel::timeline);
        if (! place || ! timeline || timeline->getWidth() < kMinTimelineW || timeline->getHeight() < kMinTimelineH) return {};
        for (auto& placed : then.panels)
            if (! bounds.contains (placed.bounds) || placed.bounds.isEmpty()) return {};
        drop.preview = *place;
        return drop;
    }

    bool Layout::moveToEdge (Panel p, Side side)
    {
        if (p == Panel::timeline || side == Side::tab) return false;
        const bool beside = side == Side::left || side == Side::right;
        const bool first  = side == Side::left || side == Side::above;
        if (isBar (p) && beside) return false;

        const auto before = root;
        auto state = take (p);
        state.hidden = state.floating = false;
        tidy();
        auto node = area ({ state });

        auto& rows = root.children;
        if (isBar (p))
            rows.insert (first ? rows.begin() : rows.end(), node);
        else if (! beside)
        {
            // Inside the bars, outside everything else.
            const auto begin = std::find_if (rows.begin(), rows.end(), [] (auto& c) { return ! isBarArea (c); });
            const auto end   = std::find_if (rows.rbegin(), rows.rend(), [] (auto& c) { return ! isBarArea (c); }).base();
            rows.insert (first ? begin : end, node);
        }
        else
        {
            std::vector<Node> bars[2], middle;
            for (auto& c : rows)
                (isBarArea (c) ? bars[middle.empty() ? 0 : 1] : middle).push_back (c);
            auto inner = middle.size() == 1 ? middle.front() : split (Node::Type::column, middle);
            auto wide = split (Node::Type::row, first ? std::vector<Node> { node, inner } : std::vector<Node> { inner, node });
            rows = bars[0];
            rows.push_back (wide);
            rows.insert (rows.end(), bars[1].begin(), bars[1].end());
        }
        tidy();
        if (isValid()) return true;
        jassertfalse;
        root = before;
        return false;
    }

    //==========================================================================
    bool Layout::isValid() const
    {
        if (root.type != Node::Type::column) return false;
        std::vector<Panel> seen;
        int nodes = 0;
        std::function<bool (const Node&, int)> check = [&] (const Node& n, int depth)
        {
            if (++nodes > 64 || depth > 10) return false;
            if (! n.isArea())
                return ! n.children.empty() && ! (n.collapsed && n.contains (Panel::timeline))
                    && std::all_of (n.children.begin(), n.children.end(), [&] (auto& c) { return check (c, depth + 1); });
            if (n.panels.empty() || ! juce::isPositiveAndBelow (n.active, (int) n.panels.size())) return false;
            for (auto& s : n.panels)
            {
                if (std::find (seen.begin(), seen.end(), s.panel) != seen.end()) return false;
                seen.push_back (s.panel);
                if (s.panel == Panel::timeline && (n.panels.size() > 1 || s.hidden || s.floating || n.collapsed)) return false;
                if (isBar (s.panel) && (n.panels.size() > 1 || depth != 1 || s.floating || n.collapsed)) return false;
            }
            return true;
        };
        return check (root, 0) && seen.size() == getAllPanels().size();
    }

    void Layout::addMissingPanels()
    {
        for (auto p : getAllPanels())
        {
            if (p == Panel::timeline || root.contains (p)) continue;   // without a Timeline it stays invalid
            const auto node = area ({ { p, true } });
            if (isBar (p)) root.children.insert (p == Panel::toolbar ? root.children.begin() : root.children.end(), node);
            else if (! root.children.empty())
            {
                // Next to the Timeline, outside its own area.
                auto* timeline = findArea (Panel::timeline);
                auto* parent = timeline != nullptr ? findParent (root, timeline) : nullptr;
                if (parent == nullptr) return;
                parent->children.insert (parent->children.begin() + (timeline - parent->children.data()) + 1, node);
            }
        }
    }

    //==========================================================================
    namespace
    {
        const juce::Identifier layoutID ("LAYOUT"), rowID ("ROW"), columnID ("COLUMN"), areaID ("AREA"), panelID ("PANEL"),
                               versionID ("version"), sizeID ("size"), foldedID ("folded"), activeID ("active"),
                               idID ("id"), hiddenID ("hidden"), floatingID ("window");

        juce::ValueTree write (const Node& n)
        {
            juce::ValueTree t (n.isArea() ? areaID : n.type == Node::Type::row ? rowID : columnID);
            if (n.size > 0)  t.setProperty (sizeID, n.size, nullptr);
            if (n.collapsed) t.setProperty (foldedID, true, nullptr);
            if (n.isArea() && juce::isPositiveAndBelow (n.active, (int) n.panels.size()))
                t.setProperty (activeID, getPanelId (n.panels[(size_t) n.active].panel), nullptr);
            for (auto& c : n.children) t.appendChild (write (c), nullptr);
            for (auto& s : n.panels)
            {
                juce::ValueTree p (panelID);
                p.setProperty (idID, getPanelId (s.panel), nullptr);
                if (s.hidden)   p.setProperty (hiddenID, true, nullptr);
                if (s.floating) p.setProperty (floatingID, true, nullptr);
                t.appendChild (p, nullptr);
            }
            return t;
        }

        std::optional<Node> read (const juce::ValueTree& t, int depth)
        {
            Node n;
            if      (t.hasType (rowID))    n.type = Node::Type::row;
            else if (t.hasType (columnID)) n.type = Node::Type::column;
            else if (! t.hasType (areaID)) return {};
            if (depth > 10 || t.getNumChildren() > 64) return {};

            n.size = juce::jlimit (0, 10000, (int) t.getProperty (sizeID, 0));
            n.collapsed = (bool) t.getProperty (foldedID, false);
            for (const auto& c : t)
            {
                if (! n.isArea())
                {
                    auto child = read (c, depth + 1);
                    if (! child) return {};
                    n.children.push_back (std::move (*child));
                }
                else if (c.hasType (panelID))
                {
                    // A panel this version does not have is left out.
                    const auto id = c.getProperty (idID).toString();
                    if (auto p = panelFromId (id))
                    {
                        if (t.getProperty (activeID).toString() == id) n.active = (int) n.panels.size();
                        n.panels.push_back ({ *p, (bool) c.getProperty (hiddenID, false), (bool) c.getProperty (floatingID, false) });
                    }
                }
            }
            return n;
        }
    }

    juce::ValueTree Layout::toTree() const
    {
        juce::ValueTree t (layoutID);
        t.setProperty (versionID, 1, nullptr);
        t.appendChild (write (root), nullptr);
        return t;
    }

    std::optional<Layout> Layout::fromTree (const juce::ValueTree& t)
    {
        if (! t.hasType (layoutID) || (int) t.getProperty (versionID, 0) != 1 || t.getNumChildren() != 1) return {};
        auto node = read (t.getChild (0), 0);
        if (! node || node->type != Node::Type::column) return {};
        Layout l;
        l.root = std::move (*node);
        l.tidy();
        l.addMissingPanels();
        if (! l.isValid()) return {};
        return l;
    }

    Layout Layout::fromLegacy (const Legacy& old)
    {
        Layout l;
        l.setFolded (Panel::inspector, old.inspectorCollapsed);
        l.setFolded (Panel::browser, old.browserCollapsed);
        l.setFloating (Panel::mixer, old.mixerDetached);
        l.setActive (old.pianoRollShown ? Panel::pianoRoll : Panel::mixer);
        l.setSize (Panel::mixer, old.mixerHeight);
        l.setHidden (Panel::inserts, ! old.insertsShown);
        return l;
    }
}
