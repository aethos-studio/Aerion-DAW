#pragma once
#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

// A small path tracer for the pictures of the Aetheris Suite. Metres; x right,
// y up, z towards the viewer.
namespace Art
{
struct V { float x = 0, y = 0, z = 0; };
inline V operator+ (V a, V b)     { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline V operator- (V a, V b)     { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V operator- (V a)          { return { -a.x, -a.y, -a.z }; }
inline V operator* (V a, float k) { return { a.x * k, a.y * k, a.z * k }; }
inline V operator* (V a, V b)     { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
inline float dot (V a, V b)       { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross (V a, V b)         { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline float len (V a)            { return std::sqrt (dot (a, a)); }
inline V unit (V a)               { return a * (1.0f / std::max (1.0e-20f, len (a))); }
inline V mix (V a, V b, float t)  { return a * (1 - t) + b * t; }
inline float at (V a, int i)      { return i == 0 ? a.x : i == 1 ? a.y : a.z; }
constexpr float kPi = 3.14159265f;

struct Rng
{
    uint64_t s;
    explicit Rng (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 0x1234567) { next(); next(); }
    float next()   { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (float) ((s * 0x2545F4914F6CDD1Dull) >> 40) * (1.0f / 16777216.0f); }
};

inline float hash (int x, int y, int z = 0)   { uint32_t h = (uint32_t) (x * 374761393 + y * 668265263 + z * 1440662683); h = (h ^ (h >> 13)) * 1274126177u; return (float) ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f; }
inline float noise (float x, float y, float z = 0)
{
    const int xi = (int) std::floor (x), yi = (int) std::floor (y), zi = (int) std::floor (z);
    auto f = [] (float t) { return t * t * (3 - 2 * t); };
    const float u = f (x - (float) xi), v = f (y - (float) yi), w = f (z - (float) zi);
    float r = 0;
    for (int k = 0; k < 8; ++k) r += hash (xi + (k & 1), yi + ((k >> 1) & 1), zi + (k >> 2)) * ((k & 1) ? u : 1 - u) * ((k & 2) ? v : 1 - v) * ((k & 4) ? w : 1 - w);
    return r;
}
inline float fbm (float x, float y, float z = 0)   { return 0.5f * noise (x, y, z) + 0.25f * noise (x * 2.1f, y * 2.1f, z * 2.1f) + 0.15f * noise (x * 4.3f, y * 4.3f, z * 4.3f) + 0.1f * noise (x * 9.1f, y * 9.1f, z * 9.1f); }

struct Hit
{
    float t = 1.0e30f;
    V n, tangent { 1, 0, 0 };   // tangent: along the grain
    V local;                    // position in the object's own space
    int prim = -1;
};

struct Material
{
    V colour { 0.5f, 0.5f, 0.5f };
    float metal = 0, rough = 0.5f, grain = 0;   // grain: roughness across the tangent is this much more
    float coat = 0, coatRough = 0.05f;          // a clear lacquer
    V glow;
    /** Changes the material and the normal at a point (own space, world normal). */
    std::function<void (Material&, V& n, const Hit&, V world)> detail;
};

struct Frame   // own space to world
{
    V o, x { 1, 0, 0 }, y { 0, 1, 0 }, z { 0, 0, 1 };
    V toWorld (V p) const   { return o + dir (p); }
    V dir (V d) const       { return x * d.x + y * d.y + z * d.z; }
    V toLocal (V p) const   { p = p - o; return { dot (p, x), dot (p, y), dot (p, z) }; }
    V localDir (V d) const  { return { dot (d, x), dot (d, y), dot (d, z) }; }
    /** y axis along `up`, turned by `spin`. */
    static Frame along (V o, V up, float spin = 0)
    {
        Frame f; f.o = o; f.y = unit (up);
        const V a = std::abs (f.y.x) < 0.9f ? V { 1, 0, 0 } : V { 0, 0, 1 };
        const V z = unit (cross (a, f.y)), x = cross (f.y, z);
        f.x = x * std::cos (spin) + z * std::sin (spin); f.z = cross (f.x, f.y);
        return f;
    }
};

struct Box3
{
    V lo { 1e30f, 1e30f, 1e30f }, hi { -1e30f, -1e30f, -1e30f };
    void add (V p)            { lo = { std::min (lo.x, p.x), std::min (lo.y, p.y), std::min (lo.z, p.z) }; hi = { std::max (hi.x, p.x), std::max (hi.y, p.y), std::max (hi.z, p.z) }; }
    void add (const Box3& b)  { add (b.lo); add (b.hi); }
    bool hit (V o, V inv, float far) const
    {
        float a = 0, b = far;
        for (int i = 0; i < 3; ++i) { float t0 = (at (lo, i) - at (o, i)) * at (inv, i), t1 = (at (hi, i) - at (o, i)) * at (inv, i); if (t0 > t1) std::swap (t0, t1); a = std::max (a, t0); b = std::min (b, t1); if (a > b) return false; }
        return true;
    }
};

struct Prim
{
    virtual ~Prim() = default;
    virtual bool hit (V o, V d, float near, Hit&) const = 0;   // only closer than Hit::t
    virtual Box3 box() const = 0;
    int material = 0, id = 0;
};

constexpr float kNear = 1.0e-4f;

/** A profile turned round the y axis: points are { radius, height }. */
struct Lathe final : Prim
{
    Frame f; std::vector<std::array<float, 2>> p; std::vector<std::array<float, 2>> normals; bool smooth = false;
    Lathe (Frame frame, std::vector<std::array<float, 2>> points, bool soft) : f (frame), p (std::move (points)), smooth (soft)
    {
        std::vector<std::array<float, 2>> face;
        for (size_t i = 0; i + 1 < p.size(); ++i) { const float dr = p[i + 1][0] - p[i][0], dy = p[i + 1][1] - p[i][1], l = std::max (1e-9f, std::hypot (dr, dy)); face.push_back ({ dy / l, -dr / l }); }
        for (size_t i = 0; i < p.size(); ++i)
        {
            const auto a = face[i == 0 ? 0 : i - 1], b = face[std::min (i, face.size() - 1)];
            const float x = a[0] + b[0], y = a[1] + b[1], l = std::max (1e-9f, std::hypot (x, y)); normals.push_back ({ x / l, y / l });
        }
    }
    bool hit (V wo, V wd, float near, Hit& h) const override
    {
        const V o = f.toLocal (wo), d = f.localDir (wd);
        bool any = false;
        for (size_t i = 0; i + 1 < p.size(); ++i)
        {
            const double r0 = p[i][0], y0 = p[i][1], r1 = p[i + 1][0], y1 = p[i + 1][1];
            double ts[2]; int n = 0;
            if (std::abs (y1 - y0) < 1e-7) { if (std::abs (d.y) > 1e-9) ts[n++] = (y0 - o.y) / d.y; }
            else
            {
                const double k = (r1 - r0) / (y1 - y0), m = r0 + k * (o.y - y0), q = k * d.y;
                const double A = (double) d.x * d.x + (double) d.z * d.z - q * q, B = (double) o.x * d.x + (double) o.z * d.z - m * q, C = (double) o.x * o.x + (double) o.z * o.z - m * m;
                if (std::abs (A) < 1e-12) { if (std::abs (B) > 1e-12) ts[n++] = -C / (2 * B); }
                else { const double D = B * B - A * C; if (D < 0) continue; const double s = std::sqrt (D); ts[n++] = (-B - s) / A; ts[n++] = (-B + s) / A; }
            }
            for (int j = 0; j < n; ++j)
            {
                const float t = (float) ts[j];
                if (! (t > near && t < h.t)) continue;
                const V q = o + d * t;
                const float r = std::hypot (q.x, q.z);
                float u;
                if (std::abs (y1 - y0) < 1e-7) { const double lo = std::min (r0, r1), hi = std::max (r0, r1); if (r < lo || r > hi) continue; u = (float) ((r - r0) / (r1 - r0 + 1e-12)); }
                else { u = (float) ((q.y - y0) / (y1 - y0)); if (u < 0 || u > 1 || r0 + (r1 - r0) * u < 0) continue; }
                std::array<float, 2> nn;
                if (smooth) { nn = { normals[i][0] * (1 - u) + normals[i + 1][0] * u, normals[i][1] * (1 - u) + normals[i + 1][1] * u }; }
                else { const float dr = (float) (r1 - r0), dy = (float) (y1 - y0), l = std::hypot (dr, dy); nn = { dy / l, -dr / l }; }
                const float ir = r > 1e-7f ? 1 / r : 0;
                V n3 = unit (V { nn[0] * q.x * ir, nn[1], nn[0] * q.z * ir });
                h.t = t; h.n = f.dir (n3); h.tangent = f.dir (r > 1e-6f ? V { -q.z * ir, 0, q.x * ir } : V { 1, 0, 0 }); h.local = q; any = true;
            }
        }
        return any;
    }
    Box3 box() const override
    {
        float r = 0, lo = 1e30f, hi = -1e30f; for (auto& q : p) { r = std::max (r, q[0]); lo = std::min (lo, q[1]); hi = std::max (hi, q[1]); }
        Box3 b; for (int k = 0; k < 8; ++k) b.add (f.toWorld ({ k & 1 ? r : -r, k & 2 ? hi : lo, k & 4 ? r : -r })); return b;
    }
};

struct Capsule final : Prim
{
    V a, b; float r;
    Capsule (V p, V q, float radius) : a (p), b (q), r (radius) {}
    bool hit (V o, V d, float near, Hit& h) const override
    {
        const V ba = b - a, oa = o - a;
        const float baba = dot (ba, ba), bard = dot (ba, d), baoa = dot (ba, oa), rdoa = dot (d, oa), oaoa = dot (oa, oa);
        const float A = baba - bard * bard, B = baba * rdoa - baoa * bard, C = baba * oaoa - baoa * baoa - r * r * baba;
        float D = B * B - A * C, best = 1e30f, along = 0;
        if (D >= 0 && A > 1e-12f) { const float t = (-B - std::sqrt (D)) / A, y = baoa + t * bard; if (t > near && y > 0 && y < baba) { best = t; along = y / baba; } }
        for (int e = 0; e < 2; ++e) { const V oc = e == 0 ? oa : o - b; const float b2 = dot (d, oc), c2 = dot (oc, oc) - r * r, q = b2 * b2 - c2; if (q > 0) { const float t = -b2 - std::sqrt (q); if (t > near && t < best) { const float y = baoa + t * bard; if ((e == 0 && y <= 0) || (e == 1 && y >= baba)) { best = t; along = (float) e; } } } }
        if (best >= h.t) return false;
        const V p = o + d * best, c = a + ba * along;
        h.t = best; h.n = unit (p - c); h.tangent = unit (cross (std::abs (dot (unit (ba), h.n)) > 0.99f ? V { 1, 0, 0 } : ba, h.n)); h.local = p - a; return true;
    }
    Box3 box() const override   { Box3 c; for (V p : { a, b }) { c.add (p + V { r, r, r }); c.add (p - V { r, r, r }); } return c; }
};

/** A box with its edges shaded round. */
struct Block final : Prim
{
    Frame f; V half; float bevel;
    Block (Frame frame, V size, float edge = 0) : f (frame), half (size), bevel (edge) {}
    bool hit (V wo, V wd, float near, Hit& h) const override
    {
        const V o = f.toLocal (wo), d = f.localDir (wd);
        float a = -1e30f, b = 1e30f; int axis = 0, back = 0;
        for (int i = 0; i < 3; ++i)
        {
            const float inv = 1.0f / (std::abs (at (d, i)) < 1e-12f ? 1e-12f : at (d, i));
            float t0 = (-at (half, i) - at (o, i)) * inv, t1 = (at (half, i) - at (o, i)) * inv; if (t0 > t1) std::swap (t0, t1);
            if (t0 > a) { a = t0; axis = i; } if (t1 < b) { b = t1; back = i; }
        }
        if (a > b) return false;
        const float t = a > near ? a : b; const int k = a > near ? axis : back;
        if (! (t > near && t < h.t)) return false;
        const V q = o + d * t;
        V n { k == 0 ? (q.x > 0 ? 1.0f : -1.0f) : 0, k == 1 ? (q.y > 0 ? 1.0f : -1.0f) : 0, k == 2 ? (q.z > 0 ? 1.0f : -1.0f) : 0 };
        if (bevel > 0)
        {
            auto bend = [&] (float v, float s) { const float over = std::abs (v) - (s - bevel); return over > 0 ? (v > 0 ? 1.0f : -1.0f) * over / bevel : 0.0f; };
            n = unit (n + V { k == 0 ? 0 : bend (q.x, half.x), k == 1 ? 0 : bend (q.y, half.y), k == 2 ? 0 : bend (q.z, half.z) });
        }
        h.t = t; h.n = f.dir (n); h.tangent = f.dir (k == 0 ? V { 0, 0, 1 } : V { 1, 0, 0 }); h.local = q; return true;
    }
    Box3 box() const override   { Box3 b; for (int k = 0; k < 8; ++k) b.add (f.toWorld ({ k & 1 ? half.x : -half.x, k & 2 ? half.y : -half.y, k & 4 ? half.z : -half.z })); return b; }
};

struct Triangle final : Prim
{
    V p[3], n[3];
    bool hit (V o, V d, float near, Hit& h) const override
    {
        const V e1 = p[1] - p[0], e2 = p[2] - p[0], q = cross (d, e2); const float det = dot (e1, q); if (std::abs (det) < 1e-14f) return false;
        const V s = o - p[0]; const float u = dot (s, q) / det; if (u < 0 || u > 1) return false;
        const V r = cross (s, e1); const float v = dot (d, r) / det; if (v < 0 || u + v > 1) return false;
        const float t = dot (e2, r) / det; if (! (t > near && t < h.t)) return false;
        h.t = t; h.n = unit (n[0] * (1 - u - v) + n[1] * u + n[2] * v); h.tangent = unit (cross (V { 0, 1, 0 }, h.n) + V { 1e-6f, 0, 0 }); h.local = o + d * t; return true;
    }
    Box3 box() const override   { Box3 b; for (auto q : p) b.add (q); b.add (b.lo - V { 1e-5f, 1e-5f, 1e-5f }); b.add (b.hi + V { 1e-5f, 1e-5f, 1e-5f }); return b; }
};

/** Light from a rectangle, to the side its normal (u x v) points. */
struct Lamp { V corner, u, v, power; bool seen = true; int group = 0; V normal() const { return unit (cross (u, v)); } float area() const { return len (cross (u, v)); } };

struct Scene
{
    std::vector<std::unique_ptr<Prim>> prims;
    std::vector<Material> materials;
    std::vector<Lamp> lamps;
    V sky { 0, 0, 0 };

    int add (Material m)                                      { materials.push_back (std::move (m)); return (int) materials.size() - 1; }
    template <typename T> void add (T prim, int material, int id = 0)   { auto p = std::make_unique<T> (std::move (prim)); p->material = material; p->id = id; prims.push_back (std::move (p)); }

    struct Node { Box3 box; int left = -1, right = -1, first = 0, count = 0; };
    std::vector<Node> nodes; std::vector<int> order; std::vector<Box3> boxes;
    void build()
    {
        nodes.clear(); order.resize (prims.size()); boxes.clear();
        for (size_t i = 0; i < prims.size(); ++i) { order[i] = (int) i; boxes.push_back (prims[i]->box()); }
        split (0, (int) prims.size());
    }
    int split (int first, int count)
    {
        const int me = (int) nodes.size(); nodes.emplace_back();
        Box3 all, mids; for (int i = first; i < first + count; ++i) { auto& b = boxes[(size_t) order[(size_t) i]]; all.add (b); mids.add ((b.lo + b.hi) * 0.5f); }
        nodes[(size_t) me].box = all;
        if (count <= 3) { nodes[(size_t) me].first = first; nodes[(size_t) me].count = count; return me; }
        const V e = mids.hi - mids.lo; const int axis = e.x > e.y && e.x > e.z ? 0 : e.y > e.z ? 1 : 2;
        std::nth_element (order.begin() + first, order.begin() + first + count / 2, order.begin() + first + count, [&] (int a, int b) { return at (boxes[(size_t) a].lo + boxes[(size_t) a].hi, axis) < at (boxes[(size_t) b].lo + boxes[(size_t) b].hi, axis); });
        const int l = split (first, count / 2), r = split (first + count / 2, count - count / 2);
        nodes[(size_t) me].left = l; nodes[(size_t) me].right = r; return me;
    }

    /** `wanted` chooses by id which objects are there. */
    template <typename Wanted> bool hit (V o, V d, Hit& h, Wanted&& wanted) const
    {
        const V inv { 1 / (d.x == 0 ? 1e-20f : d.x), 1 / (d.y == 0 ? 1e-20f : d.y), 1 / (d.z == 0 ? 1e-20f : d.z) };
        int stack[64], n = 0; stack[n++] = 0; bool any = false;
        while (n > 0)
        {
            const auto& node = nodes[(size_t) stack[--n]];
            if (! node.box.hit (o, inv, h.t)) continue;
            if (node.left < 0) { for (int i = 0; i < node.count; ++i) { const int p = order[(size_t) (node.first + i)]; if (wanted (prims[(size_t) p]->id) && prims[(size_t) p]->hit (o, d, kNear, h)) { h.prim = p; any = true; } } }
            else { stack[n++] = node.left; stack[n++] = node.right; }
        }
        return any;
    }
    bool blocked (V o, V d, float far) const { Hit h; h.t = far; return hit (o, d, h, [] (int) { return true; }); }
};

//==============================================================================
struct Shade { V n, t, b, v; Material m; };
inline V onb (const Shade& s, V l)   { return s.t * l.x + s.b * l.y + s.n * l.z; }

struct Lobe { float ax, ay; V f0; };
inline Lobe baseLobe (const Shade& s)   { const float a = std::max (0.0012f, s.m.rough * s.m.rough); return { std::min (1.0f, a * (1 - 0.0f)), std::min (1.0f, a * (1 + s.m.grain)), mix (V { 0.04f, 0.04f, 0.04f }, s.m.colour, s.m.metal) }; }
inline float ggxD (const Lobe& l, V h)  { const float k = h.x * h.x / (l.ax * l.ax) + h.y * h.y / (l.ay * l.ay) + h.z * h.z; return 1.0f / (kPi * l.ax * l.ay * k * k); }
inline float lambda (const Lobe& l, V w) { const float a2 = (w.x * w.x * l.ax * l.ax + w.y * w.y * l.ay * l.ay) / std::max (1e-9f, w.z * w.z); return 0.5f * (std::sqrt (1 + a2) - 1); }
inline V fresnel (V f0, float c)        { const float k = std::pow (1 - std::clamp (c, 0.0f, 1.0f), 5.0f); return f0 + (V { 1, 1, 1 } - f0) * k; }
inline V sampleH (const Lobe& l, V v, Rng& r)
{
    const V vh = unit ({ l.ax * v.x, l.ay * v.y, v.z });
    const float q = vh.x * vh.x + vh.y * vh.y; const V t1 = q > 0 ? V { -vh.y, vh.x, 0 } * (1 / std::sqrt (q)) : V { 1, 0, 0 }, t2 = cross (vh, t1);
    const float rr = std::sqrt (r.next()), ph = 2 * kPi * r.next(), a = rr * std::cos (ph); float b = rr * std::sin (ph); const float s = 0.5f * (1 + vh.z);
    b = (1 - s) * std::sqrt (std::max (0.0f, 1 - a * a)) + s * b;
    const V nh = t1 * a + t2 * b + vh * std::sqrt (std::max (0.0f, 1 - a * a - b * b));
    return unit ({ l.ax * nh.x, l.ay * nh.y, std::max (1e-6f, nh.z) });
}
inline V local (const Shade& s, V w)    { return { dot (w, s.t), dot (w, s.b), dot (w, s.n) }; }
inline float specPdf (const Lobe& l, V v, V h)   { return ggxD (l, h) / (1 + lambda (l, v)) * std::max (0.0f, dot (v, h)) / std::max (1e-6f, v.z) / std::max (1e-6f, 4 * dot (v, h)); }

struct Weights { float coat, spec, diff; };
inline Weights weights (const Shade& s)
{
    const float c = s.m.coat * (0.04f + 0.96f * std::pow (1 - std::clamp (dot (s.v, s.n), 0.0f, 1.0f), 5.0f));
    const V f = fresnel (baseLobe (s).f0, dot (s.v, s.n)); const float sp = (f.x + f.y + f.z) / 3, df = (1 - s.m.metal) * (s.m.colour.x + s.m.colour.y + s.m.colour.z) / 3;
    const float cc = s.m.coat > 0 ? std::max (c, 0.2f) : 0, total = cc + std::max (sp, 0.08f) + df;
    return { cc / total, std::max (sp, 0.08f) / total, df / total };
}
/** Reflected light (with the cosine) and the chance of choosing this direction. */
inline V evaluate (const Shade& s, V wi, float& pdf)
{
    const V v = local (s, s.v), l = local (s, wi); pdf = 0;
    if (l.z <= 1e-5f || v.z <= 1e-5f) return {};
    const V h = unit (v + l); const auto w = weights (s); const Lobe b = baseLobe (s);
    const V F = fresnel (b.f0, dot (v, h));
    const float G = 1 / (1 + lambda (b, v) + lambda (b, l));
    V out = F * (ggxD (b, h) * G / (4 * v.z)) + (V { 1, 1, 1 } - F) * s.m.colour * ((1 - s.m.metal) / kPi * l.z);
    pdf = w.spec * specPdf (b, v, h) + w.diff * l.z / kPi;
    if (s.m.coat > 0)
    {
        const float a = std::max (0.0012f, s.m.coatRough * s.m.coatRough); const Lobe c { a, a, { 0.04f, 0.04f, 0.04f } };
        const V Fc = fresnel (c.f0, dot (v, h)) * s.m.coat;
        out = out * (1 - Fc.x) + Fc * (ggxD (c, h) / (1 + lambda (c, v) + lambda (c, l)) / (4 * v.z));
        pdf += w.coat * specPdf (c, v, h);
    }
    return out;
}
inline V sample (const Shade& s, Rng& r)
{
    const auto w = weights (s); const V v = local (s, s.v); const float k = r.next();
    if (k < w.coat + w.spec)
    {
        Lobe l = baseLobe (s); if (k < w.coat) { l.ax = l.ay = std::max (0.0012f, s.m.coatRough * s.m.coatRough); }
        const V h = sampleH (l, v, r); return unit (onb (s, h * (2 * dot (v, h)) - v));
    }
    const float a = std::sqrt (r.next()), p = 2 * kPi * r.next(); return unit (onb (s, { a * std::cos (p), a * std::sin (p), std::sqrt (std::max (0.0f, 1 - a * a)) }));
}

struct Camera { V eye, target; float width; bool flat = false; };   // width: of the view at distance 1, or in metres when flat

/** One picture. `first` says which ids the camera sees; everything else still
    casts shadows and reflections. `group` picks the lamps that are on; `glowing`
    is the one id that shines by itself. */
struct Render
{
    int w = 0, h = 0;
    bool showLamps = true;
    std::vector<V> rgb; std::vector<float> alpha; std::vector<int> ids;

    template <typename First>
    void run (const Scene& s, const Camera& c, int width, int height, int samples, First&& first, int group = 0, int glowing = -1)
    {
        w = width; h = height; rgb.assign ((size_t) (w * h), {}); alpha.assign ((size_t) (w * h), 0); ids.assign ((size_t) (w * h), 0);
        const V fwd = unit (c.target - c.eye), right = unit (cross (fwd, std::abs (fwd.y) > 0.99f ? V { 0, 0, -1 } : V { 0, 1, 0 })), up = cross (right, fwd);
        std::vector<Lamp> lamps; for (auto l : s.lamps) if (l.group == group) { l.seen = l.seen && showLamps; lamps.push_back (l); }
        const V sky = group == 0 ? s.sky : V {};
        std::atomic<int> row { 0 }; std::vector<std::thread> threads;
        const int side = std::max (1, (int) std::sqrt ((float) samples));
        auto ray = [&] (float px, float py, V& o, V& d)
        {
            const float x = (px / (float) w - 0.5f) * c.width, y = (0.5f - py / (float) h) * c.width * (float) h / (float) w;
            if (c.flat) { o = c.eye + right * x + up * y; d = fwd; } else { o = c.eye; d = unit (fwd + right * x + up * y); }
        };
        for (int t = 0; t < std::max (1, (int) std::thread::hardware_concurrency() - 2); ++t)
            threads.emplace_back ([&]
            {
                for (int y; (y = row++) < h;)
                    for (int x = 0; x < w; ++x)
                    {
                        const size_t k = (size_t) (y * w + x);
                        { V o, d; ray ((float) x + 0.5f, (float) y + 0.5f, o, d); Hit hh; if (s.hit (o, d, hh, first)) ids[k] = s.prims[(size_t) hh.prim]->id; }
                        V sum; float a = 0;
                        for (int i = 0; i < side * side; ++i)
                        {
                            Rng r ((uint64_t) k * 7919u + (uint64_t) i * 104729u + 17);
                            V o, d; ray ((float) x + ((float) (i % side) + r.next()) / (float) side, (float) y + ((float) (i / side) + r.next()) / (float) side, o, d);
                            bool solid = false; V q = trace (s, lamps, sky, o, d, r, first, solid, glowing);
                            const float m = std::max (q.x, std::max (q.y, q.z)); if (! (m < 1e6f)) q = {}; else if (m > 14) q = q * (14 / m);
                            sum = sum + q; a += solid ? 1.0f : 0.0f;
                        }
                        rgb[k] = sum * (1.0f / (float) (side * side)); alpha[k] = a / (float) (side * side);
                    }
            });
        for (auto& t : threads) t.join();
    }

    template <typename First>
    static V trace (const Scene& s, const std::vector<Lamp>& lamps, V sky, V o, V d, Rng& r, First&& first, bool& solid, int glowing)
    {
        V light, through { 1, 1, 1 }; float lastPdf = 0; bool sharp = true;
        for (int depth = 0; depth < 7; ++depth)
        {
            Hit h; const bool any = depth == 0 ? s.hit (o, d, h, first) : s.hit (o, d, h, [] (int) { return true; });
            for (auto& l : lamps)
            {
                const V n = l.normal(); const float c = dot (d, n); if (c > -1e-6f) continue;
                const float t = dot (l.corner - o, n) / c; if (t < kNear || t > h.t) continue;
                const V q = o + d * t - l.corner; const float u = dot (q, l.u) / dot (l.u, l.u), v = dot (q, l.v) / dot (l.v, l.v); if (u < 0 || u > 1 || v < 0 || v > 1) continue;
                if (depth == 0) { if (l.seen) { light = light + l.power; solid = true; return light; } continue; }
                const float pl = t * t / (-c * l.area() * (float) lamps.size()); const float weight = sharp ? 1.0f : lastPdf * lastPdf / (lastPdf * lastPdf + pl * pl);
                light = light + through * l.power * weight;
            }
            if (! any) { if (depth > 0) light = light + through * sky; break; }
            if (depth == 0) solid = true;
            const auto& prim = *s.prims[(size_t) h.prim];
            Shade sh; sh.m = s.materials[(size_t) prim.material]; sh.v = -d;
            const V p = o + d * h.t; V n = h.n; if (dot (n, d) > 0) n = -n;
            const V flat = n; h.n = n;
            if (sh.m.detail) { auto f = sh.m.detail; f (sh.m, n, h, p); if (dot (n, d) > -0.02f) n = flat; }
            if (prim.id == glowing) light = light + through * sh.m.glow;
            sh.n = unit (n); sh.t = unit (h.tangent - sh.n * dot (h.tangent, sh.n)); sh.b = cross (sh.n, sh.t);
            const V start = p + flat * 2.0e-4f;
            if (! lamps.empty())
            {
                const auto& l = lamps[std::min (lamps.size() - 1, (size_t) (r.next() * (float) lamps.size()))];
                const V q = l.corner + l.u * r.next() + l.v * r.next() - start; const float dist = len (q); const V wi = q * (1 / dist); const float c = -dot (wi, l.normal());
                if (c > 1e-5f && dot (wi, sh.n) > 0 && dot (wi, flat) > 0)
                {
                    float pb; const V f = evaluate (sh, wi, pb); const float pl = dist * dist / (c * l.area() * (float) lamps.size());
                    if (f.x + f.y + f.z > 0 && ! s.blocked (start, wi, dist - 1e-3f)) light = light + through * f * l.power * (1 / pl * pl * pl / (pl * pl + pb * pb));
                }
            }
            d = sample (sh, r); if (dot (d, flat) <= 0) break;
            const V f = evaluate (sh, d, lastPdf); if (lastPdf < 1e-7f) break;
            through = through * f * (1 / lastPdf); o = start; sharp = false;
            if (depth > 2) { const float keep = std::min (0.95f, std::max (through.x, std::max (through.y, through.z))); if (r.next() > keep) break; through = through * (1 / keep); }
        }
        return light;
    }

    /** Light spreads in the lens and the haze. */
    void bloom (float strength, std::initializer_list<int> radii)
    {
        const auto source = rgb;
        for (int radius : radii)
        {
            std::vector<V> a = source; for (auto& p : a) { const float m = std::max (p.x, std::max (p.y, p.z)); p = p * (m > 0 ? std::max (0.0f, m - 0.75f) / m : 0.0f); }
            for (int pass = 0; pass < 3; ++pass)
                for (int dir = 0; dir < 2; ++dir)
                {
                    std::vector<V> b (a.size()); const int n = dir ? h : w, lines = dir ? w : h;
                    for (int l = 0; l < lines; ++l)
                    {
                        auto id = [&] (int i) { i = std::clamp (i, 0, n - 1); return (size_t) (dir ? i * w + l : l * w + i); };
                        V sum; for (int i = -radius; i <= radius; ++i) sum = sum + a[id (i)];
                        for (int i = 0; i < n; ++i) { b[id (i)] = sum * (1.0f / (float) (2 * radius + 1)); sum = sum + a[id (i + radius + 1)] - a[id (i - radius)]; }
                    }
                    a.swap (b);
                }
            for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = rgb[i] + a[i] * (strength / (float) radii.size());
        }
    }

    static float film (float x)   { x = std::max (0.0f, x) * 0.8f; x = x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f); return std::pow (std::clamp (x, 0.0f, 1.0f), 1 / 2.2f); }
    /** As grey levels: light to be added in any colour. */
    juce::Image brightness (float exposure) const
    {
        juce::Image im (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const V c = rgb[(size_t) (y * w + x)]; const float v = film (exposure * (c.x + c.y + c.z) / 3); im.setPixelAt (x, y, juce::Colour::fromFloatRGBA (v, v, v, 1)); }
        return im;
    }
    juce::Image picture (float exposure, bool withAlpha) const
    {
        juce::Image im (withAlpha ? juce::Image::ARGB : juce::Image::RGB, w, h, true, juce::SoftwareImageType()); juce::Image::BitmapData b (im, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        {
            const size_t k = (size_t) (y * w + x); const float a = withAlpha ? alpha[k] : 1.0f; if (a <= 0) continue;
            const V c = rgb[k] * (exposure / a); b.setPixelColour (x, y, juce::Colour::fromFloatRGBA (film (c.x), film (c.y), film (c.z), a));
        }
        return im;
    }
};
}
