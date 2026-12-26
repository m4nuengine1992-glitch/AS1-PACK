#include "FactoryMidi.h"

#include <algorithm>
#include <tuple>

/*  How the patterns are written

    Drums: one line per pad, one character per 16th. X x o - are hits from hard to soft, a digit is a roll with so
    many hits within the 16th, everything else is a pause. A short line repeats until the longest one is over.

    Notes: "c4+eb4:8" is a chord of eight 16ths. Without a length the last one counts. "-" is a pause, "'" at the end
    makes a note louder, "," softer, and "~" holds it into the next one, so a bass slides. "|" is a bar line and only
    allowed where one is.
*/
namespace
{
using Category = LoopInfo::Category;

enum Preset { bass808 = 0, dirtyBass = 2, horrorBell = 3, musicBox = 4, darkKeys = 5, strings = 6, coldPad = 7, organ = 9, glide808 = 10, ghost = 13, tape = 14 };
enum Kit { hard = 0, dirty = 1, kit808 = 2 };

struct Set
{
    const char* name;
    double bpm;
    int root, kit, bassPreset, chordPreset, melodyPreset;   // all in minor
    float swing;
    const char *drums, *bass, *chords, *melody;
};

struct Beat
{
    const char* name;
    double bpm;
    float swing;
    const char* drums;
};

constexpr Set sets[] {
    // Slow and heavy, minor second and leading note
    { "Horrorcore 01", 92, 0, dirty, dirtyBass, organ, musicBox, 0.0f,
      "K x.....x.x.......x.....x...x.x... S ....X.......X.......X.......X..o h x.x.x.x.x.x.x.x. O ..............................x.",
      "c2:6' c2:2 -:4 g1:2 bb1 | ab1:6' ab1:2 -:4 eb2:2 c2 | f1:6' f1:2 -:4 c2:2 ab1 | g1:6' g1:2 -:4 b1:2 d2",
      "c3+eb3+g3:16 | ab2+c3+eb3 | f2+ab2+c3 | g2+b2+d3",
      "g5:2' eb5 c5 eb5 g5:4 ab5:2 g5 | eb5:2' c5 ab4 c5 eb5:4 f5:2 eb5 | c5:2' ab4 f4 ab4 c5:4 db5:2 c5 | b4:2' d5 g5 f5 d5:4 b4" },
    { "Horrorcore 02", 84, 9, hard, dirtyBass, strings, horrorBell, 0.0f,
      "K X.......x.x.....X..x....x....... S ....X.......X.......X.......X... h x...x...x...x... C ............................x... Z X...............................",
      "a1:10' -:2 a1:4 | bb1:10' -:2 bb1:4 | a1:10' -:2 e2:4 | f1:8' g#1",
      "a2+e3+a3+c4:16 | bb2+f3+bb3+d4 | a2+e3+a3+c4 | f2+c3+f3+a3:8 g#2+d3+e3+b3",
      "e5:6' f5:2 e5:8 | d5:6' f5:2 bb4:8 | c5:4' b4 c5 e5 | f5:6' e5:2 b4:8" },
    { "Horrorcore 03", 100, 5, dirty, bass808, coldPad, darkKeys, 0.0f,
      "K x..x..x...x.....x..x..x.....x.x. S ....x.......x.-.....x.......x... h xoxoxoxoxoxoxoxo B x...............................",
      "f1:3' f1 f1:4 -:6 | db2:3' db2 db2:4 -:4 c2:2 | f1:3' f1 f1:4 -:6 | gb1:3' gb1 gb1:4 e1:6",
      "f2+c3+ab3:16 | db3+f3+ab3 | f2+c3+ab3 | gb2+db3+bb3:10 e2+c3+g3:6",
      "f4:1' c5 ab4 c5 f4 c5 ab4 c5 f4 db5 ab4 db5 f4 c5 ab4 c5 | f4:1' db5 ab4 db5 f4 db5 ab4 db5 f4 eb5 ab4 eb5 f4 db5 ab4 db5 | f4:1' c5 ab4 c5 f4 c5 ab4 c5 f4 db5 ab4 db5 f4 c5 ab4 c5 | gb4:1' db5 bb4 db5 gb4 db5 bb4 db5 gb4 db5 e4:2 g4 c5" },
    { "Horrorcore 04", 78, 2, hard, dirtyBass, organ, ghost, 0.0f,
      "K X.........x.x...X.....x...x..... S ........X...............X......o h x.x.x.x.x.x.x.x. T ............................x.x.",
      "d2:8' a1:4 d2 | c#2:8' a1:4 c#2 | c2:8' g1:4 c2 | bb1:8' a1",
      "d3+f3+a3:16 | c#3+e3+a3 | c3+e3+g3 | bb2+d3+f3:8 a2+c#3+e3",
      "a4:12' d5:4 | c#5:12' e5:4 | g4:8' c5:4 e5 | f5:6' d5:2 c#5:8" },
    { "Horrorcore 05", 96, 8, dirty, dirtyBass, tape, horrorBell, 0.0f,
      "K x...x...x...x.x. S ....X.......X.......X.......X.2. h ..x...x...x...x. R ..........o..........o....o.....",
      "ab1:2' ab1 -:4 ab1:2 -:2 b1 bb1 | ab1:2' ab1 -:4 ab1:2 -:2 g1 a1 | e2:2' e2 -:4 e2:2 -:2 eb2 db2 | eb2:2' eb2 -:4 eb2:2 -:2 bb1 g1",
      "ab2+eb3+b3:8 ab2+eb3+b3 | a2+e3+c#4 a2+e3+c#4 | e2+b2+g#3 e2+b2+g#3 | eb2+bb2+g3 eb2+bb2+g3",
      "eb5:3' d5 eb5:2 b4:8 | e5:3' eb5 e5:2 c#5:8 | b4:3' bb4 b4:2 g#4:4 b4 | bb4:3' b4 bb4:2 g4:8" },
    { "Horrorcore 06", 88, 11, hard, bass808, strings, musicBox, 0.0f,
      "K x.....x...x.....x.....x......x.. S ....X.......X.......X.......X... h x.xxx.xxx.xxx.xx X x...............................",
      "b1:4' -:2 b1 f#1:4 -:4 | g1:4' -:2 g1 d2:4 -:4 | e2:4' -:2 e2 b1:4 -:4 | f#1:4' -:2 f#1 a#1:4 c#2",
      "b2+d3+f#3:16 | g2+b2+d3 | e3+g3+b3 | f#2+a#2+c#3",
      "f#5:2' b4 d5 f#5 -:8 | g5:2' d5 b4 g5 -:8 | e5:2' b4 g4 e5 g5:4 f#5 | c#5:2' a#4 f#4 c#5 e5:4 a#4" },

    // Half time, hats in 16ths with rolls, sliding 808
    { "Trap 01", 140, 1, kit808, glide808, darkKeys, horrorBell, 0.0f,
      "K x.....x...x.....x..x......x..... C ........X...............X....... h x.x.x.x.x.x.x3x.x.x.x.x.x.4.x.x. O ..............x.................",
      "c#2:6' c#2:4 -:2 c#2:4 | a1:6' a1:4 -:2 a1:4 | f#1:6' f#1:4 -:2 f#1:4~ | g#1:6' g#1:4 -:2 b1:4",
      "c#3+e3+g#3:16 | a2+c#3+e3 | f#2+a2+c#3 | g#2+b2+eb3",
      "g#5:4' e5:2 c#5 e5:4 -:4 | a5:4' e5:2 c#5 e5:4 -:4 | f#5:4' c#5:2 a4 c#5:4 e5 | eb5:4' b4:2 g#4 b4:4 -:4" },
    { "Trap 02", 148, 6, kit808, glide808, coldPad, musicBox, 0.0f,
      "K x.........x...x.x.....x...x..... C ........X...............X.....o. h x.xxx.x.x.x.xxx.x.x.2.x.x.x.3.3. O ....................x...........",
      "f#1:10' f#1:4 a1:2 | d2:10' d2:4 c#2:2 | b1:10' b1:4 d2:2 | c#2:8' c#2:4~ g#1",
      "f#2+c#3+a3:16 | d3+f#3+a3 | b2+d3+f#3 | c#3+e3+g#3",
      "c#5:3' a4 f#4:2 c#5:3 a4 f#4:2 | d5:3' a4 f#4:2 d5:3 a4 f#4:2 | d5:3' b4 f#4:2 d5:3 b4 f#4:2 | e5:3' c#5 g#4:2 b4:4 g#4" },
    { "Trap 03", 134, 10, hard, bass808, strings, tape, 0.0f,
      "K x..x....x.....x.x..x......x...x. C ....X.......X.......X.......X... h xoxoxoxoxoxoxoxoxoxoxoxoxoxo4o2o",
      "bb1:3' bb1:5 -:4 bb1 | gb1:3' gb1:5 -:4 gb1 | eb2:3' eb2:5 -:4 eb2 | f1:3' f1:5 -:4 a1",
      "bb2+f3+db4:16 | gb2+db3+bb3 | eb3+gb3+bb3 | f2+c3+a3",
      "f4:2' bb4 db5 f5 eb5 db5 c5 bb4 | gb4:2' bb4 db5 gb5 f5 eb5 db5 bb4 | eb4:2' gb4 bb4 eb5 db5 bb4 gb4 bb4 | c5:2' a4 f4 a4 c5:4 eb5" },
    { "Trap 04", 152, 3, kit808, glide808, tape, darkKeys, 0.0f,
      "K x.......x..x..x.x.....x..x...... S ........X...............X....... h x.x.3.x.x.x.x.x.x.x.x.6.x.x.x.2. C ........x...............x.......",
      "eb2:8' eb2:3 eb2 eb2:2 | cb2:8' cb2:3 cb2 cb2:2 | ab1:8' ab1:3 ab1 ab1:2~ | bb1:8' bb1:3 d2 f2:2",
      "eb3+gb3+bb3:12 -:4 | cb3+eb3+gb3:12 -:4 | ab2+cb3+eb3:12 -:4 | bb2+d3+f3:12 -:4",
      "bb4:2' bb4 gb4 eb4 bb4 bb4 cb5:4 | gb4:2' gb4 eb4 cb4 gb4 gb4 ab4:4 | eb5:2' eb5 cb5 ab4 eb5 eb5 f5:4 | d5:2' bb4 f4 bb4 d5:8" },
    { "Trap 05", 128, 8, dirty, bass808, organ, horrorBell, 0.0f,
      "K X.....x.....x...X.....x...x.x... C ....X.......X.......X.......X... h x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.33 B ..x.............................",
      "g#1:6' g#1 g#1:4 | e1:6' e1 e1:4 | c#2:6' c#2 c#2:4 | g1:6' g1 eb2:4",
      "g#2+b2+eb3:16 | e2+g#2+b2 | c#3+e3+g#3 | eb3+g3+bb3",
      "eb5:8' -:2 d5 eb5:4 | b4:8' -:2 bb4 b4:4 | g#5:8' -:2 g5 g#5:4 | g5:8' -:2 bb5 eb5:4" },

    // Snare on the third and late on the fourth, sliding bass, broken hats
    { "Drill 01", 142, 0, kit808, glide808, strings, darkKeys, 0.0f,
      "K x.....x.....x.....x....x..x..... S ......X.......X.......X....X.... h x..x..x.x..x..x.x..x..x.x..x.2x. R ...o...............o............",
      "c2:6' c2:3~ g2:3 c2:4 | ab1:6' ab1:3~ eb2:3 ab1:4 | f1:6' f1:3~ c2:3 f1:4 | g1:6' g1:3~ d2:3 g1:4",
      "c3+g3+eb4:16 | ab2+eb3+c4 | f2+c3+ab3 | g2+d3+bb3",
      "eb5:3' d5 c5:2 -:4 g4 | eb5:3' d5 c5:2 -:4 ab4 | f5:3' eb5 c5:2 -:4 ab4 | d5:3' c5 bb4:2 g4:8" },
    { "Drill 02", 144, 4, hard, glide808, coldPad, ghost, 0.0f,
      "K x...x......x....x.....x......x.. S ......x.......X.......x....X.... h x.xx.xx.x.xx.xx.x.xx.xx.x.x3.x3.",
      "e2:4' e2:7~ b1:5 | f2:4' f2:7~ c2:5 | d2:4' d2:7~ a1:5 | b1:4' b1:7~ f#1:5",
      "e3+g3+b3:16 | f3+a3+c4 | d3+f#3+a3 | b2+d#3+f#3",
      "b4:10' g4:3 e4 | c5:10' a4:3 f4 | a4:10' f#4:3 d4 | b4:8' d#5" },
    { "Drill 03", 140, 9, kit808, glide808, tape, musicBox, 0.0f,
      "K x..x......x.....x..x...x..x..... C ......X.......X.......X....X.... h x..x..x..x..x.x.x..x..x..x..4... O ..............................x.",
      "a1:3' a1:7 e2:3~ d2 | f1:3' f1:7 c2:3~ a1 | d2:3' d2:7 a1:3~ f1 | e1:3' e1:7 b1:3~ g#1",
      "a2+c3+e3:16 | f2+a2+c3 | d3+f3+a3 | e2+g#2+b2",
      "a4:3' c5 e5:2 a5 e5 c5:4 | a4:3' c5 f5:2 a5 f5 c5:4 | a4:3' d5 f5:2 a5 f5 d5:4 | g#4:3' b4 e5:2 g#5 e5 b4:4" },
    { "Drill 04", 146, 7, dirty, glide808, organ, horrorBell, 0.0f,
      "K x.....x...x.....x.....x..x...x.. S ......X.......X.......X....X..o. h xx.xx.x.xx.xx.x.xx.xx.x.xx.2..x.",
      "g1:6' g1:4 d2:3~ bb1 | eb2:6' eb2:4 bb1:3~ g1 | c2:6' c2:4 g1:3~ eb2 | d2:6' d2:4 a1:3~ f#1",
      "g2+bb2+d3:16 | eb3+g3+bb3 | c3+eb3+g3 | d3+f#3+a3",
      "d5:3' -:3 d5:2 eb5:3 d5 bb4:2 | bb4:3' -:3 bb4:2 c5:3 bb4 g4:2 | g5:3' -:3 g5:2 ab5:3 g5 eb5:2 | f#5:3' -:3 f#5:2 a5:8" },

    // Behind the beat, a short sample-like phrase over a walking bass
    { "Boom Bap 01", 90, 2, hard, dirtyBass, darkKeys, tape, 0.18f,
      "K x.....x..xx.....x......x..x..... S ....X..-....X.......X..-....X.-. h x.x.x.x.x.x.x.x. O ..............................x.",
      "d2:3' -:3 d2:2 f2 -:2 a1:4 | bb1:3' -:3 bb1:2 d2 -:2 f2:4 | g1:3' -:3 g1:2 bb1 -:2 d2:4 | a1:3' -:3 a1:2 c2 -:2 e2:4",
      "d3+f3+a3+c4:6 -:2 d3+f3+a3+c4:4 -:4 | bb2+d3+f3+a3:6 -:2 bb2+d3+f3+a3:4 -:4 | g2+bb2+d3+f3:6 -:2 g2+bb2+d3+f3:4 -:4 | a2+c3+e3+g3:6 -:2 a2+c3+e3+g3:4 -:4",
      "a4:2' c5 d5:4 -:2 f5 e5 d5 | c5:2' d5 a4:4 -:2 f4 a4 c5 | bb4:2' d5 f5:4 -:2 d5 bb4 a4 | g4:2' a4 c5:4 e5:2 d5 c5 a4" },
    { "Boom Bap 02", 86, 7, dirty, dirtyBass, organ, darkKeys, 0.2f,
      "K x..x......x..x..x..x....x....... S ....X.......X..-....X..-....X... h x.x.x.x.x.x.x.x.",
      "g1:4' -:2 g1 bb1 c2 d2 f2 | eb2:4' -:2 eb2 d2 c2 bb1 g1 | c2:4' -:2 c2 eb2 f2 g2 eb2 | d2:4' -:2 d2 c2 a1 f#1 a1",
      "g2+bb2+d3+f3:16 | eb3+g3+bb3+d4 | c3+eb3+g3+bb3 | d3+f#3+a3+c4",
      "bb4:4' g4:2 bb4 d5:4 c5:2 bb4 | g4:4' eb4:2 g4 bb4:4 a4:2 g4 | c5:4' g4:2 eb4 g4:4 bb4:2 c5 | a4:4' f#4:2 a4 c5:8" },
    { "Boom Bap 03", 94, 4, hard, dirtyBass, strings, musicBox, 0.15f,
      "K X......x.xx.....X..x...x.x...... S ....X.......X.......X.......X.o. h xxx.xxx.xxx.xxx. R ......................o.........",
      "e2:2' -:4 e2:2 g2 -:2 e2 d2 | c2:2' -:4 c2:2 e2 -:2 c2 b1 | a1:2' -:4 a1:2 c2 -:2 a1 g1 | b1:2' -:4 b1:2 d#2 -:2 f#2 b1",
      "e3+g3+b3:16 | c3+e3+g3 | a2+c3+e3 | b2+d#3+f#3",
      "e5:2' g5 f#5 e5 b4:8 | e5:2' g5 f#5 e5 c5:8 | c5:2' e5 d5 c5 a4:8 | b4:2' d#5 f#5 a5 f#5:4 d#5" },
    { "Boom Bap 04", 82, 5, dirty, dirtyBass, tape, ghost, 0.22f,
      "K x.....xx........x....x..x.x..... S ....X.......X.-.....X.......X... h x.xox.xox.xox.xo",
      "f1:6' ab1:2 c2:4 bb1:2 ab1 | db2:6' f2:2 ab1:4 c2:2 db2 | bb1:6' db2:2 f1:4 ab1:2 bb1 | c2:6' e2:2 g1:4 bb1:2 c2",
      "f2+ab2+c3+eb3:8 -:8 | db3+f3+ab3+c4:8 -:8 | bb2+db3+f3+ab3:8 -:8 | c3+e3+g3+bb3:8 -:8",
      "-:8 c5:4' ab4 | -:8 ab4:4' f4 | -:8 db5:4' bb4 | -:4 c5' bb4 g4" },
    { "Boom Bap 05", 98, 11, hard, dirtyBass, darkKeys, horrorBell, 0.12f,
      "K x...x.....x..x..x...x..x..x..... S ....X.......X.......X.......X..2 h x.x.x.x.x.x.x.x. X x...............................",
      "b1:3' b1 f#1:2 -:4 a1:2 b1 | b1:3' b1 f#1:2 -:4 d2:2 b1 | e2:3' e2 b1:2 -:4 g2:2 e2 | f#1:3' f#1 c#2:2 -:4 e2:2 c#2",
      "b2+d3+f#3+a3:4 -:12 | b2+d3+f#3+a3:4 -:12 | e3+g3+b3+d4:4 -:12 | f#2+a#2+c#3+e3:4 -:12",
      "-:4 f#5:2' d5 b4 d5 f#5:4 | -:4 a5:2' f#5 d5 f#5 b4:4 | -:4 g5:2' e5 b4 e5 g5:4 | -:4 e5:2' c#5 a#4 c#5 f#5:4" },

    // Memphis: straight, cowbell up front
    { "Memphis 01", 130, 0, dirty, bass808, coldPad, horrorBell, 0.0f,
      "K x..x..x...x..x..x..x..x...x...x. C ....X.......X.......X.......X... h x.x.x.x.x.x.x.x. B x..x..x...x.x...x..x..x...x..x..",
      "c2:3' c2 c2:4 -:2 eb2:4 | c2:3' c2 c2:4 -:2 bb1:4 | ab1:3' ab1 ab1:4 -:2 c2:4 | bb1:3' bb1 bb1:4 -:2 g1:4",
      "c3+g3:16 | c3+g3 | ab2+eb3 | bb2+f3",
      "c5:3' c5 eb5:2 c5 f5 eb5 c5 | c5:3' c5 eb5:2 c5 bb4 g4 bb4 | c5:3' c5 eb5:2 c5 ab4 c5 eb5 | d5:3' d5 f5:2 d5 bb4 d5 f5" },
    { "Memphis 02", 136, 6, hard, bass808, strings, horrorBell, 0.0f,
      "K x...x...x...x.xx S ....X.......X.......X.......X.xx h ..x...x...x...x. B x.xx..x.x..x..x.",
      "f#1:2' -:2 f#1:2 -:2 f#1 a1 -:2 f#1 | d2:2' -:2 d2:2 -:2 d2 c#2 -:2 a1 | b1:2' -:2 b1:2 -:2 b1 d2 -:2 b1 | c#2:2' -:2 c#2:2 -:2 c#2 e2 -:2 f2",
      "f#2+c#3+f#3+a3:16 | d3+a3+d4 | b2+f#3+b3+d4 | c#3+f3+g#3+b3",
      "f#5:2' f#5:1 f#5 a5:2 f#5 -:2 e5 f#5 c#5 | f#5:2' f#5:1 f#5 a5:2 f#5 -:2 e5 d5 a4 | b5:2' b5:1 b5 a5:2 f#5 -:2 e5 f#5 d5 | c#5:2' c#5:1 c#5 e5:2 f5 -:2 g#5 f5 c#5" },
    { "Memphis 03", 124, 9, dirty, dirtyBass, organ, darkKeys, 0.0f,
      "K x..x....x..x....x..x....x..x..x. C ....X.......X.......X.......X.x. h xoxoxoxoxoxoxoxo B ..x..x....x..x..",
      "a1:3' a1:5 e1:3 g1:5 | a1:3' a1:5 c2:3 b1:5 | f1:3' f1:5 a1:3 c2:5 | e1:3' e1:5 g#1:3 b1:5",
      "a2+c3+e3:8 g2+b2+d3 | a2+c3+e3 c3+e3+g3 | f2+a2+c3 f2+a2+c3 | e2+g#2+b2 e2+g#2+d3",
      "e4:1' a4 c5 a4 e4 a4 c5 a4 d4 g4 b4 g4 d4 g4 b4 g4 | e4:1' a4 c5 a4 e4 a4 c5 a4 e4 g4 c5 g4 e4 g4 c5 g4 | f4:1' a4 c5 a4 f4 a4 c5 a4 f4 a4 d5 a4 f4 a4 c5 a4 | e4:1' g#4 b4 g#4 e4 g#4 b4 g#4 e4 g#4 d5 g#4 e4 g#4 b4 g#4" },
    { "Memphis 04", 140, 2, kit808, bass808, tape, musicBox, 0.0f,
      "K x.....x.x.....x.x.....x.x...x... C ....X.......X.......X.......X... h x.x.x.x.x.x.x.x.x.x.x.x.x.x.2.2. B x...x..x...x..x.",
      "d2:6' d2:2 -:4 f2 | bb1:6' bb1:2 -:4 a1 | g1:6' g1:2 -:4 bb1 | a1:6' a1:2 -:4 c#2",
      "d3+a3+f4:16 | bb2+f3+d4 | g2+d3+bb3 | a2+e3+c#4",
      "d5:2' a4 d5 f5 -:2 e5 d5 a4 | d5:2' bb4 d5 f5 -:2 e5 d5 bb4 | d5:2' bb4 g4 bb4 -:2 d5 g5 d5 | c#5:2' a4 e4 a4 -:2 c#5 e5 g5" },
};

constexpr Beat beats[] {
    { "Horrorcore 07 Drums", 90, 0.0f, "K X.......x.......X.....x...x..... S ........X...............X....... h x...x...x...x... Z X..............................." },
    { "Horrorcore 08 Drums", 94, 0.0f, "K x..x..x.x.......x..x..x...x.x... S ....X.......X.......X.......X.x. h x.x.x.x.x.x.x.x. T ..........................x...x." },
    { "Horrorcore 09 Drums", 86, 0.0f, "K x.x.......x.....x.x.....x.x..... S ....X.......X..o....X.......X... h xx.xxx.xxx.xxx.x R ..o.......o..............o......" },
    { "Horrorcore 10 Drums", 102, 0.0f, "K x.....x.x.x.....x.....x.x....x.. C ....X.......X.......X.......X... h ..x...x...x...x. B x.......x.......x.......x......." },
    { "Horrorcore 11 Drums", 76, 0.0f, "K X.....................x.x....... S ........X...............X....... h x...x...x...x... O ..............x................." },
    { "Trap 06 Drums", 138, 0.0f, "K x.....x.....x...x..x....x....... C ........X...............X....... h x.x.x.x.x.x.x.x.x.x.x.x.x.3.x.x. O ......x........................." },
    { "Trap 07 Drums", 145, 0.0f, "K x...x.....x.....x...x..x......x. S ........X...............X....... h xxx.xxx.xxx.xxx.xxx.xxx.xxx.6..." },
    { "Trap 08 Drums", 150, 0.0f, "K x.......x.x.....x.......x..x..x. C ........X...............X...x.xx h x.2.x.x.x.x.4.x.x.x.x.2.x.x.x.x." },
    { "Trap 09 Drums", 132, 0.0f, "K x..x..x.......x.x..x..x...x..... C ....X.......X.......X.......X... h xoxoxoxoxoxo3oxoxoxoxoxoxoxoxo33 R ..........................o..o.." },
    { "Trap 10 Drums", 142, 0.0f, "K X.........x..x..X.....x......... S ........X...............X....... h x.x.x.x.x.x.x.x.4.x.x.x.x.x.x.x. O ....................x.......x..." },
    { "Trap 11 Drums", 156, 0.0f, "K x.....x...x...x.x.....x.....x... C ........X...............X.....4. h x.x.xxx.x.x.x.2.x.x.xxx.x.x.x.3." },
    { "Drill 05 Drums", 140, 0.0f, "K x.....x....x....x..x......x..... S ......X.......X.......X....X.... h x..x..x.x..x..x.x..x..x.x..x..x." },
    { "Drill 06 Drums", 143, 0.0f, "K x..x..........x.x......x.....x.. C ......X.......X.......X....X.... h x.x..x.xx.x..x.xx.x..x.xx.x.3.x. R .........o...............o......" },
    { "Drill 07 Drums", 145, 0.0f, "K x.........x.....x.x......x...... S ......X.......X.......X....X..x. h x..x..x..x..x.2.x..x..x..x..x.4. O ..........................x....." },
    { "Drill 08 Drums", 138, 0.0f, "K x....x......x...x....x..x....... S ......X.......X.......X....X.... h xx.xx.xxxx.xx.xxxx.xx.xxx3.xx.x." },
    { "Boom Bap 06 Drums", 88, 0.2f, "K x......x..x.....x......x.xx..... S ....X..-.-..X.......X..-....X..- h x.x.x.x.x.x.x.x. O ......x........................." },
    { "Boom Bap 07 Drums", 92, 0.16f, "K x.x.......x.x...x.x....x..x..... S ....X.......X..-....X.......X... h xxxxxxxxxxxxxxxx" },
    { "Boom Bap 08 Drums", 84, 0.22f, "K x........xx.....x.....x...x..... S ....X.......X.......X....-..X.-. h x.x.x.x.x.x.x.x. R ..........o...........o........." },
    { "Boom Bap 09 Drums", 96, 0.14f, "K x..x...x..x.....x..x...x....x... S ....X.......X.......X.......X... h x.xxx.xxx.xxx.xx O ..............................x." },
    { "Boom Bap 10 Drums", 100, 0.1f, "K X.....x.x.....x.X.....x.x....... S ....X.......X.......X.......Xoo- h x.x.x.x.x.x.x.x. X X..............................." },
    { "Memphis 05 Drums", 128, 0.0f, "K x...x...x...x...x...x...x...x.x. C ....X.......X.......X.......X... h ..x...x...x...x. B x..x..x..x..x.x." },
    { "Memphis 06 Drums", 134, 0.0f, "K x..x..x.x..x..x. C ....X.......X.......X.......X.x. h x.x.x.x.x.x.x.x. B x...xx..x...xx.." },
    { "Memphis 07 Drums", 145, 0.0f, "K x.......x.....x.x.....x.x....... S ....X.......X.......X.......X... h xxx.xxx.xxx.xxx. B x.x...x.x.x...x. O ..............................x." },
    { "Memphis 08 Drums", 118, 0.0f, "K x..x..x...x.x...x..x..x...x..... C ....X.......X..x....X.......X..2 h xoxoxoxoxoxoxoxo B ....x..x....x..x" },
    { "Hi-Hat 01", 140, 0.0f, "h x.x.x.x.x.x.x.x.x.x.x.x.x.x.3.x." },
    { "Hi-Hat 02", 140, 0.0f, "h x.x.x.4.x.x.x.x.x.x.x.x.6.x.x.x." },
    { "Hi-Hat 03", 145, 0.0f, "h xoxoxoxoxoxo2oxoxoxoxoxoxoxoxo44" },
    { "Hi-Hat 04", 150, 0.0f, "h x.xxx.x.x.xxx.x.x.xxx.x.3.3.x.x. O ......................x........." },
    { "Hi-Hat 05", 130, 0.0f, "h xxx.xxx.xxx.xx3.xxx.xxx.x.2.8..." },
    { "Hi-Hat 06", 142, 0.0f, "h x..x..x.x..x..x.x..x..x.x..x..3." },
    { "Hi-Hat 07", 144, 0.0f, "h x..x..x..x..x.x.x..x..x..2..x.4. O ..............x................." },
    { "Hi-Hat 08", 142, 0.0f, "h xx.xx.x.xx.xx.x.xx.xx.x.x3.xx.2." },
    { "Hi-Hat 09", 155, 0.0f, "h x...x.x.x...x.x.x...x.x.4.x.x.3." },
    { "Hi-Hat 10", 92, 0.18f, "h x.xox.xox.xox.xo O ..............................x." },
};

constexpr const char* padLetters = "KRSCNLhTsHOB8XZW"; // the 16 pads in order

std::vector<Note> readDrums (const char* text, float swing, int& steps)
{
    juce::StringArray words = juce::StringArray::fromTokens (text, " ", "");
    std::vector<Note> notes;
    steps = 0;

    for (int i = 1; i < words.size(); i += 2)
        steps = juce::jmax (steps, words[i].length());

    for (int i = 0; i + 1 < words.size(); i += 2)
    {
        const int pad = juce::String (padLetters).indexOfChar (words[i][0]);
        const auto& line = words[i + 1];
        jassert (pad >= 0 && steps % line.length() == 0);

        for (int step = 0; step < steps; ++step)
        {
            const auto c = line[step % line.length()];
            Note note;
            note.start = step * 0.25 + (step % 2 == 1 ? (double) swing * 0.25 : 0.0);
            note.length = 0.25;
            note.pitch = Instrument::firstPadNote + pad;

            if (c >= '2' && c <= '9')
            {
                note.rolls = (int) (c - '0');
                note.velocity = 0.62f;
            }
            else if (c == 'X' || c == 'x' || c == 'o' || c == '-')
            {
                note.velocity = c == 'X' ? 0.95f : c == 'x' ? 0.8f : c == 'o' ? 0.5f : 0.3f;
            }
            else
            {
                continue;
            }

            // Hats lean on the beat, otherwise they sound like a machine gun.
            if (pad == 6 && c == 'x')
                note.velocity = step % 4 == 0 ? 0.82f : step % 2 == 0 ? 0.68f : 0.56f;

            notes.push_back (note);
        }
    }

    std::sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return std::tie (a.start, a.pitch) < std::tie (b.start, b.pitch); });
    return notes;
}

int readPitch (const juce::String& text)
{
    static constexpr int steps[] { 9, 11, 0, 2, 4, 5, 7 };
    int at = 1, pitch = steps[juce::jlimit (0, 6, (int) (text[0] - 'a'))];

    if (text[1] == '#' || text[1] == 'b')
        pitch += text[at++] == '#' ? 1 : -1;

    return pitch + 12 * (text.substring (at).getIntValue() + 1);
}

std::vector<Note> readNotes (const char* text, int& steps)
{
    std::vector<Note> notes;
    int length = 4;
    steps = 0;

    for (auto word : juce::StringArray::fromTokens (text, " ", ""))
    {
        if (word == "|")
        {
            jassert (steps % 16 == 0);
            continue;
        }

        const bool loud = word.containsChar ('\''), quiet = word.containsChar (','), held = word.containsChar ('~');
        word = word.removeCharacters ("',~");

        if (word.containsChar (':'))
            length = word.fromFirstOccurrenceOf (":", false, false).getIntValue();

        const auto chord = word.upToFirstOccurrenceOf (":", false, false);

        if (chord != "-")
            for (const auto& name : juce::StringArray::fromTokens (chord, "+", ""))
            {
                Note note;
                note.start = steps * 0.25;
                note.length = length * 0.25 + (held ? 0.125 : -0.02);
                note.pitch = readPitch (name);
                note.velocity = loud ? 0.88f : quiet ? 0.5f : steps % 4 == 0 ? 0.76f : 0.68f;
                notes.push_back (note);
            }

        steps += length;
    }

    return notes;
}

std::vector<FactoryMidi> make()
{
    std::vector<FactoryMidi> all;
    const auto add = [&] (const juce::String& name, Category category, double bpm, int root, std::vector<MidiFiles::Part> parts)
    {
        FactoryMidi item;
        item.name = name;
        item.info.category = category;
        item.info.bpm = bpm;
        item.info.root = root;
        item.info.minor = root >= 0;
        item.content.bpm = bpm;
        item.content.beatsPerBar = 4;
        item.content.parts = std::move (parts);
        all.push_back (std::move (item));
    };
    const auto drumPart = [] (const char* text, float swing, int kit)
    {
        MidiFiles::Part part;
        int steps = 0;
        part.name = "Drums";
        part.drums = true;
        part.notes = readDrums (text, swing, steps);
        part.length = steps * 0.25;
        part.instrument = Instrument::makeDrums (kit);
        return part;
    };
    const auto notePart = [] (const char* name, const char* text, int preset)
    {
        MidiFiles::Part part;
        int steps = 0;
        part.name = name;
        part.notes = readNotes (text, steps);
        part.length = steps * 0.25;
        part.instrument.emplace();
        part.instrument->type = Instrument::Type::synth;
        part.instrument->synth = SynthPatch::getPresets()[(size_t) preset].second;
        return part;
    };

    for (const auto& set : sets)
    {
        const bool is808 = set.bassPreset != dirtyBass;
        const auto* bassName = is808 ? "808" : "Bass";
        auto drums = drumPart (set.drums, set.swing, set.kit);
        const auto bass = notePart (bassName, set.bass, set.bassPreset), chords = notePart ("Akkorde", set.chords, set.chordPreset), melody = notePart ("Melodie", set.melody, set.melodyPreset);
        const juce::String name (set.name);
        add (name + " Drums", Category::drums, set.bpm, -1, { drums });
        add (name + " " + bassName, is808 ? Category::bass808 : Category::bass, set.bpm, set.root, { bass });
        add (name + " Akkorde", Category::chords, set.bpm, set.root, { chords });
        add (name + " Melodie", Category::melody, set.bpm, set.root, { melody });

        // The drums are shorter than the rest.
        const auto once = drums;

        for (; drums.length < melody.length - 0.01; drums.length += once.length)
            for (auto note : once.notes)
            {
                note.start += drums.length;
                drums.notes.push_back (note);
            }

        add (name + " Komplett", Category::sets, set.bpm, set.root, { drums, bass, chords, melody });
    }

    for (const auto& beat : beats)
    {
        const juce::String name (beat.name);
        const int kit = name.startsWith ("Boom Bap") ? hard : name.startsWith ("Horrorcore") || name.startsWith ("Memphis") ? dirty : kit808;
        add (name, Category::drums, beat.bpm, -1, { drumPart (beat.drums, beat.swing, kit) });
    }

    std::stable_sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
    return all;
}
}

const std::vector<FactoryMidi>& FactoryMidi::getAll()
{
    static const auto all = make();
    return all;
}
