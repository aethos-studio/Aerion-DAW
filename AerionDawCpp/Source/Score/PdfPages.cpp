#include "PdfPages.h"

namespace Aerion
{
class PdfPages::Context final : public juce::LowLevelGraphicsContext
{
public:
    Context (juce::OutputStream& o, float w, float h) : out (o)
    {
        State s;
        s.transform = juce::AffineTransform (1.0f, 0.0f, 0.0f, 0.0f, -1.0f, h);     // a PDF counts from the bottom
        s.clip = { 0.0f, 0.0f, w, h };
        states.push_back (std::move (s));
    }

    bool isVectorDevice() const override                                 { return true; }
    void setOrigin (juce::Point<int> p) override                         { addTransform (juce::AffineTransform::translation (p.toFloat())); }
    void addTransform (const juce::AffineTransform& t) override          { now().transform = t.followedBy (now().transform); }
    float getPhysicalPixelScaleFactor() const override                   { return 4.0f; }

    bool clipToRectangle (const juce::Rectangle<int>& r) override        { juce::Path p; p.addRectangle (r.toFloat()); clip (p, {}); return ! isClipEmpty(); }
    bool clipToRectangleList (const juce::RectangleList<int>& l) override
    {
        juce::Path p;
        for (auto& r : l) p.addRectangle (r.toFloat());
        clip (p, {});
        return ! isClipEmpty();
    }
    void excludeClipRectangle (const juce::Rectangle<int>&) override     {}
    void clipToPath (const juce::Path& p, const juce::AffineTransform& t) override    { clip (p, t); }
    void clipToImageAlpha (const juce::Image&, const juce::AffineTransform&) override {}
    bool clipRegionIntersects (const juce::Rectangle<int>& r) override   { return getClipBounds().intersects (r); }
    juce::Rectangle<int> getClipBounds() const override                  { return states.back().clip.transformedBy (states.back().transform.inverted()).getSmallestIntegerContainer(); }
    bool isClipEmpty() const override                                    { return states.back().clip.isEmpty(); }

    void saveState() override                                            { out << "q\n"; states.push_back (states.back()); }
    void restoreState() override                                         { if (states.size() > 1) { out << "Q\n"; states.pop_back(); } }
    void beginTransparencyLayer (float) override                         { saveState(); }
    void endTransparencyLayer() override                                 { restoreState(); }

    void setFill (const juce::FillType& f) override                      { now().fill = f.isGradient() ? f.gradient->getColour (0) : f.colour; }
    void setOpacity (float o) override                                   { now().fill = now().fill.withAlpha (o); }
    void setInterpolationQuality (juce::Graphics::ResamplingQuality) override {}

    void fillRect (const juce::Rectangle<int>& r, bool) override         { fillRect (r.toFloat()); }
    void fillRect (const juce::Rectangle<float>& r) override             { juce::Path p; p.addRectangle (r); fillPath (p, {}); }
    void fillRectList (const juce::RectangleList<float>& l) override     { for (auto& r : l) fillRect (r); }
    void fillPath (const juce::Path& p, const juce::AffineTransform& t) override
    {
        if (p.isEmpty() || now().fill.isTransparent()) return;
        const auto c = juce::Colours::white.overlaidWith (now().fill);
        if (c != now().written)
        {
            now().written = c;
            out << number (c.getFloatRed(), 3) << number (c.getFloatGreen(), 3) << number (c.getFloatBlue(), 3) << "rg\n";
        }
        if (trace (p, t)) out << (p.isUsingNonZeroWinding() ? "f\n" : "f*\n");
    }
    void drawImage (const juce::Image&, const juce::AffineTransform&) override {}
    void drawLine (const juce::Line<float>& l) override                  { drawLineWithThickness (l, 1.0f); }

    void setFont (const juce::Font& f) override                          { now().font = f; }
    const juce::Font& getFont() override                                 { return now().font; }
    void drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> places, const juce::AffineTransform& t) override
    {
        const auto font = now().font;
        const auto face = font.getTypefacePtr();
        if (face == nullptr) return;
        const auto size = juce::AffineTransform::scale (font.getHeight() * font.getHorizontalScale(), font.getHeight());
        for (size_t i = 0; i < glyphs.size(); ++i)
        {
            juce::Path p;
            face->getOutlineForGlyph (font.getMetricsKind(), glyphs[i], p);
            fillPath (p, size.translated (places[i]).followedBy (t));
        }
    }
    uint64_t getFrameId() const override                                 { return 0; }

private:
    struct State
    {
        juce::AffineTransform transform;
        juce::Rectangle<float> clip;           // on the page
        juce::Colour fill { juce::Colours::black }, written;
        juce::Font font { juce::FontOptions() };
    };
    State& now()                                                         { return states.back(); }

    static juce::String number (float v, int places = 2)
    {
        if (! std::isfinite (v)) v = 0.0f;
        auto s = juce::String (v, places);
        if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return (s.isEmpty() || s == "-0" ? juce::String ("0") : s) + " ";
    }

    bool trace (const juce::Path& p, const juce::AffineTransform& t)
    {
        const auto all = t.followedBy (now().transform);
        auto put = [&] (float x, float y) { all.transformPoint (x, y); out << number (x) << number (y); };
        juce::Point<float> last;
        bool any = false;
        for (juce::Path::Iterator i (p); i.next();)
        {
            any = true;
            switch (i.elementType)
            {
                case juce::Path::Iterator::startNewSubPath: put (i.x1, i.y1); out << "m\n"; last = { i.x1, i.y1 }; break;
                case juce::Path::Iterator::lineTo:          put (i.x1, i.y1); out << "l\n"; last = { i.x1, i.y1 }; break;
                case juce::Path::Iterator::quadraticTo:
                    put (last.x + (i.x1 - last.x) * 2.0f / 3.0f, last.y + (i.y1 - last.y) * 2.0f / 3.0f);
                    put (i.x2 + (i.x1 - i.x2) * 2.0f / 3.0f, i.y2 + (i.y1 - i.y2) * 2.0f / 3.0f);
                    put (i.x2, i.y2); out << "c\n"; last = { i.x2, i.y2 }; break;
                case juce::Path::Iterator::cubicTo:
                    put (i.x1, i.y1); put (i.x2, i.y2); put (i.x3, i.y3); out << "c\n"; last = { i.x3, i.y3 }; break;
                case juce::Path::Iterator::closePath:       out << "h\n"; break;
            }
        }
        return any;
    }

    void clip (const juce::Path& p, const juce::AffineTransform& t)
    {
        now().clip = now().clip.getIntersection (p.getBoundsTransformed (t.followedBy (now().transform)));
        if (trace (p, t)) out << (p.isUsingNonZeroWinding() ? "W n\n" : "W* n\n");
        else out << "0 0 0 0 re W n\n";
    }

    juce::OutputStream& out;
    std::vector<State> states;
};

void PdfPages::addPage (const std::function<void (juce::Graphics&)>& draw)
{
    juce::MemoryBlock data;
    {
        juce::MemoryOutputStream memory (data, false);
        juce::GZIPCompressorOutputStream squeezed (memory, 6);
        Context context (squeezed, width, height);
        juce::Graphics g (context);
        draw (g);
        squeezed.flush();
    }
    pages.push_back (std::move (data));
}

bool PdfPages::write (juce::OutputStream& to) const
{
    juce::MemoryOutputStream out;
    std::vector<size_t> places;
    auto object = [&] (const juce::String& text) { places.push_back (out.getDataSize()); out << (int) places.size() << " 0 obj\n" << text << "\nendobj\n"; };
    out << "%PDF-1.4\n%";
    for (int i = 0; i < 4; ++i) out.writeByte ((char) 0xe2);
    out << "\n";
    juce::String kids, title ("FEFF");
    for (int i = 0; i < size(); ++i) kids << (4 + i * 2) << " 0 R ";
    for (auto c = name.toUTF16(); ! c.isEmpty(); ) title << juce::String::toHexString ((int) (juce::uint16) *c.getAddress()).paddedLeft ('0', 4), c = juce::CharPointer_UTF16 (c.getAddress() + 1);
    object ("<< /Type /Catalog /Pages 2 0 R >>");
    object ("<< /Type /Pages /Count " + juce::String (size()) + " /Kids [ " + kids + "] >>");
    object ("<< /Title <" + title + "> /Producer (Aerion DAW) >>");
    for (int i = 0; i < size(); ++i)
    {
        object ("<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 " + juce::String (width, 2) + " " + juce::String (height, 2) + " ] /Resources << >> /Contents " + juce::String (5 + i * 2) + " 0 R >>");
        places.push_back (out.getDataSize());
        out << (int) places.size() << " 0 obj\n<< /Length " << (juce::int64) pages[(size_t) i].getSize() << " /Filter /FlateDecode >>\nstream\n";
        out.write (pages[(size_t) i].getData(), pages[(size_t) i].getSize());
        out << "\nendstream\nendobj\n";
    }
    const auto table = out.getDataSize();
    out << "xref\n0 " << (int) places.size() + 1 << "\n0000000000 65535 f \n";
    for (auto p : places) out << juce::String ((juce::int64) p).paddedLeft ('0', 10) << " 00000 n \n";
    out << "trailer\n<< /Size " << (int) places.size() + 1 << " /Root 1 0 R /Info 3 0 R >>\nstartxref\n" << (juce::int64) table << "\n%%EOF\n";
    return to.write (out.getData(), out.getDataSize());
}
}
