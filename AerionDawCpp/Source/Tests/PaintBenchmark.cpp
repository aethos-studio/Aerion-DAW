#include <JuceHeader.h>
#include "../Devices/Mastering.h"
#include "../Devices/Device.h"
#include "../Devices/Celtic.h"
#include "../Devices/Help.h"
#include "../UIComponents.h"
#include "../Views/ConvertToMidiDialog.h"
#include "../UI/GraphicsEngine.h"
#include "AudioBenchmark.h"
#include "BenchBaseline.h"
#include "AssistantCheck.h"
#include "BrowserCheck.h"
#include "ClipCheck.h"
#include "ScoreCheck.h"
#include "ThemeCheck.h"
#include "CustomiseCheck.h"
#include "PitchCheck.h"
#include "MessagePump.h"
#include "UpdaterCheck.h"

int runTitleBarCheck();   // TitleBarCheck.cpp
int runKeyGrabCheck (const juce::String& pluginFile);   // KeyGrabCheck.cpp
int runFileDragCheck (const juce::StringArray& files);   // FileDragCheck.cpp

#if JUCE_WINDOWS
// JUCE's own message pump; runDispatchLoopUntil is compiled out of this build.
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

//==============================================================================
// Headless paint benchmark (Milestone 5).
//
// Renders the real Timeline and Mixer components into offscreen images so paint
// cost can be measured without a display, a mouse, or a human. Scenarios:
//
//   timeline full      - the whole component is invalidated (scroll, zoom, edit)
//   timeline playhead  - only a 16 px strip is invalidated, which is what
//                        MainComponent::timerCallback does during playback
//   mixer full / meters - full console vs the strip body repainted for meters
//   clip drag          - what one mouse move costs while dragging a clip:
//                        the Edit update plus the repaint of the clip area
//   piano roll         - a dense MIDI clip (--notes, --cc) open in the Piano
//                        Roll, repainted in full with no notes and with all
//                        notes selected (selection is drawn per key row)
//
// Each scenario runs once per renderer: "native" (Direct2D on Windows, which is
// what app windows use) and "software" (JUCE's CPU rasteriser). Direct2D work
// is submitted when the Graphics context ends; GPU execution that completes
// after that is not included, so native numbers are message-thread cost.
//
// The clip drag model update is synchronous cost only. With no audio device
// there is no playback graph, so the rebuild the app triggers after an edit is
// not captured here.
//
// Not registered with ctest: timings are machine-dependent, so this is a tool
// you run and read, not a pass/fail gate.
//
//   AerionBench --tracks=32 --clips=20 --frames=200 [--renderer=both|native|software]
//               [--notes=2000 --cc=1000 --pianoroll-height=600]
//               [--verify]      exit code 2 if a partial repaint differs from a full one
//               [--save-baseline=<file>] [--compare=<file>]
//                               keep this run's timings, or compare with kept ones;
//                               exit code 3 if anything is 20 % slower (BenchBaseline.h)
//               [--lightweight] measure with View -> Lightweight UI on
//               [--full-only]   only the full Timeline repaint (for the profile breakdown)
//               [--scale=1.25]  paint as a window at that display scale does (View -> UI
//                               Size times Windows scaling): physical-size images, clip
//                               regions rounded out to physical pixels
//   AerionBench --tracks=4 --clips=3 --snapshots=<dir>
//               renders an icon sheet and the toolbar, transport, menu bar, Timeline
//               and Mixer at 100 % and 150 % scale to PNGs, then exits
//   AerionBench --audio [--audio-tracks=32] [--audio-blocks=3000]
//               audio block timing, audio-thread allocations and graph rebuild
//               time instead of paint (see AudioBenchmark.cpp)
//==============================================================================

namespace
{
    // Display scale every scenario paints at (--scale). Images are physical
    // size; components keep their logical size.
    float gScale = 1.0f;

    int physical (int logical)   { return (int) std::ceil ((float) logical * gScale - 0.001f); }

    /** A logical region in physical pixels, rounded out the way a window
        turns Component::repaint() areas into areas of the screen to redraw. */
    juce::RectangleList<int> physicalRegion (const juce::RectangleList<int>& logical)
    {
        juce::RectangleList<int> out;
        for (auto& r : logical)
            out.add ((r.toFloat() * gScale).getSmallestIntegerContainer());
        return out;
    }

    juce::Image makeImage (int logicalW, int logicalH, const juce::ImageType& type)
    {
        return juce::Image (juce::Image::ARGB, physical (logicalW), physical (logicalH), true, type);
    }

    /** Paints `c` into `image` like a window does: clipped to `logicalRegion`
        rounded out to physical pixels, drawn through the display scale. */
    void paintInto (juce::Image& image, juce::Component& c, const juce::RectangleList<int>& logicalRegion)
    {
        juce::Graphics g (image);
        g.reduceClipRegion (physicalRegion (logicalRegion));
        if (! juce::approximatelyEqual (gScale, 1.0f))
            g.addTransform (juce::AffineTransform::scale (gScale));
        c.paintEntireComponent (g, false);
    }

    void paintInto (juce::Image& image, juce::Component& c)
    {
        paintInto (image, c, c.getLocalBounds());
    }

    int intArg (const juce::StringArray& args, juce::StringRef name, int fallback)
    {
        for (auto& a : args)
            if (a.startsWith (name))
                return a.fromFirstOccurrenceOf ("=", false, false).getIntValue();

        return fallback;
    }

   #if JUCE_WINDOWS
   #endif

    /** Writes a short quiet wav so clips reference a real file on disk and the
        waveform/thumbnail paths behave like they do in the app. */
    juce::File createScratchAudioFile (double seconds)
    {
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("aerion_bench_source.wav");
        file.deleteFile();

        const double sampleRate = 44100.0;
        const int numSamples = (int) (seconds * sampleRate);

        juce::AudioBuffer<float> buffer (1, numSamples);
        buffer.clear();

        // A quiet sine rather than pure silence, so thumbnail rendering has
        // something to draw instead of a flat line.
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample (0, i, 0.25f * std::sin (juce::MathConstants<float>::twoPi
                                                        * 220.0f * (float) i / (float) sampleRate));

        juce::WavAudioFormat format;
        if (auto out = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
        {
            if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (
                    format.createWriterFor (out.get(), sampleRate, 1, 16, {}, 0)))
            {
                out.release();
                writer->writeFromAudioSampleBuffer (buffer, 0, numSamples);
            }
        }

        return file;
    }

    struct Result
    {
        double avgMs = 0.0;
        double minMs = 0.0;
        double maxMs = 0.0;
    };

    juce::String stringArg (const juce::StringArray& args, juce::StringRef name)
    {
        for (auto& a : args)
            if (a.startsWith (name))
                return a.fromFirstOccurrenceOf ("=", false, false);

        return {};
    }

    /** Dumps a full repaint to disk. Two runs that should render identically
        (for example before and after a pure culling change) can then be compared
        byte-for-byte, which is the closest thing to a visual regression test
        available without a display. */
    bool writeFullRepaintPng (juce::Component& c, int width, int height, const juce::File& dest)
    {
        juce::Image image (juce::Image::ARGB, width, height, true);
        {
            juce::Graphics g (image);
            c.paintEntireComponent (g, false);
        }

        dest.deleteFile();
        juce::PNGImageFormat png;

        if (auto out = std::unique_ptr<juce::FileOutputStream> (dest.createOutputStream()))
            return png.writeImageToStream (image, *out);

        return false;
    }

    /** How far two renders of the same thing differ. Shapes at fractional
        positions can come out a level or two apart in their anti-aliased edge
        pixels, depending on where a repaint's clip edge cuts them or where on
        screen a curve was drawn; that is invisible. A real mistake (something
        missing, misplaced or drawn twice) differs by far more.

        On a scaled display, curves (rounded button corners) flatten slightly
        differently at different absolute positions, so a corner moved by a
        scroll and the same corner drawn in place can differ by about 15 levels
        in their anti-aliased pixels; tolerance() allows for that there. */
    struct Comparison
    {
        // Levels out of 255, per channel.
        static int tolerance()   { return juce::approximatelyEqual (gScale, 1.0f) ? 4 : 24; }

        int differing = 0;   // pixels that differ at all
        int visible = 0;     // pixels that differ by more than tolerance()
        juce::Rectangle<int> visibleBounds;   // where they are

        juce::String describe() const
        {
            if (visible > 0)
                return juce::String (visible) + " pixels differ in " + visibleBounds.toString();
            if (differing > 0)
                return "ok (" + juce::String (differing) + " px within " + juce::String (tolerance()) + " levels)";
            return "ok";
        }
    };

    Comparison compareImages (const juce::Image& a, const juce::Image& b, const juce::RectangleList<int>& region)
    {
        Comparison result;

        for (auto& r : region)
        {
            const auto area = r.getIntersection (a.getBounds());
            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (int x = area.getX(); x < area.getRight(); ++x)
                {
                    const auto pa = a.getPixelAt (x, y), pb = b.getPixelAt (x, y);
                    if (pa == pb)
                        continue;

                    ++result.differing;
                    const int diff = juce::jmax (juce::jmax (std::abs (pa.getRed()   - pb.getRed()),
                                                             std::abs (pa.getGreen() - pb.getGreen())),
                                                 juce::jmax (std::abs (pa.getBlue()  - pb.getBlue()),
                                                             std::abs (pa.getAlpha() - pb.getAlpha())));
                    if (diff > Comparison::tolerance())
                    {
                        ++result.visible;
                        result.visibleBounds = result.visibleBounds.isEmpty() ? juce::Rectangle<int> (x, y, 1, 1)
                                                                              : result.visibleBounds.getUnion ({ x, y, 1, 1 });
                    }
                }
        }

        return result;
    }

    /** Checks that painting only `region` gives the same pixels there as a full
        repaint. Culling in paint() must only skip work the clip would discard
        anyway, so any visible mismatch is a culling bug. Uses the software
        renderer so the comparison is deterministic. */
    Comparison checkPartialRepaint (juce::Component& c, int width, int height,
                                    const juce::RectangleList<int>& region)
    {
        const juce::SoftwareImageType software;
        auto full = makeImage (width, height, software);
        paintInto (full, c, juce::Rectangle<int> (width, height));

        const auto physicalArea = physicalRegion (region);
        auto partial = full.createCopy();
        for (auto& r : physicalArea)
            partial.clear (r);
        paintInto (partial, c, region);

        return compareImages (full, partial, physicalArea);
    }

    /** Sends a left-button press at `from`, a drag to `to` and a release, as
        the mouse would, straight to `c`'s handlers. */
    void dragMouse (juce::Component& c, juce::Point<float> from, juce::Point<float> to, int extraMods = 0)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        auto event = [&] (juce::Point<float> pos, juce::ModifierKeys mods, bool dragged)
        {
            return juce::MouseEvent (source, pos, mods, juce::MouseInputSource::defaultPressure,
                                     juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                     &c, &c, now, from, now, 1, dragged);
        };
        const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier | extraMods);
        c.mouseDown (event (from, left, false));
        c.mouseDrag (event (to, left, true));
        c.mouseUp   (event (to, {}, true));
    }

    bool writePng (const juce::Image& image, const juce::File& dest)
    {
        dest.deleteFile();
        juce::PNGImageFormat png;
        if (auto out = std::unique_ptr<juce::FileOutputStream> (dest.createOutputStream()))
            return png.writeImageToStream (image, *out);
        return false;
    }

    /** Scrolls the Timeline the way the app does, reusing its cached pixels
        (Timeline::scrollTo), and compares the result with a full repaint at
        the new position. Paints `layers`, the Timeline's parent, because only
        a parent paints a child from its cached layer. */
    struct ScrollCheck
    {
        bool copied = false;   // false: scrollTo fell back to a full repaint
        Comparison comparison;
    };

    /** stepsBeforePaint > 1 splits the scroll into that many scrollTo calls
        with no paint in between, as fast wheel events between two frames are. */
    ScrollCheck checkScrollByCopy (juce::Component& layers, Timeline& timeline,
                                   double dxPx, int dy, int stepsBeforePaint)
    {
        const int w = layers.getWidth(), h = layers.getHeight();
        const juce::SoftwareImageType software;

        auto viaCopy = makeImage (w, h, software);
        paintInto (viaCopy, layers);   // fills the cache at the old position

        ScrollCheck result;
        result.copied = true;
        for (int i = 0; i < stepsBeforePaint; ++i)
            result.copied = timeline.scrollTo (timeline.getScrollPx() + dxPx / stepsBeforePaint,
                                               timeline.getScrollY() + dy / stepsBeforePaint) && result.copied;
        paintInto (viaCopy, layers);

        timeline.repaint();   // drop the cache
        auto fresh = makeImage (w, h, software);
        paintInto (fresh, layers);

        result.comparison = compareImages (viaCopy, fresh, viaCopy.getBounds());

        // AERION_BENCH_DUMP=<dir>: keep both images of a failed check for inspection.
        if (result.comparison.visible > 0)
            if (auto dumpDir = juce::SystemStats::getEnvironmentVariable ("AERION_BENCH_DUMP", {}); dumpDir.isNotEmpty())
            {
                static int dumpIndex = 0;
                const juce::File dir (dumpDir);
                dir.createDirectory();
                ++dumpIndex;
                writePng (viaCopy, dir.getChildFile ("scroll" + juce::String (dumpIndex) + "_copied.png"));
                writePng (fresh,   dir.getChildFile ("scroll" + juce::String (dumpIndex) + "_fresh.png"));
            }
        return result;
    }


    /** Renders a component at a display scale factor (1.5 = 150 % Windows
        scaling), so layout and icon problems can be inspected without a window. */
    void writeSnapshot (juce::Component& c, float scale, const juce::File& dest)
    {
        juce::Image image (juce::Image::ARGB,
                           juce::roundToInt ((float) c.getWidth()  * scale),
                           juce::roundToInt ((float) c.getHeight() * scale),
                           true, juce::SoftwareImageType());
        {
            juce::Graphics g (image);
            g.fillAll (juce::Colour (0xff101418));
            g.addTransform (juce::AffineTransform::scale (scale));
            c.paintEntireComponent (g, false);
        }
        std::cout << "  " << (writePng (image, dest) ? "wrote " : "FAILED ") << dest.getFileName() << std::endl;
    }

    /** One row per embedded SVG: the icon fitted by its drawn content (what
        Drawable::drawWithin does) next to the icon fitted by its viewBox, at
        two button sizes, magnified. Also prints how far each icon's content
        is from its viewBox, which decides how differently the two look. */
    void writeIconSheet (const juce::File& dest)
    {
        constexpr int kZoom = 4, kRowH = 36, kLabelW = 190;
        const int sizes[] = { 14, 24 };

        struct Icon { juce::String name; std::unique_ptr<juce::Drawable> drawable; };
        std::vector<Icon> icons;

        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const juce::String file (BinaryData::originalFilenames[i]);
            if (! file.endsWithIgnoreCase (".svg"))
                continue;

            int size = 0;
            auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            if (auto xml = juce::XmlDocument::parse (juce::String::fromUTF8 (data, size)))
                if (auto d = juce::Drawable::createFromSVG (*xml))
                    icons.push_back ({ file, std::move (d) });
        }

        std::cout << std::endl << juce::String ("icon").paddedRight (' ', 34)
                  << "viewBox            content bounds (x, y, w, h)" << std::endl;

        const int cellW = 40;
        juce::Image sheet (juce::Image::ARGB, (kLabelW + cellW * 4) * kZoom / 2,
                           ((int) icons.size() + 1) * kRowH * kZoom / 2, true, juce::SoftwareImageType());
        juce::Graphics g (sheet);
        g.fillAll (juce::Colour (0xff101418));
        g.addTransform (juce::AffineTransform::scale ((float) kZoom / 2.0f));

        g.setColour (juce::Colours::white);
        g.setFont (11.0f);
        g.drawText ("drawWithin (content)   |   fitted to viewBox", kLabelW, 4, cellW * 4, 14,
                    juce::Justification::left);

        int y = kRowH;
        for (auto& icon : icons)
        {
            auto* composite = dynamic_cast<juce::DrawableComposite*> (icon.drawable.get());
            const auto viewBox = composite != nullptr ? composite->getContentArea() : juce::Rectangle<float>();
            const auto content = icon.drawable->getDrawableBounds();

            std::cout << icon.name.paddedRight (' ', 34)
                      << (juce::String (viewBox.getWidth(), 1) + " x " + juce::String (viewBox.getHeight(), 1)).paddedRight (' ', 19)
                      << juce::String (content.getX(), 1) << ", " << juce::String (content.getY(), 1) << ", "
                      << juce::String (content.getWidth(), 1) << ", " << juce::String (content.getHeight(), 1)
                      << std::endl;

            g.setColour (juce::Colours::lightgrey);
            g.drawText (icon.name, 4, y, kLabelW - 8, kRowH, juce::Justification::centredLeft);

            int x = kLabelW;
            for (int method = 0; method < 2; ++method)
            {
                for (int s : sizes)
                {
                    const juce::Rectangle<float> box ((float) x + (float) (cellW - s) / 2.0f,
                                                      (float) y + (float) (kRowH - s) / 2.0f, (float) s, (float) s);
                    g.setColour (juce::Colour (0xff1e2630));
                    g.fillRect (box);
                    g.setColour (juce::Colours::orange.withAlpha (0.8f));
                    g.drawRect (box, 0.5f);

                    if (method == 0 || viewBox.isEmpty())
                        icon.drawable->drawWithin (g, box, juce::RectanglePlacement::centred, 1.0f);
                    else
                        icon.drawable->draw (g, 1.0f, juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                                          .getTransformToFit (viewBox, box));
                    x += cellW;
                }
            }
            y += kRowH;
        }

        std::cout << "  " << (writePng (sheet, dest) ? "wrote " : "FAILED ") << dest.getFileName() << std::endl;
    }

    double elapsedMsSince (juce::int64 startTicks)
    {
        return 1000.0 * (double) (juce::Time::getHighResolutionTicks() - startTicks)
                      / (double) juce::Time::getHighResolutionTicksPerSecond();
    }

    void accumulate (Result& r, double& total, double elapsedMs)
    {
        total += elapsedMs;
        r.minMs = juce::jmin (r.minMs, elapsedMs);
        r.maxMs = juce::jmax (r.maxMs, elapsedMs);
    }

    Result timePaint (juce::Component& c, int width, int height, int frames,
                      const juce::RectangleList<int>& clipRegion, const juce::ImageType& imageType)
    {
        auto image = makeImage (width, height, imageType);

        // One untimed pass so lazily-built caches (thumbnails, fonts) are warm
        // and the measured frames reflect steady state rather than first paint.
        paintInto (image, c, clipRegion);

        Result r;
        r.minMs = std::numeric_limits<double>::max();
        double total = 0.0;

        for (int i = 0; i < frames; ++i)
        {
            const auto start = juce::Time::getHighResolutionTicks();
            paintInto (image, c, clipRegion);
            accumulate (r, total, elapsedMsSince (start));
        }

        r.avgMs = frames > 0 ? total / (double) frames : 0.0;
        return r;
    }

    /** Mirrors a mouse-wheel scroll: each frame scrolls the Timeline by dxPx
        or dy (alternating direction, so it stays in range) and repaints the
        window's view of it. With a software image the scroll moves the cached
        pixels and draws only the strip scrolled into view; with Direct2D it
        falls back to a full repaint. */
    Result timeScroll (juce::Component& layers, Timeline& timeline, int frames,
                       double dxPx, int dy, const juce::ImageType& imageType)
    {
        auto image = makeImage (layers.getWidth(), layers.getHeight(), imageType);
        paintInto (image, layers);

        Result r;
        r.minMs = std::numeric_limits<double>::max();
        double total = 0.0;

        for (int i = 0; i < frames; ++i)
        {
            const int sign = (i % 2 == 0) ? 1 : -1;
            const auto start = juce::Time::getHighResolutionTicks();
            timeline.scrollTo (timeline.getScrollPx() + sign * dxPx, timeline.getScrollY() + sign * dy);
            paintInto (image, layers);
            accumulate (r, total, elapsedMsSince (start));
        }

        r.avgMs = frames > 0 ? total / (double) frames : 0.0;
        return r;
    }

    /** Mirrors Timeline::mouseDrag in DragMode::move: every mouse event moves the
        clip in the live Edit, then repaints the union of the clip's old and new
        area. The two halves are timed separately so the report shows whether
        input delay comes from the model update or from the repaint after it. */
    struct DragResult
    {
        Result modelUpdate, repaint, total;
    };

    DragResult timeClipDrag (Timeline& timeline, tracktion::Clip& clip,
                             int width, int height, int frames, const juce::ImageType& imageType)
    {
        auto image = makeImage (width, height, imageType);
        const double originalStart = clip.getPosition().getStart().inSeconds();

        DragResult r;
        for (auto* res : { &r.modelUpdate, &r.repaint, &r.total })
            res->minMs = std::numeric_limits<double>::max();

        double modelTotal = 0.0, paintTotal = 0.0, allTotal = 0.0;

        for (int i = 0; i < frames; ++i)
        {
            // Sweep back and forth over ~2 s, like a user nudging a clip around.
            const double offset = 0.01 * (double) ((i % 200) < 100 ? (i % 100) : 100 - (i % 100));

            const auto oldArea = timeline.getClipPaintBounds (clip);

            const auto start = juce::Time::getHighResolutionTicks();
            clip.setStart (tracktion::TimePosition::fromSeconds (originalStart + offset), false, true);
            const double modelMs = elapsedMsSince (start);

            const auto paintStart = juce::Time::getHighResolutionTicks();
            paintInto (image, timeline, oldArea.getUnion (timeline.getClipPaintBounds (clip)));
            const double paintMs = elapsedMsSince (paintStart);

            accumulate (r.modelUpdate, modelTotal, modelMs);
            accumulate (r.repaint, paintTotal, paintMs);
            accumulate (r.total, allTotal, modelMs + paintMs);
        }

        clip.setStart (tracktion::TimePosition::fromSeconds (originalStart), false, true);

        if (frames > 0)
        {
            r.modelUpdate.avgMs = modelTotal / (double) frames;
            r.repaint.avgMs     = paintTotal / (double) frames;
            r.total.avgMs       = allTotal   / (double) frames;
        }

        return r;
    }

    // One display frame at 60 Hz: the target for anything that answers input
    // or animates (playhead, meters, drags).
    constexpr double kFrameBudgetMs = 1000.0 / 60.0;

    // The renderer being measured, which prefixes each timing's baseline name.
    juce::String gRendererName;

    void report (const juce::String& label, const Result& r)
    {
        BenchBaseline::record (gRendererName + ": " + label, r.avgMs, "ms");

        std::cout << label.paddedRight (' ', 30)
                  << juce::String (r.avgMs, 3).paddedLeft (' ', 9) << " ms avg"
                  << juce::String (r.minMs, 3).paddedLeft (' ', 9) << " ms min"
                  << juce::String (r.maxMs, 3).paddedLeft (' ', 9) << " ms max"
                  << juce::String (100.0 * r.avgMs / kFrameBudgetMs, 1).paddedLeft (' ', 9) << " % of 60 Hz frame"
                  << std::endl;
    }

    struct Renderer
    {
        juce::String name;
        std::unique_ptr<juce::ImageType> type;
    };

    /** "native" is what JUCE 8 uses for windows on Windows (Direct2D, so the GPU
        or its WARP software fallback); "software" is JUCE's CPU rasteriser, the
        candidate for machines where Direct2D is slow. */
    std::vector<Renderer> renderersFromArgs (const juce::String& arg)
    {
        std::vector<Renderer> list;
        const bool both = arg.isEmpty() || arg == "both";

        if (both || arg == "native")
            list.push_back ({ "native", std::make_unique<juce::NativeImageType>() });

        if (both || arg == "software")
            list.push_back ({ "software", std::make_unique<juce::SoftwareImageType>() });

        return list;
    }

    /** A mouse event at the middle of `c`, with `mods` held. */
    juce::MouseEvent eventAtCentre (juce::Component& c, juce::ModifierKeys mods = {})
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto pos = c.getLocalBounds().getCentre().toFloat();
        return juce::MouseEvent (source, pos, mods, juce::MouseInputSource::defaultPressure,
                                 juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                 juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                 &c, &c, now, pos, now, 0, false);
    }

    /** Sends one mouse-wheel (or trackpad swipe) event to the middle of `c`. */
    void wheel (juce::Component& c, float deltaY, float deltaX = 0.0f, juce::ModifierKeys mods = {})
    {
        juce::MouseWheelDetails details;
        details.deltaX = deltaX;
        details.deltaY = deltaY;
        details.isReversed = false;
        details.isSmooth = false;
        details.isInertial = false;
        c.mouseWheelMove (eventAtCentre (c, mods), details);
    }

    /** A dense MIDI clip open in the Piano Roll: `numNotes` notes between C2
        and C6 and `numCC` CC1 events over 64 bars, scrolled so the notes fill
        the view. It sits on a MIDI track of its own, deleted again afterwards,
        so the Timeline and Mixer scenarios measure the same project with or
        without it. */
    struct PianoRollScene
    {
        PianoRollScene (AudioEngineManager& ae, ProjectData& pd, int numNotes, int numCC, int width, int height)
            : audioEngine (ae)
        {
            namespace te = tracktion;
            track = ae.addMidiTrack();
            if (track == nullptr)
                return;

            constexpr double beats = 64.0 * 4.0;
            auto& tempo = ae.getEdit().tempoSequence;
            clip = track->insertMIDIClip ({ te::TimePosition(), tempo.toTime (te::BeatPosition::fromBeats (beats)) }, nullptr);
            if (clip == nullptr)
                return;

            auto& seq = clip->getSequence();
            juce::Random rng (42);   // the same clip every run
            for (int i = 0; i < numNotes; ++i)
                seq.addNote (36 + rng.nextInt (49), te::BeatPosition::fromBeats (beats * i / numNotes),
                             te::BeatDuration::fromBeats (0.25 * (1 + rng.nextInt (4))), 40 + rng.nextInt (88), 0, nullptr);
            for (int i = 0; i < numCC; ++i)
                seq.addControllerEvent (te::BeatPosition::fromBeats (beats * i / numCC), 1, rng.nextInt (128) << 7, nullptr);

            editor = std::make_unique<PianoRollEditor> (*clip, ae.getEdit(), pd, ae);
            editor->setBounds (0, 0, width, height);
            host.setBounds (0, 0, width, height);
            host.addAndMakeVisible (*editor);
            wheel (*editor, 18.0f);   // from near C1, where it opens, up to C6 at the top
        }

        ~PianoRollScene()
        {
            editor.reset();
            if (track != nullptr)
                audioEngine.deleteTrack (track);
        }

        bool isReady() const   { return editor != nullptr; }

        /** Presses whatever key Select All Notes is bound to, through the
            editor's own shortcut handling. Not a fixed Ctrl / Cmd + A: on
            macOS Ctrl and Cmd are different keys, and the binding says which. */
        bool selectAll()
        {
            return editor->keyPressed (audioEngine.getKeymap().get ("pianoRoll.selectAll"));
        }

        AudioEngineManager& audioEngine;
        tracktion::AudioTrack* track = nullptr;
        tracktion::MidiClip* clip = nullptr;
        // The editor's parent, as in the app: painting it draws the editor
        // from its cached layer, with the playhead over it.
        juce::Component host;
        std::unique_ptr<PianoRollEditor> editor;
    };
}

/** The user manual's chapter on Aerion's own plugins, from the same text as the
    help in their windows, with the pictures just taken. */
static juce::String pluginChapter (const juce::File& pictures)
{
    auto esc = [] (const juce::String& s) { return s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;"); };
    juce::String h, index;
    for (auto& info : Devices::all())
        index << (index.isEmpty() ? "" : " &middot; ") << "<a href=\"#plugin-" << info.id << "\">" << info.name << "</a>" << (info.hasOwnName() ? " (" + juce::String (info.kind) + ")" : juce::String());
    h << "  <p>Jump to: " << index << "</p>\n";

    for (auto& info : Devices::all())
    {
        auto& help = Devices::helpFor (info.id);
        h << "\n  <h3 id=\"plugin-" << info.id << "\">" << info.name << (info.hasOwnName() ? " <small>" + juce::String (info.kind) + "</small>" : juce::String()) << "</h3>\n  <p>" << esc (help.what) << "</p>\n";
        juce::MemoryOutputStream jpeg;
        juce::JPEGImageFormat format;
        format.setQuality (0.85f);
        const auto image = juce::ImageFileFormat::loadFrom (pictures.getChildFile (juce::String (info.id) + ".png"));
        if (image.isValid() && format.writeImageToStream (image.convertedToFormat (juce::Image::RGB), jpeg))
            h << "  <figure class=\"plugin-shot\"><img alt=\"The " << info.name << " window\" width=\"" << image.getWidth() << "\" height=\"" << image.getHeight()
              << "\" src=\"data:image/jpeg;base64," << juce::Base64::toBase64 (jpeg.getData(), jpeg.getDataSize()) << "\"></figure>\n";
        h << "  <ol>\n";
        for (auto* s : help.steps) h << "    <li>" << esc (s) << "</li>\n";
        h << "  </ol>\n";
        if (! help.recipes.empty())
        {
            h << "  <p><strong>Try this</strong></p>\n  <ul>\n";
            for (auto& r : help.recipes) h << "    <li><strong>" << esc (r.title) << ":</strong> " << esc (r.text) << "</li>\n";
            h << "  </ul>\n";
        }
        h << "  <div class=\"table-wrap\"><table>\n    <thead><tr><th>Control</th><th>What it does</th></tr></thead>\n    <tbody>\n";
        auto d = Devices::create (info.id);
        for (auto& c : help.controls)
        {
            const juce::String id (c.title);
            juce::String name;
            for (auto* p : d->getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && name.isEmpty())
                {
                    if (r->paramID == id) name = r->getName (64);
                    else if (id.startsWith ("*") && r->paramID.endsWith (id.substring (1)) && Devices::helpFor (info.id, r->paramID) == c.text)
                        name = r->getName (64).fromLastOccurrenceOf (" ", false, false);   // "Kick Level" stands for every Level
                }
            jassert (name.isNotEmpty());
            h << "      <tr><td>" << esc (name) << "</td><td class=\"wrap\">" << esc (c.text) << "</td></tr>\n";
        }
        h << "    </tbody>\n  </table></div>\n";
    }
    return h;
}

/** Puts the chapter between its two marks in the manual. */
static bool updateManual (const juce::File& manual, const juce::File& pictures)
{
    const juce::String from ("<!-- plugins: written by AerionBench -->"), to ("<!-- plugins: end -->");
    const auto text = manual.loadFileAsString();
    if (! text.contains (from) || ! text.contains (to)) { std::cerr << "no place for the plugins in " << manual.getFullPathName() << std::endl; return false; }
    const auto chapter = pluginChapter (pictures).replace ("\n", "\r\n");
    return manual.replaceWithText (text.upToFirstOccurrenceOf (from, true, false) + "\r\n" + chapter + "  " + text.fromFirstOccurrenceOf (to, true, false), false, false, nullptr);
}

static int runDeviceBenchmark (const juce::File& dir, const juce::String& manual)
{
    dir.createDirectory();
    MetalLookAndFeel laf;
    juce::LookAndFeel::setDefaultLookAndFeel (&laf);

    for (auto& info : Devices::all())
    {
        constexpr double rate = 48000.0;
        constexpr int block = 128, blocks = 48000 * 8 / block;
        auto d = Devices::create (info.id);
        if (juce::String (info.id) == "synth")
            d->setCurrentProgram (4);   // seven voices a note: the heaviest preset
        if (juce::String (info.id) == "sampler")
        {
            const auto file = dir.getChildFile ("tone.wav");
            juce::AudioBuffer<float> tone (2, 48000 * 4);
            for (int i = 0; i < tone.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    tone.setSample (c, i, 0.6f * std::exp ((float) i / -60000.0f) * std::sin ((float) i * 0.03f) * (1.0f + 0.3f * std::sin ((float) i * 0.0004f)));
            file.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), rate, 2, 16, {}, 0));
            w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
            w.reset();
            d->setMediaFile (file);
        }

        d->setRateAndBufferSizeDetails (rate, block);
        d->prepareToPlay (rate, block);
        juce::Random random (1);
        juce::AudioBuffer<float> b (juce::jmax (d->getTotalNumInputChannels(), 2), block);
        double busy = 0, worst = 0;
        for (int i = 0; i < blocks; ++i)
        {
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int n = 0; n < block; ++n)
                    b.setSample (c, n, 0.4f * (2.0f * random.nextFloat() - 1.0f));
            juce::MidiBuffer midi;
            if (juce::String (info.id) == "piano")   // the pedal down, and 64 notes ringing
            {
                if (i == 0) { midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0); d->setNonRealtime (true); }   // waits for its recordings
                else        d->setNonRealtime (false);
                if (i % 375 < 64) midi.addEvent (juce::MidiMessage::noteOn (1, 24 + i % 375, 0.8f), 0);
            }
            else if (info.instrument && i % 375 == 0)
                for (int k = 0; k < 8; ++k)
                    midi.addEvent (juce::MidiMessage::noteOn (1, juce::String (info.id) == "drums" ? 36 + k * 2 : 48 + k * 3, 0.8f), 0);
            const auto start = juce::Time::getHighResolutionTicks();
            d->processBlock (b, midi);
            const double seconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
            if (d->isNonRealtime()) continue;
            busy += seconds; worst = juce::jmax (worst, seconds);
        }
        const double length = block / rate;
        std::cout << juce::String (info.name).paddedRight (' ', 20) << juce::String (100.0 * busy / (blocks * length), 2).paddedLeft (' ', 7)
                  << " %   longest block " << juce::String (100.0 * worst / length, 1) << " %" << std::endl;

        if (auto* m = dynamic_cast<Devices::Mastering*> (d.get()))   // it has listened to something like a song
        {
            m->startListening();
            float slow[2] {};
            for (int i = 0; i < 48000 * 21 / block; ++i)
            {
                for (int n = 0; n < block; ++n)
                {
                    const int at = i * block + n;
                    const float hit = std::exp (-(float) (at % 24000) / 4000.0f), middle = 2.0f * random.nextFloat() - 1.0f;
                    float chord = 0;
                    for (float hz : { 55.0f, 110.0f, 165.0f, 220.0f, 330.0f, 440.0f }) chord += 0.03f * std::sin (juce::MathConstants<float>::twoPi * hz * (float) (at % 48000) / 48000.0f);
                    for (int c = 0; c < 2; ++c)
                    {
                        const float white = 0.8f * middle + 0.2f * (2.0f * random.nextFloat() - 1.0f);
                        slow[c] += 0.06f * (white - slow[c]);
                        b.setSample (c, n, 0.4f * chord + (0.15f + 0.85f * hit) * (0.5f * slow[c] + 0.05f * white));
                    }
                }
                juce::MidiBuffer none;
                d->processBlock (b, none);
            }
            const auto start = juce::Time::getMillisecondCounter();
            pumpMessages (100);
            while (m->getPhase() != Devices::Mastering::Phase::idle && juce::Time::getMillisecondCounter() - start < 60000) pumpMessages (50);
            std::cout << "  worked out its settings in " << (juce::Time::getMillisecondCounter() - start) << " ms" << std::endl;
        }

        if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
        {
            pumpMessages (300);
            if (juce::String (info.id) == "soundscape")   // its instruments load in the background
                for (int i = 0; i < 30; ++i) { juce::MidiBuffer none; d->processBlock (b, none); pumpMessages (100); }
            for (int i = 0; i < 20 && juce::String (info.id) != "mastering"; ++i)   // some sound for the pictures to show
            {
                for (int k = 0; k < 40; ++k)
                {
                    for (int c = 0; c < b.getNumChannels(); ++c)
                        for (int n = 0; n < block; ++n)
                            b.setSample (c, n, 0.5f * std::exp (-0.02f * (float) (k % 40)) * (2.0f * random.nextFloat() - 1.0f) * (i % 4 == 0 ? 1.0f : 0.3f));
                    juce::MidiBuffer none;
                    d->processBlock (b, none);
                }
            }
            pumpMessages (100);
            writeSnapshot (*editor, 1.0f, dir.getChildFile (juce::String (info.id) + ".png"));
        }
        if (juce::String (info.id) == "drums")
            for (int kit : { 1, 2 })
            {
                auto* p = d->findParameter ("kit");
                p->setValueNotifyingHost (p->convertTo0to1 ((float) kit));
                if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
                    writeSnapshot (*editor, 1.0f, dir.getChildFile (kit == 1 ? "drums-metal.png" : "drums-electronic.png"));
            }
        if (juce::String (info.id) == "celtic")   // every instrument, with a note sounding
        {
            auto* p = d->findParameter ("kind"); const float was = p->getValue();
            for (int kind = 1; kind < Devices::Celtic::numKinds; ++kind)
            {
                p->setValueNotifyingHost (p->convertTo0to1 ((float) kind));
                if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
                {
                    const int note = kind == Devices::Celtic::drum ? 48 : kind == Devices::Celtic::whistle ? 79 : 67;
                    juce::MidiBuffer on, off; on.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0); d->processBlock (b, on);
                    writeSnapshot (*editor, 1.0f, dir.getChildFile (("celtic-" + p->getCurrentValueAsText() + ".png").toLowerCase().replaceCharacter (' ', '-')));
                    off.addEvent (juce::MidiMessage::noteOff (1, note), 0); d->processBlock (b, off);
                }
            }
            p->setValueNotifyingHost (was);
        }
        if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
        {
            std::vector<juce::Component*> parts { editor.get() };
            for (size_t i = 0; i < parts.size(); ++i)
            {
                for (auto* c : parts[i]->getChildren()) parts.push_back (c);
                if (auto* t = dynamic_cast<juce::Button*> (parts[i])) if (t->getTitle() == "Help" && t->onClick) { t->onClick(); break; }
            }
            writeSnapshot (*editor, 1.0f, dir.getChildFile (juce::String (info.id) + "-help.png"));
        }
        // The page of patterns, with one playing.
        if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
        {
            std::vector<juce::Component*> parts { editor.get() }; juce::TextButton* library = nullptr;
            for (size_t i = 0; i < parts.size(); ++i)
            {
                for (auto* c : parts[i]->getChildren()) parts.push_back (c);
                if (auto* t = dynamic_cast<juce::TextButton*> (parts[i])) if (t->getButtonText() == "Beats" || t->getButtonText() == "Riffs" || t->getButtonText() == "Journeys") library = t;
            }
            if (library != nullptr)
            {
                library->setToggleState (true, juce::sendNotificationSync);
                parts.assign (1, editor.get()); int lists = 0;
                for (size_t i = 0; i < parts.size(); ++i)
                {
                    for (auto* c : parts[i]->getChildren()) parts.push_back (c);
                    if (auto* l = dynamic_cast<juce::ListBox*> (parts[i])) if (++lists <= 2) l->selectRow (juce::jmin (2, l->getListBoxModel()->getNumRows() - 1));
                }
                pumpMessages (100);
                juce::MidiBuffer none; for (int i = 0; i < 60; ++i) d->processBlock (b, none);
                writeSnapshot (*editor, 1.0f, dir.getChildFile (juce::String (info.id) + "-riffs.png"));
            }
        }
        d->showsEverything = true;
        if (std::unique_ptr<juce::AudioProcessorEditor> editor { d->createEditorIfNeeded() })
            writeSnapshot (*editor, 1.0f, dir.getChildFile (juce::String (info.id) + "-more.png"));
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return manual.isEmpty() || updateManual (juce::File::getCurrentWorkingDirectory().getChildFile (manual), dir) ? 0 : 1;
}

#include "MakePianoSounds.h"
#include "PluginWindowCheck.h"
#include "SuitePluginCheck.h"
#include "SuiteDemo.h"
#include "MemoryCheck.h"
#include "LargeProjectCheck.h"
#include "LiveRecordingCheck.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    // A crash in a tool run from scripts is otherwise just an exit code.
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::cerr << "AerionBench crashed:\n" << juce::SystemStats::getStackBacktrace() << std::endl;
    });

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String (argv[i]));

    if (args.contains ("--audio"))
        return BenchBaseline::finish (args, runAudioBenchmark (args));

    // --make-sounds=<sources>,<output>: the recorded sounds of the Aetheris Suite.
    if (auto folders = juce::StringArray::fromTokens (stringArg (args, "--make-sounds"), ",", {}); folders.size() == 2)
        return MakeSounds::run (juce::File::getCurrentWorkingDirectory().getChildFile (folders[0]), juce::File::getCurrentWorkingDirectory().getChildFile (folders[1]));
    if (auto folders = juce::StringArray::fromTokens (stringArg (args, "--make-folk-sounds"), ",", {}); folders.size() >= 2)   // only the folk ones (or those whose name begins with a third word), into a folder that has the others
        return MakeSounds::runFolk (juce::File::getCurrentWorkingDirectory().getChildFile (folders[0]), juce::File::getCurrentWorkingDirectory().getChildFile (folders[1]), folders[2]);

    if (auto folders = juce::StringArray::fromTokens (stringArg (args, "--make-guitar-sounds"), ",", {}); folders.size() == 2)
        return MakeSounds::runGuitar (juce::File::getCurrentWorkingDirectory().getChildFile (folders[0]), juce::File::getCurrentWorkingDirectory().getChildFile (folders[1]));
    if (args.contains ("--tails"))
        return SuiteDemo::drumTails();
    if (auto what = stringArg (args, "--play-drums"); what.isNotEmpty())
        return SuiteDemo::playDrums (juce::File (what.upToFirstOccurrenceOf (",", false, false)), juce::File (what.fromFirstOccurrenceOf (",", false, false)));
    if (auto folder = stringArg (args, "--demo-guitar"); folder.isNotEmpty())
        return SuiteDemo::runGuitar (juce::File::getCurrentWorkingDirectory().getChildFile (folder));

    if (auto folder = stringArg (args, "--demo-piano"); folder.isNotEmpty())
        return SuiteDemo::runPiano (juce::File::getCurrentWorkingDirectory().getChildFile (folder));
    if (auto folder = stringArg (args, "--demo-folk"); folder.isNotEmpty())
        return SuiteDemo::runFolkTunes (juce::File::getCurrentWorkingDirectory().getChildFile (folder));
    if (auto folder = stringArg (args, "--demo-war"); folder.isNotEmpty())
        return SuiteDemo::runWar (juce::File::getCurrentWorkingDirectory().getChildFile (folder));
    if (auto folder = stringArg (args, "--demo-worlds"); folder.isNotEmpty())
        return SuiteDemo::runWorlds (juce::File::getCurrentWorkingDirectory().getChildFile (folder));
    // --demo=<folder>: short pieces played by its instruments.
    if (auto folder = stringArg (args, "--demo"); folder.isNotEmpty())
        return SuiteDemo::run (juce::File::getCurrentWorkingDirectory().getChildFile (folder));

    // --measure-music=<folder>: every song in it, a folder for each style, as the
    // mastering plugin hears it. Tools/Mastering/train_styles.py learns from this.
    if (auto folder = stringArg (args, "--measure-music"); folder.isNotEmpty())
    {
        const auto files = juce::File::getCurrentWorkingDirectory().getChildFile (folder).findChildFiles (juce::File::findFiles, true, "*.flac;*.wav;*.mp3");
        std::vector<juce::String> lines ((size_t) files.size());
        std::atomic<int> next { 0 };
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
            threads.emplace_back ([&]
            {
                for (int i; (i = next++) < files.size();)
                {
                    juce::String error;
                    const auto p = Devices::Master::measure (files[i], error);
                    if (! p.known) continue;
                    juce::StringArray n { files[i].getParentDirectory().getFileName(), files[i].getFileNameWithoutExtension(), juce::String (p.lufs, 3) };
                    auto add = [&n] (const auto& values) { for (auto v : values) n.add (juce::String (v, 4)); };
                    add (p.tone); add (p.width); add (p.punch); add (p.traits);
                    lines[(size_t) i] = n.joinIntoString (",");
                }
            });
        for (auto& t : threads) t.join();
        for (auto& l : lines) if (l.isNotEmpty()) std::cout << l << std::endl;
        return 0;
    }
    // --check-mastering=<folder>,<part>,<parts>: finished songs through the whole
    // mastering plugin, as they are and with their tone spoilt. How close to the
    // finished song does it come?
    if (const auto what = juce::StringArray::fromTokens (stringArg (args, "--check-mastering"), ",", {}); what.size() == 3)
    {
        using namespace Devices;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto files = juce::File::getCurrentWorkingDirectory().getChildFile (what[0]).findChildFiles (juce::File::findFiles, true, "*.flac;*.wav;*.mp3");
        files.sort();
        for (int i = what[1].getIntValue(); i < files.size(); i += juce::jmax (1, what[2].getIntValue()))
        {
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (files[i]));
            if (reader == nullptr) continue;
            const double rate = reader->sampleRate;
            juce::AudioBuffer<float> song (2, (int) juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 20)));
            reader->read (&song, 0, song.getNumSamples(), 0, true, true);
            song.applyGain (0.4f);
            const auto finished = Master::measure (song, rate);
            if (! finished.known) continue;
            juce::Random random (i);
            for (const bool spoilt : { false, true })
            {
                auto in = song;
                if (spoilt)
                {
                    const float tilt = (random.nextBool() ? 1.0f : -1.0f) * (2.0f + 3.0f * random.nextFloat());
                    for (int c = 0; c < 2; ++c)
                    {
                        Svf a, b;
                        const auto low = Svf::Coefficients::make (Svf::Type::lowShelf, rate, 200, 0.5, tilt), high = Svf::Coefficients::make (Svf::Type::highShelf, rate, 3000, 0.5, -tilt);
                        for (int n = 0; n < in.getNumSamples(); ++n) in.setSample (c, n, b.process (a.process (in.getSample (c, n), low), high));
                    }
                }
                const auto before = Master::measure (in, rate);
                Mastering m;
                m.setRateAndBufferSizeDetails (rate, 512);
                m.prepareToPlay (rate, 512);
                auto play = [&] (juce::AudioBuffer<float>& audio)
                {
                    juce::MidiBuffer none;
                    for (int at = 0; at + 512 <= audio.getNumSamples(); at += 512) { juce::AudioBuffer<float> part (audio.getArrayOfWritePointers(), 2, at, 512); m.processBlock (part, none); }
                };
                m.startListening();
                auto heard = in;
                play (heard);
                m.stopListening();
                while (m.getPhase() != Mastering::Phase::idle) pumpMessages (20);
                m.reset();
                auto out = in;
                play (out);
                const auto after = Master::measure (out, rate);
                float was = 0, is = 0, punchWas = 0, punchIs = 0;
                for (size_t t = 1; t <= 8; ++t) { was += std::abs (before.tone[t] - finished.tone[t]) / 8; is += std::abs (after.tone[t] - finished.tone[t]) / 8; }
                for (size_t b = 0; b < Master::kBands; ++b) { punchWas += before.punch[b] / 4; punchIs += after.punch[b] / 4; }
                Aerion::LoudnessAnalyser peaks;
                peaks.prepare (rate, 2);
                peaks.process (out.getArrayOfReadPointers(), 2, out.getNumSamples());
                std::cout << (spoilt ? "spoilt," : "finished,") << files[i].getParentDirectory().getFileName() << "," << Master::styleNames()[m.getGuess()] << "," << was << "," << is << ","
                          << punchWas << "," << punchIs << "," << after.lufs << "," << gainToDb (peaks.getAndResetTruePeak()) << std::endl;
            }
        }
        return 0;
    }
    if (auto folder = stringArg (args, "--suite-plugins"); folder.isNotEmpty())
        return SuitePluginCheck::run (juce::File::getCurrentWorkingDirectory().getChildFile (folder), {});
    if (auto what = juce::StringArray::fromTokens (stringArg (args, "--plugin-window"), ",", {}); what.size() >= 2)
    {
        const juce::ScopedValueSetter<juce::File> elsewhere (Devices::UserPresets::otherFolder, juce::File (what[1]).getChildFile ("presets"));
        return PluginWindowCheck::run (juce::File (what[0]), juce::File (what[1]), what.size() > 2 ? juce::File (what[2]) : juce::File());
    }
   #if JUCE_LINUX
    if (auto file = stringArg (args, "--plugin-lost"); file.isNotEmpty())
        return PluginWindowCheck::runLost (file);
   #endif
    if (auto file = stringArg (args, "--plugin-editor"); file.isNotEmpty())
        return PluginWindowCheck::runEditor (file);
    if (auto project = stringArg (args, "--memory"); project.isNotEmpty())
        return MemoryCheck::run (project);
    if (auto project = stringArg (args, "--previews"); project.isNotEmpty())
        return MemoryCheck::runPreviews (project);

    // --devices=<folder>: Aerion's own plugins, a picture of each and the share
    // of one CPU core it uses (128 samples at 48 kHz; instruments play 8 notes).
    // --manual=<file> also writes their chapter into the user manual.
    // --own-presets: the user's presets for Aerion's plugins, as the plugins read them.
    if (args.contains ("--pitch-time"))
    {
        // How long a three-minute voice takes to analyse and to render, every note of it changed.
        using namespace Aerion::AI;
        constexpr double rate = 44100, length = 180;
        juce::AudioBuffer<float> sung (1, (int) (rate * length));
        double phase = 0;
        for (int i = 0; i < sung.getNumSamples(); ++i)
        {
            const double t = i / rate, within = std::fmod (t, 0.5);
            const double midi = 57 + ((int) (t / 0.5) * 5) % 12 + 0.3 * std::sin (t * 34.0);
            phase += 440.0 * std::pow (2.0, (midi - 69) / 12) / rate;
            double x = 0;
            for (int k = 1; k <= 12; ++k) x += std::sin (phase * k * juce::MathConstants<double>::twoPi) / k;
            sung.setSample (0, i, (float) (within < 0.44 ? 0.2 * x * juce::jmin (1.0, within * 60, (0.44 - within) * 60) : 0));
        }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto curve = PitchTracker::track (sung, rate);
        auto notes = PitchTracker::findNotes (curve);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        for (auto& n : notes) n.shift = 2.0f;
        const auto out = PitchTracker::render (sung, rate, curve, notes);
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        std::cout << "180 s: " << notes.size() << " notes, analysis " << juce::String ((t1 - t0) / 1000, 2) << " s, render " << juce::String ((t2 - t1) / 1000, 2) << " s, "
                  << out.getNumSamples() << " samples" << std::endl;
        return 0;
    }
    for (auto& a : args)
        if (a == "--large" || a.startsWith ("--large="))
            return LargeProjectCheck::run (a.fromFirstOccurrenceOf ("=", false, false));
    for (auto& a : args)
        if (a == "--live-recording" || a.startsWith ("--live-recording="))
            return LiveRecordingCheck::run (a.fromFirstOccurrenceOf ("=", false, false));

    if (args.contains ("--own-presets"))
    {
        for (auto& info : Devices::all())
        {
            const auto device = Devices::create (info.id);
            const int builtIn = 1 + (int) device->getPresets().size();
            for (int i = builtIn; i < device->getNumPrograms(); ++i)
            {
                device->setCurrentProgram (i);
                std::cout << info.name << " | " << device->getProgramName (i) << " |";
                for (auto& s : device->getSections()) for (auto* p : s.parameters)
                    if (std::abs (p->getValue() - p->getDefaultValue()) > 1.0e-5f) std::cout << " " << p->getName (40) << " = " << p->getCurrentValueAsText() << ";";
                std::cout << std::endl;
            }
        }
        return 0;
    }
    for (auto& arg : args)
        if (arg == "--plugin-keys" || arg.startsWith ("--plugin-keys="))
            return runKeyGrabCheck (arg.fromFirstOccurrenceOf ("=", false, false));
    for (auto& arg : args)
        if (arg == "--file-drag" || arg.startsWith ("--file-drag="))
            return runFileDragCheck (juce::StringArray::fromTokens (arg.fromFirstOccurrenceOf ("=", false, false), ",", {}));
    if (auto folder = stringArg (args, "--devices"); folder.isNotEmpty())
        return runDeviceBenchmark (juce::File::getCurrentWorkingDirectory().getChildFile (folder), stringArg (args, "--manual"));

    // --show-window: Audio > Local AI Models as a real window on the desktop
    // for a few seconds, to look at (or capture) its frame as Windows draws it.
    if (args.contains ("--show-window"))
    {
        MetalLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        {
            Aerion::AI::ModelRegistry registry;
            ModelManagerWindow window (registry, {});
            pumpMessages (6000);
        }
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        return 0;
    }

    // Flat fills instead of decorative gradients, as View -> Lightweight UI does.
    Theme::lightweightUi() = args.contains ("--lightweight");

    if (auto scaleArg = stringArg (args, "--scale"); scaleArg.isNotEmpty())
        gScale = juce::jlimit (0.5f, 4.0f, scaleArg.getFloatValue());

    const int numTracks    = intArg (args, "--tracks", 32);
    const int clipsPerTrack = intArg (args, "--clips",  20);
    const int frames       = intArg (args, "--frames", 200);
    juce::String themeArg;
    for (auto& a : args)
        if (a.startsWith ("--theme=")) themeArg = a.fromFirstOccurrenceOf ("=", false, false).unquoted();
    if (const auto name = themeArg; name.isNotEmpty())
        if (const auto theme = Theme::findTheme (name))
        {
            Theme::setColours (*theme);
            std::cout << "theme: " << name << std::endl;
        }
    const int width        = intArg (args, "--width",  1920);
    const int height       = intArg (args, "--height", 1080);
    const int numNotes     = intArg (args, "--notes",  2000);
    const int numCC        = intArg (args, "--cc",     1000);
    const int pianoRollH   = intArg (args, "--pianoroll-height", 600);

    std::cout << "Aerion Timeline paint benchmark\n"
              << "  tracks=" << numTracks
              << " clips/track=" << clipsPerTrack
              << " frames=" << frames
              << " size=" << width << "x" << height
              << " scale=" << gScale << std::endl;

    AudioEngineManager audioEngine;
    ProjectData projectData;

    // Unsaved-changes tracking needs the message loop: deferred audio device
    // init and Tracktion's change listener both arrive through it, and edits are
    // only noticed through asynchronous undo-manager notifications, which stop
    // being delivered once the loop has been told to quit. So the checks run
    // inside the loop, two seconds into startup, and the loop stops afterwards.
    // This opens the audio device, which is why it lives here, not in AerionTests.
    int startupFailures = 0;
    if (args.contains ("--verify"))
    {
       #if JUCE_WINDOWS
        // A real panel window: maximise, minimise, close, and come back as it was.
        // Before the loop below: this pumps messages itself, which must not
        // happen inside a timer callback.
        {
            juce::PropertiesFile::Options options;
            options.millisecondsBeforeSaving = -1;
            const auto file = juce::File::createTempFile (".settings");
            juce::PropertiesFile settings (file, options);

            bool maximised = false, minimised = false, restored = false, closed = false, remembered = false, buttons = false;
            {
                auto window = std::make_unique<Aerion::PanelWindow> ("Bench", &settings, "bench.window");
                window->place (640, 360);
                buttons = window->getMinimiseButton() != nullptr && window->getMaximiseButton() != nullptr
                            && window->getCloseButton() != nullptr;
                window->onClose = [&] { window.reset(); closed = true; };

                window->setMinimised (true);
                minimised = pumpMessagesUntil ([&] { return window->isMinimised(); }, 2000);
                window->bringForward();
                restored = pumpMessagesUntil ([&] { return ! window->isMinimised(); }, 2000);
                // JUCE disables these while the window is not the active one, which
                // Windows may not let a test make it; a real click activates it first.
                window->getMaximiseButton()->setEnabled (true);
                window->getMaximiseButton()->triggerClick();
                maximised = pumpMessagesUntil ([&] { return window->isFullScreen(); }, 2000);
                window->getCloseButton()->setEnabled (true);
                window->getCloseButton()->triggerClick();
                pumpMessagesUntil ([&] { return closed; }, 2000);
            }
            {
                Aerion::PanelWindow again ("Bench", &settings, "bench.window");
                again.place (640, 360);
                remembered = pumpMessagesUntil ([&] { return again.isFullScreen(); }, 2000);
            }
            file.deleteFile();
            const bool ok = buttons && maximised && minimised && restored && closed && remembered;
            if (! ok)
                std::cout << "  panel window: min " << minimised << ", restore " << restored << ", max " << maximised
                          << ", close " << closed << ", reopens maximised " << remembered << std::endl;
            std::cout << "  " << juce::String ("panel window buttons").paddedRight (' ', 40) << (ok ? "ok" : "FAILED") << std::endl;
            startupFailures += ok ? 0 : 1;
        }
        startupFailures += runTitleBarCheck();
       #endif

        bool startupChecked = false;
        juce::Timer::callAfterDelay (2000, [&audioEngine, &startupFailures, &startupChecked]
        {
            auto check = [&startupFailures, &audioEngine] (const juce::String& name, bool ok)
            {
                std::cout << "  " << name.paddedRight (' ', 40) << (ok ? "ok" : "FAILED") << std::endl;
                // Failed once in about 40 runs and has not been reproduced since;
                // say what state the engine was in if it happens again.
                if (! ok)
                    std::cout << "    undo history: " << (audioEngine.getEdit().getUndoManager().canUndo() ? "yes" : "empty")
                              << ", audio devices: " << (audioEngine.areAudioDevicesConnected() ? "open" : "not open")
                              << std::endl;
                startupFailures += ok ? 0 : 1;
            };

            // Deliver pending undo-manager notifications now instead of waiting
            // for the loop to get to them.
            auto flush = [&audioEngine] { audioEngine.getEdit().getUndoManager().dispatchPendingMessages(); };

            check ("fresh project after startup is saved", ! audioEngine.hasUnsavedEdits());

            auto* track = audioEngine.addAudioTrack();
            flush();
            check ("adding a track marks it unsaved", audioEngine.hasUnsavedEdits());

            audioEngine.markEditSaved();
            check ("saving marks it saved", ! audioEngine.hasUnsavedEdits());

            // A direct Edit change, as a Timeline clip drag makes, bypasses
            // AudioEngineManager's broadcasts but must still count.
            auto clipFile = createScratchAudioFile (1.0);
            if (auto* clip = audioEngine.insertAudioClipOnTrack (track, clipFile, 0.0))
            {
                flush();
                audioEngine.markEditSaved();
                clip->setStart (tracktion::TimePosition::fromSeconds (2.0), false, true);
                flush();
                check ("moving a clip marks it unsaved", audioEngine.hasUnsavedEdits());
            }

            audioEngine.deleteTrack (track);
            flush();
            audioEngine.markEditSaved();

            // A Piano Roll follows its clip: it stays open when the track is
            // moved, and is told when the track, or the folder it is in, goes.
            // Heap state: the last looks happen in later messages.
            {
                namespace te = tracktion;
                struct Watched { int gone = 0; std::unique_ptr<PianoRollClipWatch> watch; };
                auto direct = std::make_shared<Watched>(), inFolder = std::make_shared<Watched>(), moved = std::make_shared<Watched>();
                auto addWatched = [&audioEngine] (std::shared_ptr<Watched> w)
                {
                    auto* t = audioEngine.addMidiTrack();
                    auto clip = t->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (2.0) }, nullptr);
                    w->watch = std::make_unique<PianoRollClipWatch> (*clip, [p = w.get()] { ++p->gone; });
                    return t;
                };
                auto* a = addWatched (direct);
                auto* b = addWatched (inFolder);
                auto* c = addWatched (moved);
                auto* folder = audioEngine.addFolderTrack();
                audioEngine.moveTrackAfter (b, nullptr, folder);
                audioEngine.moveTrackAfter (c, nullptr, folder);
                audioEngine.moveTrackAfter (c, nullptr, nullptr);
                audioEngine.deleteTracks ({ a, folder });
                const auto movedID = c->itemID.toString();
                juce::Timer::callAfterDelay (200, [&startupFailures, &startupChecked, &audioEngine, direct, inFolder, moved, movedID]
                {
                    const bool ok = direct->gone == 1 && inFolder->gone == 1 && moved->gone == 0;
                    std::cout << "  " << juce::String ("Piano Roll closes with its track").paddedRight (' ', 40) << (ok ? "ok" : "FAILED") << std::endl;
                    if (! ok)
                        std::cout << "    told: " << direct->gone << ", " << inFolder->gone << ", " << moved->gone << std::endl;
                    startupFailures += ok ? 0 : 1;
                    direct->watch.reset(); inFolder->watch.reset(); moved->watch.reset();
                    audioEngine.deleteTrack (audioEngine.findTrackById (movedID));
                    audioEngine.getEdit().getUndoManager().dispatchPendingMessages();
                    audioEngine.markEditSaved();
                    startupChecked = true;
                });
            }
        });

        if (! pumpMessagesUntil ([&] { return startupChecked; }, 30000))
        {
            std::cout << "  startup checks FAILED: not done in 30 s" << std::endl;
            return 1;
        }
    }

    // --write-song=<file.aerion>: eight stems of three minutes, so quiet that nobody
    // hears them, with Stormcrest on the master; to watch the app itself play them.
    if (auto song = stringArg (args, "--write-song"); song.isNotEmpty())
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (song);
        const auto stems = file.getSiblingFile ("Stems");
        stems.createDirectory();
        juce::Random random (1);
        for (int s = 0; s < 8; ++s)
        {
            const auto wav = stems.getChildFile ("Stem " + juce::String (s + 1) + ".wav");
            juce::AudioBuffer<float> b (2, 44100 * 180);
            for (int i = 0; i < b.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample (c, i, 0.0004f * std::exp (-(float) (i % (9000 + 1500 * s)) / 5000.0f) * (2.0f * random.nextFloat() - 1.0f));
            wav.deleteFile();
            if (auto w = std::unique_ptr<juce::AudioFormatWriter> (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (wav), 44100.0, 2, 24, {}, 0)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            audioEngine.importAudioFileAtPosition (wav, 0.0);
        }
        for (auto& info : Devices::all())
            if (juce::String (info.id) == "mastering")
                audioEngine.addPluginToTrack (audioEngine.getEdit().getMasterTrack(), Devices::describe (info));
        ProjectData data;
        audioEngine.saveProject (file, &data);
        std::cout << (file.existsAsFile() ? "wrote " : "FAILED to write ") << file.getFullPathName() << std::endl;
        return file.existsAsFile() ? 0 : 1;
    }

    if (args.contains ("--verify"))      // here too: whole songs need a project without audio
        startupFailures += runScoreChecks (audioEngine, projectData, nullptr);

    auto sourceFile = createScratchAudioFile (2.0);
    if (! sourceFile.existsAsFile())
    {
        std::cout << "Could not create scratch audio file; aborting." << std::endl;
        return 1;
    }

    for (int t = 0; t < numTracks; ++t)
    {
        auto* track = audioEngine.addAudioTrack();
        if (track == nullptr)
            continue;

        for (int c = 0; c < clipsPerTrack; ++c)
            audioEngine.insertAudioClipOnTrack (track, sourceFile, c * 2.5);
    }

    projectData.syncWithEngine (audioEngine.getEdit());

    std::cout << "  built " << audioEngine.getAudioTracks().size() << " tracks, "
              << audioEngine.getAudioTracks().size() * clipsPerTrack << " clips" << std::endl;

    Timeline timeline (audioEngine, projectData);
    timeline.setBounds (0, 0, width, height);

    // The app's layering: the Timeline as a cached layer with the playhead
    // overlay above it, both children of one parent (MainComponent in the app).
    // Painting the Timeline directly, as the other scenarios do, bypasses the
    // cache and measures Timeline::paint itself.
    juce::Component layers;
    TimelinePlayheadOverlay playheadOverlay (timeline, audioEngine);
    layers.setBounds (0, 0, width, height);
    layers.addAndMakeVisible (timeline);
    layers.addAndMakeVisible (playheadOverlay);
    playheadOverlay.setBounds (0, 0, width, height);

    if (auto pngPath = stringArg (args, "--png"); pngPath.isNotEmpty())
    {
        const juce::File dest (pngPath);
        const bool ok = writeFullRepaintPng (timeline, width, height, dest);
        std::cout << (ok ? "  wrote " : "  FAILED to write ") << dest.getFullPathName() << std::endl;
    }

    // The docked console in the app is roughly this tall at 1080p.
    const int mixerHeight = intArg (args, "--mixer-height", 320);
    Mixer mixer (audioEngine, projectData);
    mixer.setBounds (0, 0, width, mixerHeight);

    // The playback region depends on the layout the Mixer records while
    // painting, just like in the app after its first paint.
    {
        juce::Image scratch (juce::Image::ARGB, width, mixerHeight, true, juce::SoftwareImageType());
        juce::Graphics g (scratch);
        mixer.paintEntireComponent (g, false);
    }
    // Same region Mixer::repaintStripMetersArea() invalidates on each playback tick.
    const auto mixerMeters = mixer.getPlaybackRepaintRegion();

    // Only the Score: its checks, with pictures into a folder, and of a Guitar Pro file if one is given.
    if (auto what = juce::StringArray::fromTokens (stringArg (args, "--score"), ",", {}); ! what.isEmpty())
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (what[0]);
        folder.createDirectory();
        return runScoreChecks (audioEngine, projectData, [&] (juce::Component& c, const juce::String& name) { writeSnapshot (c, 1.25f, folder.getChildFile (name + ".png")); },
                               what.size() > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (what[1]) : juce::File());
    }

    if (args.contains ("--verify"))
    {
        std::cout << "[verify the assistant]" << std::endl;
        startupFailures += runAssistantChecks (audioEngine, nullptr);
        startupFailures += runBrowserChecks (audioEngine, nullptr);
        startupFailures += runClipChecks (audioEngine);
        startupFailures += runScoreChecks (audioEngine, projectData, nullptr);
        startupFailures += runThemeChecks();
        startupFailures += runCustomiseChecks();
        startupFailures += runUpdaterChecks();
        startupFailures += runPitchChecks (audioEngine, nullptr);
        startupFailures += runMacroChecks (nullptr);

        // Manage Plugins redraws from its track all the time: deleting the track
        // under it crashed the withdrawn v0.6.0.
        {
            auto* t = audioEngine.addAudioTrack();
            juce::Component::SafePointer<juce::Component> window (new PluginManagerWindow (t, audioEngine));
            pumpMessages (300);
            const bool open = window != nullptr;
            audioEngine.deleteTrack (t);
            audioEngine.getUndoManager().clearUndoHistory();
            const bool closed = pumpMessagesUntil ([&] { return window == nullptr; }, 3000);
            std::cout << "  " << juce::String ("Manage Plugins closes with its track").paddedRight (' ', 48)
                      << (open && closed ? "ok" : "FAILED") << std::endl;
            startupFailures += open && closed ? 0 : 1;
            if (window != nullptr)
                delete window.getComponent();
        }

        std::cout << "[verify mixer faders follow the mouse]" << std::endl;
        juce::Array<tracktion::Track*> faderTracks;
        if (auto tracks = audioEngine.getAudioTracks(); ! tracks.isEmpty())
            faderTracks.add (tracks.getFirst());
        faderTracks.add (audioEngine.getMasterTrack());

        // Only the cap moves a fader, by as much as the mouse: a click on it
        // changes nothing, 40 px up must be louder, and a drag that starts
        // beside the cap does nothing. Each value is read after the
        // message loop has run for a while, so anything that writes the volume
        // back has had its chance.
        auto runLoopFor = [] (int ms)
        {
            pumpMessages (ms);
        };

        for (bool playing : { false, true })
        {
            if (playing) { audioEngine.play(); runLoopFor (300); }

            for (auto* t : faderTracks)
            {
                const auto area = mixer.getFaderArea (t);
                const float originalDb = audioEngine.getTrackVolumeDb (t);
                const auto cap = mixer.getFaderCapArea (t);
                const auto mid = cap.getCentre().toFloat();

                // A click on the cap leaves it where it is; a drag moves it by as much.
                dragMouse (mixer, mid, mid);
                runLoopFor (500);
                const float midDb = audioEngine.getTrackVolumeDb (t);
                dragMouse (mixer, mid, mid.translated (0.0f, -40.0f));
                runLoopFor (500);
                const float upDb = audioEngine.getTrackVolumeDb (t);

                // A drag that starts beside the cap does nothing.
                const auto beside = juce::Point<float> (mid.x, (float) (cap.getY() > area.getY() + 50 ? cap.getY() - 30 : cap.getBottom() + 30));
                dragMouse (mixer, beside, beside.translated (0.0f, 40.0f));
                runLoopFor (200);
                const float besideDb = audioEngine.getTrackVolumeDb (t);

                const bool ok = ! area.isEmpty() && std::abs (midDb - originalDb) < 0.01f && upDb > midDb + 1.0f
                             && std::abs (besideDb - upDb) < 0.01f;
                const juce::String name = juce::String (t->isMasterTrack() ? "master fader" : "track fader")
                                        + (playing ? ", playing" : ", stopped");
                std::cout << "  " << name.paddedRight (' ', 28) << (ok ? "ok" : "FAILED")
                          << " (" << midDb << " dB -> " << upDb << " dB)" << std::endl;
                startupFailures += ok ? 0 : 1;
                audioEngine.setTrackVolumeDb (t, originalDb);
            }

            if (playing) audioEngine.stop();
        }

        // A track whose volume has automation follows its curve on every block;
        // dragging its fader must still move it (the drag overrides the curve).
        if (auto tracks = audioEngine.getAudioTracks(); ! tracks.isEmpty())
        {
            auto* t = tracks.getFirst();
            auto* vol = audioEngine.getAutomationParam (t, AudioEngineManager::AutomationParamKind::Volume);
            auto& curve = vol->getCurve();
            const float originalDb = audioEngine.getTrackVolumeDb (t);
            const float minus20 = std::exp ((-20.0f - 6.0f) / 20.0f);
            curve.addPoint (tracktion::TimePosition::fromSeconds (0.0), minus20, 0.0f);
            curve.addPoint (tracktion::TimePosition::fromSeconds (600.0), minus20, 0.0f);

            audioEngine.play();
            runLoopFor (300);

            const auto mid = mixer.getFaderCapArea (t).getCentre().toFloat();
            dragMouse (mixer, mid, mid.translated (0.0f, -40.0f));
            runLoopFor (500);
            const float draggedDb = audioEngine.getTrackVolumeDb (t);
            const bool moved = draggedDb > -19.0f && audioEngine.isTrackAutomationOverridden (t);

            audioEngine.reenableTrackAutomation (t);
            runLoopFor (300);
            const float backDb = audioEngine.getTrackVolumeDb (t);
            const bool restored = std::abs (backDb + 20.0f) < 0.5f;
            audioEngine.stop();

            std::cout << "  " << juce::String ("automated track fader, playing").paddedRight (' ', 32)
                      << (moved ? "ok" : "FAILED") << " (" << draggedDb << " dB)" << std::endl;
            std::cout << "  " << juce::String ("re-enabled automation").paddedRight (' ', 32)
                      << (restored ? "ok" : "FAILED") << " (" << backDb << " dB)" << std::endl;
            startupFailures += (moved ? 0 : 1) + (restored ? 0 : 1);

            curve.clear();
            audioEngine.setTrackVolumeDb (t, originalDb);
        }

        // Dragging a lane's bottom edge in the header column resizes the
        // track, within its limits, and counts as a change to the project.
        // Every painted control has an accessible stand-in with a title and a
        // role, and the keyboard works it like the mouse does.
        std::cout << "[verify accessibility]" << std::endl;
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                startupFailures += ok ? 0 : 1;
            };

            auto allLabelled = [] (const Accessibility::ProxyPool& pool)
            {
                bool ok = pool.size() > 0;
                pool.forEach ([&] (Accessibility::Proxy& p)
                {
                    // Headless there is no window, so getAccessibilityHandler() returns
                    // nothing; build the handler a screen reader would get.
                    auto h = p.createAccessibilityHandler();
                    ok = ok && h != nullptr && p.getTitle().isNotEmpty()
                            && h->getRole() != juce::AccessibilityRole::unspecified;
                });
                return ok;
            };

            // The plugin search: every word must match, in name or maker.
            {
                juce::Array<juce::PluginDescription> plugins;
                for (auto [name, maker] : { std::pair { "Plate Reverb", "Zeta" }, { "Hall Reverb", "Alpha" }, { "Delay", "Alpha" } })
                {
                    juce::PluginDescription d;
                    d.name = name; d.manufacturerName = maker;
                    plugins.add (d);
                }
                const auto reverbs = Browser::filterPlugins (plugins, " REVERB ");
                const auto one = Browser::filterPlugins (plugins, "alpha rev");
                check ("plugin search", Browser::filterPlugins (plugins, {}).size() == 3
                                          && reverbs.size() == 2 && reverbs[0].name == "Hall Reverb"
                                          && one.size() == 1 && Browser::filterPlugins (plugins, "zeta delay").isEmpty(),
                       juce::String (reverbs.size()) + " of 3 for 'reverb'");
            }

            mixer.repaint();
            { juce::Image img (juce::Image::ARGB, mixer.getWidth(), mixer.getHeight(), true); juce::Graphics g (img); mixer.paintEntireComponent (g, false); }
            mixer.syncAccessibleControlsNow();
            check ("mixer controls labelled", allLabelled (mixer.getAccessibleControls()),
                   juce::String (mixer.getAccessibleControls().size()) + " controls");

            { juce::Image img (juce::Image::ARGB, timeline.getWidth(), timeline.getHeight(), true); juce::Graphics g (img); timeline.paintEntireComponent (g, false); }
            timeline.syncAccessibleControlsNow();
            check ("timeline header controls labelled", allLabelled (timeline.getAccessibleControls()),
                   juce::String (timeline.getAccessibleControls().size()) + " controls");

            Transport transportBar (audioEngine, projectData);
            transportBar.setSize (width, 56);
            check ("transport controls labelled", allLabelled (transportBar.getAccessibleControls()),
                   juce::String (transportBar.getAccessibleControls().size()) + " controls");
            check ("a click on the transport keeps Space for playback", transportBar.getWantsKeyboardFocus(), "takes focus itself");

            DAWToolbar toolbarBar;
            toolbarBar.setSize (width, 40);
            check ("toolbar controls labelled", allLabelled (toolbarBar.getAccessibleControls()),
                   juce::String (toolbarBar.getAccessibleControls().size()) + " controls");
            check ("a click on the insert bar keeps Space for playback", InsertRack (audioEngine).getWantsKeyboardFocus(), "takes focus itself");
            check ("a click on the toolbar keeps Space for playback", toolbarBar.getWantsKeyboardFocus(), "takes focus itself");

            if (auto tracks = audioEngine.getAudioTracks(); ! tracks.isEmpty())
            {
                auto* t = tracks.getFirst();
                const auto id = t->itemID.toString();

                if (auto* fader = mixer.getAccessibleControls().find (id + ":fader"))
                {
                    audioEngine.setTrackVolumeDb (t, -6.0f);
                    fader->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
                    const float db = audioEngine.getTrackVolumeDb (t);
                    check ("Up on a fader adds 0.5 dB", std::abs (db + 5.5f) < 0.05f, juce::String (db, 2) + " dB");
                    audioEngine.setTrackVolumeDb (t, 0.0f);
                }
                else check ("Up on a fader adds 0.5 dB", false, "no fader control");

                if (auto* mute = mixer.getAccessibleControls().find (id + ":mute"))
                {
                    const bool before = t->isMuted (false);
                    mute->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                    const bool after = t->isMuted (false);
                    check ("Space on Mute toggles mute", after != before, after ? "muted" : "unmuted");
                    if (after != before)
                        audioEngine.toggleTrackMute (t);
                }
                else check ("Space on Mute toggles mute", false, "no mute control");

                // An automation lane's header: its parameter, + and x.
                timeline.showAutomationLane (*t);
                auto syncTimeline = [&]
                {
                    juce::Image img (juce::Image::ARGB, timeline.getWidth(), timeline.getHeight(), true);
                    juce::Graphics g (img);
                    timeline.paintEntireComponent (g, false);
                    timeline.syncAccessibleControlsNow();
                };
                syncTimeline();
                auto& controls = timeline.getAccessibleControls();
                auto* laneParam  = controls.find (id + ":lane0:param");
                auto* laneRemove = controls.find (id + ":lane0:remove");
                check ("automation lane header labelled",
                       laneParam != nullptr && laneParam->getTitle().contains ("Volume") && laneRemove != nullptr,
                       laneParam != nullptr ? laneParam->getTitle() : juce::String ("no lane controls"));
                if (laneRemove != nullptr)
                {
                    laneRemove->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                    check ("Space on x removes the lane", AutomationLanes::get (*t).empty() && ! AutomationLanes::isShown (*t),
                           juce::String ((int) AutomationLanes::get (*t).size()) + " lanes left");
                }
                AutomationLanes::setShown (*t, false);
                syncTimeline();

                // Clips: the focus selects one, Return opens it, and Space stays with playback.
                const auto at = timeline.xToTime ((float) Timeline::kHeaderWidth + 20.0f);
                auto added = t->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (at), tracktion::TimeDuration::fromSeconds (1.5) }, nullptr);
                syncTimeline();
                auto& clips = timeline.getAccessibleClips();
                check ("clips labelled", allLabelled (clips), juce::String (clips.size()) + " clips");
                Accessibility::Proxy* midiItem = nullptr;
                tracktion::MidiClip* midi = nullptr;
                for (auto* track : audioEngine.getAudioTracks())
                    for (auto* clip : track->getClips())
                        if (midi == nullptr)
                            if (auto* m = dynamic_cast<tracktion::MidiClip*> (clip))
                                if (auto* item = clips.find (m->itemID.toString()))
                                    { midi = m; midiItem = item; }
                check ("a MIDI clip is on screen", midiItem != nullptr, "for the next checks");
                if (midiItem != nullptr)
                {
                    const auto title = midiItem->getTitle();
                    check ("its name says what and where", title.contains (midi->getTrack()->getName()) && title.contains (midi->getName())
                                                             && title.contains (", bar "), title);
                    timeline.setSelectedClip (nullptr);
                    midiItem->focusGained (juce::Component::focusChangedByMouseClick);
                    check ("a mouse click's focus selects nothing", timeline.selectedClip == nullptr, "");
                    midiItem->focusGained (juce::Component::focusChangedByTabKey);
                    check ("Tab to a clip selects it", timeline.selectedClip == midi, title);

                    tracktion::MidiClip* opened = nullptr;
                    const auto keptOpen = timeline.onMidiClipDoubleClicked;
                    const auto keptWindow = timeline.onOpenMidiClipInWindow;
                    timeline.onMidiClipDoubleClicked = timeline.onOpenMidiClipInWindow = [&] (tracktion::MidiClip& m) { opened = &m; };
                    const bool used = midiItem->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                    timeline.onMidiClipDoubleClicked = keptOpen;
                    timeline.onOpenMidiClipInWindow = keptWindow;
                    check ("Return opens it", used && opened == midi, "");
                    check ("Space and the arrows go on to the shortcuts", ! midiItem->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))
                                                                           && ! midiItem->keyPressed (juce::KeyPress (juce::KeyPress::leftKey)), "");
                    timeline.setSelectedClip (nullptr);
                }
                if (added != nullptr)
                    added->removeFromParent();
                syncTimeline();
            }
        }

        std::cout << "[verify track resize]" << std::endl;
        if (auto rows = timeline.getVisibleRows(); ! rows.isEmpty())
        {
            auto* track = rows.getFirst().track;
            auto edgeY = [&] { return (float) (Timeline::kRulerH + rows.getFirst().y + timeline.getLaneHeight (track)
                                               - timeline.getScrollY()); };
            audioEngine.markEditSaved();

            const juce::Point<float> start (100.0f, edgeY());
            dragMouse (timeline, start, start.translated (0.0f, 40.0f));
            const int grown = Timeline::getStoredLaneHeight (track);
            const bool marked = audioEngine.hasUnsavedEdits();

            const juce::Point<float> again (100.0f, edgeY());
            dragMouse (timeline, again, again.translated (0.0f, -500.0f));
            const int shrunk = Timeline::getStoredLaneHeight (track);

            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                startupFailures += ok ? 0 : 1;
            };
            check ("drag edge down 40 px", grown == Timeline::kTrackH + 40, juce::String (grown) + " px");
            check ("drag far up stops at minimum", shrunk == Timeline::kMinTrackH, juce::String (shrunk) + " px");
            check ("resize marks project unsaved", marked, marked ? "yes" : "no");

            timeline.setLaneHeights ({ track }, Timeline::kTrackH);

            // Vertical zoom: lanes shrink on screen, the saved heights stay, and
            // a drag on screen changes the saved height by the unzoomed amount.
            std::cout << "[verify vertical zoom]" << std::endl;
            timeline.setVerticalZoom (0.5);
            const int zoomedH = timeline.getLaneHeight (track);
            check ("half zoom halves the lane", zoomedH == Timeline::kTrackH / 2, juce::String (zoomedH) + " px");
            check ("saved height unchanged", Timeline::getStoredLaneHeight (track) == Timeline::kTrackH,
                   juce::String (Timeline::getStoredLaneHeight (track)) + " px");

            const juce::Point<float> zoomedEdge (100.0f, edgeY());
            dragMouse (timeline, zoomedEdge, zoomedEdge.translated (0.0f, 20.0f));
            const int afterZoomedDrag = Timeline::getStoredLaneHeight (track);
            check ("20 px drag at half zoom = 40", afterZoomedDrag == Timeline::kTrackH + 40, juce::String (afterZoomedDrag) + " px");
            timeline.setLaneHeights ({ track }, Timeline::kTrackH);

            // A compact (one-line) header still takes clicks on M.
            // The header's button bounds are laid out by a paint.
            timeline.setVerticalZoom (Timeline::kMinVerticalZoom);
            {
                auto scratch = makeImage (timeline.getWidth(), timeline.getHeight(), juce::SoftwareImageType());
                paintInto (scratch, timeline);
            }
            const auto compactRows = timeline.getVisibleRows();
            const int compactH = timeline.getLaneHeight (track);
            check ("min zoom gives compact rows", compactH == Timeline::kMinZoomedTrackH, juce::String (compactH) + " px");
            const auto layout = Timeline::getHeaderLayout (Timeline::kRulerH + compactRows.getFirst().y - timeline.getScrollY(),
                                                           compactH, compactRows.getFirst().indent);
            const bool mutedBefore = track->isMuted (false);
            dragMouse (timeline, layout.m.getCentre().toFloat(), layout.m.getCentre().toFloat());
            const bool mutedAfter = track->isMuted (false);
            check ("compact header M toggles mute", mutedAfter != mutedBefore, mutedAfter ? "muted" : "unmuted");
            if (mutedAfter != mutedBefore)
                audioEngine.toggleTrackMute (track);

            // Fit All Tracks: everything fits the lane area, as big as it can.
            timeline.setVerticalZoom (2.0);
            timeline.fitAllTracks();
            int contentH = 0;
            for (auto& r : timeline.getVisibleRows())
                contentH = juce::jmax (contentH, r.y + r.height);
            const int visibleH = timeline.getHeight() - Timeline::kRulerH - Timeline::kFooterH;
            check ("fit all tracks fits", contentH <= visibleH || timeline.getVerticalZoom() == Timeline::kMinVerticalZoom,
                   juce::String (contentH) + " of " + juce::String (visibleH) + " px at " + juce::String (timeline.getVerticalZoom(), 2));

            timeline.setVerticalZoom (1.0);
        }
    }

    // A clip in the middle of the arrangement, so a drag touches a typical row.
    tracktion::Clip* dragClip = nullptr;
    {
        auto tracks = audioEngine.getAudioTracks();
        if (! tracks.isEmpty())
        {
            auto& clips = tracks[tracks.size() / 2]->getClips();
            if (! clips.isEmpty())
                dragClip = clips[clips.size() / 2];
        }
    }

    if (auto dirArg = stringArg (args, "--snapshots"); dirArg.isNotEmpty())
    {
        const juce::File dir (dirArg);
        dir.createDirectory();
        writeIconSheet (dir.getChildFile ("icons.png"));

        // Some "on" states, so active button styling shows up too.
        auto tracks = audioEngine.getAudioTracks();
        if (tracks.size() > 1) audioEngine.toggleTrackMute (tracks[0]);
        if (tracks.size() > 2) audioEngine.toggleTrackSolo (tracks[1]);
        // A Small and a Large track, to see the header layouts.
        if (tracks.size() > 3)
        {
            timeline.setLaneHeights ({ tracks[2] }, Timeline::kMinTrackH);
            timeline.setLaneHeights ({ tracks[3] }, 140);
        }

        DAWMenuBar menuBar;
        DAWToolbar toolbar;
        for (int w : { 760, 1000, 1280, 1920 })
        {
            toolbar.setBounds (0, 0, w, DAWToolbar::kHeight);
            writeSnapshot (toolbar, 1.0f, dir.getChildFile ("toolbar_w" + juce::String (w) + ".png"));
        }
        {
            Aerion::ActionRegistry actions;
            for (auto& a : actions.getActions())
                if (a.rebindable)
                    actions.add (a.id, [] {}, [id = a.id] { return id != "clip.paste"; }, [id = a.id] { return id == "transport.loop"; });
            CommandPalette palette (actions, audioEngine.getKeymap());
            palette.setBounds (0, 0, 1000, 640);
            palette.setQuery ({});
            writeSnapshot (palette, 1.0f, dir.getChildFile ("command_palette.png"));
            palette.setQuery ("clip");
            writeSnapshot (palette, 1.25f, dir.getChildFile ("command_palette_clip_125.png"));
            palette.setQuery ("zzz");
            writeSnapshot (palette, 1.0f, dir.getChildFile ("command_palette_none.png"));
        }
        AboutDialog about;
        Inspector inspector (audioEngine, projectData);
        inspector.setBounds (0, 0, 240, 360);
        Transport transport (audioEngine, projectData);
        menuBar.setBounds (0, 0, 1400, 28);
        toolbar.setBounds (0, 0, 1400, DAWToolbar::kHeight);
        transport.setBounds (0, 0, 1400, 60);
        timeline.setBounds (0, 0, 1100, 420);
        mixer.setBounds (0, 0, 1100, 320);

       #if JUCE_WINDOWS
        // Waveforms load through the message loop: ask for them, then wait.
        {
            juce::Image warmUp (juce::Image::RGB, 1100, 420, true, juce::SoftwareImageType());
            { juce::Graphics g (warmUp); timeline.paintEntireComponent (g, false); }
            auto* first = tracks.isEmpty() || tracks[0]->getClips().isEmpty() ? nullptr
                              : dynamic_cast<tracktion::WaveAudioClip*> (tracks[0]->getClips()[0]);
            if (first != nullptr
                && ! pumpMessagesUntil ([&] { auto& t = audioEngine.getThumbnailForClip (*first, timeline); return t.getNumSamplesFinished() > 0 && t.isFullyLoaded(); }, 5000))
                std::cout << "  waveforms did not load in time" << std::endl;
        }
       #endif

        PianoRollScene pianoRoll (audioEngine, projectData, 400, 200, 1100, 520);

        for (float scale : { 1.0f, 1.5f })
        {
            const auto suffix = scale > 1.0f ? juce::String ("_150.png") : juce::String ("_100.png");
            if (pianoRoll.isReady())
                writeSnapshot (*pianoRoll.editor, scale, dir.getChildFile ("pianoroll" + suffix));
        }

        // With every note selected: highlighted rows and keys, selected note outlines.
        if (pianoRoll.isReady() && pianoRoll.selectAll())
            for (float scale : { 1.0f, 1.5f })
                writeSnapshot (*pianoRoll.editor, scale, dir.getChildFile (scale > 1.0f ? "pianoroll_selected_150.png"
                                                                                        : "pianoroll_selected_100.png"));

        // The scale: highlighted with a key change and chords, then only its rows.
        if (pianoRoll.isReady())
        {
            auto& roll = *pianoRoll.editor;
            auto* settings = audioEngine.getUserSettings();
            const auto kept = settings->getValue ("pianoRoll.scale");
            audioEngine.addKeyChange (8.0, Aerion::Scales::Key::of (9, Aerion::Scales::find ("harmonicMinor")));
            audioEngine.addChord (1.0, 3.0, "G7");
            roll.keyPressed (audioEngine.getKeymap().get ("pianoRoll.clearSel"));
            for (auto* id : { "pianoRoll.highlightScale", "pianoRoll.chordNotes" })
                roll.performAction (id);
            writeSnapshot (roll, 1.25f, dir.getChildFile ("pianoroll_scale_125.png"));
            for (auto* n : pianoRoll.clip->getSequence().getNotes())
                if (! Aerion::Scales::Key (0, false).contains (n->getNoteNumber()))
                    n->setNoteNumber (n->getNoteNumber() - 1, nullptr);
            pianoRoll.clip->getSequence().getNotes()[0]->setNoteNumber (66, nullptr);   // one outside: its row stays
            roll.performAction ("pianoRoll.chordNotes");
            roll.performAction ("pianoRoll.onlyScale");
            writeSnapshot (roll, 1.25f, dir.getChildFile ("pianoroll_only_scale_125.png"));

            // Transposing by one step stays in the scale; one undo snaps back.
            auto& notes = pianoRoll.clip->getSequence().getNotes();
            pianoRoll.selectAll();
            roll.performAction ("pianoRoll.snapToScale");
            roll.performAction ("pianoRoll.transposeUp");
            bool inScale = true;
            for (auto* n : notes)
                inScale = inScale && audioEngine.getKeyAt (audioEngine.getEdit().tempoSequence.toTime (n->getStartBeat()).inSeconds()).contains (n->getNoteNumber());
            std::cout << "  " << (inScale ? "ok" : "FAILED") << " Piano Roll notes stay in the scale" << std::endl;

            settings->setValue ("pianoRoll.scale", kept);
            writeSnapshot (timeline, 1.25f, dir.getChildFile ("timeline_keys_125.png"));
            audioEngine.clearChords();
            audioEngine.removeKeyChange (1);
            timeline.syncChordLane();
        }

        for (float scale : { 1.0f, 1.5f })
        {
            const auto suffix = scale > 1.0f ? juce::String ("_150.png") : juce::String ("_100.png");
            writeSnapshot (menuBar,   scale, dir.getChildFile ("menubar"   + suffix));
            writeSnapshot (about,     scale, dir.getChildFile ("about"     + suffix));
            writeSnapshot (inspector, scale, dir.getChildFile ("inspector" + suffix));
            writeSnapshot (toolbar,   scale, dir.getChildFile ("toolbar"   + suffix));
            writeSnapshot (transport, scale, dir.getChildFile ("transport" + suffix));
            writeSnapshot (timeline,  scale, dir.getChildFile ("timeline"  + suffix));
            writeSnapshot (mixer,     scale, dir.getChildFile ("mixer"     + suffix));
        }

        // The suggestion after a loop is imported, beside the update notice.
        toolbar.setUpdateNotice ("UPDATE READY", "Aerion 0.5.6 is ready");
        toolbar.setHint ("LOOP 96 BPM: FOLLOW TEMPO", "The loop is 96 BPM and the project is 120 BPM.", [] {});
        for (float scale : { 1.0f, 1.5f })
            writeSnapshot (toolbar, scale, dir.getChildFile (scale > 1.0f ? "toolbar_hint_150.png" : "toolbar_hint_100.png"));
        toolbar.setHint ({}, {}, nullptr);
        toolbar.setUpdateNotice ({}, {});

        // The CLIP section, with an analysed tempo and key in its TEMPO / KEY row.
        if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (dragClip))
        {
            Inspector clipInspector (audioEngine, projectData);
            clipInspector.selectedTrack = wave->getTrack();
            clipInspector.setSelectedClip (wave);
            clipInspector.clipAnalysisSummary = [] (tracktion::WaveAudioClip&)
            {
                return std::pair<juce::String, juce::String> { "120 BPM", "Am" };
            };
            clipInspector.setBounds (0, 0, 240, 900);
            for (float scale : { 1.0f, 1.5f })
                writeSnapshot (clipInspector, scale, dir.getChildFile (scale > 1.0f ? "inspector_clip_150.png"
                                                                                    : "inspector_clip_100.png"));
        }

        // A console with more tracks than fit, scrolled, one strip selected; the
        // panel windows; and the Browser with something typed in its search box.
        {
            MetalLookAndFeel laf;
            juce::LookAndFeel::setDefaultLookAndFeel (&laf);
            {
                auto shot = [&] (juce::Component& c, const juce::String& name)
                {
                    c.sendLookAndFeelChange();
                    for (float scale : { 1.0f, 1.25f })
                        writeSnapshot (c, scale, dir.getChildFile (name + (scale > 1.0f ? "_125.png" : "_100.png")));
                };

                mixer.setSelectedTrack (tracks.size() > 1 ? tracks[1] : nullptr);
                if (tracks.size() > 2)
                {
                    audioEngine.setTrackPan (tracks[1], -0.4f);
                    audioEngine.setTrackVolumeDb (tracks[2], -9.0f);
                }
                mixer.setBounds (0, 0, 1100, 420);
                shot (mixer, "mixer_tall");
                mixer.setBounds (0, 0, 620, 420);
                mixer.syncAccessibleControlsNow();
                mixer.ensureTrackVisible (tracks.getLast());
                shot (mixer, "mixer_scrolled");
                mixer.setSelectedTrack (nullptr);

                runAssistantChecks (audioEngine, shot);
                runBrowserChecks (audioEngine, shot);
                runPitchChecks (audioEngine, shot);
                runMacroChecks (shot);
                runScoreChecks (audioEngine, projectData, shot);

                // Panels as a user might arrange them.
                {
                    namespace Arrange = Aerion::Arrangement;
                    CustomisePanel customise ({}, {});
                    shot (customise, "customise_toolbar");
                    customise.showPlace (1);
                    shot (customise, "customise_transport");
                    customise.showBehaviour();
                    shot (customise, "customise_behaviour");
                    WorkspaceChooser chooser (Aerion::Workspace::profilesForUsers(), "Coming from another DAW? Aerion can arrange its panels, buttons and keys the way you are used to. "
                                              "Your present workspace is kept under View > Workspace.", {});
                    chooser.choose (2);
                    shot (chooser, "workspace_chooser");

                    Arrange::set (Arrange::Place::mixer, "inserts buttons fader pan");
                    mixer.setBounds (0, 0, 620, 420);
                    shot (mixer, "mixer_rearranged");
                    Arrange::set (Arrange::Place::mixer, "fader");
                    shot (mixer, "mixer_fader_only");
                    Arrange::set (Arrange::Place::toolbar, "view.browser file.export edit.undo - transport.loop view.refract | tool.select grid | track.addMidi - view.inspector");
                    DAWToolbar bar;
                    bar.setBounds (0, 0, 1100, DAWToolbar::kHeight);
                    shot (bar, "toolbar_rearranged");
                    Arrange::set (Arrange::Place::transport, "tempo key cpu master | | timeSig channel buffer");
                    Transport display (audioEngine, projectData);
                    display.setBounds (0, 0, 1300, 60);
                    shot (display, "transport_rearranged");
                    Arrange::reset();
                }
                {
                    ThemeEditorPanel editor (Theme::builtInThemes()[0], {});
                    shot (editor, "theme_editor");
                }

                Browser browser (audioEngine);
                browser.setBounds (0, 0, 270, 420);
                auto& known = audioEngine.getEngine().getPluginManager().knownPluginList;
                for (auto [name, maker] : { std::pair { "Glass Reverb", "Northlight" }, { "Plate Reverb", "Aurora Audio" },
                                            { "Tape Delay", "Aurora Audio" }, { "Bus Comp", "Northlight" } })
                {
                    juce::PluginDescription d;
                    d.name = name; d.manufacturerName = maker; d.pluginFormatName = "VST3";
                    d.fileOrIdentifier = juce::String (name) + ".vst3"; d.uniqueId = d.name.hashCode();
                    known.addType (d);
                }
                shot (browser, "browser");
                browser.setSearchText ("reverb");
                shot (browser, "browser_search");
                browser.setSearchText ("nothing like this");
                shot (browser, "browser_none");
                browser.setSearchText ({});
                for (auto* c : browser.getChildren())
                    if (auto* suite = dynamic_cast<BrowserUI::SuiteButton*> (c)) { suite->setToggleState (true, juce::dontSendNotification); browser.rebuild(); shot (browser, "browser_suite"); }

                Aerion::PanelWindow window ("Mixer - Aerion DAW", nullptr, {});
                window.setContentNonOwned (&mixer, false);
                window.setSize (900, 420);
                shot (window, "panel_window");
                window.clearContentComponent();
            }
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }

        // Audio > Local AI Models: two models included with Aerion, as in a release.
        {
            const juce::TemporaryFile shippedDir, userDir;
            const auto sha = juce::String::repeatedString ("ab", 32);
            auto bundledEntry = [&] (const char* id, const char* name, const char* feature, int size, const char* lic, const char* source)
            {
                return juce::String ("{ \"id\": \"") + id + "\", \"name\": \"" + name + "\", \"feature\": \"" + feature
                     + "\", \"version\": \"1\", \"file\": \"m.onnx\", \"bundled\": true, \"sha256\": \""
                     + sha + "\", \"size\": " + juce::String (size) + ", \"source\": \"" + source
                     + "\", \"codeLicence\": \"" + lic + "\", \"weightsLicence\": \"" + lic + "\" }";
            };
            const auto manifest = "{ \"models\": [ " + bundledEntry ("basic-pitch", "Basic Pitch", "Convert to MIDI", 5, "Apache-2.0", "Spotify (ICASSP 2022)") + ", "
                                + bundledEntry ("htdemucs", "HTDemucs", "Separate Stems", 7, "MIT", "Meta AI (Demucs v4), exported to ONNX by Aerion") + " ] }";
            Aerion::AI::ModelRegistry registry (manifest, userDir.getFile(), shippedDir.getFile());
            shippedDir.getFile().getChildFile ("basic-pitch/1/m.onnx").create();
            shippedDir.getFile().getChildFile ("basic-pitch/1/m.onnx").replaceWithText ("12345");
            shippedDir.getFile().getChildFile ("htdemucs/1/m.onnx").create();
            shippedDir.getFile().getChildFile ("htdemucs/1/m.onnx").replaceWithText ("1234567");

            ModelManagerWindow::Content models (registry);
            models.setBounds (0, 0, 580, 392);
            for (float scale : { 1.0f, 1.25f })
                writeSnapshot (models, scale, dir.getChildFile (scale > 1.0f ? "model_manager_included_125.png" : "model_manager_included_100.png"));

            // The whole window, title bar and close button included, as the app draws it.
            MetalLookAndFeel laf;
            juce::LookAndFeel::setDefaultLookAndFeel (&laf);
            {
                ModelManagerWindow window (registry, {});
                for (float scale : { 1.0f, 1.25f })
                    writeSnapshot (window, scale, dir.getChildFile (scale > 1.0f ? "model_manager_window_125.png" : "model_manager_window_100.png"));
            }
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }

        // Audio > Local AI Models, for a model that is downloaded: one ready, one
        // not downloaded, one with an update.
        {
            const juce::TemporaryFile modelsDir;
            const auto sha = juce::String::repeatedString ("ab", 32);
            auto entry = [&] (const char* id, const char* name, const char* feature, const char* version, int size, const char* lic)
            {
                return juce::String ("{ \"id\": \"") + id + "\", \"name\": \"" + name + "\", \"feature\": \"" + feature
                     + "\", \"version\": \"" + version + "\", \"file\": \"m.onnx\", \"url\": \"https://example.invalid/m\", \"sha256\": \""
                     + sha + "\", \"size\": " + juce::String (size) + ", \"source\": \"Test\", \"codeLicence\": \"MIT\", \"weightsLicence\": \"" + lic + "\" }";
            };
            const auto manifest = "{ \"models\": [ " + entry ("ready", "Basic Pitch", "Convert to MIDI", "1", 5, "Apache-2.0") + ", "
                                + entry ("missing", "HTDemucs", "Separate Stems", "1", 84000000, "MIT") + ", "
                                + entry ("old", "Older Model", "Detect Chords", "2", 1200000, "MIT") + " ] }";
            Aerion::AI::ModelRegistry registry (manifest, modelsDir.getFile());
            registry.fileFor ("ready").create();
            registry.fileFor ("ready").replaceWithText ("12345");
            modelsDir.getFile().getChildFile ("old/1/m.onnx").create();
            modelsDir.getFile().getChildFile ("old/1/m.onnx").replaceWithText ("x");

            ModelManagerWindow::Content models (registry);
            models.setBounds (0, 0, 580, 392);
            for (float scale : { 1.0f, 1.25f })
                writeSnapshot (models, scale, dir.getChildFile (scale > 1.0f ? "model_manager_125.png" : "model_manager_100.png"));
        }

        // Analyse > Convert to MIDI: a melody over held chords, 8 s, one note with a bend.
        {
            namespace BP = Aerion::AI::BasicPitch;
            const int frames = 700;
            BP::Activations a;
            a.numFrames = frames;
            a.note.assign ((size_t) frames * BP::numPitches, 0.0f);
            a.onset.assign ((size_t) frames * BP::numPitches, 0.0f);
            a.contour.assign ((size_t) frames * BP::contourBins, 0.0f);
            auto hold = [&] (int pitch, int from, int to, float level)
            {
                for (int t = from; t < to && t < frames; ++t)
                    a.note[(size_t) (t * BP::numPitches + pitch - BP::lowestPitch)] = level;
                a.onset[(size_t) (from * BP::numPitches + pitch - BP::lowestPitch)] = 0.9f;
            };
            const int melody[] = { 69, 72, 74, 76, 74, 72, 69, 67, 69, 72, 74, 76, 79, 76, 74, 72 };
            for (int i = 0; i < 16; ++i)
                hold (melody[i], 2 + i * 43, 2 + i * 43 + 36, 0.45f + 0.04f * (float) (i % 5));
            const int chords[][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
            for (int c = 0; c < 4; ++c)
                for (int n : chords[c])
                    hold (n, 2 + c * 172, 2 + c * 172 + 165, 0.6f);
            for (int t = 2 + 12 * 43; t < 2 + 12 * 43 + 36; ++t)
                a.contour[(size_t) (t * BP::contourBins + 3 * (79 - BP::lowestPitch) + (t % 8 < 4 ? 1 : 0))] = 0.9f;

            Aerion::AI::MidiConversion conversion;
            conversion.clipName = "Lead Vocal Take 3";
            conversion.timing.clipLength = 8.0;
            conversion.timing.sourceLength = 8.0;
            conversion.activations = std::make_shared<const BP::Activations> (std::move (a));
            BP::Settings settings;
            settings.pitchBends = true;

            ConvertToMidiDialog::Content dialog (conversion, settings);
            dialog.setBounds (0, 0, 720, 432);
            for (float scale : { 1.0f, 1.25f })
                writeSnapshot (dialog, scale, dir.getChildFile (scale > 1.0f ? "convert_to_midi_125.png" : "convert_to_midi_100.png"));
        }

        // A wide transport bar shows every readout.
        transport.setBounds (0, 0, 1700, 60);
        for (float scale : { 1.0f, 1.5f })
            writeSnapshot (transport, scale, dir.getChildFile (scale > 1.0f ? "transport_wide_150.png" : "transport_wide_100.png"));
        transport.setBounds (0, 0, 1400, 60);

        // Timecode at 29.97 DF from 01:00:00;00: the transport, the ruler and
        // Audio > Timecode and Sync. The display formats are user settings,
        // so they are put back afterwards.
        {
            const auto oldPrimary = transport.getPrimaryFormat(), oldSecondary = transport.getSecondaryFormat();
            audioEngine.setTimecodeSettings ({ Aerion::Timecode::Rate::fps2997df, { 1, 0, 0, 0 } });
            transport.setTimeFormats (Transport::TimeFormat::timecode, Transport::TimeFormat::bars);
            writeSnapshot (transport, 1.0f, dir.getChildFile ("transport_timecode_100.png"));
            transport.setTimeFormats (oldPrimary, oldSecondary);

            timeline.setRulerShowsTimecode (true);
            writeSnapshot (timeline, 1.0f, dir.getChildFile ("timeline_ruler_timecode_100.png"));
            timeline.setRulerShowsTimecode (false);

            SyncWindow::Content sync (audioEngine);
            sync.setBounds (0, 0, SyncWindow::Content::kWidth, SyncWindow::Content::kHeight);
            for (float scale : { 1.0f, 1.25f })
                writeSnapshot (sync, scale, dir.getChildFile (scale > 1.0f ? "sync_window_125.png" : "sync_window_100.png"));

            audioEngine.setTimecodeSettings ({});
        }

        // The insert rack under the console, showing the first track's built-in
        // EQ (the app shows third-party inserts; none are installed here).
        if (! tracks.isEmpty())
        {
            tracktion::Plugin::Ptr eq = audioEngine.getEdit().getPluginCache()
                                            .createNewPlugin (tracktion::EqualiserPlugin::xmlTypeName, {});
            tracks[0]->pluginList.insertPlugin (eq, -1, nullptr);

            {
                InsertRack rack (audioEngine);
                rack.getPlugins = [eqPtr = eq.get()] (tracktion::Track* track)
                {
                    juce::Array<tracktion::Plugin*> shown;
                    for (auto* p : track->pluginList)
                        if (p == eqPtr)
                            shown.add (p);
                    return shown;
                };
                rack.onOpenOverviewWindow = [] {};
                rack.setBounds (0, 0, 1100, InsertRack::kPreferredH + 40);
                rack.setTrack (tracks[0]);
                for (float scale : { 1.0f, 1.5f })
                    writeSnapshot (rack, scale, dir.getChildFile (scale > 1.0f ? "insert_bar_150.png" : "insert_bar_100.png"));
                rack.setBounds (0, 0, 1100, InsertRack::kCompactH);   // how a new project opens it
                writeSnapshot (rack, 1.0f, dir.getChildFile ("insert_bar_compact_100.png"));
                rack.setBounds (0, 0, 1100, InsertRack::kPreferredH + 40);
                rack.setTrack (nullptr);
            }
            eq->deleteFromParent();
            eq = nullptr;
        }

        // Zoomed out vertically: compact one-line headers.
        timeline.setVerticalZoom (Timeline::kMinVerticalZoom);
        for (float scale : { 1.0f, 1.5f })
            writeSnapshot (timeline, scale, dir.getChildFile (scale > 1.0f ? "timeline_compact_150.png" : "timeline_compact_100.png"));
        timeline.setVerticalZoom (1.0);

        // The chord lane under the ruler, with a user marker above it.
        {
            auto& edit = audioEngine.getEdit();
            edit.ensureMarkerTrack();
            if (auto* mt = edit.getMarkerTrack())
                mt->insertNewClip (tracktion::TrackItem::Type::marker, "Verse",
                                   { tracktion::TimePosition::fromSeconds (0.0), tracktion::TimePosition::fromSeconds (1.0) }, nullptr);
            std::vector<AudioEngineManager::ChordMarker> chords;
            const char* names[] = { "Am", "F", "C", "G" };
            for (int i = 0; i < 90; ++i)   // three minutes, a chord a bar
                chords.push_back ({ i * 2.0, (i + 1) * 2.0, names[i % 4] });
            audioEngine.writeChordMarkers ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (180.0) }, chords);
            timeline.syncChordLane();
            for (float scale : { 1.0f, 1.25f })
                writeSnapshot (timeline, scale, dir.getChildFile (scale > 1.0f ? "timeline_chords_125.png" : "timeline_chords_100.png"));
            // Two chords selected, and a name that is not a chord.
            audioEngine.renameChord (*audioEngine.getChords()[1], "Fmaj7/A");
            audioEngine.renameChord (*audioEngine.getChords()[2], "riff");
            timeline.chords.selectAll();
            writeSnapshot (timeline, 1.25f, dir.getChildFile ("timeline_chords_selected_125.png"));
            timeline.chords.clearSelection();
            for (int i = 0; i < 2; ++i)
                audioEngine.getUndoManager().undo();
            {
                ChordPicker picker ("F#m7b5/E", { 9, true });
                for (float scale : { 1.0f, 1.25f })
                    writeSnapshot (picker, scale, dir.getChildFile (scale > 1.0f ? "chord_picker_125.png" : "chord_picker_100.png"));
            }
            const double oldStart = timeline.getStartTime(), oldEnd = timeline.getStartTime() + 16.0;
            timeline.zoomToTimeRange (0.0, 180.0);   // the whole song in view
            writeSnapshot (timeline, 1.0f, dir.getChildFile ("timeline_chords_song_100.png"));
            timeline.zoomToTimeRange (oldStart, oldEnd);
            audioEngine.getUndoManager().undo();
            if (auto* mt = edit.getMarkerTrack())
                for (auto* c : juce::Array<tracktion::Clip*> (mt->getClips()))
                    c->removeFromParent();
        }

        // Automation lanes: volume with a curve, and a shorter pan lane.
        if (tracks.size() > 1)
        {
            if (auto* vol = audioEngine.getAutomationParam (tracks[0], AudioEngineManager::AutomationParamKind::Volume))
                for (int i = 0; i < 6; ++i)
                    vol->getCurve().addPoint (tracktion::TimePosition::fromSeconds (0.5 + i * 1.5),
                                              0.3f + 0.12f * (float) (i % 4), 0.0f);
            timeline.showAutomationLane (*tracks[0]);
            timeline.showAutomationLane (*tracks[0], AudioEngineManager::kPanParamKey);
            AutomationLanes::setHeight (*tracks[0], 1, AutomationLanes::kMinHeight);
            for (float scale : { 1.0f, 1.5f })
                writeSnapshot (timeline, scale, dir.getChildFile (scale > 1.0f ? "timeline_automation_150.png" : "timeline_automation_100.png"));
        }

        sourceFile.deleteFile();
        return 0;
    }

    const int strip = 16;
    const juce::Rectangle<int> fullArea (0, 0, width, height);
    const juce::Rectangle<int> playheadStrip (width / 2 - strip / 2, 0, strip, height);

    // Put the playhead inside that strip so the overlay really draws there.
    audioEngine.setTransportPosition (timeline.xToTime ((float) (width / 2)));

    if (args.contains ("--verify"))
    {
        std::cout << std::endl << "[verify partial repaints match a full repaint]" << std::endl;

        // Meters fall as they are painted. They have to be at rest for two
        // renders of the same thing to look the same.
        auto settleMeters = [&]
        {
            auto all = audioEngine.getMixerTracks();
            all.add (audioEngine.getMasterTrack());
            pumpMessagesUntil ([&]
            {
                bool rest = true;
                for (auto* t : all)
                    rest = audioEngine.getTrackPeak (t) <= -99.0f && rest;
                return rest;
            }, 8000);
        };
        settleMeters();

        struct Check
        {
            juce::String name;
            juce::Component* component;
            int height;
            juce::RectangleList<int> region;
        };

        juce::Array<Check> checks;
        checks.add ({ "timeline playhead 16px", &timeline, height, playheadStrip });
        checks.add ({ "layered playhead strip", &layers, height, playheadStrip });
        checks.add ({ "timeline header column", &timeline, height, juce::Rectangle<int> (0, 0, Timeline::kHeaderWidth, height) });

        if (dragClip != nullptr)
            checks.add ({ "timeline dragged clip", &timeline, height, timeline.getClipPaintBounds (*dragClip) });

        checks.add ({ "mixer meters", &mixer, mixerHeight, mixerMeters });
        // An arbitrary slice across strips, like a window uncovering part of the
        // console: every section it touches must redraw identically.
        checks.add ({ "mixer arbitrary slice", &mixer, mixerHeight, juce::Rectangle<int> (100, 60, 300, 90) });

        int failures = startupFailures;

        // Scrolling moves the Timeline's cached pixels and draws only what is
        // scrolled into view; the result must look the same as a full repaint.
        // See Comparison for the tolerance.
        {
            // Things drawn at fractional positions: a MIDI clip and an automation curve.
            auto tracks = audioEngine.getAudioTracks();
            if (tracks.size() > 3)
            {
                if (auto midi = tracks[1]->insertMIDIClip ({ tracktion::TimePosition::fromSeconds (1.3),
                                                             tracktion::TimePosition::fromSeconds (9.1) }, nullptr))
                    for (int i = 0; i < 24; ++i)
                        midi->getSequence().addNote (48 + (i * 7) % 24, tracktion::BeatPosition::fromBeats (i * 0.6),
                                                     tracktion::BeatDuration::fromBeats (0.45), 100, 0, nullptr);

                if (auto* param = audioEngine.getAutomationParam (tracks[2], AudioEngineManager::AutomationParamKind::Volume))
                    for (int i = 0; i < 12; ++i)
                        param->getCurve().addPoint (tracktion::TimePosition::fromSeconds (0.7 + i * 1.37f),
                                                    0.2f + 0.6f * (float) ((i * 5) % 7) / 6.0f, 0.0f);

                timeline.showAutomationLane (*tracks[2]);

                // A second lane, pan, with a curve and a height of its own.
                if (auto* pan = audioEngine.getAutomationParam (tracks[2], AudioEngineManager::AutomationParamKind::Pan))
                    for (int i = 0; i < 8; ++i)
                        pan->getCurve().addPoint (tracktion::TimePosition::fromSeconds (0.4 + i * 1.9f),
                                                  (float) ((i * 3) % 5) / 2.0f - 1.0f, 0.0f);
                timeline.showAutomationLane (*tracks[2], AudioEngineManager::kPanParamKey);
                AutomationLanes::setHeight (*tracks[2], 1, 56);

                // Rows of different heights, as resized tracks give.
                timeline.setLaneHeights ({ tracks[2] }, 140);
                timeline.setLaneHeights ({ tracks[3] }, Timeline::kMinTrackH);
            }

            struct Step { const char* name; double dxPx; int dy; int stepsBeforePaint; };
            const Step steps[] = { { "scroll right 37 px",   37.0,  0,   1 },
                                   { "scroll left 113 px",  -113.0, 0,   1 },
                                   { "scroll right 1 px",    1.0,   0,   1 },
                                   { "scroll down 60 px",    0.0,   60,  1 },
                                   { "scroll up 23 px",      0.0,  -23,  1 },
                                   { "3 x 20 px, one paint", 60.0,  0,   3 },
                                   { "3 x 30 px down, 1 paint", 0.0, 90, 3 },
                                   { "scroll past a screen", 3000.0, 0,  1 } };

            timeline.scrollTo (200.0, 0);   // away from the left limit, so scrolling left works

            // Scaled, scrolls move in steps of whole physical pixels (4 px at
            // 125 %); the Timeline learns the scale from its first paint.
            {
                auto image = makeImage (width, height, juce::SoftwareImageType());
                paintInto (image, layers);
            }
            const int unit = timeline.scrollStep();

            for (auto& step : steps)
            {
                const auto r = checkScrollByCopy (layers, timeline, step.dxPx * unit, step.dy * unit, step.stepsBeforePaint);
                const bool ok = r.copied && r.comparison.visible == 0;
                std::cout << "  " << juce::String (step.name).paddedRight (' ', 28)
                          << (r.copied ? r.comparison.describe() : juce::String ("NOT COPIED, repainted"))
                          << std::endl;
                failures += ok ? 0 : 1;
            }

            timeline.scrollTo (0.0, 0);
        }

        // With snap on, the razor's hairline sits on the grid, not under the
        // mouse: each move must clear the line where it was drawn, or old
        // lines stay in the cached layer until something repaints everything.
        {
            timeline.activeTool = EditTool::razor;
            projectData.getProjectTree().setProperty (IDs::snapEnabled, true, nullptr);

            auto source = juce::Desktop::getInstance().getMainMouseSource();
            auto moveTo = [&] (int x)
            {
                const juce::Point<float> p ((float) (Timeline::kHeaderWidth + x), (float) (Timeline::kRulerH + 40));
                const auto now = juce::Time::getCurrentTime();
                timeline.mouseMove (juce::MouseEvent (source, p, {}, juce::MouseInputSource::defaultPressure,
                                                      juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                                      juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                                      &timeline, &timeline, now, p, now, 0, false));
            };

            const juce::SoftwareImageType software;
            moveTo (300);
            timeline.repaint();
            auto viaCache = makeImage (layers.getWidth(), layers.getHeight(), software);
            paintInto (viaCache, layers);

            for (int x : { 337, 371, 402, 455, 517, 263 })
            {
                moveTo (x);
                paintInto (viaCache, layers);
            }

            timeline.repaint();
            auto fresh = makeImage (layers.getWidth(), layers.getHeight(), software);
            paintInto (fresh, layers);

            const auto cmp = compareImages (viaCache, fresh, viaCache.getBounds());
            std::cout << "  " << juce::String ("razor line, snap on").paddedRight (' ', 28) << cmp.describe() << std::endl;
            failures += cmp.visible > 0 ? 1 : 0;

            timeline.activeTool = EditTool::select;
            timeline.repaint();
        }

        // Draw, Mute, Erase and Ripple Edit, with the mouse, on a new MIDI track.
        // The grid is a beat: 0.5 s at 120 BPM.
        if (auto* midi = dynamic_cast<tracktion::AudioTrack*> (audioEngine.addMidiTrack()))
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };
            auto clips = [&]
            {
                juce::StringArray out;
                for (auto* clip : midi->getClips())
                    out.add (juce::String (clip->getPosition().getStart().inSeconds(), 2) + "-"
                               + juce::String (clip->getPosition().getEnd().inSeconds(), 2) + (clip->isMuted() ? "m" : ""));
                return out.joinIntoString (" ");
            };
            auto& tree = projectData.getProjectTree();
            const auto oldSnap = tree.getProperty (IDs::snapInterval);
            tree.setProperty (IDs::snapEnabled, true, nullptr);
            tree.setProperty (IDs::snapInterval, 1.0, nullptr);

            for (auto& row : timeline.getVisibleRows())
                if (row.track == midi)
                    timeline.scrollTo (0.0, juce::jmax (0, row.y - 100));
            float y = 0.0f;
            for (auto& row : timeline.getVisibleRows())
                if (row.track == midi)
                    y = (float) (timeline.laneTop() + row.y - timeline.getScrollY() + 40);
            auto at = [&] (double seconds) { return juce::Point<float> (timeline.timeToX (seconds), y); };
            auto drag = [&] (EditTool tool, double from, double to)
            {
                timeline.activeTool = tool;
                dragMouse (timeline, at (from), at (to));
            };
            auto expectClips = [&] (const char* name, const juce::String& expected)
            {
                check (name, clips() == expected, clips());
            };

            drag (EditTool::draw, 0.1, 0.1);
            expectClips ("draw: a click makes a bar", "0.00-2.00");
            drag (EditTool::draw, 2.1, 3.02);
            expectClips ("draw: a drag sets the length", "0.00-2.00 2.00-3.00");
            drag (EditTool::draw, 4.1, 5.02);
            drag (EditTool::mute, 2.5, 2.5);
            expectClips ("mute tool", "0.00-2.00 2.00-3.00m 4.00-5.00");
            drag (EditTool::mute, 2.5, 2.5);

            timeline.rippleEdit = true;
            timeline.clearSelectedClip();
            drag (EditTool::select, 1.0, 2.0);
            expectClips ("ripple: later clips follow", "1.00-3.00 3.00-4.00 5.00-6.00");
            drag (EditTool::select, 2.99, 2.51);
            expectClips ("ripple: a shorter end pulls", "1.00-2.50 2.50-3.50 4.50-5.50");
            drag (EditTool::select, 1.01, 1.51);
            expectClips ("ripple: a later start pulls", "1.00-2.00 2.00-3.00 4.00-5.00");
            drag (EditTool::erase, 2.5, 2.5);
            expectClips ("ripple: erase closes the gap", "1.00-2.00 3.00-4.00");
            timeline.rippleEdit = false;
            drag (EditTool::erase, 1.5, 3.5);
            expectClips ("erase: a drag takes them all", "");

            timeline.activeTool = EditTool::select;
            timeline.clearSelectedClip();
            audioEngine.deleteTrack (midi);
            tree.setProperty (IDs::snapInterval, oldSnap, nullptr);

            // The loop bar: both ends, and the middle. A beat's grid, 0.5 s.
            {
                auto& transport = audioEngine.getEdit().getTransport();
                const auto oldRange = transport.getLoopRange();
                auto range = [&]
                {
                    const auto r = transport.getLoopRange();
                    return juce::String (r.getStart().inSeconds(), 2) + "-" + juce::String (r.getEnd().inSeconds(), 2);
                };
                tree.setProperty (IDs::snapInterval, 1.0, nullptr);
                transport.setLoopRange ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) });
                auto dragLoop = [&] (double from, double to, float nudge)
                {
                    const float barY = timeline.loopBarArea().getCentreY();
                    dragMouse (timeline, { timeline.timeToX (from) + nudge, barY }, { timeline.timeToX (to) + nudge, barY });
                };
                dragLoop (2.0, 4.02, -2.0f);
                check ("loop bar: drag the end", range() == "0.00-4.00", range());
                dragLoop (0.0, 1.02, 2.0f);
                check ("loop bar: drag the start", range() == "1.00-4.00", range());
                dragLoop (2.0, 3.02, 0.0f);
                check ("loop bar: drag the middle", range() == "2.00-5.00", range());
                transport.setLoopRange (oldRange);
                tree.setProperty (IDs::snapInterval, oldSnap, nullptr);
            }

            // The adaptive grid follows the zoom; choosing a step ends it.
            tree.setProperty (IDs::snapAdaptive, true, nullptr);
            const double start = timeline.getStartTime();
            timeline.zoomToTimeRange (0.0, 4.0);
            timeline.syncAdaptiveGrid();
            const double fine = tree.getProperty (IDs::snapInterval);
            timeline.zoomToTimeRange (0.0, 600.0);
            timeline.syncAdaptiveGrid();
            const double coarse = tree.getProperty (IDs::snapInterval);
            check ("adaptive grid follows the zoom", fine <= 0.125 && coarse >= 4.0,
                   Aerion::Grid::nameOf (fine) + " close up, " + Aerion::Grid::nameOf (coarse) + " far out");
            tree.setProperty (IDs::snapAdaptive, false, nullptr);
            tree.setProperty (IDs::snapInterval, oldSnap, nullptr);
            timeline.zoomToTimeRange (start, start + 16.0);
            timeline.scrollTo (0.0, 0);

            // Selecting tracks by their headers: Ctrl / Cmd adds and removes, Shift takes a range.
            {
                const auto rows = timeline.getVisibleRows();
                auto click = [&] (int row, juce::ModifierKeys mods)
                {
                    const juce::Point<float> at (200.0f, (float) (timeline.rulerH() + rows[row].y + 12));
                    const auto now = juce::Time::getCurrentTime();
                    const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at,
                                              mods.withFlags (juce::ModifierKeys::leftButtonModifier),
                                              juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                              juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                              juce::MouseInputSource::defaultTiltY, &timeline, &timeline, now, at, now, 1, false);
                    timeline.mouseDown (e);
                    timeline.mouseUp (e);
                };
                auto selected = [&]
                {
                    juce::StringArray out;
                    const auto tracks = timeline.getSelectedTracks();
                    for (int i = 0; i < rows.size(); ++i)
                        if (tracks.contains (rows[i].track))
                            out.add (juce::String (i));
                    return out.joinIntoString (" ");
                };
                const juce::ModifierKeys ctrl (juce::ModifierKeys::commandModifier), shift (juce::ModifierKeys::shiftModifier);
                juce::StringArray got;
                click (0, {});     got.add (selected());
                click (2, ctrl);   got.add (selected());
                click (0, ctrl);   got.add (selected());
                click (1, {});     got.add (selected());
                click (3, shift);  got.add (selected());
                click (0, shift);  got.add (selected());
                click (2, {});     got.add (selected());
                const auto result = got.joinIntoString (" | ");
                check ("select several tracks", result == "0 | 0 2 | 2 | 1 | 1 2 3 | 0 1 | 2", result);
            }

            // Several selected tracks go together; pressed without a drag, one of them is selected alone.
            {
                const auto before = timeline.getVisibleRows();
                const auto now = juce::Time::getCurrentTime();
                auto event = [&] (int from, int y, juce::ModifierKeys mods, bool moved)
                {
                    const juce::Point<float> start (200.0f, (float) (timeline.rulerH() + before[from].y + 12)), at (200.0f, (float) y);
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), moved ? at : start, mods.withFlags (juce::ModifierKeys::leftButtonModifier),
                                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &timeline, &timeline, now, start, now, 1, moved);
                };
                auto press = [&] (int row, juce::ModifierKeys mods) { timeline.mouseDown (event (row, 0, mods, false)); timeline.mouseUp (event (row, 0, mods, false)); };
                auto order = [&]
                {
                    juce::String s;
                    for (auto& row : timeline.getVisibleRows())
                        for (int i = 0; i < 4; ++i)
                            if (row.track == before[i].track) s << i;
                    return s;
                };
                press (0, {});
                press (1, juce::ModifierKeys (juce::ModifierKeys::commandModifier));
                const int to = timeline.rulerH() + before[2].y + before[2].height - 4;   // below the third
                timeline.mouseDown (event (1, 0, {}, false));
                timeline.mouseDrag (event (1, to, {}, true));
                timeline.mouseUp (event (1, to, {}, true));
                const auto moved = order();
                const int still = timeline.getSelectedTracks().size();
                audioEngine.getUndoManager().undo();
                const auto back = order();
                press (1, {});
                const int alone = timeline.getSelectedTracks().size();
                check ("drag several tracks", moved == "2013" && still == 2 && back == "0123" && alone == 1, moved + ", " + juce::String (still) + " selected, " + back + ", " + juce::String (alone));
            }

            // A folder shows what is inside, also when it is folded, and not what is muted.
            {
                auto rows = timeline.getVisibleRows();
                tracktion::AudioTrack* withClips = nullptr;
                for (auto& row : rows)
                    if (auto* a = dynamic_cast<tracktion::AudioTrack*> (row.track); a != nullptr && withClips == nullptr && ! a->getClips().isEmpty())
                        withClips = a;
                auto* folder = audioEngine.addFolderTrack();
                auto lane = [&]
                {
                    timeline.scrollTo (0.0, 0);
                    for (auto& row : timeline.getVisibleRows())
                        if (row.track == folder)
                        {
                            timeline.scrollTo (0.0, juce::jmax (0, row.y - 40));
                            return timeline.createComponentSnapshot ({ timeline.kHeaderWidth, timeline.rulerH() + row.y - timeline.getScrollY(), 600, row.height - 2 });
                        }
                    return juce::Image();
                };
                auto different = [] (const juce::Image& a, const juce::Image& b)
                {
                    int n = 0;
                    for (int py = 0; py < juce::jmin (a.getHeight(), b.getHeight()); ++py) for (int px = 0; px < juce::jmin (a.getWidth(), b.getWidth()); ++px) n += a.getPixelAt (px, py) != b.getPixelAt (px, py);
                    return n;
                };
                audioEngine.moveTracksAfter ({ withClips }, nullptr, folder);
                lane();   // starts reading the files
                pumpMessages (1500);
                const auto full = lane();
                if (auto dir = stringArg (args, "--drag-picture"); dir.isNotEmpty())
                    writeSnapshot (timeline, 1.25f, juce::File::getCurrentWorkingDirectory().getChildFile (dir).getChildFile ("timeline_folder.png"));
                withClips->setMute (true);
                const auto muted = lane();
                audioEngine.moveTracksAfter ({ withClips }, folder, nullptr);
                const int left = different (lane(), muted);
                withClips->setMute (false);
                const int shown = different (full, muted);
                audioEngine.moveTracksAfter ({ withClips }, nullptr, nullptr);
                audioEngine.deleteTrack (folder);
                timeline.scrollTo (0.0, 0);
                check ("a folder shows what is inside", shown > 500 && left == 0, juce::String (shown) + " pixels, " + juce::String (left) + " when muted");
            }

            // A clip dragged over another track: see-through where it would land, and gone again elsewhere.
            {
                const auto rows = timeline.getVisibleRows();
                auto* track = rows.isEmpty() ? nullptr : dynamic_cast<tracktion::AudioTrack*> (rows[0].track);
                if (track != nullptr && rows.size() > 2 && ! track->getClips().isEmpty())
                {
                    tracktion::Clip::Ptr clip = track->getClips().getFirst();
                    const auto was = clip->getPosition().getStart();
                    timeline.zoomToTimeRange (0.0, juce::jmax (4.0, clip->getPosition().getEnd().inSeconds() * 1.5));
                    timeline.scrollTo (0.0, 0);
                    const float x = timeline.timeToX ((was + clip->getPosition().getLength() * 0.5).inSeconds());
                    auto place = [&] (int row, float dx = 0.0f) { return juce::Point<float> (x + dx, (float) (timeline.rulerH() + rows[row].y + rows[row].height / 2)); };
                    const auto now = juce::Time::getCurrentTime();
                    auto event = [&] (juce::Point<float> at, bool moved)
                    {
                        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                                 juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &timeline, &timeline, now, place (0), now, 1, moved);
                    };
                    auto laneOf = [&] (int row) { return timeline.createComponentSnapshot ({ timeline.kHeaderWidth, timeline.rulerH() + rows[row].y + 2, timeline.getWidth() - timeline.kHeaderWidth - 20, rows[row].height - 4 }); };
                    auto differs = [] (const juce::Image& a, const juce::Image& b)
                    {
                        int n = 0;
                        for (int py = 0; py < a.getHeight(); ++py) for (int px = 0; px < a.getWidth(); ++px) n += a.getPixelAt (px, py) != b.getPixelAt (px, py);
                        return n;
                    };
                    timeline.mouseDown (event (place (0), false));
                    const auto empty = laneOf (2);
                    timeline.mouseDrag (event (place (2), true));
                    const int shown = differs (empty, laneOf (2));
                    const auto left = laneOf (0);              // it is not in two places at once
                    if (auto dir = stringArg (args, "--drag-picture"); dir.isNotEmpty())
                        writeSnapshot (timeline, 1.25f, juce::File::getCurrentWorkingDirectory().getChildFile (dir).getChildFile ("timeline_drag.png"));
                    timeline.mouseDrag (event (place (0), true));
                    const int gone = differs (empty, laneOf (2)), taken = differs (left, laneOf (0));
                    timeline.mouseDrag (event (place (2), true));
                    timeline.mouseUp (event (place (2), true));
                    const bool landed = clip->getTrack() == rows[2].track;
                    audioEngine.getUndoManager().undo();
                    const bool back = ! track->getClips().isEmpty() && std::abs ((track->getClips().getFirst()->getPosition().getStart() - was).inSeconds()) < 1.0e-6;
                    timeline.repaint();
                    check ("a clip shows on the track it is dragged to", shown > 500 && taken > 500 && gone == 0 && landed && back,
                           juce::String (taken) + " pixels left its own, " + juce::String (shown) + " there, then " + juce::String (gone) + (landed ? ", landed" : ", not landed") + (back ? ", undone" : ", not undone"));
                }
            }

            // All automation: shown on every track, hidden again.
            const bool before = timeline.isAnyAutomationShown();
            timeline.toggleAllAutomation();
            const bool after = timeline.isAnyAutomationShown();
            timeline.toggleAllAutomation();
            check ("show and hide all automation", before != after && timeline.isAnyAutomationShown() == before, after ? "shown" : "hidden");
        }

        // Follow Playback: playing frame by frame (60 per second), the
        // playhead stays in view; a scroll away by hand is left alone; a jump
        // brings the view back; switched off, the view never moves.
        {
            const float laneLeft = (float) Timeline::kHeaderWidth;
            const float laneRight = (float) (timeline.getWidth() - Timeline::kVScrollW);
            auto inView = [&] (double t) { const float x = timeline.timeToX (t); return x >= laneLeft && x < laneRight; };
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };

            timeline.scrollTo (0.0, 0);
            timeline.setFollowPlayback (true);
            timeline.followPlayhead (0.0, false);

            int pages = 0, outOfView = 0;
            double t = 0.0;
            for (; t < 40.0; t += 1.0 / 60.0)
            {
                const double before = timeline.getStartTime();
                timeline.followPlayhead (t, true);
                pages += timeline.getStartTime() != before ? 1 : 0;
                outOfView += inView (t) ? 0 : 1;
            }
            check ("follow: playhead stays in view", outOfView == 0 && pages > 0,
                   juce::String (pages) + " pages, " + juce::String (outOfView) + " frames out of view");

            timeline.scrollTo (timeline.getScrollPx() + 5000.0, 0);
            const double awayStart = timeline.getStartTime();
            for (int i = 0; i < 120; ++i, t += 1.0 / 60.0)
                timeline.followPlayhead (t, true);
            check ("follow: scroll away is kept", timeline.getStartTime() == awayStart,
                   "view at " + juce::String (timeline.getStartTime(), 1) + " s");

            timeline.followPlayhead (3.0, true);   // playback jumps back
            check ("follow: a jump is followed", inView (3.0),
                   "view at " + juce::String (timeline.getStartTime(), 1) + " s");

            timeline.setFollowPlayback (false);
            timeline.scrollTo (0.0, 0);
            timeline.followPlayhead (0.0, false);
            for (t = 0.0; t < 40.0; t += 1.0 / 60.0)
                timeline.followPlayhead (t, true);
            check ("follow off: view stays put", timeline.getStartTime() == 0.0,
                   "view at " + juce::String (timeline.getStartTime(), 1) + " s");

            timeline.followPlayhead (0.0, false);
            timeline.updateScrollBar();
        }

        // Trackpads: a sideways swipe scrolls sideways, Ctrl / Cmd with the
        // wheel and a pinch zoom around the pointer. The zoom is put back.
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };

            timeline.scrollTo (0.0, 0);
            wheel (timeline, 0.0f, -0.5f);   // two fingers moving left
            check ("trackpad: sideways swipe", timeline.getStartTime() > 0.0 && timeline.getScrollY() == 0,
                   "view at " + juce::String (timeline.getStartTime(), 2) + " s");

            const float px = (float) timeline.getLocalBounds().getCentreX();
            const double timeUnderPointer = timeline.xToTime (px);
            const float widthOf10s = timeline.timeToX (10.0) - timeline.timeToX (0.0);
            wheel (timeline, 0.5f, 0.0f, juce::ModifierKeys::commandModifier);
            const float zoomed = timeline.timeToX (10.0) - timeline.timeToX (0.0);
            check ("Ctrl / Cmd + wheel zooms", zoomed > widthOf10s * 1.04f
                                                && std::abs (timeline.xToTime (px) - timeUnderPointer) < 0.05,
                   juce::String (widthOf10s, 0) + " -> " + juce::String (zoomed, 0) + " px per 10 s");

            timeline.mouseMagnify (eventAtCentre (timeline), 1.5f);
            const float pinched = timeline.timeToX (10.0) - timeline.timeToX (0.0);
            check ("trackpad: pinch zooms", std::abs (pinched / zoomed - 1.5f) < 0.02f,
                   juce::String (zoomed, 0) + " -> " + juce::String (pinched, 0) + " px per 10 s");

            timeline.mouseMagnify (eventAtCentre (timeline), 1.0f / (1.5f * 1.05f));
            timeline.scrollTo (0.0, 0);
            timeline.updateScrollBar();
        }

        // The menus as the macOS menu bar gets them (the model is compiled on
        // every platform, so this runs here too).
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };
            auto texts = [] (const juce::PopupMenu& m)
            {
                juce::StringArray out;
                for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
                    if (! it.getItem().isSeparator)
                        out.add (it.getItem().text);
                return out;
            };

            // Every action, so all items are there; Undo and Redo report back.
            Aerion::ActionRegistry actions;
            bool undone = false, redone = false;
            for (auto& a : actions.getActions())
                if (a.rebindable)
                    actions.add (a.id, [] {});
            actions.add ("edit.undo", [&] { undone = true; });
            actions.add ("edit.redo", [&] { redone = true; });

            DAWMenuBar bar;
            bar.actions = &actions;
            bar.keymap = &audioEngine.getKeymap();
            DAWMenuBar::SystemMenuBar systemMenus (bar);

            const auto windowsSave = texts (bar.buildMenu (0)).joinIntoString ("|");
            check ("in-window menus show shortcuts", windowsSave.contains ("Save Project\t"), windowsSave.substring (0, 60));

            bar.inMacMenuBar = true;
            int refreshed = 0, items = 0, withTab = 0;
            bar.onBeforeMenuOpen = [&] { ++refreshed; };
            const auto names = systemMenus.getMenuBarNames();
            juce::StringArray all;
            for (int i = 0; i < names.size(); ++i)
                for (auto& t : texts (systemMenus.getMenuForIndex (i, names[i])))
                {
                    ++items;
                    withTab += t.containsChar ('\t') ? 1 : 0;
                    all.add (t);
                }
            check ("mac menus: all menus, refreshed", names.size() == 9 && refreshed == 9 && items > 40,
                   juce::String (names.size()) + " menus, " + juce::String (items) + " items");
            check ("mac menus: no shortcut text", withTab == 0, juce::String (withTab) + " items with a tab");
            // About and Check for Updates move to the application menu; File's
            // Audio Settings too (Settings there), Audio's stays.
            int audioSettings = 0;
            for (auto& t : all) audioSettings += t == "Audio Settings..." ? 1 : 0;
            check ("mac menus: app items moved", ! all.contains ("About Aerion DAW") && ! all.contains ("Check for Updates...")
                                                  && audioSettings == 1 && all.contains ("Rescan Plugins"),
                   "Audio Settings in " + juce::String (audioSettings) + " menu(s)");

            const auto appItems = texts (systemMenus.applicationMenuItems()).joinIntoString (", ");
            check ("mac application menu", appItems == "About Aerion DAW, Check for Updates..., Settings...", appItems);

            systemMenus.menuItemSelected (actions.menuIdFor ("edit.undo"), 1);   // Edit > Undo
            check ("mac menus: click runs action", undone, undone ? "Edit > Undo ran" : "nothing ran");

            // Native shortcuts: an item with a bound key is tied to the command
            // manager, whose mapping for the item's ID is the keymap's key, and
            // still runs its own command through its action.
            auto findItem = [] (juce::PopupMenu& m, const juce::String& text) -> juce::PopupMenu::Item*
            {
                for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
                    if (it.getItem().text == text)
                        return &it.getItem();
                return nullptr;
            };
            auto keyShown = [&] (juce::PopupMenu::Item* item)
            {
                if (item == nullptr || item->commandManager == nullptr)
                    return juce::KeyPress();
                return item->commandManager->getKeyMappings()->getKeyPressesAssignedToCommand (item->itemID).getFirst();
            };

            auto& keymap = audioEngine.getKeymap();
            auto fileMenu = systemMenus.getMenuForIndex (0, names[0]);
            auto editMenu = systemMenus.getMenuForIndex (1, names[1]);
            auto transportMenu = systemMenus.getMenuForIndex (6, names[6]);
            const bool saveOk  = keyShown (findItem (fileMenu, "Save Project")) == keymap.get ("file.save");
            const bool redoOk  = keyShown (findItem (editMenu, "Redo")) == keymap.get ("edit.redo");
            const bool followOk = keyShown (findItem (transportMenu, "Follow Playback")) == keymap.get ("transport.follow");
            const bool noMarker = ! all.joinIntoString ("").containsChar (DAWMenuBar::kActionMarker);
            check ("mac menus: native shortcuts", saveOk && redoOk && followOk && noMarker,
                   juce::String ("save ") + (saveOk ? "ok" : "missing") + ", redo " + (redoOk ? "ok" : "missing")
                       + ", follow " + (followOk ? "ok" : "missing") + (noMarker ? "" : ", marker left in text"));

            // Rebinding shows the new key the next time the menu opens.
            const auto originalSave = keymap.get ("file.save");
            keymap.set ("file.save", juce::KeyPress ('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0));
            auto reopened = systemMenus.getMenuForIndex (0, names[0]);
            const bool rebound = keyShown (findItem (reopened, "Save Project")) == keymap.get ("file.save");
            keymap.set ("file.save", originalSave);
            check ("mac menus: rebinding updates", rebound, rebound ? "new key shown" : "old key shown");

            if (auto* redo = findItem (editMenu, "Redo"); redo != nullptr && redo->action != nullptr)
                redo->action();
            check ("mac menus: shortcut item runs", redone, redone ? "Edit > Redo ran" : "nothing ran");

            // Clip and track commands, as the context menus and the palette run them.
            {
                bool idsOk = true;
                for (auto* ids : { &TargetCommands::clipIds(), &TargetCommands::trackIds() })
                    for (auto& id : *ids)
                        idsOk = idsOk && Aerion::ActionRegistry::menuIdFor (id) != 0;

                tracktion::WaveAudioClip* wave = nullptr;
                for (auto* t : tracktion::getAudioTracks (audioEngine.getEdit()))
                    for (auto* c : t->getClips())
                        if (wave == nullptr)
                            wave = dynamic_cast<tracktion::WaveAudioClip*> (c);
                bool clipOk = false, trackOk = false;
                if (wave != nullptr)
                {
                    const bool was = wave->isMuted();
                    clipOk = timeline.runClipCommand ("clip.mute", wave->itemID) && wave->isMuted() != was
                              && TargetCommands::isOn ("clip.mute", *wave) != was
                              && timeline.runClipCommand ("clip.mute", wave->itemID) && wave->isMuted() == was
                              && ! timeline.runClipCommand ("clip.resetWarp", wave->itemID);   // nothing to reset
                    auto& track = *wave->getTrack();
                    trackOk = TargetCommands::run ("track.mono", track, audioEngine) && TargetCommands::isOn ("track.mono", track, audioEngine)
                               && TargetCommands::run ("track.mono", track, audioEngine) && ! TargetCommands::isOn ("track.mono", track, audioEngine)
                               && ! TargetCommands::run ("track.submix", track, audioEngine);   // not a folder
                }
                check ("clip and track commands", idsOk && clipOk && trackOk,
                       juce::String ("ids ") + (idsOk ? "ok" : "missing") + ", clip " + (clipOk ? "ok" : "no") + ", track " + (trackOk ? "ok" : "no"));
            }

            // The Command Palette: search, run, and what cannot run now.
            {
                juce::String ran;
                bool canPaste = false;
                actions.add ("clip.split", [&] { ran = "split"; });
                actions.add ("clip.paste", [&] { ran = "paste"; }, [&] { return canPaste; });
                juce::Component parent;
                parent.setSize (1000, 700);
                CommandPalette palette (actions, audioEngine.getKeymap());
                parent.addChildComponent (palette);
                palette.setBounds (parent.getLocalBounds());
                palette.open();
                const auto all = palette.getListedIds();
                palette.setQuery ("split");
                const bool found = palette.getListedIds()[0] == "clip.split" && all.size() > 60 && ! all.contains ("app.commandPalette");
                const bool ranSplit = palette.runSelected() && ran == "split" && ! palette.isVisible();
                palette.open();
                palette.setQuery ("paste clip");
                const bool refused = ! palette.runSelected() && ran == "split" && palette.isVisible();
                check ("command palette: finds, runs, refuses", found && ranSplit && refused,
                       juce::String (all.size()) + " commands, found " + (found ? "ok" : "no") + ", ran " + (ranSplit ? "ok" : "no")
                           + ", refused " + (refused ? "ok" : "no"));
            }

            auto appMenu = systemMenus.applicationMenuItems();
            const bool settingsOk = keyShown (findItem (appMenu, "Settings...")) == keymap.get ("app.settings");
            check ("mac application menu: Settings key", settingsOk, settingsOk ? "shown" : "missing");
        }

            // Timeline multi-clip selection: selecting two clips and toggling the primary promotes the second.
        if (audioEngine.getAudioTracks().size() >= 2
            && ! audioEngine.getAudioTracks()[0]->getClips().isEmpty()
            && ! audioEngine.getAudioTracks()[1]->getClips().isEmpty())
        {
            auto* c0 = audioEngine.getAudioTracks()[0]->getClips()[0];
            auto* c1 = audioEngine.getAudioTracks()[1]->getClips()[0];
            timeline.setSelectedClips ({ c0, c1 });
            const bool bothSelected = timeline.isClipSelected (c0) && timeline.isClipSelected (c1)
                                   && timeline.getSelectedClips().size() == 2;
            timeline.toggleClipInSelection (c0);
            const bool promoted = ! timeline.isClipSelected (c0) && timeline.isClipSelected (c1)
                               && timeline.selectedClip == c1 && timeline.getSelectedClips().size() == 1;
            timeline.clearSelectedClip();
            const bool ok = bothSelected && promoted && ! timeline.hasSelectedClips();
            std::cout << "  " << juce::String ("timeline clip multi-select").paddedRight (' ', 32)
                      << (ok ? "ok (select 2, promote, clear)" : "FAILED") << std::endl;
            failures += ok ? 0 : 1;

            // A box around clips selects them; dragging one takes the others along; one Undo puts all back.
            {
                auto check = [&] (const char* name, bool passed, const juce::String& detail)
                {
                    std::cout << "  " << juce::String (name).paddedRight (' ', 32) << (passed ? "ok" : "FAILED") << (detail.isEmpty() ? "" : " (" + detail + ")") << std::endl;
                    failures += passed ? 0 : 1;
                };
                auto& tree = projectData.getProjectTree();
                const bool oldSnap = tree.getProperty (IDs::snapEnabled), oldRipple = timeline.rippleEdit;
                tree.setProperty (IDs::snapEnabled, false, nullptr);
                timeline.rippleEdit = false;
                timeline.scrollTo (0.0, 0);
                timeline.activeTool = EditTool::select;
                audioEngine.getUndoManager().beginNewTransaction();

                auto tracks = audioEngine.getAudioTracks();
                auto starts = [&] { std::vector<double> s; for (int t = 0; t < 2; ++t) for (auto* c : tracks[t]->getClips()) s.push_back (c->getPosition().getStart().inSeconds()); return s; };
                const auto original = starts();
                const auto rows = timeline.getVisibleRows();
                auto rowOf = [&] (int t) { for (auto& r : rows) if (r.track == tracks[t]) return r; return rows[0]; };
                auto middle = [&] (tracktion::Clip* c, int t) { const auto p = c->getPosition(); return juce::Point<float> (timeline.timeToX (p.getStart().inSeconds() + p.getLength().inSeconds() * 0.5), (float) (timeline.rulerH() + rowOf (t).y + timeline.getLaneHeight (tracks[t]) * 0.6f)); };

                // Move the pair to where there is empty space before them.
                for (auto* c : { c0, c1 }) c->setStart (tracktion::TimePosition::fromSeconds (2.0), false, true);
                for (int t = 0; t < 2; ++t) for (auto* c : tracks[t]->getClips()) if (c != c0 && c != c1) c->setStart (c->getPosition().getStart() + tracktion::TimeDuration::fromSeconds (500.0), false, true);
                const juce::Point<float> from (timeline.timeToX (0.5), (float) (timeline.rulerH() + rowOf (0).y + 6)),
                                         to (timeline.timeToX (2.3), (float) (timeline.rulerH() + rowOf (1).y + 20));
                timeline.clearSelectedClip();
                dragMouse (timeline, from, to);
                const bool boxed = timeline.getSelectedClips().size() == 2 && timeline.isClipSelected (c0) && timeline.isClipSelected (c1);
                check ("a box selects the clips in it", boxed, juce::String (timeline.getSelectedClips().size()) + " of 2");

                const auto placed = starts();
                audioEngine.getUndoManager().beginNewTransaction();
                const auto grab = middle (c1, 1);
                dragMouse (timeline, grab, grab.translated ((float) (timeline.timeToX (1.0) - timeline.timeToX (0.0)), 0));
                const double a = c0->getPosition().getStart().inSeconds(), b = c1->getPosition().getStart().inSeconds();
                check ("dragging one selected clip moves all", std::abs (a - 3.0) < 0.05 && std::abs (b - 3.0) < 0.05, juce::String (a, 2) + " s, " + juce::String (b, 2) + " s");
                audioEngine.undo();
                check ("one Undo puts them all back", starts() == placed, "");

                timeline.setSelectedClips ({ c0, c1 });
                const auto early = middle (c0, 0);
                dragMouse (timeline, early, early.translated (-(float) (timeline.timeToX (5.0) - timeline.timeToX (0.0)), 0));
                check ("a group stops at the start", c0->getPosition().getStart().inSeconds() < 1.0e-6 && c1->getPosition().getStart().inSeconds() < 1.0e-6, "");
                audioEngine.undo();

                // Alt-drag: copies go, the clips stay; one Undo takes the copies away.
                {
                    auto count = [&] { return tracks[0]->getClips().size() + tracks[1]->getClips().size(); };
                    timeline.setSelectedClips ({ c0, c1 });
                    const int clipsBefore = count();
                    const auto start0 = c0->getPosition().getStart(), start1 = c1->getPosition().getStart();
                    const auto at = middle (c0, 0);
                    const auto second = (float) (timeline.timeToX (1.0) - timeline.timeToX (0.0));
                    dragMouse (timeline, at, at.translated (second, 0), juce::ModifierKeys::altModifier);
                    const auto picked = timeline.getSelectedClips();
                    check ("Alt-drag copies the clips", count() == clipsBefore + 2 && c0->getPosition().getStart() == start0 && c1->getPosition().getStart() == start1
                                                         && picked.size() == 2 && ! picked.contains (c0) && ! picked.contains (c1)
                                                         && std::abs ((picked[0]->getPosition().getStart() - start0).inSeconds() - 1.0) < 0.05,
                           juce::String (count() - clipsBefore) + " more");
                    timeline.clearSelectedClip();
                    audioEngine.undo();
                    check ("one Undo takes the copies away", count() == clipsBefore && starts() == placed, "");

                    timeline.setSelectedClips ({ c0, c1 });
                    dragMouse (timeline, at, at.translated (0.2f, 0), juce::ModifierKeys::altModifier);
                    dragMouse (timeline, at, at, juce::ModifierKeys::altModifier);
                    check ("Alt-click copies nothing on top", count() <= clipsBefore + 2, juce::String (count() - clipsBefore) + " more");
                    timeline.clearSelectedClip();
                    while (count() > clipsBefore && audioEngine.getUndoManager().canUndo()) audioEngine.undo();
                }

                // A command on one selected clip is for all of them, and one step.
                {
                    timeline.setSelectedClips ({ c0, c1 });
                    c1->setMuted (true);
                    audioEngine.getUndoManager().beginNewTransaction();
                    timeline.runClipCommand ("clip.mute", c0->itemID);
                    const bool bothMuted = c0->isMuted() && c1->isMuted();
                    timeline.runClipCommand ("clip.mute", c0->itemID);
                    check ("mute goes the same way on all", bothMuted && ! c0->isMuted() && ! c1->isMuted(), "");

                    auto* w0 = dynamic_cast<tracktion::WaveAudioClip*> (c0); auto* w1 = dynamic_cast<tracktion::WaveAudioClip*> (c1);
                    if (w0 != nullptr && w1 != nullptr)
                    {
                        const float g0 = w0->getGainDB(), g1 = w1->getGainDB();
                        timeline.changeAudioClips (c0->itemID, "Clip Gain", [] (auto& w) { w.setGainDB (w.getGainDB() - 3.0f); });
                        const bool lower = std::abs (w0->getGainDB() - g0 + 3.0f) < 0.01f && std::abs (w1->getGainDB() - g1 + 3.0f) < 0.01f;
                        timeline.runClipCommand ("clip.reverse", c0->itemID);
                        const bool reversed = w0->getIsReversed() && w1->getIsReversed();
                        audioEngine.undo();
                        const bool stepped = ! w0->getIsReversed() && ! w1->getIsReversed() && std::abs (w0->getGainDB() - g0 + 3.0f) < 0.01f;
                        audioEngine.undo();
                        check ("gain and reverse change all, one step each", lower && reversed && stepped && std::abs (w1->getGainDB() - g1) < 0.01f, "");
                    }
                    timeline.setSelectedClips ({ c1 });
                    timeline.runClipCommand ("clip.mute", c0->itemID);
                    check ("a clip outside the selection is on its own", c0->isMuted() && ! c1->isMuted(), "");
                    timeline.runClipCommand ("clip.mute", c0->itemID);
                }

                // Down one track, if there is a third one.
                if (tracks.size() > 2)
                {
                    const auto id0 = c0->itemID, id1 = c1->itemID;
                    timeline.setSelectedClips ({ c0, c1 });
                    const auto p = middle (c0, 0);
                    dragMouse (timeline, p, { p.x, middle (c0, 1).y });
                    auto* n0 = tracktion::findClipForID (audioEngine.getEdit(), id0); auto* n1 = tracktion::findClipForID (audioEngine.getEdit(), id1);
                    check ("a group moves to other tracks", n0 != nullptr && n1 != nullptr && n0->getTrack() == tracks[1] && n1->getTrack() == tracks[2]
                                                             && timeline.getSelectedClips().size() == 2, juce::String (timeline.getSelectedClips().size()) + " still selected");
                    audioEngine.undo();
                    c0 = tracktion::findClipForID (audioEngine.getEdit(), id0); c1 = tracktion::findClipForID (audioEngine.getEdit(), id1);
                    check ("and back with one Undo", c0->getTrack() == tracks[0] && c1->getTrack() == tracks[1], "");
                }

                timeline.setSelectedClips ({ c0, c1 });
                const auto click = middle (c1, 1);
                {
                    const auto now = juce::Time::getCurrentTime();
                    auto event = [&] (juce::ModifierKeys mods) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), click, mods, juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                                                                          juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &timeline, &timeline, now, click, now, 1, false); };
                    timeline.mouseDown (event (juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier))); timeline.mouseUp (event ({}));
                    check ("a click in a group selects that clip", timeline.getSelectedClips().size() == 1 && timeline.selectedClip == c1, "");
                }
                timeline.selectAllClips();
                int all = 0; for (auto* t : tracks) all += t->getClips().size();
                check ("Select All Clips", timeline.getSelectedClips().size() == all, juce::String (all) + " clips");

                int i = 0;
                for (int t = 0; t < 2; ++t) for (auto* c : tracks[t]->getClips()) c->setStart (tracktion::TimePosition::fromSeconds (original[(size_t) i++]), false, true);
                timeline.clearSelectedClip();
                timeline.rippleEdit = oldRipple;
                tree.setProperty (IDs::snapEnabled, oldSnap, nullptr);
            }

            // Clip gain envelope + warp markers: Inspector accessibility proxies and Timeline partial repaint.
            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (c0))
            {
                Inspector inspector (audioEngine, projectData);
                inspector.selectedTrack = audioEngine.getAudioTracks()[0];
                inspector.trackIndex    = 0;
                inspector.trackName     = inspector.selectedTrack->getName();
                inspector.setSelectedClip (wave);
                inspector.setSize (280, 760);
                {
                    juce::Image img (juce::Image::ARGB, 280, 760, true);
                    juce::Graphics g (img);
                    inspector.paintEntireComponent (g, false);
                }
                inspector.syncAccessibleControlsNow();
                const auto& ic = inspector.getAccessibleControls();
                const bool inspectorOk = ic.find ("clipPitch") != nullptr
                                      && ic.find ("clipSpeed") != nullptr
                                      && ic.find ("clipFollowTempo") != nullptr
                                      && ic.find ("clipGainEnvelope") != nullptr
                                      && ic.find ("clipWarp") != nullptr;
                std::cout << "  " << juce::String ("inspector clip controls").paddedRight (' ', 32)
                          << (inspectorOk ? "ok (pitch, speed, follow, gain env, warp)" : "FAILED") << std::endl;
                failures += inspectorOk ? 0 : 1;

                // Gain and pitch move the clips selected with the one shown by as much, in one undo step.
                if (auto* other = dynamic_cast<tracktion::WaveAudioClip*> (c1); other != nullptr && ic.find ("clipGain") != nullptr && ic.find ("clipPitch") != nullptr)
                {
                    inspector.getCommandClips = [&] (tracktion::EditItemID id) { return timeline.getCommandClips (id); };
                    timeline.setSelectedClips ({ wave, other });
                    audioEngine.getUndoManager().beginNewTransaction();
                    wave->setGainDB (0.0f); other->setGainDB (-4.0f);
                    const float pitch0 = other->getPitchChange();
                    auto at = [&] (const char* id, float x) { auto r = ic.find (id)->getBounds().toFloat(); return juce::Point<float> (r.getX() + r.getWidth() * x, r.getCentreY()); };

                    dragMouse (inspector, at ("clipGain", 0.5f), at ("clipGain", 0.7f));
                    const float g = wave->getGainDB();
                    const bool moved = g > 5.0f && std::abs (other->getGainDB() - (g - 4.0f)) < 0.01f;
                    audioEngine.undo();
                    const bool back = std::abs (wave->getGainDB()) < 0.01f && std::abs (other->getGainDB() + 4.0f) < 0.01f;
                    dragMouse (inspector, at ("clipPitch", 0.5f), at ("clipPitch", 0.75f));
                    const float p = wave->getPitchChange();
                    const bool pitched = p > 1.0f && std::abs (other->getPitchChange() - pitch0 - p) < 0.01f;
                    audioEngine.undo();
                    const bool unpitched = std::abs (wave->getPitchChange()) < 0.01f && std::abs (other->getPitchChange() - pitch0) < 0.01f;

                    timeline.setSelectedClips ({ other });
                    dragMouse (inspector, at ("clipGain", 0.5f), at ("clipGain", 0.6f));
                    const bool alone = wave->getGainDB() > 1.0f && std::abs (other->getGainDB() + 4.0f) < 0.01f;
                    audioEngine.undo();
                    const bool ok = moved && back && pitched && unpitched && alone;
                    std::cout << "  " << juce::String ("inspector changes selected clips").paddedRight (' ', 32)
                              << (ok ? "ok" : "FAILED") << " (" << g << " dB, " << p << " st, " << moved << back << pitched << unpitched << alone << ")" << std::endl;
                    failures += ok ? 0 : 1;
                    other->setGainDB (0.0f);
                    timeline.clearSelectedClip();
                }

                ClipGainEnvelope::setShown (*wave, true);
                ClipGainEnvelope::addPoint (*wave, 0.25, -6.0f, nullptr);
                ClipGainEnvelope::addPoint (*wave, 1.25,  4.0f, nullptr);
                audioEngine.setClipWarpEnabled (*wave, true);
                audioEngine.insertClipWarpMarker (*wave, 1.0, 1.0);
                audioEngine.moveClipWarpMarker (*wave, 1, 1.25, false);

                const auto clipBounds = timeline.getClipPaintBounds (*wave);
                const auto warpRepaint = checkPartialRepaint (timeline, width, height, clipBounds);
                std::cout << "  " << juce::String ("warped + gain-env clip paint").paddedRight (' ', 32)
                          << warpRepaint.describe() << std::endl;
                failures += warpRepaint.visible > 0 ? 1 : 0;

                ClipGainEnvelope::clearPoints (*wave, nullptr);
                ClipGainEnvelope::setShown (*wave, false);
                audioEngine.resetClipWarpMarkers (*wave);
                audioEngine.setClipWarpEnabled (*wave, false);
            }
        }

        // Transport bar: the optional readouts drop out on narrow windows, the
        // time formats read as documented, and the new controls are accessible.
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };

            Transport bar (audioEngine, projectData);
            bar.setSize (1600, 60);
            const auto& bc = bar.getAccessibleControls();
            const bool wide = bar.isShowingSecondaryTime() && bar.isShowingRecordTime() && bar.isShowingKey() && bar.isShowingMaster()
                           && bc.find ("primaryTime") != nullptr && bc.find ("secondaryTime") != nullptr
                           && bc.find ("key") != nullptr && bc.find ("masterVolume") != nullptr;
            check ("transport: 1600 px shows all", wide, juce::String (bc.size()) + " controls");

            settleMeters();
            const auto masterRepaint = checkPartialRepaint (bar, 1600, 60, bar.getMasterBounds());
            check ("transport: master meter repaint", masterRepaint.visible == 0, masterRepaint.describe());

            bar.setSize (900, 60);
            const bool narrow = ! bar.isShowingSecondaryTime() && ! bar.isShowingRecordTime()
                             && bc.find ("primaryTime") != nullptr && bc.find ("secondaryTime") == nullptr;
            check ("transport: 900 px drops extras", narrow,
                   juce::String ("key ") + (bar.isShowingKey() ? "shown" : "hidden") + ", master " + (bar.isShowingMaster() ? "shown" : "hidden"));

            const auto t0 = bar.formatTime (Transport::TimeFormat::bars, 0.0);
            const auto t1 = bar.formatTime (Transport::TimeFormat::seconds, 65.25);
            const auto t2 = bar.formatTime (Transport::TimeFormat::seconds, 3725.5);
            check ("transport time formats", t0 == "1.1.1.000" && t1 == "1:05.250" && t2 == "1:02:05.500",
                   t0 + ", " + t1 + ", " + t2);
        }

        // Insert rack under the console: one card per plugin with its knobs,
        // reachable by keyboard, and partial repaints that match a full one.
        if (auto tracks = audioEngine.getAudioTracks(); ! tracks.isEmpty())
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };

            auto* t = tracks.getFirst();
            tracktion::Plugin::Ptr eq = audioEngine.getEdit().getPluginCache()
                                            .createNewPlugin (tracktion::EqualiserPlugin::xmlTypeName, {});
            t->pluginList.insertPlugin (eq, -1, nullptr);

            InsertRack rack (audioEngine);
            rack.getPlugins = [] (tracktion::Track* track)
            {
                juce::Array<tracktion::Plugin*> shown;
                for (auto* p : track->pluginList)
                    if (dynamic_cast<tracktion::EqualiserPlugin*> (p) != nullptr)
                        shown.add (p);
                return shown;
            };

            const int rackH = InsertRack::kPreferredH + 20;
            rack.setBounds (0, 0, width, rackH);
            rack.setTrack (t);
            {
                juce::Image img (juce::Image::ARGB, width, rackH, true);
                juce::Graphics g (img);
                rack.paintEntireComponent (g, false);
            }
            rack.syncAccessibleControlsNow();

            const auto prefix = "rack:" + juce::String (eq->itemID.getRawID()) + ":";
            const auto& rc = rack.getAccessibleControls();
            int eqCount = 0;
            for (auto* p : t->pluginList)
                eqCount += dynamic_cast<tracktion::EqualiserPlugin*> (p) != nullptr ? 1 : 0;

            const bool cardsOk = rack.getNumCards() == eqCount
                              && rc.find (prefix + "knob7") != nullptr && rc.find (prefix + "power") != nullptr
                              && rc.find (prefix + "menu") != nullptr && rc.find ("rack:add") != nullptr
                              && rc.find (prefix + "preset") != nullptr;
            check ("insert bar: slots and 8 knobs", cardsOk, juce::String (rack.getNumCards()) + " slots, "
                                                            + juce::String (rc.size()) + " controls");

            auto params = audioEngine.getRackParameters (*eq);
            bool keyOk = false;
            if (auto* knob = rc.find (prefix + "knob0"); knob != nullptr && ! params.isEmpty())
            {
                params[0]->setNormalisedParameter (0.5f, juce::sendNotification);
                knob->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
                keyOk = std::abs (params[0]->getCurrentNormalisedValue() - 0.51f) < 0.002f;
            }
            check ("insert bar: Up turns a knob", keyOk,
                   params.isEmpty() ? juce::String ("no parameters") : juce::String (params[0]->getCurrentNormalisedValue(), 3));

            const auto rackRepaint = checkPartialRepaint (rack, width, rackH,
                                                          juce::Rectangle<int> (60, InsertRack::kChromeH, 260, 70));
            check ("insert bar: partial repaint", rackRepaint.visible == 0, rackRepaint.describe());

            {   // Removed after the paint, before its controls are brought up to date.
                eq->deleteFromParent();
                eq = nullptr;
                rack.syncAccessibleControlsNow();
                check ("insert bar: a plugin removed meanwhile", rack.getAccessibleControls().find (prefix + "power") == nullptr, juce::String());
            }
            rack.setTrack (nullptr);
        }

        // Moving plugins within the insert bar: picked up anywhere that is no control, dropped anywhere in the chain.
        if (auto tracks = audioEngine.getAudioTracks(); ! tracks.isEmpty())
        {
            auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
            {
                std::cout << "  " << name.paddedRight (' ', 32) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
                failures += ok ? 0 : 1;
            };

            auto* t = tracks.getLast();
            std::vector<tracktion::EditItemID> ids;
            for (auto& info : Devices::all())
                if (const juce::String id (info.id); id == "eq" || id == "comp" || id == "reverb" || id == "delay")
                    if (auto p = audioEngine.addPluginToTrack (t, Devices::describe (info)))
                        ids.push_back (p->itemID);

            {
                InsertRack rack (audioEngine);
                const int rackH = InsertRack::kPreferredH + 20;
                rack.setBounds (0, 0, 700, rackH);
                rack.setTrack (t);
                auto paint = [&] { juce::Image img (juce::Image::ARGB, 700, rackH, true); juce::Graphics g (img); rack.paintEntireComponent (g, false); };
                paint();
                rack.syncAccessibleControlsNow();
                const auto first = AudioEngineManager::getInsertDevices (t);
                const int count = first.size();
                check ("move plugins: two or more in the bar", ids.size() >= 2 && count >= 2, juce::String (count) + " plugins");

                if (count >= 2)
                {
                    const auto prefix = "rack:" + juce::String (first[0]->itemID.getRawID()) + ":";
                    const auto& rc = rack.getAccessibleControls();
                    auto* preset = rc.find (prefix + "preset");
                    auto* power = rc.find (prefix + "power");
                    check ("move plugins: the preset name is a handle", preset != nullptr && rack.canPickUpAt (preset->getBounds().getCentre()), juce::String());
                    check ("move plugins: the power button is not", power != nullptr && ! rack.canPickUpAt (power->getBounds().getCentre()), juce::String());

                    auto order = [&] { juce::Array<juce::uint64> o; for (auto* p : AudioEngineManager::getInsertDevices (t)) o.add (p->itemID.getRawID()); return o; };
                    auto drop = [&] (int from, int x) { rack.dropped ("INSERT:" + juce::String (order()[from]), x); paint(); };

                    auto want = order();
                    want.move (0, count - 1);
                    drop (0, 100000);
                    check ("move plugins: first to last", order() == want, juce::String());
                    want.move (count - 1, 0);
                    drop (count - 1, 0);
                    check ("move plugins: last to first", order() == want, juce::String());
                    drop (0, 0);
                    check ("move plugins: dropped where it was", order() == want, juce::String());

                    // A copy on another track sounds the same.
                    {
                        auto* from = dynamic_cast<tracktion::ExternalPlugin*> (AudioEngineManager::getInsertDevices (t)[0]);
                        auto* target = tracks.getFirst() != t ? tracks.getFirst() : t;
                        int index = -1;   // a knob, not a switch
                        float was = 0;
                        for (int i = 0; from != nullptr && index < 0 && i < from->getNumAutomatableParameters(); ++i)
                        {
                            auto q = from->getAutomatableParameter (i);
                            was = q->getCurrentNormalisedValue();
                            const float wanted = was > 0.5f ? 0.23f : 0.77f;
                            q->setNormalisedParameter (wanted, juce::sendNotification);
                            if (std::abs (q->getCurrentNormalisedValue() - wanted) < 0.02f) index = i;
                            else                                                         q->setNormalisedParameter (was, juce::sendNotification);
                        }
                        if (index >= 0)
                        {
                            auto p = from->getAutomatableParameter (index);
                            auto copy = audioEngine.copyPluginTo (*from, *target);
                            const float got = copy != nullptr ? copy->getAutomatableParameter (index)->getCurrentNormalisedValue() : -1.0f;
                            check ("copy a plugin with its settings", std::abs (got - p->getCurrentNormalisedValue()) < 0.02f && std::abs (got - was) > 0.1f, p->getParameterName() + " " + juce::String (was, 2) + ", set to " + juce::String (p->getCurrentNormalisedValue(), 2) + ", copy " + juce::String (got, 2));
                            if (copy != nullptr) audioEngine.removePlugin (copy.get());
                        }
                    }

                    // Held still at the right edge: the row goes on scrolling to the end.
                    rack.dragOver (rack.getScrollX() + 690);
                    int before = -1;
                    for (int i = 0; i < 1000 && rack.getScrollX() != before; ++i) { before = rack.getScrollX(); rack.scrollWhileDragging(); }
                    rack.dragEnded();
                    check ("move plugins: scrolls while held at an edge", count < 4 || rack.getScrollX() > 24, juce::String (rack.getScrollX()) + " px");
                }
                rack.setTrack (nullptr);
            }
            for (auto id : ids)
                for (auto* p : AudioEngineManager::getInsertDevices (t))
                    if (p->itemID == id) { audioEngine.removePlugin (p); break; }

            {
                // The limiter looks ahead, so it has a delay to show; an EQ has none.
                double seconds = 0;
                for (auto& info : Devices::all())
                    if (juce::String (info.id) == "limiter")
                        if (auto p = audioEngine.addPluginToTrack (t, Devices::describe (info)))
                        {
                            p->baseClassInitialise ({ tracktion::TimePosition(), 48000.0, 512 });   // known once it is ready to play
                            seconds = p->getLatencySeconds();
                            p->baseClassDeinitialise();
                            audioEngine.removePlugin (p.get());
                        }
                check ("insert bar: shows a plugin's delay", InsertRack::delayText (seconds).endsWith (" ms") && InsertRack::delayText (0).isEmpty()
                         && InsertRack::delayText (0.0053) == "5.3 ms" && InsertRack::delayText (0.0427) == "43 ms", "limiter: " + InsertRack::delayText (seconds));
            }

            PluginOverviewWindow window (audioEngine);
            check ("move plugins: also in the Plugin Overview", juce::DragAndDropContainer::findParentDragContainerFor (&window.getRack()) != nullptr, juce::String());
        }

        // A hidden window must follow the graphics engine choice both ways.
        {
            juce::Component probe;
            probe.setSize (64, 64);
            probe.addToDesktop (0);

            if (auto* peer = probe.getPeer(); peer != nullptr && peer->getAvailableRenderingEngines().size() > 1)   // Linux has one
            {
                for (auto choice : { GraphicsEngine::Choice::software, GraphicsEngine::Choice::hardware })
                {
                    GraphicsEngine::applyToAllWindows (choice);
                    const auto engine = peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()];
                    const bool ok = engine.containsIgnoreCase ("software") == (choice == GraphicsEngine::Choice::software);
                    std::cout << "  " << juce::String ("graphics engine -> " + engine).paddedRight (' ', 40)
                              << (ok ? "ok" : "WRONG ENGINE") << std::endl;
                    failures += ok ? 0 : 1;
                }
            }

            probe.removeFromDesktop();
        }

        for (auto& check : checks)
        {
            const auto& name = check.name;
            const auto result = checkPartialRepaint (*check.component, width, check.height, check.region);
            std::cout << "  " << name.paddedRight (' ', 28) << result.describe() << std::endl;
            failures += result.visible > 0 ? 1 : 0;
        }

        // Cutting the clip that is open in the Piano Roll: Tracktion lets go of
        // the clip as it leaves its track, and the editor must still close on it
        // safely afterwards (this crashed with Ctrl+X in the app).
        {
            PianoRollScene scene (audioEngine, projectData, 16, 0, width, pianoRollH);
            bool ok = false;
            if (scene.isReady())
            {
                ok = audioEngine.cutClips ({ scene.clip });
                scene.editor.reset();
            }
            std::cout << "  " << juce::String ("piano roll: cut its own clip").paddedRight (' ', 32)
                      << (ok ? "ok" : "FAILED") << std::endl;
            failures += ok ? 0 : 1;
        }

        // The Piano Roll repaints in full itself, but a window uncovering part
        // of it repaints only that part. With every note selected, the key and
        // row highlights are drawn too.
        {
            PianoRollScene scene (audioEngine, projectData, numNotes, numCC, width, pianoRollH);
            const bool ready = scene.isReady();
            if (! ready || ! scene.selectAll())
            {
                std::cout << "  " << juce::String ("piano roll").paddedRight (' ', 28)
                          << (ready ? "FAILED: Select All Notes shortcut not handled" : "FAILED: could not create the MIDI clip")
                          << std::endl;
                ++failures;
            }
            else
            {
                const juce::Rectangle<int> slices[] = { { 20, 90, 320, 140 },                       // keys and grid
                                                        { 200, pianoRollH - 190, 400, 176 },        // CC and velocity lanes
                                                        { width - 30, 40, 30, pianoRollH - 60 } };  // right edge, scrollbar
                const char* names[] = { "piano roll keys and grid", "piano roll lower lanes", "piano roll right edge" };

                for (int i = 0; i < 3; ++i)
                {
                    const auto result = checkPartialRepaint (*scene.editor, width, pianoRollH, slices[i]);
                    std::cout << "  " << juce::String (names[i]).paddedRight (' ', 28) << result.describe() << std::endl;
                    failures += result.visible > 0 ? 1 : 0;
                }
            }
        }

        if (failures > 0)
        {
            sourceFile.deleteFile();
            return 2;
        }
    }

    for (auto& renderer : renderersFromArgs (stringArg (args, "--renderer")))
    {
        std::cout << std::endl << "[" << renderer.name << " renderer]" << std::endl;
        gRendererName = renderer.name;

        const auto full = timePaint (timeline, width, height, frames, fullArea, *renderer.type);
        report ("timeline full repaint", full);

        // With profiling on, isolates the per-zone breakdown of a full repaint.
        if (args.contains ("--full-only"))
            continue;

        const auto playhead = timePaint (timeline, width, height, frames, playheadStrip, *renderer.type);
        report ("timeline strip, no cache", playhead);

        // What playback actually costs now: the strip comes from the cached layer.
        report ("playhead move (layered)",
                timePaint (layers, width, height, frames, playheadStrip, *renderer.type));

        // A mouse-wheel step: the lanes' cached pixels move, only the strip
        // scrolled into view (and the ruler, sideways) is drawn.
        report ("scroll 40 px sideways",
                timeScroll (layers, timeline, frames, 40.0, 0, *renderer.type));
        report ("scroll 60 px down",
                timeScroll (layers, timeline, frames, 0.0, 60, *renderer.type));

        report ("mixer full repaint",
                timePaint (mixer, width, mixerHeight, frames, mixer.getLocalBounds(), *renderer.type));
        report ("mixer meters area",
                timePaint (mixer, width, mixerHeight, frames, mixerMeters, *renderer.type));

        // Icons are drawn from cached rasters; the transport repaints 30 times a
        // second during playback.
        {
            DAWToolbar benchToolbar;
            Transport benchTransport (audioEngine, projectData);
            benchToolbar.setBounds (0, 0, width, 40);
            benchTransport.setBounds (0, 0, width, 60);
            report ("toolbar full repaint",
                    timePaint (benchToolbar, width, 40, frames, benchToolbar.getLocalBounds(), *renderer.type));
            report ("transport full repaint",
                    timePaint (benchTransport, width, 60, frames, benchTransport.getLocalBounds(), *renderer.type));
        }

        if (dragClip != nullptr)
        {
            const auto drag = timeClipDrag (timeline, *dragClip, width, height, frames, *renderer.type);
            report ("clip drag: model update", drag.modelUpdate);
            report ("clip drag: repaint", drag.repaint);
            report ("clip drag: per mouse move", drag.total);
        }

        const double areaRatio = (double) (strip * height) / (double) (width * height);
        const double costRatio = full.avgMs > 0.0 ? playhead.avgMs / full.avgMs : 0.0;

        std::cout << "  playhead strip is " << juce::String (100.0 * areaRatio, 2)
                  << " % of the area but costs " << juce::String (100.0 * costRatio, 1)
                  << " % of a full repaint (the gap is wasted paint)." << std::endl;
    }

    // After the Timeline and Mixer, so its MIDI track is not in their project.
    if (! args.contains ("--full-only"))
    {
        for (auto& renderer : renderersFromArgs (stringArg (args, "--renderer")))
        {
            std::cout << std::endl << "[" << renderer.name << " renderer, piano roll: " << numNotes << " notes, "
                      << numCC << " CC events, " << width << "x" << pianoRollH << "]" << std::endl;
            gRendererName = renderer.name;
            PianoRollScene scene (audioEngine, projectData, numNotes, numCC, width, pianoRollH);
            if (! scene.isReady())
            {
                std::cout << "  could not create the Piano Roll clip" << std::endl;
                break;
            }

            auto& editor = *scene.editor;
            report ("piano roll full repaint",
                    timePaint (editor, width, pianoRollH, frames, editor.getLocalBounds(), *renderer.type));
            // One display frame of playback: the line leaves one strip and enters the next.
            {
                juce::RectangleList<int> moved;
                moved.add (editor.getPlayheadStrip (width / 2));
                moved.add (editor.getPlayheadStrip (width / 2 + 1));
                report ("piano roll strip, no cache",
                        timePaint (editor, width, pianoRollH, frames, moved, *renderer.type));
                // What playback costs: the strips come from the cached layer.
                report ("piano roll playhead move",
                        timePaint (scene.host, width, pianoRollH, frames, moved, *renderer.type));
            }

            scene.selectAll();
            report ("piano roll, all selected",
                    timePaint (editor, width, pianoRollH, frames, editor.getLocalBounds(), *renderer.type));
        }
    }

   #if AERION_ENABLE_PROFILING
    // The benchmark has no UI timer, so flush the probes by hand. rowsDrawn vs
    // rowsInClip is the headline: how many track rows were painted against how
    // many the invalidated region actually needed.
    std::cout << std::endl
              << Aerion::Profiling::Registry::get().flushReport (1.0) << std::endl;
   #endif

    sourceFile.deleteFile();
    return BenchBaseline::finish (args, 0);
}
