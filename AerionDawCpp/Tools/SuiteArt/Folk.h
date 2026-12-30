#pragma once
#include "Gear.h"
#include "../../Source/Devices/FolkShapes.h"

// The instruments of Feywind, laid on an old table. Built to the measurements of
// real ones; what can be played is where FolkShapes.h says.
namespace Art
{
using namespace FolkShapes;

struct Folk : Front
{
    int ebony, bone, steel, brass, silver, dark, gut;

    Folk()
    {
        ebony  = s.add (Front::rough ({ 0.020f, 0.017f, 0.016f }, 0, 0.30f, 0, 60, 0.06f));
        bone   = s.add ({ { 0.62f, 0.55f, 0.42f }, 0, 0.32f, 0, 0.5f, 0.1f });
        steel  = s.add ({ { 0.78f, 0.79f, 0.82f }, 1, 0.20f });
        brass  = s.add (Front::rough ({ 0.86f, 0.60f, 0.24f }, 1, 0.22f, 1, 50, 0.03f));
        silver = s.add (Front::rough ({ 0.86f, 0.87f, 0.88f }, 1, 0.13f, 0, 30, 0.015f));
        dark   = s.add ({ { 0.004f, 0.003f, 0.003f }, 0, 0.9f });
        gut    = s.add ({ { 0.74f, 0.64f, 0.46f }, 0, 0.35f });
        table();
    }

    /** Planks of dark oak, with a plait carved along the edges. */
    void table()
    {
        Material oak { { 0.10f, 0.055f, 0.028f }, 0, 0.52f };
        oak.detail = [] (Material& m, V& n, const Hit&, V p)
        {
            const float px = p.x * 100, py = -p.y * 100, plank = std::floor (py / 86), seam = std::abs (py / 86 - std::round (py / 86)) * 86;
            const float wave = 1.6f * fbm (p.x * 0.7f + plank * 5, p.y * 1.4f), grain = noise (p.x * 1.6f + plank * 9, p.y * 34 + wave * 4), fine = noise (p.x * 9, p.y * 170 + wave * 9, plank);
            m.colour = m.colour * ((0.34f + 0.75f * grain) * (0.75f + 0.45f * fine) * (0.85f + 0.35f * hash ((int) plank, 3)));
            n = unit (n + V { 0, (fine - 0.5f) * 0.20f + (grain - 0.5f) * 0.12f, 0 });
            if (seam < 1.3f) m.colour = m.colour * 0.12f;
            for (float c : { 21.0f, kH - 21.0f })
            {
                // Three strands that go over and under each other.
                const float y = py - c; if (std::abs (y) > 15) continue;
                float best = 0, slope = 0; constexpr float len = 54, wide = 3.6f;
                for (int k = 0; k < 3; ++k)
                {
                    const float a = 2 * kPi * (px / len + (float) k / 3), d = y - 9.5f * std::sin (a), over = 0.55f + 0.45f * std::cos (2 * a), side = d / (wide * std::sqrt (1 + std::pow (1.1f * std::cos (a), 2.0f)));
                    if (std::abs (side) < 1) { const float high = std::sqrt (1 - side * side) * over + 0.01f; if (high > best) { best = high; slope = side; } }
                }
                if (best > 0) { n = unit (n + V { 0, -0.75f * slope, 0 }); m.colour = m.colour * 1.25f; m.rough = 0.40f; } else m.colour = m.colour * 0.30f;
            }
        };
        s.add (Block (Frame { at (kW * 0.5f, kH * 0.5f, -45) }, { kW * 0.02f, kH * 0.03f, 0.05f }), s.add (oak));
        const float cx = kW * 0.005f, cy = kH * -0.005f;
        lamp ({ cx - 2.0f, cy + 4.6f, 4.8f }, { cx, cy, 0 }, 9, 1.6f, V { 1.0f, 0.90f, 0.74f } * 6.4f);
        lamp ({ cx + 7.0f, cy + 0.8f, 3.4f }, { cx, cy, 0 }, 1.0f, 4, V { 0.55f, 1.0f, 0.80f } * 7.0f);
        lamp ({ cx - 7.5f, cy - 0.4f, 3.0f }, { cx, cy, 0 }, 1.0f, 4, V { 1.0f, 0.52f, 0.20f } * 11.0f);
        lamp ({ cx, cy, 11.0f }, { cx, cy, 0 }, 12, 3, V { 0.95f, 0.9f, 0.8f } * 0.55f);
        s.sky = { 0.026f, 0.026f, 0.024f };
    }

    /** Wood with its grain along x. `edge` is the colour towards the rim, `line` how far in the inlaid line runs (0: none). */
    int wood (V colour, V rim, float shade, float lines, float line = 0, float flame = 0)
    {
        Material m { colour, 0, 0.36f, 0, 1, 0.07f };
        m.detail = [=] (Material& q, V& n, const Hit& h, V p)
        {
            const float g = noise (p.x * 0.5f, p.y * lines + 0.6f * noise (p.x * 0.7f, p.y * 3)), silk = fbm (p.x * 4, p.y * 18, 7), in = std::clamp (h.local.z / shade, 0.0f, 1.0f);
            q.colour = mix (rim, colour, 0.15f + 0.85f * in) * (0.66f + 0.42f * g) * (0.80f + 0.4f * silk);
            if (flame > 0) q.colour = q.colour * (1 - flame * 0.5f + flame * noise (p.x * 13 + 0.8f * p.y, p.y * 1.5f, 3));
            if (line > 0 && h.n.z > 0.2f) { const float d = h.local.z * 100; if (std::abs (d - line) < 0.55f || std::abs (d - line - 1.9f) < 0.4f) q.colour = { 0.012f, 0.008f, 0.006f }; }
            n = unit (n + V { 0, (g - 0.5f) * 0.03f, 0 });
        };
        return s.add (m);
    }
    /** Turned round a line in the plane of the table: { how far along, radius }. */
    void lathe (float x0, float y0, float x1, float y1, float z, const std::vector<std::array<float, 2>>& q, int m, bool smooth = false)
    {
        const V a = at (x0, y0, z), b = at (x1, y1, z); std::vector<std::array<float, 2>> p;
        for (auto& i : q) p.push_back ({ i[1] * 0.01f, i[0] * 0.01f });
        s.add (Lathe (Frame::along (a, b - a), p, smooth), m);
    }
    void tube (float x0, float x1, float y, float z, float r, int m)   { lathe (x0, y, x1, y, z, { { 0, 0 }, { 0, r - 0.8f }, { 0.8f, r }, { x1 - x0 - 0.8f, r }, { x1 - x0, r - 0.8f }, { x1 - x0, 0 } }, m); }
    static juce::Path mirrored (juce::Path half, float mid)
    {   // `half` runs along the upper side from left to right; the lower one is its reflection
        juce::Path p; std::vector<juce::Point<float>> q; juce::PathFlatteningIterator i (half, {}, 0.2f); bool first = true;
        while (i.next()) { if (first) q.push_back ({ i.x1, i.y1 }); first = false; q.push_back ({ i.x2, i.y2 }); }
        p.startNewSubPath (q[0]); for (size_t k = 1; k < q.size(); ++k) p.lineTo (q[k]);
        for (size_t k = q.size(); k-- > 0;) p.lineTo (q[k].x, 2 * mid - q[k].y);
        p.closeSubPath(); return p;
    }
    static juce::Path stroked (const juce::Path& line, float wide)   { juce::Path p; juce::PathStrokeType (wide, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, line); return p; }
    void disc (float x, float y, float z, float r, int m)            { turned (x, y, z, { { 0, 0 }, { r, 0 } }, m, 0, false); }
    /** A dark opening in the top of a tube with its middle at height z. */
    void hole (float x, float y, float z, float tubeRadius, float r)
    {
        // Follows the round of the tube, so it is seen as a hole and not as a button.
        for (int i = 0; i < 9; ++i)
        {
            const float v = ((float) i - 4) / 4.5f, dy = r * v, half = r * std::sqrt (std::max (0.02f, 1 - v * v)), up = std::sqrt (std::max (0.0f, tubeRadius * tubeRadius - dy * dy)) + 0.18f;
            block (x - half, y + dy - r * 0.125f, x + half, y + dy + r * 0.125f, z + up - 0.6f, z + up, 0, dark);
        }
    }
    void save (const juce::File& out, const char* name, int samples, float scale)
    {
        s.build();
        const Camera cam { { kW * 0.005f, kH * -0.005f, 10 }, { kW * 0.005f, kH * -0.005f, 0 }, kW * 0.01f, true };
        Render r; r.run (s, cam, juce::roundToInt (kW * 2 * scale), juce::roundToInt (kH * 2 * scale), samples, [] (int) { return true; });
        r.bloom (0.25f, { juce::jmax (1, (int) (5 * scale)), juce::jmax (1, (int) (20 * scale)) }); Art::save (r.picture (1.95f, false), out.getChildFile (juce::String ("folk-") + name + ".jpg"));
    }
};

inline void folkFiddle (Folk& f)
{
    using F = Fiddle; const float m = F::mid, a = F::body, e = F::bodyEnd;
    const int top = f.wood ({ 0.50f, 0.165f, 0.035f }, { 0.13f, 0.028f, 0.010f }, 0.75f, 44, 4.0f), back = f.wood ({ 0.40f, 0.13f, 0.03f }, { 0.12f, 0.03f, 0.01f }, 0.2f, 20, 0, 0.7f);
    juce::Path half; half.startNewSubPath (a, m - 1);
    half.lineTo (a, m - 17); half.cubicTo (a + 2, m - 62, a + 30, m - 84, a + 66, m - 84); half.cubicTo (a + 98, m - 84, a + 112, m - 68, a + 126, m - 75);             // upper bout to its corner
    half.cubicTo (a + 130, m - 56, a + 146, m - 55, a + 168, m - 55); half.cubicTo (a + 196, m - 55, a + 212, m - 62, a + 219, m - 92);                                  // the waist
    half.cubicTo (a + 236, m - 80, a + 246, m - 103, a + 278, m - 103); half.cubicTo (e - 20, m - 103, e, m - 58, e, m - 1);                                               // lower bout
    const auto body = Folk::mirrored (half, m);
    f.slab (body, 0, 5, 26, top); f.slab (body, -5, 26, 2, back); 
    // The sound holes: an f and its reflection, notched at the bridge.
    for (float o : { -1.0f, 1.0f })
    {
        const float x = F::bridge; juce::Path line; line.startNewSubPath (x - 33, m + o * 24); line.cubicTo (x - 44, m + o * 34, x - 26, m + o * 42, x, m + o * 41); line.cubicTo (x + 26, m + o * 40, x + 45, m + o * 48, x + 34, m + o * 60);
        f.slab (Folk::stroked (line, 4.2f), 0.35f, 0.3f, 0.1f, f.dark); f.disc (x - 32, m + o * 25.5f, 0.36f, 4.0f, f.dark); f.disc (x + 32.5f, m + o * 59, 0.36f, 4.8f, f.dark);
        f.rod (x, m + o * 37.5f, 0.3f, x, m + o * 44.5f, 0.3f, 0.45f, f.dark);
    }
    // Neck, pegbox and scroll.
    const int maple = f.wood ({ 0.42f, 0.15f, 0.04f }, { 0.20f, 0.06f, 0.02f }, 0.1f, 16, 0, 0.6f);
    juce::Path neck; neck.startNewSubPath (F::nut - 2, m - 12); neck.lineTo (a + 2, m - 17); neck.lineTo (a + 2, m + 17); neck.lineTo (F::nut - 2, m + 12); neck.closeSubPath(); f.slab (neck, 4, 20, 3, maple);
    juce::Path box; box.startNewSubPath (F::nut, m - 12.5f); box.cubicTo (F::nut - 30, m - 13, 236, m - 11, 218, m - 8); box.lineTo (218, m + 8); box.cubicTo (236, m + 11, F::nut - 30, m + 13, F::nut, m + 12.5f); box.closeSubPath(); f.slab (box, 3, 24, 3, maple);
    juce::Path slot; slot.startNewSubPath (F::nut - 5, m - 7); slot.lineTo (230, m - 5); slot.lineTo (230, m + 5); slot.lineTo (F::nut - 5, m + 7); slot.closeSubPath(); f.slab (slot, 3.3f, 0.4f, 0.1f, f.dark);
    f.lathe (207, m - 20, 207, m + 20, -6, { { 0, 0 }, { 0, 4 }, { 3, 6 }, { 4, 9.5f }, { 7, 11 }, { 8, 14.5f }, { 12, 16 }, { 28, 16 }, { 32, 14.5f }, { 33, 11 }, { 36, 9.5f }, { 37, 6 }, { 40, 4 }, { 40, 0 } }, maple);
    const float pegs[4] = { 283, 247, 235, 268 };   // G and E near the nut, D and A further up, as they are strung
    for (int i = 0; i < 4; ++i)
    {
        const float x = pegs[i], o = i < 2 ? 1.0f : -1.0f;   // the lower two strings on the lower side
        f.lathe (x, m - o * 11, x, m + o * 52, -4, { { 0, 0 }, { 0, 2.6f }, { 26, 3.4f }, { 27, 5 }, { 29, 5 }, { 30, 3.2f }, { 33, 3.2f }, { 38, 8.5f }, { 46, 10 }, { 54, 9 }, { 60, 5 }, { 61, 2 }, { 63, 2 }, { 63, 0 } }, f.ebony, true);
        const float y = F::stringY (i, F::nut); f.rod (F::nut - 1, y, 13, x, m + (y - m) * 0.5f, 3, i == 3 ? 0.40f : 0.6f, f.steel);
    }
    juce::Path board; board.startNewSubPath (F::nut + 3, m - 12); board.lineTo (F::boardEnd, m - 21); board.quadraticTo (F::boardEnd + 5, m, F::boardEnd, m + 21); board.lineTo (F::nut + 3, m + 12); board.closeSubPath(); f.slab (board, 10, 7, 9, f.ebony);
    f.block (F::nut - 2, m - 12, F::nut + 3, m + 12, 4, 12.5f, 1.5f, f.ebony);
    // Bridge, tailpiece, chin rest.
    const int pale = f.wood ({ 0.55f, 0.34f, 0.15f }, { 0.4f, 0.2f, 0.08f }, 0.05f, 30); f.block (F::bridge - 2.4f, m - 21, F::bridge + 2.4f, m + 21, 0, 21, 1.5f, pale);
    juce::Path tail; tail.startNewSubPath (F::tail, m - 21); tail.cubicTo (F::tail + 30, m - 20, F::tail + 70, m - 11, e - 16, m - 9); tail.lineTo (e - 16, m + 9); tail.cubicTo (F::tail + 70, m + 11, F::tail + 30, m + 20, F::tail, m + 21); tail.closeSubPath(); f.slab (tail, 15, 6, 8, f.ebony);
    f.rod (F::tail + 5, m - 19, 15, F::tail + 5, m + 19, 15, 1.1f, f.ebony);
    for (float o : { -4.0f, 4.0f }) f.rod (e - 17, m + o, 11, e + 4, m + o * 0.6f, 2, 0.8f, f.ebony);
    f.lathe (e - 2, m, e + 12, m, -12, { { 0, 4 }, { 3, 4 }, { 5, 6.5f }, { 11, 6 }, { 13, 3 }, { 13, 0 } }, f.ebony, true);
    juce::Path chin; chin.startNewSubPath (e - 6, m + 14); chin.cubicTo (e + 9, m + 40, e - 6, m + 78, e - 46, m + 84); chin.cubicTo (e - 84, m + 86, e - 92, m + 52, e - 66, m + 40); chin.cubicTo (e - 44, m + 30, e - 30, m + 16, e - 6, m + 14); chin.closeSubPath(); f.slab (chin, 13, 7, 13, f.ebony);
    for (int i = 0; i < 4; ++i)
    {
        const float r = 0.72f - 0.11f * (float) i, y = F::stringY (i, F::nut), z = F::stringY (i, F::bridge);
        f.rod (F::nut, y, 13, F::bridge, z, 22, r, f.steel); f.rod (F::bridge, z, 22, F::tail + 5, m + (1.5f - (float) i) * 9.5f, 16, r, f.steel);
        f.turned (F::tail + 14, m + (1.5f - (float) i) * 8.0f, 15, { { 0, 3 }, { 1.6f, 3 }, { 2.2f, 2 }, { 2.2f, 0 } }, f.steel);
    }
    // The bow: a pernambuco stick, white hair, an ebony frog.
    const int stick = f.wood ({ 0.23f, 0.065f, 0.022f }, { 0.20f, 0.05f, 0.02f }, 0.05f, 30);
    f.rod (76, 24.5f, -24, 420, 20.5f, -24, 2.2f, stick); f.rod (420, 20.5f, -24, 800, 17.5f, -24, 2.9f, stick); f.block (92, 32, 742, 34.6f, -26, -23, 0, f.bone);
    juce::Path tip; tip.startNewSubPath (70, 22); tip.lineTo (92, 22); tip.lineTo (96, 27); tip.lineTo (92, 34); tip.lineTo (74, 36); tip.closeSubPath(); f.slab (tip, -21, 6, 2, stick);
    juce::Path frog; frog.startNewSubPath (742, 21); frog.lineTo (788, 20); frog.lineTo (788, 37); frog.lineTo (746, 37); frog.quadraticTo (752, 28, 742, 21); frog.closeSubPath(); f.slab (frog, -18, 10, 2, f.ebony); f.disc (768, 29, -17.8f, 4, f.bone);
    f.block (738, 30.6f, 747, 37.4f, -26, -17.5f, 1, f.silver); f.tube (706, 738, 18.2f, -24, 3.4f, f.silver); f.tube (800, 812, 17.4f, -24, 3.6f, f.silver);
}

inline void folkWhistle (Folk& f, const Whistle& w, bool low)
{
    const float z = -18, r = w.radius, m = w.mid;
    const int alu = f.s.add (Front::rough ({ 0.70f, 0.71f, 0.72f }, 1, 0.30f, 1.5f, 60, 0.05f)), body = low ? alu : f.brass;
    const int head = low ? f.s.add (Front::rough ({ 0.030f, 0.031f, 0.034f }, 0, 0.36f, 0, 60, 0.08f)) : f.s.add ({ { 0.015f, 0.16f, 0.055f }, 0, 0.32f, 0, 1, 0.08f });
    // The tube, open at the end.
    f.lathe (w.window - 40, m, w.right, m, z, { { 0, r }, { w.right - w.window + 40, r }, { w.right - w.window + 40, r - 1.6f }, { w.right - w.window + 10, r - 1.7f } }, body);
    // The mouthpiece: a round block, cut to a beak, over the end of the tube.
    const float R = r + (low ? 2.2f : 3.6f), len = w.window + (low ? 34.0f : 30.0f) - w.left;
    f.lathe (w.left, m, w.left + len, m, z, { { 0, 0 }, { 0, R * 0.50f }, { 3, R * 0.58f }, { (w.window - w.left) * 0.62f, R }, { len - 7, R }, { len - 6, R + 1.6f }, { len - 1, R + 1.6f }, { len, R - 0.6f }, { len, r } }, head);
    f.block (w.left + 1, m - R * 0.36f, w.left + 4, m + R * 0.36f, z - 1, z + R * 0.5f + 0.6f, 0, f.dark);   // where the breath goes in
    // The window and its blade.
    const float high = z + R; f.block (w.window - 7, m - r * 0.56f, w.window + 1, m + r * 0.56f, high - 3, high + 0.25f, 0, f.dark);
    const int blade = f.s.add ({ low ? V { 0.05f, 0.052f, 0.056f } : V { 0.02f, 0.20f, 0.07f }, 0, 0.3f });
    f.s.add (Block (Frame { Front::at (w.window + 9, m, high - 1.4f), unit (V { 1, 0, 0.17f }), { 0, 1, 0 }, unit (V { -0.17f, 0, 1 }) }, { 0.08f, r * 0.0056f, 0.012f }), blade);
    for (int i = 0; i < Whistle::kHoles; ++i) f.hole (w.hole[i], m, z, r, w.size[i]);
    if (low) { f.tube (w.window + 62, w.window + 84, m, z, r + 1.5f, f.steel); f.tube (w.window + 84, w.window + 88, m, z, r + 0.8f, f.dark); }   // the tuning slide
    else { f.tube (w.window + 58, w.window + 60, m, z, r + 0.3f, f.dark); f.tube (w.right - 24, w.right - 22.6f, m, z, r + 0.25f, f.dark); }
    // A folded cloth it lies on.
    Material wool { low ? V { 0.030f, 0.055f, 0.10f } : V { 0.12f, 0.022f, 0.018f }, 0, 0.9f };
    wool.detail = [] (Material& q, V& n, const Hit&, V p) { const float a = std::sin (p.x * 210), b = std::sin (p.y * 210); q.colour = q.colour * (0.7f + 0.25f * a * b + 0.5f * fbm (p.x * 2, p.y * 2)); n = unit (n + V { 0.25f * a + 0.5f * (fbm (p.x * 1.2f, p.y * 0.8f, 2) - 0.5f), 0.25f * b, 0 }); };
    juce::Path c; c.startNewSubPath (250, 62); c.cubicTo (420, 52, 620, 70, 770, 58); c.cubicTo (782, 110, 764, 160, 776, 222); c.cubicTo (610, 214, 420, 230, 244, 218); c.cubicTo (256, 170, 240, 110, 250, 62); c.closeSubPath(); f.slab (c, -37, 4, 5, f.s.add (wool));
}

inline void folkFlute (Folk& f)
{
    using F = Flute; const float m = F::mid, z = -14, r = F::radius;
    f.tube (F::left, F::joint + 16, m, z, r - 0.4f, f.silver); f.tube (F::joint, F::foot, m, z, r, f.silver); f.tube (F::foot + 2, F::right, m, z, r, f.silver);
    f.lathe (F::left - 8, m, F::left + 3, m, z, { { 0, 0 }, { 0, 6 }, { 2, 9 }, { 5, r + 0.6f }, { 11, r + 0.6f }, { 11, r - 1 } }, f.silver, true);   // the crown
    for (float x : { F::joint, F::joint + 9, F::joint + 46, F::foot - 9, F::foot + 2, F::right - 5 }) f.tube (x, x + 4.5f, m, z, r + 1.5f, f.silver);
    // The lip plate and the hole one blows across.
    juce::Path lip; lip.addEllipse (F::lip - 25, m - 13.5f, 50, 27); f.slab (lip, z + r + 2.6f, 3.5f, 9, f.silver);
    juce::Path mouth; mouth.addRoundedRectangle (F::lip - 6.6f, m - 5.4f, 13.2f, 10.8f, 4.6f); f.slab (mouth, z + r + 2.9f, 0.3f, 0.1f, f.dark);
    // Rods along the side, on posts, and the cups they move.
    const float rodY = m - r - 2.2f, rodZ = z + 8;
    f.rod (350, rodY, rodZ, F::foot - 16, rodY, rodZ, 2.0f, f.silver); f.rod (F::foot + 12, rodY, rodZ, F::right - 10, rodY, rodZ, 2.0f, f.silver); f.rod (470, m + r + 1.8f, rodZ, 700, m + r + 1.8f, rodZ, 1.5f, f.silver);
    for (float x : { 350.0f, 416.0f, 462.0f, 528.0f, 578.0f, 660.0f, F::foot - 16, F::foot + 12, F::right - 10 }) { f.turned (x, rodY, rodZ, { { 0, 3.4f }, { 1.4f, 3.2f }, { 2.7f, 1.4f }, { 2.9f, -1 }, { 1.6f, -4 }, { 1.6f, -8 } }, f.silver); }
    auto cup = [&] (float x, float y, float size, float up)
    {
        f.turned (x, y, z + r + up, { { 0, 1.6f }, { size * 0.30f, 1.6f }, { size * 0.40f, 2.4f }, { size * 0.86f, 2.6f }, { size, 1.6f }, { size, -1.8f }, { size - 1, -1.8f } }, f.silver);
        f.rod (x, y - size * 0.7f, z + r + up, x + 3, rodY, rodZ, 1.5f, f.silver);
    };
    for (int i = 0; i < F::kCups; ++i) cup (F::cup[i], m, i > 5 ? 10.6f : 10.0f, 2.2f);
    cup (368, m, 6.2f, 1.6f); cup (416, m - 1, 7.0f, 1.6f); cup (520, m + 3, 9.6f, 1.6f); cup (462, m - 5, 5.0f, 1.2f); cup (680, m, 10.2f, 1.6f);        // small C#, thumb, G sharp, trill, D sharp
    juce::Path lever; lever.startNewSubPath (494, m + 13); lever.quadraticTo (512, m + 25, 536, m + 23); f.slab (Folk::stroked (lever, 5), z + 12, 2.4f, 2.5f, f.silver);
    juce::Path little; little.startNewSubPath (F::foot - 28, m + 14); little.quadraticTo (F::foot - 8, m + 24, F::foot + 10, m + 20); f.slab (Folk::stroked (little, 7), z + 12, 2.4f, 3, f.silver); f.rod (F::foot + 16, m + 13, z + 10, F::foot + 40, m + 13, z + 10, 3.0f, f.silver);
    // Its case: velvet in a tray.
    Material velvet { { 0.012f, 0.040f, 0.030f }, 0, 0.85f }; velvet.detail = [] (Material& q, V& n, const Hit&, V p) { q.colour = q.colour * (0.5f + 1.1f * fbm (p.x * 1.4f, p.y * 2.2f, 5)); n = unit (n + V { noise (p.x * 90, p.y * 90) - 0.5f, noise (p.x * 90, p.y * 90, 5) - 0.5f, 0 } * 0.5f); };
    juce::Path tray; tray.addRoundedRectangle (10.0f, 78.0f, 872.0f, 126.0f, 16.0f); f.slab (tray, -34, 6, 7, f.s.add (velvet));
}

inline void folkPipes (Folk& f)
{
    // The bag, in its tartan.
    Material cloth { { 0.02f, 0.05f, 0.03f }, 0, 0.85f };
    cloth.detail = [] (Material& q, V& n, const Hit&, V p)
    {
        auto sett = [] (float u) -> V { u = u - std::floor (u); return u < 0.30f ? V { 0.008f, 0.050f, 0.022f } : u < 0.36f ? V { 0.004f, 0.004f, 0.005f } : u < 0.62f ? V { 0.008f, 0.016f, 0.060f } : u < 0.68f ? V { 0.004f, 0.004f, 0.005f } : u < 0.72f ? V { 0.30f, 0.022f, 0.018f } : u < 0.84f ? V { 0.008f, 0.050f, 0.022f } : u < 0.87f ? V { 0.40f, 0.30f, 0.06f } : V { 0.008f, 0.050f, 0.022f }; };
        const float bend = 0.10f * (fbm (p.x * 0.8f, p.y * 0.8f, 1) - 0.5f), u = p.x * 1.15f + p.y * 0.25f + bend, v = p.y * 1.15f - p.x * 0.25f + bend, twill = std::sin ((u + v) * 260);
        q.colour = (twill > 0 ? sett (u) : sett (v)) * (0.8f + 0.5f * fbm (p.x * 2, p.y * 2)) * 1.7f;
        n = unit (n + V { 0.7f * (fbm (p.x * 1.1f, p.y * 1.7f, 4) - 0.5f), 0.7f * (fbm (p.x * 1.3f, p.y * 1.5f, 9) - 0.5f), 0 } + V { 0.06f, 0.06f, 0 } * twill);
    };
    juce::Path bag; bag.startNewSubPath (262, 164); bag.cubicTo (300, 132, 330, 104, 392, 100); bag.cubicTo (470, 94, 590, 108, 640, 150); bag.cubicTo (668, 178, 640, 214, 580, 224); bag.cubicTo (480, 242, 376, 232, 330, 212); bag.cubicTo (300, 200, 284, 192, 266, 188); bag.closeSubPath();
    f.slab (bag, 0, 34, 58, f.s.add (cloth));
    const int black = f.s.add (Front::rough ({ 0.026f, 0.019f, 0.016f }, 0, 0.24f, 0, 40, 0.05f)), ivory = f.bone;
    auto rings = [] (std::vector<std::array<float, 2>>& p, float from, float to, float r) { for (float x = from; x + 5 <= to; x += 5.5f) { p.push_back ({ x, r }); p.push_back ({ x + 1, r + 1 }); p.push_back ({ x + 4, r + 1 }); p.push_back ({ x + 5, r }); } };
    // Three drones: two tenors and the bass, with ivory mounts, silver ferrules and bells.
    struct Pipe { float y0, y1, end; }; const Pipe drones[3] { { 116, 104, 690 }, { 92, 76, 690 }, { 68, 46, 876 } };
    for (int i = 0; i < 3; ++i)
    {
        const auto& d = drones[i]; const float x0 = 384 - (float) i * 16, y0 = d.y0, z = 6 + (float) i * 3, len = std::hypot (d.end - x0, d.y1 - y0), sx = (d.end - x0) / len, sy = (d.y1 - y0) / len;
        auto part = [&] (float from, float to, const std::vector<std::array<float, 2>>& p, int m, bool smooth = false) { f.lathe (x0 + sx * from, y0 + sy * from, x0 + sx * to, y0 + sy * to, z, p, m, smooth); };
        part (-26, 0, { { 0, 6 }, { 6, 9 }, { 22, 9.5f }, { 26, 8 } }, black);                                       // the stock in the bag
        const int joints = i == 2 ? 3 : 2; const float each = (len - 34) / (float) joints;
        for (int k = 0; k < joints; ++k)
        {
            const float at = (float) k * each; std::vector<std::array<float, 2>> p { { 0, 0 }, { 0, 7.4f }, { 5, 8 } }; rings (p, 7, each * 0.42f, 6.9f); p.push_back ({ each * 0.44f, 5.2f }); p.push_back ({ each - 1, 4.8f }); p.push_back ({ each, 0 });
            part (at, at + each, p, black);
            part (at - 1, at + 7, { { 0, 4 }, { 0, 9.5f }, { 1.5f, 11 }, { 6, 11 }, { 8, 8.5f }, { 8, 5 } }, ivory, true); part (at + each * 0.43f, at + each * 0.43f + 7, { { 0, 5 }, { 0, 6.4f }, { 7, 6.0f }, { 7, 4 } }, f.silver);
        }
        part (len - 36, len, { { 0, 5 }, { 3, 6.6f }, { 10, 9.8f }, { 22, 11 }, { 30, 9.8f }, { 32, 8 } }, black, true); part (len - 5, len, { { 0, 8 }, { 0, 11 }, { 4, 11 }, { 5, 8 }, { 5, 3 } }, ivory); 
    }
    // The cord that ties them, and its tassels.
    const int cord = f.s.add (Front::rough ({ 0.030f, 0.12f, 0.055f }, 0, 0.7f, 0, 160, 0.6f));
    for (float x : { 520.0f, 640.0f }) for (int i = 0; i < 2; ++i) { const float a = 116 - 12 * (x - 384) / 306 - (float) i * 26, b = a - 27; V last = Front::at (x, a, 18); for (int k = 1; k <= 8; ++k) { const float t = (float) k / 8; const V p = Front::at (x + 7 * std::sin (t * kPi), a + (b - a) * t, 18 + 4 * std::sin (t * kPi)); f.s.add (Capsule (last, p, 0.020f), cord); last = p; } }
    for (int t = 0; t < 2; ++t) { const float x = 700 + 26.0f * (float) t, y = 128 + 22.0f * (float) t; V last = Front::at (642, 100, 16); for (int k = 1; k <= 10; ++k) { const float u = (float) k / 10; const V p = Front::at (642 + (x - 642) * u, 100 + (y - 100) * u + 10 * std::sin (u * 3), 16 - 46 * u); f.s.add (Capsule (last, p, 0.018f), cord); last = p; } f.lathe (x - 2, y, x + 40, y + 14, -31, { { 0, 0 }, { 0, 3 }, { 4, 6 }, { 10, 5 }, { 12, 3.6f }, { 14, 5.5f }, { 40, 9 }, { 40, 0 } }, cord); }
    // The blowpipe.
    f.lathe (336, 128, 312, 104, 4, { { 0, 8 }, { 26, 9 }, { 34, 7.5f } }, black); { std::vector<std::array<float, 2>> p { { 0, 8 }, { 4, 8 } }; rings (p, 6, 40, 5.8f); p.push_back ({ 42, 5 }); p.push_back ({ 150, 4.2f }); p.push_back ({ 152, 6 }); p.push_back ({ 157, 6 }); p.push_back ({ 160, 4 }); p.push_back ({ 186, 3.2f }); p.push_back ({ 190, 4.4f }); p.push_back ({ 193, 0 }); f.lathe (314, 106, 170, 38, 2, p, black); }
    f.lathe (314, 106, 170, 38, 2, { { -3, 5 }, { -3, 10 }, { 3, 10.5f }, { 5, 7 } }, ivory, true);
    // The chanter, with its sole.
    using P = Pipes; const float len = std::hypot (P::endX - P::topX, P::endY - P::topY);
    f.lathe (P::topX + 24, P::topY - 4, P::topX, P::topY, -2, { { 0, 8 }, { 20, 10.5f }, { 24, 10.5f } }, black); f.lathe (P::topX + 3, P::topY - 0.5f, P::topX - 6, P::topY + 1, -2, { { 0, 6 }, { 0, 11.5f }, { 8, 12 }, { 9, 8 } }, ivory, true);
    f.lathe (P::topX, P::topY, P::endX, P::endY, -2, { { 0, 8.5f }, { 14, 8.5f }, { 22, 6.6f }, { len * 0.5f, 7.6f }, { len - 22, 9.4f }, { len - 14, 12 }, { len - 9, 12.5f } }, black);
    f.lathe (P::topX, P::topY, P::endX, P::endY, -2, { { len - 11, 10 }, { len - 11, 18 }, { len - 8, 19.5f }, { len - 2, 19 }, { len, 16 }, { len, 5 }, { len - 12, 3 } }, ivory, true);
    for (float a : P::along) { const float x = P::topX + (P::endX - P::topX) * a, y = P::topY + (P::endY - P::topY) * a, r = 6.6f + 2.8f * a; f.turned (x, y, -2 + r, { { 0, 0.35f }, { 3.6f, 0.0f }, { 3.7f, -0.8f } }, f.s.add ({ { 0.16f, 0.12f, 0.09f }, 0, 0.5f })); f.turned (x, y, -2 + r + 0.2f, { { 0, 0.4f }, { 2.7f, 0.2f } }, f.dark); }
}

inline void folkDulcimer (Folk& f)
{
    using D = Dulcimer; const float m = D::mid, a = D::body, e = D::bodyEnd;
    const int top = f.wood ({ 0.36f, 0.165f, 0.062f }, { 0.16f, 0.055f, 0.02f }, 0.5f, 22, 3.6f), side = f.wood ({ 0.17f, 0.06f, 0.025f }, { 0.12f, 0.04f, 0.02f }, 0.1f, 20), walnut = f.wood ({ 0.13f, 0.058f, 0.028f }, { 0.10f, 0.045f, 0.02f }, 0.1f, 26), board = f.wood ({ 0.070f, 0.030f, 0.017f }, { 0.05f, 0.02f, 0.012f }, 0.08f, 34);
    juce::Path half; half.startNewSubPath (a, m - 15); half.cubicTo (a + 40, m - 24, a + 70, m - 66, a + 150, m - 66); half.cubicTo (a + 230, m - 66, a + 250, m - 44, a + 312, m - 44); half.cubicTo (a + 380, m - 44, a + 400, m - 88, a + 486, m - 88); half.cubicTo (a + 570, m - 88, a + 596, m - 34, e, m - 20); half.lineTo (e, m - 1);
    const auto body = Folk::mirrored (half, m); f.slab (body, 0, 5, 5, top); f.slab (body, -5, 28, 2, side);
    // Four hearts let the sound out.
    for (auto [x, y, k] : { std::array { a + 142.0f, 40.0f, 0.86f }, { a + 486.0f, 54.0f, 1.12f } }) for (float o : { -1.0f, 1.0f })
    {
        const float c = m + o * y; juce::Path h; h.startNewSubPath (x - 17 * k, c); h.cubicTo (x - 4 * k, c - 7 * k, x + 4 * k, c - 15 * k, x + 13 * k, c - 11 * k); h.cubicTo (x + 20 * k, c - 7 * k, x + 17 * k, c - 1 * k, x + 9 * k, c); h.cubicTo (x + 17 * k, c + 1 * k, x + 20 * k, c + 7 * k, x + 13 * k, c + 11 * k); h.cubicTo (x + 4 * k, c + 15 * k, x - 4 * k, c + 7 * k, x - 17 * k, c); h.closeSubPath();
        f.slab (Folk::stroked (h, 2.4f), 0.4f, 0.4f, 0.8f, walnut); f.slab (h, 0.45f, 0.3f, 0.1f, f.dark);
    }
    // The fretboard runs the whole length; hollowed at the end, where one strums.
    f.block (D::nut - 4, m - 18, D::bridge - 128, m + 18, 0, 13, 2, board); f.block (D::bridge - 128, m - 18, D::bridge - 38, m + 18, 0, 6, 2, board); f.block (D::bridge - 38, m - 18, e - 6, m + 18, 0, 13, 2, board);
    f.block (D::nut - 3, m - 17, D::nut + 1.5f, m + 17, 12, 17, 1, f.bone); f.block (D::bridge - 1.5f, m - 17, D::bridge + 2.5f, m + 17, 12, 17.5f, 1, f.bone);
    for (int i = 1; i <= D::kFrets; ++i) { const float x = D::fretX (i); f.rod (x, m - 17, 13, x, m + 17, 13, 1.1f, f.steel); }
    for (int i : { 3, 4, 7, 10 }) f.turned ((D::fretX (i - 1) + D::fretX (i)) * 0.5f, m + 5, 13, { { 0, 0.5f }, { 2.2f, 0.4f }, { 2.4f, 0 } }, f.bone);
    // The head: a pegbox that ends in a scroll.
    juce::Path head; head.startNewSubPath (D::nut, m - 15); head.lineTo (92, m - 13); head.cubicTo (78, m - 13, 72, m - 9, 60, m - 9); head.lineTo (60, m + 9); head.cubicTo (72, m + 9, 78, m + 13, 92, m + 13); head.lineTo (D::nut, m + 15); head.closeSubPath(); f.slab (head, 8, 30, 3, walnut);
    juce::Path slot; slot.addRoundedRectangle (92.0f, m - 8, 56.0f, 16.0f, 3.0f); f.slab (slot, 8.3f, 0.4f, 0.1f, f.dark);
    f.lathe (52, m - 14, 52, m + 14, -4, { { 0, 0 }, { 0, 6 }, { 2, 8 }, { 3, 12 }, { 6, 15 }, { 22, 15 }, { 25, 12 }, { 26, 8 }, { 28, 6 }, { 28, 0 } }, walnut);
    const float pegs[3] = { 138, 104, 122 };
    for (int i = 0; i < 3; ++i)
    {
        const float x = pegs[i], o = i == 2 ? -1.0f : 1.0f, y = D::stringY (i);
        f.lathe (x, m - o * 13, x, m + o * 50, -2, { { 0, 0 }, { 0, 2.6f }, { 28, 3.2f }, { 29, 4.6f }, { 31, 4.6f }, { 32, 3 }, { 38, 8 }, { 46, 9.5f }, { 54, 8 }, { 60, 4 }, { 63, 0 } }, f.ebony, true);
        const float r = 0.75f - 0.14f * (float) i; f.rod (D::nut - 1, y, 17.6f, x, m + (y - m) * 0.5f, 6, r, f.steel); f.rod (D::nut - 1, y, 17.6f, D::bridge, y, 18, r, f.steel); f.rod (D::bridge, y, 18, e + 2, y, 8, r, f.steel); f.turned (e - 9, y, 13, { { 0, 2 }, { 1.4f, 2 }, { 2, 0 } }, f.brass);
    }
    // A quill to strum with, as it was done.
    const int feather = f.s.add ({ { 0.50f, 0.47f, 0.42f }, 0, 0.7f }); juce::Path q; q.startNewSubPath (640, 236); q.cubicTo (700, 226, 770, 224, 838, 236); q.cubicTo (780, 246, 700, 246, 640, 239); q.closeSubPath(); f.slab (q, -36, 2, 3, feather); f.rod (570, 240, -35, 830, 236, -35, 0.9f, f.bone);
}

inline void folkZither (Folk& f)
{
    using Z = Zither; const float x0 = Z::left - 20, x1 = Z::right + 24, low = 238;
    const int rose = f.wood ({ 0.15f, 0.042f, 0.022f }, { 0.07f, 0.018f, 0.010f }, 0.35f, 26, 5.5f), side = f.wood ({ 0.08f, 0.025f, 0.015f }, { 0.06f, 0.02f, 0.01f }, 0.1f, 20), spruce = f.wood ({ 0.50f, 0.27f, 0.095f }, { 0.32f, 0.13f, 0.04f }, 0.3f, 46), block = f.wood ({ 0.10f, 0.032f, 0.018f }, { 0.08f, 0.02f, 0.012f }, 0.1f, 24);
    // One side is straight, for the frets; the other swings out and back.
    juce::Path b; b.startNewSubPath (x0, low); b.lineTo (x0, 44); b.cubicTo (x0 + 2, 32, x0 + 20, 24, x0 + 60, 22); b.cubicTo (x0 + 190, 14, x0 + 300, 18, x0 + 380, 42); b.cubicTo (x0 + 440, 62, x1 - 66, 92, x1 - 20, 112); b.cubicTo (x1 + 4, 124, x1 + 2, 140, x1, 158); b.lineTo (x1, low); b.closeSubPath();
    f.slab (b, 0, 6, 6, rose); f.slab (b, -6, 24, 2, side);
    juce::Path in; in.startNewSubPath (x0 + 34, 194); in.lineTo (x0 + 34, 48); in.cubicTo (x0 + 60, 36, x0 + 260, 30, x0 + 366, 58); in.cubicTo (x0 + 430, 76, x1 - 70, 108, x1 - 44, 124); in.lineTo (x1 - 44, 194); in.closeSubPath(); f.slab (in, 0.4f, 0.5f, 2, spruce);
    // The sound hole and its ring of bone and ebony.
    const float hx = 430, hy = 122; for (auto [r, m] : { std::pair { 37.0f, f.ebony }, { 34.5f, f.bone }, { 32.5f, f.ebony } }) f.turned (hx, hy, 0.5f, { { r - 2.2f, 0.3f }, { r, 0.3f }, { r + 0.2f, 0 } }, m); f.disc (hx, hy, 0.6f, 29, f.dark);
    // Fretboard: twenty-nine frets.
    f.block (x0 + 20, 196, x1 - 78, 232, 0, 8, 2, f.ebony); const float nut = x0 + 34, bridge = x1 - 18;
    for (int i = 1; i <= 24; ++i) { const float x = nut + (bridge - nut) * (1 - std::pow (2.0f, -(float) i / 12)); if (x < x1 - 80) f.rod (x, 197, 8, x, 231, 8, 0.8f, f.steel); }
    for (int i : { 5, 7, 9, 12, 17, 19 }) { auto fx = [&] (int k) { return nut + (bridge - nut) * (1 - std::pow (2.0f, -(float) k / 12)); }; f.turned ((fx (i - 1) + fx (i)) * 0.5f, 214, 8, { { 0, 0.5f }, { 2.2f, 0.4f }, { 2.4f, 0 } }, f.bone); }
    // Pin blocks and bridges.
    f.block (x0 + 3, 46, x0 + 26, 235, 0, 8, 3, block); juce::Path right; right.startNewSubPath (Z::endX (23) + 6, 46); right.lineTo (Z::endX (23) + 26, 48); right.lineTo (x1 - 6, 150); right.lineTo (x1 - 6, 235); right.lineTo (x1 - 34, 235); right.lineTo (x1 - 34, 186); right.closeSubPath(); f.slab (right, 5, 5, 3, block);
    f.rod (Z::startX (0), Z::stringY (0) + 6, 9, Z::startX (23), Z::stringY (23) - 5, 9, 1.6f, f.bone); f.rod (Z::endX (0), Z::stringY (0) + 6, 9, Z::endX (23), Z::stringY (23) - 5, 9, 1.6f, f.bone);
    f.rod (nut, 198, 11, nut, 230, 11, 1.5f, f.bone); f.rod (bridge, 198, 11, bridge, 230, 11, 1.5f, f.bone);
    for (int i = 0; i < Z::kOpen; ++i)
    {
        const float y = Z::stringY (i), a = Z::startX (i), e = Z::endX (i), r = 0.40f + 0.026f * (float) i; const int m = i > 11 ? f.brass : f.steel;
        f.rod (a, y, 10.8f, e, y, 10.8f, r, m); f.rod (a, y, 10.8f, x0 + 14 + 6.0f * (float) (i % 2), y, 9, r, m); f.rod (e, y, 10.8f, e + 11 + 6.0f * (float) (i % 2), y, 6, r, m);
        f.turned (x0 + 14 + 6.0f * (float) (i % 2), y, 8, { { 0, 6 }, { 1.5f, 6 }, { 1.7f, 0 } }, f.steel); f.turned (e + 11 + 6.0f * (float) (i % 2), y, 5, { { 0, 2.5f }, { 1.3f, 2.4f }, { 1.6f, 0 } }, f.steel);
    }
    for (int i = 0; i < 5; ++i) { const float y = 202 + 6.0f * (float) i; f.rod (x0 + 16, y, 9, nut, y, 12.5f, 0.55f, f.steel); f.rod (nut, y, 12.5f, bridge, y, 12.5f, 0.55f, f.steel); f.turned (x0 + 16, y, 8, { { 0, 6 }, { 1.5f, 6 }, { 1.7f, 0 } }, f.steel); }
    // The ring for the thumb, with its pick, and the tuning key.
    f.turned (770, 176, -38, { { 11, 0 }, { 12, 4 }, { 14, 5 }, { 16, 4 }, { 17, 0 } }, f.silver); juce::Path pick; pick.startNewSubPath (784, 168); pick.lineTo (812, 160); pick.lineTo (786, 184); pick.closeSubPath(); f.slab (pick, -34, 2, 1.5f, f.silver);
    f.lathe (742, 108, 832, 92, -32, { { 0, 0 }, { 0, 4 }, { 24, 4 }, { 26, 3 }, { 86, 3 }, { 91, 3 }, { 91, 0 } }, f.steel); f.lathe (822, 62, 836, 124, -32, { { 0, 0 }, { 0, 4 }, { 4, 6 }, { 28, 5 }, { 36, 5 }, { 60, 6 }, { 64, 4 }, { 64, 0 } }, f.ebony, true);
}

inline void folkDrum (Folk& f)
{
    const int ash = f.wood ({ 0.24f, 0.10f, 0.038f }, { 0.12f, 0.045f, 0.018f }, 0.1f, 20);
    for (int k = 0; k < 2; ++k)
    {
        const auto& d = kDrums[k]; const float R = d.radius;
        // Goatskin: pale, veined, darker where the hand and the stick have been.
        Material skin { { 0.50f, 0.38f, 0.22f }, 0, 0.50f, 0, 0.35f, 0.25f };
        skin.detail = [d, k] (Material& q, V& n, const Hit&, V p)
        {
            const float x = (p.x * 100 - d.x) / d.radius, y = (-p.y * 100 - d.y) / d.radius, r = std::hypot (x, y), cloud = fbm (p.x * 1.6f + 7 * (float) k, p.y * 1.6f, 2), vein = std::abs (noise (p.x * 2.3f + 1.5f * cloud, p.y * 2.3f, 8 + (float) k) - 0.5f), spine = std::exp (-std::pow ((x + 0.12f * std::sin (y * 3) - 0.1f) / 0.10f, 2.0f));
            q.colour = q.colour * (0.60f + 0.75f * cloud) * (1 - 0.35f * std::exp (-vein * vein * 2600)) * (1 - 0.30f * spine) * (1 - 0.36f * std::exp (-std::pow ((r - 0.5f) / 0.26f, 2.0f)) * noise (p.x * 3, p.y * 3, 6)) * (1 - 0.45f * std::pow (r, 10.0f));
            n = unit (n + V { fbm (p.x * 24, p.y * 24, 3) - 0.5f, fbm (p.x * 24, p.y * 24, 6) - 0.5f, 0 } * 0.10f);
        };
        const int hide = f.s.add (skin);
        f.turned (d.x, d.y, 0, { { 0, 0 }, { R - 5, 0.3f }, { R - 1.5f, -0.8f }, { R, -4 }, { R + 0.6f, -22 } }, hide); f.turned (d.x, d.y, -14, { { R + 0.7f, 0 }, { R + 2.2f, -1 }, { R + 2.2f, -26 } }, ash);
        f.turned (d.x, d.y, -6, { { R, 0.6f }, { R + 2.6f, 0.4f }, { R + 3.0f, -1 }, { R + 3.0f, -8 } }, f.s.add (Front::rough ({ 0.060f, 0.028f, 0.014f }, 0, 0.55f, 0, 70, 0.4f)));   // a leather band
        const int tacks = k == 0 ? 40 : 30; for (int i = 0; i < tacks; ++i) { const float a = 2 * kPi * (float) i / (float) tacks; f.turned (d.x + (R + 0.2f) * std::cos (a), d.y + (R + 0.2f) * std::sin (a), -4.2f, { { 0, 1.8f }, { 1.6f, 1.3f }, { 2.5f, 0 } }, f.brass); }
    }
    // A knot painted on the large skin: three loops, one line.
    const auto& d = kDrums[0]; juce::Path knot; for (int i = 0; i <= 240; ++i) { const float t = 2 * kPi * (float) i / 240, r = 30 + 16 * std::cos (3 * t), a = 2 * t + 0.5f; const juce::Point<float> p (d.x + r * std::cos (a), d.y + r * std::sin (a)); if (i == 0) knot.startNewSubPath (p); else knot.lineTo (p); }
    { V last; int i = 0; juce::PathFlatteningIterator it (knot, {}, 0.2f); const int ink = f.s.add ({ { 0.035f, 0.020f, 0.014f }, 0, 0.7f }); while (it.next()) { const V a = Front::at (it.x1, it.y1, -0.7f), b = Front::at (it.x2, it.y2, -0.7f); f.s.add (Capsule (a, b, 0.0165f), ink); ++i; } }
    // The tipper: a turned stick with two heads.
    f.lathe (716, 60, 846, 206, -28, { { 0, 0 }, { 0, 3 }, { 3, 7.5f }, { 11, 9.5f }, { 20, 8 }, { 30, 5 }, { 34, 6.4f }, { 37, 6.4f }, { 41, 4.6f }, { 84, 5.4f }, { 96, 6.6f }, { 108, 5.4f }, { 150, 4.4f }, { 156, 6.2f }, { 159, 6.2f }, { 164, 5 }, { 175, 8 }, { 185, 9.5f }, { 192, 7.5f }, { 195.5f, 3 }, { 195.5f, 0 } }, ash, true);
}

/** --only=folk: all of them; --only=folk:fiddle: one. */
inline void renderFolk (const juce::File& out, const juce::String& only, int samples, float scale)
{
    const std::pair<const char*, std::function<void (Folk&)>> all[] { { "fiddle", folkFiddle }, { "whistle", [] (Folk& f) { folkWhistle (f, kTin, false); } }, { "low-whistle", [] (Folk& f) { folkWhistle (f, kLow, true); } },
                                                                      { "flute", folkFlute }, { "pipes", folkPipes }, { "dulcimer", folkDulcimer }, { "zither", folkZither }, { "drum", folkDrum } };
    for (auto& [name, build] : all)
    {
        if (only.isNotEmpty() && only != name) continue;
        const auto start = juce::Time::getMillisecondCounter();
        Folk f; build (f); f.save (out, name, samples, scale);
        std::cout << "folk-" << name << " " << (juce::Time::getMillisecondCounter() - start) / 1000 << " s" << std::endl;
    }
}
}
