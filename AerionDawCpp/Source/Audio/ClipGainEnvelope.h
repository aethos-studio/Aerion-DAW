#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

//==============================================================================
// Per-clip real-time gain envelope (Milestone 6).
//
// Tracktion's ClipEffects cannot be used once a clip is warped or reversed
// (`AudioClipBase::canHaveEffects()` returns false). Instead, envelope points
// live on the clip's ValueTree in clip-relative seconds (`<AERIONGAINENVELOPE>`),
// and `ClipGainEnvelope::Plugin` (registered as a built-in Tracktion plugin on
// `clip.getPluginList()`) applies the curve in real time and during renders
// with zero audio-thread allocations.
//==============================================================================

namespace ClipGainEnvelope
{
    inline const juce::Identifier kTreeId  ("AERIONGAINENVELOPE");
    inline const juce::Identifier kPointId ("POINT");
    inline const juce::Identifier kShownId ("shown");
    inline const juce::Identifier kTimeId  ("t");
    inline const juce::Identifier kDbId    ("db");

    static constexpr float kMinDb   = -60.0f;
    static constexpr float kMaxDb   =  24.0f;
    static constexpr float kZeroPos =  0.75f;   // normalized Y position (0 = bottom, 1 = top) of 0 dB

    struct Point
    {
        double timeSecs = 0.0;
        float  db       = 0.0f;
    };

    inline float posFromDb (float db) noexcept
    {
        db = juce::jlimit (kMinDb, kMaxDb, db);
        if (db <= 0.0f)
            return ((db - kMinDb) / (0.0f - kMinDb)) * kZeroPos;
        return kZeroPos + (db / kMaxDb) * (1.0f - kZeroPos);
    }

    inline float dbFromPos (float pos) noexcept
    {
        pos = juce::jlimit (0.0f, 1.0f, pos);
        if (pos <= kZeroPos)
            return kMinDb + (pos / kZeroPos) * (0.0f - kMinDb);
        return ((pos - kZeroPos) / (1.0f - kZeroPos)) * kMaxDb;
    }

    inline float gainFromDb (float db) noexcept
    {
        return db <= (kMinDb + 0.05f) ? 0.0f : juce::Decibels::decibelsToGain (juce::jmin (db, kMaxDb));
    }

    inline float evaluateDbAt (const Point* pts, int count, double relTimeSecs) noexcept
    {
        if (count <= 0 || pts == nullptr)
            return 0.0f;
        if (count == 1 || relTimeSecs <= pts[0].timeSecs)
            return pts[0].db;
        if (relTimeSecs >= pts[count - 1].timeSecs)
            return pts[count - 1].db;

        // Binary search for the segment containing relTimeSecs.
        int lo = 0, hi = count - 1;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) >> 1;
            if (pts[mid].timeSecs <= relTimeSecs)
                lo = mid;
            else
                hi = mid;
        }

        const double dt = pts[hi].timeSecs - pts[lo].timeSecs;
        if (dt <= 1.0e-9)
            return pts[hi].db;

        const float alpha = (float) ((relTimeSecs - pts[lo].timeSecs) / dt);
        return pts[lo].db + alpha * (pts[hi].db - pts[lo].db);
    }

    //==========================================================================
    class Plugin final : public tracktion::Plugin
    {
    public:
        static constexpr const char* xmlTypeName = "aerionClipGain";
        static const char* getPluginName() { return "Clip Gain Envelope"; }

        explicit Plugin (tracktion::PluginCreationInfo info)
            : tracktion::Plugin (info), watcher (*this)
        {
            rebindToClipState();
        }

        ~Plugin() override
        {
            notifyListenersOfDeletion();
            watcher.detach();
        }

        static juce::ValueTree create()
        {
            return tracktion::createValueTree (tracktion::IDs::PLUGIN,
                                               tracktion::IDs::type, xmlTypeName);
        }

        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "ClipGain"; }
        juce::String getSelectableDescription() override    { return getName(); }

        bool canBeAddedToClip() override                    { return true; }
        bool canBeAddedToRack() override                    { return false; }
        bool canBeAddedToFolderTrack() override             { return false; }
        // Tracktion's PluginList::insertPlugin checks `ownerTrack == nullptr && ! canBeAddedToMaster()`
        // even for a clip's PluginList (whose ownerTrack is nullptr), so this must stay true.
        bool canBeAddedToMaster() override                  { return true; }
        bool needsConstantBufferSize() override             { return false; }
        bool shouldMeasureCpuUsage() const noexcept override { return false; }

        int getNumOutputChannelsGivenInputs (int numInputs) override
        {
            return juce::jmax (1, juce::jmin (numInputs, 8));
        }

        void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
        {
            getLeftRightChannelNames (ins, outs);
        }

        void initialise (const tracktion::PluginInitialisationInfo&) override
        {
            rebindToClipState();
        }

        void initialiseFully() override
        {
            tracktion::Plugin::initialiseFully();
            rebindToClipState();
        }

        void deinitialise() override {}

        void restorePluginStateFromValueTree (const juce::ValueTree&) override
        {
            rebindToClipState();
        }

        void applyToBuffer (const tracktion::PluginRenderContext& fc) override
        {
            if (! isEnabled() || fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
                return;

            const auto& snap = snapshots[activeSnapshot.load (std::memory_order_acquire)];
            if (snap.numPoints <= 0)
                return;

            const double blockStartEdit = fc.editTime.getStart().inSeconds();
            const double blockLenSecs   = fc.editTime.getLength().inSeconds();
            const double relStart       = blockStartEdit - snap.clipStartSecs;
            const double relEnd         = relStart + blockLenSecs;

            if (snap.numPoints == 1
                || relEnd <= snap.points[0].timeSecs
                || relStart >= snap.points[snap.numPoints - 1].timeSecs
                || blockLenSecs <= 1.0e-9)
            {
                const float g = gainFromDb (evaluateDbAt (snap.points, snap.numPoints, relStart));
                if (! juce::approximatelyEqual (g, 1.0f))
                    fc.destBuffer->applyGain (fc.bufferStartSample, fc.bufferNumSamples, g);
                return;
            }

            const double secsPerSample = blockLenSecs / (double) fc.bufferNumSamples;
            int sampleOffset = 0;

            while (sampleOffset < fc.bufferNumSamples)
            {
                const double subStartRel = relStart + (double) sampleOffset * secsPerSample;
                int nextSampleOffset = fc.bufferNumSamples;

                // Split the ramp at the next interior envelope breakpoint so sharp steps stay crisp.
                for (int i = 0; i < snap.numPoints; ++i)
                {
                    const double ptTime = snap.points[i].timeSecs;
                    if (ptTime > subStartRel + 1.0e-7 && ptTime < relEnd - 1.0e-7)
                    {
                        const int splitSample = juce::jlimit (sampleOffset + 1,
                                                              fc.bufferNumSamples,
                                                              (int) std::round ((ptTime - relStart) / secsPerSample));
                        nextSampleOffset = juce::jmin (nextSampleOffset, splitSample);
                        break;
                    }
                }

                const int spanSamples = nextSampleOffset - sampleOffset;
                const double subEndRel = relStart + (double) nextSampleOffset * secsPerSample;
                const float g0 = gainFromDb (evaluateDbAt (snap.points, snap.numPoints, subStartRel));
                const float g1 = gainFromDb (evaluateDbAt (snap.points, snap.numPoints, subEndRel));

                if (! (juce::approximatelyEqual (g0, 1.0f) && juce::approximatelyEqual (g1, 1.0f)))
                    fc.destBuffer->applyGainRamp (fc.bufferStartSample + sampleOffset, spanSamples, g0, g1);

                sampleOffset = nextSampleOffset;
            }
        }

        void rebuildSnapshotFromClip()
        {
            const int cur  = activeSnapshot.load (std::memory_order_relaxed);
            const int next = 1 - cur;
            auto& dst = snapshots[next];
            dst.numPoints = 0;
            dst.clipStartSecs = 0.0;

            const auto clipTree = watcher.tree;
            if (clipTree.isValid())
            {
                dst.clipStartSecs = (double) clipTree.getProperty (tracktion::IDs::start, 0.0);
                const auto envTree = clipTree.getChildWithName (kTreeId);
                if (envTree.isValid())
                {
                    for (int i = 0; i < envTree.getNumChildren() && dst.numPoints < Snapshot::kMaxPoints; ++i)
                    {
                        const auto child = envTree.getChild (i);
                        if (child.hasType (kPointId))
                        {
                            dst.points[dst.numPoints++] = {
                                juce::jmax (0.0, (double) child.getProperty (kTimeId, 0.0)),
                                juce::jlimit (kMinDb, kMaxDb, (float) child.getProperty (kDbId, 0.0f))
                            };
                        }
                    }

                    std::sort (dst.points, dst.points + dst.numPoints,
                               [] (const Point& a, const Point& b) { return a.timeSecs < b.timeSecs; });
                }
            }

            activeSnapshot.store (next, std::memory_order_release);
        }

    protected:
        void valueTreeParentChanged (juce::ValueTree& v) override
        {
            tracktion::Plugin::valueTreeParentChanged (v);
            rebindToClipState();
        }

    private:
        struct Snapshot
        {
            static constexpr int kMaxPoints = 512;
            Point  points[kMaxPoints];
            int    numPoints = 0;
            double clipStartSecs = 0.0;
        };

        struct ClipTreeWatcher final : public juce::ValueTree::Listener
        {
            explicit ClipTreeWatcher (Plugin& p) : owner (p) {}

            void attach (const juce::ValueTree& newTree)
            {
                if (tree == newTree)
                    return;
                detach();
                tree = newTree;
                if (tree.isValid())
                    tree.addListener (this);
            }

            void detach()
            {
                if (tree.isValid())
                    tree.removeListener (this);
                tree = {};
            }

            void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop) override
            {
                if (prop == tracktion::IDs::start || prop == kTimeId || prop == kDbId)
                    owner.rebuildSnapshotFromClip();
            }
            void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override
            {
                if (c.hasType (kTreeId) || c.hasType (kPointId))
                    owner.rebuildSnapshotFromClip();
            }
            void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override
            {
                if (c.hasType (kTreeId) || c.hasType (kPointId))
                    owner.rebuildSnapshotFromClip();
            }
            void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override
            {
                owner.rebuildSnapshotFromClip();
            }

            Plugin& owner;
            juce::ValueTree tree;
        };

        void rebindToClipState()
        {
            juce::ValueTree clipTree;
            if (auto* c = getOwnerClip())
                clipTree = c->state;
            else if (state.getParent().isValid())
                clipTree = state.getParent();

            watcher.attach (clipTree);
            rebuildSnapshotFromClip();
        }

        Snapshot snapshots[2];
        std::atomic<int> activeSnapshot { 0 };
        ClipTreeWatcher watcher;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Plugin)
    };

    //==========================================================================
    // State helpers on AudioClipBase
    //==========================================================================

    inline juce::ValueTree getTree (const tracktion::AudioClipBase& clip)
    {
        return clip.state.getChildWithName (kTreeId);
    }

    inline juce::ValueTree getOrCreateTree (tracktion::AudioClipBase& clip, juce::UndoManager* um = nullptr)
    {
        return clip.state.getOrCreateChildWithName (kTreeId, um);
    }

    inline bool isShown (const tracktion::AudioClipBase& clip)
    {
        return (bool) getTree (clip).getProperty (kShownId, false);
    }

    inline void ensurePluginAttached (tracktion::AudioClipBase& clip)
    {
        auto* list = clip.getPluginList();
        if (list == nullptr)
            return;

        for (auto* p : *list)
            if (dynamic_cast<Plugin*> (p) != nullptr)
                return;

        if (auto created = clip.edit.getPluginCache().createNewPlugin (Plugin::create()))
            list->insertPlugin (created, -1, nullptr);
    }

    inline void setShown (tracktion::AudioClipBase& clip, bool shown)
    {
        // Showing/hiding the editor overlay bypasses undo, like automation lanes.
        // The DSP plugin itself is attached lazily when the first point is added.
        getOrCreateTree (clip, nullptr).setProperty (kShownId, shown, nullptr);
    }

    inline std::vector<Point> getPoints (const tracktion::AudioClipBase& clip)
    {
        std::vector<Point> pts;
        const auto tree = getTree (clip);
        if (! tree.isValid())
            return pts;

        pts.reserve ((size_t) tree.getNumChildren());
        for (int i = 0; i < tree.getNumChildren(); ++i)
        {
            const auto child = tree.getChild (i);
            if (child.hasType (kPointId))
                pts.push_back ({ juce::jmax (0.0, (double) child.getProperty (kTimeId, 0.0)),
                                 juce::jlimit (kMinDb, kMaxDb, (float) child.getProperty (kDbId, 0.0f)) });
        }

        std::stable_sort (pts.begin(), pts.end(),
                          [] (const Point& a, const Point& b) { return a.timeSecs < b.timeSecs; });
        return pts;
    }

    inline bool hasPoints (const tracktion::AudioClipBase& clip)
    {
        const auto tree = getTree (clip);
        for (int i = 0; i < tree.getNumChildren(); ++i)
            if (tree.getChild (i).hasType (kPointId))
                return true;
        return false;
    }

    inline float evaluateDb (const tracktion::AudioClipBase& clip, double relTimeSecs)
    {
        const auto pts = getPoints (clip);
        return pts.empty() ? 0.0f : evaluateDbAt (pts.data(), (int) pts.size(), relTimeSecs);
    }

    inline int addPoint (tracktion::AudioClipBase& clip, double relTimeSecs, float db, juce::UndoManager* um)
    {
        ensurePluginAttached (clip);
        auto tree = getOrCreateTree (clip, um);

        relTimeSecs = juce::jlimit (0.0, juce::jmax (0.0, clip.getPosition().getLength().inSeconds()), relTimeSecs);
        db          = juce::jlimit (kMinDb, kMaxDb, db);

        juce::ValueTree pt (kPointId);
        pt.setProperty (kTimeId, relTimeSecs, nullptr);
        pt.setProperty (kDbId,   db,          nullptr);

        int insertAt = 0;
        for (int i = 0; i < tree.getNumChildren(); ++i)
        {
            const auto c = tree.getChild (i);
            if (! c.hasType (kPointId))
                continue;
            if ((double) c.getProperty (kTimeId, 0.0) <= relTimeSecs)
                insertAt = i + 1;
            else
                break;
        }

        tree.addChild (pt, insertAt, um);

        int pointIdx = 0;
        for (int i = 0; i < tree.getNumChildren(); ++i)
        {
            const auto c = tree.getChild (i);
            if (! c.hasType (kPointId))
                continue;
            if (c == pt)
                return pointIdx;
            ++pointIdx;
        }
        return 0;
    }

    inline int movePoint (tracktion::AudioClipBase& clip, int pointIndex,
                          double newRelTimeSecs, float newDb, juce::UndoManager* um)
    {
        ensurePluginAttached (clip);
        auto tree = getTree (clip);
        if (! tree.isValid())
            return -1;

        std::vector<juce::ValueTree> children;
        for (int i = 0; i < tree.getNumChildren(); ++i)
            if (tree.getChild (i).hasType (kPointId))
                children.push_back (tree.getChild (i));

        if (pointIndex < 0 || pointIndex >= (int) children.size())
            return -1;

        newRelTimeSecs = juce::jlimit (0.0, juce::jmax (0.0, clip.getPosition().getLength().inSeconds()), newRelTimeSecs);
        newDb          = juce::jlimit (kMinDb, kMaxDb, newDb);

        auto target = children[(size_t) pointIndex];
        target.setProperty (kTimeId, newRelTimeSecs, um);
        target.setProperty (kDbId,   newDb,          um);

        // Keep children ordered by time so indices stay monotonic.
        std::stable_sort (children.begin(), children.end(),
                          [] (const juce::ValueTree& a, const juce::ValueTree& b)
                          {
                              return (double) a.getProperty (kTimeId, 0.0) < (double) b.getProperty (kTimeId, 0.0);
                          });

        int newPointIdx = pointIndex;
        for (int i = 0; i < (int) children.size(); ++i)
        {
            if (tree.indexOf (children[(size_t) i]) != i)
                tree.moveChild (tree.indexOf (children[(size_t) i]), i, um);
            if (children[(size_t) i] == target)
                newPointIdx = i;
        }

        return newPointIdx;
    }

    inline void removePoint (tracktion::AudioClipBase& clip, int pointIndex, juce::UndoManager* um)
    {
        auto tree = getTree (clip);
        if (! tree.isValid())
            return;

        int idx = 0;
        for (int i = 0; i < tree.getNumChildren(); ++i)
        {
            const auto c = tree.getChild (i);
            if (! c.hasType (kPointId))
                continue;
            if (idx == pointIndex)
            {
                tree.removeChild (i, um);
                return;
            }
            ++idx;
        }
    }

    inline void clearPoints (tracktion::AudioClipBase& clip, juce::UndoManager* um)
    {
        auto tree = getTree (clip);
        if (! tree.isValid())
            return;

        for (int i = tree.getNumChildren() - 1; i >= 0; --i)
            if (tree.getChild (i).hasType (kPointId))
                tree.removeChild (i, um);
    }
}
