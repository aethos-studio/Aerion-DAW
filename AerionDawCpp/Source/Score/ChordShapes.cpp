#include "ChordShapes.h"

namespace Aerion::Score
{
int ChordFrets::lowest() const
{
    int low = 99;
    for (int f : frets) if (f > 0) low = juce::jmin (low, f);
    return low == 99 ? 0 : low;
}
int ChordFrets::highest() const
{
    int high = 0;
    for (int f : frets) high = juce::jmax (high, f);
    return high;
}
juce::String ChordFrets::toText() const
{
    juce::StringArray t;
    for (int f : frets) t.add (f < 0 ? juce::String ("x") : juce::String (f));
    return t.joinIntoString (" ");
}
ChordFrets ChordFrets::fromText (const juce::String& text)
{
    ChordFrets c;
    for (auto& t : juce::StringArray::fromTokens (text, " ", {}))
        if (t.isNotEmpty() && c.frets.size() < 12)
            c.frets.push_back (t == "x" ? -1 : juce::jlimit (0, 36, t.getIntValue()));
    return c;
}
std::vector<int> ChordFrets::pitches (const std::vector<int>& open) const
{
    std::vector<int> out;
    for (size_t i = 0; i < open.size(); ++i) out.push_back (i < frets.size() && frets[i] >= 0 ? open[i] + frets[i] : -1);
    return out;
}

/** How awkward a shape is to play and hear, or a negative number when a hand cannot hold it. */
static float costOf (const std::vector<int>& frets, int position)
{
    const int n = (int) frets.size();
    int first = n, last = -1, sounding = 0, fretted = 0, atBar = 0, opens = 0;
    for (int i = 0; i < n; ++i)
        if (const int f = frets[(size_t) i]; f >= 0)
        {
            first = juce::jmin (first, i); last = i; ++sounding;
            if (f == 0) ++opens;
            else { ++fretted; if (f == position) ++atBar; }
        }
    int inner = 0;
    for (int i = first; i <= last; ++i) inner += frets[(size_t) i] < 0;
    // The first finger can lie across the strings, unless an open one lies under it.
    bool bar = atBar > 1;
    int from = n;
    for (int i = 0; i < n; ++i) if (frets[(size_t) i] == position) { from = i; break; }
    for (int i = from; i < n && bar; ++i) if (frets[(size_t) i] == 0) bar = false;
    const int fingers = bar ? fretted - atBar + 1 : fretted;
    if (fingers > 4 || inner > 1 || sounding < juce::jmin (3, n)) return -1.0f;
    int high = 0;
    for (int f : frets) high = juce::jmax (high, f);
    return 1.1f * (float) juce::jmax (0, position - 1) + 0.55f * (float) fingers + 0.35f * (float) juce::jmax (0, high - position) + (bar ? 0.8f : 0.0f)
         + (high - position > 2 ? 2.0f : 0.0f) + 5.0f * (float) inner + 0.9f * (float) (n - sounding) + 1.2f * (float) (n - 1 - last)
         + (opens > 0 && position > 4 ? 2.5f : 0.0f);
}

std::vector<ChordFrets> findShapes (const AI::Analysis::ChordSegment& chord, const std::vector<int>& open, int most)
{
    const int n = (int) open.size();
    if (! chord.isChord() || n < 3 || n > 8) return {};
    const auto notes = AI::Analysis::chordShape (chord.quality);
    const int bass = chord.bass >= 0 ? chord.bass : chord.root;
    int required = notes.required;
    const int allowed = notes.required | notes.optional | 1 << ((bass - chord.root + 12) % 12);
    int needed = juce::countNumberOfBits ((juce::uint32) required);
    if (needed > n) required = notes.required & ~(1 << 7);

    std::map<std::vector<int>, float> found;
    std::vector<int> frets ((size_t) n, -1);
    for (int position = 1; position <= 12; ++position)
    {
        std::function<void (int, int, bool)> next = [&] (int string, int have, bool begun)
        {
            if (string == n)
            {
                if ((have & required) != required) return;
                if (std::none_of (frets.begin(), frets.end(), [&] (int f) { return f == position; }) && ! (position == 1 && std::all_of (frets.begin(), frets.end(), [] (int f) { return f <= 0; }))) return;
                if (const float cost = costOf (frets, position); cost >= 0.0f)
                {
                    auto [it, added] = found.insert ({ frets, cost });
                    if (! added) it->second = juce::jmin (it->second, cost);
                }
                return;
            }
            auto play = [&] (int f)
            {
                const int pc = (open[(size_t) string] + f) % 12, interval = (pc - chord.root + 12) % 12;
                if ((allowed >> interval & 1) == 0 || (! begun && pc != bass)) return;
                frets[(size_t) string] = f;
                next (string + 1, have | 1 << interval, true);
            };
            play (0);
            for (int f = position; f <= position + 3; ++f) play (f);
            frets[(size_t) string] = -1;
            next (string + 1, have, begun);
        };
        next (0, 0, false);
    }
    std::vector<std::pair<float, std::vector<int>>> list;
    for (auto& [f, cost] : found) list.push_back ({ cost, f });
    std::sort (list.begin(), list.end());
    std::vector<ChordFrets> out;
    for (auto& [cost, f] : list)
    {
        // Not the same shape again with a string less.
        const bool part = std::any_of (out.begin(), out.end(), [&f = f] (auto& o)
        {
            for (size_t i = 0; i < f.size(); ++i) if (f[i] >= 0 && f[i] != o.frets[i]) return false;
            return true;
        });
        if (! part) out.push_back ({ f });
        if ((int) out.size() >= most) break;
    }
    return out;
}

void drawChordDiagram (juce::Graphics& g, juce::Rectangle<float> area, const ChordFrets& c, juce::Colour ink, juce::Font font)
{
    const int n = (int) c.frets.size();
    if (n < 2) return;
    const int rows = juce::jmax (4, c.highest() > 4 ? c.highest() - c.lowest() + 1 : 4), base = c.highest() > 4 ? c.lowest() : 1;
    const float head = area.getHeight() * 0.18f, left = area.getWidth() * 0.16f;
    const auto grid = area.withTrimmedTop (head).withTrimmedLeft (left).withTrimmedRight (area.getWidth() * 0.06f).withTrimmedBottom (1.0f);
    const float across = grid.getWidth() / (float) (n - 1), down = grid.getHeight() / (float) rows;
    g.setColour (ink.withMultipliedAlpha (0.6f));
    for (int i = 0; i < n; ++i) g.fillRect (grid.getX() + across * (float) i - 0.4f, grid.getY(), 0.8f, grid.getHeight());
    for (int r = 0; r <= rows; ++r) g.fillRect (grid.getX(), grid.getY() + down * (float) r - 0.4f, grid.getWidth(), 0.8f);
    g.setColour (ink);
    if (base == 1) g.fillRect (grid.getX() - 0.5f, grid.getY() - 1.6f, grid.getWidth() + 1.0f, 2.0f);
    g.setFont (font);
    const float dot = juce::jmin (across, down) * 0.74f;
    if (base > 1) g.drawText (juce::String (base), juce::Rectangle<float> (area.getX() - left, grid.getY(), left * 2.0f - dot * 0.5f - 1.5f, down), juce::Justification::centredRight, false);
    for (int i = 0; i < n; ++i)
    {
        const float x = grid.getX() + across * (float) i;
        const int f = c.frets[(size_t) i];
        const float size = juce::jmin (head * 0.55f, across * 0.68f);
        const auto sign = juce::Rectangle<float> (size, size).withCentre ({ x, area.getY() + head * 0.45f });
        if (f == 0)     g.drawEllipse (sign, 0.9f);
        else if (f < 0) { g.drawLine ({ sign.getTopLeft(), sign.getBottomRight() }, 0.9f); g.drawLine ({ sign.getTopRight(), sign.getBottomLeft() }, 0.9f); }
        else            g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre ({ x, grid.getY() + down * ((float) (f - base) + 0.5f) }));
    }
}
}
