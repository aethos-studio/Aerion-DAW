#pragma once
#include <cmath>

/** Where the strings, frets, holes and skins of Feywind's instruments are, in a
    picture of kW x kH. Shared by the plugin, which plays and lights them, and by
    Tools/SuiteArt/Folk.h, which makes the pictures from the same measurements. */
namespace FolkShapes
{
constexpr float kW = 892, kH = 258;

/** Ten to the centimetre: a full-size violin, seen from the front, the scroll to the left. */
struct Fiddle
{
    static constexpr float mid = 146, nut = 300, body = 430, bodyEnd = 785, bridge = 625, boardEnd = 570, tail = 690;
    static constexpr int kStrings = 4, kMost = 24, kOpen[kStrings] = { 55, 62, 69, 76 };   // G at the bottom, as the audience sees it
    static float stringY (int s, float x)   { const float t = (x - nut) / (bridge - nut); return mid + (1.5f - (float) s) * (5.4f + 5.8f * (t < 0 ? 0 : t)); }
    static float stopX (int semitones)      { return nut + (bridge - nut) * (1 - std::pow (2.0f, -(float) semitones / 12)); }
};

/** Whistles in D: six holes. */
struct Whistle
{
    static constexpr int kHoles = 6;
    float left, window, right, mid, radius;    // the tube, and the window that makes the sound
    float hole[kHoles], size[kHoles];          // from the mouthpiece down
    int lowest;
};
constexpr Whistle kTin { 40, 135, 846, 140, 17.0f, { 432, 488, 542, 620, 674, 734 }, { 7.6f, 8.6f, 7.8f, 8.2f, 9.2f, 6.8f }, 74 };
constexpr Whistle kLow { 34, 118, 858, 140, 15.0f, { 430, 482, 536, 618, 676, 738 }, { 5.8f, 6.6f, 6.4f, 6.4f, 7.4f, 5.2f }, 62 };
/** Which holes are covered for each semitone above the lowest note: x covered, h half, o open. */
constexpr const char* kFingers[12] = { "xxxxxx", "xxxxxh", "xxxxxo", "xxxxho", "xxxxoo", "xxxooo", "xxhooo", "xxoooo", "xhoooo", "xooooo", "oxxooo", "oooooo" };
constexpr int kHoleNotes[Whistle::kHoles + 1] = { 11, 9, 7, 5, 4, 2, 0 };   // with this many covered, from the top

/** A concert flute: its eight large cups, and the note that sounds when all down to this one are shut. */
struct Flute
{
    static constexpr float left = 34, right = 858, mid = 142, radius = 11.8f, lip = 178, joint = 292, foot = 742;
    static constexpr int kCups = 8;
    static constexpr float cup[kCups] = { 392, 440, 484, 556, 598, 640, 772, 806 };
    static constexpr int note[kCups] = { 71, 69, 67, 65, 64, 62, 61, 60 };
};

/** The chanter of the Highland pipes: seven holes in front. */
struct Pipes
{
    static constexpr float topX = 268, topY = 176, endX = 44, endY = 214;
    static constexpr int kHoles = 7;
    static constexpr float along[kHoles] = { 0.24f, 0.33f, 0.42f, 0.51f, 0.60f, 0.69f, 0.79f };
    static constexpr int note[kHoles + 1] = { 79, 78, 76, 74, 73, 71, 69, 67 };   // with this many covered, from the top
};

/** A mountain dulcimer: three strings over a fretboard with the frets of a scale. */
struct Dulcimer
{
    static constexpr float mid = 136, nut = 158, bridge = 790, body = 176, bodyEnd = 838;
    static constexpr int kStrings = 3, kFrets = 14, kOpen[kStrings] = { 50, 57, 62 }, kSteps[kFrets + 1] = { 0, 2, 4, 5, 7, 9, 10, 12, 14, 16, 17, 19, 21, 22, 24 };
    static float stringY (int s)       { return mid + (1.0f - (float) s) * 10.0f; }
    static float fretX (int f)         { return nut + (bridge - nut) * (1 - std::pow (2.0f, -(float) kSteps[f] / 12)); }
};

/** A concert zither: five strings over the frets, nearest to the player, and the open ones above them. */
struct Zither
{
    static constexpr float left = 196, right = 676;
    static constexpr int kOpen = 24;
    static float stringY (int s)       { return 188.0f - 5.9f * (float) s; }   // 0 = the highest, next to the frets
    static float startX (int s)        { return left + 10 + 0.35f * (float) s; }
    static float endX (int s)          { return right - 12 - 2.6f * (float) s; }
};

/** A large and a small frame drum. */
struct Drum { float x, y, radius; };
constexpr Drum kDrums[2] { { 300, 132, 112 }, { 590, 146, 82 } };
constexpr float kDamped = 0.62f, kHand = 0.28f;   // closer to the middle than this
}
