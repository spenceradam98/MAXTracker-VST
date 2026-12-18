// MAX Tracker plugin: automation curves (the AUTOMATION box). A curve belongs to one automation lane of one track in
// one pattern; while it has points it replaces that lane's step values and plays continuously (not once per step).
//
// x is in steps from the pattern start (0 .. pattern length), y is 0..1 (the lane's whole range).
// Each point also says how the line leaves it: a curve bent by `tension` (-1..1, 0 = straight), or a HOLD (a stair).
// No JUCE in here: the shapes and the editing operations are tested without the plugin.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mt {

struct CurvePoint {
    float x = 0, y = 0;
    float tension = 0;  // -1..1: <0 bows up early (fast start), >0 bows late (slow start), 0 = straight
    bool hold = false;  // the value stays at y until the next point (a step)
};

struct Envelope {
    std::vector<CurvePoint> pts;  // sorted by x
    bool empty() const { return pts.empty(); }
    /// The value at x (before the first point: its y; after the last: its y).
    float at(double x) const;
    void sort();
    /// Removes the points with x in [x0, x1] (inclusive, with a tiny tolerance).
    void erase(double x0, double x1);
    /// Puts `p` in, replacing points in [x0, x1] first.
    void replace(double x0, double x1, const std::vector<CurvePoint>& p);
    /// Adds one point (replacing a point at the same x).
    void add(const CurvePoint& p);
    void clamp(float length);
};

/// The value of a segment from y0 to y1 at u (0..1) with `tension`.
float shapeSegment(float y0, float y1, float u, float tension);

// ---- the shape library ---------------------------------------------------------------------------------------------
enum class Shape : int {
    Sine, Triangle, SawUp, SawDown, Square, Pulse,
    RampUp, RampDown, ExpRise, ExpFall, LogRise, LogFall, SCurve, Swell,
    Adsr, Pump, Bounce, StairsUp, StairsDown,
    RandomSH, SmoothRandom, Drunk, Chaos, Euclid, Accelerate, Decelerate, HalfSine, Flat,
    Count
};
const char* shapeName(Shape s);     // "SINE", "SAW UP" ...
const char* shapeHint(Shape s);     // one line for the tooltip
Shape shapeFromName(const std::string& name);  // case-insensitive; Shape::Count when unknown

struct ShapeOptions {
    double x0 = 0, x1 = 16;   // the range it fills (steps)
    double cycles = 1;        // repeats in the range (LFO shapes), or the count for stairs / gates / bounces
    double phase = 0;         // 0..1
    float lo = 0, hi = 1;     // the output range
    float amount = 0.5f;      // shape-specific: pulse width, curve depth, randomness, ADSR sustain, Euclid fill...
    uint32_t seed = 1;
};
/// The points for `shape` over [x0, x1].
std::vector<CurvePoint> makeShape(Shape shape, const ShapeOptions& o);

// ---- operations (on the points with x in [x0, x1]) -------------------------------------------------------------------
void invert(Envelope& e, double x0, double x1);                 // y -> 1 - y
void reverse(Envelope& e, double x0, double x1);                // mirror in time
void scaleRange(Envelope& e, double x0, double x1, float lo, float hi);  // squeeze 0..1 into lo..hi
void offset(Envelope& e, double x0, double x1, float dy);
void smooth(Envelope& e, double x0, double x1, float amount);   // rounds corners (resamples and averages)
void quantizeX(Envelope& e, double x0, double x1, double grid); // snaps points to the grid (steps)
void quantizeY(Envelope& e, double x0, double x1, int levels);  // snaps values to `levels` levels
void randomize(Envelope& e, double x0, double x1, float amount, uint32_t seed);
void thin(Envelope& e, double x0, double x1, float tolerance);  // drops points a straight line can stand in for
void shiftTime(Envelope& e, double dx, double length);          // moves the whole curve, wrapping at `length`
void stretch(Envelope& e, double x0, double x1, double factor); // stretches about x0 (0.5 = twice as fast)
void repeatRange(Envelope& e, double x0, double x1, double length);  // copies [x0, x1) to fill up to `length`

/// The curve as one 0..127 value per step (the value at each step's start).
std::vector<int> bakeToSteps(const Envelope& e, int length);
/// Step values (0..127, -1 = none) as a held curve.
Envelope fromSteps(const std::vector<int>& values);

}  // namespace mt
