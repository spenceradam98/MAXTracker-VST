// MAX Tracker plugin: the lane tools (the web app's lane-header tools, lib/laneTools.js and lib/ccTools.js), for the
// pattern editor's right-click menus. Each one rewrites one lane of one track in one pattern and nothing else.
// No JUCE in here: they are tested without the plugin.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "song.hpp"

namespace mt::lanes {

/// A lane of a track: NOTE, INS, VOL, FX1..FX4 (the command and its value), or automation lane k.
enum : int { Note = 0, Ins = 1, Vol = 2, Fx1 = 3, Fx4 = 6, Auto0 = 16 };
inline int fxLane(int i) { return Fx1 + i; }
inline int autoLane(int k) { return Auto0 + k; }
inline bool isFx(int lane) { return lane >= Fx1 && lane <= Fx4; }
inline bool isAuto(int lane) { return lane >= Auto0 && lane < Auto0 + kAutoLanes; }
/// A lane that holds plain 0..max numbers (VOL, the FX values, automation lanes): the ramp / scale / flip tools.
inline bool isValue(int lane) { return lane == Vol || isFx(lane) || isAuto(lane); }
int laneMax(int lane);                       // 127 (INS: 48)
int get(const Step& s, int lane);            // the number in a value lane (FX: its value), -1 = empty
void set(Step& s, int lane, int v);          // -1 clears

enum class Curve { Linear = 0, Exp, Log, SCurve, Count };
const char* curveName(Curve c);              // "LINEAR"...
double curveAt(Curve c, double x);           // 0..1 → 0..1

// ---- value lanes ----------------------------------------------------------------------------------------------------
void ramp(Pattern& p, int t, int lane, int from, int to, Curve c, int r0 = 0, int r1 = -1);  // every step r0..r1 (-1 = last)
void scale(Pattern& p, int t, int lane, double factor, int offset);  // filled steps only, clamped
void flip(Pattern& p, int t, int lane);                              // v → max - v on filled steps
void constant(Pattern& p, int t, int lane, int v);                   // one value on every step
void randomize(Pattern& p, int t, int lane, int lo, int hi, uint32_t seed, int every = 1);
void clear(Pattern& p, int t, int lane);
/// FX lane: command `code` ("" = none) on every step (the values stay).
void fxCommand(Pattern& p, int t, int fxIndex, const char* code);
/// Every `every` steps from `start`, the value `v`; the other steps are cleared (gates, accents, LFO steps).
void every(Pattern& p, int t, int lane, int everyN, int start, int v);
/// Shift a lane's values by `d` steps, wrapping.
void rotate(Pattern& p, int t, int lane, int d);
/// Mirror the lane in time.
void reverseLane(Pattern& p, int t, int lane);

// ---- the NOTE lane (notes move; INS, VOL, FX and automation stay where they are) -------------------------------------
void transpose(Pattern& p, int t, int semis);
void shiftNotes(Pattern& p, int t, int dir);   // rotate the notes one row (wrapping)
void reverseNotes(Pattern& p, int t);
void invertNotes(Pattern& p, int t);           // mirror around their average pitch
void doubleNotes(Pattern& p, int t);           // repeat each note onto the empty row after it
void addNoteOffs(Pattern& p, int t);           // OFF on the empty row after each note
void clearNoteOffs(Pattern& p, int t);
void velocity(Pattern& p, int t, int vol);     // every note's VOL
void randomVelocity(Pattern& p, int t, int lo, int hi, uint32_t seed);
void humanize(Pattern& p, int t, int amount, uint32_t seed);  // VOL ± amount around what it has (96 when empty)
void octaveFold(Pattern& p, int t, int lo, int hi);           // fold notes into lo..hi (MIDI)

// ---- scales ---------------------------------------------------------------------------------------------------------
struct Scale { const char* name; uint16_t mask; };  // bit n = pitch class n above the root
const std::vector<Scale>& scales();
int snapToScale(int midi, int root, uint16_t mask);  // the nearest note in the scale (ties go down)
void snap(Pattern& p, int t, int root, uint16_t mask);

}  // namespace mt::lanes
