#include "curves.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <random>

namespace mt {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kEps = 1e-6;
inline float clamp01(double v) { return float(v < 0 ? 0 : v > 1 ? 1 : v); }
inline bool inRange(double x, double x0, double x1) { return x >= x0 - kEps && x <= x1 + kEps; }
}  // namespace

// ---- Envelope ------------------------------------------------------------------------------------------------------
float shapeSegment(float y0, float y1, float u, float tension) {
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    float g = u;
    if (std::abs(tension) > 1e-4f) {
        const double k = double(tension) * 6.0;
        g = float((std::exp(k * u) - 1.0) / (std::exp(k) - 1.0));
    }
    return y0 + (y1 - y0) * g;
}

float Envelope::at(double x) const {
    if (pts.empty()) return 0.f;
    // the last point with p.x <= x
    auto it = std::upper_bound(pts.begin(), pts.end(), x, [](double v, const CurvePoint& p) { return v < double(p.x); });
    if (it == pts.begin()) return pts.front().y;
    const size_t i = size_t(it - pts.begin()) - 1;
    if (i + 1 >= pts.size()) return pts.back().y;
    const auto& p = pts[i];
    const auto& q = pts[i + 1];
    if (p.hold) return p.y;
    const double w = double(q.x) - double(p.x);
    if (w <= 0) return q.y;
    return shapeSegment(p.y, q.y, float((x - p.x) / w), p.tension);
}

void Envelope::sort() {
    std::stable_sort(pts.begin(), pts.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.x < b.x; });
}

void Envelope::erase(double x0, double x1) {
    pts.erase(std::remove_if(pts.begin(), pts.end(), [&](const CurvePoint& p) { return inRange(p.x, x0, x1); }), pts.end());
}

void Envelope::replace(double x0, double x1, const std::vector<CurvePoint>& p) {
    erase(x0, x1);
    pts.insert(pts.end(), p.begin(), p.end());
    sort();
}

void Envelope::add(const CurvePoint& p) {
    pts.erase(std::remove_if(pts.begin(), pts.end(), [&](const CurvePoint& q) { return std::abs(q.x - p.x) < 1e-4; }), pts.end());
    pts.push_back(p);
    sort();
}

void Envelope::clamp(float length) {
    for (auto& p : pts) {
        p.x = std::max(0.f, std::min(length, p.x));
        p.y = clamp01(p.y);
        p.tension = std::max(-1.f, std::min(1.f, p.tension));
    }
    sort();
}

// ---- shapes --------------------------------------------------------------------------------------------------------
namespace {
struct ShapeInfo { Shape s; const char* name; const char* hint; };
const ShapeInfo kShapes[] = {
    {Shape::Sine, "SINE", "Smooth LFO wave; CYCLES = repeats, PHASE shifts it"},
    {Shape::Triangle, "TRIANGLE", "Straight up and down"},
    {Shape::SawUp, "SAW UP", "Rises, then drops back"},
    {Shape::SawDown, "SAW DOWN", "Drops, then jumps back up"},
    {Shape::Square, "SQUARE", "On / off, half and half"},
    {Shape::Pulse, "PULSE", "On / off; AMOUNT = pulse width"},
    {Shape::RampUp, "RAMP UP", "One straight rise over the range"},
    {Shape::RampDown, "RAMP DOWN", "One straight fall over the range"},
    {Shape::ExpRise, "EXP RISE", "Slow start, fast finish; AMOUNT = curve depth"},
    {Shape::ExpFall, "EXP FALL", "Fast drop that settles (a decay); AMOUNT = depth"},
    {Shape::LogRise, "LOG RISE", "Fast start that levels off; AMOUNT = depth"},
    {Shape::LogFall, "LOG FALL", "Slow start, then falls away; AMOUNT = depth"},
    {Shape::SCurve, "S-CURVE", "Eases in and out; AMOUNT = steepness"},
    {Shape::Swell, "SWELL", "Up to the top in the middle and back down"},
    {Shape::Adsr, "ADSR", "Attack, decay, sustain (AMOUNT), release; CYCLES = repeats"},
    {Shape::Pump, "PUMP", "Sidechain duck and recover; CYCLES = pumps (4 = every beat in a bar)"},
    {Shape::Bounce, "BOUNCE", "A ball bouncing to rest; CYCLES = bounces"},
    {Shape::StairsUp, "STAIRS UP", "Rising steps; CYCLES = number of steps"},
    {Shape::StairsDown, "STAIRS DOWN", "Falling steps; CYCLES = number of steps"},
    {Shape::RandomSH, "RANDOM S&H", "Random held values; CYCLES = how many"},
    {Shape::SmoothRandom, "SMOOTH RANDOM", "Random values joined smoothly; CYCLES = how many"},
    {Shape::Drunk, "DRUNK WALK", "Wanders from the middle; AMOUNT = stride"},
    {Shape::Chaos, "CHAOS", "Logistic-map chaos (never repeats); AMOUNT = wildness"},
    {Shape::Euclid, "EUCLID GATES", "Evenly spread on/off gates; CYCLES = steps, AMOUNT = how many on"},
    {Shape::Accelerate, "ACCELERATE", "Wave that speeds up across the range"},
    {Shape::Decelerate, "DECELERATE", "Wave that slows down across the range"},
    {Shape::HalfSine, "ARCH", "Half-sine arches; CYCLES = arches"},
    {Shape::Flat, "FLAT", "A constant value (AMOUNT)"},
};

// one cycle of a periodic shape, as knots on [0, 1] (a knot at 1 and the next cycle's knot at 0 make a jump)
struct Knot { double f; double y; float tension; bool hold; };

std::vector<CurvePoint> periodic(const std::vector<Knot>& knots, const ShapeOptions& o, double cycles) {
    cycles = std::max(1e-3, cycles);
    Envelope full;
    const int k0 = int(std::floor(o.phase)) - 1, k1 = int(std::ceil(cycles + o.phase)) + 1;
    for (int k = k0; k <= k1; ++k)
        for (const auto& kn : knots) full.pts.push_back({float(k + kn.f - o.phase), float(kn.y), kn.tension, kn.hold});
    full.sort();
    std::vector<CurvePoint> out;
    // the point governing t = 0 (last at or before it)
    const CurvePoint* gov = nullptr;
    for (const auto& p : full.pts)
        if (p.x <= 1e-9) gov = &p;
    out.push_back({0.f, full.at(0.0), gov ? gov->tension : 0.f, gov ? gov->hold : false});
    for (const auto& p : full.pts)
        if (p.x > 1e-9 && p.x < cycles - 1e-9) out.push_back(p);
    out.push_back({float(cycles), full.at(cycles - 1e-7), 0.f, false});
    // to x, and the output range
    const double w = o.x1 - o.x0;
    for (auto& p : out) {
        p.x = float(o.x0 + double(p.x) / cycles * w);
        p.y = float(o.lo + (o.hi - o.lo) * clamp01(p.y));
    }
    return out;
}

template <typename F>
std::vector<CurvePoint> sampled(const ShapeOptions& o, int count, F f) {
    count = std::max(2, std::min(2048, count));
    std::vector<CurvePoint> out;
    out.reserve(size_t(count) + 1);
    for (int i = 0; i <= count; ++i) {
        const double u = double(i) / count;
        out.push_back({float(o.x0 + u * (o.x1 - o.x0)), float(o.lo + (o.hi - o.lo) * clamp01(f(u))), 0.f, false});
    }
    Envelope e;
    e.pts = out;
    thin(e, o.x0, o.x1, 0.0015f);
    return e.pts;
}

std::vector<CurvePoint> line(const ShapeOptions& o, double y0, double y1, float tension) {
    return {{float(o.x0), float(o.lo + (o.hi - o.lo) * y0), tension, false}, {float(o.x1), float(o.lo + (o.hi - o.lo) * y1), 0.f, false}};
}

std::vector<CurvePoint> heldValues(const ShapeOptions& o, const std::vector<double>& v, bool smoothJoin) {
    std::vector<CurvePoint> out;
    const int n = int(v.size());
    for (int i = 0; i < n; ++i)
        out.push_back({float(o.x0 + (o.x1 - o.x0) * i / n), float(o.lo + (o.hi - o.lo) * clamp01(v[size_t(i)])), 0.f, !smoothJoin});
    // the end: hold the last value to x1 (or finish the smooth line on it)
    out.push_back({float(o.x1), out.back().y, 0.f, false});
    return out;
}
}  // namespace

const char* shapeName(Shape s) {
    for (const auto& i : kShapes)
        if (i.s == s) return i.name;
    return "?";
}
const char* shapeHint(Shape s) {
    for (const auto& i : kShapes)
        if (i.s == s) return i.hint;
    return "";
}
Shape shapeFromName(const std::string& name) {
    std::string u;
    for (char c : name) u.push_back(char(std::toupper((unsigned char)c)));
    for (const auto& i : kShapes)
        if (u == i.name) return i.s;
    return Shape::Count;
}

std::vector<CurvePoint> makeShape(Shape shape, const ShapeOptions& oIn) {
    ShapeOptions o = oIn;
    if (o.x1 < o.x0) std::swap(o.x0, o.x1);
    if (o.x1 - o.x0 < 1e-3) o.x1 = o.x0 + 1e-3;
    const double cyc = std::max(1e-3, o.cycles);
    const int n = std::max(1, int(std::lround(cyc)));
    const double a = std::max(0.0, std::min(1.0, double(o.amount)));
    std::mt19937 rng(o.seed ? o.seed : 1u);
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    const int dense = int(std::min(2048.0, std::max(32.0, 32.0 * cyc)));
    switch (shape) {
        case Shape::Sine:
            return sampled(o, dense, [&](double u) { return 0.5 + 0.5 * std::sin(2 * kPi * (cyc * u + o.phase)); });
        case Shape::Triangle:
            return periodic({{0, 0, 0, false}, {0.5, 1, 0, false}, {1, 0, 0, false}}, o, cyc);
        case Shape::SawUp:
            return periodic({{0, 0, 0, false}, {1, 1, 0, false}}, o, cyc);
        case Shape::SawDown:
            return periodic({{0, 1, 0, false}, {1, 0, 0, false}}, o, cyc);
        case Shape::Square:
            return periodic({{0, 1, 0, true}, {0.5, 0, 0, true}}, o, cyc);
        case Shape::Pulse: {
            const double w = std::max(0.02, std::min(0.98, a));
            return periodic({{0, 1, 0, true}, {w, 0, 0, true}}, o, cyc);
        }
        case Shape::RampUp: return line(o, 0, 1, 0);
        case Shape::RampDown: return line(o, 1, 0, 0);
        case Shape::ExpRise: return line(o, 0, 1, float(0.2 + 0.8 * a));
        case Shape::ExpFall: return line(o, 1, 0, -float(0.2 + 0.8 * a));
        case Shape::LogRise: return line(o, 0, 1, -float(0.2 + 0.8 * a));
        case Shape::LogFall: return line(o, 1, 0, float(0.2 + 0.8 * a));
        case Shape::SCurve: {
            const double k = 2.0 + a * 10.0;
            return sampled(o, 64, [&](double u) {
                const double s0 = 1.0 / (1.0 + std::exp(k * 0.5)), s1 = 1.0 / (1.0 + std::exp(-k * 0.5));
                return (1.0 / (1.0 + std::exp(-k * (u - 0.5))) - s0) / (s1 - s0);
            });
        }
        case Shape::Swell: {
            const float t = float(0.6 * (a - 0.5));
            return periodic({{0, 0, t, false}, {0.5, 1, -t, false}, {1, 0, 0, false}}, o, cyc);
        }
        case Shape::Adsr: {
            const double s = a;
            return periodic({{0, 0, -0.3f, false}, {0.08, 1, -0.5f, false}, {0.3, s, 0, false}, {0.7, s, -0.5f, false}, {1, 0, 0, false}}, o, cyc);
        }
        case Shape::Pump:
            return periodic({{0, 0, float(-0.3 - 0.6 * a), false}, {0.6, 1, 0, false}, {1, 1, 0, false}}, o, cyc);
        case Shape::Bounce:
            return sampled(o, std::max(128, 48 * n), [&](double u) {
                // each bounce shorter and lower than the last
                const double r = 0.55 + 0.3 * a;  // energy kept per bounce
                double t = u, len = (1 - r) / (1 - std::pow(r, n)), h = 1.0;
                for (int b = 0; b < n; ++b) {
                    if (t <= len || b == n - 1) {
                        const double x = std::min(1.0, t / len);
                        return h * (1.0 - std::pow(2 * x - 1, 2));
                    }
                    t -= len;
                    len *= r;
                    h *= r;
                }
                return 0.0;
            });
        case Shape::StairsUp:
        case Shape::StairsDown: {
            const int k = std::max(2, n);
            std::vector<double> v;
            for (int i = 0; i < k; ++i) v.push_back(double(i) / (k - 1));
            if (shape == Shape::StairsDown) std::reverse(v.begin(), v.end());
            return heldValues(o, v, false);
        }
        case Shape::RandomSH:
        case Shape::SmoothRandom: {
            std::vector<double> v;
            for (int i = 0; i < std::max(1, n); ++i) v.push_back(uni(rng));
            if (shape == Shape::RandomSH) return heldValues(o, v, false);
            // cosine-joined random values
            v.push_back(v.front());
            const int k = int(v.size()) - 1;
            return sampled(o, std::max(64, 16 * k), [&](double u) {
                const double p = u * k;
                const int i = std::min(k - 1, int(p));
                const double f = (1 - std::cos((p - i) * kPi)) * 0.5;
                return v[size_t(i)] * (1 - f) + v[size_t(i + 1)] * f;
            });
        }
        case Shape::Drunk: {
            const int k = std::max(2, n);
            std::vector<double> v;
            double y = 0.5;
            const double stride = 0.05 + 0.45 * a;
            for (int i = 0; i < k; ++i) {
                v.push_back(y);
                y += (uni(rng) * 2 - 1) * stride;
                if (y < 0) y = -y;
                if (y > 1) y = 2 - y;
            }
            std::vector<CurvePoint> out;
            for (int i = 0; i < k; ++i)
                out.push_back({float(o.x0 + (o.x1 - o.x0) * i / (k - 1)), float(o.lo + (o.hi - o.lo) * v[size_t(i)]), 0.f, false});
            return out;
        }
        case Shape::Chaos: {
            const int k = std::max(2, n);
            const double r = 3.57 + 0.43 * a;
            double x = 0.1 + 0.8 * uni(rng);
            std::vector<double> v;
            for (int i = 0; i < 20; ++i) x = r * x * (1 - x);  // settle onto the attractor
            for (int i = 0; i < k; ++i) { v.push_back(x); x = r * x * (1 - x); }
            return heldValues(o, v, true);
        }
        case Shape::Euclid: {
            const int steps = std::max(1, n);
            const int hits = std::max(0, std::min(steps, int(std::lround(a * steps))));
            std::vector<double> v;
            for (int i = 0; i < steps; ++i) {
                // Bresenham spread (the same pattern as Bjorklund's, rotated)
                const int rot = int(std::lround(o.phase * steps));
                const int j = ((i + rot) % steps + steps) % steps;
                v.push_back(((j * hits) % steps) < hits ? 1.0 : 0.0);
            }
            auto pts = heldValues(o, v, false);
            Envelope e;
            e.pts = pts;
            thin(e, o.x0, o.x1, 0.0001f);
            return e.pts;
        }
        case Shape::Accelerate:
        case Shape::Decelerate: {
            const double pw = 1.0 + 2.0 * a;
            const bool acc = shape == Shape::Accelerate;
            return sampled(o, std::max(64, int(64 * cyc * pw)), [&](double u) {
                const double w = acc ? std::pow(u, pw) : std::pow(u, 1.0 / pw);
                return 0.5 - 0.5 * std::cos(2 * kPi * (cyc * w + o.phase));
            });
        }
        case Shape::HalfSine:
            return sampled(o, dense, [&](double u) {
                const double p = std::fmod(cyc * u + o.phase, 1.0);
                return std::sin(kPi * (p < 0 ? p + 1 : p));
            });
        case Shape::Flat:
        case Shape::Count:
            break;
    }
    return line(o, a, a, 0);
}

// ---- operations ----------------------------------------------------------------------------------------------------
void invert(Envelope& e, double x0, double x1) {
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.y = 1.f - p.y;
}

void reverse(Envelope& e, double x0, double x1) {
    std::vector<CurvePoint> in, out;
    for (const auto& p : e.pts)
        if (inRange(p.x, x0, x1)) in.push_back(p);
    if (in.size() < 2) return;
    for (int i = int(in.size()) - 1; i >= 0; --i) {
        const float nx = float(x0 + x1 - in[size_t(i)].x);
        if (i == 0) { out.push_back({nx, in[0].y, 0.f, false}); break; }
        const auto& prev = in[size_t(i - 1)];  // the segment prev -> in[i] now runs backwards from nx
        if (prev.hold) {
            out.push_back({nx, in[size_t(i)].y, 0.f, false});
            out.push_back({nx, prev.y, 0.f, true});
        } else {
            out.push_back({nx, in[size_t(i)].y, -prev.tension, false});
        }
    }
    e.replace(x0, x1, out);
}

void scaleRange(Envelope& e, double x0, double x1, float lo, float hi) {
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.y = clamp01(lo + (hi - lo) * p.y);
}

void offset(Envelope& e, double x0, double x1, float dy) {
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.y = clamp01(p.y + dy);
}

void smooth(Envelope& e, double x0, double x1, float amount) {
    if (e.pts.size() < 2 || x1 - x0 < 1e-3) return;
    const int per = 16;  // samples per step
    const int n = std::max(4, std::min(4096, int((x1 - x0) * per)));
    std::vector<double> v(size_t(n) + 1);
    for (int i = 0; i <= n; ++i) v[size_t(i)] = e.at(x0 + (x1 - x0) * i / n);
    const int win = std::max(1, int(amount * 2.0 * per));  // up to +-2 steps
    std::vector<double> s(v.size());
    for (int i = 0; i <= n; ++i) {
        double acc = 0, wsum = 0;
        for (int k = -win; k <= win; ++k) {
            const int j = std::max(0, std::min(n, i + k));
            const double w = 1.0 - std::abs(double(k)) / (win + 1);
            acc += v[size_t(j)] * w;
            wsum += w;
        }
        s[size_t(i)] = acc / wsum;
    }
    std::vector<CurvePoint> out;
    for (int i = 0; i <= n; ++i) out.push_back({float(x0 + (x1 - x0) * i / n), clamp01(s[size_t(i)]), 0.f, false});
    e.replace(x0, x1, out);
    thin(e, x0, x1, 0.0015f);
}

void quantizeX(Envelope& e, double x0, double x1, double grid) {
    if (grid <= 0) return;
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.x = float(std::round(p.x / grid) * grid);
    e.sort();
    // one point per grid line (the last one wins, as when drawing)
    std::vector<CurvePoint> out;
    for (const auto& p : e.pts) {
        if (!out.empty() && std::abs(out.back().x - p.x) < 1e-5 && inRange(p.x, x0, x1)) out.back() = p;
        else out.push_back(p);
    }
    e.pts = out;
}

void quantizeY(Envelope& e, double x0, double x1, int levels) {
    if (levels < 2) return;
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.y = float(std::round(p.y * (levels - 1)) / (levels - 1));
}

void randomize(Envelope& e, double x0, double x1, float amount, uint32_t seed) {
    std::mt19937 rng(seed ? seed : 1u);
    std::uniform_real_distribution<float> uni(-1.f, 1.f);
    for (auto& p : e.pts)
        if (inRange(p.x, x0, x1)) p.y = clamp01(p.y + uni(rng) * amount * 0.5f);
}

void thin(Envelope& e, double x0, double x1, float tol) {
    bool changed = true;
    while (changed && e.pts.size() > 2) {
        changed = false;
        std::vector<CurvePoint> out;
        out.reserve(e.pts.size());
        out.push_back(e.pts[0]);
        for (size_t i = 1; i + 1 < e.pts.size(); ++i) {
            const auto& a = out.back();
            const auto& b = e.pts[i];
            const auto& c = e.pts[i + 1];
            bool drop = false;
            if (inRange(b.x, x0, x1) && !a.hold && !b.hold && std::abs(a.tension) < 1e-4f && std::abs(b.tension) < 1e-4f &&
                c.x - a.x > 1e-6f && b.x - a.x > 1e-6f && c.x - b.x > 1e-6f) {
                const float lin = a.y + (c.y - a.y) * (b.x - a.x) / (c.x - a.x);
                drop = std::abs(lin - b.y) <= tol;
            } else if (inRange(b.x, x0, x1) && a.hold && b.hold && std::abs(a.y - b.y) <= tol) {
                drop = true;  // a held value repeated
            }
            if (drop) changed = true;
            else out.push_back(b);
        }
        out.push_back(e.pts.back());
        e.pts = out;
    }
}

void shiftTime(Envelope& e, double dx, double length) {
    if (e.pts.empty() || length <= 0) return;
    // a point at (or past) the end only marks where the last segment stops: the wrap takes its place
    e.pts.erase(std::remove_if(e.pts.begin(), e.pts.end(), [&](const CurvePoint& p) { return p.x >= length - kEps; }), e.pts.end());
    if (e.pts.empty()) return;
    double src = std::fmod(-dx, length);
    if (src < 0) src += length;
    const float startVal = e.at(src);
    for (auto& p : e.pts) {
        double x = std::fmod(double(p.x) + dx, length);
        if (x < 0) x += length;
        p.x = float(x);
    }
    e.sort();
    if (e.pts.front().x > 1e-4f) {
        const auto& gov = e.pts.back();  // the segment that now runs across the start
        e.pts.insert(e.pts.begin(), CurvePoint{0.f, startVal, gov.hold ? 0.f : gov.tension, gov.hold});
    }
}

void stretch(Envelope& e, double x0, double x1, double factor) {
    if (factor <= 0) return;
    std::vector<CurvePoint> moved;
    for (const auto& p : e.pts)
        if (inRange(p.x, x0, x1)) {
            auto q = p;
            q.x = float(x0 + (p.x - x0) * factor);
            moved.push_back(q);
        }
    const double nx1 = x0 + (x1 - x0) * factor;
    e.erase(x0, std::max(x1, nx1));
    e.pts.insert(e.pts.end(), moved.begin(), moved.end());
    e.sort();
}

void repeatRange(Envelope& e, double x0, double x1, double length) {
    const double w = x1 - x0;
    if (w <= 1e-3) return;
    std::vector<CurvePoint> src;
    for (const auto& p : e.pts)
        if (inRange(p.x, x0, x1)) src.push_back(p);
    if (src.empty()) return;
    e.pts.erase(std::remove_if(e.pts.begin(), e.pts.end(), [&](const CurvePoint& p) { return p.x > x1 + kEps && p.x <= length + kEps; }),
                e.pts.end());
    for (double off = w; x0 + off < length - kEps; off += w)
        for (auto p : src) {
            p.x = float(p.x + off);
            if (p.x <= length + kEps) e.pts.push_back(p);
        }
    e.sort();
}

std::vector<int> bakeToSteps(const Envelope& e, int length) {
    std::vector<int> v(size_t(std::max(0, length)), -1);
    if (e.empty()) return v;
    for (int i = 0; i < length; ++i) v[size_t(i)] = int(std::lround(e.at(i) * 127.0));
    return v;
}

Envelope fromSteps(const std::vector<int>& values) {
    Envelope e;
    for (size_t i = 0; i < values.size(); ++i)
        if (values[i] >= 0) e.pts.push_back({float(i), float(std::min(127, values[i])) / 127.f, 0.f, true});
    return e;
}

}  // namespace mt
