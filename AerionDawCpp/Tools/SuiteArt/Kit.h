#pragma once
#include "Tracer.h"

namespace Art
{
void save (const juce::Image&, const juce::File&);

/** The drum kit as the drummer sees it: +z is the drummer's side, +x their right. Ids: 1 + piece as numbered in Devices::Drums,
    and 40 + piece for what lights up when the drum is hit. 0 is the stage. */
struct KitScene
{
    enum Piece { kick, snare, clap, closedHat, openHat, lowTom, highTom, crash, ride, china, midTom, rideBell, sideStick, footHat, rimshot,
                 kick2, sideSnare, floorTom, smallTom, looseHat, crash2, stack, sizzleRide, sizzleCrash, rideEdge };
    static constexpr int kHead = 40;
    Scene s;
    bool metal;
    juce::Image logo, emblem;
    int chrome, black, rubber, felt, skin, front, shell, bronze, bell, hoop, nickel, wing;

    static float bump (float r, float scale, float amount)   { return (hash ((int) std::floor (r * scale), 5) - 0.5f) * amount; }

    explicit KitScene (bool isMetal) : metal (isMetal)
    {
        logo = juce::Image (juce::Image::ARGB, 1024, 1024, true, juce::SoftwareImageType());
        {
            juce::Graphics g (logo); g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (112.0f, juce::Font::bold)).withExtraKerningFactor (0.30f));
            g.drawText ("AETHERIS", 0, 452, 1054, 120, juce::Justification::centred);
            g.fillRect (222, 600, 580, 5);
        }
        // The suite's emblem over the name, in its own colours.
        emblem = juce::Image (juce::Image::ARGB, 1024, 1024, true, juce::SoftwareImageType());
        {
            const auto from = juce::ImageFileFormat::loadFrom (juce::File (AERION_SUITE_PICTURES).getChildFile ("suite-emblem.png"));
            jassert (from.isValid());
            juce::Graphics g (emblem); g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (from, { 322, 68, 380, 380 });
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

        Material kickHead { metal ? V { 0.014f, 0.014f, 0.016f } : V { 0.52f, 0.51f, 0.48f }, 0, 0.36f, 0, metal ? 0.5f : 0.15f, 0.15f };
        kickHead.glow = { 2.2f, 2.2f, 2.2f };
        kickHead.detail = [this] (Material& m, V& n, const Hit& h, V)
        {
            const float k = 1024 / 0.34f, x = 512 - h.local.x * k * markX, y = 512 - (h.local.z * markY - 0.135f) * k;   // over the beater
            const float a = x >= 0 && y >= 0 && x < 1023 && y < 1023 ? logo.getPixelAt ((int) x, (int) y).getFloatAlpha() : 0.0f;
            const float worn = std::exp (-(h.local.x * h.local.x + h.local.z * h.local.z) / 0.0016f) * fbm (h.local.x * 50, h.local.z * 50);
            m.colour = mix (m.colour * (1 - 0.5f * worn), metal ? V { 0.62f, 0.64f, 0.66f } : V { 0.05f, 0.05f, 0.055f }, a);
            if (x >= 0 && y >= 0 && x < 1023 && y < 1023)
            {
                const auto e = emblem.getPixelAt ((int) x, (int) y); auto lin = [this] (float v) { return std::pow (v, 2.2f) * (metal ? 1.3f : 0.8f); };
                m.colour = mix (m.colour, V { lin (e.getFloatRed()), lin (e.getFloatGreen()), lin (e.getFloatBlue()) }, e.getFloatAlpha());
            }
            m.glow = m.glow * 0.8f;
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
        s.add (Block (Frame { { 0, 0.03f, 0.35f } }, { 2.05f, 0.03f, 1.45f }, 0.006f), top);
    }

    static constexpr float kFloor = 0.06f;   // the riser's top
    static constexpr float kRackZ = -0.24f;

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

    static constexpr float kKicks = 0.315f, kKickZ = -0.14f;   // each side of the middle

    void bassDrum (float x, int kick)
    {
        // The head the beater hits is towards us.
        const float r = 0.285f, half = 0.22f; const V c { x, kFloor + r + 0.012f, kKickZ };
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
            const V a = c + V { d * (r + 0.004f) * 0.94f, -0.07f, -0.10f }, b { x + d * (r + (d * x < 0 ? 0.02f : 0.125f)), kFloor + 0.014f, kKickZ - 0.26f };
            tube (a, b, 0.0075f, chrome); tube (b, b + unit (b - a) * 0.004f, 0.0135f, rubber); s.add (Lathe (Frame::along (a, { d, 0, 0 }), { { 0, 0.016f }, { 0.024f, 0.012f }, { 0.026f, -0.012f } }, true), hoop, 1 + kick);
        }

        // The post the rack stands on.
        const V post { x, c.y + r, kRackZ };
        tube (post, post + V { 0, 0.20f, 0 }, 0.0145f, chrome); s.add (Lathe (Frame { post }, { { 0.030f, -0.004f }, { 0.030f, 0.012f }, { 0.018f, 0.020f } }, true), hoop);
        s.add (Block (Frame { post + V { 0, 0.19f, 0 } }, { 0.022f, 0.026f, 0.022f }, 0.006f), nickel);
    }
    /** A foot board, with its heel towards us. */
    void footBoard (V o, float half, int id)
    {
        Frame p; const float t = 0.30f; p.y = { 0, std::cos (t), -std::sin (t) * -1.0f }; p.z = { 0, -std::sin (t), std::cos (t) }; p.o = o;
        s.add (Block (p, { 0.043f, 0.006f, half }, 0.004f), nickel, id);
        for (int i = -4; i <= 4; ++i) { Frame q = p; q.o = p.toWorld ({ 0, 0.008f, (float) i * half * 0.185f }); s.add (Block (q, { 0.036f, 0.003f, 0.006f }, 0.002f), rubber, id); }
        s.add (Block (Frame { { o.x, kFloor + 0.006f, o.z } }, { 0.05f, 0.006f, half + 0.02f }, 0.003f), black, id);
    }
    void kickPedal (float x, int kick)
    {
        const float z = kKickZ + 0.22f + 0.085f; const int id = 1 + kick;
        footBoard ({ x, kFloor + 0.066f, z + 0.15f }, 0.145f, id);
        for (float d : { -1.0f, 1.0f }) tube ({ x + d * 0.062f, kFloor + 0.01f, z }, { x + d * 0.055f, kFloor + 0.205f, z }, 0.0085f, chrome, id);
        tube ({ x - 0.075f, kFloor + 0.200f, z }, { x + 0.075f, kFloor + 0.200f, z }, 0.0080f, chrome, id);
        s.add (Lathe (Frame::along ({ x, kFloor + 0.200f, z }, { 1, 0, 0 }), { { 0, 0.012f }, { 0.030f, 0.012f }, { 0.030f, -0.012f }, { 0, -0.012f } }, true), nickel, id);
        tube ({ x, kFloor + 0.170f, z + 0.028f }, { x, kFloor + 0.105f, z + 0.030f }, 0.0055f, nickel, id);   // the chain
        const V tip { x, kFloor + 0.335f, z - 0.020f };
        tube ({ x, kFloor + 0.200f, z }, tip, 0.0042f, chrome, id);
        s.add (Lathe (Frame::along (tip, { 0, 0, -1 }), { { 0, 0.030f }, { 0.020f, 0.028f }, { 0.026f, 0.018f }, { 0.026f, -0.016f }, { 0.018f, -0.024f }, { 0, -0.026f } }, true), metal ? rubber : skin, id);
    }
    void stool (V top)
    {
        const int seat = s.add ({ { 0.014f, 0.014f, 0.016f }, 0, 0.45f, 0, 0.3f, 0.35f });
        s.add (Lathe (Frame { top }, { { 0, 0 }, { 0.120f, -0.002f }, { 0.155f, -0.012f }, { 0.170f, -0.034f }, { 0.168f, -0.062f }, { 0.150f, -0.074f }, { 0, -0.076f } }, true), seat);
        s.add (Lathe (Frame { top }, { { 0.168f, -0.030f }, { 0.1735f, -0.034f }, { 0.168f, -0.038f } }, true), nickel);
        tripod (top - V { 0, 0.08f, 0 }, top, 0.24f, 0.9f);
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
        for (auto [x, piece] : { std::pair { kKicks, (int) kick }, { -kKicks, (int) kick2 } }) { bassDrum (x, piece); kickPedal (x, piece); }
        const float bar = kFloor + 0.297f + 0.285f + 0.19f;   // the rack across both
        tube ({ -kKicks - 0.10f, bar, kRackZ }, { kKicks + 0.14f, bar, kRackZ }, 0.0140f, chrome);

        // From the left: high to low.
        const V tilt { 0, 1, 0.34f };
        drum ({ -0.350f, 0.945f, -0.04f }, unit (tilt + V {  0.06f, 0, 0 }), 0.128f, 0.160f, 6, smallTom, shell, false);
        drum ({ -0.020f, 0.940f, -0.05f }, unit (tilt),                      0.147f, 0.180f, 6, highTom, shell, false);
        drum ({  0.350f, 0.930f, -0.04f }, unit (tilt + V { -0.06f, 0, 0 }), 0.166f, 0.205f, 6, midTom, shell, false);
        for (float x : { -0.350f, -0.020f, 0.350f }) tube ({ x, bar, kRackZ }, { x, bar + 0.01f, -0.12f }, 0.0095f, chrome);

        floorDrum ({ 0.830f, 0.640f, 0.36f }, 0.205f, 0.40f, lowTom);
        floorDrum ({ 1.300f, 0.615f, 0.28f }, 0.240f, 0.44f, floorTom);
        snareDrum ({ -0.560f, 0.660f, 0.46f }, 0.178f, 0.150f, snare, metal ? nickel : chrome, 0.21f);
        snareDrum ({ -1.330f, 0.660f, 0.42f }, 0.160f, 0.190f, sideSnare, shell, 0.19f);
        stool ({ 0.0f, 0.47f, 0.80f });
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
        auto one = [&] (V c, V up, V foot, float R, float cup, float rise, int piece, int cupPiece, bool turned = false) { up = unit (up); boom (c, up, foot); cymbal (c, up, R, cup, rise, piece, cupPiece, turned); };
        one ({ -0.760f, 1.190f, -0.16f }, { 0.16f, 1, 0.34f }, { -0.98f, 0, -0.50f }, 0.225f, 0.055f, 0.022f, crash, crash);
        one ({  0.690f, 1.225f, -0.24f }, { -0.10f, 1, 0.32f }, { 0.76f, 0, -0.62f }, 0.215f, 0.052f, 0.022f, crash2, crash2);
        const V c3 { -0.260f, 1.205f, -0.33f }, u3 = unit (V { 0.04f, 1, 0.32f }); one (c3, u3, { -0.30f, 0, -0.68f }, 0.225f, 0.055f, 0.022f, sizzleCrash, sizzleCrash); rivets (c3, u3, 0.225f, 0.022f, sizzleCrash);
        one ({  1.060f, 0.975f, -0.04f }, { -0.16f, 1, 0.26f }, { 1.14f, 0, -0.48f }, 0.252f, 0.066f, 0.024f, ride, rideBell);
        const V r2 { 0.215f, 1.165f, -0.33f }, v2 = unit (V { -0.03f, 1, 0.32f }); one (r2, v2, { 0.18f, 0, -0.70f }, 0.222f, 0.060f, 0.022f, sizzleRide, sizzleRide); rivets (r2, v2, 0.222f, 0.022f, sizzleRide);
        one ({  1.470f, 1.180f, -0.14f }, { -0.30f, 1, 0.32f }, { 1.66f, 0, -0.48f }, 0.222f, 0.050f, 0.022f, china, china, true);
        // Three thin cymbals on top of each other.
        const V st { -1.290f, 1.060f, -0.06f }, su = unit (V { 0.16f, 1, 0.32f }); boom (st, su, { -1.46f, 0, -0.46f });
        cymbal (st - su * 0.016f, su, 0.152f, 0.036f, 0.016f, stack, stack, true, false); cymbal (st - su * 0.007f, su, 0.142f, 0.036f, 0.016f, stack, stack, false, false); cymbal (st, su, 0.122f, 0.036f, 0.016f, stack, stack, true);

        const V hat { -0.945f, 0.880f, 0.30f };
        tripod ({ hat.x, hat.y - 0.03f, hat.z }, hat, 0.22f, 0.1f);
        cymbal (hat - V { 0, 0.004f, 0 }, { 0, -1, 0 }, 0.178f, 0.048f, 0.017f, openHat, openHat, false, false);
        cymbal (hat, unit (V { -0.03f, 1, 0.05f }), 0.178f, 0.048f, 0.017f, closedHat, closedHat, false);
        tube (hat, hat + V { 0, 0.15f, 0 }, 0.0032f, chrome, kHead + closedHat);
        footBoard ({ hat.x, kFloor + 0.062f, hat.z + 0.13f }, 0.135f, 1 + footHat);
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
        light ({ 0.0f, 0.9f, 3.6f }, { 0, 0.35f, 0 }, 1.6f, 0.5f, cold * 6.0f, false);   // on the bass drums
        light ({ -2.5f, 1.3f, -0.7f }, { 0, 0.7f, 0 }, 0.45f, 2.0f, left * 22.0f, false);
        light ({ 2.4f, 1.5f, -1.1f }, { 0, 0.7f, 0 }, 0.35f, 2.0f, right * 16.0f, false);
        light ({ 0, 2.7f, -1.5f }, { 0, 0.6f, 0 }, 2.4f, 0.25f, cold * 9.0f, false);
        // Tubes on the wall, in the picture.
        for (float x : { -1.72f, -1.52f, 1.52f, 1.72f }) light ({ x, 0.98f, -1.62f }, { x * 0.8f, 0.98f, 4 }, 0.026f, 1.7f, (x < 0 ? left : right) * 15.0f + V { 0.9f, 0.9f, 0.9f }, true);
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
    const Camera cam { { 0, 2.12f, 2.70f }, { 0.0f, 0.697f, 0.02f }, 1.33f };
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
