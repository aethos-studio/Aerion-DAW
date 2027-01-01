#include "Riffs.h"

namespace Devices::Riffs
{
namespace
{
    /*  Drums: "k x...x...; s ....X...". One line per drum: its letter, then the
        steps. A bar is a run of steps of any length, spread evenly over the bar
        (16 = sixteenths, 12 = triplets, 32 = thirty-seconds); "/" starts the next
        bar, and a line with fewer bars starts again. "_" is a bar of silence.
            k kick  s snare  r rimshot  i side stick  l clap
            h closed hat  o open hat  p foot hat
            c crash  d ride  b ride bell  n china   1 2 3 toms, high to low
            5 6 7 war drums, low to high  8 war rim  9 thunder
            X hard  x normal  m softer  g ghost note

        Bass and synth: steps with spaces between them, in semitones above the
        root. "." is a rest, "-" holds the note, "+" stacks notes, "!" is an
        accent and "'" a short, quiet note.  */
    struct Drum { const char* style; const char* name; int bpm; const char* lanes; double beats = 4; float swing = 0; int bars = 4; };
    struct Tune { const char* instrument; const char* style; const char* name; int bpm; int root; const char* steps; double beats = 4; float swing = 0; int bars = 4; };

    const Drum kDrums[] =
    {
        { "Rock", "Straight Verse",      118, "h x.m.x.m.x.m.x.m.; k X.......X.......; s ....X.......X..." },
        { "Rock", "Driving Verse",       126, "h X.m.X.m.X.m.X.m.; k X.....x.X.......; s ....X..g.g..X..." },
        { "Rock", "Ghosted Pocket",      104, "h x.m.x.m.x.m.x.m.; k X......x..X.....; s ....X..g.g..X..g" },
        { "Rock", "Big Chorus",          122, "c X/_/_/_; o x...x...x...x.../X...x...x...x...; k X.....x.X.x.....; s ....X.......X..." },
        { "Rock", "Ride Chorus",         124, "c X/_/_/_; d x.m.x.m.x.m.x.m.; k X..x....X.x.....; s ....X.......X..." },
        { "Rock", "Tom Verse",           112, "3 X.x.x.x.X.x.x.x.; 2 ............x.x./_; k X...x...X...x...; s ....X.......X..." },
        { "Rock", "Half-Time Bridge",    128, "d x...x...x...x...; k X.....x.........; s ........X......." },
        { "Rock", "Four on the Snare",   138, "c X/_/_/_; h x.x.x.x.x.x.x.x.; k X...X...X...X...; s X...X...X...X..." },
        { "Rock", "Shuffle",             116, "h x.mx.mx.mx.m; k X....xX....x; s ...X.....X.." },
        { "Rock", "Slow Six",             64, "h x.m.x.x.m.x.; k X.......x...; s ......X.....; c X/_/_/_", 3 },

        { "Punk", "Fast Eights",         184, "h X.x.X.x.X.x.X.x.; k X.....x.X.......; s ....X.......X..." },
        { "Punk", "D-Beat",              176, "o X.x.X.x.X.x.X.x.; k X..x..x.X..x..x.; s ....X.......X..." },
        { "Punk", "Skate Beat",          196, "h X.x.X.x.X.x.X.x.; k X...x.x...x.x...; s ..X...X...X...X." },
        { "Punk", "Ride It Out",         190, "c X/_/_/_; d X.x.X.x.X.x.X.x.; k X.....x.X.x.....; s ....X.......X..." },
        { "Punk", "Floor Tom Stomp",     168, "3 X.x.X.x.X.x.X.x.; k X...X...X...X...; s ....X.......X..x" },
        { "Punk", "Half-Time Singalong", 172, "c X/_; o x...x...x...x...; k X.....x...x.....; s ........X......." },

        { "War Drums", "March to the Gates",   84, "9 X/_/_/_; 5 ....x...X...x.m./x...x...X...x.m.; 8 ..m...m...m...mm" },
        { "War Drums", "Shield Wall",          96, "5 X.....X...X...../X.....X...X.x.x.; 6 ............x.x./_; 8 ....x.......x...; 9 X/_/_/_" },
        { "War Drums", "Rolling Thunder",      72, "9 X......./_; 5 ......x.X......./x.....x.X.......; 6 ..........x.x.../..........x.m.x.; 7 _/..............x." },
        { "War Drums", "Riders in the Valley", 120, "5 X..x..X..x../X..x..X.....; 6 ............/.........x..; 7 ............/..........xx; 8 .m..m..m..m." },
        { "War Drums", "Siege",                 64, "9 X......./_; 5 ....X...x.X...../X...x...X.......; 6 _/..........x.x...; 7 _/............x.xX" },
        { "War Drums", "Before the Storm",      60, "5 m.......g......./m.......g...m...; 8 _/............g.g." },
        { "War Drums", "War Kit",               92, "9 X/_/_/_; 5 ......X...x...../......X...x.X...; 6 _/............x.x.; k X.....x...x.....; s ........X......." },
        { "Metal", "Gallop",             140, "h X...X...X...X...; k X.xxX.xxX.xxX.xx; s ....X.......X..." },
        { "Metal", "Double Kick Drive",  150, "c X/_/_/_; d X...X...X...X...; k xxxxxxxxxxxxxxxx; s ....X.......X..." },
        { "Metal", "Heavy Verse",        128, "o X...x...X...x...; k X..x..x.X.x.....; s ....X.......X..." },
        { "Metal", "Bell Pattern",       144, "b X..X..X..X..X.X.; k X.x.X.x.X.x.X.x.; s ....X.......X..." },
        { "Metal", "Thrash",             200, "h X.x.X.x.X.x.X.x.; k X...X...X...X...; s ..X...X...X...X." },
        { "Metal", "Triplet Feet",       132, "c X/_/_/_; d X..X..X..X..; k xxxxxxxxxxxx; s ...X.....X.." },
        { "Metal", "Slow Grind",          92, "n X...X...X...X...; k X..xx..xX.xx..x.; s ........X......." },
        { "Metal", "Seven Eight",        136, "h X.x.X.x.X.x.x.; k X..x..x.X..x..; s ....X.......X.", 3.5, 0, 8 },

        { "Metalcore", "Breakdown Open",     140, "n X...X...X...X...; k X..X..X...X..X..; s ........X......." },
        { "Metalcore", "Breakdown Chug",     135, "n X...X...X...X...; k X.XX..X.XX..X.X./X.XX..X.X..XX.XX; s ........X......." },
        { "Metalcore", "Breakdown Syncopated", 130, "c X.......X......./_; n X...X...X...X...; k XX..X..XX..X..X./X..XX..X.XX...X.; s ........X......./........X......X" },
        { "Metalcore", "Slam Half-Time",     110, "n X.......X.......; k X.....XXX.X.....; s ........X......." },
        { "Metalcore", "Two-Step",           170, "h X.x.X.x.X.x.X.x.; k X.....x...x.....; s ....X.......X..." },
        { "Metalcore", "Melodic Chorus",     160, "c X/_/_/_; o X...X...X...X...; k X.x...x.X.x.x.x.; s ....X.......X..." },
        { "Metalcore", "Running Verse",      165, "d X...X...X...X...; k X.xxx.x.X.xxx.xx; s ....X.......X..." },
        { "Metalcore", "Build on the Toms",  140, "3 X.x.X.x.X.x.X.x.; 2 _/_/X.x.X.x.X.x.X.x.; s _/_/_/X.X.X.X.XXXXXXXX; k X...X...X...X..." },

        { "Big Kit", "Sloshy Hats",         152, "w X.x.X.x.X.x.X.x.; k X..x..X.X.x.....; s ....X.......X...; c X.............../_" },
        { "Big Kit", "Crash the Ride",      168, "q X...X...X...X...; k X.x...x.X.xx..x.; s ....X.......X...; e X/_/_/_" },
        { "Big Kit", "Stack Breakdown",     132, "t X...X...X...X...; k X..XX.X...X.XX..; s ........X.......; e X/_" },
        { "Big Kit", "Two Crashes",         176, "c X.......X.......; e ....X.......X...; k X.x.X.x.X.x.X.x.; s ....X.......X..." },
        { "Big Kit", "Ghosts and Cannons",  104, "h x.m.x.m.x.m.x.m.; k X.....x..X......; s ..g.X..g.g..X.gg; t ..............x." },
        { "Big Kit", "Around Five Toms",    144, "0 XXXX............; 1 ....XXX.........; 2 .......XXX......; 3 ..........XXX...; 4 .............XXX; k X...X...X...X...; c X..............." },
        { "Big Kit", "Floor Tom March",     118, "4 X.x.X.x.X.xxX.x.; 3 X...X...X...X...; k X...X...X...X...; s ....X.......X...; z X/_/_/_" },
        { "Big Kit", "Stops and Slams",     126, "e X.....X...X.....; z X.....X...X.....; k X.....X...X..xxx; s X.....X...X....." },

        { "Blast Beats", "Traditional",  210, "d X.X.X.X.X.X.X.X.; k X.X.X.X.X.X.X.X.; s .X.X.X.X.X.X.X.X" },
        { "Blast Beats", "Hammer",       200, "h X.X.X.X.X.X.X.X.; k X.X.X.X.X.X.X.X.; s X.X.X.X.X.X.X.X." },
        { "Blast Beats", "Bomb",         220, "n X...X...X...X...; k xxxxxxxxxxxxxxxx; s X...X...X...X..." },
        { "Blast Beats", "Gravity",      190, "c X/_/_/_; d X...X...X...X...; k xxxxxxxxxxxxxxxx; s x.xxx.xxx.xxx.xx" },
        { "Blast Beats", "Push and Pull", 205, "d X.X.X.X.X.X.X.X.; k X.X.X.X.xxxxxxxx; s .X.X.X.X....X..." },
        { "Blast Beats", "Black Wall",   180, "c X...X...X...X...; k xxxxxxxxxxxxxxxx; s ..X...X...X...X." },

        { "Doom", "Funeral",              58, "c X.......x.......; k X.....x.........; s ........X......." },
        { "Doom", "Sludge Groove",        72, "o X...x...X...x...; k X..x....X.x.....; s ....X.......X..." },
        { "Doom", "Swampy Triplets",      66, "d x.mx.mx.mx.m; k X....x..x...; s ...X.....X.." },
        { "Doom", "Toms of Stone",        62, "3 X...x...X...x...; 2 ......x......x../_; k X.......X.......; s ........X......." },

        { "Funk", "One Drop Pocket",      98, "h x.mxx.m.x.mxx.m.; k X..x......x..x..; s ....X..g.g..X..g" },
        { "Funk", "Sixteenth Hats",      104, "h xmmmxmmmxmmmxmmm; k X..x..x...x.....; s ....X..g.gg.X..g" },
        { "Funk", "Open Lift",           108, "h x.x.x.x.x.x.x...; o ..............x.; k X.x.......x..x..; s ....X..g.g..X..." },
        { "Funk", "Syncopated Snare",     96, "h x.x.x.x.x.x.x.x.; k X.x...x...x..x../X.x...x...x.....; s ....X..g.g....X./....X..g.g..X..g" },
        { "Funk", "Side Stick Groove",    92, "h x.m.x.m.x.m.x.m.; k X......x..X.....; i ....x.......x..x" },

        { "Blues & Jazz", "Swing Ride",  140, "d x..x.mx..x.m; p ...x.....x..; k g..g..g..g..; s ........g.../.....g......" },
        { "Blues & Jazz", "Slow Blues",   62, "h xmmxmmxmmxmm; k X....xX.....; s ...X.....X.." },
        { "Blues & Jazz", "Jazz Waltz",  150, "d x..x.mx.m; p ...x.....; k m......../_; s _/.....g..g", 3 },
        { "Blues & Jazz", "Bossa",       128, "h x.x.x.x.x.x.x.x.; k x..xx..xx..xx..x; i x..x..x...x..x../..x.x...x..x..x." },
        { "Blues & Jazz", "Texas Shuffle", 122, "d x.xx.xx.xx.x; k X..x..X..x..; s g.gX.gg.gX.g" },

        { "Hip-Hop", "Boom Bap",          90, "h x.x.x.x.x.x.x.x.; k X..x....x.x.....; s ....X.......X...", 4, 0.28f },
        { "Hip-Hop", "Dusty",             86, "h x.m.x.mxx.m.x.m.; k X......x..xx....; s ....X.......X..g", 4, 0.34f },
        { "Hip-Hop", "Laid Back",         78, "h x.x.x.x.x.x.x.x.; o ......x........./_; k X.x.......xx..../X.x....x..x.....; s ....X.......X...", 4, 0.30f },
        { "Hip-Hop", "Head Nod",          94, "h x.x.x.x.x.x.x.x.; k X.x....x..x.....; s ....X.......X...; l ....x.......x...", 4, 0.22f },

        { "Trap", "Rolling Hats",        140, "h x...x...x...x...x...x...x.x.x.x./x...x...x.x.x.x.x...x...xxxxxxxx; k X.....x...x...../X..x......x.....; l ........X......." },
        { "Trap", "Triplet Hats",        144, "h x.x.x.x.x.x.x.x./xxxxxxxxxxxx; k X......x..x...../X.....x....x....; s ........X......." },
        { "Trap", "Dark Bounce",         132, "h x.xx.xx.x.xx.xx.; o ..............x./_; k X..x..x........./X.....x..x......; l ........X......." },
        { "Trap", "Drill Slide",         142, "h x..x..x.x..x..x.; k X.......x..x..../X..x......x.....; s ......X......X../......X.......X." },

        { "House", "Four to the Floor",  124, "k X...X...X...X...; o ..x...x...x...x.; l ....X.......X..." },
        { "House", "Deep",               121, "k X...X...X...X...; h x.mxx.mxx.mxx.mx; o ..x...x...x...x.; i ......x..x....x.; l ....x.......x...", 4, 0.16f },
        { "House", "Garage Swing",       132, "k X.........x...../X.....x...x.....; h x.xxx.xxx.xxx.xx; o ..x...x...x...x.; s ....X.......X...", 4, 0.30f },
        { "Techno", "Warehouse",         134, "k X...X...X...X...; h ..x...x...x...x.; d x.x.x.x.x.x.x.x./_; l _/............x..." },
        { "Techno", "Peak Time",         138, "k X...X...X...X...; o ..X...X...X...X.; h xmmmxmmmxmmmxmmm; l ....X.......X..." },
        { "Techno", "Broken",            130, "k X..x..x...x..x..; h ..x...x...x...x.; r ....x.......x..x; l ....X.......X..." },
        { "Drum & Bass", "Two-Step",     174, "h x.x.x.x.x.x.x.x.; k X.........x.....; s ....X.......X..." },
        { "Drum & Bass", "Chopped Break", 170, "d x.x.x.x.x.x.x.x.; k X.x.......xx..../X.x.......x.....; s ....X..g.g..X..g/....X..g.g....X." },
        { "Drum & Bass", "Half-Time",    172, "h x.xxx.xxx.xxx.xx; k X.....x...x...../X..x............; s ........X......." },
        { "Latin & Reggae", "One Drop",   76, "h x.mx.mx.mx.m; k ......X.....; i ......X....." },
        { "Latin & Reggae", "Steppers",   78, "h x.m.x.m.x.m.x.m.; k X...X...X...X...; i ........X..x...." },
        { "Latin & Reggae", "Reggaeton",  95, "k X...X...X...X...; s ...x..x....x..x.; h x.x.x.x.x.x.x.x." },
        { "Latin & Reggae", "Samba",     104, "h x.xxx.xxx.xxx.xx; k X..xX..xX..xX..x; i x.x..x.x.x..x.x.; p ....x.......x..." },

        // One-bar endings and starts.
        { "Fills", "Stick Count-In",     120, "i X...X...X...X...", 4, 0, 1 },
        { "Fills", "Round the Kit",      120, "s XxXx............; 1 ....XxXx........; 2 ........XxXx....; 3 ............XxXx; k X...X...X...X...", 4, 0, 1 },
        { "Fills", "Snare Build",        124, "s g.g.g.g.m.m.m.m.x.x.x.x.XXXXXXXX; k X...X...X...X...", 4, 0, 1 },
        { "Fills", "Tom Triplets",       112, "s XxX.........; 1 ...XxX......; 2 ......XxX...; 3 .........XxX; k X..X..X..X..", 4, 0, 1 },
        { "Fills", "Half-Bar Drop",      130, "h x.x.x.x.........; k X.....x.........; s ....X...XX.X....; 3 ............XX.X", 4, 0, 1 },
        { "Fills", "Quads",              140, "s Xx......Xx......; 2 ....Xx......Xx..; k ..xx..xx..xx..xx", 4, 0, 1 },
        { "Fills", "Machine Gun",        160, "s XxxxXxxx........................; 1 ........XxxxXxxx................; 2 ................XxxxXxxx........; 3 ........................XxxxXxxx; k X...X...X...X...", 4, 0, 1 },
        { "Fills", "Chokes",             140, "c X...X...X..X..X.; k X...X...X..X..X.; s X...X...X..X..X.", 4, 0, 1 },
        { "Fills", "Snare and Kick Six", 150, "s X.....X.....X...; 3 .x.....x.....x..; k ..xxxx..xxxx..xx", 4, 0, 1 },
        { "Fills", "Linear Funk",        100, "h x..x..x..x..x...; s .g..X..g..X...X.; k ..x..x..x..x.x.x", 4, 0, 1 },
        { "Fills", "Big Ending",         120, "c X.......X.......; k X.......X.......; s X.......X.......; 3 ....XxXx........", 4, 0, 1 },
        { "Fills", "Blast Out",          200, "s XxXxXxXxXxXx....; k X.X.X.X.X.X.....; c X...X...X...X...; 3 ............XXXX", 4, 0, 1 },
    };

    // How the "with Fill" version of a style's grooves ends: the second half of
    // the last bar.
    struct Ending { const char* style; const char* lanes; };
    const Ending kEndings[] =
    {
        { "Rock",        "s xXxX....; 1 ....xX..; 3 ......XX; k X...X..." },
        { "Punk",        "s XxXxXxXx; k X...X..." },
        { "War Drums",   "7 Xx......; 6 ..Xx....; 5 ....XxX.; 9 .......X" },
        { "Metal",       "s XX......; 1 ..XX....; 2 ....XX..; 3 ......XX; k xxxxxxxx" },
        { "Metalcore",   "s X..X..X.; 3 .xx.xx.x; k .xx.xx.x; c X......." },
        { "Blast Beats", "s XxXxXxXx........; 1 ........XxXx....; 3 ............XxXx; k xxxxxxxx" },
        { "Doom",        "s X.......; 2 ..X.x...; 3 .....XxX; k X...X..." },
        { "Funk",        "s X.gXg.X.; h ..x..x..; k .x..x..x; 3 .......x" },
        { "Blues & Jazz", "s x.gx..; 2 ....x.; 3 .....X; k x....." },
        { "Hip-Hop",     "s X..x..XX; k .x..x...; h x.x....." },
        { "Trap",        "s ........xxxxXXXX; h xxxxxxxx........; k X......." },
        { "House",       "l X.x.xxXX; k X......." },
        { "Techno",      "s ....xxXX; h xxxxxxxx; k X......." },
        { "Drum & Bass", "s X.gXg.XX; k .x..x...; d x.x.x.x." },
        { "Latin & Reggae", "s X.xX....; 1 ....xx..; 3 ......XX; k X...X..." },
    };

    const Tune kTunes[] =
    {
        // ---- Bass. Root 4 = the open low E.
        { "bass", "Rock", "Eighth-Note Drive",   124, 4, "0! 0 0 0 0! 0 0 0 / 3! 3 3 3 3! 3 3 3 / 5! 5 5 5 5! 5 5 5 / 7! 7 7 7 7! 5 3 2" },
        { "bass", "Rock", "Octave Rock",         118, 4, "0! . 0 12 . 0 12 0 / 0! . 0 12 . 10 7 5 / 8! . 8 20 . 8 20 8 / 10! . 10 22 . 10 7 10" },
        { "bass", "Rock", "Pentatonic Walk",     108, 4, "0! . . 0 3 . 5 . 7 . 10 7 5 . 3 . / 0! . . 0 3 . 5 . 7 5 3 . 0 . . ." },
        { "bass", "Rock", "Half-Time Holds",     126, 4, "0! - - - - - 0 3 / 8! - - - - - 8 7 / 3! - - - - - 3 5 / 10! - - - 7 - 5 -" },
        { "bass", "Punk", "Down-Picked",         184, 9, "0! 0 0 0 0 0 0 0 / 8! 8 8 8 8 8 8 8 / 3! 3 3 3 3 3 3 3 / 10! 10 10 10 10 10 10 10" },
        { "bass", "Punk", "Climbing",            176, 4, "0! 0 0 0 3 3 3 3 / 5! 5 5 5 7 7 10 10 / 0! 0 0 0 3 3 3 3 / 5! 5 7 7 10 10 12 12" },
        { "bass", "Metal", "Gallop",             140, 4, "0! . 0 0 0! . 0 0 0! . 0 0 0! . 0 0 / 3! . 3 3 3! . 3 3 5! . 5 5 5! . 5 5 / 0! . 0 0 0! . 0 0 0! . 0 0 0! . 0 0 / 8! . 8 8 8! . 8 8 7! . 7 7 6! . 6 6" },
        { "bass", "Metal", "Chromatic Threat",   128, 4, "0! . 0 . 1! . 0 . 0 0 . 0 6! . 5 . / 0! . 0 . 1! . 0 . 0 0 . 0 8! 7 6 5" },
        { "bass", "Metal", "Tritone March",      112, 4, "0! . 0' 0 . 0' 6! . 0! . 0' 0 5 . 3 . / 0! . 0' 0 . 0' 6! . 7! . 6 . 3 . 1 ." },
        { "bass", "Metalcore", "Breakdown Chug", 140, 4, "0! . . 0! . . 0! . . . 0! . . 0! . . / 0! . . 0! . . 0! . 1! - - - . . . ." },
        { "bass", "Metalcore", "Syncopated Low", 135, 4, "0! . 0! 0! . . 0! . 0! 0! . . 0! . 0! . / 0! . 0! 0! . . 0! . 0! . . . 3! 3! . 1!" },
        { "bass", "Metalcore", "Melodic Chorus", 160, 4, "8! 8 8 8 8 8 8 8 / 10! 10 10 10 10 10 10 10 / 0! 0 0 0 0 0 0 0 / 3! 3 3 3 7 7 7 7" },
        { "bass", "Doom", "Crawl",                62, 4, "0! - - - - - 3 - 1 - - - - - - - / 0! - - - - - 6 - 5 - 3 - 1 - - -" },
        { "bass", "Funk", "Finger Pocket",       100, 4, "0! . 0' 12 . 0' 10 . . 0 . 3 . 5 . . / 0! . 0' 12 . 0' 10 . 7 . 5 3 . 0' 2 3" },
        { "bass", "Funk", "Octave Pops",         108, 9, "0! . 12! . 0 0' 12! . . 0 12! . 10 . 7 . / 5! . 17! . 5 5' 17! . 7 . 19! . 7 5 3 2" },
        { "bass", "Funk", "Ghosted Sixteenths",   96, 4, "0! 0' 0' 0 0' 0' 3 . 5! 5' 3 0 . 0' 10 . / 0! 0' 0' 0 0' 0' 3 . 5! . 6 7 . 10 12 ." },
        { "bass", "Soul", "Muted Soul",          112, 5, "0! . . 0 . . 4 . 7 . . 9 . 7 4 . / 5! . . 5 . . 9 . 12 . . 9 . 7 5 4" },
        { "bass", "Soul", "Slow Six",             66, 0, "0! - - 4 - 7 / 9! - - 7 - 4 / 5! - - 9 - 12 / 7! - - 5 - 2", 3 },
        { "bass", "Blues & Jazz", "Walking Blues", 128, 7, "0! 4 7 9 / 10! 9 7 4 / 5! 9 12 14 / 0! 4 7 6" },
        { "bass", "Blues & Jazz", "Two-Feel Swing", 140, 5, "2! - 9 - / 7! - 2 - / 0! - 7 - / 9! - 4 -" },
        { "bass", "Blues & Jazz", "Shuffle Riff", 116, 4, "0! . 0 4 . 4 7 . 7 9 . 9 / 10! . 10 9 . 9 7 . 7 4 . 4" },
        { "bass", "Hip-Hop", "Dusty Sub",          88, 5, "0! - - . . . 0 - . . 3 - . . . . / 0! - - . . . 0 - 7 - 5 - 3 - . .", 4, 0.25f },
        { "bass", "Trap", "808 Slide Line",      140, 5, "0! - - - - - 0 - - - 3 - - - - - / 0! - - - - - 8 - - - 7 - - - - -" },
        { "bass", "House", "Offbeat Bounce",     124, 9, ". . 0! . . . 0! . . . 0! . . . 3! . / . . 0! . . . 0! . . . 7! . . . 5! ." },
        { "bass", "House", "Rolling Deep",       122, 9, "0! . . 0 . . 12 . . 0 . 10 . . 7 . / 0! . . 0 . . 12 . . 3 . 5 . . 7 .", 4, 0.12f },
        { "bass", "Drum & Bass", "Half-Step Growl", 174, 5, "0! - - - . . 0 - . . 1 - - - . . / 0! - - - . . 0 - 6 - - - 5 - 3 -" },
        { "bass", "Latin & Reggae", "Roots Line",  76, 9, ". . . 0! . 0 3 . 5 . . . / 0! . 0 3 . 5 . . 7 . 5 3" },

        // ---- Guitar. Root 4 = the open low E. The short quiet notes are the palm-muted ones.
        { "guitar", "Rock", "Open Road", 118, 4, "0! . 0 . 3! . 5 . 0! . 0 . 3 5 3 . / 0! . 0 . 3! . 5 . 7! - - . 5! - 3 -" },
        { "guitar", "Rock", "Arena Hits", 124, 4, "0! - - - . . 0 0 / 8! - - - . . 8 8 / 3! - - - . . 3 3 / 10! - - - 10 - 7 -" },
        { "guitar", "Rock", "Blues Box", 104, 4, "0! . 3 0 5 . 3 0 7! . 5 3 5 3 0 . / 0! . 3 0 5 . 3 0 10! . 7 5 3 . 0 ." },
        { "guitar", "Rock", "Ringing Eighths", 132, 4, "0! 7 12 7 0 7 12 7 / 8! 15 20 15 8 15 20 15 / 3! 10 15 10 3 10 15 10 / 10! 17 22 17 10 17 22 17" },
        { "guitar", "Punk", "Three Chords", 184, 4, "0! 0 0 0 0 0 0 0 / 5! 5 5 5 5 5 5 5 / 7! 7 7 7 7 7 7 7 / 5! 5 5 5 7! 7 7 7" },
        { "guitar", "Punk", "Stop and Go", 176, 4, "0! 0 . 0! 0 . 0! . / 3! 3 . 3! 3 . 5! . / 0! 0 . 0! 0 . 0! . / 8! - - - 7! - - -" },
        { "guitar", "Metal", "Gallop and Climb", 150, 4, "0! . 0' 0' 0! . 0' 0' 3! . 0' 0' 5! . 0' 0' / 0! . 0' 0' 0! . 0' 0' 7! . 0' 0' 6! . 5 ." },
        { "guitar", "Metal", "Down-Picked March", 190, 4, "0' 0' 0' 0' 5! . 0' 0' / 0' 0' 0' 0' 6! . 5! . / 0' 0' 0' 0' 5! . 0' 0' / 3! - 2! - 1! - 0! -" },
        { "guitar", "Metal", "Tritone Bells", 96, 4, "0! - - - 6! - - - / 0' 0' 0' 0' 7! - 6! - / 0! - - - 6! - - - / 5! - 3! - 1! - - -" },
        { "guitar", "Metal", "Galloping Threes", 140, 4, "0! 0' 0' 0! 0' 0' 3! 0' 0' 2! 0' 0' / 0! 0' 0' 0! 0' 0' 5! 0' 0' 6! 0' 0'" },
        { "guitar", "Metal", "Harmony Run", 144, 4, "12! 14 15 17 19 17 15 14 12! 14 15 17 19 20 19 17 / 8! 10 12 14 15 14 12 10 7! 8 10 12 14 12 10 8" },
        { "guitar", "Metal", "Cold Tremolo", 180, 4, "12 12 12 12 12 12 12 12 15 15 15 15 15 15 15 15 / 14 14 14 14 14 14 14 14 11 11 11 11 11 11 11 11 / 8 8 8 8 8 8 8 8 12 12 12 12 12 12 12 12 / 7 7 7 7 7 7 7 7 11 11 11 11 11 11 11 11" },
        { "guitar", "Metalcore", "Breakdown Open", 140, 4, "0! . . 0' . . 0! . . . 0' . 0! . . . / 0! . . 0' . . 0! . . . 0' . 1! - - -" },
        { "guitar", "Metalcore", "Ghost Chugs", 132, 4, "0' . 0' 0' . . 0' . 0' 0' . . 6! - - - / 0' . 0' 0' . . 0' . 0' 0' . . 5! - 1! -" },
        { "guitar", "Metalcore", "Two-Step Riff", 170, 4, "0' 0' 3! . 0' 0' 5! . / 0' 0' 3! . 6! . 5! . / 0' 0' 3! . 0' 0' 5! . / 8! - - . 7! - - ." },
        { "guitar", "Metalcore", "Melodic Lead", 160, 4, "12! - 15 14 12 - 10 12 / 7! - 10 12 14 - 15 14 / 12! - 15 14 19 - 17 15 / 14! - - - 10 - 11 -" },
        { "guitar", "Metalcore", "Call of the Low", 120, 4, "0! - - - 0' . 0' 0' . 0' . 0' 1! . 0' . / 0! - - - 0' . 0' 0' . 0' . 0' 8! . 7! ." },
        { "guitar", "Metalcore", "Wide Chorus", 150, 4, "0! - - 0 8! - - 8 / 3! - - 3 10! - - 10 / 0! - - 0 8! - - 8 / 5! - - 5 7! - - 7" },
        { "guitar", "Doom", "Procession", 60, 4, "0! - - - - - - - 3! - - - 1! - - - / 0! - - - - - - - 6! - - - 5! - - -" },
        { "guitar", "Doom", "Crushing Shuffle", 72, 4, "0! - 0' 3! - 0' 5! - 3 0! - . / 0! - 0' 3! - 0' 6! - 5 3! - 1" },
        { "guitar", "Clean", "Broken Chords", 92, 4, "0! 7 12 15 19 15 12 7 / 8! 15 20 24 27 24 20 15 / 3! 10 15 19 22 19 15 10 / 10! 17 22 26 29 26 22 17" },
        { "guitar", "Clean", "Winter Intro", 76, 4, "12! - 7 - 15 - 7 - 14! - 7 - 12 - 7 - / 8! - 3 - 12 - 3 - 10! - 3 - 7 - 3 -" },
        { "guitar", "Clean", "Rolling Six", 84, 4, "0! 7 12 16 12 7 / 9! 16 21 24 21 16 / 5! 12 17 21 17 12 / 7! 14 19 23 19 14", 3 },
        { "guitar", "Clean", "Echo Steps", 110, 4, "12! . . 15 . . 19 . . 17 . . 14 . . . / 12! . . 15 . . 22 . . 19 . . 17 . . ." },
        { "guitar", "Funk", "Muted Scratch", 104, 4, "0! 0' 0' 12 0' 0' 10! 0' 0' 12 0' 0' 7 0' 10 . / 0! 0' 0' 12 0' 0' 15! 0' 0' 12 0' 10 0' 7 5 3" },
        { "guitar", "Blues", "Slow Bends", 72, 4, "12! - - 15 17 15 12 10 12 - - . / 7! - - 10 12 10 7 5 7 - - ." },
        { "guitar", "Blues", "Boogie", 120, 4, "0+7! . 0+7 0+9 . 0+9 0+10! . 0+10 0+9 . 0+9 / 5+12! . 5+12 5+14 . 5+14 5+15! . 5+15 5+14 . 5+14" },

        // ---- Synth and Sampler. Root in the middle of the keyboard.
        { "synth", "Chords", "Epic Minor",         90, 9, "0+3+7 - - - / -4+0+3 - - - / 3+7+10 - - - / -2+2+5 - - -" },
        { "synth", "Chords", "Hopeful Major",     100, 0, "0+4+7 - - - / 7+11+14 - - - / 9+12+16 - - - / 5+9+12 - - -" },
        { "synth", "Chords", "Dark Drama",         84, 2, "0+3+7 - - - / 1+5+8 - - - / 0+3+7 - - - / -1+2+5+8 - - -" },
        { "synth", "Chords", "Late Night Sevenths", 82, 5, "0+3+7+10 - - - / 5+8+12+15 - - - / -2+2+5+8 - - - / 3+7+10+14 - - -" },
        { "synth", "Chords", "Two-Five-One",      120, 0, "2+5+9+12 - - - / 7+11+14+17 - - - / 0+4+7+11 - - - / 9+13+16+19 - - -" },
        { "synth", "Chords", "Gospel Lift",        76, 7, "0+4+7+12 - 4+7+10+12 - / 5+9+12+16 - 6+9+12+15 - / 7+12+16 - 9+12+16 - / 5+9+14 - 7+11+14 -" },
        { "synth", "Chords", "Power Chord Pads",  130, 4, "0+7+12 - - - / 3+10+15 - - - / 8+15+20 - - - / 10+17+22 - - -" },
        { "synth", "Rhythm Chords", "House Stabs", 124, 9, "0+3+7+10! . . 0+3+7+10 . . 0+3+7+10 . . . 0+3+7+10! . . . . . / 5+8+12+15! . . 5+8+12+15 . . 5+8+12+15 . . . 3+7+10+14! . . . . ." },
        { "synth", "Rhythm Chords", "Trance Gate", 138, 9, "0+3+7! 0+3+7 . 0+3+7 0+3+7! . 0+3+7 0+3+7 . 0+3+7! 0+3+7 . 0+3+7! . 0+3+7 0+3+7 / -4+0+3! -4+0+3 . -4+0+3 -4+0+3! . -4+0+3 -4+0+3 . -4+0+3! -4+0+3 . -2+2+5! . -2+2+5 -2+2+5" },
        { "synth", "Rhythm Chords", "Offbeat Skank", 78, 9, ". 0+3+7! . 0+3+7! . 0+3+7! . 0+3+7! / . 5+8+12! . 5+8+12! . 3+7+10! . 3+7+10!" },
        { "synth", "Rhythm Chords", "Rock Organ Push", 118, 7, "0+4+7! - - 0+4+7 - - 0+4+7 - / 5+9+12! - - 5+9+12 - - 5+9+12 - / 10+14+17! - - 10+14+17 - - 10+14+17 - / 5+9+12! - - 5+9+12 - 7+11+14 - -" },
        { "synth", "Arpeggios", "Rising Minor",   128, 9, "0 3 7 12 15 12 7 3 0 3 7 12 15 12 7 3 / -4 0 3 8 12 8 3 0 -4 0 3 8 12 8 3 0 / 3 7 10 15 19 15 10 7 3 7 10 15 19 15 10 7 / -2 2 5 10 14 10 5 2 -2 2 5 10 14 10 5 2" },
        { "synth", "Arpeggios", "Broken Triplets", 110, 2, "0 7 12 15 12 7 0 7 12 15 12 7 / -4 3 8 12 8 3 -4 3 8 12 8 3 / -2 5 10 14 10 5 -2 5 10 14 10 5 / 0 7 12 15 19 15 12 7 3 0 3 7" },
        { "synth", "Arpeggios", "Neon Pulse",     104, 5, "0! 12 7 12 0 12 10 12 0! 12 7 12 3 12 10 7 / -4! 8 3 8 -4 8 7 8 -2! 10 5 10 -2 10 8 5" },
        { "synth", "Arpeggios", "Sweep",          150, 4, "0 3 7 12 15 19 24 19 15 12 7 3 / 0 3 6 12 15 18 24 18 15 12 6 3 / -4 0 3 8 12 15 20 15 12 8 3 0 / -1 2 5 8 11 14 17 14 11 8 5 2" },
        { "synth", "Leads", "Festival Hook",      128, 5, "12! . . 12 . . 10 . 7 . . 10 . . 12 . / 8! . . 8 . . 7 . 3 . . 5 . . 7 ." },
        { "synth", "Leads", "Horror Bells",        92, 9, "12! 8 7 8 11 8 7 8 / 12! 8 7 8 14 11 8 7 / 12! 6 5 6 11 6 5 6 / 13! 8 7 8 12 - - -" },
        { "synth", "Leads", "Twin Harmony",       150, 4, "12+15! 12+15 14+17 15+19 - 14+17 12+15 10+14 / 8+12! 8+12 10+14 12+15 - 10+14 8+12 7+10 / 3+7! 7+10 10+14 15+19 - 14+17 10+14 7+10 / 11+14! - 12+15 - 14+17 - 11+14 -" },
        { "synth", "Leads", "Slow Cry",            74, 9, "12! - - - 10 - 7 - / 8! - - - 7 - 3 - / 5! - 7 - 8 - 7 - / 3! - - - 2 - - -" },
        { "synth", "Basslines", "Acid Steps",     132, 9, "-24! . -24 -12 . -24 -21 . -24! -12 . -24 -14 . -24 -12 / -24! . -24 -12 . -24 -21 . -17! -12 . -19 -14 . -21 -24" },
        { "synth", "Basslines", "Synthwave Eights", 100, 9, "-24! -24 -24 -24 -24! -24 -24 -24 / -28! -28 -28 -28 -28! -28 -28 -28 / -21! -21 -21 -21 -21! -21 -21 -21 / -26! -26 -26 -26 -26! -26 -14 -26" },
        { "synth", "Basslines", "Wobble Holds",   140, 4, "-24! - - - - - - - / -23! - - - -24 - - - / -24! - - - - - - - / -18! - - - -19 - -21 -" },
        { "synth", "Piano", "Ballad",              72, 0, "0+16! 7 12 7 4+12 7 12 7 / 7+14! 11 14 11 5+12 7 11 7 / 9+16! 12 16 12 7+12 12 16 12 / 5+12! 9 12 9 7+14 11 14 11" },
        { "synth", "Piano", "Emotional Minor",     80, 9, "-12+0+7! 3 7 12 7 3 7 12 / -16+0+8! 3 8 12 8 3 8 12 / -9+3+10! 7 10 15 10 7 10 15 / -14+2+10! 5 10 14 10 5 10 14" },
        { "synth", "Piano", "Rock and Roll",      148, 0, "0+7! 0+7 0+9 0+9 0+10 0+10 0+9 0+9 / 0+7! 0+7 0+9 0+9 0+10 0+10 0+9 0+9 / 5+12! 5+12 5+14 5+14 5+15 5+15 5+14 5+14 / 0+7! 0+7 0+9 0+9 7+14 7+14 5+12 5+12", 4, 0 },

        // ---- Celtic. Root 2 = D. The frame drum has no key: 0 2 4 the large one open, damped and by hand; 5 9 10 the small one.
        { "celtic", "Reels", "Fox on the Causeway",  108, 2, "0! 7 4 7 9 7 4 2 0! 2 4 7 9 7 12 9 / 10! 5 9 5 10 9 7 5 4! 5 7 4 2 0 -2 2 / 0! 7 4 7 9 7 4 2 0! 2 4 7 9 12 14 12 / 16! 14 12 9 10 9 7 5 4! 2 0 2 0 - - ." },
        { "celtic", "Reels", "The Tinker's Wager",   112, 4, "0! 3 7 3 10 3 7 3 0! 3 7 10 12 10 7 5 / -2! 2 5 2 10 2 5 2 -2! 2 5 7 10 7 5 2 / 0! 3 7 3 10 3 7 3 12! 10 12 15 14 12 10 7 / 10! 7 5 3 5 2 -2 2 0! - 0 0 0 - . ." },
        { "celtic", "Reels", "Sparks from the Anvil", 116, 9, "0! 0 12 0 10 0 7 0 0! 3 5 7 10 7 5 3 / -2! -2 10 -2 8 -2 5 -2 -2! 2 3 5 8 5 3 2 / 0! 0 12 0 10 0 7 0 12! 14 15 14 12 10 7 5 / 3! 5 7 10 7 5 3 2 0! - - 0 0 - . ." },
        { "celtic", "Jigs", "Rain on the Thatch",    116, 7, "0! 4 7 9 7 4 / 5! 9 12 11 9 7 / 4! 7 12 14 12 9 / 7! 5 2 0 - ." , 3 },
        { "celtic", "Jigs", "Three Salt Herrings",   120, 4, "0! 3 5 7 5 3 / 10! 7 5 7 - 5 / 3! 5 7 10 12 10 / 7! 5 2 0 - -", 3 },
        { "celtic", "Jigs", "Goat in the Chapel",    124, 2, "12! 9 7 9 7 4 / 5! 7 9 10 9 7 / 12! 14 16 14 12 9 / 7! 4 2 0 - .", 3 },
        { "celtic", "Airs", "Grey Harbour",           62, 2, "0! - 7 - 5 3 2 0 / -2! - - 2 3 - - - / 5! - 7 10 12 - 10 7 / 5! 3 2 -2 0 - - -" },
        { "celtic", "Airs", "Snow on the Barrow",     54, 9, "0! - - 3 7 - 8 7 / 5! - 3 - 2 - - - / 3! - - 7 12 - 10 8 / 7! - 5 2 0 - - -" },
        { "celtic", "Airs", "Last Ferry Home",        58, 7, "7! - 9 - 12 - 9 7 / 4! - - 2 0 - - - / 5! - 7 - 9 12 14 12 / 9! - 7 4 7 - - -" },
        { "celtic", "Harp Patterns", "Falling Water", 84, 2, "-12+0! 7 12 14 15 14 12 7 / -16+0! 3 8 12 15 12 8 3 / -9+3! 7 10 15 19 15 10 7 / -14+2! 5 10 14 17 14 10 5" },
        { "celtic", "Harp Patterns", "Lantern Waltz", 96, 7, "-12+0! 7 12 16 12 7 / -7+5! 9 12 17 12 9 / -15+4! 9 12 16 12 9 / -10+2! 7 11 14 11 7", 3 },
        { "celtic", "Harp Patterns", "Standing Stones", 72, 4, "-12+0! . 7 12 . 7 15 . / -14+0! . 7 10 . 7 14 . / -16+0! . 8 12 . 8 15 . / -14+-2! . 5 10 . 5 14 ." },
        { "celtic", "Marches", "Over the Ridge",      92, 9, "0! . 0 2 4 - 4 5 / 7! - 9 7 4 - 2 0 / -2! . -2 0 2 - 4 5 / 7! 4 2 -2 0 - - ." },
        { "celtic", "Marches", "Iron Kings",          84, 2, "0! - - 0 7 - 5 3 / 8! - 7 5 3 - 2 0 / 0! - - 0 10 - 8 7 / 8! 7 5 2 0 - - -" },
        { "celtic", "Breakdown Melodies", "Banshee Hook", 140, 4, "12! . . 12 . . 15 . 14 - - - 7 - - - / 12! . . 12 . . 10 . 8 - - - 7 - 3 -" },
        { "celtic", "Breakdown Melodies", "Black Tide",   130, 2, "0! - 7 - 8 - 7 - 3 - 2 - 0 - - - / 0! - 7 - 8 - 12 - 13 - 12 - 8 - 7 -" },
        { "celtic", "Frame Drum", "Reel Pulse",      108, -1, "0! 2' 4 2' 0 2' 4 2' 0! 2' 4 2' 0 5 5 2' / 0! 2' 4 2' 0 2' 4 2' 0! 2' 5 5 0 5 9 5" },
        { "celtic", "Frame Drum", "Jig Pulse",       116, -1, "0! 2' 4 0 2' 4 / 0! 2' 4 0 5 9 / 0! 2' 4 0 2' 4 / 0! 5 9 5! 5 9", 3 },
        { "celtic", "Frame Drum", "War March",        84, -1, "0! . . 0 0 . 5 . 0! . 0 0 0 . 9 9 / 0! . . 0 0 . 5 . 0! 0 0 0 5! 5 0! ." },
        { "celtic", "Frame Drum", "Heartbeat",        66, -1, "0! 0' . . . . 4' . / 0! 0' . . . . 5' ." },

        // ---- Soundscapes. Held chords, one to a bar; the world does the rest.
        { "piano", "Ballads", "Letter Never Sent",     68, 9, "-12+7+12! . 15 . 12 . 7 . / -16+8+12! . 15 . 12 . 8 . / -9+7+10! . 15 . 10 . 7 . / -14+5+10! . 14 . 10 . 5 ." },
        { "piano", "Ballads", "Last Light On",         72, 0, "-12+4+7! - 12 - 7 - 4 - / -17+5+9! - 12 - 9 - 5 - / -15+4+7! - 12 - 9 - 7 - / -17+2+7! - 11 - 7 - 2 -" },
        { "piano", "Ballads", "Paper Boats",           64, 5, "-12+7! 12 16 12 19 16 12 7 / -15+7! 12 16 12 19 16 12 7 / -19+5! 9 12 9 17 12 9 5 / -17+7! 11 14 11 19 14 11 7" },
        { "piano", "Ballads", "Slow Waltz Home",       84, 2, "-12! 7+12 7+12 / -17! 5+9 5+9 / -15! 7+12 7+12 / -17! 7+11 7+11", 3, 0, 8 },
        { "piano", "Pop", "Morning Train",            112, 7, "-12+0+4+7! . 0+4+7 . 0+4+7 . 0+4+7 . / -17+0+5+9! . 0+5+9 . 0+5+9 . 0+5+9 . / -15+0+4+9! . 0+4+9 . 0+4+9 . 0+4+9 . / -17+2+7+11! . 2+7+11 . 2+7+11 . 2+7+11 ." },
        { "piano", "Pop", "Skipping Stones",          104, 0, "-12+4+7+12! . . 4+7+12 . . 4+7+12! . . . 4+7+12 . . . 4+7+12 . / -15+4+9+12! . . 4+9+12 . . 4+9+12! . . . 4+9+12 . . . 4+9+12 ." },
        { "piano", "Pop", "Four on the Keys",         122, 9, "-12+0+3+7! 0+3+7 0+3+7 0+3+7 / -16+0+3+8! 0+3+8 0+3+8 0+3+8 / -9+3+7+10! 3+7+10 3+7+10 3+7+10 / -14+2+5+10! 2+5+10 2+5+10 2+5+10" },
        { "piano", "Pop", "Held Breath",               96, 4, "-12+3+7+12! - - - - - -12 . -12 . - . / -16+3+8+12! - - - - - -16 . -16 . - . / -9+3+7+10! - - - - - -9 . -9 . - . / -14+2+5+10! - - - - - -14 . -14 . - ." },
        { "piano", "Cinematic", "Snow over Ruins",     60, 2, "-24+-12! - 7 12 14 15 14 12 / -28+-16! - 8 12 15 19 15 12 / -21+-9! - 7 10 15 19 15 10 / -26+-14! - 5 10 14 17 14 10" },
        { "piano", "Cinematic", "The Empty Throne",    56, 0, "-24+-12+0! - - - / -16+-4+3! - - - / -19+-7+0! - - - / -17+-5+2! - - -" },
        { "piano", "Cinematic", "Clockwork Heart",    100, 9, "12! 7 15 7 12 7 14 7 / 12! 8 15 8 12 8 14 8 / 12! 5 15 5 12 5 14 5 / 11! 7 14 7 11 7 17 7" },
        { "piano", "Cinematic", "Rising Tide",         80, 4, "-12! 0 3 7 12 7 3 0 -12 0 3 7 12 7 3 0 / -16! -4 3 8 12 8 3 -4 -16 -4 3 8 12 8 3 -4 / -9! 3 7 10 15 10 7 3 -9 3 7 10 15 10 7 3 / -14! -2 5 10 14 10 5 -2 -14 -2 5 10 14 10 5 -2" },
        { "piano", "Blues", "Back Room Shuffle",       92, 0, "-12+4! -5 -3+4 -5 -2+4! -5 -3+4 -5 / -7+5! 0 2+5 0 3+5! 0 2+5 0 / -12+4! -5 -3+4 -5 -2+4! -5 -3+4 -5 / -5+5! 2 4+5 2 -7+3! 0 -5+2 2", 4, 0.3f },
        { "piano", "Blues", "Smoke at Closing",        66, 7, "-12+4+10! - - . . 12 15 - 16 . 12 - / -7+3+9! - - . . 12 15 - 12 . 10 - / -12+4+10! - - . . 12 16 - 15 . 12 - / -5+5+11! - - 10 - 7 3 - 4 . 0 -" },
        { "piano", "Blues", "Left Hand Walks",        120, 5, "-12! -8 -5 -3 / -2! -3 -5 -8 / -7! -3 0 2 / -5! -3 -2 -1" },
        { "piano", "Ostinatos", "Needle and Thread",  126, 9, "0! 7 12 7 15 7 12 7 0! 7 12 7 14 7 12 7" },
        { "piano", "Ostinatos", "Seven Lanterns",     138, 2, "0! 7 12 15 12 7 10 / 0! 7 12 14 12 7 8", 3.5 },
        { "piano", "Ostinatos", "Falling Inwards",    110, 4, "19! 15 12 7 19 15 12 7 / 20! 15 12 8 20 15 12 8 / 19! 15 10 7 19 15 10 7 / 17! 14 10 5 17 14 10 5" },
        { "piano", "Ostinatos", "Glass Engine",       140, 0, "0+12! 7 0+12 7 0+14! 7 0+15 7 0+12! 7 0+12 7 0+10! 7 0+7 7" },
        { "piano", "Heavy Intros", "Before It Falls",  70, 0, "-24+-12! - - 12 13 - 12 - / -24+-12! - - 15 13 - 12 - / -16+-4! - - 12 15 - 12 - / -23+-11! - - 13 17 - 13 -" },
        { "piano", "Heavy Intros", "Crows on the Wire", 82, 2, "0! . 1 . 0 . 7 . / 0! . 1 . 0 . 8 . / 0! . 1 . 0 . 7 . / 6! . 5 . 3 . 1 ." },
        { "piano", "Heavy Intros", "Black Keys Only",  75, 6, "-24+0+7! - - - 12 - 15 - / -24+0+8! - - - 12 - 15 - / -28+-4+3! - - - 8 - 12 - / -26+-2+5! - - - 10 - 14 -" },
        { "piano", "Electric", "Rain on Neon",         78, 5, "-12+4+7+11+14! - - . 4+7+11+14 - . . / -15+3+7+10+12! - - . 3+7+10+12 - . . / -10+5+9+12+16! - - . 5+9+12+16 - . . / -17+5+7+11+14! - - . 5+7+11+14 - . ." },
        { "piano", "Electric", "Third Set",            94, 9, "-12+3+7+10! . . 3+7+10' . . 3+7+10 . . 3+7+10' . . 5+8+12! - . . / -7+0+3+9! . . 0+3+9' . . 0+3+9 . . 0+3+9' . . 0+3+7! - . ." },
        { "soundscape", "Journeys", "Homeward Sail",      76, 2, "0+7+15! - - - / -4+8+15 - - - / 3+10+15! - - - / -2+10+14 - - - / 0+7+15! - - - / -4+8+12 - - - / 5+8+12! - - - / 7+10+14 - - -", 4, 0, 8 },
        { "soundscape", "Journeys", "The King's Road",    84, 7, "0+7+16! - - - / 0+9+17 - - - / -3+7+16! - - - / -5+7+14 - - - / 0+7+16! - - - / 5+9+16 - - - / 5+9+12! - - - / 7+11+14 - - -", 4, 0, 8 },
        { "soundscape", "Journeys", "Across the Moor",    70, 9, "0+7+15! - - - / 0+7+15 - - - / -2+10+14! - - - / -2+10+14 - - - / -4+8+15! - - - / 3+7+10 - - - / -2+5+14! - - - / 0+7+12 - - -", 4, 0, 8 },
        { "soundscape", "Journeys", "Seven Bridges",      92, 0, "0+7+16! - - / -3+9+16 - - / 5+9+12! - - / 7+11+14 - - / -3+7+12! - - / 5+9+16 - - / 2+9+17! - - / 7+11+14 - -", 3, 0, 8 },
        { "soundscape", "Laments", "The Empty Chair",     60, 9, "0+7+15! - - - / 5+8+12 - - - / -4+8+15! - - - / 7+10+14 - - - / 0+7+15! - - - / 3+10+15 - - - / 5+8+15! - - - / 0+7+12 - - -", 4, 0, 8 },
        { "soundscape", "Laments", "Ashes on the Tide",   58, 4, "0+7+15! - - - / 0+8+15 - - - / 0+5+14! - - - / 0+7+15 - - - / -4+8+12! - - - / -2+10+14 - - - / 0+7+14! - - - / 0+7+15 - - -", 4, 0, 8 },
        { "soundscape", "Laments", "What the River Kept", 66, 2, "0+7+16! - - - / -1+7+14 - - - / -3+7+12! - - - / -5+7+11 - - - / -7+9+12! - - - / -8+7+12 - - - / -7+5+9! - - - / -5+7+11 - - -", 4, 0, 8 },
        { "soundscape", "Battles", "Banners Rise",       100, 2, "0+7+12! - - - / 0+7+15 - - - / -4+8+12! - - - / -2+10+14 - - - / 0+7+12! - - - / 3+10+15 - - - / 5+12+17! - - - / 7+14+19 - - -", 4, 0, 8 },
        { "soundscape", "Battles", "The Wall Holds",     120, 4, "0+7+12! - - - / 0+7+12 - - - / 1+8+13! - - - / 1+8+13 - - - / 0+7+15! - - - / -2+10+14 - - - / -4+8+12! - - - / -5+7+11 - - -", 4, 0, 8 },
        { "soundscape", "Battles", "Oath of Iron",        88, 0, "0+7+15! - - - / -4+8+15 - - - / 5+8+12! - - - / 7+11+14 - - - / 0+7+15! - - - / -4+8+15 - - - / 1+8+17! - - - / 7+11+19 - - -", 4, 0, 8 },
        { "soundscape", "Wonders", "The Door in the Hill", 72, 5, "0+7+16! - - - / 2+9+18 - - - / 0+7+16! - - - / 2+9+18 - - - / -3+9+16! - - - / 2+9+18 - - - / 5+12+16! - - - / 7+14+16 - - -", 4, 0, 8 },
        { "soundscape", "Wonders", "Lights on the Water", 64, 0, "0+7+16! - - - / 3+10+19 - - - / 5+12+21! - - - / 0+7+16 - - - / -4+8+15! - - - / -2+10+17 - - - / 0+7+16! - - - / 0+7+14 - - -", 4, 0, 8 },
        { "soundscape", "Wonders", "Slow Constellation",  54, 10, "0+7+14! - - - / 0+7+16 - - - / -3+7+16! - - - / -3+4+12 - - - / 5+12+16! - - - / 5+9+14 - - - / 7+14+17! - - - / 7+14+16 - - -", 4, 0, 8 },
        { "soundscape", "Heavy Intros", "Calm Before",   140, 2, "0+7+15! - - - / 0+7+15 - - - / -4+8+15! - - - / -4+8+15 - - - / 3+10+14! - - - / 3+10+14 - - - / 1+8+15! - - - / 1+8+13 - - -", 4, 0, 8 },
        { "soundscape", "Heavy Intros", "Rift",          130, 0, "0+7+12! - - - / 0+7+12 - - - / 1+8+13! - - - / 1+8+13 - - - / 0+7+12! - - - / 0+7+12 - - - / 6+13+18! - - - / 5+12+17 - - -", 4, 0, 8 },
        { "soundscape", "Heavy Intros", "Last Prayer",    76, 1, "0+7+15! - - - / -2+7+15 - - - / -4+8+15! - - - / -5+7+14 - - - / 5+8+12! - - - / 3+7+12 - - - / 1+8+17! - - - / 7+11+14 - - -", 4, 0, 8 },
    };

    float jitter (juce::uint32& s)   { s = s * 1664525u + 1013904223u; return (float) (s >> 8) / 16777216.0f * 2.0f - 1.0f; }
    juce::uint32 seedOf (const juce::String& s)   { juce::uint32 h = 2166136261u; for (auto c : s) h = (h ^ (juce::uint32) c) * 16777619u; return h; }

    int drumNote (juce::juce_wchar c)
    {
        switch (c)
        {
            case 'k': return 36; case 's': return 38; case 'r': return 40; case 'i': return 37; case 'l': return 39;
            case 'h': return 42; case 'o': return 46; case 'p': return 44; case 'c': return 49; case 'd': return 51;
            case 'b': return 53; case 'n': return 52; case '1': return 50; case '2': return 47; case '3': return 45;
            case '0': return 60; case '4': return 41; case 'w': return 61; case 'e': return 57; case 't': return 55; case 'q': return 62; case 'z': return 58;   // the larger kit
            case '5': return 24; case '6': return 26; case '7': return 28; case '8': return 29; case '9': return 31;   // the war drums
            default:  jassertfalse; return 36;
        }
    }

    /** A late second half of each pair of steps (sixteenths or eighths). */
    double swung (int step, int steps, double stepBeats, float swing)   { return steps % 3 != 0 && step % 2 == 1 ? stepBeats * (double) swing : 0.0; }

    /** Adds bars `from` on, each `beats` long. `played` is false for machine styles. */
    void addDrums (std::vector<Note>& out, const char* lanes, double start, int bars, double beats, float swing, bool played, juce::uint32& seed)
    {
        for (auto lane : juce::StringArray::fromTokens (lanes, ";", {}))
        {
            lane = lane.trim();
            if (lane.length() < 3) continue;
            const int note = drumNote (lane[0]);
            const auto segments = juce::StringArray::fromTokens (lane.substring (2), "/", {});
            for (int bar = 0; bar < bars; ++bar)
            {
                const auto steps = segments[bar % segments.size()].trim();
                const double step = beats / juce::jmax (1, steps.length());
                for (int i = 0; i < steps.length(); ++i)
                {
                    const auto c = steps[i];
                    float v = c == 'X' ? 0.97f : c == 'x' ? 0.80f : c == 'm' ? 0.58f : c == 'g' ? 0.26f : 0.0f;
                    if (v <= 0) continue;
                    double at = start + bar * beats + i * step + swung (i, steps.length(), step, swing);
                    if (played)
                    {
                        v = juce::jlimit (0.05f, 1.0f, v * (1.0f + 0.07f * jitter (seed)));
                        if (i > 0) at = juce::jmax (start + bar * beats, at + 0.010 * (double) jitter (seed));
                    }
                    out.push_back ({ at, juce::jmin (0.25, step * 0.9), note, v });
                }
            }
        }
    }

    void sort (std::vector<Note>& n)   { std::sort (n.begin(), n.end(), [] (auto& a, auto& b) { return a.beat < b.beat || (a.beat == b.beat && a.note < b.note); }); }
    bool isMachine (const juce::String& style)   { return style == "Trap" || style == "House" || style == "Techno"; }

    std::vector<Riff> build()
    {
        std::vector<Riff> list;
        for (auto& d : kDrums)
        {
            Riff r; r.instrument = "drums"; r.style = d.style; r.name = d.name; r.bpm = d.bpm; r.bars = d.bars; r.beatsPerBar = d.beats;
            const bool played = ! isMachine (r.style);
            auto seed = seedOf (r.style + r.name);
            addDrums (r.notes, d.lanes, 0, d.bars, d.beats, d.swing, played, seed);
            sort (r.notes); list.push_back (r);

            for (auto& e : kEndings)
                if (r.style == e.style && d.beats == 4.0)
                {
                    const double cut = r.beats() - 2.0;
                    r.name << " with Fill";
                    r.notes.erase (std::remove_if (r.notes.begin(), r.notes.end(), [cut] (auto& n) { return n.beat >= cut - 0.02; }), r.notes.end());
                    addDrums (r.notes, e.lanes, cut, 1, 2.0, 0, played, seed);
                    sort (r.notes); list.push_back (r);
                }
        }
        for (auto& t : kTunes)
        {
            Riff r; r.instrument = t.instrument; r.style = t.style; r.name = t.name; r.bpm = t.bpm; r.bars = t.bars; r.beatsPerBar = t.beats; r.root = t.root;
            auto seed = seedOf (r.style + r.name);
            const int base = r.instrument == "bass" ? 28 + (t.root + 8) % 12 : r.instrument == "guitar" ? 40 + (t.root + 8) % 12 : t.root < 0 ? 48 : (r.instrument == "celtic" ? 60 : 48) + t.root;
            const auto segments = juce::StringArray::fromTokens (t.steps, "/", {});
            for (int bar = 0; bar < t.bars; ++bar)
            {
                auto steps = juce::StringArray::fromTokens (segments[bar % segments.size()], " ", {}); steps.removeEmptyStrings();
                const double step = t.beats / juce::jmax (1, steps.size());
                for (int i = 0; i < steps.size(); ++i)
                {
                    const auto s = steps[i];
                    if (s == "." || s == "-") continue;
                    int held = 1; while (i + held < steps.size() && steps[i + held] == "-") ++held;
                    const bool accent = s.endsWithChar ('!'), dead = s.endsWithChar ('\'');
                    const float v = accent ? 0.94f : dead ? 0.36f : 0.76f;
                    const double late = swung (i, steps.size(), step, t.swing), at = bar * t.beats + i * step + late;
                    const double length = dead ? juce::jmin (0.10, step * 0.5) : step * held * (held > 1 ? 0.97 : 0.86) - late;
                    for (auto& n : juce::StringArray::fromTokens (s.trimCharactersAtEnd ("!'"), "+", {}))
                        r.notes.push_back ({ at, length, base + n.getIntValue(), juce::jlimit (0.05f, 1.0f, v * (1.0f + 0.05f * jitter (seed))) });
                }
            }
            sort (r.notes); list.push_back (r);
        }
        return list;
    }

    juce::File tempFolder()   { return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Aerion Beats and Riffs"); }
}

const std::vector<Riff>& all()                             { static const auto list = build(); return list; }
juce::String listFor (const juce::String& id)              { return id == "drums" || id == "bass" || id == "guitar" || id == "synth" || id == "celtic" || id == "soundscape" || id == "piano" ? id : id == "sampler" ? juce::String ("synth") : juce::String(); }
juce::String folderName (const juce::String& instrument)   { return instrument == "drums" ? "Drums" : instrument == "bass" ? "Bass" : instrument == "guitar" ? "Guitar" : instrument == "celtic" ? "Celtic" : instrument == "soundscape" ? "Soundscapes" : instrument == "piano" ? "Piano" : "Synth and Keys"; }

juce::String Riff::title() const   { return style + " - " + name; }

Riff Riff::inKey (int newRoot) const
{
    if (root < 0 || newRoot < 0 || newRoot % 12 == root) return *this;
    auto r = *this;
    int by = (newRoot - root + 18) % 12 - 6;
    int lowest = 127; for (auto& n : notes) lowest = juce::jmin (lowest, n.note);
    if (instrument == "bass" && lowest + by < 28) by += 12;
    if (instrument == "guitar" && lowest + by < 38) by += 12;   // drop D, and no lower
    if (instrument == "piano" && lowest + by < 21) by += 12;    // its lowest key
    for (auto& n : r.notes) n.note += by;
    r.root = newRoot % 12;
    return r;
}

juce::MidiFile Riff::midi() const
{
    constexpr int kTicks = 960;
    juce::MidiMessageSequence s;
    s.addEvent (juce::MidiMessage::textMetaEvent (3, title()));
    s.addEvent (juce::MidiMessage::tempoMetaEvent (60000000 / bpm));
    const bool eighths = beatsPerBar == 3.5;
    s.addEvent (juce::MidiMessage::timeSignatureMetaEvent (eighths ? 7 : (int) beatsPerBar, eighths ? 8 : 4));
    const int channel = instrument == "drums" ? 10 : 1;
    for (auto& n : notes)
    {
        s.addEvent (juce::MidiMessage::noteOn (channel, n.note, n.velocity), std::round (n.beat * kTicks));
        s.addEvent (juce::MidiMessage::noteOff (channel, n.note), juce::jmax (std::round (n.beat * kTicks) + 1, std::round ((n.beat + n.length) * kTicks) - 1));
    }
    s.addEvent (juce::MidiMessage::endOfTrack(), beats() * kTicks);
    s.updateMatchedPairs();
    juce::MidiFile f; f.setTicksPerQuarterNote (kTicks); f.addTrack (s);
    return f;
}

bool Riff::writeTo (const juce::File& file) const
{
    file.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream o (temp.getFile());
        if (! o.openedOk() || ! midi().writeTo (o)) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

static juce::File place (const juce::File& folder, const Riff& r)   { return folder.getChildFile (folderName (r.instrument)).getChildFile (r.style).getChildFile (r.name + " " + juce::String (r.bpm) + " BPM.mid"); }

juce::File libraryFolder()
{
    if (otherFolder != juce::File()) return otherFolder;
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        #if JUCE_MAC
            .getChildFile ("Application Support")
        #endif
            .getChildFile ("AerionDAW").getChildFile ("Beats and Riffs");
}

juce::File writeLibrary()   { return writeLibrary (libraryFolder()); }

juce::File writeLibrary (const juce::File& folder)
{
    // The mark tells which patterns were written, so new ones replace them.
    juce::uint32 sum = 0; for (auto& r : all()) { sum = sum * 31 + seedOf (r.title()); for (auto& n : r.notes) sum = sum * 31 + (juce::uint32) (n.note * 1000 + (int) (n.beat * 960) + (int) (n.velocity * 127)); }
    const auto mark = folder.getChildFile (".version");
    const auto version = juce::String::toHexString ((int) sum);
    if (mark.loadFileAsString() == version) return folder;
    bool good = true;
    for (auto& r : all()) good = r.writeTo (place (folder, r)) && good;
    if (good) mark.replaceWithText (version);
    return folder;
}

juce::File fileFor (const Riff& r)
{
    for (auto& own : all())
        if (own.instrument == r.instrument && own.style == r.style && own.name == r.name && own.root == r.root)
        {
            const auto f = place (libraryFolder(), r);
            if (f.existsAsFile() || r.writeTo (f)) return f;
        }
    const auto f = place (tempFolder(), r).getParentDirectory().getChildFile (r.name + " in " + juce::MidiMessage::getMidiNoteName (r.root, true, false, 4) + ".mid");
    return r.writeTo (f) ? f : juce::File();
}

juce::String presetFor (const juce::String& instrument, const juce::String& style)
{
    static const std::tuple<const char*, const char*, const char*> table[] =
    {
        { "drums", "Rock", "Arena Rock" }, { "drums", "Punk", "Dry Garage" }, { "drums", "Metal", "Metal" }, { "drums", "War Drums", "War Thunder" }, { "drums", "Metalcore", "Metalcore" }, { "drums", "Blast Beats", "Blast Beats" }, { "drums", "Doom", "Sludge / Doom" },
        { "drums", "Big Kit", "Iron Fist" }, { "drums", "Funk", "Dry Garage" }, { "drums", "Blues & Jazz", "Jazz Club" }, { "drums", "Hip-Hop", "Dry Garage" }, { "drums", "Trap", "Long 808" }, { "drums", "House", "Tight House" }, { "drums", "Techno", "Electronic" },
        { "bass", "Rock", "Classic Rock" }, { "bass", "Punk", "Punk Drive" }, { "bass", "Metal", "Metal Grind" }, { "bass", "Metalcore", "Metal Grind" }, { "bass", "Doom", "Metal Grind" }, { "bass", "Soul", "Motown Mute" }, { "bass", "Hip-Hop", "Round and Deep" }, { "bass", "Trap", "Round and Deep" }, { "bass", "Latin & Reggae", "Round and Deep" },
        { "guitar", "Rock", "Edge of Breaking" }, { "guitar", "Punk", "Punk Fist" }, { "guitar", "Metal", "Thrash Engine" }, { "guitar", "Metalcore", "Black Feather" }, { "guitar", "Doom", "Funeral Bell" }, { "guitar", "Clean", "Glass Morning" }, { "guitar", "Funk", "Edge of Breaking" }, { "guitar", "Blues", "Edge of Breaking" },
        { "synth", "Chords", "Warm Pad" }, { "synth", "Rhythm Chords", "Super Saw" }, { "synth", "Arpeggios", "Pluck" }, { "synth", "Piano", "Soft Keys" },
        { "celtic", "Reels", "Village Reel" }, { "celtic", "Jigs", "Shepherd's Whistle" }, { "celtic", "Airs", "Cliffs at Dawn" }, { "celtic", "Harp Patterns", "Harp in the Mist" }, { "celtic", "Marches", "Clan Gathering" }, { "celtic", "Breakdown Melodies", "Widow's Lament" }, { "celtic", "Frame Drum", "War Council" },
        { "soundscape", "Journeys", "Over the Glen" }, { "soundscape", "Laments", "Harbour Farewell" }, { "soundscape", "Battles", "Shield Wall" }, { "soundscape", "Wonders", "Through the Veil" }, { "soundscape", "Heavy Intros", "Breakdown from Beyond" },
        { "piano", "Ballads", "Ballad" }, { "piano", "Pop", "Cut Through the Band" }, { "piano", "Cinematic", "Concert Hall" }, { "piano", "Blues", "Tavern Upright" }, { "piano", "Ostinatos", "Close Grand" }, { "piano", "Heavy Intros", "Breakdown Keys" }, { "piano", "Electric", "Suitcase" },
    };
    for (auto& [i, s, p] : table) if (instrument == i && style == s) return p;
    return "Init";
}

juce::StringArray mistakes()
{
    juce::StringArray bad;
    auto check = [&] (const juce::String& name, const char* lanes, double beats, bool half)
    {
        for (auto lane : juce::StringArray::fromTokens (lanes, ";", {}))
        {
            lane = lane.trim();
            if (! juce::String ("ksrilhopcdbn12304wetqz56789").containsChar (lane[0]) || lane[1] != ' ') bad.add (name + ": " + lane);
            for (auto s : juce::StringArray::fromTokens (lane.substring (2), "/", {}))
            {
                s = s.trim(); const double grid = s.length() / beats;
                if (s != "_" && s != "X" && (! s.containsOnly ("Xxmg.") || (grid != 2 && grid != 3 && grid != 4 && grid != 6 && grid != 8))) bad.add (name + ": " + lane);
                (void) half;
            }
        }
    };
    for (auto& d : kDrums)   check (juce::String (d.style) + " - " + d.name, d.lanes, d.beats, false);
    for (auto& e : kEndings) check (juce::String (e.style) + " ending", e.lanes, 2.0, true);
    for (auto& t : kTunes)
        for (auto& bar : juce::StringArray::fromTokens (t.steps, "/", {}))
        {
            auto steps = juce::StringArray::fromTokens (bar, " ", {}); steps.removeEmptyStrings();
            const double grid = steps.size() / t.beats;
            if (grid != 1 && grid != 2 && grid != 3 && grid != 4) bad.add (juce::String (t.style) + " - " + t.name + ": " + bar);
        }
    return bad;
}

juce::String instrumentFor (const juce::File& f)
{
    for (auto& root : { libraryFolder(), tempFolder() })
        for (auto* i : { "drums", "bass", "guitar", "synth", "celtic", "soundscape", "piano" })
            if (f.isAChildOf (root.getChildFile (folderName (i)))) return i;
    return {};
}
}
