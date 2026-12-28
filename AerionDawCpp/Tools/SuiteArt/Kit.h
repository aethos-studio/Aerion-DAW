#pragma once
#include "Tracer.h"

namespace Art
{
void save (const juce::Image&, const juce::File&);

/** The drum kit on a dark stage. Ids: 1 + piece as numbered in Devices::Drums,
    and 40 + piece for what lights up when the drum is hit. 0 is the stage. */
struct KitScene
{
    enum Piece { kick, snare, clap, closedHat, openHat, lowTom, highTom, crash, ride, china, midTom, rideBell, sideStick, footHat, rimshot,
                 kick2, sideSnare, floorTom, smallTom, looseHat, crash2, stack, sizzleRide, sizzleCrash, rideEdge };
    static constexpr int kHead = 40;
    Scene s;
    bool metal;
    juce::Image logo;
    int chrome, black, rubber, felt, skin, front, shell, bronze, bell, hoop, nickel, wing;

    static float bump (float r, float scale, float amount)   { return (hash ((int) std::floor (r * scale), 5) - 0.5f) * amount; }

    explicit KitScene (bool isMetal) : metal (isMetal)
    {
        logo = juce::Image (juce::Image::ARGB, 1024, 1024, true, juce::SoftwareImageType());
        {
            juce::Graphics g (logo); g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (112.0f, juce::Font::bold)).withExtraKerningFactor (0.30f));
            g.drawText ("AETHERIS", 0, 452, 1054, 120, juce::Justification::centred);
            // The mark: a sharp split wing over the name.
            for (float m : { -1.0f, 1.0f })
            {
                juce::Path p; auto q = [&] (float x, float y) { return juce::Point<float> (512 + m * x, y); };
                p.startNewSubPath (q (14, 130)); p.lineTo (q (190, 418)); p.lineTo (q (128, 418)); p.lineTo (q (14, 236)); p.closeSubPath();
                p.startNewSubPath (q (14, 282)); p.lineTo (q (98, 418)); p.lineTo (q (14, 418)); p.closeSubPath(); g.fillPath (p);
            }
            g.fillRect (222, 600, 580, 5);
        }
        materials(); stage(); drums(); cymbals(); lights(); s.build();
    }

    void materials()
    {
        chrome = s.add ({ { 0.78f, 0.80f, 0.83f }, 1, 0.13f });
        nickel = s.add ({ { 0.17f, 0.175f, 0.19f }, 1, 0.20f });
        black  = s.add ({ { 0.022f, 0.023f, 0.026f }, 0, 0.42f, 0, 0.6f, 0.22f });
        rubber = s.add ({ { 0.012f, 0.012f, 0.013f }, 0, 0.7f });
        felt   = s.add ({ { 0.03f, 0.03f, 0.033f }, 0, 0.95f });
        wing   = chrome;
        hoop   = metal ? nickel : chrome;

        Material head { { 0.70f, 0.70f, 0.68f }, 0, 0.55f };
        head.glow = { 5, 5, 5 };
        head.detail = [] (Material& m, V& n, const Hit& h, V)
        {
            const float r = std::hypot (h.local.x, h.local.z);
            const float worn = std::exp (-r * r / 0.0030f) * fbm (h.local.x * 60, h.local.z * 60);   // stick marks
            m.colour = m.colour * (1 - 0.55f * worn) * (0.95f + 0.1f * fbm (h.local.x * 25, h.local.z * 25));
            n = unit (n + V { noise (h.local.x * 900, h.local.z * 900) - 0.5f, 0, noise (h.local.z * 900, h.local.x * 900) - 0.5f } * 0.05f);
        };
        skin = s.add (head);

        Material kickHead { { 0.012f, 0.012f, 0.014f }, 0, 0.30f, 0, 0.5f, 0.12f };
        kickHead.glow = { 2.2f, 2.2f, 2.2f };
        kickHead.detail = [this] (Material& m, V& n, const Hit& h, V)
        {
            const float k = 1024 / 0.56f, x = 512 - h.local.x * k * markX, y = 512 - h.local.z * k * markY;
            const float a = x >= 0 && y >= 0 && x < 1023 && y < 1023 ? logo.getPixelAt ((int) x, (int) y).getFloatAlpha() : 0.0f;
            m.colour = mix (m.colour, { 0.78f, 0.80f, 0.82f }, a); m.rough = 0.30f + 0.1f * a;
            m.glow = m.glow * (0.15f + 1.6f * a);
            n = unit (n + V { fbm (h.local.x * 9, h.local.z * 9, 3) - 0.5f, fbm (h.local.x * 9, h.local.z * 9, 8) - 0.5f, 0 } * 0.012f);
        };
        front = s.add (kickHead);

        Material body;
        if (metal)
        {
            // Black with a woven carbon sheen under thick lacquer.
            body = { { 0.03f, 0.031f, 0.035f }, 0.85f, 0.30f, 0, 1, 0.03f };
            body.detail = [] (Material& m, V&, const Hit& h, V)
            {
                const float around = std::atan2 (h.local.x, h.local.z) * 34, up = h.local.y * 190;
                const int a = (int) std::floor (around), b = (int) std::floor (up); const bool over = ((a + b) & 3) < 2;
                m.colour = V { 0.062f, 0.066f, 0.075f } * (over ? 1.5f : 0.42f); m.rough = over ? 0.25f : 0.42f;
            };
        }
        else
        {
            // Smoked red glass flake.
            body = { { 0.30f, 0.010f, 0.012f }, 0.9f, 0.32f, 0, 1, 0.03f };
            body.detail = [] (Material& m, V& n, const Hit& h, V)
            {
                const float around = std::atan2 (h.local.x, h.local.z) * 0.18f; const float up = h.local.y;
                const int a = (int) std::floor (around * 1000), b = (int) std::floor (up * 1000);
                n = unit (n + V { hash (a, b, 1) - 0.5f, hash (a, b, 2) - 0.5f, hash (a, b, 3) - 0.5f } * 0.55f);
                m.colour = m.colour * (0.35f + 1.3f * hash (a, b, 4));
            };
        }
        shell = s.add (body);

        auto cym = [this] (V c, float rough)
        {
            Material m { c, 1, rough, 2.6f };
            m.glow = { 1.1f, 1.1f, 1.1f };
            m.detail = [] (Material& q, V& n, const Hit& h, V)
            {
                const float r = std::hypot (h.local.x, h.local.z); const V out = unit (V { h.local.x, 0, h.local.z } + V { 1e-6f, 0, 0 });
                const V dents { fbm (h.local.x * 70, h.local.z * 70, 1) - 0.5f, 0, fbm (h.local.x * 70, h.local.z * 70, 6) - 0.5f };
                n = unit (n + out * (bump (r, 1500, 0.05f) + bump (r, 420, 0.05f)) + dents * 0.10f);
                const float patina = fbm (h.local.x * 14, h.local.z * 14, 2);
                q.colour = q.colour * (0.68f + 0.5f * patina) * (1.0f + bump (r, 700, 0.18f)); q.rough *= 0.8f + 0.5f * patina;
            };
            return s.add (m);
        };
        bronze = cym (metal ? V { 0.80f, 0.56f, 0.27f } : V { 0.92f, 0.66f, 0.30f }, 0.30f);
        bell   = cym (metal ? V { 0.86f, 0.62f, 0.32f } : V { 0.96f, 0.71f, 0.35f }, 0.20f);
    }
    float markX = 1, markY = 1;

    void stage()
    {
        Material floor { { 0.018f, 0.019f, 0.022f }, 0, 0.30f, 0, 0.7f, 0.12f };
        floor.detail = [] (Material& m, V& n, const Hit&, V p)
        {
            const float wear = fbm (p.x * 2.2f, p.z * 2.2f), fine = fbm (p.x * 24, p.z * 24);
            m.coatRough = 0.07f + 0.26f * wear * wear + 0.05f * fine; m.rough = 0.4f + 0.3f * fine; m.colour = m.colour * (0.6f + 0.9f * fine);
            const float gx = std::abs (p.x / 1.2f - std::round (p.x / 1.2f)) * 1.2f, gz = std::abs ((p.z - 0.3f) / 1.2f - std::round ((p.z - 0.3f) / 1.2f)) * 1.2f;
            if (std::min (gx, gz) < 0.004f) { m.colour = m.colour * 0.15f; m.coat = 0; }
            n = unit (n + V { fbm (p.x * 5, p.z * 5, 1) - 0.5f, 0, fbm (p.x * 5, p.z * 5, 9) - 0.5f } * 0.02f);
        };
        s.add (Block (Frame { { 0, -0.5f, 0 } }, { 8, 0.5f, 8 }), s.add (floor));

        // Faceted dark panels behind.
        Material wall { { 0.030f, 0.031f, 0.036f }, 0, 0.45f, 0, 0.35f, 0.25f };
        const int w = s.add (wall);
        for (int i = -7; i <= 7; ++i)
            for (int j = 0; j < 4; ++j)
            {
                const float x = (float) i * 0.62f + (j & 1 ? 0.31f : 0.0f), y = 0.34f + (float) j * 0.62f, deep = 0.05f + 0.16f * hash (i, j, 2);
                const V tip { x + 0.24f * (hash (i, j, 3) - 0.5f), y + 0.24f * (hash (i, j, 4) - 0.5f), -1.9f + deep };
                const float e = 0.305f; const V c[4] { { x - e, y - e, -1.9f }, { x + e, y - e, -1.9f }, { x + e, y + e, -1.9f }, { x - e, y + e, -1.9f } };
                for (int k = 0; k < 4; ++k) { Triangle t; t.p[0] = c[k]; t.p[1] = c[(k + 1) & 3]; t.p[2] = tip; const V n = unit (cross (t.p[1] - t.p[0], t.p[2] - t.p[0])); t.n[0] = t.n[1] = t.n[2] = n; s.add (t, w); }
            }
        s.add (Block (Frame { { 0, 2, -1.99f } }, { 8, 3, 0.05f }), s.add ({ { 0.006f, 0.006f, 0.007f }, 0, 0.8f }));

        // Riser with a light under its edge.
        const int top = s.add ({ { 0.016f, 0.016f, 0.018f }, 0, 0.55f, 0, 0.35f, 0.3f });
        s.add (Block (Frame { { 0, 0.03f, -0.30f } }, { 1.86f, 0.03f, 0.95f }, 0.006f), top);
    }

    static constexpr float kFloor = 0.06f;   // the riser's top

    void tube (V a, V b, float r, int m, int id = 0)   { s.add (Capsule (a, b, r), m, id); }

    /** A drum: `c` is the centre of the top head. */
    void drum (V c, V up, float r, float h, int lugs, int piece, int shellMaterial, bool longLugs)
    {
        const auto f = Frame::along (c, up, 0.2f); const int id = 1 + piece;
        s.add (Lathe (f, { { r, -0.012f }, { r, -h + 0.012f } }, false), shellMaterial, id);
        s.add (Lathe (f, { { 0.0f, -0.0025f }, { r - 0.012f, -0.0025f }, { r - 0.003f, -0.006f }, { r + 0.003f, -0.016f } }, false), skin, kHead + piece);
        s.add (Lathe (f, { { 0.0f, -h }, { r, -h } }, false), skin, id);
        for (float y : { 0.0f, -h })   // a triple-flanged hoop
        {
            const float d = y == 0 ? 1.0f : -1.0f;
            s.add (Lathe (f, { { r + 0.001f, y + 0.006f * d }, { r + 0.004f, y + 0.0105f * d }, { r + 0.010f, y + 0.0105f * d }, { r + 0.0115f, y + 0.007f * d }, { r + 0.006f, y + 0.003f * d }, { r + 0.006f, y - 0.013f * d }, { r + 0.017f, y - 0.017f * d }, { r + 0.017f, y - 0.021f * d }, { r + 0.002f, y - 0.021f * d } }, true), hoop, id);
        }
        for (int i = 0; i < lugs; ++i)
        {
            const float a = 2 * kPi * ((float) i + 0.5f) / (float) lugs; const V out { std::sin (a), 0, std::cos (a) };
            tube (f.toWorld (out * (r + 0.013f) + V { 0, -0.004f, 0 }), f.toWorld (out * (r + 0.013f) + V { 0, -h + 0.004f, 0 }), 0.0030f, chrome, id);
            for (float y : { -0.010f, -h + 0.010f }) tube (f.toWorld (out * (r + 0.013f) + V { 0, y + 0.004f, 0 }), f.toWorld (out * (r + 0.013f) + V { 0, y - 0.004f, 0 }), 0.0062f, chrome, id);
            Frame l; l.y = f.y; l.z = f.dir (out); l.x = cross (l.y, l.z);
            auto lug = [&] (float y, float half) { l.o = f.toWorld (out * (r + 0.009f) + V { 0, y, 0 }); s.add (Block (l, { 0.0085f, half, 0.011f }, 0.006f), hoop, id); };
            if (longLugs) lug (-h * 0.5f, h * 0.5f - 0.036f); else { const float half = std::min (0.030f, h * 0.17f); lug (-0.040f - half, half); lug (-h + 0.040f + half, half); }
        }
    }

    void tripod (V top, V foot, float spread, float turn)
    {
        const V low { foot.x, kFloor + 0.05f, foot.z }, mid = low + V { 0, (top.y - low.y) * 0.55f, 0 };
        tube (low, mid, 0.0125f, chrome); tube (mid, { foot.x, top.y - 0.10f, foot.z }, 0.0095f, chrome);
        tube ({ foot.x, top.y - 0.10f, foot.z }, top, 0.0075f, chrome);
        for (V p : { mid, V { foot.x, top.y - 0.10f, foot.z }, low + V { 0, 0.22f, 0 } }) { s.add (Lathe (Frame { p }, { { 0.0f, 0.018f }, { 0.016f, 0.016f }, { 0.018f, 0 }, { 0.016f, -0.016f }, { 0.0f, -0.018f } }, true), nickel); tube (p, p + V { 0.034f, 0.004f, 0.012f }, 0.0055f, chrome); }
        for (int i = 0; i < 3; ++i)
        {
            const float a = turn + 2 * kPi * (float) i / 3; const V out { std::sin (a) * spread, 0, std::cos (a) * spread };
            tube (low + V { 0, 0.21f, 0 }, V { low.x, kFloor + 0.018f, low.z } + out, 0.0075f, chrome); tube (low, low + out * 0.55f + V { 0, 0.036f, 0 }, 0.0055f, chrome);
            tube (V { low.x, kFloor + 0.018f, low.z } + out * 0.96f, V { low.x, kFloor + 0.016f, low.z } + out * 1.06f, 0.0135f, rubber);
        }
    }

    static constexpr float kKicks = 0.315f;   // each side of the middle

    void bassDrum (float x, int kick)
    {
        // Its front head towards us.
        const float r = 0.285f, half = 0.22f; const V c { x, kFloor + r + 0.012f, 0.10f };
        auto f = Frame::along (c, { 0, 0, 1 });
        // Which way the picture lies on the head.
        markX = f.x.x < 0 ? 1.0f : -1.0f; markY = f.z.y > 0 ? 1.0f : -1.0f;
        if (std::abs (f.x.x) < 0.5f) { std::swap (f.x, f.z); f.z = cross (f.x, f.y); markX = f.x.x < 0 ? 1.0f : -1.0f; markY = f.z.y > 0 ? 1.0f : -1.0f; }
        s.add (Lathe (f, { { r - 0.004f, -half }, { r - 0.004f, half } }, false), shell, 1 + kick);
        s.add (Lathe (f, { { 0, half + 0.004f }, { r - 0.012f, half + 0.004f }, { r - 0.004f, half - 0.002f } }, false), front, kHead + kick);
        s.add (Lathe (f, { { 0, -half }, { r, -half } }, false), rubber, 1 + kick);
        for (float d : { -1.0f, 1.0f }) s.add (Lathe (f, { { r - 0.006f, d * (half + 0.006f) }, { r - 0.002f, d * (half + 0.018f) }, { r + 0.010f, d * (half + 0.019f) }, { r + 0.012f, d * (half + 0.010f) }, { r + 0.012f, d * (half - 0.018f) }, { r - 0.004f, d * (half - 0.022f) } }, false), metal ? black : shell, 1 + kick);
        for (int i = 0; i < 10; ++i)
        {
            const float a = 2 * kPi * ((float) i + 0.5f) / 10; const V out { std::sin (a), 0, std::cos (a) };
            tube (f.toWorld (out * (r + 0.022f) + V { 0, -half - 0.01f, 0 }), f.toWorld (out * (r + 0.022f) + V { 0, half + 0.022f, 0 }), 0.0038f, chrome, 1 + kick);
            tube (f.toWorld (out * (r + 0.022f) + V { 0, half + 0.022f, 0 }), f.toWorld (out * (r - 0.006f) + V { 0, half + 0.023f, 0 }), 0.0085f, hoop, 1 + kick);
            tube (f.toWorld (out * (r + 0.022f) + V { 0, half - 0.004f, 0 }), f.toWorld (out * (r + 0.022f) + V { 0, half + 0.022f, 0 }), 0.0095f, hoop, 1 + kick);
            Frame l; l.y = f.y; l.z = f.dir (out); l.x = cross (l.y, l.z);
            for (float y : { -0.10f, 0.10f }) { l.o = f.toWorld (out * (r + 0.010f) + V { 0, y, 0 }); s.add (Block (l, { 0.011f, 0.040f, 0.015f }, 0.008f), hoop, 1 + kick); }
        }
        for (float d : { -1.0f, 1.0f })   // spurs
        {
            const V a = c + V { d * (r + 0.004f) * 0.94f, -0.07f, 0.10f }, b { x + d * (r + (d * x < 0 ? 0.02f : 0.125f)), kFloor + 0.014f, 0.34f };
            tube (a, b, 0.0075f, chrome); tube (b, b + unit (b - a) * 0.004f, 0.0135f, rubber); s.add (Lathe (Frame::along (a, { d, 0, 0 }), { { 0, 0.016f }, { 0.024f, 0.012f }, { 0.026f, -0.012f } }, true), hoop, 1 + kick);
        }

        // The post the rack stands on.
        const V post { x, c.y + r, -0.10f };
        tube (post, post + V { 0, 0.20f, 0 }, 0.0145f, chrome); s.add (Lathe (Frame { post }, { { 0.030f, -0.004f }, { 0.030f, 0.012f }, { 0.018f, 0.020f } }, true), hoop);
        s.add (Block (Frame { post + V { 0, 0.19f, 0 } }, { 0.022f, 0.026f, 0.022f }, 0.006f), nickel);
    }
    void floorDrum (V low, float r, float h, int piece)
    {
        drum (low, unit (V { 0.03f, 1, 0.02f }), r, h, 8, piece, shell, false);
        for (float a : { 0.45f, 2.55f, 4.65f }) { const V o { std::sin (a) * (r + 0.023f), 0, std::cos (a) * (r + 0.023f) }; tube (V { low.x + o.x, low.y - 0.17f, low.z + o.z }, V { low.x + o.x, kFloor + 0.05f, low.z + o.z }, 0.0055f, chrome); tube (V { low.x + o.x, kFloor + 0.05f, low.z + o.z }, V { low.x + o.x * 1.08f, kFloor + 0.015f, low.z + o.z * 1.08f }, 0.012f, rubber); }
    }
    void snareDrum (V sn, float r, float h, int piece, int material, float spread)
    {
        drum (sn, unit (V { -0.03f, 1, 0.03f }), r, h, 10, piece, material, true);
        tripod ({ sn.x, sn.y - h - 0.05f, sn.z }, sn, spread, 0.5f);
        for (int i = 0; i < 3; ++i) { const float a = 0.5f + 2 * kPi * (float) i / 3; const V e { sn.x + std::sin (a) * (r - 0.006f), sn.y - h - 0.008f, sn.z + std::cos (a) * (r - 0.006f) }; tube ({ sn.x, sn.y - h - 0.05f, sn.z }, e, 0.006f, chrome); tube (e, e + V { 0, 0.016f, 0 }, 0.010f, rubber); }
    }
    void drums()
    {
        bassDrum (kKicks, kick); bassDrum (-kKicks, kick2);
        const float bar = kFloor + 0.297f + 0.285f + 0.19f;   // the rack across both
        tube ({ -kKicks - 0.10f, bar, -0.10f }, { kKicks + 0.14f, bar, -0.10f }, 0.0140f, chrome);

        drum ({ -0.355f, 0.905f, 0.05f }, unit (V { 0.05f, 1, 0.03f }), 0.166f, 0.205f, 6, midTom, shell, false);
        drum ({  0.015f, 0.915f, 0.04f }, unit (V { 0.00f, 1, 0.03f }), 0.147f, 0.180f, 6, highTom, shell, false);
        drum ({  0.350f, 0.925f, 0.04f }, unit (V { -0.05f, 1, 0.03f }), 0.128f, 0.160f, 6, smallTom, shell, false);
        for (float x : { -0.355f, 0.015f, 0.350f }) tube ({ x, bar, -0.10f }, { x, bar + 0.01f, 0.0f }, 0.0095f, chrome);

        floorDrum ({ -0.900f, 0.655f, 0.06f }, 0.205f, 0.40f, lowTom);
        floorDrum ({ -1.395f, 0.625f, 0.10f }, 0.240f, 0.44f, floorTom);
        snareDrum ({ 0.860f, 0.675f, 0.08f }, 0.178f, 0.150f, snare, metal ? nickel : chrome, 0.21f);
        snareDrum ({ 1.590f, 0.670f, 0.06f }, 0.160f, 0.190f, sideSnare, shell, 0.19f);
    }

    static std::vector<std::array<float, 2>> bow (float R, float cup, float rise, float from, float to)
    {
        std::vector<std::array<float, 2>> p;
        for (int i = 0; i <= 14; ++i)
        {
            const float r = from + (to - from) * (float) i / 14; float y = rise * (1 - (r / R) * (r / R));
            if (r < cup) { const float k = r / cup; y += rise * 0.95f * std::sqrt (std::max (0.0f, 1 - k * k * 0.98f)) ; } else y += rise * 0.95f * 0.14f * std::exp (-(r - cup) * 160);
            p.push_back ({ r, y });
        }
        return p;
    }
    void cymbal (V c, V up, float R, float cup, float rise, int piece, int cupPiece, bool turned, bool top = true)
    {
        const auto f = Frame::along (c, up);
        s.add (Lathe (f, bow (R, cup, rise, 0.006f, cup), true), bell, kHead + cupPiece);
        if (turned)
        {
            auto p = bow (R, cup, rise, cup, R * 0.76f); const float y = p.back()[1];
            p.push_back ({ R * 0.80f, y - 0.004f }); p.push_back ({ R * 0.85f, y + 0.003f }); p.push_back ({ R * 0.92f, y + 0.015f }); p.push_back ({ R, y + 0.034f });
            s.add (Lathe (f, p, true), bronze, kHead + piece);
        }
        else s.add (Lathe (f, bow (R, cup, rise, cup, R), true), bronze, kHead + piece);
        if (! top) return;
        const float y = rise * 1.9f;
        s.add (Lathe (f, { { 0, y + 0.012f }, { 0.017f, y + 0.012f }, { 0.018f, y }, { 0.017f, y - 0.006f } }, true), felt, kHead + piece);
        tube (f.toWorld ({ 0, y, 0 }), f.toWorld ({ 0, y + 0.040f, 0 }), 0.0038f, chrome, kHead + piece);
        tube (f.toWorld ({ -0.013f, y + 0.024f, 0 }), f.toWorld ({ 0.013f, y + 0.024f, 0 }), 0.0050f, chrome, kHead + piece);
    }

    /** What sizzles. */
    void rivets (V c, V up, float R, float rise, int piece)
    {
        const auto f = Frame::along (c, up);
        for (int i = 0; i < 8; ++i) { const float a = 2 * kPi * ((float) i + 0.5f) / 8, r = R * 0.86f, y = rise * (1 - 0.86f * 0.86f); s.add (Lathe (Frame::along (f.toWorld ({ std::sin (a) * r, y, std::cos (a) * r }), up), { { 0, 0.0040f }, { 0.0045f, 0.0030f }, { 0.0060f, 0 } }, true), chrome, kHead + piece); }
    }
    void cymbals()
    {
        auto boom = [&] (V c, V up, V foot)
        {
            const V joint { foot.x, c.y - 0.13f, foot.z };
            tripod (joint, foot, 0.27f, 0.3f); tube (joint - (c - unit (up) * 0.05f - joint) * 0.35f, c - unit (up) * 0.05f, 0.0070f, chrome); tube (c - unit (up) * 0.05f, c + unit (up) * 0.02f, 0.0045f, chrome);
        };
        const V cr { 0.83f, 1.255f, -0.16f }, cu = unit (V { -0.18f, 1, 0.22f }); boom (cr, cu, { 1.02f, 0, -0.46f }); cymbal (cr, cu, 0.225f, 0.055f, 0.022f, crash, crash, false);
        const V c2 { -0.72f, 1.285f, -0.26f }, u2 = unit (V { 0.12f, 1, 0.22f }); boom (c2, u2, { -0.66f, 0, -0.56f }); cymbal (c2, u2, 0.215f, 0.052f, 0.022f, crash2, crash2, false);
        const V c3 { 0.13f, 1.270f, -0.26f }, u3 = unit (V { 0.02f, 1, 0.24f }); boom (c3, u3, { 0.18f, 0, -0.58f }); cymbal (c3, u3, 0.225f, 0.055f, 0.022f, sizzleCrash, sizzleCrash, false); rivets (c3, u3, 0.225f, 0.022f, sizzleCrash);
        const V ri { -1.09f, 1.040f, -0.12f }, ru = unit (V { 0.14f, 1, 0.24f }); boom (ri, ru, { -1.16f, 0, -0.46f }); cymbal (ri, ru, 0.252f, 0.066f, 0.024f, ride, rideBell, false);
        const V r2 { -0.29f, 1.115f, -0.17f }, v2 = unit (V { 0.05f, 1, 0.24f }); boom (r2, v2, { -0.24f, 0, -0.54f }); cymbal (r2, v2, 0.222f, 0.060f, 0.022f, sizzleRide, sizzleRide, false); rivets (r2, v2, 0.222f, 0.022f, sizzleRide);
        const V ch { -1.53f, 1.255f, -0.16f }, cn = unit (V { 0.30f, 1, 0.28f }); boom (ch, cn, { -1.64f, 0, -0.44f }); cymbal (ch, cn, 0.222f, 0.050f, 0.022f, china, china, true);
        // Three thin cymbals on top of each other.
        const V st { 0.50f, 1.105f, -0.12f }, su = unit (V { -0.08f, 1, 0.24f }); boom (st, su, { 0.62f, 0, -0.50f });
        cymbal (st - su * 0.016f, su, 0.152f, 0.036f, 0.016f, stack, stack, true, false); cymbal (st - su * 0.007f, su, 0.142f, 0.036f, 0.016f, stack, stack, false, false); cymbal (st, su, 0.122f, 0.036f, 0.016f, stack, stack, true);

        const V hat { 1.24f, 0.905f, 0.02f };
        tripod ({ hat.x, hat.y - 0.03f, hat.z }, hat, 0.22f, 0.1f);
        cymbal (hat - V { 0, 0.004f, 0 }, { 0, -1, 0 }, 0.178f, 0.048f, 0.017f, openHat, openHat, false, false);
        cymbal (hat, unit (V { -0.03f, 1, 0.05f }), 0.178f, 0.048f, 0.017f, closedHat, closedHat, false);
        tube (hat, hat + V { 0, 0.15f, 0 }, 0.0032f, chrome, kHead + closedHat);
        // Its pedal.
        Frame p; const float t = 0.30f; p.y = { 0, std::cos (t), std::sin (t) * -1.0f }; p.z = { 0, std::sin (t), std::cos (t) }; p.o = { hat.x, kFloor + 0.062f, hat.z + 0.13f };
        s.add (Block (p, { 0.043f, 0.006f, 0.135f }, 0.004f), nickel, 1 + footHat);
        for (int i = -4; i <= 4; ++i) { Frame q = p; q.o = p.toWorld ({ 0, 0.008f, (float) i * 0.025f }); s.add (Block (q, { 0.036f, 0.003f, 0.006f }, 0.002f), rubber, 1 + footHat); }
        s.add (Block (Frame { { hat.x, kFloor + 0.006f, hat.z + 0.13f } }, { 0.05f, 0.006f, 0.15f }, 0.003f), black, 1 + footHat);
    }

    void light (V centre, V towards, float w, float h, V power, bool seen)
    {
        const V n = unit (towards - centre), u = unit (cross (V { 0, 1, 0.001f }, n)), v = cross (n, u);
        s.lamps.push_back ({ centre - u * (w * 0.5f) - v * (h * 0.5f), u * w, v * h, power, seen });
    }
    void lights()
    {
        const V cold = metal ? V { 0.80f, 0.90f, 1.0f } : V { 1.0f, 0.90f, 0.78f };
        const V left = metal ? V { 1.0f, 0.045f, 0.05f } : V { 1.0f, 0.32f, 0.06f }, right = metal ? V { 0.55f, 0.75f, 1.0f } : V { 0.10f, 0.42f, 1.0f };
        light ({ -0.7f, 3.0f, 1.5f }, { 0, 0.6f, 0 }, 1.7f, 0.8f, cold * 5.5f, false);
        light ({ 2.5f, 1.7f, 1.7f }, { 0, 0.6f, 0 }, 0.35f, 1.9f, cold * 6.5f, false);
        light ({ -1.5f, 1.1f, 3.4f }, { -0.2f, 0.5f, 0 }, 0.30f, 1.6f, cold * 5.0f, false);
        light ({ -2.5f, 1.3f, -0.7f }, { 0, 0.7f, 0 }, 0.45f, 2.0f, left * 22.0f, false);
        light ({ 2.4f, 1.5f, -1.1f }, { 0, 0.7f, 0 }, 0.35f, 2.0f, right * 16.0f, false);
        light ({ 0, 2.7f, -1.5f }, { 0, 0.6f, 0 }, 2.4f, 0.25f, cold * 9.0f, false);
        // Tubes on the wall, in the picture.
        for (float x : { -1.72f, -1.52f, 1.52f, 1.72f }) light ({ x, 0.98f, -1.62f }, { x * 0.8f, 0.98f, 4 }, 0.026f, 1.7f, (x < 0 ? left : right) * 15.0f + V { 0.9f, 0.9f, 0.9f }, true);
        light ({ 0, 0.030f, 0.655f }, { 0, 0.028f, 4 }, 3.2f, 0.009f, left * 9.0f + V { 0.4f, 0.4f, 0.4f }, true);
        s.sky = V { 0.010f, 0.011f, 0.014f };
    }
};

inline juce::Image composite (const juce::Image& base, const std::vector<juce::Image>& layers)
{
    auto all = base.convertedToFormat (juce::Image::ARGB); juce::Graphics g (all); for (auto& l : layers) g.drawImageAt (l, 0, 0); return all;
}

inline void renderKit (const juce::String& name, const juce::File& out, int samples, float scale)
{
    KitScene k (name == "metal");
    const Camera cam { { 0, 1.74f, 4.3f }, { 0.0f, 0.692f, 0 }, 0.918f };
    const int w = juce::roundToInt (1872 * scale), h = juce::roundToInt (1872 * scale * 0.365f);
    using P = KitScene;
    auto head = [] (int id, int piece) { return id == P::kHead + piece; };
    auto swings = [&] (int id) { return head (id, P::crash) || head (id, P::ride) || head (id, P::rideBell) || head (id, P::china) || head (id, P::closedHat)
                                     || head (id, P::crash2) || head (id, P::sizzleCrash) || head (id, P::sizzleRide) || head (id, P::stack); };
    juce::Image base; std::vector<juce::Image> cymbals;
    {
        Render r; r.run (k.s, cam, w, h, samples, [&] (int id) { return ! swings (id); });
        r.bloom (0.55f, { juce::jmax (1, (int) (5 * scale)), juce::jmax (1, (int) (18 * scale)), juce::jmax (1, (int) (60 * scale)) });
        base = r.picture (1, false); save (base, out.getChildFile ("kit-" + name + ".jpg"));
    }
    for (auto [piece, label] : { std::pair { P::sizzleCrash, "crash3" }, { P::crash2, "crash2" }, { P::crash, "crash" }, { P::china, "china" }, { P::sizzleRide, "ride2" }, { P::ride, "ride" }, { P::stack, "stack" }, { P::closedHat, "hat" } })
    {
        Render r; r.showLamps = false; r.run (k.s, cam, w, h, samples, [&, p = piece] (int i) { return head (i, p) || (p == P::ride && head (i, P::rideBell)); });
        cymbals.push_back (r.picture (1, true)); save (cymbals.back(), out.getChildFile ("kit-" + name + "-" + label + ".png"));
    }
    save (composite (base, cymbals), out.getChildFile ("preview-" + name + ".jpg"));
    if (name != "metal") return;   // both kits stand alike

    // The light a drum gives when it is hit, as brightness, and where each piece is.
    for (auto [piece, label] : { std::pair { P::kick, "kick" }, { P::snare, "snare" }, { P::lowTom, "low" }, { P::midTom, "mid" }, { P::highTom, "high" },
                                  { P::kick2, "kick2" }, { P::sideSnare, "snare2" }, { P::floorTom, "floor" }, { P::smallTom, "small" } })
    {
        Render r; r.showLamps = false; r.run (k.s, cam, w / 2, h / 2, samples, [&] (int id) { return ! swings (id); }, 1, P::kHead + piece);
        r.bloom (0.8f, { juce::jmax (1, (int) (4 * scale)), juce::jmax (1, (int) (14 * scale)), juce::jmax (1, (int) (40 * scale)) });
        save (r.brightness (0.9f), out.getChildFile (juce::String ("kit-glow-") + label + ".jpg"));
    }
    Render r; r.run (k.s, cam, w / 2, h / 2, 1, [] (int) { return true; });
    juce::Image map (juce::Image::RGB, r.w, r.h, true, juce::SoftwareImageType());
    for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) { const auto v = (juce::uint8) r.ids[(size_t) (y * r.w + x)]; map.setPixelAt (x, y, juce::Colour (v, v, v)); }
    save (map, out.getChildFile ("kit-map.png"));
}
}
