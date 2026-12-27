#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_graphics/juce_graphics.h>
#include <optional>
#include <vector>

// How the main window is divided, as data. A layout is a tree: rows and columns
// of areas, each area holding one or more tabbed panels. compute() turns it into
// positions; nothing here knows about components (see WorkspaceHost.h).
namespace Aerion::Workspace
{
    enum class Panel { toolbar, transport, timeline, inspector, browser, mixer, pianoRoll, inserts };

    juce::String getPanelId (Panel);                       // saved in layouts: never change these
    juce::String getPanelName (Panel);
    std::optional<Panel> panelFromId (const juce::String&);
    const std::vector<Panel>& getAllPanels();
    /** The toolbar and the transport: one line high, above or below everything else. */
    bool isBar (Panel);

    struct PanelState
    {
        Panel panel;
        bool hidden   = false;
        bool floating = false;   // in its own window; it keeps its place here to come back to
    };

    struct Node
    {
        enum class Type { row, column, area };
        Type type = Type::area;
        int  size = 0;            // width in a row, height in a column; 0 = the default
        bool collapsed = false;   // folded away, leaving its tabs or its arrow

        std::vector<Node> children;       // row and column
        std::vector<PanelState> panels;   // area
        int active = 0;                   // the tab in front

        bool isArea() const { return type == Type::area; }
        bool contains (Panel) const;
    };

    /** Sizes that belong to the panels, and the window's height. */
    struct Metrics
    {
        int windowHeight = 860;
        int toolbar = 42, transport = 60, insertsMin = 120;
    };

    /** Where everything goes. Nodes are named by their place in the tree (depth first). */
    struct Geometry
    {
        struct Placement { Panel panel; juce::Rectangle<int> bounds; };
        struct TabStrip  { int node; juce::Rectangle<int> bounds; std::vector<Panel> tabs; Panel active; };
        struct Divider
        {
            int  node = 0, neighbour = -1;   // dragging also resizes the neighbour, if there is one
            juce::Rectangle<int> bounds;
            bool besideRow = false;          // between left and right; a click folds the panel
            bool growsForwards = false;      // dragging right or down makes the node larger
            bool collapsed = false;
            int  size = 0, neighbourSize = 0;
        };

        std::vector<Placement> panels;       // only what can be seen
        std::vector<TabStrip>  tabStrips;
        std::vector<Divider>   dividers;

        std::optional<juce::Rectangle<int>> find (Panel) const;
    };

    class Layout
    {
    public:
        static constexpr int kTabH = 28, kDividerH = 8, kFoldStripW = 14;
        static constexpr int kMinPanelH = 100, kMinPanelW = 160, kMinTimelineH = 152, kMinTimelineW = 300;
        /** Until it is resized, a panel under the Timeline takes this share of the
            window: 320 px in an 858 px window, on every screen. */
        static constexpr float kDefaultShare = 320.0f / 858.0f;

        Layout();   // Aerion's own layout

        Geometry compute (juce::Rectangle<int> bounds, const Metrics&) const;

        //== State of a panel ==
        const PanelState& getState (Panel) const;
        bool isFolded (Panel) const;        // its area is folded away
        bool isActive (Panel) const;        // its tab is in front
        /** Can be seen in the main window. */
        bool isShown (Panel) const;
        int  getSize (Panel) const;         // of its area; 0 = the default

        void setHidden   (Panel, bool);
        void setFloating (Panel, bool);
        void setFolded   (Panel, bool);
        void setActive   (Panel);
        void setSize     (Panel, int);
        /** Brings a panel into view where it is: not hidden, not folded, its tab in front. */
        void reveal (Panel);
        /** Hides a panel that can be seen, or brings it into view. */
        void toggle (Panel);
        /** A tab was clicked: brings it to the front, or folds the area if it was. */
        void clickTab (Panel);
        void toggleFold (int node);
        /** Resizes from the sizes the divider had when the drag began. */
        void drag (const Geometry::Divider& atStart, int distance, const Metrics&);

        //== Moving panels ==
        enum class Side { left, right, above, below, tab };
        /** Puts a panel next to, or in the tabs of, the area holding `target`.
            False if that is not allowed; the layout is then unchanged. */
        bool move (Panel, Panel target, Side);
        /** Puts a panel along a whole edge of the window. Bars go above or below only. */
        bool moveToEdge (Panel, Side);

        /** What letting go of a dragged panel would do. */
        struct Drop
        {
            std::optional<Panel> target;      // none: along a whole edge of the window
            Side side = Side::left;
            juce::Rectangle<int> preview;     // where the panel would be
            juce::String describe (Panel moved) const;
        };
        /** The drop for a panel dragged to `position`, or nothing if it cannot go
            there or would leave the Timeline too little room. */
        std::optional<Drop> findDrop (Panel, juce::Point<int> position, juce::Rectangle<int> bounds, const Metrics&) const;
        bool apply (Panel, const Drop&);

        /** The only panel of its area, above or below others: its height is its own. */
        bool isStacked (Panel) const;

        //== Saving ==
        juce::ValueTree toTree() const;
        /** Nothing if the tree is not a layout Aerion can show. Panels it does not
            mention are added, hidden, where Aerion's own layout has them. */
        static std::optional<Layout> fromTree (const juce::ValueTree&);

        /** A workspace saved by v0.5.6 or earlier. */
        struct Legacy
        {
            bool inspectorCollapsed = false, browserCollapsed = false, mixerDetached = false, pianoRollShown = false;
            int  mixerHeight = 320;
            bool insertsShown = false;
        };
        static Layout fromLegacy (const Legacy&);

        const Node& getRoot() const { return root; }

    private:
        Node root;

        Node* findArea (Panel);
        const Node* findArea (Panel) const;
        Node* findParent (Node& in, const Node* child);
        const Node* findParent (const Node& in, const Node* child) const;
        Node* nodeAt (int index);
        PanelState take (Panel);
        void tidy();
        bool isValid() const;
        void addMissingPanels();
    };
}
