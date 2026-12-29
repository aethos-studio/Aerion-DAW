#pragma once
#include "Tracer.h"

// The amp, its microphone, the bass guitar and the knobs, seen straight on. Places are
// in the points of the windows that show them (Source/Devices/Pictures.h).
namespace Art
{
/** A flat piece cut to an outline, with soft edges. */
struct Slab final : Prim
{
    std::vector<std::array<float, 2>> p; float z, depth, soft;
    Slab (std::vector<std::array<float, 2>> outline, float top, float thick, float edge) : p (std::move (outline)), z (top), depth (thick), soft (edge) {}
    bool inside (float x, float y) const
    {
        bool in = false; for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) if ((p[i][1] > y) != (p[j][1] > y) && x < (p[j][0] - p[i][0]) * (y - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0]) in = ! in;
        return in;
    }
    bool hit (V o, V d, float near, Hit& h) const override
    {
        bool any = false;
        if (std::abs (d.z) > 1e-9f)
            if (const float t = (z - o.z) / d.z; t > near && t < h.t)
            {
                const V q = o + d * t;
                if (inside (q.x, q.y))
                {
                    float best = 1e30f, nx = 0, ny = 0;
                    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
                    {
                        const float ex = p[i][0] - p[j][0], ey = p[i][1] - p[j][1], u = std::clamp (((q.x - p[j][0]) * ex + (q.y - p[j][1]) * ey) / std::max (1e-12f, ex * ex + ey * ey), 0.0f, 1.0f);
                        const float dx = p[j][0] + ex * u - q.x, dy = p[j][1] + ey * u - q.y, l = std::hypot (dx, dy); if (l < best) { best = l; nx = dx; ny = dy; }
                    }
                    const float k = std::max (0.0f, 1 - best / soft); h.t = t; h.n = unit (V { nx / std::max (best, 1e-6f) * k * 1.3f, ny / std::max (best, 1e-6f) * k * 1.3f, 1 }); h.tangent = { 1, 0, 0 }; h.local = { q.x, q.y, best }; any = true;
                }
            }
        for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        {
            const V n = unit (V { p[i][1] - p[j][1], p[j][0] - p[i][0], 0 }); const float c = dot (d, n); if (std::abs (c) < 1e-9f) continue;
            const float t = dot (V { p[j][0], p[j][1], 0 } - o, n) / c; if (! (t > near && t < h.t)) continue;
            const V q = o + d * t; if (q.z > z || q.z < z - depth) continue;
            const float ex = p[i][0] - p[j][0], ey = p[i][1] - p[j][1], u = ((q.x - p[j][0]) * ex + (q.y - p[j][1]) * ey) / std::max (1e-12f, ex * ex + ey * ey); if (u < 0 || u > 1) continue;
            h.t = t; h.n = n; h.tangent = { 0, 0, 1 }; h.local = { q.x, q.y, 0 }; any = true;
        }
        return any;
    }
    Box3 box() const override   { Box3 b; for (auto& q : p) { b.add (V { q[0], q[1], z + 1e-4f }); b.add (V { q[0], q[1], z - depth }); } return b; }
    static std::vector<std::array<float, 2>> from (const juce::Path& path)
    {
        std::vector<std::array<float, 2>> out; juce::PathFlatteningIterator i (path, {}, 0.25f);
        while (i.next()) if (out.empty() || std::hypot (out.back()[0] - i.x2 * 0.01f, out.back()[1] + i.y2 * 0.01f) > 1e-3f) out.push_back ({ i.x2 * 0.01f, i.y2 * -0.01f });
        if (out.size() > 2 && std::hypot (out.back()[0] - out[0][0], out.back()[1] - out[0][1]) < 1e-3f) out.pop_back();
        return out;
    }
};

/** Everything here is seen from the front; z comes towards us. */
struct Front
{
    Scene s;
    static V at (float x, float y, float z = 0)   { return { x * 0.01f, y * -0.01f, z * 0.01f }; }
    void block (float x0, float y0, float x1, float y1, float z0, float z1, float edge, int m, int id = 0)   { s.add (Block (Frame { at ((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f) }, { (x1 - x0) * 0.005f, (y1 - y0) * 0.005f, (z1 - z0) * 0.005f }, edge * 0.01f), m, id); }
    void rod (float x0, float y0, float z0, float x1, float y1, float z1, float r, int m, int id = 0)         { s.add (Capsule (at (x0, y0, z0), at (x1, y1, z1), r * 0.01f), m, id); }
    /** Turned round the line of sight: { radius, height }. */
    void turned (float x, float y, float z, std::vector<std::array<float, 2>> p, int m, int id = 0, bool smooth = true)   { for (auto& q : p) { q[0] *= 0.01f; q[1] *= 0.01f; } s.add (Lathe (Frame::along (at (x, y, z), { 0, 0, 1 }), std::move (p), smooth), m, id); }
    void slab (const juce::Path& path, float top, float depth, float soft, int m, int id = 0)   { s.add (Slab (Slab::from (path), top * 0.01f, depth * 0.01f, soft * 0.01f), m, id); }
    void lamp (V c, V to, float w, float h, V power, int group = 0)
    {
        const V n = unit (to - c), u = unit (cross (V { 0, 1, 0.001f }, n)), v = cross (n, u); s.lamps.push_back ({ c - u * (w * 0.5f) - v * (h * 0.5f), u * w, v * h, power, false, group });
    }
    static Material rough (V colour, float metal, float r, float grain, float size, float amount)
    {
        Material m { colour, metal, r, grain };
        m.detail = [size, amount] (Material& q, V& n, const Hit&, V p) { n = unit (n + V { fbm (p.x * size, p.y * size, 1) - 0.5f, fbm (p.x * size, p.y * size, 7) - 0.5f, 0 } * amount); q.rough *= 0.8f + 0.4f * fbm (p.x * 3, p.y * 3, 4); };
        return m;
    }
    void backdrop (float w, float h, V accent)
    {
        Material wall { { 0.030f, 0.031f, 0.035f }, 0.5f, 0.38f };
        wall.detail = [] (Material& m, V& n, const Hit&, V p)
        {
            // Brushed plates with fine seams.
            n = unit (n + V { 0, noise (p.x * 5, p.y * 260) - 0.5f, 0 } * 0.09f); m.rough = 0.34f + 0.14f * fbm (p.x * 1.4f, p.y * 1.4f);
            const float gx = std::abs (p.x / 2.1f - std::round (p.x / 2.1f)) * 2.1f; if (gx < 0.012f) m.colour = m.colour * 0.1f;
        };
        s.add (Block (Frame { at (w * 0.5f, h * 0.5f, -55) }, { w * 0.02f, h * 0.03f, 0.05f }), s.add (wall));
        const float cx = w * 0.005f, cy = h * -0.005f;
        lamp ({ cx - 1.5f, cy + 5.0f, 4.5f }, { cx, cy, 0 }, 9, 1.4f, V { 0.86f, 0.93f, 1.0f } * 5.0f);
        lamp ({ cx + 7.5f, cy + 0.5f, 3.2f }, { cx, cy, 0 }, 0.8f, 4, V { 0.86f, 0.93f, 1.0f } * 7.0f);
        lamp ({ cx - 7.5f, cy - 0.6f, 2.4f }, { cx, cy, 0 }, 0.8f, 4, accent * 11.0f);
        lamp ({ cx, cy, 11.0f }, { cx, cy, 0 }, 12, 3, V { 0.8f, 0.85f, 0.9f } * 0.28f);
        s.sky = { 0.02f, 0.021f, 0.024f };
    }
};

inline void renderAmp (const juce::File& out, int samples, float scale)
{
    constexpr float W = 836, H = 230;
    Front f; auto& s = f.s;
    f.backdrop (W, H, { 1.0f, 0.42f, 0.10f });
    const int shellM = s.add (Front::rough ({ 0.055f, 0.057f, 0.063f }, 0, 0.45f, 0, 90, 0.35f));
    const int steel = s.add (Front::rough ({ 0.16f, 0.165f, 0.18f }, 1, 0.30f, 1.5f, 40, 0.05f)), bright = s.add ({ { 0.75f, 0.77f, 0.80f }, 1, 0.16f }), dark = s.add ({ { 0.006f, 0.006f, 0.007f }, 0, 0.8f });
    const int mesh = s.add ({ { 0.10f, 0.105f, 0.115f }, 1, 0.34f }), cone = s.add (Front::rough ({ 0.13f, 0.13f, 0.14f }, 0, 0.42f, 0, 60, 0.18f)), rubberM = s.add ({ { 0.012f, 0.012f, 0.013f }, 0, 0.5f }), dustM = s.add ({ { 0.42f, 0.43f, 0.46f }, 1, 0.30f });

    // Pedals: milled metal, one graphite, one deep green.
    for (int i = 0; i < 2; ++i)
    {
        const float x = 18 + (float) i * 104, r = x + 92, b = 208;
        const int body = s.add (Front::rough (i == 0 ? V { 0.12f, 0.15f, 0.21f } : V { 0.025f, 0.26f, 0.13f }, 0.92f, 0.36f, 1.2f, 70, 0.07f));
        juce::Path p; p.addRoundedRectangle (x, 40.0f, 92.0f, 168.0f, 9.0f); f.slab (p, 0, 50, 7, body);
        for (float sx : { x - 5, r + 5 }) { f.rod (sx - 4, 100, -22, sx + 4, 100, -22, 8, bright); }
        const float cx = x + 46;
        for (float qx : { x + 10, r - 10 }) for (float qy : { 50.0f, b - 10 }) { f.turned (qx, qy, 0, { { 0, 0.6f }, { 1.6f, 0.6f }, { 1.7f, 2.0f }, { 3.4f, 2.2f }, { 4.0f, 0 } }, bright); }
        f.turned (cx, b - 27, 0, { { 0, 17 }, { 8, 17 }, { 10.5f, 15 }, { 11, 8 }, { 11.5f, 5 }, { 15, 5 }, { 16.5f, 3 }, { 17, 0 } }, bright);
        f.turned (cx, 87, 0, { { 24.5f, 0.0f }, { 24.5f, 1.2f }, { 22.5f, 1.2f }, { 22.5f, 0 } }, dark, 0, false);
    }

    // The amp: a black box, slats, and valves that glow behind them.
    constexpr int kValves = 40;
    {
        const float x0 = 236, y0 = 40, x1 = 572, y1 = 208, wx0 = 258, wy0 = 60, wx1 = 550, wy1 = 160;
        juce::Path p; p.addRoundedRectangle (x0, y0, x1 - x0, y1 - y0, 8.0f);
        f.block (x0, y0, x1, y1, -50, -40, 0, dark);
        f.block (x0, y0, x1, wy0, -50, 0, 6, shellM); f.block (x0, wy1, x1, y1, -50, 0, 6, shellM); f.block (x0, y0 + 4, wx0, y1 - 4, -50, 0, 6, shellM); f.block (wx1, y0 + 4, x1, y1 - 4, -50, 0, 6, shellM);
        for (float y = wy0 + 6; y < wy1; y += 12.5f) f.block (wx0, y - 1.6f, wx1, y + 1.6f, -12, -3, 1.2f, steel);
        for (float x : { wx0 + 97.0f, wx0 + 195.0f }) f.block (x - 1.6f, wy0, x + 1.6f, wy1, -14, -5, 1.2f, steel);
        for (auto [a, b, c, d] : { std::array { wx0 - 3, wy0 - 3, wx1 + 3, wy0 }, { wx0 - 3, wy1, wx1 + 3, wy1 + 3 }, { wx0 - 3, wy0, wx0, wy1 }, { wx1, wy0, wx1 + 3, wy1 } }) f.block (a, b, c, d, -6, 2, 1.4f, steel);
        for (float cx : { x0 + 10, x1 - 10 }) for (float cy : { y0 + 10, y1 - 10 }) f.turned (cx, cy, 0, { { 0, 0.4f }, { 2, 0.4f }, { 2.2f, 2.4f }, { 4.6f, 2.6f }, { 5.4f, 0 } }, bright);
        Material valve { { 0.10f, 0.10f, 0.11f }, 0, 0.12f, 0, 1, 0.04f };
        valve.glow = { 9.0f, 9.0f, 9.0f };
        valve.detail = [] (Material& m, V&, const Hit&, V p)
        {
            const float up = (p.y + 1.62f) / 0.80f;   // foot to top
            const float wires = 0.35f + 0.65f * (float) (std::sin (p.x * 170) > 0.1f);
            m.glow = m.glow * (up > 0.18f && up < 0.70f ? wires * std::exp (-std::pow ((up - 0.42f) / 0.16f, 2.0f)) : 0.0f);
            if (up > 0.80f) { m.colour = { 0.6f, 0.62f, 0.65f }; m.metal = 1; m.rough = 0.12f; } else if (up < 0.10f) { m.colour = { 0.012f, 0.012f, 0.012f }; m.coat = 0.3f; }
        };
        const int v = s.add (valve);
        for (int i = 0; i < 6; ++i) { const float x = wx0 + 292 * ((float) i + 0.5f) / 6; f.rod (x, 160, -28, x, 94, -28, 11, v, kValves); }
        f.block (wx0, 157, wx1, 161, -44, -14, 1, steel);
        // Its name goes on this plate.
        f.block (404 - 105, 183 - 12, 404 + 105, 183 + 12, 0, 1.6f, 1.2f, steel);
    }

    // The cabinet: a speaker behind bars.
    {
        const float x0 = 592, y0 = 30, x1 = 822, y1 = 218, cx = 707, cy = 118, r = 69.5f;
        f.block (x0, y0, x1, y1, -55, -46, 0, dark);
        f.block (x0, y0, x1, y0 + 12, -50, 0, 6, shellM); f.block (x0, y1 - 21, x1, y1, -50, 0, 6, shellM); f.block (x0, y0 + 4, x0 + 12, y1 - 4, -50, 0, 6, shellM); f.block (x1 - 12, y0 + 4, x1, y1 - 4, -50, 0, 6, shellM);
        // Baffle with a round hole.
        f.turned (cx, cy, -20, { { r + 6, 0 }, { 84, 0 } }, shellM, 0, false);
        f.turned (cx, cy, -20, { { r + 6, 0 }, { r + 5, 3 }, { r, 3 }, { r - 1, 0 } }, steel);
        f.turned (cx, cy, -20, { { r - 1, 0 }, { r - 4, 3.5f }, { r - 8, 3.5f }, { r - 11, -1 }, { r * 0.62f, -10 }, { r * 0.30f, -19 } }, cone);
        f.turned (cx, cy, -39, { { 0, 9.5f }, { r * 0.10f, 9 }, { r * 0.20f, 6.8f }, { r * 0.27f, 3.4f }, { r * 0.31f, 0 } }, dustM);
        for (int i = 0; i < 8; ++i) { const float a = 2 * kPi * ((float) i + 0.5f) / 8; f.turned (cx + (r + 2.5f) * std::cos (a), cy + (r + 2.5f) * std::sin (a), -17, { { 0, 2 }, { 1.8f, 2 }, { 2.4f, 0 } }, bright); }
        // Expanded metal in front.
        const float gx0 = x0 + 11, gx1 = x1 - 11, gy0 = y0 + 11, gy1 = y1 - 20;
        for (float o = gx0 - (gy1 - gy0); o < gx1; o += 8.5f)
            for (int m : { 0, 1 })
            {
                float ax = o, ay = gy0, bx = o + (gy1 - gy0), by = gy1;
                if (ax < gx0) { ay += gx0 - ax; ax = gx0; } if (bx > gx1) { by -= bx - gx1; bx = gx1; }
                if (m) { const float t = gy0 + gy1; ay = t - ay; by = t - by; }
                f.rod (ax, ay, -8, bx, by, -8, 0.6f, mesh);
            }
        for (float qx : { x0 + 6, x1 - 6 }) for (float qy : { y0 + 6, y1 - 6 }) f.turned (qx, qy, 0, { { 0, 1 }, { 1.6f, 1 }, { 1.8f, 2.2f }, { 3.6f, 2.3f }, { 4.2f, 0 } }, bright);
        (void) rubberM;
    }
    // The microphone, on its own layer: below everything else, out of the picture.
    constexpr int kMic = 41;
    const float mx = 100, my = 420;
    {
        Material net { { 0.62f, 0.64f, 0.67f }, 1, 0.24f };
        net.detail = [] (Material& m, V& n, const Hit&, V p) { const float u = p.x * 62, v = p.y * 62, a = std::sin (u + v), b = std::sin (u - v); n = unit (n + V { a + b, a - b, 0 } * 0.22f); if (a * b < -0.25f) m.colour = m.colour * 0.12f; };
        const int netM = s.add (net);
        f.rod (mx, my + 8, 40, mx + 12, my + 78, 52, 8.5f, shellM, kMic);
        f.turned (mx, my, 40, { { 0, 15 }, { 6, 14 }, { 10.5f, 10 }, { 13, 4 }, { 13, -4 }, { 11, -9 } }, netM, kMic);
        f.turned (mx, my, 40, { { 13, 2.4f }, { 14.3f, 2.4f }, { 14.3f, -2.4f }, { 13, -2.4f } }, steel, kMic);
    }
    s.build();
    const Camera cam { { W * 0.005f, H * -0.005f, 10 }, { W * 0.005f, H * -0.005f, 0 }, W * 0.01f, true };
    const int w = juce::roundToInt (W * 2 * scale), h = juce::roundToInt (H * 2 * scale); auto all = [] (int id) { return id != kMic; };
    { Render r; r.run (s, cam, w, h, samples, all); r.bloom (0.3f, { juce::jmax (1, (int) (6 * scale)), juce::jmax (1, (int) (24 * scale)) }); save (r.picture (1.9f, false), out.getChildFile ("amp.jpg")); }
    { Render r; r.run (s, cam, w / 2, h / 2, samples, all, 1, kValves); r.bloom (0.8f, { juce::jmax (1, (int) (4 * scale)), juce::jmax (1, (int) (16 * scale)) }); save (r.brightness (0.16f), out.getChildFile ("amp-glow.jpg")); }
    const Camera mic { Front::at (mx, my + 32, 1000), Front::at (mx, my + 32, 0), 0.60f, true };
    { Render r; r.run (s, mic, juce::roundToInt (180 * scale), juce::roundToInt (300 * scale), samples, [] (int id) { return id == kMic; }); save (r.picture (2.6f, true), out.getChildFile ("mic.png")); }
}

inline void renderBass (const juce::File& out, int samples, float scale)
{
    constexpr float W = 896, H = 210, kNut = 86, m = H * 0.54f, neck = W * 0.70f; constexpr int kFrets = 15;
    Front f; auto& s = f.s;
    f.backdrop (W, H, { 1.0f, 0.42f, 0.10f });
    auto fretX = [&] (float n) { auto part = [] (float k) { return 1.0f - std::pow (2.0f, -k / 12.0f); }; return kNut + (neck - kNut) * part (n) / part ((float) kFrets); };
    auto stringY = [&] (int i, float x) { return m + (1.5f - (float) i) * (15.0f + 5.0f * std::clamp ((x - kNut) / (W - kNut), 0.0f, 1.0f)); };

    Material finish { { 0.05f, 0.05f, 0.055f }, 0, 0.45f, 0, 1, 0.10f };
    finish.detail = [] (Material& q, V&, const Hit& h, V p)
    {
        // Flamed maple under black stain, darker to the edge.
        const float wave = fbm (p.x * 2.0f + 2.5f * fbm (p.x * 0.8f, p.y * 0.9f, 3), p.y * 13.0f, 2), fine = noise (p.x * 9, p.y * 150);
        const float edge = std::clamp (h.local.z / 0.55f, 0.0f, 1.0f);
        q.colour = mix (V { 0.010f, 0.010f, 0.012f }, V { 0.34f, 0.33f, 0.345f } * (0.25f + 1.7f * std::max (0.0f, wave - 0.32f)) * (0.8f + 0.4f * fine), 0.12f + 0.88f * edge * edge);
    };
    Material board { { 0.045f, 0.032f, 0.026f }, 0, 0.48f };
    board.detail = [] (Material& q, V& n, const Hit&, V p) { const float g = fbm (p.x * 2.2f, p.y * 55), fine = noise (p.x * 14, p.y * 240); q.colour = q.colour * (0.45f + 1.1f * g) * (0.8f + 0.4f * fine); n = unit (n + V { 0, (fine - 0.5f) * 0.12f + (p.y + 1.134f) * 0.55f, 0 }); };
    const int body = s.add (finish), fb = s.add (board), steel = s.add ({ { 0.80f, 0.82f, 0.85f }, 1, 0.14f }), nickel = s.add (Front::rough ({ 0.11f, 0.115f, 0.125f }, 1, 0.30f, 1, 50, 0.06f)), dark = s.add (Front::rough ({ 0.018f, 0.018f, 0.020f }, 0, 0.40f, 0, 80, 0.10f));
    const int pearl = s.add ({ { 0.55f, 0.60f, 0.62f }, 0.3f, 0.22f, 0, 1, 0.05f }), bone = s.add ({ { 0.07f, 0.07f, 0.075f }, 0, 0.3f }), side = s.add ({ { 0.30f, 0.29f, 0.28f }, 0, 0.35f, 0, 0.6f, 0.1f });

    const float x = neck - 26;
    juce::Path b; b.startNewSubPath (W + 40, m - 150);
    b.cubicTo (x + 150, m - 122, x + 96, m - 74, x - 18, m - 98); b.cubicTo (x - 70, m - 104, x - 40, m - 54, x + 12, m - 44); b.lineTo (x + 12, m + 44);
    b.cubicTo (x - 14, m + 50, x - 40, m + 92, x + 22, m + 86); b.cubicTo (x + 104, m + 74, x + 150, m + 122, W + 40, m + 150); b.closeSubPath();
    f.slab (b, -8, 34, 13, body);
    juce::Path head; head.startNewSubPath (kNut + 4, m - 31); head.lineTo (kNut - 14, m - 34); head.lineTo (kNut - 40, m - 47); head.lineTo (-20, m - 60); head.lineTo (-20, m + 30); head.lineTo (kNut - 46, m + 44); head.lineTo (kNut - 14, m + 34); head.lineTo (kNut + 4, m + 31); head.closeSubPath();
    f.slab (head, -10, 14, 5, body);
    juce::Path n; n.startNewSubPath (kNut, m - 32); n.lineTo (neck, m - 38); n.lineTo (neck, m + 38); n.lineTo (kNut, m + 32); n.closeSubPath();
    f.slab (n, -2, 7, 2.5f, fb); juce::Path under; under.startNewSubPath (kNut, m - 32.8f); under.lineTo (neck, m - 38.8f); under.lineTo (neck, m + 38.8f); under.lineTo (kNut, m + 32.8f); under.closeSubPath(); f.slab (under, -4, 14, 2, side);

    for (int k : { 3, 5, 7, 9, 12, 15 })   // slanted blades for markers
        for (float o : k == 12 ? std::vector<float> { -17, 17 } : std::vector<float> { 0 })
        {
            const float c = (fretX ((float) k - 1) + fretX ((float) k)) * 0.5f, half = k == 12 ? 9.0f : 17.0f; juce::Path q;
            q.startNewSubPath (c + 7, m + o - half); q.lineTo (c + 2, m + o - half); q.lineTo (c - 7, m + o + half); q.lineTo (c - 2, m + o + half); q.closeSubPath(); f.slab (q, -1.7f, 1, 0.6f, pearl);
        }
    for (int k = 1; k <= kFrets; ++k) { const float fx = fretX ((float) k), h = 31 + 6 * (fx - kNut) / (neck - kNut); f.rod (fx, m - h, -1.6f, fx, m + h, -1.6f, 1.7f, steel); }
    f.block (kNut - 5, m - 32, kNut + 1, m + 32, -6, 3, 1.5f, bone);
    for (int i = 0; i < 4; ++i)
    {
        const float px = 16 + (float) (3 - i) * 14, py = stringY (i, 0); f.turned (px, py, -10, { { 0, 9 }, { 2.4f, 9 }, { 3.6f, 8 }, { 3.2f, 5 }, { 3.6f, 2.5f }, { 6.6f, 2 }, { 7.4f, 0 } }, steel);
    }

    for (float px : { x + 74, x + 142 })
    {
        juce::Path p; p.addRoundedRectangle (px - 12, m - 43, 24.0f, 86.0f, 4.0f); f.slab (p, 3, 14, 3, dark);
        juce::Path rim; rim.addRoundedRectangle (px - 14, m - 45, 28.0f, 90.0f, 5.0f); f.slab (rim, -6.5f, 4, 1.5f, nickel);
        for (int i = 0; i < 4; ++i) for (float o : { -4.5f, 4.5f }) f.turned (px + o, stringY (i, px), 3, { { 0, 1.0f }, { 1.9f, 0.9f }, { 2.3f, 0 } }, steel);
    }
    juce::Path plate; plate.addRoundedRectangle (W - 62, m - 47, 48.0f, 94.0f, 3.0f); f.slab (plate, -4, 4, 1.5f, nickel);
    for (int i = 0; i < 4; ++i)
    {
        const float y = stringY (i, W - 40); f.block (W - 56, y - 7.5f, W - 20, y + 7.5f, -4, 4, 1.6f, nickel); f.turned (W - 41, y, 4, { { 0, 4 }, { 3.5f, 3.8f }, { 5.5f, 0 } }, steel);
        for (float o : { -4.5f, 4.5f }) f.turned (W - 27, y + o, 4, { { 0, -0.5f }, { 1, -0.5f }, { 1.1f, 0.6f }, { 1.9f, 0.5f }, { 2.1f, 0 } }, steel);
    }
    // Light from behind the guitar.
    for (float y : { m - 50, m + 50 }) f.lamp (Front::at (340, y, -38), Front::at (340, y, -55), 5.4f, 0.05f, V { 1.0f, 0.42f, 0.10f } * 26.0f);
    s.build();
    const Camera cam { { W * 0.005f, H * -0.005f, 10 }, { W * 0.005f, H * -0.005f, 0 }, W * 0.01f, true };
    Render r; r.run (s, cam, juce::roundToInt (W * 2 * scale), juce::roundToInt (H * 2 * scale), samples, [] (int) { return true; });
    r.bloom (0.3f, { juce::jmax (1, (int) (6 * scale)), juce::jmax (1, (int) (24 * scale)) }); save (r.picture (1.6f, false), out.getChildFile ("bass.jpg"));
}

inline void renderGuitar (const juce::File& out, int samples, float scale)
{
    constexpr float W = 896, H = 210, kNut = 86, m = H * 0.54f, neck = W * 0.70f; constexpr int kFrets = 19, kStrings = 6;
    Front f; auto& s = f.s;
    f.backdrop (W, H, { 0.42f, 0.26f, 1.0f });
    auto fretX = [&] (float n) { auto part = [] (float k) { return 1.0f - std::pow (2.0f, -k / 12.0f); }; return kNut + (neck - kNut) * part (n) / part ((float) kFrets); };
    auto stringY = [&] (int i, float x) { return m + (2.5f - (float) i) * (10.0f + 2.6f * std::clamp ((x - kNut) / (W - kNut), 0.0f, 1.0f)); };

    Material finish { { 0.05f, 0.05f, 0.055f }, 0, 0.45f, 0, 1, 0.10f };
    finish.detail = [] (Material& q, V& n, const Hit& h, V p)
    {
        // Rows of feathers under the lacquer: black, with the violet and green of a raven's wing.
        const float u = p.x * 2.6f + p.y * 1.1f, v = p.y * 5.2f - p.x * 1.5f, row = std::floor (u), x = u - row, y = v + 0.5f * (float) ((int) row & 1) + 0.25f * noise (row * 3.1f, 0.5f), c = y - std::floor (y) - 0.5f;
        const float quill = std::exp (-std::pow (c / 0.030f, 2.0f)), tip = std::clamp ((x - 0.72f + 1.5f * c * c) / 0.28f, 0.0f, 1.0f), barb = 0.5f + 0.5f * std::sin ((x * 34 + std::abs (c) * 46));
        const float edge = std::clamp (h.local.z / 0.40f, 0.0f, 1.0f), sheen = fbm (p.x * 0.9f + 3, p.y * 1.3f, 3);
        q.colour = (mix (V { 0.050f, 0.026f, 0.15f }, V { 0.014f, 0.095f, 0.10f }, std::clamp (2.4f * sheen - 0.7f, 0.0f, 1.0f)) * (0.35f + 0.65f * barb) * (1 - 0.85f * tip) + V { 0.12f, 0.11f, 0.17f } * quill * 0.7f) * (0.25f + 0.95f * edge) + V { 0.004f, 0.004f, 0.006f };
        n = unit (n + V { 0.10f * tip, (c > 0 ? 0.10f : -0.10f) * (1 - quill), 0 });
    };
    Material board { { 0.045f, 0.032f, 0.026f }, 0, 0.48f };
    board.detail = [] (Material& q, V& n, const Hit&, V p) { const float g = fbm (p.x * 2.2f, p.y * 55), fine = noise (p.x * 14, p.y * 240); q.colour = q.colour * (0.45f + 1.1f * g) * (0.8f + 0.4f * fine); n = unit (n + V { 0, (fine - 0.5f) * 0.12f + (p.y + 1.134f) * 0.55f, 0 }); };
    const int body = s.add (finish), fb = s.add (board), steel = s.add ({ { 0.80f, 0.82f, 0.85f }, 1, 0.14f }), nickel = s.add (Front::rough ({ 0.11f, 0.115f, 0.125f }, 1, 0.30f, 1, 50, 0.06f)), dark = s.add (Front::rough ({ 0.018f, 0.018f, 0.020f }, 0, 0.40f, 0, 80, 0.10f));
    const int pearl = s.add ({ { 0.55f, 0.60f, 0.62f }, 0.3f, 0.22f, 0, 1, 0.05f }), bone = s.add ({ { 0.07f, 0.07f, 0.075f }, 0, 0.3f }), side = s.add ({ { 0.30f, 0.29f, 0.28f }, 0, 0.35f, 0, 0.6f, 0.1f });

    const float x = neck - 26;
    juce::Path b; b.startNewSubPath (W + 40, m - 150);
    b.cubicTo (x + 150, m - 116, x + 104, m - 74, x + 40, m - 84); b.cubicTo (x - 10, m - 92, x - 52, m - 108, x - 96, m - 122); b.cubicTo (x - 62, m - 84, x - 26, m - 52, x + 14, m - 40); b.lineTo (x + 14, m + 40);
    b.cubicTo (x - 8, m + 48, x - 34, m + 74, x - 60, m + 106); b.cubicTo (x - 12, m + 92, x + 22, m + 80, x + 58, m + 78); b.cubicTo (x + 112, m + 76, x + 150, m + 116, W + 40, m + 150); b.closeSubPath();
    f.slab (b, -8, 34, 13, body);
    juce::Path head; head.startNewSubPath (kNut + 4, m - 31); head.lineTo (kNut - 14, m - 34); head.lineTo (kNut - 40, m - 47); head.lineTo (-20, m - 60); head.lineTo (-20, m + 30); head.lineTo (kNut - 46, m + 44); head.lineTo (kNut - 14, m + 34); head.lineTo (kNut + 4, m + 31); head.closeSubPath();
    f.slab (head, -10, 14, 5, body);
    juce::Path n; n.startNewSubPath (kNut, m - 32); n.lineTo (neck, m - 38); n.lineTo (neck, m + 38); n.lineTo (kNut, m + 32); n.closeSubPath();
    f.slab (n, -2, 7, 2.5f, fb); juce::Path under; under.startNewSubPath (kNut, m - 32.8f); under.lineTo (neck, m - 38.8f); under.lineTo (neck, m + 38.8f); under.lineTo (kNut, m + 32.8f); under.closeSubPath(); f.slab (under, -4, 14, 2, side);

    for (int k : { 3, 5, 7, 9, 12, 15, 17, 19 })   // slanted blades for markers
        for (float o : k == 12 ? std::vector<float> { -17, 17 } : std::vector<float> { 0 })
        {
            const float c = (fretX ((float) k - 1) + fretX ((float) k)) * 0.5f, half = k == 12 ? 9.0f : 17.0f; juce::Path q;
            q.startNewSubPath (c + 7, m + o - half); q.lineTo (c + 2, m + o - half); q.lineTo (c - 7, m + o + half); q.lineTo (c - 2, m + o + half); q.closeSubPath(); f.slab (q, -1.7f, 1, 0.6f, pearl);
        }
    for (int k = 1; k <= kFrets; ++k) { const float fx = fretX ((float) k), h = 31 + 6 * (fx - kNut) / (neck - kNut); f.rod (fx, m - h, -1.6f, fx, m + h, -1.6f, 1.25f, steel); }
    f.block (kNut - 5, m - 32, kNut + 1, m + 32, -6, 3, 1.5f, bone);
    for (int i = 0; i < kStrings; ++i)
    {
        const float px = 10 + (float) (5 - i) * 11, py = stringY (i, 0); f.turned (px, py, -10, { { 0, 8 }, { 1.8f, 8 }, { 2.6f, 7 }, { 2.3f, 4.5f }, { 2.6f, 2.2f }, { 4.4f, 1.8f }, { 4.9f, 0 } }, steel);
    }

    for (float px : { x + 62, x + 146 })
    {
        juce::Path p; p.addRoundedRectangle (px - 17, m - 41, 34.0f, 82.0f, 4.0f); f.slab (p, 3, 14, 3, dark);
        juce::Path rim; rim.addRoundedRectangle (px - 20, m - 45, 40.0f, 90.0f, 5.0f); f.slab (rim, -6.5f, 4, 1.5f, nickel);
        for (int i = 0; i < kStrings; ++i) for (float o : { -8.5f, 8.5f }) f.turned (px + o, stringY (i, px), 3, { { 0, 1.0f }, { 1.9f, 0.9f }, { 2.3f, 0 } }, steel);
    }
    juce::Path plate; plate.addRoundedRectangle (W - 62, m - 47, 48.0f, 94.0f, 3.0f); f.slab (plate, -4, 4, 1.5f, nickel);
    for (int i = 0; i < kStrings; ++i)
    {
        const float y = stringY (i, W - 40); f.block (W - 56, y - 5.2f, W - 20, y + 5.2f, -4, 4, 1.6f, nickel); f.turned (W - 41, y, 4, { { 0, 4 }, { 2.4f, 3.8f }, { 3.8f, 0 } }, steel);
        for (float o : { -3.0f, 3.0f }) f.turned (W - 27, y + o, 4, { { 0, -0.5f }, { 1, -0.5f }, { 1.1f, 0.6f }, { 1.9f, 0.5f }, { 2.1f, 0 } }, steel);
    }
    // Light from behind the guitar.
    for (float y : { m - 50, m + 50 }) f.lamp (Front::at (340, y, -38), Front::at (340, y, -55), 5.4f, 0.05f, V { 0.42f, 0.26f, 1.0f } * 30.0f);
    s.build();
    const Camera cam { { W * 0.005f, H * -0.005f, 10 }, { W * 0.005f, H * -0.005f, 0 }, W * 0.01f, true };
    Render r; r.run (s, cam, juce::roundToInt (W * 2 * scale), juce::roundToInt (H * 2 * scale), samples, [] (int) { return true; });
    r.bloom (0.3f, { juce::jmax (1, (int) (6 * scale)), juce::jmax (1, (int) (24 * scale)) }); save (r.picture (1.6f, false), out.getChildFile ("guitar.jpg"));
}

/** The same neck on a hollow body: a spruce top with its hole, and pins in the bridge. */
inline void renderAcoustic (const juce::File& out, int samples, float scale)
{
    constexpr float W = 896, H = 210, kNut = 86, m = H * 0.54f, neck = W * 0.70f; constexpr int kFrets = 19, kStrings = 6;
    Front f; auto& s = f.s;
    f.backdrop (W, H, { 1.0f, 0.52f, 0.20f });
    auto fretX = [&] (float n) { auto part = [] (float k) { return 1.0f - std::pow (2.0f, -k / 12.0f); }; return kNut + (neck - kNut) * part (n) / part ((float) kFrets); };
    auto stringY = [&] (int i, float x) { return m + (2.5f - (float) i) * (10.0f + 2.6f * std::clamp ((x - kNut) / (W - kNut), 0.0f, 1.0f)); };

    Material finish { { 0.05f, 0.05f, 0.055f }, 0, 0.45f, 0, 1, 0.10f };
    finish.detail = [] (Material& q, V&, const Hit& h, V p)
    {
        // Spruce: fine straight grain along the strings, honey at the middle and burnt towards the edge.
        const float line = noise (p.x * 0.35f, p.y * 46.0f + 0.6f * noise (p.x * 0.5f, p.y * 3.0f)), silk = fbm (p.x * 5.0f, p.y * 24.0f, 7), edge = std::clamp (h.local.z / 0.75f, 0.0f, 1.0f);
        q.colour = mix (V { 0.060f, 0.018f, 0.008f }, V { 0.56f, 0.285f, 0.095f }, 0.06f + 0.94f * edge) * (0.62f + 0.38f * line) * (0.85f + 0.3f * silk);
    };
    Material maple { { 0.10f, 0.045f, 0.02f }, 0, 0.4f, 0, 1, 0.08f };
    maple.detail = [] (Material& q, V&, const Hit&, V p) { q.colour = q.colour * (0.5f + 1.0f * fbm (p.x * 3.0f, p.y * 40.0f)); };
    Material board { { 0.045f, 0.032f, 0.026f }, 0, 0.48f };
    board.detail = [] (Material& q, V& n, const Hit&, V p) { const float g = fbm (p.x * 2.2f, p.y * 55), fine = noise (p.x * 14, p.y * 240); q.colour = q.colour * (0.45f + 1.1f * g) * (0.8f + 0.4f * fine); n = unit (n + V { 0, (fine - 0.5f) * 0.12f + (p.y + 1.134f) * 0.55f, 0 }); };
    const int body = s.add (finish), headwood = s.add (maple), fb = s.add (board), steel = s.add ({ { 0.80f, 0.82f, 0.85f }, 1, 0.14f }), nickel = s.add (Front::rough ({ 0.11f, 0.115f, 0.125f }, 1, 0.30f, 1, 50, 0.06f)), dark = s.add (Front::rough ({ 0.018f, 0.018f, 0.020f }, 0, 0.40f, 0, 80, 0.10f));
    const int pearl = s.add ({ { 0.55f, 0.60f, 0.62f }, 0.3f, 0.22f, 0, 1, 0.05f }), bone = s.add ({ { 0.07f, 0.07f, 0.075f }, 0, 0.3f }), side = s.add ({ { 0.30f, 0.29f, 0.28f }, 0, 0.35f, 0, 0.6f, 0.1f });

    const float x = neck - 26;
    juce::Path b; b.startNewSubPath (W + 60, m - 170);
    b.cubicTo (x + 170, m - 150, x + 60, m - 150, x + 14, m - 96); b.cubicTo (x - 6, m - 72, x - 2, m - 52, x + 14, m - 40); b.lineTo (x + 14, m + 40);
    b.cubicTo (x - 34, m + 46, x - 56, m + 70, x - 60, m + 130); b.lineTo (W + 60, m + 170); b.closeSubPath();
    f.slab (b, -8, 34, 13, body);
    juce::Path head; head.startNewSubPath (kNut + 4, m - 31); head.lineTo (kNut - 14, m - 34); head.lineTo (kNut - 40, m - 47); head.lineTo (-20, m - 60); head.lineTo (-20, m + 30); head.lineTo (kNut - 46, m + 44); head.lineTo (kNut - 14, m + 34); head.lineTo (kNut + 4, m + 31); head.closeSubPath();
    f.slab (head, -10, 14, 5, headwood);
    juce::Path n; n.startNewSubPath (kNut, m - 32); n.lineTo (neck, m - 38); n.lineTo (neck, m + 38); n.lineTo (kNut, m + 32); n.closeSubPath();
    f.slab (n, -2, 7, 2.5f, fb); juce::Path under; under.startNewSubPath (kNut, m - 32.8f); under.lineTo (neck, m - 38.8f); under.lineTo (neck, m + 38.8f); under.lineTo (kNut, m + 32.8f); under.closeSubPath(); f.slab (under, -4, 14, 2, side);

    for (int k : { 3, 5, 7, 9, 12, 15, 17, 19 })   // slanted blades for markers
        for (float o : k == 12 ? std::vector<float> { -17, 17 } : std::vector<float> { 0 })
        {
            const float c = (fretX ((float) k - 1) + fretX ((float) k)) * 0.5f, half = k == 12 ? 9.0f : 17.0f; juce::Path q;
            q.startNewSubPath (c + 7, m + o - half); q.lineTo (c + 2, m + o - half); q.lineTo (c - 7, m + o + half); q.lineTo (c - 2, m + o + half); q.closeSubPath(); f.slab (q, -1.7f, 1, 0.6f, pearl);
        }
    for (int k = 1; k <= kFrets; ++k) { const float fx = fretX ((float) k), h = 31 + 6 * (fx - kNut) / (neck - kNut); f.rod (fx, m - h, -1.6f, fx, m + h, -1.6f, 1.25f, steel); }
    f.block (kNut - 5, m - 32, kNut + 1, m + 32, -6, 3, 1.5f, bone);
    for (int i = 0; i < kStrings; ++i)
    {
        const float px = 10 + (float) (5 - i) * 11, py = stringY (i, 0); f.turned (px, py, -10, { { 0, 8 }, { 1.8f, 8 }, { 2.6f, 7 }, { 2.3f, 4.5f }, { 2.6f, 2.2f }, { 4.4f, 1.8f }, { 4.9f, 0 } }, steel);
    }

    const int ring = s.add ({ { 0.50f, 0.42f, 0.30f }, 0, 0.35f }), hole = s.add ({ { 0.004f, 0.003f, 0.003f }, 0, 0.9f }), wood = s.add (board);
    const float cx = x + 104; auto disc = [&] (float r, float z, int what) { juce::Path p; p.addEllipse (cx - r, m - r, 2 * r, 2 * r); f.slab (p, z, 1, 0.3f, what); };
    disc (58, -7.7f, dark); disc (56.5f, -7.5f, ring); disc (54.5f, -7.3f, wood); disc (49.5f, -7.1f, ring); disc (48, -6.9f, dark); disc (46, -6.7f, hole);
    juce::Path bridge; bridge.addRoundedRectangle (W - 68, m - 66, 44.0f, 132.0f, 7.0f); f.slab (bridge, -3, 8, 3, wood);
    f.block (W - 60, m - 40, W - 55, m + 40, -6.5f, 5, 1.6f, s.add ({ { 0.62f, 0.58f, 0.48f }, 0, 0.3f, 0, 0.6f, 0.1f }));
    for (int i = 0; i < kStrings; ++i) f.turned (W - 40, stringY (i, W - 40), -3, { { 0, 3.4f }, { 2.4f, 3.0f }, { 3.6f, 1.6f }, { 3.9f, 0 } }, bone);
    // Light from behind the guitar.
    for (float y : { m - 50, m + 50 }) f.lamp (Front::at (340, y, -38), Front::at (340, y, -55), 5.4f, 0.05f, V { 1.0f, 0.50f, 0.18f } * 26.0f);
    s.build();
    const Camera cam { { W * 0.005f, H * -0.005f, 10 }, { W * 0.005f, H * -0.005f, 0 }, W * 0.01f, true };
    Render r; r.run (s, cam, juce::roundToInt (W * 2 * scale), juce::roundToInt (H * 2 * scale), samples, [] (int) { return true; });
    r.bloom (0.3f, { juce::jmax (1, (int) (6 * scale)), juce::jmax (1, (int) (24 * scale)) }); save (r.picture (1.6f, false), out.getChildFile ("guitar-acoustic.jpg"));
}

/** A knob from above without its pointer, which the window draws. */
inline void renderKnob (const juce::File& out, int samples, float scale)
{
    Front f; auto& s = f.s;
    Material grip { { 0.020f, 0.020f, 0.022f }, 0, 0.34f, 0, 0.5f, 0.18f };
    grip.detail = [] (Material&, V& n, const Hit& h, V)
    {
        const float r = std::hypot (h.local.x, h.local.z), a = std::atan2 (h.local.x, h.local.z); if (r < 0.36f) return;
        n = unit (n + V { -std::sin (a), std::cos (a), 0 } * (0.75f * std::sin (a * 40)));
    };
    Material cap { { 0.23f, 0.235f, 0.25f }, 1, 0.26f, 2.2f };
    cap.detail = [] (Material&, V& n, const Hit& h, V) { const float r = std::hypot (h.local.x, h.local.z); const V o = unit (V { h.local.x, 0, h.local.z } + V { 1e-6f, 0, 0 }); (void) o; n = unit (n + unit (V { n.x, n.y, 0 } + V { 1e-5f, 0, 0 }) * ((hash ((int) (r * 1400), 3) - 0.5f) * 0.05f)); };
    f.turned (0, 0, 0, { { 0, 26 }, { 33.5f, 26 }, { 35.5f, 25 }, { 36.5f, 23.5f } }, s.add (cap));
    f.turned (0, 0, 0, { { 36.5f, 23.5f }, { 37.5f, 25 }, { 40, 25 }, { 43.5f, 23 }, { 46, 18 }, { 48.5f, 4 }, { 49.5f, 0 } }, s.add (grip));
    f.lamp ({ -1.6f, 2.6f, 2.6f }, {}, 2.2f, 1.0f, V { 0.92f, 0.96f, 1.0f } * 9.0f); f.lamp ({ 2.8f, 0.2f, 1.4f }, {}, 0.5f, 2.2f, V { 0.92f, 0.96f, 1.0f } * 6.0f); f.lamp ({ -0.4f, -2.8f, 1.0f }, {}, 1.8f, 0.5f, V { 0.85f, 0.92f, 1.0f } * 3.0f); f.lamp ({ 0.2f, 0.8f, 5 }, {}, 1.6f, 0.5f, V { 1, 1, 1 } * 2.0f);
    s.sky = { 0.05f, 0.052f, 0.058f }; s.build();
    Render r; const int size = juce::roundToInt (320 * scale); r.run (s, { { 0, 0, 10 }, {}, 1.0f, true }, size, size, samples, [] (int) { return true; }); save (r.picture (1.2f, true), out.getChildFile ("knob.png"));
}
}
