// The beats Beat Keys can play, and which key plays which.
#pragma once

namespace beatkeys {

enum Style { kHyperpop, kTrap, kHouse, kDrumAndBass, kChip, kNumStyles };

// In the order of the single-drum keys, from C to B.
enum Drum {
  kKick,
  kRim,
  kSnare,
  kClap,
  kSnap,
  kLowTom,
  kClosedHat,
  kMidTom,
  kShaker,
  kHighTom,
  kOpenHat,
  kCrash,
  kNumDrums
};

constexpr bool isHat(int drum) {
  return drum == kClosedHat || drum == kShaker || drum == kOpenHat || drum == kCrash;
}
constexpr bool isSnare(int drum) {
  return drum == kSnare || drum == kClap || drum == kSnap;
}

// ---- How hits are written ----
// Two bars of sixteenths, one letter for each step.
//
//              loud  normal  quiet
//   always      A      a       g
//   Energy 30+  B      b       h
//   Energy 65+  C      c       i
//
// r and t are normal hits that turn into two and three quick ones from Energy 30.
// R and T do the same from Energy 65.
constexpr int kSteps = 32;
constexpr double kSomeEnergy = 30, kHighEnergy = 65;

struct Hit {
  double level = 0;  // 0 is no hit
  int times = 1;     // how many quick hits the step is split into
};

inline Hit hitFor(char letter, double energy) {
  constexpr double kLoud = 1.0, kNormal = 0.72, kQuiet = 0.36;
  const bool some = energy >= kSomeEnergy;
  const bool high = energy >= kHighEnergy;
  switch (letter) {
    case 'A':
      return {kLoud, 1};
    case 'a':
      return {kNormal, 1};
    case 'g':
      return {kQuiet, 1};
    case 'B':
      return {some ? kLoud : 0, 1};
    case 'b':
      return {some ? kNormal : 0, 1};
    case 'h':
      return {some ? kQuiet : 0, 1};
    case 'C':
      return {high ? kLoud : 0, 1};
    case 'c':
      return {high ? kNormal : 0, 1};
    case 'i':
      return {high ? kQuiet : 0, 1};
    case 'r':
      return {kNormal, some ? 2 : 1};
    case 'R':
      return {kNormal, high ? 2 : 1};
    case 't':
      return {kNormal, some ? 3 : 1};
    case 'T':
      return {kNormal, high ? 3 : 1};
    default:
      return {};
  }
}

struct Row {
  int drum;
  const char* steps;  // null marks the end of a beat's rows
};
struct Beat {
  const char* name;
  Row rows[8];
};

// ---- The beats ----
// Four for each style, in the order of the Style menu, then four that every style shares.
// clang-format off
constexpr Beat kBeatTable[] = {
  // Hyperpop
  {"Sugar rush", {
    {kKick,      "A..b..A...A..c..A..b..A.b.A...c."},
    {kSnare,     "....A.......A.......A.......A.CB"},
    {kClap,      "....A.......A.......A.......A..."},
    {kClosedHat, "ahbhahbhahbhahRhahbhahbhahbhrhri"},
    {kOpenHat,   "......b.......c.......b........."},
    {kRim,       "...i...c..i....b...i...c.i.b...."},
    {kHighTom,   ".............................cc."}}},
  {"Glitch pop", {
    {kKick,      "A.....A.b.A.....A..A..b...A..c.."},
    {kSnare,     "....A..h....A.......A..h....A.R."},
    {kSnap,      ".......b.i.....b.......b.i...b.c"},
    {kClosedHat, "a.ha.ha.a.hrbhc.a.ha.ha.t.hbr.t."},
    {kOpenHat,   "..........b...............b....."},
    {kRim,       "..b..c....b..c....b..c....b..c.."}}},
  {"Pogo", {
    {kKick,      "A...A...A...A..cA...A...A...A.bb"},
    {kSnare,     "..b.A.b...b.A.b...b.A.b...b.A.bB"},
    {kClap,      "....A.......A.......A.......A..."},
    {kOpenHat,   "..a...a...a...a...a...a...a...a."},
    {kClosedHat, "bi.ibi.ibi.ibi.ibi.ibi.ibi.ibi.i"},
    {kRim,       ".......c.......c.......c...c.c.c"}}},
  {"Floating", {
    {kKick,      "A.........b.....A.....b...c....."},
    {kClap,      "........A...............A......."},
    {kSnap,      "........a..i............a....i.b"},
    {kClosedHat, "a.b.a.b.a.b.a.R.a.b.a.b.a.b.t.r."},
    {kShaker,    "..h...h...h...h...h...h...h...h."},
    {kRim,       "......b.....c.........b.....c..."}}},
  // Trap
  {"Trap bounce", {
    {kKick,      "A.....b...A..c..A..b......A..b.."},
    {kSnare,     "........A...............A.....i."},
    {kClap,      "........A...............A......."},
    {kClosedHat, "aiaiaiaiaiaiaiR.aiaiaiaiaiaitir."},
    {kOpenHat,   "......b...............b........."},
    {kRim,       "...c......c.......c........c...."}}},
  {"Triplet hats", {
    {kKick,      "A......A..b.....A......A..A...c."},
    {kSnare,     "........A...............A......."},
    {kClap,      "........A..............hA..h...."},
    {kClosedHat, "a.at..a.a.a.t.aia.at..aia.t.a.Rr"},
    {kOpenHat,   "..........b...............b....."},
    {kRim,       "....i..c.....i......i..c.....i.."}}},
  {"Slide", {  // a drill-style beat, with a late second snare
    {kKick,      "A......b..A.....A..b..A....b...."},
    {kSnare,     "......A.......A.......A......A.."},
    {kSnap,      "...h.......h.......h......h....."},
    {kClosedHat, "a..a..a.a..a..T.a..a..a.a..a.r.."},
    {kOpenHat,   "...............c..............b."},
    {kRim,       ".....c....c..........c....c....."}}},
  {"Night drive", {
    {kKick,      "A.............b.A.....b...b....."},
    {kSnap,      "........A...............A......."},
    {kClap,      "........b...............b....i.."},
    {kClosedHat, "a...b...a...b.R.a...b...a.b.t..."},
    {kShaker,    "g.h.g.h.g.h.g.h.g.h.g.h.g.h.g.h."},
    {kOpenHat,   "............................c..."}}},
  // House
  {"Four on the floor", {
    {kKick,      "A...A...A...A...A...A...A...A..c"},
    {kClap,      "....A.......A.......A.......A..."},
    {kOpenHat,   "..a...a...a...a...a...a...a...a."},
    {kClosedHat, "hi.ihi.ihi.ihi.ihi.ihi.ihi.ihi.i"},
    {kShaker,    "gh.hgh.hgh.hgh.hgh.hgh.hgh.hgh.h"},
    {kRim,       "...b..b....c..b....b..b...b..c.."},
    {kSnare,     "...............i.............i.c"}}},
  {"Deep shuffle", {
    {kKick,      "A...A...A...A...A...A...A...A.b."},
    {kSnap,      "....a.......a.......a.......a..i"},
    {kOpenHat,   "..a...a...a...a...a...a...a...ab"},
    {kClosedHat, "g..bg..bg..bg..bg..bg..bg..bg.bb"},
    {kShaker,    "hhghhhghhhghhhghhhghhhghhhghhhgh"},
    {kRim,       "a..b..a...b.i...a..b..a...b.c.c."}}},
  {"Festival", {
    {kKick,      "A...A...A...A...A...A...A...A..."},
    {kSnare,     "....A.......A.......A.......A.CC"},
    {kClap,      "....A..i....A..i....A..i....A.cc"},
    {kOpenHat,   "..A...A...A...A...A...A...A...A."},
    {kClosedHat, "hbhbhbhbhbhbhbhbhbhbhbhbhbhbhbrb"},
    {kLowTom,    "..........c..c............b..b.."},
    {kHighTom,   ".......c...............c......cc"}}},
  {"Hats and claps", {
    {kKick,      "A.....................b........."},
    {kClap,      "....a.......a.......a.......a..b"},
    {kClosedHat, "a.b.a.b.a.b.a.b.a.b.a.b.a.b.a.r."},
    {kShaker,    "gighgighgighgighgighgighgighgigh"},
    {kRim,       "...b..b...b..c.....b..b...b..c.."},
    {kOpenHat,   "..c...c...c...c...c...c...c...c."}}},
  // Drum and bass
  {"Two-step roller", {
    {kKick,      "A.........A.....A.........A..c.."},
    {kSnare,     "....A..h.h..A..i....A..h.h..A..b"},
    {kClosedHat, "a.a.a.a.a.a.a.aia.a.a.a.a.a.a.ri"},
    {kShaker,    ".h.h.h.h.h.h.h.h.h.h.h.h.h.h.h.h"},
    {kOpenHat,   "..............c...........b....."},
    {kRim,       "......i....i..........i....i...."}}},
  {"Jungle break", {
    {kKick,      "A.a.......ab....A.a.......b..c.."},
    {kSnare,     "....A..g.g..A..h....A..g.gC...A."},
    {kSnap,      ".......h........c..............b"},
    {kClosedHat, "a.a.a.a.a.a.a.a.a.a.a.a.a.aia.R."},
    {kOpenHat,   "......................b........."},
    {kRim,       "...i.....i.i.......i.....i.i...."}}},
  {"Chopped break", {
    {kKick,      "A.....a...A.....A..a......A..b.."},
    {kSnare,     "....A..bg...A..c....A.g.b...A.RB"},
    {kSnap,      "..i......b....i...i......b......"},
    {kClosedHat, "aia.aia.aia.aia.aia.aia.aia.r.r."},
    {kOpenHat,   "..........b...............b....."},
    {kMidTom,    "..............c...........c....."},
    {kLowTom,    "...............c...........c...."}}},
  {"Deep half", {
    {kKick,      "A.....b.........A.....b..b......"},
    {kSnare,     "........A...............A......i"},
    {kClosedHat, "a.bia.bia.bia.bia.bia.bia.bia.R."},
    {kShaker,    "hghghghghghghghghghghghghghghghg"},
    {kRim,       "...i......b..c.....i......b..c.."},
    {kOpenHat,   "..............b................."}}},
  // Chip
  {"Pixel run", {
    {kKick,      "A..b..A.A..b..A.A..b..A.A.b.A.c."},
    {kSnare,     "....A.......A.......A.......A.bB"},
    {kClosedHat, "ahbhahbhahbhahbhahbhahbhahbhahrh"},
    {kHighTom,   "..............c...........b....."},
    {kMidTom,    "...............c...........b...."},
    {kRim,       "..b....c..b.......b....c..b....."}}},
  {"Boss fight", {
    {kKick,      "A.A...A.A.A...b.A.A...A.A.A.A..."},
    {kSnare,     "....A..b....A..b....A..b....A.RB"},
    {kClosedHat, "aibiaibiaibiaibiaibiaibiaibiaibi"},
    {kLowTom,    "......................c...b.b..."},
    {kRim,       "...c..b....c..b....c..b....c..b."},
    {kOpenHat,   "..............b...............b."}}},
  {"Coin hop", {
    {kKick,      "A.....A.....A...A.....A...b.A..."},
    {kSnare,     "....A.......A..i....A.......A..c"},
    {kRim,       "..a..a..a..a..b...a..a..a..a.bcb"},
    {kClosedHat, "a.b.a.b.a.b.a.r.a.b.a.b.a.b.r.r."},
    {kShaker,    "hhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhh"}}},
  {"Save point", {
    {kKick,      "A.......b.......A.....b........."},
    {kSnap,      "........A...............A......."},
    {kClosedHat, "a...b...a...b...a...b...a...b.r."},
    {kRim,       "a.b...b...b.c...a.b...b...b.c.c."},
    {kShaker,    "..h...h...h...h...h...h...h...h."}}},
  // The same on every setting: G, A and B, and the spare black key
  {"Jersey bounce", {
    {kKick,      "A...A...A..A..A.A...A...A..A..A."},
    {kClap,      "....A.......A.......A.......A..."},
    {kSnap,      "..b....b..b....b..b....b..b..b.b"},
    {kClosedHat, "a.b.a.b.a.b.a.b.a.b.a.b.a.b.a.Rh"},
    {kOpenHat,   "..............c.......b........."},
    {kRim,       "......c......c........c......c.."}}},
  {"Garage two-step", {
    {kKick,      "A.........A..c..A......b..A....."},
    {kSnare,     "....A.......A.......A.......A..."},
    {kRim,       ".......b.b.....b.......b.i...b.b"},
    {kClosedHat, "a.aba.aba.aba.aba.aba.aba.aba.rb"},
    {kOpenHat,   "......b...............b........."},
    {kShaker,    "hihihihihihihihihihihihihihihihi"}}},
  {"Latin bounce", {
    {kKick,      "A...A...A...A...A...A...A...A..."},
    {kSnare,     "...A..A....A..A....A..A....A..A."},
    {kClap,      "...b..b....b..b....b..b....b..bc"},
    {kClosedHat, "a.a.a.a.a.a.a.a.a.a.a.a.a.a.a.r."},
    {kShaker,    "ihihihihihihihihihihihihihihihih"},
    {kLowTom,    "..........c...............b..c.."}}},
  {"Lazy head-nod", {
    {kKick,      "A......b..A.....A.b....b..A....."},
    {kSnare,     "....A.......A..i....A.......A..."},
    {kClosedHat, "a.a.a.aba.a.a.a.a.a.a.aba.a.a.ab"},
    {kOpenHat,   "..............b...............b."},
    {kRim,       "..........i..............i......"},
    {kShaker,    ".i.i.i.i.i.i.i.i.i.i.i.i.i.i.i.i"}}},
};
// clang-format on
constexpr int kNumBeats = int(sizeof(kBeatTable) / sizeof(kBeatTable[0]));
constexpr int kBeatsPerStyle = 4;
constexpr int kSharedBeats = kNumStyles * kBeatsPerStyle;
constexpr int kLazyBeat = kSharedBeats + 3;

// Which beat a key plays, as a place in kBeatTable.
// C D E F are the four beats of the chosen style. G A B are Jersey, two-step and Latin.
// The black keys are the main beat of each style, in menu order. The chosen style's own is already
// on C, so its black key plays the lazy beat instead.
inline int beatFor(int key, int style) {
  switch (((key % 12) + 12) % 12) {
    case 0:
      return style * kBeatsPerStyle;
    case 2:
      return style * kBeatsPerStyle + 1;
    case 4:
      return style * kBeatsPerStyle + 2;
    case 5:
      return style * kBeatsPerStyle + 3;
    case 7:
      return kSharedBeats;
    case 9:
      return kSharedBeats + 1;
    case 11:
      return kSharedBeats + 2;
    default:
      break;
  }
  constexpr int kStyleOfBlackKey[12] = {0, 0, 0, 1, 0, 0, 2, 0, 3, 0, 4, 0};
  const int other = kStyleOfBlackKey[((key % 12) + 12) % 12];
  return other == style ? kLazyBeat : other * kBeatsPerStyle;
}

// ---- Fills, one bar long ----
constexpr int kFillRows = 5;
// clang-format off
constexpr Row kSnareFillRows[kFillRows] = {
  {kKick,      "A..a..a.A..a..a."},
  {kSnare,     "a.gaa.gaaagaaaAA"},
  {kClap,      "....A.......A.AA"},
  {kClosedHat, "a.a.a.a.a.a.a.a."},
  {kRim,       ".g...g...g..g.g."}};
// clang-format off
constexpr Row kTomFillRows[kFillRows] = {
  {kKick,      "A...A...A...A..."},
  {kHighTom,   "a.aa...a........"},
  {kMidTom,    "....a.a.a.a....."},
  {kLowTom,    "...........aA.aA"},
  {kSnare,     "....a.......a..a"}};
// clang-format on

}  // namespace beatkeys

// clang-format on