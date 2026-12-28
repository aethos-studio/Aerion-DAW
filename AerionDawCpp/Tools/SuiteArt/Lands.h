#pragma once
#include "Tracer.h"

// The landscapes of Soundscapes: hills, water, stones and trees, seen through
// mist, found by walking along the ray. Metres; x right, y up, z towards the viewer.
namespace Art
{
struct Land
{
    juce::String name;
    V eye { 0, 3, 0 }, look { 0, 2, -40 }; float view = 0.62f;      // half the picture's width at distance 1
    V sun { 0.3f, 0.12f, -1 }, sunLight { 3, 2, 1.2f };             // towards it
    V top { 0.05f, 0.1f, 0.25f }, horizon { 0.8f, 0.5f, 0.35f }, haze { 0.6f, 0.45f, 0.4f };
    float fog = 0.004f, lowFog = 0.03f, lowFogTop = 4;              // everywhere, and lying in the valleys
    float disc = 0;                                                 // size of a sun or moon that can be seen
    V discLight { 1, 1, 1 };
    float cloud = 0.5f, stars = 0, aurora = 0, bolt = 0;
    float water = -1000;                                            // its height
    float snow = 0;                                                 // 0 none ... 1 everywhere flat enough
    V grass { 0.10f, 0.13f, 0.04f }, rock { 0.16f, 0.15f, 0.14f };
    std::function<float (float, float)> ground;                     // the height at x, z
    std::function<float (V, int&)> things;                          // distance to what stands there; says which: 1 stone, 2 bark, 3 needles, 4 wall, 5 roof, 6 glow
    V glow { 6, 2.4f, 0.6f };
    std::vector<std::pair<V, V>> lamps;                             // fires: where, and how bright at one metre
    float exposure = 1, careful = 0.55f;                            // the step over the ground: small where it is steep
};

inline float ridge (float x, float y, int octaves)
{
    float sum = 0, size = 0.5f, weight = 1;
    for (int i = 0; i < octaves; ++i) { float n = 1 - std::abs (2 * noise (x, y, 3.7f * (float) i) - 1); n *= n * weight; weight = std::clamp (n * 1.8f, 0.0f, 1.0f); sum += n * size; size *= 0.48f; const float a = x * 1.62f - y * 1.18f; y = x * 1.18f + y * 1.62f; x = a; }
    return sum;
}
inline float soft (float a, float b, float x)   { x = std::clamp ((x - a) / (b - a), 0.0f, 1.0f); return x * x * (3 - 2 * x); }
inline float boxAt (V p, V half, float round)   { const V q { std::abs (p.x) - half.x + round, std::abs (p.y) - half.y + round, std::abs (p.z) - half.z + round }; return len ({ std::max (q.x, 0.0f), std::max (q.y, 0.0f), std::max (q.z, 0.0f) }) + std::min (0.0f, std::max (q.x, std::max (q.y, q.z))) - round; }
inline V turned (V p, float a)                  { const float c = std::cos (a), s = std::sin (a); return { c * p.x + s * p.z, p.y, c * p.z - s * p.x }; }

/** A fir of height 1: boughs in tiers that hang and thin out. */
inline float fir (V p, float seed, float from)
{
    const float r = std::sqrt (p.x * p.x + p.z * p.z), a = std::atan2 (p.z, p.x);
    const float tier = p.y * 19 + 0.7f * std::sin (a * 5 + seed * 40), part = tier - std::floor (tier);
    const float bough = noise (a * 3.2f + 20, std::floor (tier) * 3.7f, seed * 50), needles = noise (p.x * 75, p.y * 90, p.z * 75);
    const float wide = 0.20f * std::pow (std::max (0.0f, 1 - p.y), 1.1f) * 1.15f * (0.30f + 0.70f * (1 - part)) * (0.35f + 0.95f * bough) * (0.62f + 0.75f * needles) * soft (from, from + 0.12f, p.y);
    return std::max (std::max (r - wide, p.y - 1), from - p.y) * 0.32f;
}

struct LandPicture : Render
{
    const Land& s;
    explicit LandPicture (const Land& l) : s (l) {}

    float height (V p) const   { return p.y - s.ground (p.x, p.z); }
    float distance (V p, int& what) const
    {
        what = 0; float d = height (p) * s.careful;
        if (s.things) { int w = 0; if (const float t = s.things (p, w); t < d) { d = t; what = w; } }
        return d;
    }
    /** Walks to the first thing; below 0 = nothing. */
    float walk (V o, V d, float from, float far, int& what, int steps = 420) const
    {
        float t = from;
        for (int i = 0; i < steps && t < far; ++i)
        {
            const V p = o + d * t; const float h = distance (p, what);
            if (h < 0.0009f * t + 0.002f) return t;
            if (d.y > 0 && p.y > 420) return -1;
            t += std::max (h, 0.0006f * t + 0.004f);
        }
        return what == 0 && height (o + d * t) < 0.02f * t && t < far ? t : -1;
    }
    float shade (V o, V d) const
    {
        float t = 0.15f, light = 1; int w = 0;
        for (int i = 0; i < 70 && t < 700; ++i) { const float h = distance (o + d * t, w); light = std::min (light, 14 * h / t); if (light < 0.01f) return 0; t += std::max (h, 0.02f * t + 0.03f); }
        return std::clamp (light, 0.0f, 1.0f);
    }
    float clouds (V d) const
    {
        if (d.y < 0.005f) return 0;
        const float k = 1 / (d.y + 0.12f), x = d.x * k * 1.5f, y = d.z * k * 2.2f;
        const float warp = fbm (x * 0.7f, y * 0.7f, 5);
        return soft (0.62f - 0.42f * s.cloud, 0.98f - 0.30f * s.cloud, fbm (x + 1.6f * warp, y + 0.8f * warp, 1.3f) + 0.22f * fbm (x * 5, y * 6, 9) - 0.05f) * soft (0.0f, 0.10f, d.y);
    }
    V sky (V d) const
    {
        const V sun = unit (s.sun); const float up = std::max (0.0f, d.y), to = std::max (0.0f, dot (d, sun));
        V c = mix (s.horizon, s.top, 1 - std::exp (-up * 5.5f));
        c = c + s.sunLight * (0.10f * std::pow (to, 6.0f) + 0.22f * std::pow (to, 60.0f));
        const float cover = clouds (d);
        if (s.stars > 0)
        {
            const float a = std::atan2 (d.x, -d.z) * 260, b = std::asin (std::clamp (d.y, -1.0f, 1.0f)) * 260; const int x = (int) std::floor (a), y = (int) std::floor (b);
            if (const float h = hash (x, y, 7); h > 0.988f) { const float u = a - (float) x - 0.2f - 0.6f * hash (x, y, 1), v = b - (float) y - 0.2f - 0.6f * hash (x, y, 2); c = c + V { 0.85f, 0.92f, 1 } * (s.stars * (0.3f + 2.4f * std::pow (hash (x, y, 3), 5.0f)) * std::exp (-(u * u + v * v) * 90) * (1 - cover) * soft (0.02f, 0.2f, d.y)); }
        }
        if (s.aurora > 0 && d.y > 0.01f)
        {
            // Curtains: thin sheets of light far up, brightest at their lower edge.
            for (int k = 0; k < 26; ++k)
            {
                const float h = 1 + 0.055f * (float) k, t = h / (d.y + 0.16f), x = d.x * t, z = d.z * t;
                const float line = std::abs (z + 2.6f + 0.55f * std::sin (x * 0.9f + 1.0f) + 0.9f * (noise (x * 0.6f, 3) - 0.5f) + 0.25f * noise (x * 2.3f, 8));
                const float rays = 0.35f + 0.65f * noise (x * 9, 2, 0.5f * (float) k * 0.05f), fade = std::exp (-0.13f * (float) k) * soft (0, 2, (float) k);
                c = c + mix ({ 0.10f, 1.0f, 0.50f }, { 0.55f, 0.22f, 1.0f }, soft (4, 20, (float) k)) * (s.aurora * 0.115f * fade * rays * std::exp (-line * line * 26));
            }
        }
        if (s.disc > 0)
        {
            const float angle = std::acos (std::clamp (dot (d, sun), -1.0f, 1.0f)) / s.disc;
            if (angle < 1.15f) c = c + s.discLight * ((1 - soft (0.94f, 1.06f, angle)) * (s.stars > 0 ? 0.72f + 0.4f * fbm (d.x * 26 / s.disc * 0.05f, d.y * 26 / s.disc * 0.05f, 4) : 1.0f) * (1 - 0.8f * cover));
        }
        const V lit = s.horizon * 0.55f + s.top * 0.5f + s.sunLight * (0.05f + 0.35f * std::pow (to, 5.0f));
        c = mix (c, lit * (0.55f + 0.6f * fbm (d.x * 9 / (up + 0.2f), d.z * 9 / (up + 0.2f), 2)), 0.88f * cover);
        if (s.bolt > 0)
        {
            const float y = d.y; float x = d.x / std::max (0.05f, -d.z) - 0.28f;
            const float bend = 0.11f * (noise (y * 17, 1) - 0.5f) + 0.05f * (noise (y * 60, 2) - 0.5f) + 0.02f * (noise (y * 160, 5) - 0.5f);
            const float side = std::abs (x - bend) , fork = std::abs (x - bend - 0.45f * (0.19f - y) * soft (0.19f, 0.17f, y) - 0.04f * (noise (y * 70, 9) - 0.5f));
            if (y > 0) c = c + V { 0.75f, 0.85f, 1.3f } * (s.bolt * soft (0.42f, 0.30f, y) * (5.0f * std::exp (-side * side * 900000) + 0.35f * std::exp (-side * 26) + (y < 0.19f ? 2.2f * std::exp (-fork * fork * 1800000) : 0.0f)));
        }
        return c;
    }
    /** Mist between here and there: how much gets through, and what it adds. */
    V throughMist (V c, V o, V d, float t, float jitter) const
    {
        const V sun = unit (s.sun); const float to = std::max (0.0f, dot (d, sun));
        const V air = s.haze * 0.62f + s.sunLight * (0.045f * std::pow (to, 4.0f) + 0.12f * std::pow (to, 24.0f));
        c = mix (air, c, std::exp (-std::pow (t * s.fog, 1.15f)));
        if (s.lowFog > 0)
        {
            constexpr int kSteps = 22; float clear = 1; V add; const float far = std::min (t, 420.0f);
            for (int i = 0; i < kSteps; ++i)
            {
                const float a = far * std::pow ((float) i / kSteps, 2.0f), b = far * std::pow ((float) (i + 1) / kSteps, 2.0f); const V p = o + d * (a + (b - a) * jitter);
                const float thick = s.lowFog * std::exp (-std::max (0.0f, p.y - std::max (s.water, s.ground (p.x, p.z) * 0.6f)) / s.lowFogTop) * std::pow (fbm (p.x * 0.028f, p.y * 0.12f, p.z * 0.045f) * 1.75f, 3.0f);
                const float keep = std::exp (-thick * (b - a));
                V here = air * 1.12f;
                for (auto& [where, power] : s.lamps) { const V q = where - p; here = here + power * (0.05f / (1 + dot (q, q))); }
                add = add + here * (clear * (1 - keep)); clear *= keep;
            }
            c = c * clear + add;
        }
        for (auto& [where, power] : s.lamps)   // the glow round a fire
        {
            const float along = std::clamp (dot (where - o, d), 0.0f, t); const V q = o + d * along - where;
            c = c + power * (0.0035f / (0.25f + dot (q, q)));
        }
        return c;
    }
    V surface (V o, V d, float t, int what) const
    {
        const V p = o + d * t, sun = unit (s.sun); const float e = std::max (0.004f, 0.0011f * t); int w = 0;
        const float h = distance (p, w);
        const V n = unit ({ distance (p + V { e, 0, 0 }, w) - h, distance (p + V { 0, e, 0 }, w) - h, distance (p + V { 0, 0, e }, w) - h });
        if (what == 6) return s.glow * (0.6f + 0.8f * noise (p.x * 9, p.y * 9, p.z * 9));
        V c; float shine = 0;
        const float grain = fbm (p.x * 1.7f, p.y * 1.7f, p.z * 1.7f);
        if (what == 0)
        {
            const float steep = soft (0.62f, 0.86f, n.y + 0.14f * (grain - 0.5f));
            const float tuft = fbm (p.x * 7, p.z * 7, 3) , patch = fbm (p.x * 0.09f, p.z * 0.09f, 6);
            c = mix (s.rock * (0.45f + 1.1f * grain), mix (s.grass, s.grass * V { 1.9f, 1.25f, 0.8f }, soft (0.35f, 0.7f, patch)) * (0.35f + 1.3f * tuft), steep);
            if (s.snow > 0) c = mix (c, V { 0.72f, 0.78f, 0.88f }, soft (0.95f - 0.6f * s.snow, 1.08f - 0.6f * s.snow, n.y + 0.30f * (grain - 0.5f)));
            if (s.water > -900) { const float wet = 1 - soft (0.0f, 0.9f, p.y - s.water); c = c * (1 - 0.55f * wet); shine = 0.25f * wet; }
        }
        else if (what == 1) { c = s.rock * (0.55f + 1.1f * grain) + V { 0.03f, 0.045f, 0.015f } * soft (0.5f, 0.7f, fbm (p.x * 3, p.y * 3, p.z * 3 + 8)); if (s.snow > 0) c = mix (c, V { 0.72f, 0.78f, 0.88f }, soft (0.55f, 0.8f, n.y)); }
        else if (what == 2) c = V { 0.055f, 0.042f, 0.032f } * (0.5f + grain);
        else if (what == 3) { c = V { 0.022f, 0.040f, 0.020f } * (0.5f + 1.3f * fbm (p.x * 6, p.y * 6, p.z * 6)); if (s.snow > 0) c = mix (c, V { 0.6f, 0.66f, 0.75f }, 0.75f * soft (0.2f, 0.7f, n.y + 0.4f * (grain - 0.5f))); }
        else if (what == 4) c = V { 0.10f, 0.066f, 0.04f } * (0.5f + 1.0f * noise (p.x * 0.7f, p.y * 9, p.z * 0.7f));
        else                c = V { 0.075f, 0.062f, 0.045f } * (0.4f + 1.2f * noise (p.x * 2, p.y * 18, p.z * 14));

        const float day = std::max (0.0f, dot (n, sun)); const float open = std::clamp (0.35f + 0.65f * distance (p + n * 1.2f, w) / 0.66f, 0.2f, 1.0f);
        const V around = mix (s.haze * 0.55f, s.top * 0.7f + s.horizon * 0.3f, 0.5f + 0.5f * n.y) * open;
        V light = around + (day > 0 ? s.sunLight * (day * shade (p + n * (0.02f + 0.001f * t), sun)) : V {});
        light = light + s.sunLight * (0.10f * std::pow (1 - std::max (0.0f, -dot (n, d)), 3.0f) * std::pow (std::max (0.0f, dot (d, sun)), 3.0f));   // edges against the light
        for (auto& [where, power] : s.lamps) { const V q = where - p; const float r2 = dot (q, q); const V to = q * (1 / std::sqrt (r2)); if (const float a = dot (n, to); a > 0 && r2 < 2500) light = light + power * (a / (0.4f + r2) * (r2 < 900 ? shadeTo (p + n * 0.05f, to, std::sqrt (r2) - 0.6f) : 1.0f)); }
        c = c * light;
        if (shine > 0) c = c + sky (d - n * (2 * dot (d, n))) * (shine * 0.3f);
        return c;
    }
    float shadeTo (V o, V d, float far) const   { float t = 0.1f; int w = 0; for (int i = 0; i < 40 && t < far; ++i) { const float h = distance (o + d * t, w); if (w != 6 && h < 0.004f) return 0; t += std::max (h, 0.03f); } return 1; }

    V trace (V o, V d, Rng& r, bool again = false) const
    {
        int what = 0; float t = walk (o, d, again ? 0.05f : 0.4f, 1500, what);
        const float lake = s.water > -900 && d.y < -1e-4f ? (s.water - o.y) / d.y : -1;
        if (! again && lake > 0 && (t < 0 || lake < t))
        {
            const V p = o + d * lake; const float near = 1 / (1 + 0.012f * lake), e = 0.02f + 0.0012f * lake;
            auto wave = [&] (float x, float z) { return rough * (0.16f * fbm (x * 0.55f, z * 1.1f, 2) + 0.035f * fbm (x * 3.1f, z * 5.2f, 6)); };
            const V n = unit ({ -(wave (p.x + e, p.z) - wave (p.x, p.z)) / e * near, 1, -(wave (p.x, p.z + e) - wave (p.x, p.z)) / e * near });
            V m = d - n * (2 * dot (d, n)); m.y = std::abs (m.y) + 0.002f; m = unit (m);
            const float glance = 0.03f + 0.97f * std::pow (1 - std::max (0.0f, -dot (d, n)), 5.0f);
            const float deep = 1 - std::exp (-0.5f * std::max (0.0f, s.water - s.ground (p.x, p.z)));
            V c = mix (s.rock * 0.25f, V { 0.010f, 0.022f, 0.028f } + s.haze * 0.035f, deep) * (1 - glance) + trace (p + V { 0, 0.03f, 0 }, m, r, true) * glance;
            if (rough > 1) { const float foam = soft (0.62f, 0.78f, fbm (p.x * 0.35f, p.z * 0.9f, 4) + 0.35f * (1 - deep)) * soft (0.45f, 0.65f, fbm (p.x * 2.4f, p.z * 3.6f, 12)); c = mix (c, s.haze * 0.9f + s.sunLight * 0.08f, 0.7f * foam); }
            return throughMist (c, o, d, lake, r.next());
        }
        if (t < 0) return throughMist (sky (d), o, d, std::min (420.0f, 7 / std::max (0.012f, d.y)), r.next());
        return throughMist (surface (o, d, t, what), o, d, t, r.next());
    }
    float rough = 1;

    void render (int width, int height_, int samples)
    {
        w = width; h = height_; rgb.assign ((size_t) (w * h), {}); alpha.assign ((size_t) (w * h), 1.0f);
        const V f = unit (s.look - s.eye), right = unit (cross (f, { 0, 1, 0 })), up = cross (right, f);
        std::atomic<int> row { 0 }; std::vector<std::thread> threads;
        for (int k = 0; k < std::max (1, (int) std::thread::hardware_concurrency() - 2); ++k)
            threads.emplace_back ([&]
            {
                for (int y; (y = row++) < h;) for (int x = 0; x < w; ++x)
                {
                    Rng r ((uint64_t) (y * w + x + 1)); V sum;
                    for (int i = 0; i < samples; ++i)
                    {
                        const float u = (2 * ((float) x + r.next()) / (float) w - 1) * s.view, v = (1 - 2 * ((float) y + r.next()) / (float) h) * s.view * (float) h / (float) w;
                        const V c = trace (s.eye, unit (f + right * u + up * v), r); sum = sum + V { std::min (c.x, 12.0f), std::min (c.y, 12.0f), std::min (c.z, 12.0f) };
                    }
                    rgb[(size_t) (y * w + x)] = sum * (1.0f / (float) samples);
                }
            });
        for (auto& t : threads) t.join();
    }
};

inline float hills (float x, float z, float size, float high, float from)
{   // low near the viewer, mountains behind
    const float back = soft (from, from + 260, -z);
    return high * back * ridge (x / size + 3.1f, z / size + 7.7f, 7) + 1.6f * fbm (x * 0.05f, z * 0.05f) + 0.22f * fbm (x * 0.6f, z * 0.6f, 5);
}
/** Trees on a grid, each moved a little: distance to the nearest. */
inline float woods (V p, float cell, float chance, float tall, const std::function<float (float, float)>& ground, const std::function<bool (float, float)>& where, int& what, float from = 0.05f, float highest = 40)
{
    if (p.y > highest) return p.y - highest + 1;
    float best = 1e9f; const int cx = (int) std::floor (p.x / cell), cz = (int) std::floor (p.z / cell);
    for (int i = -1; i <= 1; ++i) for (int k = -1; k <= 1; ++k)
    {
        const int a = cx + i, b = cz + k; if (hash (a, b, 21) > chance) continue;
        const float x = ((float) a + 0.2f + 0.6f * hash (a, b, 22)) * cell, z = ((float) b + 0.2f + 0.6f * hash (a, b, 23)) * cell;
        if (! where (x, z)) continue;
        const float size = tall * (0.6f + 0.6f * hash (a, b, 24)); const V q { p.x - x, p.y - ground (x, z), p.z - z };
        const float far = std::sqrt (q.x * q.x + q.z * q.z);
        if (far > size * 0.4f + 1.0f || q.y > size + 1) { best = std::min (best, std::max (far - size * 0.3f, q.y - size)); if (best > 0) what = what == 0 ? 3 : what; continue; }
        const float leaf = fir (q * (1 / size), hash (a, b, 25), from) * size, trunk = (far - 0.016f * size * std::max (0.0f, 1 - q.y / (size * 0.97f))) * 0.9f;
        if (leaf < best) { best = leaf; what = 3; } if (trunk < best) { best = trunk; what = 2; }
    }
    return std::min (best, cell * 0.8f);
}

inline std::vector<std::pair<Land, float>> lands()   // with the roughness of the water
{
    std::vector<std::pair<Land, float>> all;
    {   // The sun comes over the pass, mist in the glen, a loch below.
        Land l; l.name = "highland-dawn"; l.eye = { 0, 13, 20 }; l.look = { 6, 13, -100 };
        l.sun = { 0.16f, 0.13f, -1 }; l.sunLight = { 4.2f, 2.3f, 1.0f }; l.top = { 0.10f, 0.19f, 0.36f }; l.horizon = { 0.95f, 0.58f, 0.36f }; l.haze = { 0.50f, 0.42f, 0.46f };
        l.fog = 0.0013f; l.lowFog = 0.013f; l.lowFogTop = 4; l.disc = 0.022f; l.discLight = { 9, 6, 3 }; l.cloud = 0.55f; l.water = 1.0f; l.grass = { 0.12f, 0.11f, 0.035f };
        l.ground = [] (float x, float z) { return hills (x, z, 150, 118, 40) + 0.0011f * x * x * soft (150, 0, -z) - 2.2f + 9.5f * soft (0, -22, x + 0.2f * z) * soft (-60, 10, z); };
        l.things = [g = l.ground] (V p, int& w) { return woods (p, 7.5f, 0.75f, 10, g, [&g] (float x, float z) { return g (x, z) > 2.2f && g (x, z) < 26 && z > -210 && z < -30 && noise (x * 0.03f, z * 0.03f, 9) > 0.42f; }, w, 0.05f, 42); };
        all.push_back ({ l, 0.35f });
    }
    {   // Black cliffs, a heavy sea, a break in the clouds.
        Land l; l.name = "sea-cliffs"; l.eye = { -6, 9, 20 }; l.look = { 8, 9.5f, -80 };
        l.sun = { -0.30f, 0.20f, -1 }; l.sunLight = { 1.9f, 1.75f, 1.45f }; l.top = { 0.10f, 0.16f, 0.22f }; l.horizon = { 0.62f, 0.66f, 0.64f }; l.haze = { 0.42f, 0.48f, 0.50f };
        l.fog = 0.0019f; l.lowFog = 0.012f; l.lowFogTop = 3; l.cloud = 0.80f; l.careful = 0.13f; l.water = 0; l.grass = { 0.085f, 0.115f, 0.035f }; l.rock = { 0.085f, 0.085f, 0.088f };
        l.ground = [] (float x, float z)
        {
            const float coast = x - 26 - 30 * noise (z * 0.018f, 2) - 11 * noise (z * 0.07f, 5) - 0.10f * z * -0.6f, wall = soft (-3, 5, coast + 3.5f * fbm (x * 0.2f, z * 0.2f));
            const float stack = 25 * soft (6.5f, 3.0f, std::hypot (x + 14, (z + 96) * 0.8f) + 2.4f * fbm (x * 0.3f, z * 0.3f)) + 15 * soft (4.5f, 2.0f, std::hypot (x + 27, z + 118) + 2 * fbm (x * 0.4f, z * 0.4f));
            return -4 + wall * (27 + 9 * noise (z * 0.02f, 8) + 0.05f * coast + 2.5f * ridge (x * 0.09f, z * 0.09f, 5)) + stack + 1.6f * ridge (x * 0.12f, z * 0.12f, 4) + 4.5f * soft (14, 0, std::hypot (x - 9, z + 14)) * ridge (x * 0.16f, z * 0.16f, 4);
        };
        all.push_back ({ l, 2.6f });
    }
    {   // Shafts of green light between old firs.
        Land l; l.name = "old-forest"; l.eye = { 0, 2.6f, 14 }; l.look = { 0.6f, 5.2f, -30 }; l.view = 0.66f;
        l.sun = { -0.22f, 0.42f, -1 }; l.sunLight = { 2.3f, 2.5f, 1.3f }; l.top = { 0.22f, 0.32f, 0.28f }; l.horizon = { 0.55f, 0.68f, 0.50f }; l.haze = { 0.25f, 0.36f, 0.27f };
        l.fog = 0.0125f; l.lowFog = 0.030f; l.lowFogTop = 1.6f; l.cloud = 0.4f; l.grass = { 0.05f, 0.095f, 0.020f }; l.water = -0.15f;
        l.ground = [] (float x, float z) { const float brook = std::abs (x + 0.8f - 3.2f * std::sin (z * 0.085f)); return -0.75f + 1.3f * soft (0.6f, 4.0f, brook) + 1.1f * fbm (x * 0.12f, z * 0.12f) + 0.55f * ridge (x * 0.35f, z * 0.35f, 4) + 0.012f * x * x * 0.8f; };
        l.things = [g = l.ground] (V p, int& w)
        {
            float best = woods (p, 4.6f, 0.80f, 24, g, [] (float x, float z) { return z < -9 && std::abs (x + 0.8f - 3.2f * std::sin (z * 0.085f)) > 3.4f; }, w, 0.24f, 34);
            int k = 0; for (V q : { V { -7.4f, 0, 3.0f }, { 8.2f, 0, 1.0f }, { -11.5f, 0, -5 }, { 5.6f, 0, -7 }, { 12.8f, 0, -9 } })   // bare trunks close by
            {
                ++k; const float lean = 0.05f * std::sin ((float) k * 5), a = std::atan2 (p.z - q.z, p.x - q.x), r = std::hypot (p.x - q.x - lean * p.y, p.z - q.z);
                const float d = (r - 0.50f - 0.55f * std::exp (-(p.y - g (q.x, q.z)) * 1.3f) * (0.7f + 0.5f * std::sin (a * 5 + (float) k)) - 0.05f * std::sin (a * 13 + p.y * 0.6f) - 0.05f * noise (a * 6, p.y * 2.5f, (float) k)) * 0.6f;
                if (d < best) { best = d; w = 2; }
            }
            return best;
        };
        all.push_back ({ l, 0.25f });
    }
    auto ring = [] (const std::function<float (float, float)>& g, V centre, float radius, int count, float tall)
    {
        return [=] (V p, int& w)
        {
            float best = std::max (0.5f, std::hypot (p.x - centre.x, p.z - centre.z) - radius - 3); if (best > 0.51f) { w = 1; return best; } best = 1e9f;
            for (int i = 0; i < count; ++i)
            {
                const float a = (float) i / (float) count * 6.2832f + 0.25f, size = tall * (0.7f + 0.5f * hash (i, 5)); const float x = centre.x + radius * std::sin (a), z = centre.z + radius * std::cos (a);
                V q = turned ({ p.x - x, p.y - g (x, z), p.z - z }, a + 0.5f * (hash (i, 6) - 0.5f)); q.x -= 0.12f * (hash (i, 7) - 0.5f) * q.y;
                const float narrow = 1 - 0.30f * soft (0, size, q.y);
                best = std::min (best, (boxAt (q, { (0.62f + 0.3f * hash (i, 8)) * narrow, size, 0.34f * narrow }, 0.16f) - 0.20f * (fbm (q.x * 1.6f + (float) i, q.y * 1.1f, q.z * 1.6f) - 0.4f)) * 0.7f);
            }
            w = 1; return best;
        };
    };
    {   // A ring of stones at dusk, a fire inside it, a great moon.
        Land l; l.name = "stone-circle"; l.eye = { 0, 3.1f, 17 }; l.look = { 0, 4.3f, -20 };
        l.sun = { 0.20f, 0.20f, -1 }; l.sunLight = { 0.62f, 0.72f, 1.0f }; l.top = { 0.018f, 0.032f, 0.085f }; l.horizon = { 0.24f, 0.21f, 0.34f }; l.haze = { 0.11f, 0.12f, 0.20f };
        l.fog = 0.0030f; l.lowFog = 0.030f; l.lowFogTop = 0.8f; l.cloud = 0.45f; l.stars = 1; l.disc = 0.075f; l.discLight = { 0.62f, 0.60f, 0.54f }; l.grass = { 0.07f, 0.085f, 0.04f }; l.exposure = 1.45f;
        l.ground = [] (float x, float z) { return 0.6f * fbm (x * 0.1f, z * 0.1f) + 0.10f * fbm (x * 1.3f, z * 1.3f) + 62 * soft (60, 330, -z) * ridge (x / 170 + 1.4f, z / 170, 6); };
        l.lamps = { { { 0, 1.15f, -3 }, { 16, 6.2f, 1.5f } } };
        l.things = [r = ring (l.ground, { 0, 0, -3 }, 8.4f, 11, 2.7f), g = l.ground] (V p, int& w)
        {
            float d = r (p, w); const V q = p - V { 0, g (0, -3), -3 };
            const float flame = (std::hypot (q.x + 0.12f * std::sin (q.y * 5), q.z) - 0.42f * std::max (0.0f, 1 - q.y / 1.7f) * (0.75f + 0.5f * noise (q.x * 5, q.y * 3, q.z * 5))) * 0.5f;
            if (const float f = std::max (flame, q.y - 1.7f); f < d) { d = f; w = 6; }
            return d;
        };
        all.push_back ({ l, 1 });
    }
    {   // A frozen shore under the northern lights.
        Land l; l.name = "winter-loch"; l.eye = { 0, 4.5f, 20 }; l.look = { 0, 13, -60 }; l.view = 0.72f;
        l.sun = { -0.5f, 0.5f, -0.4f }; l.sunLight = { 0.24f, 0.36f, 0.42f }; l.top = { 0.010f, 0.022f, 0.060f }; l.horizon = { 0.06f, 0.15f, 0.19f }; l.haze = { 0.05f, 0.11f, 0.14f };
        l.fog = 0.0012f; l.lowFog = 0.006f; l.lowFogTop = 2; l.cloud = 0.05f; l.stars = 1.3f; l.aurora = 1.0f; l.water = 0.2f; l.snow = 1; l.exposure = 1.7f;
        l.ground = [] (float x, float z) { return hills (x, z, 130, 84, 95) - 2.4f + 3.6f * soft (4, 26, z + 0.10f * std::abs (x)) + 3.4f * soft (22, 60, std::abs (x + 4) - 0.10f * z * -1.0f) + 5 * soft (-75, -115, z); };
        l.things = [g = l.ground] (V p, int& w) { return woods (p, 7, 0.6f, 9, g, [&g] (float x, float z) { const float h = g (x, z); return h > 1.2f && h < 20 && z < -4 && z > -200 && noise (x * 0.04f, z * 0.04f, 3) > 0.40f; }, w, 0.05f, 36); };
        all.push_back ({ l, 0.12f });
    }
    {   // A long hall on its hill, light in the door.
        Land l; l.name = "great-hall"; l.eye = { -8, 3.4f, 27 }; l.look = { 2.0f, 6.0f, -10 }; l.view = 0.62f;
        l.sun = { -0.8f, 0.10f, -1 }; l.sunLight = { 1.7f, 0.75f, 0.42f }; l.top = { 0.035f, 0.055f, 0.13f }; l.horizon = { 0.58f, 0.28f, 0.22f }; l.haze = { 0.25f, 0.16f, 0.17f };
        l.fog = 0.0022f; l.lowFog = 0.014f; l.lowFogTop = 1.4f; l.cloud = 0.7f; l.stars = 0.4f; l.grass = { 0.085f, 0.085f, 0.035f }; l.exposure = 1.35f; l.glow = { 7, 3.0f, 0.8f };
        l.ground = [] (float x, float z) { return 1.6f * soft (22, 6, std::hypot (x - 5, z + 8)) + 0.7f * fbm (x * 0.09f, z * 0.09f) + 0.12f * fbm (x * 1.3f, z * 1.3f) * soft (1.0f, 2.6f, std::abs (x - 1.2f + 0.27f * (z - 8))) + 95 * soft (70, 340, -z) * ridge (x / 160 + 4.2f, z / 160 + 1, 6); };
        l.lamps = { { { 2.2f, 3.6f, 1.4f }, { 20, 8.5f, 2.4f } }, { { -3.4f, 3.0f, 6.5f }, { 7, 2.7f, 0.7f } }, { { 6.6f, 3.1f, 6.5f }, { 7, 2.7f, 0.7f } } };
        l.things = [g = l.ground] (V p, int& w)
        {
            const float base = 1.9f; V q = turned (p - V { 5.6f, base, -8 }, -0.38f); float best = 1e9f;
            const float away = boxAt (q - V { 0, 5, 0 }, { 6.5f, 8, 13 }, 0.1f); 
            if (away < 1.5f)
            {
                const float ax = std::abs (q.x), sag = 0.35f * (q.z / 11) * (q.z / 11);
                const float walls = boxAt (q - V { 0, 1.1f, 0 }, { 3.9f, 2.5f, 9.6f }, 0.05f) - 0.03f * std::abs (std::sin (q.x * 5.5f)) * (std::abs (q.z) > 9.4f ? 1.0f : 0.0f);
                const float gable = std::max (std::max ((ax * 0.80f + (q.y - 8.0f - sag) * 0.60f), std::abs (q.z) - 9.6f), 3.0f - q.y);
                float in = std::min (walls, gable); w = 4;
                const float roof = std::max (std::max (std::abs ((ax * 0.80f + (q.y - 8.35f - sag) * 0.60f)) - 0.17f - 0.03f * noise (q.z * 3, q.y * 6), std::abs (q.z) - 10.7f), 2.1f - q.y); 
                if (roof < in) { in = roof; w = 5; }
                for (float end : { -10.7f, 10.7f }) { const float beam = std::max (std::max (std::abs (ax * 0.80f - std::abs (q.y - 8.5f - sag) * (q.y > 8.5f + sag ? 1.0f : -1.0f) * -0.60f) - 0.16f, std::abs (q.z - end) - 0.12f), std::max (2.4f - q.y, q.y - 10.6f)); if (beam < in) { in = beam; w = 4; } }
                const V door = q - V { 0, 1.35f, 9.65f }; if (const float d = boxAt (door, { 1.05f, 1.6f, 0.10f }, 0.02f); d < in) { in = d; w = 6; }
                if (const float d = boxAt (V { ax, q.y, q.z } - V { 1.25f, 1.4f, 9.75f }, { 0.2f, 1.85f, 0.25f }, 0.04f); d < in) { in = d; w = 4; }
                if (const float d = boxAt (q - V { 0, 3.15f, 9.75f }, { 1.6f, 0.2f, 0.28f }, 0.04f); d < in) { in = d; w = 4; }
                for (float z : { -6.0f, -2.0f, 2.0f, 6.0f }) if (const float d = boxAt (V { ax, q.y, q.z } - V { 3.92f, 1.9f, z }, { 0.08f, 0.42f, 0.32f }, 0.02f); d < in) { in = d; w = 6; }
                best = in * 0.85f;
            }
            else { best = away; w = 4; }
            for (V t : { V { -3.4f, 0, 6.5f }, { 6.6f, 0, 6.5f } })
            {
                const V r = p - V { t.x, g (t.x, t.z), t.z }; const float post = std::max (std::hypot (r.x, r.z) - 0.07f, r.y - 2.0f), fire = std::max (std::hypot (r.x + 0.05f * std::sin (r.y * 9), r.z) - 0.19f * std::max (0.0f, 1 - (r.y - 2.0f) / 0.95f) * (0.6f + 0.8f * noise (r.x * 9, r.y * 6, r.z * 9)), std::max (1.95f - r.y, r.y - 2.95f));
                if (post < best) { best = post; w = 2; } if (fire * 0.6f < best) { best = fire * 0.6f; w = 6; }
            }
            return best;
        };
        all.push_back ({ l, 1 });
    }
    {   // Lightning over bare peaks.
        Land l; l.name = "storm-ridge"; l.eye = { 0, 34, 20 }; l.look = { 4, 37, -100 };
        l.sun = { 0.28f, 0.24f, -1 }; l.sunLight = { 0.42f, 0.50f, 0.72f }; l.top = { 0.022f, 0.028f, 0.040f }; l.horizon = { 0.085f, 0.10f, 0.13f }; l.haze = { 0.085f, 0.10f, 0.125f };
        l.fog = 0.0020f; l.lowFog = 0.011f; l.lowFogTop = 11; l.cloud = 1.0f; l.bolt = 1; l.grass = { 0.04f, 0.05f, 0.025f }; l.rock = { 0.10f, 0.10f, 0.11f }; l.exposure = 1.7f;
        l.ground = [] (float x, float z) { return 24 * ridge (x / 60 + 2, z / 60 + 5, 8) * soft (60, -20, z) + 105 * soft (70, 300, -z) * ridge (x / 140 + 6.3f, z / 140 + 2.2f, 8) + 8 - 10 * soft (10, 90, -z) * soft (40, 0, std::abs (x - 6)); };
        all.push_back ({ l, 1 });
    }
    {   // Islands of stone in a violet mist, two lights in the sky.
        Land l; l.name = "otherworld"; l.eye = { 0, 7.0f, 20 }; l.look = { 0, 11, -60 };
        l.sun = { 0.05f, 0.23f, -1 }; l.sunLight = { 1.15f, 0.85f, 1.7f }; l.top = { 0.035f, 0.020f, 0.115f }; l.horizon = { 0.30f, 0.24f, 0.55f }; l.haze = { 0.20f, 0.17f, 0.40f };
        l.fog = 0.0030f; l.lowFog = 0.022f; l.lowFogTop = 2.6f; l.cloud = 0.30f; l.careful = 0.15f; l.stars = 1.2f; l.aurora = 0.45f; l.disc = 0.115f; l.discLight = { 0.36f, 0.33f, 0.52f }; l.water = 0; l.grass = { 0.05f, 0.075f, 0.075f }; l.rock = { 0.10f, 0.09f, 0.13f }; l.exposure = 1.45f; l.glow = { 0.8f, 3.0f, 4.0f };
        l.ground = [] (float x, float z)
        {
            float h = -5 + 0.8f * fbm (x * 0.2f, z * 0.2f);
            const float isles[7][4] = { { 0, -34, 15, 7 }, { -46, -66, 11, 34 }, { 43, -76, 12, 42 }, { -23, -120, 10, 52 }, { 27, -142, 11, 66 }, { -86, -132, 20, 58 }, { 82, -150, 17, 50 } };
            for (auto& i : isles) { const float d = std::hypot (x - i[0], z - i[1]) + 7 * (fbm (x * 0.09f, z * 0.09f, i[2]) - 0.45f); h = std::max (h, -5 + i[3] * std::pow (soft (i[2] * 1.35f, i[2] * 0.12f, d), i[3] > 20 ? 1.7f : 0.8f) + 3 * ridge (x * 0.11f, z * 0.11f, 5) * soft (i[2] * 1.4f, i[2] * 0.7f, d)); }
            return h;
        };
        l.lamps = { { { 0, 6.6f, -34 }, { 14, 34, 44 } } };
        l.things = [r = ring (l.ground, { 0, 0, -34 }, 5.6f, 7, 2.5f), g = l.ground] (V p, int& w)
        {
            float d = r (p, w); const float y = g (0, -34); const V q = p - V { 0, y + 2.2f, -34 };
            if (const float a = len ({ q.x, q.y * 0.42f, q.z }) - 0.42f; a * 0.6f < d) { d = a * 0.6f; w = 6; }
            return d;
        };
        all.push_back ({ l, 0.3f });
    }

    // The spaces of the Ambient Reverb.
    {   // Fir tops over a sea of mist, a pale moon.
        Land l; l.name = "air-mist"; l.eye = { 0, 25, 20 }; l.look = { 0, 25.5f, -100 };
        l.sun = { -0.22f, 0.20f, -1 }; l.sunLight = { 0.95f, 1.10f, 1.45f }; l.top = { 0.045f, 0.075f, 0.16f }; l.horizon = { 0.32f, 0.40f, 0.56f }; l.haze = { 0.30f, 0.37f, 0.52f };
        l.fog = 0.0022f; l.lowFog = 0.085f; l.lowFogTop = 6.5f; l.cloud = 0.35f; l.stars = 0.6f; l.disc = 0.045f; l.discLight = { 1.3f, 1.3f, 1.25f }; l.exposure = 1.2f;
        l.ground = [] (float x, float z) { return hills (x, z, 120, 88, 70) + 13 * ridge (x / 70 + 1.2f, z / 55 + 3, 5) - 3; };
        l.things = [g = l.ground] (V p, int& w) { return woods (p, 6.5f, 0.75f, 15, g, [&g] (float x, float z) { return z < -14 && z > -260 && noise (x * 0.03f, z * 0.03f, 4) > 0.36f; }, w, 0.05f, 60); };
        all.push_back ({ l, 1 });
    }
    {   // A flooded nave without end, light at the far side.
        Land l; l.name = "air-nave"; l.eye = { 0, 3.4f, 20 }; l.look = { 0, 6.3f, -40 }; l.view = 0.80f;
        l.sun = { 0.0f, 0.075f, -1 }; l.sunLight = { 5.5f, 3.9f, 2.3f }; l.top = { 0.05f, 0.065f, 0.11f }; l.horizon = { 1.5f, 1.05f, 0.62f }; l.haze = { 0.13f, 0.125f, 0.16f };
        l.fog = 0.0052f; l.lowFog = 0.014f; l.lowFogTop = 2.5f; l.cloud = 0; l.water = 0; l.rock = { 0.23f, 0.21f, 0.20f }; l.exposure = 1.35f;
        for (int k = 0; k < 6; ++k) for (float side : { -1.0f, 1.0f }) l.lamps.push_back ({ { side * 4.6f, 4.6f, 9.0f - 18.0f * (float) k }, { 7.5f, 3.6f, 1.3f } });   // a flame at every other column
        l.ground = [] (float, float) { return -1.0f; };
        l.things = [] (V p, int& w)
        {
            w = 1; if (p.z < -150) return 200.0f;
            const float half = 6, deep = 4.5f;   // half the width of the nave, half the way between columns
            const float ax = std::abs (p.x), bay = std::abs (ax - 2 * half * std::round (ax / (2 * half))), cz = p.z - 2 * deep * std::floor (p.z / (2 * deep)) - deep;
            const float qx = half - bay, qz = deep - std::abs (cz);            // from the nearest column
            const float r = std::hypot (qx, qz), a = std::atan2 (qz, qx);
            float d = r - (0.62f + 0.10f * std::abs (std::cos (4 * a)) + 0.55f * std::exp (-std::max (0.0f, p.y) * 2.2f) + 0.9f * soft (8.6f, 11.0f, p.y) * soft (8.6f, 11.0f, p.y));
            const float across = 9.8f + 6.6f * std::sqrt (std::max (0.0f, 1 - std::pow (bay / half, 1.8f))), along = 9.8f + 5.2f * std::sqrt (std::max (0.0f, 1 - std::pow (std::abs (cz) / deep, 1.8f)));
            const float rib = 0.28f * std::max (std::exp (-std::pow ((across - along) * 1.6f, 2.0f)), std::exp (-std::pow (qz * 2.6f, 2.0f)));
            d = std::min (d, (std::max (across, along) - rib - p.y) * 0.42f);
            return std::min (d, 17.6f - ax) - 0.03f * (fbm (p.x * 2, p.y * 2, p.z * 2) - 0.5f);
        };
        all.push_back ({ l, 0.10f });
    }
    {   // A lake under the rock, lit by what grows in it.
        Land l; l.name = "air-cavern"; l.eye = { 0, 3.6f, 18 }; l.look = { 0, 5.4f, -40 }; l.view = 0.78f;
        l.sun = { 0.1f, 0.9f, -0.4f }; l.sunLight = { 0, 0, 0 }; l.top = { 0.004f, 0.010f, 0.016f }; l.horizon = { 0.02f, 0.06f, 0.08f }; l.haze = { 0.022f, 0.070f, 0.095f };
        l.fog = 0.0080f; l.lowFog = 0.020f; l.lowFogTop = 1.6f; l.cloud = 0; l.water = 0; l.careful = 0.35f; l.rock = { 0.17f, 0.18f, 0.20f }; l.grass = { 0.12f, 0.13f, 0.14f }; l.exposure = 1.9f; l.glow = { 0.9f, 5.0f, 6.0f };
        l.ground = [] (float x, float z) { const float shore = std::abs (x + 6 * std::sin (z * 0.05f)) - 9 + 6 * (fbm (x * 0.12f, z * 0.12f) - 0.5f); return -2 + 15 * soft (0, 17, shore) + 2.6f * soft (-2, 5, shore) * ridge (x * 0.13f, z * 0.13f, 6); };
        const std::vector<V> stands { { -9.5f, 1.4f, -6 }, { 9.8f, 1.6f, -16 }, { -8.0f, 1.2f, -34 }, { 11.5f, 1.8f, 3 }, { 4.5f, 0.6f, -52 } };
        for (auto& s : stands) l.lamps.push_back ({ s + V { 0, 1.3f, 0 }, { 3.0f, 17, 21 } });
        l.lamps.push_back ({ { -2, 9, -66 }, { 60, 34, 16 } });
        l.things = [stands] (V p, int& w)
        {
            w = 1; const float roof = 15.5f - 0.020f * p.x * p.x + 4.5f * (fbm (p.x * 0.09f, p.z * 0.09f, 3) - 0.5f) + 2.2f * (ridge (p.x * 0.10f, p.z * 0.10f, 5) - 0.5f);
            float d = (roof - p.y) * 0.45f;
            const float cell = 3.4f; const int cx = (int) std::floor (p.x / cell), cz = (int) std::floor (p.z / cell);
            if (p.y > 3) for (int i = -1; i <= 1; ++i) for (int k = -1; k <= 1; ++k)   // what hangs from it
            {
                const int a = cx + i, b = cz + k; if (hash (a, b, 31) > 0.62f) continue;
                const float x = ((float) a + 0.15f + 0.7f * hash (a, b, 32)) * cell, z = ((float) b + 0.15f + 0.7f * hash (a, b, 33)) * cell, lengthOf = 2.0f + 8.5f * std::pow (hash (a, b, 34), 2.5f), top = 15.8f - 0.020f * x * x;
                const float down = (top - p.y) / lengthOf;
                d = std::min (d, (std::hypot (p.x - x, p.z - z, std::max (0.0f, top - lengthOf - p.y)) - (0.10f + 0.13f * lengthOf) * std::max (0.0f, 1 - down) * (0.85f + 0.3f * noise (p.y * 1.7f, (float) a))) * 0.6f + std::max (0.0f, p.y - top) * 0.2f);
            }
            d = std::min (d, cell * 0.5f);
            for (size_t s = 0; s < stands.size(); ++s) for (int k = 0; k < 6; ++k)   // crystals
            {
                const float a = (float) k * 1.05f + (float) s, lean = 0.32f + 0.25f * hash (k, (int) s, 3), tall = 0.9f + 1.5f * hash (k, (int) s, 4);
                V q = turned (p - stands[s] + V { 0, 0.7f, 0 }, a); q = { q.x * std::cos (lean) - q.y * std::sin (lean), q.x * std::sin (lean) + q.y * std::cos (lean), q.z };
                const float c = std::max (std::max (std::abs (q.x) * 0.87f + std::abs (q.z) * 0.5f, std::abs (q.z)) - 0.17f * soft (tall + 0.02f, tall - 0.45f, q.y) , std::max (-q.y, q.y - tall));
                if (c * 0.8f < d) { d = c * 0.8f; w = 6; }
            }
            return d;
        };
        all.push_back ({ l, 0.14f });
    }
    {   // Walls of rock in steps, a river between them, the last light.
        Land l; l.name = "air-canyon"; l.eye = { 0, 17, 26 }; l.look = { 2, 20, -80 }; l.view = 0.74f;
        l.sun = { 0.10f, 0.16f, -1 }; l.sunLight = { 4.2f, 1.9f, 0.8f }; l.top = { 0.09f, 0.10f, 0.26f }; l.horizon = { 0.95f, 0.45f, 0.28f }; l.haze = { 0.50f, 0.28f, 0.27f };
        l.fog = 0.0024f; l.lowFog = 0.014f; l.lowFogTop = 6; l.cloud = 0.45f; l.disc = 0.024f; l.discLight = { 9, 5, 2.4f }; l.water = 0; l.careful = 0.16f; l.rock = { 0.30f, 0.145f, 0.085f }; l.grass = { 0.22f, 0.12f, 0.07f };
        l.ground = [] (float x, float z)
        {
            const float river = x - 15 * std::sin (z * 0.022f) - 7 * std::sin (z * 0.051f + 1), wide = std::abs (river) + 13 * (fbm (x * 0.045f, z * 0.045f, 2) - 0.5f) + 5 * (ridge (x * 0.05f, z * 0.05f, 4) - 0.5f);
            float h = -3 + 78 * soft (9, 78, wide); const float tread = 9.5f, k = std::floor (h / tread), f = h / tread - k;
            h = (k + soft (0.30f, 0.80f, f)) * tread;
            return h + 1.8f * fbm (x * 0.25f, z * 0.25f, 7) + 14 * soft (60, 120, wide) * ridge (x * 0.02f, z * 0.02f, 5);
        };
        all.push_back ({ l, 0.35f });
    }
    {   // Still water without a shore, and a world rising out of it.
        Land l; l.name = "air-void"; l.eye = { 0, 4, 20 }; l.look = { 0, 14, -60 }; l.view = 0.76f;
        l.sun = { 0.0f, 0.17f, -1 }; l.sunLight = { 0.55f, 0.62f, 1.1f }; l.top = { 0.006f, 0.008f, 0.030f }; l.horizon = { 0.10f, 0.09f, 0.24f }; l.haze = { 0.07f, 0.07f, 0.18f };
        l.fog = 0.0011f; l.lowFog = 0.004f; l.lowFogTop = 1.5f; l.cloud = 0; l.stars = 1.8f; l.aurora = 0.45f; l.disc = 0.17f; l.discLight = { 0.17f, 0.20f, 0.40f }; l.water = 0; l.exposure = 1.7f; l.rock = { 0.05f, 0.05f, 0.07f };
        l.ground = [] (float x, float z) { return -4 + 0.0f * (x + z); };
        l.things = [] (V p, int& w)
        {   // one door, standing in the water
            const V q = p - V { 0, 0, -26 }; w = 1; const float ax = std::abs (q.x);
            return std::min (boxAt (V { ax, q.y, q.z } - V { 2.3f, 3.2f, 0 }, { 0.42f, 4.2f, 0.42f }, 0.05f), boxAt (q - V { 0, 7.7f, 0 }, { 3.3f, 0.45f, 0.55f }, 0.05f)) * 0.95f;
        };
        all.push_back ({ l, 0.06f });
    }
    {   // Ring after ring in dark water, each an echo of the one before. Looked at dead level, so that
        // Voidtide can light them itself (TidePicture::ring): radius 6 round y 4.6, at z -10, -24, -38 ...
        Land l; l.name = "void-tide"; l.eye = { 0, 4.6f, 12 }; l.look = { 0, 4.6f, -100 }; l.view = 0.95f;
        l.sun = { 0.0f, 0.045f, -1 }; l.sunLight = { 1.0f, 0.50f, 0.85f }; l.top = { 0.010f, 0.007f, 0.034f }; l.horizon = { 0.21f, 0.09f, 0.29f }; l.haze = { 0.10f, 0.055f, 0.19f };
        l.fog = 0.0034f; l.lowFog = 0.010f; l.lowFogTop = 1.0f; l.cloud = 0.22f; l.stars = 1.7f; l.aurora = 0.30f; l.disc = 0.035f; l.discLight = { 1.0f, 0.72f, 0.85f }; l.water = 0; l.exposure = 1.5f; l.rock = { 0.085f, 0.075f, 0.10f };
        l.ground = [] (float x, float z)
        {   // sharp rocks to both sides, open water between
            const float ax = std::abs (x); return -3 + 15 * soft (15, 60, ax) * ridge (x / 21 + 5.1f, z / 21, 5) + 60 * soft (60, 260, ax) * ridge (x / 120, z / 120 + 4, 6);
        };
        l.things = [] (V p, int& w)
        {
            const float k = std::clamp (std::round ((-10 - p.z) / 14), 0.0f, 11.0f); const V q = p - V { 0, 4.6f, -10 - 14 * k };
            const float r = std::hypot (q.x, q.y), a = std::atan2 (q.y, q.x) * 12 / kPi, joint = std::abs (a - std::round (a)) * r * kPi / 12; w = 1;
            const float edge = 0.10f * noise (a * 1.7f + k * 9, q.z * 1.3f) + 0.05f * noise (a * 6, q.z * 5 + k);   // worn stones, set in a ring
            const float u = std::abs (r - 6.35f) - 0.42f, v = std::abs (q.z) - 0.50f; const float d = std::hypot (std::max (u, 0.0f), std::max (v, 0.0f)) + std::min (std::max (u, v), 0.0f) - 0.10f;
            return (d + edge + 0.07f * std::max (0.0f, 1 - joint / 0.05f)) * 0.62f;
        };
        l.lamps = { { { -3, 9, 0 }, { 60, 34, 84 } }, { { 7, 6, -17 }, { 70, 30, 66 } }, { { -7, 6, -45 }, { 110, 50, 120 } } };
        all.push_back ({ l, 0.10f });
    }
    {   // A harp taller than a man on a mound by the water, at nightfall. Looked at dead level, so that
        // Feywind can draw the strings itself (HarpPicture::at): 7.9 to the picture's side at the harp.
        Land l; l.name = "fey-harp"; l.eye = { 0, 3.9f, 12.74f }; l.look = { 0, 3.9f, -40 }; l.view = 0.62f;
        l.sun = { 0.36f, 0.115f, -1 }; l.sunLight = { 0.75f, 0.95f, 1.0f }; l.top = { 0.012f, 0.045f, 0.075f }; l.horizon = { 0.16f, 0.36f, 0.34f }; l.haze = { 0.07f, 0.17f, 0.17f };
        l.fog = 0.0030f; l.lowFog = 0.022f; l.lowFogTop = 1.2f; l.cloud = 0.30f; l.stars = 1.1f; l.aurora = 0.55f; l.disc = 0.050f; l.discLight = { 0.42f, 0.46f, 0.40f }; l.water = 0; l.exposure = 1.35f;
        l.grass = { 0.030f, 0.062f, 0.034f }; l.rock = { 0.12f, 0.13f, 0.13f };
        l.ground = [] (float x, float z)
        {
            const float mound = 3.2f * std::exp (-(x * x * 0.012f + (z + 1) * (z + 1) * 0.022f)) - 1.2f, side = 4.5f * soft (9, 26, std::abs (x)) * soft (-30, 4, z);
            return std::max (mound, -1.0f) + side + 0.25f * fbm (x * 0.5f, z * 0.5f) + 0.06f * fbm (x * 3, z * 3) + 70 * soft (70, 330, -z) * ridge (x / 150 + 2.3f, z / 150, 6);
        };
        l.lamps = { { { -4, 8, 6 }, { 95, 56, 24 } }, { { 4.5f, 7, 5 }, { 34, 24, 12 } } };
        struct Limb { V a, b; float ra, rb; };
        std::vector<Limb> limbs;
        const auto bend = [&limbs] (std::initializer_list<V> points, float r0, float r1)
        {   // a smooth line through the points
            const std::vector<V> p (points); const int n = (int) p.size(); V last = p[0]; constexpr int kParts = 7;
            for (int i = 0; i + 1 < n; ++i) for (int k = 1; k <= kParts; ++k)
            {
                const V a = p[(size_t) std::max (0, i - 1)], b = p[(size_t) i], c = p[(size_t) i + 1], e = p[(size_t) std::min (n - 1, i + 2)]; const float t = (float) k / kParts, t2 = t * t, t3 = t2 * t;
                const V q = b * (1 - 2.5f * t2 + 1.5f * t3) + c * (0.5f * t + 2 * t2 - 1.5f * t3) + a * (-0.5f * t + t2 - 0.5f * t3) + e * (-0.5f * t2 + 0.5f * t3);
                const float whole = (float) (n - 1); limbs.push_back ({ last, q, r0 + (r1 - r0) * ((float) i + t - 1.0f / kParts) / whole, r0 + (r1 - r0) * ((float) i + t) / whole }); last = q;
            }
        };
        const float up = 2.05f;   // where the harp stands
        const auto at = [up] (float x, float y) { return V { x, up + y, 0 }; };
        bend ({ at (0.98f, 0.10f), at (-0.05f, 1.27f), at (-1.10f, 2.50f) }, 0.27f, 0.13f);                                            // the body, wide at the foot
        bend ({ at (-1.10f, 2.50f), at (-0.80f, 2.93f), at (-0.10f, 2.80f), at (0.55f, 3.00f), at (1.28f, 3.62f) }, 0.10f, 0.12f);     // the neck
        bend ({ at (1.28f, 3.62f), at (1.62f, 2.70f), at (1.60f, 1.40f), at (1.05f, 0.10f) }, 0.12f, 0.13f);                           // the pillar
        bend ({ at (1.28f, 3.62f), at (1.52f, 3.86f), at (1.74f, 3.72f), at (1.66f, 3.50f), at (1.52f, 3.58f) }, 0.10f, 0.035f);       // a curl on top
        l.things = [limbs, g = l.ground, stones = ring (l.ground, { 0, 0, -15 }, 13.0f, 11, 2.6f)] (V p, int& w)
        {
            float d = stones (p, w); const V c = p - V { 0.2f, 4.0f, 0 };
            if (const float far = std::sqrt (dot (c, c)) - 2.7f; far > 0.5f) return std::min (d, far);
            for (auto& m : limbs)
            {
                const V ab = m.b - m.a, ap = p - m.a; const float t = std::clamp (dot (ap, ab) / std::max (1e-6f, dot (ab, ab)), 0.0f, 1.0f); const V q = ap - ab * t;
                if (const float k = std::sqrt (dot (q, q)) - (m.ra + (m.rb - m.ra) * t); k < d) { d = k; w = 2; }
            }
            if (const float foot = boxAt (p - V { 1.0f, 2.02f, 0 }, { 0.42f, 0.12f, 0.36f }, 0.05f); foot < d) { d = foot; w = 2; }
            return d * 0.9f;
        };
        all.push_back ({ l, 0.12f });
    }
    return all;
}

inline void renderLands (const juce::File& out, const juce::String& only, int samples, float scale)
{
    for (auto& [land, rough] : lands())
    {
        if (only.isNotEmpty() && ! only.contains (land.name) && ! land.name.startsWith (only)) continue;
        const auto start = juce::Time::getMillisecondCounter();
        LandPicture p (land); p.rough = rough;
        p.render (juce::roundToInt (1840 * scale), juce::roundToInt (660 * scale), std::max (1, samples));
        p.bloom (0.55f, { std::max (1, juce::roundToInt (8 * scale)), std::max (1, juce::roundToInt (30 * scale)) });
        for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x)   // more depth, and darker corners
        {
            auto& c = p.rgb[(size_t) (y * p.w + x)]; const float lum = 0.3f * c.x + 0.55f * c.y + 0.15f * c.z, u = 2 * (float) x / (float) p.w - 1, v = 2 * (float) y / (float) p.h - 1;
            const float k = std::pow (std::max (1e-4f, lum * land.exposure) / 0.30f, 0.28f) * (1 - 0.30f * soft (0.5f, 1.9f, u * u + 0.7f * v * v));
            c = mix ({ lum, lum, lum }, c, 1.22f) * std::min (k, 1.5f); c = { std::max (0.0f, c.x), std::max (0.0f, c.y), std::max (0.0f, c.z) };
        }
        save (p.picture (land.exposure, false), out.getChildFile ("land-" + land.name + ".jpg"));
        std::cout << land.name << " " << (juce::Time::getMillisecondCounter() - start) / 1000 << " s" << std::endl;
    }
}
}
