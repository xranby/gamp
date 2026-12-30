/*
 * Author: Xerxes Rånby
 * Copyright Gothel Software e.K.
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */

// A new year's greeting to breathe with: a lotus on a pond at night, and 2027 fireflies. Its breath begins at ten a minute and
// slows down to less than five. Now and then something wakes one up, and then lets go for longer: that is how bodies calm down.
//
// It begins with what gamp is: four letters. Any key goes on from there, and I shows them again.
//
// H starts a tour of what it is made of: left and right turn its pages, up and down (or the wheel, or a finger) change
// what a page shows, space shows it in another way, and Escape goes back to breathing. D lets a drop fall: where its wave
// is, one sees what all this really is. M is for the music, F for the whole display, and Escape ends it.
//
// One page has ftlc compile a formula to machine code while the picture moves. It is found by the environment variable
// FTLC, in gamp's directory or on the PATH; without it the page uses what was compiled with this program.
//   -flow FILE   a formula of yours, compiled again whenever the file is saved, like: x = r * cos(a); y = r * sin(a);
//   -nointro     begins at the pond, -quiet is without music
//   -detail N    1 to 4: how fine sky and water are. Without it that follows from how fast the pictures come.
//   -shot FILE [-time SECONDS | -intro SECONDS] [-page N] [-knob V] [-toggle]   writes a picture (PPM), and ends

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include <gamp/Gamp.hpp>
#include <gamp/graph/OutlineShape.hpp>
#include <gamp/render/gl/GLCapabilities.hpp>
#include <gamp/render/gl/GLContext.hpp>
#include <gamp/wt/Window.hpp>
#include <jau/font/typecast2/font.hpp>

#include <GLES2/gl2.h>
#include <SDL2/SDL.h>

using namespace gamp::wt;
using namespace gamp::wt::event;
using namespace gamp::render;
using namespace gamp::render::gl;

namespace {

constexpr int lights = 2027;
constexpr float pi = 3.14159265f, golden_angle = 2.39996323f;
constexpr float breath_seconds = 10;    // on the tour

float smooth(float a, float b, float v) {
    v = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
    return v * v * (3 - 2 * v);
}
float mix(float a, float b, float k) { return a + (b - a) * k; }

struct Color { float r, g, b; };
constexpr Color white{1, 1, 1}, gold{1, 0.80f, 0.45f}, rose{1, 0.50f, 0.62f}, violet{0.62f, 0.45f, 1}, teal{0.35f, 0.85f, 0.88f};
Color mix(Color a, Color b, float k) { return {mix(a.r, b.r, k), mix(a.g, b.g, k), mix(a.b, b.b, k)}; }

//
// Outlines, and gamp's triangles of them
//

struct Corner { float x, y; bool on; };
typedef std::vector<Corner> Contour;

/** What Typecast2 makes of a glyph for us: its contours, with their quadratic curves. */
class Contours {
  public:
    typedef size_t size_type;
    std::vector<Contour> all;
    jau::math::geom::AABBox3f box;

    size_type outlineCount() const noexcept { return all.size(); }
    size_type vertexCount() const noexcept {
        size_t n = 0;
        for(const Contour& c : all) { n += c.size(); }
        return n;
    }
    const jau::math::geom::AABBox3f& bounds() const noexcept { return box; }
    bool isComplex() const noexcept { return false; }
    std::string toString() const noexcept { return "Contours"; }
};

struct Builder : public jau::font::typecast2::OutlineShapeBuilder<Contours> {
    std::shared_ptr<Contours> glyph(float em, const jau::font::typecast2::ot::Glyph& g) noexcept {
        auto to = std::make_shared<Contours>();
        std::vector<Corner> raw;
        for(uint32_t i = 0; i < g.pointCount(); ++i) {
            const auto& p = g.point(i);
            raw.push_back({float(p.x()) / em, float(p.y()) / em, p.onCurve()});
            if( !p.endOfContour() ) {
                continue;
            }
            // Between two points beside the curve there is one on it.
            Contour c;
            for(size_t k = 0; k < raw.size(); ++k) {
                const Corner a = raw[k], b = raw[(k + 1) % raw.size()];
                c.push_back(a);
                if( !a.on && !b.on ) {
                    c.push_back({(a.x + b.x) / 2, (a.y + b.y) / 2, true});
                }
            }
            // TrueType turns the other way than gamp.
            std::reverse(c.begin(), c.end());
            const auto first = std::find_if(c.begin(), c.end(), [](const Corner& q) { return q.on; });
            std::rotate(c.begin(), first, c.end());
            for(const Corner& q : c) { to->box.resize(q.x, q.y, 0); }
            if( c.size() > 2 ) {
                to->all.push_back(c);
            }
            raw.clear();
        }
        return to;
    }
    std::shared_ptr<Contours> none(float, const jau::math::geom::AABBox3f&) noexcept { return std::make_shared<Contours>(); }
    Builder() noexcept {
        buildShape = jau::bind_member(this, &Builder::glyph);
        buildEmptyShape = jau::bind_member(this, &Builder::none);
    }
};

/** A corner of a triangle, and gamp's curve parameters: both zero for the inside of an outline. */
struct Point { float x, y, u, v; };

/** Appends the triangles of closed contours: counterclockwise ones, and clockwise ones for holes. */
void triangles(const std::vector<Contour>& contours, float dx, std::vector<Point>& to) {
    gamp::graph::OutlineShape shape;
    shape.setIsQuadraticNurbs();
    for(const Contour& c : contours) {
        shape.moveTo(c[0].x, c[0].y, 0);
        const auto at = [&c](size_t k) -> const Corner& { return c[k % c.size()]; };
        for(size_t k = 1; k <= c.size(); ++k) {
            if( at(k).on ) {
                shape.lineTo(at(k).x, at(k).y, 0);
            } else {
                shape.quadTo(at(k).x, at(k).y, 0, at(k + 1).x, at(k + 1).y, 0);
                ++k;
            }
        }
        shape.closePath();
    }
    for(const auto& t : shape.getTriangles()) {
        for(const auto& v : t->vertices()) {
            to.push_back({v.coord().x + dx, v.coord().y, v.texCoord().x, v.texCoord().y});
        }
    }
}

Contour ellipse(float r, bool hole) {
    Contour c;
    constexpr int parts = 12;
    for(int i = 0; i < parts; ++i) {
        const float a = 2 * pi * float(i) / parts, half = pi / parts;
        c.push_back({r * std::cos(a), r * std::sin(a), true});
        c.push_back({r / std::cos(half) * std::cos(a + half), r / std::cos(half) * std::sin(a + half), false});
    }
    if( hole ) {
        std::reverse(c.begin() + 1, c.end());
    }
    return c;
}

/** An umbrella, which is what a gamp is: its canopy, and its handle. */
std::vector<Contour> umbrella() {
    Contour canopy{{-1, 0, true}, {-1, 1, false}, {0, 1, true}, {1, 1, false}, {1, 0, true}, {0.67f, 0.24f, false}, {0.34f, 0, true},
                   {0, 0.24f, false}, {-0.34f, 0, true}, {-0.67f, 0.24f, false}};
    std::reverse(canopy.begin() + 1, canopy.end());
    Contour handle{{-0.045f, 0.05f, true}, {-0.045f, -0.80f, true}, {-0.045f, -1.10f, false}, {0.22f, -1.10f, true}, {0.46f, -1.10f, false}, {0.46f, -0.82f, true},
                   {0.37f, -0.82f, true}, {0.37f, -1.01f, false}, {0.22f, -1.01f, true}, {0.045f, -1.01f, false}, {0.045f, -0.80f, true}, {0.045f, 0.05f, true}};
    return {canopy, handle};
}

Contour rounded(float w, float h, float r, bool hole) {
    Contour c{{r, 0, true}, {w - r, 0, true}, {w, 0, false}, {w, r, true}, {w, h - r, true}, {w, h, false}, {w - r, h, true},
              {r, h, true}, {0, h, false}, {0, h - r, true}, {0, r, true}, {0, 0, false}};
    if( hole ) {
        std::reverse(c.begin() + 1, c.end());
    }
    return c;
}

/** From (0, 0) up to (0, 1): four curves. */
Contour petal(float thinner, bool hole) {
    const float w = 1 - thinner * 4, h = 1 - thinner * 2.6f, y = thinner * 1.6f;
    Contour c{{0, y, true}, {0.30f * w, y + 0.22f * h, false}, {0.23f * w, y + 0.58f * h, true}, {0.175f * w, y + 0.86f * h, false},
              {0, y + h, true}, {-0.175f * w, y + 0.86f * h, false}, {-0.23f * w, y + 0.58f * h, true}, {-0.30f * w, y + 0.22f * h, false}};
    if( hole ) {
        std::reverse(c.begin() + 1, c.end());
    }
    return c;
}

/**
 * The same with each curve in parts. gamp fills the straight inside of an outline first, and that
 * has to stay clear of the hole: thin lines need short curves.
 */
Contour fine(const Contour& c, int parts) {
    Contour to{c[0]};
    for(size_t k = 1; k <= c.size(); ++k) {
        const Corner &a = to.back(), &m = c[k % c.size()];
        if( m.on ) {
            to.push_back(m);
            continue;
        }
        const Corner &b = c[++k % c.size()], from = a;
        for(int i = 1; i <= parts; ++i) {
            const float t0 = float(i - 1) / float(parts), t1 = float(i) / float(parts);
            const auto at = [](float p, float q, float e, float s, float t) { return mix(mix(p, q, s), mix(q, e, s), t); };
            to.push_back({at(from.x, m.x, b.x, t0, t1), at(from.y, m.y, b.y, t0, t1), false});
            to.push_back({at(from.x, m.x, b.x, t1, t1), at(from.y, m.y, b.y, t1, t1), true});
        }
    }
    to.pop_back();  // the first again
    return to;
}

//
// Formulas for the lights, for ftlc
//

typedef void (*Flow)(float* xy, int n, float t);

#define EACH_LIGHT(...) \
    for(int i = 0; i < n; ++i) { \
        const float u = (float(i) + 0.5f) / float(n), r = std::sqrt(u), a = float(i) * golden_angle; \
        float x = 0, y = 0; \
        __VA_ARGS__ \
        (void)a, (void)r; \
        xy[2 * i] = x, xy[2 * i + 1] = y; \
    }
/** A formula as text, and as a function for when there is no ftlc. */
#define FORMULA(name, ...) {name, #__VA_ARGS__, [](float* xy, int n, float t) { using std::sin; using std::cos; EACH_LIGHT(__VA_ARGS__) }}

struct Formula { const char* name; std::string text; Flow flow; };

std::vector<Formula> formulas{
    FORMULA("Sunflower", x = r * cos(a + t / 9); y = r * sin(a + t / 9);),
    FORMULA("Heart", float s = r * (0.9f + 0.1f * sin(t * 2)); float k = sin(a); x = s * k * k * k;
            y = s * (0.8f * cos(a) - 0.3f * cos(2 * a) - 0.12f * cos(3 * a) - 0.06f * cos(4 * a));),
    FORMULA("Galaxy", float w = a - t / 4; float arm = 0.35f * sin(2 * w + 6 * r); x = r * cos(w + arm); y = 0.6f * r * sin(w + arm);),
    FORMULA("Rose", float k = cos(2.5f * a) * (0.85f + 0.15f * r); x = k * cos(a + t / 7); y = k * sin(a + t / 7);),
    FORMULA("Water", x = 2 * u - 1; y = 0.5f * sin(a) * r + 0.18f * sin(7 * u + t) + 0.09f * cos(17 * u - t);),
    FORMULA("Infinity", float w = 6.2832f * u + t / 5; float d = 1 + sin(w) * sin(w); x = cos(w) / d + 0.05f * cos(a);
            y = 1.2f * sin(w) * cos(w) / d + 0.05f * sin(a);),
};

class Compiler {
    std::string m_ftlc, m_dir, m_error;
    std::thread m_thread;
    std::atomic_bool m_done = false;
    bool m_busy = false;
    int m_count = 0;
    double m_ms = 0;
    long m_bytes = 0;
    void* m_lib = nullptr;
    std::vector<void*> m_old;

    std::string file(const char* end) const { return m_dir + "/flow" + std::to_string(m_count) + end; }

  public:
    ~Compiler() {
        if( m_thread.joinable() ) {
            m_thread.join();
        }
        // The libraries stay loaded until the end, as their functions may be in use.
        if( !m_dir.empty() ) {
            ::unlink((m_dir + "/errors").c_str());
            ::rmdir(m_dir.c_str());
        }
    }
    void find(const char* program) {
        std::vector<std::string> places;
        if( const char* e = getenv("FTLC") ) {
            places.emplace_back(e);
        }
        std::string dir(program);
        for(int i = 0; i < 5; ++i) {
            const size_t slash = dir.rfind('/');
            dir = slash == std::string::npos ? "." : dir.substr(0, slash);
            places.push_back(dir + "/ftlc/build/bin/ftlc");
        }
        places.emplace_back("ftlc/build/bin/ftlc");
        std::string path = getenv("PATH") ? getenv("PATH") : "";
        for(size_t at = 0; at < path.size(); ) {
            const size_t end = std::min(path.find(':', at), path.size());
            places.push_back(path.substr(at, end - at) + "/ftlc");
            at = end + 1;
        }
        for(const std::string& p : places) {
            if( ::access(p.c_str(), X_OK) == 0 ) {
                m_ftlc = p;
                break;
            }
        }
        char name[] = "/tmp/gamp-flow-XXXXXX";
        if( !m_ftlc.empty() && ::mkdtemp(name) ) {
            m_dir = name;
        }
    }
    bool there() const { return !m_dir.empty(); }
    bool busy() const { return m_busy; }
    double milliseconds() const { return m_ms; }
    long bytes() const { return m_bytes; }
    const std::string& error() const { return m_error; }

    /** In a thread of its own, for the picture must not wait. */
    void compile(const std::string& formula) {
        if( !there() || m_busy ) {
            return;
        }
        m_busy = true;
        m_done = false;
        ++m_count;
        std::ofstream(file(".c")) << "#include <math.h>\n#define sin sinf\n#define cos cosf\n#define tan tanf\n#define sqrt sqrtf\n"
            "#define exp expf\n#define pow powf\n#define abs fabsf\n"
            "__attribute__((visibility(\"default\"))) void flow(float *xy, int n, float t) {\n"
            "  for (int i = 0; i < n; ++i) {\n"
            "    float u = (i + 0.5f) / n, r = sqrtf(u), a = i * 2.39996323f, x = 0, y = 0;\n" << formula << "\n"
            "    xy[2 * i] = x; xy[2 * i + 1] = y;\n  }\n}\n";
        const std::string command = "'" + m_ftlc + "' -O2 -shared '" + file(".c") + "' -o '" + file(".so") + "' 2> '" + m_dir + "/errors'";
        if( m_thread.joinable() ) {
            m_thread.join();
        }
        m_thread = std::thread([this, command] {
            const auto begin = std::chrono::steady_clock::now();
            const int rc = std::system(command.c_str()); // NOLINT
            m_ms = rc == 0 ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() : -1;
            m_done = true;
        });
    }
    /** The function, once, when it is ready. */
    Flow ready() {
        if( !m_busy || !m_done ) {
            return nullptr;
        }
        m_busy = false;
        m_thread.join();
        m_error.clear();
        Flow flow = nullptr;
        if( m_ms >= 0 ) {
            struct stat st{};
            m_bytes = ::stat(file(".so").c_str(), &st) == 0 ? long(st.st_size) : 0;
            m_lib = SDL_LoadObject(file(".so").c_str());
            flow = m_lib ? reinterpret_cast<Flow>(SDL_LoadFunction(m_lib, "flow")) : nullptr;  // NOLINT
            if( !flow ) {
                m_error = SDL_GetError();
            }
        } else {
            std::ifstream in(m_dir + "/errors");
            std::getline(in, m_error);
            const size_t what = m_error.find("error:");
            m_error = what == std::string::npos ? "ftlc cannot compile this" : m_error.substr(what);
        }
        ::unlink(file(".c").c_str());
        ::unlink(file(".so").c_str());
        return flow;
    }
};

//
// Shaders
//

#define PRECISION "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"

const char* const curve_vertex = R"(
attribute vec4 point;
uniform vec4 place;   // cosine and sine by the size, and where
uniform vec4 fit;     // from units to the window
varying vec2 curve;
varying float height;
void main() {
    curve = point.zw;
    height = point.y;
    vec2 p = vec2(point.x * place.x - point.y * place.y, point.x * place.y + point.y * place.x) + place.zw;
    gl_Position = vec4(p * fit.xy, 0.0, 1.0);
}
)";
// gamp's curverenderer01-pass1-curve_simple.glsl
const char* const curve_fragment = "#extension GL_OES_standard_derivatives : enable\n" PRECISION R"(
varying vec2 curve;
uniform vec4 color;   // premultiplied, and without alpha it is light
uniform float xray, tips;
varying float height;
void main() {
    float a = 1.0;
    vec4 c = color * mix(1.0, height * height, tips);
    if( curve.x != 0.0 || curve.y != 0.0 ) {
        vec2 r = vec2(abs(curve.x), abs(curve.y) - 0.1);
        float position = r.y - r.x * (1.0 - r.x);
#ifdef GL_OES_standard_derivatives
        vec2 dx = dFdx(r), dy = dFdy(r);
        vec2 f = vec2(dx.y - dx.x + 2.0 * r.x * dx.x, dy.y - dy.x + 2.0 * r.x * dy.x);
        a = clamp(0.5 - position / max(length(f), 1e-6) * sign(curve.y), 0.0, 1.0);
#else
        a = position * sign(curve.y) <= 0.0 ? 1.0 : 0.0;
#endif
        c = mix(c, mix(vec4(0.30, 0.12, 0.42, 0.55), vec4(1.0, 0.80, 0.45, 1.0), a), xray);
        a = max(a, xray);
    }
    gl_FragColor = c * a;
}
)";

const char* const quad_vertex = R"(
attribute vec4 point;
uniform vec4 fit;
varying vec2 at;       // units
varying vec2 part;     // 0 to 1
void main() { at = point.xy * fit.zw; part = point.xy * 0.5 + 0.5; gl_Position = vec4(point.xy, 0.0, 1.0); }
)";

#define DERIVATIVES "#extension GL_OES_standard_derivatives : enable\n"
// A drop fell into the pond, and its wave shows what is behind the picture: for a while nothing there is what it seems.
#define DROP R"(
uniform vec4 wave;         // where, how far its wave is, and how far the end of it
float unreal(float q) { return smoothstep(0.0, 0.12, wave.z - q) * (1.0 - smoothstep(0.0, 1.1, wave.w - q)); }
float front(float q) { float d = (q - wave.z) * 7.0; return step(0.01, wave.z) * exp(-d * d) * (1.0 - smoothstep(9.0, 15.0, wave.z)); }
#ifdef GL_OES_standard_derivatives
float line(float v) { float w = max(fwidth(v), 1e-5); return (1.0 - smoothstep(w * 0.5, w * 1.6, abs(fract(v - 0.5) - 0.5))) * (1.0 - smoothstep(0.25, 0.6, w)); }
#else
float line(float v) { return step(abs(fract(v - 0.5) - 0.5), 0.03); }
#endif
)"
// The world of the pond: the water is y = 0, the flower is in the middle, and everybody looks along -z.
#define SKY R"(
uniform float time, breath, dawn;
uniform vec3 comet, tail;   // a shooting star, from its head to its end
uniform float shining;
const vec3 moon = vec3(0.350, 0.200, -0.915), sun = vec3(-0.05, 0.045, -0.998);
vec3 sky(vec3 d) {
    float e = max(d.y, 0.0), a = d.x / (abs(d.z) + 0.25);
    vec3 c = mix(vec3(0.050, 0.068, 0.150), vec3(0.006, 0.012, 0.045), smoothstep(0.0, 0.55, e));
    for( int i = 0; i < 2; ++i ) {
        float k = float(i);
        float foot = 0.085 + 0.09 * k + 0.06 * sin(a * (1.7 + k) + time * 0.05 + k * 2.0) + 0.03 * sin(a * 4.3 - time * 0.08);
        float x = e - foot;
        float rays = 0.62 + 0.38 * sin(a * (17.0 + 9.0 * k) + 2.5 * sin(a * 3.7 + time * 0.11) + time * 0.21);
        float curtain = smoothstep(-0.02, 0.05, x) * exp(-max(x, 0.0) * (6.5 - 2.0 * k)) * rays * (0.55 + 0.45 * sin(a * 1.9 - time * 0.07 + k * 3.0));
        c += mix(vec3(0.05, 0.46, 0.30), vec3(0.34, 0.13, 0.52), smoothstep(0.0, 0.28, x)) * curtain * (0.85 + 0.35 * breath) * (1.0 - 0.9 * dawn);
    }
    float m = dot(d, moon);
    c += (vec3(0.95, 0.93, 0.85) * smoothstep(0.99925, 0.99945, m) + vec3(0.16, 0.19, 0.28) * pow(max(m, 0.0), 60.0)
        + vec3(0.30, 0.32, 0.38) * pow(max(m, 0.0), 900.0)) * (1.0 - 0.8 * dawn);
    vec3 morning = mix(vec3(0.98, 0.50, 0.27), mix(vec3(0.62, 0.36, 0.46), vec3(0.12, 0.19, 0.42), smoothstep(0.16, 0.60, e)), smoothstep(0.0, 0.24, e));
    float u = max(dot(d, sun), 0.0);
    morning += vec3(1.0, 0.62, 0.30) * (0.55 * pow(u, 24.0) + 0.9 * pow(u, 500.0));
    c = mix(c, morning, dawn * 0.92);
    vec3 o = d - tail, w = comet - tail;
    float h = clamp(dot(o, w) / max(dot(w, w), 1e-6), 0.0, 1.0), g = length(o - w * h);
    c += vec3(0.85, 0.92, 1.0) * exp(-g * g * mix(400000.0, 90000.0, h)) * h * h * shining;
    // Two rows of hills, the farther one in the haze.
    float far = 0.032 + 0.014 * sin(a * 2.3 + 1.0) + 0.009 * sin(a * 6.1) + 0.003 * sin(a * 17.0);
    float close = 0.012 + 0.009 * sin(a * 1.7 + 4.0) + 0.004 * sin(a * 9.0 + 2.0) + 0.0025 * sin(a * 41.0) + 0.0018 * sin(a * 67.0);
    vec3 haze = mix(vec3(0.050, 0.075, 0.140), vec3(0.72, 0.40, 0.33), dawn);
    c = mix(mix(haze * 0.72, c, 0.12), c, smoothstep(far - 0.002, far + 0.003, e));
    c = mix(mix(haze * 0.33, c, 0.04), c, smoothstep(close - 0.002, close + 0.003, e));
    return c + haze * 0.55 * exp(-e * 42.0);
}
)"
#define RAY R"(
varying vec2 at, part;
uniform vec3 eye, ahead, right, above;
vec3 ray() { return normalize(ahead + right * at.x * 0.40 + above * at.y * 0.40); }
)"
// What the water mirrors: the sky, from below.
const char* const mirror_fragment = PRECISION SKY RAY R"(
void main() { vec3 d = ray(); gl_FragColor = vec4(sky(vec3(d.x, abs(d.y), d.z)), 1.0); }
)";
const char* const world_fragment = DERIVATIVES PRECISION SKY RAY DROP R"(
uniform sampler2D mirror;
uniform vec4 rings[6];     // where, their age and strength
uniform vec4 lamp, lamp2;
void main() {
    vec3 d = ray();
    if( d.y > -0.0015 ) {
        vec3 c = sky(d);
        float a = d.x / (abs(d.z) + 0.25), q = 6.0 + d.y * 13.0, u = unreal(q);
        if( u > 0.0 ) {
            // It is a function of a direction.
            float l = max(max(line(d.y * 22.0), line(a * 9.0)) * 0.5, line(dot(c, vec3(1.0)) * 7.0) * 0.8);
            c = mix(c, c * 0.22 + vec3(0.10, 0.55, 0.60) * l, u);
        }
        gl_FragColor = vec4(c + vec3(0.25, 0.9, 1.0) * front(q) * 0.35, 1.0);
        return;
    }
    float far = min(-eye.y / d.y, 200.0);
    vec2 p = eye.xz + d.xz * far;
    float calm = 1.0 / (1.0 + 0.020 * far * far);
    vec2 s = vec2(0.0);
    s += vec2(0.80, 0.60) * cos(dot(p, vec2(0.80, 0.60)) * 2.3 + time * 0.62) * 0.020;
    s += vec2(-0.55, 0.83) * cos(dot(p, vec2(-0.55, 0.83)) * 3.9 - time * 0.80) * 0.018;
    s += vec2(0.21, -0.98) * cos(dot(p, vec2(0.21, -0.98)) * 6.7 + time * 1.15 + 1.3 * s.x * 40.0) * 0.016;
    s += vec2(0.95, -0.31) * cos(dot(p, vec2(0.95, -0.31)) * 11.0 - time * 1.50 + 30.0 * s.y) * 0.012 * calm;
    s += vec2(-0.70, -0.71) * cos(dot(p, vec2(-0.70, -0.71)) * 19.0 + time * 2.10 + 40.0 * s.x) * 0.010 * calm;
    s *= 0.55 + 0.45 * calm;
    for( int i = 0; i < 6; ++i ) {
        vec2 o = p - rings[i].xy;
        float q = length(o) + 0.001, front = q - rings[i].z * 0.75;
        s += o / q * cos(front * 15.0) * exp(-front * front * 7.0) * rings[i].w * 0.16;
    }
    vec3 n = normalize(vec3(-s.x, 1.0, -s.y));
    vec2 look = part + vec2(-s.x, -s.y * 1.4 - abs(s.x) * 0.3) * (0.62 / (1.0 + 0.10 * far));
    vec3 seen = texture2D(mirror, clamp(look, 0.002, 0.998)).rgb;
    float f = 0.05 + 0.95 * pow(1.0 - max(dot(-d, n), 0.0), 4.0);
    float close = dot(p, p);
    vec3 deep = mix(vec3(0.003, 0.018, 0.032), vec3(0.10, 0.085, 0.12), dawn);
    deep += vec3(1.0, 0.50, 0.30) * (0.05 + 0.09 * breath) * exp(-close * 0.75) + vec3(0.02, 0.07, 0.08) * exp(-close * 0.12);
    deep += vec3(1.00, 0.74, 0.36) * 0.085 * (lamp.w / (0.5 + dot(p - lamp.xz, p - lamp.xz)) + lamp2.w / (0.5 + dot(p - lamp2.xz, p - lamp2.xz)));
    vec3 c = mix(deep, seen, clamp(f * 1.2 + 0.26, 0.0, 1.0));
    vec3 b = reflect(d, n);
    c += vec3(0.80, 0.85, 1.00) * pow(max(dot(b, moon), 0.0), 420.0) * 0.8 * (1.0 - dawn);
    c += vec3(1.00, 0.62, 0.32) * pow(max(dot(b, sun), 0.0), 160.0) * 0.8 * dawn;
    vec3 haze = mix(vec3(0.050, 0.075, 0.140), vec3(0.72, 0.40, 0.33), dawn);
    c = mix(c, haze * 0.95, exp(d.y * 34.0) * 0.75);
    float q = length(p - wave.xy), u = unreal(q);
    if( u > 0.0 ) {
        // There is no water: only a plane, and some waves of cosines.
        vec2 g = p + s * 1.6;
        float l = max(line(g.x * 2.5), line(g.y * 2.5)), fine = max(line(g.x * 12.5), line(g.y * 12.5));
        c = mix(c, seen * 0.16 + vec3(0.0, 0.020, 0.032) + vec3(0.12, 0.70, 0.74) * (l * 0.75 + fine * 0.16) + vec3(0.5, 0.3, 0.9) * max(s.x + s.y, 0.0) * 1.5, u);
    }
    gl_FragColor = vec4(c + vec3(0.35, 0.95, 1.0) * front(q) * 0.55, 1.0);
}
)";
// A little noise, for a dark sky has fewer shades than steps.
const char* const screen_fragment = PRECISION R"(
varying vec2 at, part;
uniform sampler2D picture;
uniform float slip;        // as if the picture had been put together a little wrong
void main() {
    float noise = fract(52.9829 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584)))) - 0.5;
    vec3 c;
    if( slip > 0.0 ) {
        float row = floor(part.y * 26.0), much = fract(row * 0.37 + 0.13) - 0.5;
        vec2 by = vec2(slip * (0.010 + 0.05 * much * step(0.32, abs(much))), 0.0);
        c = vec3(texture2D(picture, part + by).r, texture2D(picture, part + by * 0.4).g, texture2D(picture, part - by).b);
    } else {
        c = texture2D(picture, part).rgb;
    }
    vec2 v = part - 0.5;
    gl_FragColor = vec4(c * (1.0 - 0.55 * dot(v, v)) + noise / 160.0, 1.0);
}
)";

// A petal is a sheet: it goes out from the middle, bends up along its length, and is hollow across.
const char* const petal_vertex = R"(
attribute vec4 point;      // across, -1 to 1, and along, 0 to 1
uniform mat4 view;
uniform float time, mirror;
uniform vec4 place;        // x, z, size, direction
uniform vec4 shape;        // length, width, how far it leans out, and how much of that it takes back
uniform vec4 more;         // hollowness, a number of its own, where it begins: out and up
uniform vec4 fall;         // for one in the wind: where it is, and how it tumbles
varying vec3 here, normal;
varying vec2 st;
void main() {
    float s = point.x, t = point.y, lean = shape.z + shape.w * t;
    float width = shape.y * 1.95 * pow(t + 0.0004, 0.55) * pow(1.0 - t, 0.60);
    vec2 inward = vec2(-cos(lean), sin(lean));
    float hollow = (more.x + 0.10 * sin(t * 8.0 + more.y * 25.0) * t) * s * s * width;
    float out_ = more.z + shape.x * (cos(shape.z) - cos(lean)) / shape.w + inward.x * hollow;
    float up = more.w + shape.x * (sin(lean) - sin(shape.z)) / shape.w + inward.y * hollow;
    float side = s * width + 0.014 * sin(time * 0.9 + more.y * 30.0 + t * 2.0) * t * t;
    up += 0.010 * sin(time * 0.7 + more.y * 17.0) * t * t;
    vec3 e = vec3(cos(place.w), 0.0, sin(place.w)), f = vec3(-e.z, 0.0, e.x);
    here = (e * out_ + f * side) * place.z + vec3(place.x, max(up, 0.015) * place.z, place.y);
    normal = e * inward.x + vec3(0.0, inward.y, 0.0) - f * 2.0 * (more.x + 0.10 * t) * s;
    if( fall.w != 0.0 ) {
        float c = cos(fall.w), n = sin(fall.w), c2 = cos(fall.w * 0.61 + 1.0), n2 = sin(fall.w * 0.61 + 1.0);
        mat3 turn = mat3(c, n, 0.0, -n, c, 0.0, 0.0, 0.0, 1.0) * mat3(1.0, 0.0, 0.0, 0.0, c2, n2, 0.0, -n2, c2);
        here = turn * (here - e * place.z * shape.x * 0.5) + fall.xyz;
        normal = turn * normal;
    }
    st = point.xy;
    gl_Position = view * vec4(here.x, here.y * mirror, here.z, 1.0);
}
)";
const char* const petal_fragment = DERIVATIVES PRECISION DROP R"(
varying vec3 here, normal;
varying vec2 st;
uniform vec3 eye;
uniform vec4 place, more;
uniform vec4 lamp, lamp2;     // where the fireflies are most, and how many
uniform float breath, dawn, alpha, shining;
float chance(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
void main() {
    vec3 v = normalize(eye - here), n = normalize(normal);
    float inside = dot(n, v) > 0.0 ? 1.0 : 0.0;   // the side that looks to the middle
    n *= inside * 2.0 - 1.0;
    float s = st.x, t = st.y;
    // Nearly white at its foot, and red at its tip and edge.
    float red = clamp(smoothstep(0.25, 1.05, t) * 0.85 + 0.22 * s * s * t, 0.0, 1.0);
    vec3 color = mix(vec3(1.00, 0.95, 0.86), vec3(0.97, 0.36, 0.55), red * mix(1.0, 0.72, inside));
    float fan = s * (1.0 + 0.5 * t);
    float vein = pow(0.5 + 0.5 * cos(fan * 44.0 + sin(t * 5.0 + more.y * 9.0) * 0.6), 6.0) * smoothstep(0.02, 0.3, t) * (1.0 - t * 0.6);
    color *= 1.0 - 0.13 * vein;
    color *= 0.96 + 0.08 * chance(floor(vec2(s * 60.0, t * 90.0)) + more.y * 50.0);
    // Dew
    vec2 cell = vec2(s * 7.0, t * 13.0) + more.y * 40.0, q = fract(cell) - 0.5;
    float lot = chance(floor(cell) + 3.0);
    q += (vec2(chance(floor(cell) + 7.0), chance(floor(cell) + 11.0)) - 0.5) * 0.5;
    float size = lot > 0.84 ? 0.10 + 0.55 * (lot - 0.84) : 0.0, drop = 0.0;
    if( size > 0.0 && t > 0.12 && t < 0.93 ) {
        vec2 o = q / size;
        o.y *= 0.72;
        float d = dot(o, o);
        drop = 1.0 - smoothstep(0.80, 1.0, d);
        n = normalize(n + drop * vec3(o.x, -o.y, 0.0) * 0.9);
    }
    vec3 middle = vec3(place.x, 0.30 * place.z, place.y), l = middle - here;
    float near = dot(l, l) / (place.z * place.z);
    l = normalize(l);
    vec3 moon = normalize(vec3(0.45, 0.85, 0.15)), back = vec3(0.350, 0.200, -0.915), sun = normalize(vec3(-0.05, 0.16, -0.98));
    float shade = mix(0.30, 1.0, smoothstep(0.0, 0.55, t));     // little gets down between them
    vec3 light = mix(vec3(0.17, 0.19, 0.28), vec3(0.36, 0.28, 0.31), dawn) * (0.65 + 0.35 * n.y) * shade;
    light += vec3(0.42, 0.50, 0.70) * max(dot(n, moon), 0.0) * shade * (1.0 - 0.75 * dawn);
    light += vec3(1.00, 0.62, 0.34) * (0.20 + 0.55 * breath) / (1.0 + 5.5 * near) * (max(dot(n, l), 0.0) + 0.25);
    vec3 c = color * light;
    // The fireflies, 2027 and a shooting star light it as well.
    vec3 through = color * color * vec3(1.10, 0.62, 0.60);
    for( int i = 0; i < 2; ++i ) {
        vec4 a = i == 0 ? lamp : lamp2;
        vec3 to = a.xyz - here;
        float d = dot(to, to), b = dot(n, normalize(to));
        c += (color * max(b, 0.0) + through * max(-b, 0.0) * 0.8) * vec3(1.00, 0.80, 0.42) * a.w / (0.35 + d) * mix(0.5, 1.0, shade);
    }
    c += color * vec3(0.55, 0.68, 0.95) * shining * 0.35 * max(n.y, 0.0);
    // Light that comes through from behind is redder.
    c += through * vec3(1.00, 0.55, 0.32) * max(-dot(n, l), 0.0) * (0.25 + 0.70 * breath) / (1.0 + 4.0 * near);
    c += through * vec3(0.35, 0.42, 0.62) * max(-dot(n, back), 0.0) * 0.8 * (1.0 - dawn);
    c += through * vec3(1.35, 0.78, 0.42) * max(-dot(n, sun), 0.0) * dawn * shade;
    float edge = pow(1.0 - max(dot(n, v), 0.0), 3.0);
    c += mix(vec3(0.16, 0.22, 0.36), vec3(0.85, 0.48, 0.32), dawn) * edge * 0.55 * shade;
    vec3 h = normalize(v + moon);
    c += vec3(0.55, 0.62, 0.80) * pow(max(dot(n, h), 0.0), 34.0) * 0.16 * (1.0 - 0.6 * dawn);
    c += drop * (vec3(0.9, 0.95, 1.0) * pow(max(dot(n, h), 0.0), 60.0) * 1.3 - c * 0.12);
    c = 1.0 - exp(-c * 1.55);
    float reach = length(here.xz - wave.xy) + here.y * 0.7, u = unreal(reach);
    if( u > 0.0 ) {
        // The triangles that it is made of
        float a = (s + 1.0) * 5.0, b = t * 18.0, l = max(max(line(a), line(b)), line(a + b) * 0.6);
        c = mix(c, c * 0.10 + mix(vec3(1.0, 0.45, 0.65), vec3(1.0, 0.82, 0.45), t) * l, u);
    }
    gl_FragColor = vec4(c + vec3(0.35, 0.95, 1.0) * front(reach) * 0.5, 1.0) * alpha;
}
)";

// Seed pod, stamens and stems: what has its color with it.
const char* const solid_vertex = R"(
attribute vec4 point;
attribute vec2 seed;       // how light, and how yellow
uniform mat4 view;
uniform float time, mirror;
uniform vec4 place;
varying vec3 color;
uniform float breath, dawn;
void main() {
    vec3 p = point.xyz;
    p.x += point.w * 0.010 * sin(time * 1.1 + p.z * 40.0);
    p.z += point.w * 0.010 * cos(time * 0.9 + p.x * 40.0);
    color = mix(vec3(0.30, 0.42, 0.10), vec3(1.00, 0.74, 0.20), seed.y) * seed.x * (0.45 + 0.75 * breath + 0.4 * dawn);
    gl_Position = view * vec4(p.x * place.z + place.x, p.y * place.z * mirror, p.z * place.z + place.y, 1.0);
}
)";
const char* const solid_fragment = PRECISION R"(
varying vec3 color;
uniform float alpha;
void main() { gl_FragColor = vec4(1.0 - exp(-color * 1.4), 1.0) * alpha; }
)";

// Leaves on the water: a square, of which a round leaf is kept.
const char* const leaf_vertex = R"(
attribute vec4 point;
uniform mat4 view;
uniform vec4 place;
uniform float time;
varying vec2 at;
varying vec3 here;
void main() {
    at = point.xy * 1.08;
    float c = cos(place.w), s = sin(place.w), d = dot(at, at);
    here = vec3(place.x + (at.x * c - at.y * s) * place.z, 0.012 + 0.030 * place.z * d * d + 0.012 * at.x * sin(time * 0.6 + place.w * 7.0), place.y + (at.x * s + at.y * c) * place.z);
    gl_Position = view * vec4(here, 1.0);
}
)";
const char* const leaf_fragment = DERIVATIVES PRECISION DROP R"(
varying vec2 at;
varying vec3 here;
uniform vec3 eye;
uniform vec4 place;
uniform vec4 lamp, lamp2;
uniform float breath, dawn, alpha;
void main() {
    float r = length(at), a = atan(at.y, at.x), soft = 0.012;
    float edge = 0.97 + 0.018 * sin(a * 7.0 + place.w * 5.0) + 0.010 * sin(a * 13.0);
#ifdef GL_OES_standard_derivatives
    soft = max(fwidth(r) * 0.8, 0.004);
#endif
    // The notch, to the leaf's middle
    float cover = (1.0 - smoothstep(edge - soft, edge + soft, r)) * smoothstep(0.0, soft * 1.5, abs(a) * r - 0.13 * r * r + step(1.0, abs(a)));
    float ribs = pow(abs(cos(a * 9.0 + place.w)), 40.0) * (1.0 - 0.7 * r) + 0.6 * pow(abs(cos(a * 9.0 + 1.57 + place.w)), 90.0) * smoothstep(0.35, 0.6, r);
    vec3 color = mix(vec3(0.045, 0.150, 0.085), vec3(0.090, 0.230, 0.090), smoothstep(0.0, 1.0, r) * 0.7 + 0.3 * sin(at.x * 5.0 + place.w * 3.0));
    color += vec3(0.07, 0.12, 0.05) * ribs;
    color = mix(color, vec3(0.26, 0.10, 0.10), smoothstep(0.86, 0.98, r) * 0.7);
    vec3 v = normalize(eye - here);
    float shine = pow(1.0 - max(v.y, 0.0), 4.0);
    vec3 c = color * mix(vec3(0.62, 0.72, 0.95), vec3(1.25, 0.85, 0.65), dawn);
    c += color * vec3(1.9, 1.0, 0.5) * (0.4 + 1.2 * breath) * exp(-dot(here.xz, here.xz) * 0.55);
    c += color * vec3(4.0, 3.0, 1.5) * (lamp.w / (0.5 + dot(here - lamp.xyz, here - lamp.xyz)) + lamp2.w / (0.5 + dot(here - lamp2.xyz, here - lamp2.xyz)));
    c += mix(vec3(0.10, 0.14, 0.22), vec3(0.50, 0.28, 0.22), dawn) * shine * 0.8;
    c = 1.0 - exp(-c * 1.5);
    float q = length(here.xz - wave.xy), u = unreal(q);
    if( u > 0.0 ) {
        // Two triangles, of which most is thrown away
        vec2 k = at / 1.08;
        float rim = max(1.0 - smoothstep(0.0, 0.03, 1.0 - max(abs(k.x), abs(k.y))), line((k.x + k.y) * 0.5) * step(abs(k.x + k.y), 0.5));
        vec4 bare = vec4(vec3(0.30, 0.95, 0.55) * rim + vec3(0.02, 0.10, 0.07), 1.0) * max(rim, 0.55);
        bare = mix(bare, vec4(c * 0.35 + vec3(0.30, 0.95, 0.55) * line(r * 6.0) * 0.5, 1.0), cover);
        gl_FragColor = mix(vec4(c, 1.0) * cover, bare, u) * alpha;
        return;
    }
    gl_FragColor = vec4(c + vec3(0.35, 0.95, 1.0) * front(q) * 0.4, 1.0) * cover * alpha;
}
)";

#define DROP_VERTEX "uniform vec4 wave;\nfloat unreal(float q) { return smoothstep(0.0, 0.12, wave.z - q) * (1.0 - smoothstep(0.0, 1.1, wave.w - q)); }\n"

// Koi, seen from above and through the water.
const char* const fish_vertex = R"(
attribute vec4 point;
uniform mat4 view;
uniform vec4 place;        // x, z, size, direction
uniform vec4 beat;         // how it beats, and how it turns
varying vec2 st;
void main() {
    float t = point.y, s = point.x;
    float bend = (0.05 + 0.16 * t * t) * sin(beat.x - t * 4.6) + beat.y * t * t;
    vec2 p = vec2(0.5 - t, s * 0.17 + bend) * place.z;
    float c = cos(place.w), n = sin(place.w);
    st = vec2(s, t);
    gl_Position = view * vec4(place.x + p.x * c - p.y * n, -0.10, place.y + p.x * n + p.y * c, 1.0);
}
)";
const char* const fish_fragment = DERIVATIVES PRECISION DROP R"(
varying vec2 st;
uniform vec4 more;         // its colors, and where it is
uniform float breath, dawn, alpha;
void main() {
    float t = st.y, s = abs(st.x);
    float body = 0.60 * pow(smoothstep(-0.02, 0.22, t), 0.6) * (1.0 - smoothstep(0.30, 0.80, t) * 0.90);
    float tail = smoothstep(0.74, 1.0, t) * 0.75, fin = 0.98 * smoothstep(0.24, 0.31, t) * (1.0 - smoothstep(0.31, 0.46, t));
    float solid = 1.0 - smoothstep(body * 0.72, body + 0.02, s);
    float veil = (1.0 - smoothstep(max(tail, fin) * 0.6, max(tail, fin) + 0.02, s)) * 0.55 * (t < 0.98 ? 1.0 : 0.0);
    float patch_ = smoothstep(-0.1, 0.25, sin(t * 11.0 + more.z) + 0.7 * sin(st.x * 5.0 + more.z * 2.0 + t * 4.0));
    vec3 c = mix(vec3(0.85, 0.84, 0.78), vec3(0.95, 0.30, 0.07), patch_);
    c *= 0.55 + 0.45 * (1.0 - s / max(body, 0.05));
    c *= mix(vec3(0.34, 0.50, 0.58), vec3(0.95, 0.72, 0.62), dawn) * (0.75 + 0.35 * breath);
    float cover = max(solid * 0.70, veil * 0.50), u = unreal(length(more.yw - wave.xy));
    if( u > 0.0 ) {
        float l = max(line((st.x + 1.0) * 2.5), line(t * 9.0)) * 0.7;
        gl_FragColor = mix(vec4(c, 1.0) * cover, vec4(vec3(1.0, 0.55, 0.25), 1.0) * l, u) * alpha;
        return;
    }
    gl_FragColor = vec4(c, 1.0) * cover * alpha;
}
)";

// Cranes: wings that beat from the shoulder to the tip
const char* const bird_vertex = R"(
attribute vec4 point;      // across, ahead, and how much it goes with the wing
uniform mat4 view;
uniform float mirror;
uniform vec4 place;        // where, and the size
uniform vec4 beat;         // the wings' phase, how far they go, and the way
varying float wing;
void main() {
    float w = point.z;
    float up = beat.y * (w * sin(beat.x) + 0.55 * w * w * sin(beat.x - 1.1)) + 0.10 * w * (1.0 - w);
    vec3 p = vec3(point.y, up + point.w, point.x * (1.0 - 0.18 * abs(up))) * place.w;
    p = vec3(p.x * beat.z - p.z * beat.w, p.y, p.x * beat.w + p.z * beat.z) + place.xyz;
    wing = w;
    gl_Position = view * vec4(p.x, p.y * mirror, p.z, 1.0);
}
)";
const char* const bird_fragment = PRECISION R"(
varying float wing;
uniform float dawn, alpha;
void main() {
    vec3 c = mix(vec3(0.42, 0.50, 0.66), vec3(0.26, 0.13, 0.15), dawn);
    c *= 1.0 - 0.65 * smoothstep(0.72, 0.95, wing);      // black tips
    gl_FragColor = vec4(c, 1.0) * alpha;
}
)";

const char* const light_vertex = DROP_VERTEX R"(
attribute vec4 point;   // where it lives, and what it is like
attribute vec4 goal;    // in 2027
attribute vec2 live;    // by a formula
uniform vec4 fit;
uniform mat4 view;
uniform float time, gather, formula, beside, pixels, dim, mirror, dance, whirl;
uniform vec3 flat_place;    // of the letters, if they are flat: size and where
varying vec4 tint;
void main() {
    float a = goal.z, b = goal.w;
    vec3 p = point.xyz + vec3(0.30 * sin(time * (0.13 + 0.10 * b) + a * 40.0) + 0.08 * sin(time * 0.9 + b * 50.0),
                              0.14 * sin(time * (0.21 + 0.12 * a) + b * 40.0) + 0.04 * sin(time * 1.3 + a * 70.0),
                              0.30 * cos(time * (0.11 + 0.10 * a) + b * 30.0));
    p.y = max(p.y, 0.05);
    // A dance about the flower: a ribbon that chases itself.
    float along = a * 6.2832 + whirl, thick = 0.10 + 0.16 * b;
    vec3 ribbon = vec3(cos(along) * (1.55 + 0.45 * sin(along * 2.0 + 1.0)), 0.85 + 0.50 * sin(along * 3.0) , sin(along) * (1.45 + 0.35 * cos(along * 3.0)));
    ribbon += thick * vec3(sin(b * 91.0 + whirl * 1.3), cos(b * 71.0 + whirl), sin(b * 53.0 - whirl));
    float joins = clamp(dance * 1.6 - b * 0.6, 0.0, 1.0);
    p = mix(p, ribbon, joins * joins * (3.0 - 2.0 * joins));
    float k = clamp(gather * 1.7 - a * 0.7, 0.0, 1.0);
    k = k * k * (3.0 - 2.0 * k);
    vec3 to = vec3(goal.x * 1.40, goal.y * 1.40 + 1.98, -2.5);
    to += 0.012 * vec3(sin(time * 1.7 + a * 60.0), cos(time * 1.5 + b * 60.0), 0.0);
    float way = k * (1.0 - k);
    p = mix(p, to, k) + way * vec3(1.6 * sin(5.0 * k + a * 6.3), 1.1 * cos(4.0 * k + b * 6.3), 1.2 * sin(3.0 * k + b * 6.3));
    vec4 q = view * vec4(p.x, p.y * mirror, p.z, 1.0);
    vec2 on = q.xy / max(q.w, 0.01);
    // On its page 2027 is flat, and so is what a formula makes.
    float flat_ = max(formula, beside * k);
    vec2 plain = mix((goal.xy * flat_place.x + flat_place.yz) * fit.xy, live, formula);
    float seen = max(step(0.2, q.w), step(0.001, flat_));
    on = mix(on, plain, flat_);
    // They glow and go dark again, each when it likes. Together they stay awake.
    float glow = pow(0.5 + 0.5 * sin(time * (0.45 + 0.8 * b) + a * 60.0), 3.0);
    float near = max(max(k, formula), dance * 0.75), bare = unreal(length(p.xz - wave.xy) + p.y * 0.7) * (1.0 - flat_);
    tint = vec4(mix(mix(vec3(0.72, 1.00, 0.38), vec3(1.00, 0.78, 0.34), b), vec3(1.0, 0.83, 0.52), near), 1.0)
           * mix(0.06 + 0.94 * glow, 0.66 + 0.30 * glow, max(near, bare)) * dim * seen;
    tint.a = bare;
    gl_Position = vec4(on, 0.0, 1.0);
    gl_PointSize = clamp(pixels * mix((0.042 + 0.040 * a) / max(q.w * 0.40, 0.3), mix(0.034, 0.026, flat_), near), 2.0, 64.0);
}
)";
const char* const light_fragment = PRECISION R"(
varying vec4 tint;
void main() {
    float d = 1.0 - min(1.0, 2.0 * length(gl_PointCoord - 0.5));
    vec2 k = abs(gl_PointCoord - 0.5);
    float square = step(max(k.x, k.y), 0.30) * step(0.17, max(k.x, k.y));   // what the graphics processor gets: a point
    gl_FragColor = vec4(tint.rgb * mix(d * d * 0.55 + smoothstep(0.62, 0.90, d) * 0.9, square * 0.9, tint.a), 0.0);
}
)";
const char* const star_vertex = R"(
attribute vec4 point;   // a direction, and a number of its own
uniform mat4 view;
uniform vec3 eye;
uniform float time, pixels, dim, mirror;
varying vec4 tint;
void main() {
    vec4 q = view * vec4(eye.x + point.x * 90.0, (eye.y + point.y * 90.0) * mirror, eye.z + point.z * 90.0, 1.0);
    if( mirror < 0.0 ) {
        q = view * vec4(eye.x + point.x * 90.0, eye.y - point.y * 90.0, eye.z + point.z * 90.0, 1.0);
    }
    float a = point.w;
    tint = vec4(mix(vec3(0.70, 0.80, 1.0), vec3(1.0, 0.86, 0.72), fract(a * 7.0)), 1.0) * (0.15 + 0.85 * a * a * a)
           * (0.75 + 0.25 * sin(time * (0.8 + 2.0 * fract(a * 13.0)) + a * 90.0)) * dim;
    gl_Position = q;
    tint.a = 0.0;
    gl_PointSize = max(1.6, pixels * (0.0045 + 0.0085 * a * a * a * a));
}
)";

// For each pixel of the page about the curve: on which side it is.
const char* const side_fragment = PRECISION R"(
varying vec2 at;
uniform vec3 across, up;   // from units to the curve's parameters
uniform float cell, lines, alpha;
void main() {
    vec2 p = cell > 0.0 ? (floor(at / cell) + 0.5) * cell : at;
    vec2 q = vec2(dot(across, vec3(p, 1.0)), dot(up, vec3(p, 1.0)));
    float f = q.y - q.x * (1.0 - q.x);
    bool within = q.y >= 0.0 && q.x >= q.y && q.x + q.y <= 1.0;
    vec3 c = within ? (f < 0.0 ? vec3(0.95, 0.72, 0.36) : vec3(0.36, 0.17, 0.52)) : vec3(0.05, 0.06, 0.14);
    c *= 1.0 + lines * 0.35 * (smoothstep(0.3, 0.5, abs(fract(f * 14.0) - 0.5)) - 0.5);
    if( cell > 0.0 ) {
        vec2 e = abs(fract(at / cell) - 0.5);
        c *= 1.0 - 0.45 * step(0.46, max(e.x, e.y));
    }
    gl_FragColor = vec4(c, 1.0) * alpha;
}
)";

struct Program {
    GLuint id = 0;
    std::map<std::string, GLint> at;
    bool make(const char* vertex, const char* fragment) {
        id = glCreateProgram();
        for(int i = 0; i < 2; ++i) {
            const GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
            const char* const source = i ? fragment : vertex;
            glShaderSource(s, 1, &source, nullptr);
            glCompileShader(s);
            glAttachShader(id, s);
            GLint ok = 0;
            glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
            if( !ok ) {
                char log[1024] = "";
                glGetShaderInfoLog(s, sizeof(log), nullptr, log);
                fprintf(stderr, "shader: %s\n", log);
                return false;
            }
        }
        glBindAttribLocation(id, 0, "point");
        glBindAttribLocation(id, 1, "seed");
        glBindAttribLocation(id, 2, "live");
        glBindAttribLocation(id, 3, "goal");
        glLinkProgram(id);
        GLint ok = 0;
        glGetProgramiv(id, GL_LINK_STATUS, &ok);
        return ok != 0;
    }
    GLint operator[](const char* name) {
        const auto i = at.find(name);
        return i != at.end() ? i->second : at[name] = glGetUniformLocation(id, name);
    }
    void set(const char* name, float v) { glUniform1f((*this)[name], v); }
    void set(const char* name, float a, float b, float c, float d) { glUniform4f((*this)[name], a, b, c, d); }
};

struct Mesh {
    GLuint buffer = 0;
    GLsizei count = 0;
    float width = 0;
};

//
// The pages
//

struct Moment { const char* when; const char* what; const char* more[3]; };
constexpr Moment moments[] = {
    {"1998", "Java meets OpenGL", {"Sven Göthel writes GL4Java, his diploma thesis:", "native 3D graphics for Java programs.", ""}},
    {"2007", "An early JavaFX", {"At Sun Microsystems he works on an experimental", "JavaFX, drawn by the graphics hardware. Its windows", "live on in JOGL, and then in JogAmp."}},
    {"April 2011", "Curves on the GPU", {"Rami Santina describes how a graphics processor can", "draw NURBS shapes that are sharp at any size.", "JogAmp draws its letters that way since."}},
    {"February 2023", "Java on bare metal", {"Sven wishes for a new start of Java on the desktop, and", "on devices without one. Xerxes Rånby shows it running", "on a Raspberry Pi 4, with no windows below it."}},
    {"10 May 2024", "gamp begins", {"What JogAmp does for Java, in C++ and for", "WebAssembly: one source, for the desktop", "and for the browser."}},
    {"24 March 2025", "The first curves in gamp", {"GraphShapes01 shows them: triangles, and", "a small shader that bends their edges.", ""}},
    {"20 December 2026", "Letters", {"Typecast2 reads fonts for gamp's outlines.", "The letters of this sentence came that way.", ""}},
    {"28 December 2026", "Another compiler", {"ftlc, the Faster Than Light Compiler, builds gamp,", "for PCs and for the Raspberry Pi.", ""}},
    {"29 December 2026", "Java, too", {"ftlc compiles OpenJDK 25, and is put inside it:", "as the JIT compiler for Java's methods.", ""}},
    {"30 December 2026", "The circle closes", {"JavaFX runs on gamp: its windows, touch and text, on", "a desktop or on a bare Linux console. It took", "almost twenty years, and many friends."}},
    {"2027", "You are here", {"All that came before made this moment possible.", "What comes next is not written yet.", ""}},
};
constexpr int moment_count = int(std::size(moments));

struct Layer { const char* name; const char* more[4]; };
constexpr Layer layers[] = {
    {"This greeting", {"One C++ file. It draws with OpenGL ES", "directly, and lets gamp do the rest.", "", ""}},
    {"gamp", {"The window, keys, mouse and fingers,", "and the triangles of every curve.", "", ""}},
    {"Typecast2 and jaulib", {"Fonts, vectors, time: the ground", "that gamp stands on.", "", ""}},
    {"SDL2", {"Speaks to each system in its own way.", "Here it uses:", "", ""}},
    {"OpenGL ES 2", {"The same shaders for a big graphics card", "and for a Raspberry Pi. Here they run on:", "", ""}},
};
constexpr int layer_count = int(std::size(layers));

enum Page { history, zoom, side, flower, compiler, stack, together, pages };

struct PageText { const char* title; const char* lines[7]; const char* knob; const char* toggle; float first, last, start; };
constexpr PageText page_texts[pages] = {
    {"How we got here", {}, "walk through time", nullptr, 0, moment_count - 1, 0},
    {"Curves, not pixels", {"This letter is not a picture.", "It is a few triangles, and a", "shader that knows the curve.", "", "Come as close as you like:", "the edge stays an edge."}, "come closer", "triangles", 0, 48, 0},
    {"One small question", {"Every curve is one triangle.", "For each pixel the graphics", "processor asks only this:", "which side am I on?", "", "Move the three points."}, "size of a pixel", "lines", 0, 10, 6},
    {"Grow a flower", {"One petal is four curves.", "The rest is turning and", "breathing."}, "petals", "outlines", 3, 34, 13},
    {"Compiled between two breaths", {}, "another formula", "compile again", 0, 5, 0},
    {"What it stands on", {}, "another layer", nullptr, 0, layer_count - 1, 0},
    {"2027 lights, one year", {"There are exactly 2027 of them.", "Bring them together, and let", "them go again.", "", "The same curves draw JavaFX:", "java -cp javafx-gamp.jar:test", "    Main NewYear"}, "gather", nullptr, 0, 20, 14},
};

struct Verse { const char* line; const char* below; float seconds; const char* hint; };
constexpr Verse verses[] = {
    {"Breathe in", "Breathe out", 6, "gamp::wt::Window   opens the view"},
    {"Let the shoulders fall", "Let the light in", 7, "gamp::render::gl::GLContext   lets the light in"},
    {"This breath", "has never happened before", 8, "jau::fraction_timespec   keeps the time"},
    {"Every petal you see", "is being drawn right now", 10, "glDrawArrays(GL_TRIANGLES, ...)   again and again"},
    {"Nothing to finish", "Nothing to begin", 10, "gamp::graph::OutlineShape   draws these letters"},
    {"Only this", "and this", 10, "gamp::wt::event   feels your touch"},
    {"", "", 13, "glDrawArrays(GL_POINTS, 0, 2027)"},
    {"Happy New Year", "Happy New Year", 12, "gamp, by Sven Göthel and friends"},
    {"May it be kind to you", "and you to it", 12, "gamp   on a desktop, or on a bare console"},
    {"Thank you", "for being here", 13, "gamp, noun: a large umbrella. There is room beneath it."},
};
constexpr int verse_count = int(std::size(verses));

/** What the letters of gamp stand for, by its README */
struct Meaning { const char* letter; const char* word; const char* more; };
constexpr Meaning meanings[] = {
    {"G", "Graphics", "curves and light, by the GPU"},
    {"A", "Audio", "what one hears"},
    {"M", "Multimedia", "pictures that move"},
    {"P", "Processing", "of data, and with AI"},
};
constexpr float intro_seconds = 29, intro_leaves = 25.5f;

struct Options {
    std::string shot, flow;
    float time = 0, knob = -1;
    int page = -1, detail = 0;
    float intro = -1;
    bool toggle = false, quiet = false, begin_at_pond = false;
};

//
// The music. Nothing is recorded: it is made as the story goes, of sines and noise, by the thread that SDL has for it.
//

class Music {
    static constexpr int rate = 44100;
    enum Kind { pad, bell, bass, bit };
    struct Voice {
        Kind kind = bell;
        float f = 0, loud = 0, left = 0.7f, right = 0.7f, age = 0, held = -1;  // held: seconds since it was let go, or -1
        float a = 0, b = 0, c = 0;                                            // phases, 0 to 1
        bool on = false;
    };
    Voice m_voices[56];
    std::minstd_rand m_noise{2027};
    float m_now = 0, m_deep = 0, m_up = 0, m_bend = 1, m_sea[4] = {}, m_beat = 0, m_step = 0, m_plip = 10, m_plip_f = 600, m_crush = 0;
    int m_chord = -1, m_walk = 7, m_count = 0, m_drops = 0, m_comets = 0, m_touches = 0, m_run = 0;
    float m_run_wait = 0;
    // An echo in a large place: eight delays that feed each other
    static constexpr int lengths[8] = {1687, 1949, 2251, 2473, 2797, 3089, 3361, 3701};
    std::vector<float> m_delay[8];
    int m_at[8] = {};
    float m_soft[8] = {};
    SDL_AudioDeviceID m_device = 0;
    bool m_on = false;

    static float wave(float phase) {  // a sine by two parabolas, better than one hears here
        phase -= std::floor(phase);
        const float x = 2 * phase - 1, y = -4 * x * (1 - std::abs(x));
        return y * (0.775f + 0.225f * std::abs(y));
    }
    static float note(int n) { return 440 * std::pow(2.0f, float(n - 69) / 12); }
    float chance() { return float(m_noise() - 1) / float(std::minstd_rand::max()); }

    void play(Kind kind, float f, float loud, float side) {
        Voice* to = &m_voices[0];
        for(Voice& v : m_voices) {
            if( !v.on ) {
                to = &v;
                break;
            }
            if( v.kind != pad && v.age > to->age ) {
                to = &v;
            }
        }
        *to = Voice();
        to->kind = kind, to->f = f, to->loud = loud, to->on = true;
        to->left = std::sqrt(0.5f - 0.5f * side), to->right = std::sqrt(0.5f + 0.5f * side);
        to->a = chance(), to->b = kind == pad ? chance() : 0;
    }

    /** Two for each verse: D, and what is near to it. */
    static constexpr int chords[20][5] = {
        {38, 57, 62, 64, 66}, {38, 57, 62, 66, 69}, {35, 57, 62, 66, 69}, {35, 54, 61, 62, 66}, {43, 59, 62, 66, 69}, {43, 57, 62, 66, 71}, {40, 55, 59, 62, 66}, {40, 55, 59, 64, 71},
        {45, 57, 62, 64, 69}, {45, 57, 61, 64, 69}, {42, 57, 61, 64, 69}, {42, 54, 61, 66, 69}, {43, 59, 62, 66, 71}, {45, 57, 62, 64, 73}, {38, 57, 62, 66, 74}, {38, 57, 64, 66, 69},
        {43, 59, 62, 66, 69}, {38, 57, 62, 66, 69}, {35, 57, 62, 66, 69}, {45, 57, 62, 64, 71}
    };
    static constexpr int scale[] = {50, 54, 57, 59, 62, 64, 66, 69, 71, 74, 76, 78, 81, 83, 86, 88, 90, 93};

    /** Every 64th sample: what begins, and what ends. */
    void compose(float dt) {
        const float b = verse, up = m_up;
        const int chord = int(b * 2) % 20;
        if( chord != m_chord ) {
            m_chord = chord;
            for(Voice& v : m_voices) {
                if( v.on && ( v.kind == pad || v.kind == bass ) && v.held < 0 ) {
                    v.held = 0;
                }
            }
            play(bass, note(chords[chord][0]), 0.20f, 0);
            for(int i = 1; i < 5; ++i) { play(pad, note(chords[chord][i]), 0.050f, -0.6f + 0.3f * float(i)); }
            if( chord == 14 ) {
                // The sun is there.
                for(int i = 0; i < 5; ++i) { play(bell, note(chords[chord][i] + 12), 0.13f, -0.5f + 0.25f * float(i)); }
            }
        }
        // Eighths, and sixteenths in the dance. The dance's own pace goes from fast to slow.
        const float pace = beats_a_minute * (1 + 0.55f * up);
        m_step += dt * pace / 60 * ( up > 0.35f ? 4.0f : 2.0f );
        if( m_step >= 1 ) {
            m_step -= 1;
            ++m_count;
            const bool strong = m_count % 4 == 0;
            const float likely = up > 0.35f ? 0.92f : strong ? 0.62f : 0.20f;
            if( chance() < likely ) {
                if( up > 0.35f ) {
                    // Up and down the chord
                    static constexpr int way[] = {0, 1, 2, 3, 4, 3, 2, 1};
                    const int n = chords[m_chord][1 + way[m_count % 8] % 4] + ( way[m_count % 8] == 4 ? 24 : 12 );
                    play(bell, note(n), 0.075f + 0.075f * up * ( strong ? 1.0f : 0.6f ), 0.7f * std::sin(float(m_count) * 0.4f));
                } else {
                    // Mostly to a neighbor, now and then a leap, and never far away
                    m_walk += int(chance() * 5) - 2 + ( m_walk < 5 ? 1 : m_walk > 12 ? -1 : 0 );
                    m_walk = std::clamp(m_walk, 3, 15);
                    play(bell, note(scale[m_walk]), 0.075f + 0.045f * chance() + ( strong ? 0.02f : 0 ), chance() * 1.2f - 0.6f);
                }
            }
            if( m_crush > 0.25f && m_drops ) {
                play(bit, note(chords[m_chord][1 + m_count % 4] + 24), 0.016f, m_count % 2 ? 0.8f : -0.8f);
            }
        }
        if( const int n = drops; n != m_drops ) {
            m_drops = n;
            m_plip = 0;
            m_plip_f = 520;
        }
        if( const int n = touches; n != m_touches ) {
            m_touches = n;
            m_plip = 0;
            m_plip_f = 700 + 500 * chance();
            play(bell, note(scale[6 + int(chance() * 8)]), 0.10f, chance() - 0.5f);
        }
        if( const int n = comets; n != m_comets ) {
            m_comets = n;
            m_run = 12;
        }
        m_run_wait -= dt;
        if( m_run > 0 && m_run_wait <= 0 ) {
            // A shooting star falls down the scale, and its last notes hesitate.
            --m_run;
            m_run_wait = 0.05f + 0.012f * float(12 - m_run) * float(12 - m_run) / 8;
            play(bell, note(scale[5 + m_run]) * 2, 0.020f + 0.0035f * float(m_run), 0.08f * float(m_run) - 0.5f);
        }
    }

    void fill(float* to, int frames) {
        constexpr float dt = 1.0f / rate;
        for(int i = 0; i < frames; ++i) {
            if( i % 64 == 0 ) {
                m_deep += (breath - m_deep) * 0.010f;
                m_up += (awake - m_up) * 0.008f;
                m_crush += (bare - m_crush) * 0.006f;
                // As when a tape is held for a moment
                m_bend = 1 - 0.055f * m_crush;
                compose(64 * dt);
            }
            m_now += ((m_on ? 1.0f : 0.0f) - m_now) * 0.00004f;
            float left = 0, right = 0, dry_left = 0, dry_right = 0;
            for(Voice& v : m_voices) {
                if( !v.on ) {
                    continue;
                }
                const float step = v.f * m_bend * dt;
                float x = 0, much = v.loud;
                v.age += dt;
                if( v.held >= 0 ) {
                    v.held += dt;
                }
                switch( v.kind ) {
                    case pad:
                        // Two that are not quite the same, brighter as one breathes in
                        v.a += step * 1.0016f, v.b += step * 0.9985f;
                        x = wave(v.a) + wave(v.b) + (0.10f + 0.34f * m_deep) * (wave(v.a * 2) + wave(v.b * 2)) + 0.22f * m_deep * m_deep * (wave(v.a * 3) + wave(v.b * 3));
                        much *= std::min(1.0f, v.age / 2.4f) * (0.55f + 0.45f * m_deep) * ( v.held < 0 ? 1 : std::max(0.0f, 1 - v.held / 3.8f) ) * (1 + 0.5f * m_up);
                        v.on = v.held < 3.8f;
                        break;
                    case bass:
                        v.a += step;
                        x = wave(v.a) + 0.22f * wave(v.a * 2);
                        much *= std::min(1.0f, v.age / 0.9f) * (0.6f + 0.4f * m_deep) * ( v.held < 0 ? 1 : std::max(0.0f, 1 - v.held / 2.5f) );
                        v.on = v.held < 2.5f;
                        break;
                    case bell: {
                        // Something of a kalimba: a strike that is bright, and rings on as one sine
                        v.a += step, v.b += step * 3.0f, v.c += step * 5.4f;
                        const float ring = std::exp(-v.age * (1.1f + v.f * 0.0011f)), strike = std::exp(-v.age * 14);
                        x = wave(v.a + (0.05f * ring + 0.16f * strike) * wave(v.b)) * ring + 0.12f * strike * wave(v.c);
                        much *= std::min(1.0f, v.age * 350);
                        v.on = ring > 0.002f;
                        break;
                    }
                    case bit:
                        v.a += step;
                        x = v.a - std::floor(v.a) < 0.25f ? 1.0f : -0.4f;
                        much *= std::exp(-v.age * 11) * std::min(1.0f, v.age * 900);
                        v.on = v.age < 0.6f;
                        break;
                }
                left += x * much * v.left, right += x * much * v.right;
            }
            // The sea: noise through filters that open as one breathes in
            const float open = 0.008f + 0.060f * m_deep;
            for(int k = 0; k < 2; ++k) {
                m_sea[k] += (chance() * 2 - 1 - m_sea[k]) * open;
                m_sea[k + 2] += (m_sea[k] - m_sea[k + 2]) * open;
            }
            const float sea = 0.10f + 0.30f * m_deep;
            dry_left += m_sea[2] * sea, dry_right += m_sea[3] * sea;
            // The heart
            m_beat += dt * beats_a_minute / 60 * (1 + 0.35f * m_up);
            m_beat -= std::floor(m_beat);
            for(const float from : {0.0f, 0.30f}) {
                const float sec = (m_beat - from) * 60 / beats_a_minute;
                if( sec > 0 && sec < 0.5f ) {
                    const float x = wave(48 * sec + 0.5f * (1 - std::exp(-sec * 30))) * std::exp(-sec * 15) * std::min(1.0f, sec * 150) * ( from > 0 ? 0.6f : 1.0f ) * (0.045f + 0.11f * m_up);
                    dry_left += x, dry_right += x;
                }
            }
            // A drop: the bubble that it makes sings upwards.
            if( m_plip < 0.6f ) {
                m_plip += dt;
                const float f = m_plip_f * (m_plip + 1.9f * m_plip * m_plip * 3);
                const float x = wave(f) * std::exp(-m_plip * 17) * std::min(1.0f, m_plip * 400) * 0.30f;
                left += x, right += x;
            }
            // The place
            float out[8], sum = 0;
            for(int k = 0; k < 8; ++k) {
                out[k] = m_delay[k][size_t(m_at[k])];
                sum += out[k];
            }
            sum *= 0.25f;
            for(int k = 0; k < 8; ++k) {
                m_soft[k] += (out[k] - sum - m_soft[k]) * 0.42f;
                m_delay[k][size_t(m_at[k])] = ( k % 2 ? right : left ) * 0.42f + m_soft[k] * 0.885f;
                m_at[k] = ( m_at[k] + 1 ) % lengths[k];
            }
            const float echo_left = (out[0] - out[2] + out[4] - out[6]) * 0.50f, echo_right = (out[1] - out[3] + out[5] - out[7]) * 0.50f;
            to[2 * i] = std::tanh((left * 0.75f + echo_left + dry_left) * 1.25f * m_now);
            to[2 * i + 1] = std::tanh((right * 0.75f + echo_right + dry_right) * 1.25f * m_now);
        }
    }

  public:
    // What the story tells it
    std::atomic<float> verse{0}, breath{0}, awake{0}, bare{0}, beats_a_minute{66};
    std::atomic<int> drops{0}, comets{0}, touches{0};

    Music() {
        for(int k = 0; k < 8; ++k) { m_delay[k].assign(size_t(lengths[k]), 0.0f); }
    }
    void open() {
        if( SDL_InitSubSystem(SDL_INIT_AUDIO) != 0 ) {
            return;
        }
        SDL_AudioSpec want{};
        want.freq = rate;
        want.format = AUDIO_F32SYS;
        want.channels = 2;
        want.samples = 2048;
        want.callback = [](void* self, Uint8* to, int bytes) { static_cast<Music*>(self)->fill(static_cast<float*>(static_cast<void*>(to)), bytes / int(2 * sizeof(float))); };
        want.userdata = this;
        m_device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        if( m_device ) {
            m_on = true;
            SDL_PauseAudioDevice(m_device, 0);
        }
    }
    void turn() {
        if( m_device ) {
            SDL_LockAudioDevice(m_device);
            m_on = !m_on;
            SDL_UnlockAudioDevice(m_device);
        }
    }
    void close() {
        if( m_device ) {
            SDL_CloseAudioDevice(m_device);
        }
        m_device = 0;
    }
};

//
// All of it
//

class Greeting : public RenderListener {
    typedef jau::font::typecast2::Font<Contours> Font;

    Options m_options;
    Builder m_builder;
    std::unique_ptr<Font> m_font, m_bold;
    Mesh m_title[4], m_title_edges[4];
    float m_intro = 0;
    int m_unfolded = 0;                    // letters that have said what they stand for
    Compiler m_compiler;
    Music m_music;

    Program m_bird, m_curve, m_mirror, m_world, m_screen, m_light, m_star, m_side, m_leafy, m_solid, m_sheet, m_fish;
    std::map<std::string, Mesh> m_texts;
    Mesh m_petal, m_petal_line, m_ring, m_disc, m_row, m_row_line, m_frame, m_letter, m_letter_edges, m_square, m_sheet_mesh, m_crane, m_umbrella;
    float m_letter_x = 0, m_letter_y = 0;  // on a curve of it
    GLuint m_letters = 0, m_lights = 0, m_live = 0, m_stars = 0, m_heart = 0;
    GLsizei m_star_count = 0, m_heart_count = 0;
    struct Canvas { GLuint texture = 0, fbo = 0, depth = 0; int width = 1, height = 1; } m_below, m_scene;  // mirrored, and sky and water
    int m_detail = 2;                      // of four, for the canvases
    float m_slow = 0;                      // seconds of slow pictures
    int m_width = 1, m_height = 1;
    // Where one looks from: the eye, and ahead, right and above of it
    float m_eye[3] = {0, 1.45f, 4.6f}, m_ahead[3] = {0, 0, -1}, m_right[3] = {1, 0, 0}, m_above[3] = {0, 1, 0}, m_view[16] = {};
    GLint m_screen_fbo = 0;
    float m_unit = 1;                      // pixels
    std::string m_renderer, m_driver;

    float m_time = 0, m_story = 0, m_tour = 0, m_hint = 12, m_page_time = 10, m_gather = 0, m_beside = 0;
    bool m_touring = false;
    int m_page = 0;
    float m_knob[pages] = {}, m_shown[pages] = {};
    bool m_toggle[pages] = {};

    struct Ripple { float x, z, age, strength; };
    std::vector<Ripple> m_ripples;
    float m_in = 0;                        // how deep the breath is
    float m_dance = 0, m_whirl = 0;
    // When these began, in seconds from now: long ago at first
    float m_drop = 1000, m_comet = 1000, m_cranes = 1000, m_wind = 1000;
    int m_comets = 0, m_drops = 2;
    float m_drop_x = 0.35f, m_drop_z = 1.75f;
    int m_triangles = 0;
    float m_bare = 0;                      // letters show their triangles
    float m_handles[3][2] = {{0.02f, -0.45f}, {0.60f, 0.62f}, {1.30f, -0.45f}};
    int m_held = -1;
    bool m_handled = false, m_pressed = false;
    float m_drag_y = 0, m_drag_knob = 0;

    int m_formula = -1;                    // whose function moves the lights
    Flow m_flow = nullptr, m_flow_before = nullptr;
    float m_flow_time = 10;
    std::vector<float> m_xy = std::vector<float>(size_t(lights) * 2), m_xy_before = m_xy;
    float m_look = 0;
    time_t m_saved = 0;

  public:
    Greeting(Options o) : RenderListener(RenderListener::Private()), m_options(std::move(o)) {
        for(int i = 0; i < pages; ++i) {
            m_shown[i] = m_knob[i] = page_texts[i].start;
        }
    }

    bool prepare(const char* program) {
        // A light typeface if there is one, or gamp's own.
        const std::string light = getenv("GAMP_OWN_FONT") ? "" : "/usr/share/fonts/truetype/lato/Lato-Light.ttf";
        for(const std::string& path : {light, gamp::resolve_asset("fonts/freefont/FreeSansBold.ttf")}) {
            if( ::access(path.c_str(), R_OK) == 0 ) {
                m_font = std::make_unique<Font>(m_builder, path);
                if( m_font->isValid() ) {
                    break;
                }
            }
        }
        if( !m_font || !m_font->isValid() ) {
            fprintf(stderr, "no font\n");
            return false;
        }
        m_bold = std::make_unique<Font>(m_builder, gamp::resolve_asset("fonts/freefont/FreeSansBold.ttf"));
        if( !m_bold->isValid() ) {
            m_bold = std::make_unique<Font>(m_builder, "/usr/share/fonts/truetype/lato/Lato-Light.ttf");
        }
        m_compiler.find(program);
        if( !m_options.flow.empty() ) {
            formulas.push_back({"Yours", "", nullptr});
            m_knob[compiler] = m_shown[compiler] = float(formulas.size() - 1);
        }
        return true;
    }

    void key(const WindowSRef& win, VKeyCode k, const jau::fraction_timespec& when) {
        if( m_intro < intro_leaves && k != VKeyCode::VK_M && k != VKeyCode::VK_F ) {
            m_intro = intro_leaves;
            if( k != VKeyCode::VK_H ) {
                return;
            }
        }
        m_hint = std::max(m_hint, 5.0f);
        switch( k ) {
            case VKeyCode::VK_H: tour(!m_touring); break;
            case VKeyCode::VK_M: m_music.turn(); break;
            case VKeyCode::VK_D: let_fall(); break;
            case VKeyCode::VK_I:
                if( !m_touring ) {
                    m_intro = m_story = 0;
                    m_unfolded = 0;
                }
                break;
            case VKeyCode::VK_F: {
                SDL_Window* const w = reinterpret_cast<SDL_Window*>(win->windowHandle());  // NOLINT
                SDL_SetWindowFullscreen(w, SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                break;
            }
            case VKeyCode::VK_ESCAPE:
                if( m_touring ) {
                    tour(false);
                } else {
                    win->dispose(when);
                }
                break;
            case VKeyCode::VK_LEFT: turn(-1); break;
            case VKeyCode::VK_RIGHT: case VKeyCode::VK_ENTER: turn(1); break;
            case VKeyCode::VK_UP: change(1); break;
            case VKeyCode::VK_DOWN: change(-1); break;
            case VKeyCode::VK_SPACE: toggle(); break;
            default: break;
        }
    }
    void wheel(float v) { change(v > 0 ? 1.0f : -1.0f); }

    void press(float px, float py) {
        const float x = to_x(px), y = to_y(py);
        if( m_intro < intro_leaves ) {
            m_intro = intro_leaves;
            return;
        }
        m_hint = std::max(m_hint, 5.0f);
        m_pressed = true;
        m_held = -1;
        m_drag_y = y;
        m_drag_knob = m_knob[m_page];
        if( !m_touring ) {
            if( y < -0.82f ) {
                tour(true);
                m_pressed = false;
            } else {
                touch(x, y);
            }
            return;
        }
        if( y < -0.78f ) {
            turn(x < 0 ? -1 : 1);
            m_pressed = false;
        } else if( x > 1.25f && y > 0.78f ) {
            tour(false);
            m_pressed = false;
        } else if( side == m_page ) {
            float nearest = 0.2f;
            for(int i = 0; i < 3; ++i) {
                const float d = std::hypot(m_handles[i][0] - x, m_handles[i][1] - y);
                if( d < nearest ) {
                    nearest = d, m_held = i;
                }
            }
        }
    }
    void drag(float px, float py) {
        if( !m_pressed || !m_touring ) {
            return;
        }
        const float x = to_x(px), y = to_y(py);
        if( m_held >= 0 ) {
            m_handled = true;
            m_handles[m_held][0] = std::clamp(x, -0.10f, 1.45f);
            m_handles[m_held][1] = std::clamp(y, -0.70f, 0.66f);
        } else if( side != m_page ) {
            const PageText& p = page_texts[m_page];
            m_knob[m_page] = std::clamp(m_drag_knob + std::round((y - m_drag_y) * (last(m_page) - p.first) / 1.2f), p.first, last(m_page));
        }
    }
    void release() { m_pressed = false; m_held = -1; }

    bool init(const WindowSRef& win, const jau::fraction_timespec& when) override {
        const std::string version(reinterpret_cast<const char*>(glGetString(GL_VERSION)));  // NOLINT
        m_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));               // NOLINT
        if( const size_t end = m_renderer.find(" ("); end != std::string::npos ) {
            m_renderer.resize(end);
        }
        m_driver = SDL_GetCurrentVideoDriver();
        m_driver = m_driver == "x11" ? "X11" : m_driver == "wayland" ? "Wayland" : m_driver == "KMSDRM" ? "the bare Linux console, by KMS"
                 : "no display at all: " + m_driver;
        if( !m_curve.make(curve_vertex, curve_fragment) || !m_bird.make(bird_vertex, bird_fragment) || !m_mirror.make(quad_vertex, mirror_fragment) || !m_world.make(quad_vertex, world_fragment) ||
            !m_screen.make(quad_vertex, screen_fragment) || !m_star.make(star_vertex, light_fragment) || !m_sheet.make(petal_vertex, petal_fragment) ||
            !m_solid.make(solid_vertex, solid_fragment) || !m_leafy.make(leaf_vertex, leaf_fragment) || !m_fish.make(fish_vertex, fish_fragment) ||
            !m_light.make(light_vertex, light_fragment) || !m_side.make(quad_vertex, side_fragment) ) {
            win->dispose(when);
            return false;
        }
        m_square = mesh({{-1, -1, 0, 0}, {1, -1, 0, 0}, {-1, 1, 0, 0}, {-1, 1, 0, 0}, {1, -1, 0, 0}, {1, 1, 0, 0}});
        m_petal = filled({petal(0, false)});
        m_petal_line = filled({fine(petal(0, false), 6), fine(petal(0.012f, true), 6)});
        m_ring = filled({fine(ellipse(1, false), 4), fine(ellipse(0.97f, true), 4)});
        m_disc = filled({ellipse(1, false)});
        m_row = filled({rounded(1.3f, 0.2f, 0.06f, false)});
        m_row_line = filled({fine(rounded(1.3f, 0.2f, 0.06f, false), 6), fine(inset(1.3f, 0.2f, 0.06f, 0.005f), 6)});
        m_frame = filled({fine(rounded(1.7f, 1.5f, 0.06f, false), 8), fine(inset(1.7f, 1.5f, 0.06f, 0.004f), 8)});
        letter();
        for(size_t i = 0; i < std::size(meanings); ++i) {
            std::vector<Point> points, edges;
            const float w = title(meanings[i].letter, points);
            for(Point& q : points) { q.x -= w / 2; }
            for(size_t k = 0; k < points.size(); ++k) {
                const Point &a = points[k], &b = points[k % 3 == 2 ? k - 2 : k + 1];
                edges.push_back({a.x, a.y, 0, 0});
                edges.push_back({b.x, b.y, 0, 0});
            }
            m_title[i] = mesh(points);
            m_title_edges[i] = mesh(edges);
        }
        scatter();
        m_intro = m_options.begin_at_pond || !m_options.shot.empty() ? 1000 : 0;
        heart();
        m_sheet_mesh = sheet(10, 18);
        crane();
        m_umbrella = filled(umbrella());
        if( m_options.detail ) {
            m_detail = m_options.detail;
        }
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_screen_fbo);
        glDisable(GL_DEPTH_TEST);
        if( m_options.shot.empty() && !m_options.quiet ) {
            m_music.open();
        }
        if( !m_options.shot.empty() ) {
            // As if somebody had been here since.
            if( m_options.page >= 0 ) {
                tour(true);
                m_page = std::min(m_options.page, pages - 1);
                if( m_options.knob >= 0 ) {
                    m_knob[m_page] = m_options.knob;
                }
                m_toggle[m_page] = m_options.toggle;
            }
            if( m_options.intro >= 0 ) {
                m_intro = 0;
                m_options.time = m_options.intro;
            }
            const float begin = m_options.intro >= 0 ? 0 : std::max(0.0f, m_options.time - 12);
            m_time = m_story = begin;
            for(int i = 0; i < 32 * 60 && m_time < m_options.time; ++i) {
                update(1.0f / 60);
                if( m_compiler.busy() ) {
                    SDL_Delay(5);
                }
            }
        }
        return true;
    }

    void dispose(const WindowSRef&, const jau::fraction_timespec&) override { m_music.close(); }

    void reshape(const WindowSRef&, const jau::math::Recti& view, const jau::fraction_timespec&) override {
        m_width = std::max(1, view.width());
        m_height = std::max(1, view.height());
        m_unit = std::min(float(m_width) / 3.2f, float(m_height) / 2);
        canvases();
    }

    void display(const WindowSRef& win, const jau::fraction_timespec& when) override {
        const float now = float(when.to_double());
        if( m_options.shot.empty() ) {
            // Whatever the pause was, nothing jumps.
            update(std::clamp(now - m_now, 0.0f, 0.1f));
            pace(now - m_now);
        }
        m_now = now;
        draw();
        if( !m_options.shot.empty() ) {
            write(m_options.shot);
            win->dispose(when);
        }
    }

  private:
    float m_now = 0;

    float to_x(float px) const { return (px - float(m_width) / 2) / m_unit; }
    float to_y(float py) const { return (float(m_height) / 2 - py) / m_unit; }

    float last(int page) const { return compiler == page ? float(formulas.size() - 1) : page_texts[page].last; }

    void tour(bool on) {
        m_touring = on;
        m_page_time = 0;
        m_hint = 8;
    }
    void turn(int by) {
        if( !m_touring ) {
            return;
        }
        m_page = (m_page + by + pages) % pages;
        m_page_time = 0;
    }
    void change(float by) {
        if( m_touring ) {
            // The history is read downwards.
            const float d = history == m_page || stack == m_page ? -by : by;
            m_knob[m_page] = std::clamp(m_knob[m_page] + d, page_texts[m_page].first, last(m_page));
        }
    }
    void toggle() {
        if( !m_touring ) {
            return;
        }
        m_toggle[m_page] = !m_toggle[m_page];
        if( compiler == m_page ) {
            m_formula = -1;
        }
    }

    //
    // Meshes
    //

    static Contour inset(float w, float h, float r, float by) {
        Contour c = rounded(w - 2 * by, h - 2 * by, r - by, true);
        for(Corner& q : c) { q.x += by, q.y += by; }
        return c;
    }
    static Mesh mesh(const std::vector<Point>& points) {
        Mesh m;
        glGenBuffers(1, &m.buffer);
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(points.size() * sizeof(Point)), points.data(), GL_STATIC_DRAW);
        m.count = GLsizei(points.size());
        return m;
    }
    static Mesh filled(const std::vector<Contour>& contours) {
        std::vector<Point> points;
        triangles(contours, 0, points);
        return mesh(points);
    }

    static constexpr float letter_size = 0.86f, letter_height = 0.52f;   // the middle of them
    static float column(size_t i) { return ( float(i) - 1.5f ) * 0.76f; }
    /** A letter in gamp's own typeface, which is bold. Returns its width. */
    float title(const char* letter_, std::vector<Point>& points) const {
        const auto g = m_bold->glyphByCodepoint(uint32_t(letter_[0]));
        if( g && g->shape() ) {
            triangles(g->shape()->all, 0, points);
        }
        return g ? g->advanceWidth() : 0;
    }
    float outline(const std::string& s, float spacing, std::vector<Point>& points) {
        float x = 0;
        for(size_t i = 0; i < s.size(); ) {
            const unsigned char c = (unsigned char)s[i++];
            uint32_t code = c < 0x80 ? c : c < 0xe0 ? c & 31U : c & 15U;
            for(int more = c < 0x80 ? 0 : c < 0xe0 ? 1 : 2; more > 0 && i < s.size(); --more) {
                code = code << 6U | ( (unsigned char)s[i++] & 63U );
            }
            const auto g = m_font->glyphByCodepoint(code);
            if( !g ) {
                continue;
            }
            if( g->shape() && !g->shape()->all.empty() ) {
                triangles(g->shape()->all, x, points);
            }
            x += g->advanceWidth() + spacing;
        }
        return x - spacing;
    }

    const Mesh& text(const std::string& s, bool wide) {
        const std::string name = ( wide ? "w" : "n" ) + s;
        const auto i = m_texts.find(name);
        if( i != m_texts.end() ) {
            return i->second;
        }
        std::vector<Point> points;
        const float width = outline(s, wide ? 0.10f : 0.012f, points);
        Mesh m = mesh(points);
        m.width = width;
        return m_texts[name] = m;
    }

    /** The one to come close to. */
    void letter() {
        std::vector<Point> points, edges;
        const float width = outline("&", 0, points);
        float top = 0;
        for(Point& p : points) { p.x -= width / 2, p.y -= 0.35f; }
        for(size_t i = 0; i + 2 < points.size(); i += 3) {
            const Point* const t = &points[i];
            for(int k = 0; k < 3; ++k) {
                edges.push_back({t[k].x, t[k].y, 0, 0});
                edges.push_back({t[(k + 1) % 3].x, t[(k + 1) % 3].y, 0, 0});
            }
            // The middle of a curve is half its middle point, and a quarter of each end.
            for(int k = 0; k < 3; ++k) {
                if( std::abs(std::abs(t[k].u) - 0.5f) < 0.01f && std::abs(t[k].v) > 0.5f ) {
                    const Point &c = t[k], &a = t[(k + 1) % 3], &b = t[(k + 2) % 3];
                    const float size = std::hypot(a.x - b.x, a.y - b.y);
                    if( size > top ) {
                        top = size;
                        m_letter_x = c.x / 2 + ( a.x + b.x ) / 4;
                        m_letter_y = c.y / 2 + ( a.y + b.y ) / 4;
                    }
                }
            }
        }
        m_letter = mesh(points);
        m_letter_edges = mesh(edges);
    }

    struct Place { float x, y; };
    /** As many places in what is written as there are lights, from left to right */
    static std::vector<Place> places(const std::vector<Point>& number, float width, std::minstd_rand& random) {
        const float size = width > 0 ? 2.3f / width : 1;
        std::vector<float> areas;
        float sum = 0;
        for(size_t i = 0; i + 2 < number.size(); i += 3) {
            const Point* const t = &number[i];
            sum += std::abs((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y));
            areas.push_back(sum);
        }
        const auto any = [&random] { return float(random() - 1) / float(std::minstd_rand::max()); };
        std::vector<Place> goals;
        while( goals.size() < lights ) {
            // Of some places the one that is farthest from all others.
            Place best{0, 0};
            float far = -1;
            for(int tries = 0; tries < 8; ) {
                const size_t i = size_t(std::lower_bound(areas.begin(), areas.end(), any() * sum) - areas.begin());
                float a = any(), b = any();
                if( a + b > 1 ) {
                    a = 1 - a, b = 1 - b;
                }
                const Point* const t = &number[std::min(i, areas.size() - 1) * 3];
                const auto at = [&](float Point::* f) { return t[0].*f + a * (t[1].*f - t[0].*f) + b * (t[2].*f - t[0].*f); };
                const float u = std::abs(at(&Point::u)), v = at(&Point::v);
                if( ( t[0].u != 0 || t[0].v != 0 ) && ( std::abs(v) - 0.1f - u * (1 - u) ) * v > 0 ) {
                    continue;  // beside the curve
                }
                ++tries;
                const Place p{(at(&Point::x) - width / 2) * size, (at(&Point::y) - 0.36f) * size};
                float near = 1e9f;
                for(const Place& g : goals) { near = std::min(near, (g.x - p.x) * (g.x - p.x) + (g.y - p.y) * (g.y - p.y)); }
                if( near > far ) {
                    far = near, best = p;
                }
            }
            goals.push_back(best);
        }
        std::sort(goals.begin(), goals.end(), [](const Place& a, const Place& b) { return a.x < b.x; });
        return goals;
    }

    /** Where the lights are at rest, and where in 2027 and in gamp's name. */
    void scatter() {
        std::minstd_rand random(2027);
        const auto any = [&random] { return float(random() - 1) / float(std::minstd_rand::max()); };
        std::vector<Point> number, name;
        const float width = outline("2027", 0.03f, number);
        const std::vector<Place> goals = places(number, width, random);
        for(size_t i = 0; i < std::size(meanings); ++i) {
            std::vector<Point> one;
            const float w = title(meanings[i].letter, one);
            for(const Point& q : one) { name.push_back({q.x - w / 2 + column(i) / letter_size, q.y, q.u, q.v}); }
        }
        // They are about the middle already.
        std::vector<Place> letters = places(name, 0, random);
        struct Home { float x, y, z; };
        std::vector<Home> rest;
        for(int i = 0; i < lights; ++i) {
            // Over the pond, and most of them low
            const float h = any(), z = any();
            rest.push_back({(any() * 2 - 1) * (2.6f + 3.4f * z), 0.08f + 2.3f * h * h * h, 2.4f - 9.0f * z});
        }
        // From left to right, so that few need to cross.
        std::sort(rest.begin(), rest.end(), [](const Home& a, const Home& b) { return a.x < b.x; });
        std::vector<float> data;
        for(size_t i = 0; i < lights; ++i) {
            data.insert(data.end(), {rest[i].x, rest[i].y, rest[i].z, 0, goals[i].x, goals[i].y, any(), any()});
        }
        for(GLuint* buffer : {&m_lights, &m_letters}) {
            glGenBuffers(1, buffer);
            glBindBuffer(GL_ARRAY_BUFFER, *buffer);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
            for(size_t i = 0; i < lights; ++i) { data[8 * i + 4] = letters[i].x, data[8 * i + 5] = letters[i].y; }
        }
        glGenBuffers(1, &m_live);

        std::vector<float> stars;
        for(int i = 0; i < 1100; ++i) {
            const float a = (any() * 2 - 1) * 1.5f, e = 0.10f + 1.25f * any();
            stars.insert(stars.end(), {std::sin(a) * std::cos(e), std::sin(e), -std::cos(a) * std::cos(e), any()});
        }
        m_star_count = GLsizei(stars.size() / 4);
        glGenBuffers(1, &m_stars);
        glBindBuffer(GL_ARRAY_BUFFER, m_stars);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(stars.size() * sizeof(float)), stars.data(), GL_STATIC_DRAW);
    }

    /** A square to be bent: from -1 to 1 across, and 0 to 1 along. */
    static Mesh sheet(int across, int along) {
        std::vector<Point> points;
        const auto at = [&](int i, int k) { return Point{2 * float(i) / float(across) - 1, float(k) / float(along), 0, 0}; };
        for(int k = 0; k < along; ++k) {
            for(int i = 0; i < across; ++i) {
                for(const Point& p : {at(i, k), at(i + 1, k), at(i, k + 1), at(i, k + 1), at(i + 1, k), at(i + 1, k + 1)}) { points.push_back(p); }
            }
        }
        return mesh(points);
    }

    /** The seed pod, and the stamens around it. */
    void heart() {
        std::vector<float> data;
        const auto put = [&data](float r, float a, float y, float loose, float light, float yellow) {
            data.insert(data.end(), {r * std::cos(a), y, r * std::sin(a), loose, light, yellow});
        };
        const float profile[][4] = {{0.05f, 0.05f, 0.20f, 0.2f}, {0.075f, 0.16f, 0.45f, 0.35f}, {0.125f, 0.27f, 0.85f, 0.55f}, {0.115f, 0.285f, 1.1f, 0.7f}, {0, 0.28f, 0.95f, 0.6f}};
        constexpr int around = 28;
        for(int k = 0; k < 4; ++k) {
            for(int i = 0; i < around; ++i) {
                const float a = 2 * pi * float(i) / around, b = 2 * pi * float(i + 1) / around;
                const float *p = profile[k], *q = profile[k + 1];
                put(p[0], a, p[1], 0, p[2], p[3]); put(p[0], b, p[1], 0, p[2], p[3]); put(q[0], a, q[1], 0, q[2], q[3]);
                put(q[0], a, q[1], 0, q[2], q[3]); put(p[0], b, p[1], 0, p[2], p[3]); put(q[0], b, q[1], 0, q[2], q[3]);
            }
        }
        // The seeds in it
        for(int i = 0; i < 13; ++i) {
            const float r = 0.095f * std::sqrt((float(i) + 0.4f) / 13), a = float(i) * golden_angle, x = r * std::cos(a), z = r * std::sin(a);
            for(int k = 0; k < 6; ++k) {
                for(const float c : {-1.0f, float(k), float(k + 1)}) {
                    const float w = c < 0 ? 0 : 0.012f;
                    data.insert(data.end(), {x + w * std::cos(c * pi / 3), 0.292f, z + w * std::sin(c * pi / 3), 0, 0.42f, 0.25f});
                }
            }
        }
        for(int i = 0; i < 170; ++i) {
            const float a = float(i) * golden_angle, u = float((i * 37) % 170) / 170, far = 0.17f + 0.13f * u, high = 0.20f + 0.16f * (1 - u) + 0.03f * std::sin(float(i) * 5.0f);
            const auto way = [&](float t) { return std::pair<float, float>{0.07f + (far - 0.07f) * t * t * 0.9f + 0.02f * t, 0.06f + (high - 0.06f) * t}; };
            for(int k = 0; k < 4; ++k) {
                const float t0 = float(k) / 4, t1 = float(k + 1) / 4, thin = 0.016f, wide = 0.042f;
                const float w0 = k == 3 ? wide : thin, w1 = k == 3 ? wide * 0.6f : thin, l = k == 3 ? 1.35f : 0.55f, y = k == 3 ? 1 : 0.8f;
                const auto [r0, h0] = way(t0);
                const auto [r1, h1] = way(t1);
                put(r0, a - w0, h0, t0, l, y); put(r0, a + w0, h0, t0, l, y); put(r1, a - w1, h1, t1, l * 1.1f, y);
                put(r1, a - w1, h1, t1, l * 1.1f, y); put(r0, a + w0, h0, t0, l, y); put(r1, a + w1, h1, t1, l * 1.1f, y);
            }
        }
        m_heart_count = GLsizei(data.size() / 6);
        glGenBuffers(1, &m_heart);
        glBindBuffer(GL_ARRAY_BUFFER, m_heart);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
    }

    static void canvas(Canvas& c, int width, int height, bool deep) {
        if( !c.fbo ) {
            glGenTextures(1, &c.texture);
            glGenFramebuffers(1, &c.fbo);
            glGenRenderbuffers(1, &c.depth);
        }
        c.width = std::max(1, width);
        c.height = std::max(1, height);
        glBindTexture(GL_TEXTURE_2D, c.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, c.width, c.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        for(const GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) {
            glTexParameteri(GL_TEXTURE_2D, f, GL_LINEAR);
        }
        for(const GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) {
            glTexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, c.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c.texture, 0);
        if( deep ) {
            glBindRenderbuffer(GL_RENDERBUFFER, c.depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, c.width, c.height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c.depth);
        }
    }
    void canvases() {
        const int by = 5 - m_detail;  // 1 to 4
        canvas(m_scene, m_width / by, m_height / by, false);
        canvas(m_below, m_width / (by + 1), m_height / (by + 1), true);
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_screen_fbo));
    }
    /** Less detail if the pictures come slowly for some time. It does not come back, for that would be seen. */
    void pace(float took) {
        if( m_options.detail || took > 0.5f || m_time < 2 ) {
            return;
        }
        m_slow = std::max(0.0f, m_slow + ( took > 0.030f ? took : -took ));
        if( m_slow > 2 && m_detail > 1 ) {
            --m_detail;
            m_slow = 0;
            canvases();
        }
    }

    //
    // Time
    //

    /** In, a moment of rest, and out, which takes longer. */
    static float breath(float b) {
        b -= std::floor(b);
        return smooth(0, 0.42f, b) * (1 - smooth(0.50f, 0.98f, b));
    }
    /** Which verse it is, and how much of it has passed: 2.5 is the middle of the third. */
    static float verse_at(float story) {
        float all = 0;
        for(const Verse& v : verses) { all += v.seconds; }
        story = std::fmod(story, all);
        for(int i = 0; i < verse_count; ++i) {
            if( story < verses[i].seconds ) {
                return float(i) + story / verses[i].seconds;
            }
            story -= verses[i].seconds;
        }
        return 0;
    }
    /** A drop, whose wave shows what is behind all this. */
    void let_fall() {
        m_drop = -0.9f;
        ++m_drops;
        m_drop_x = 0.95f * std::sin(m_time * 1.7f);
        m_drop_z = 1.55f + 0.35f * std::cos(m_time);
    }
    static float unfolds(int letter_) { return 6.0f + 1.45f * float(letter_); }
    /** How much the intro is there: the lights are its letters, and one looks above the water. */
    float introduced() const { return smooth(2.2f, 4.9f, m_intro) * (1 - smooth(intro_leaves - 0.6f, intro_leaves + 1.6f, m_intro)); }

    /** What comes from time to time, by the verse. */
    void events(float before, float now) {
        const auto at = [&](float v) { return before < v && now >= v && now - before < 0.5f; };
        if( at(1.05f) || at(5.10f) || at(8.55f) ) {
            m_comet = 0;
            ++m_comets;
            ++m_music.comets;
        }
        if( at(3.16f) || at(9.28f) ) { let_fall(); }
        if( at(4.02f) || at(7.45f) ) { m_cranes = 0; }
        if( at(7.90f) || at(4.75f) ) { m_wind = 0; }
        // The water feels it when the flower opens.
        for(int i = 0; i < verse_count; ++i) {
            if( at(float(i) + 0.12f) ) {
                m_ripples.push_back({0, 0, 0.5f, 0.5f});
            }
        }
    }

    void update(float dt) {
        m_time += dt;
        m_page_time += dt;
        m_intro += dt;
        const bool introducing = m_intro < intro_leaves;
        if( !introducing ) {
            m_hint = std::max(0.0f, m_hint - dt);
        }
        m_tour += std::clamp(( m_touring ? 1.0f : 0.0f ) - m_tour, -dt / 1.5f, dt / 1.5f);
        if( !m_touring && !introducing ) {
            m_story += dt;
        }
        for(int i = 0; i < pages; ++i) {
            m_shown[i] += (m_knob[i] - m_shown[i]) * (1 - std::exp(-dt * 6));
        }
        for(Ripple& r : m_ripples) { r.age += dt; }
        std::erase_if(m_ripples, [](const Ripple& r) { return r.age > 7; });
        const float b = verse_at(m_story);
        if( !m_touring && !introducing ) {
            events(verse_at(std::max(0.0f, m_story - dt)), b);
        }
        for(float* age : {&m_drop, &m_comet, &m_cranes, &m_wind}) { *age += dt; }
        if( m_drop >= 0 && m_drop < dt * 1.01f ) {
            m_ripples.push_back({m_drop_x, m_drop_z, 0, 1.4f});
            ++m_music.drops;
        }
        m_in = mix(breath(b), breath(m_time / breath_seconds), smooth(0.3f, 0.7f, m_tour));
        // A dance that begins fast, and slows down until 2027 stands still. They part in the tenth breath.
        m_dance += std::clamp(( m_touring ? 0 : m_intro < intro_seconds ? smooth(0.2f, 1.2f, m_intro) * (1 - smooth(3.2f, 5, m_intro)) : smooth(5.70f, 6.05f, b) * (1 - smooth(6.70f, 7.0f, b)) ) - m_dance, -dt, dt);
        m_whirl += dt * mix(0.35f, 2.9f, std::max(smooth(5.6f, 6.05f, b) * (1 - smooth(6.10f, 6.75f, b)), 1 - smooth(1, 4.5f, m_intro)));
        const float goal = smooth(6.42f, 6.97f, b) * (1 - smooth(9.30f, 9.95f, b));
        const float shown = m_tour > 0.5f ? together == m_page ? m_shown[together] / page_texts[together].last : 0 : goal;
        m_gather += std::clamp(shown - m_gather, -dt / 2, dt / 2);
        m_beside += std::clamp(( m_tour > 0 ? 1.0f : 0.0f ) - m_beside, -dt / 2, dt / 2);
        if( !m_handled ) {
            m_handles[1][0] = 0.62f + 0.35f * std::sin(m_time * 0.4f);
            m_handles[1][1] = 0.35f + 0.27f * std::cos(m_time * 0.53f);
        }
        m_music.verse = b;
        if( introducing ) {
            // It rises to the letters, and rests at the name of who made it.
            m_music.verse = m_intro < 2.4f ? 6.1f : m_intro < 4.9f ? 6.6f : m_intro < 8.4f ? 7.1f : m_intro < 11.9f ? 7.6f : m_intro < 14.8f ? 8.1f : m_intro < 18 ? 8.6f : m_intro < 21.5f ? 9.1f : 8.6f;
            for(; m_unfolded < 4 && m_intro > unfolds(m_unfolded); ++m_unfolded) { ++m_music.touches; }
        }
        m_music.breath = m_in;
        // A dance and a shooting star wake one up.
        m_music.awake = m_touring ? 0 : introducing ? smooth(0, 1, m_intro) * (1 - smooth(3.2f, 5.5f, m_intro)) : std::max(smooth(5.55f, 6.0f, b) * (1 - smooth(6.25f, 6.85f, b)), 0.3f * smooth(0, 0.4f, m_comet) * (1 - smooth(0.6f, 3, m_comet)));
        m_music.bare = smooth(0, 0.35f, m_drop) * (1 - smooth(3.0f, 4.6f, m_drop));
        m_music.beats_a_minute = mix(76, 50, smooth(0, 9.5f, b));
        if( m_touring && compiler == m_page ) {
            flow(dt);
        }
    }

    /** A finger on the water */
    void touch(float x, float y) {
        look();
        float d[3];
        for(int i = 0; i < 3; ++i) { d[i] = m_ahead[i] + 0.40f * ( x * m_right[i] + y * m_above[i] ); }
        if( d[1] < -0.02f ) {
            const float far = -m_eye[1] / d[1];
            if( m_ripples.size() > 5 ) {
                m_ripples.erase(m_ripples.begin());
            }
            m_ripples.push_back({m_eye[0] + d[0] * far, m_eye[2] + d[2] * far, 0, 1});
            ++m_music.touches;
        }
    }

    void flow(float dt) {
        const int wanted = int(std::lround(m_knob[compiler]));
        Formula& f = formulas[size_t(wanted)];
        m_look -= dt;
        if( !f.flow && !m_options.flow.empty() && m_look < 0 ) {
            m_look = 0.3f;
            struct stat st{};
            if( ::stat(m_options.flow.c_str(), &st) == 0 && st.st_mtime != m_saved ) {
                m_saved = st.st_mtime;
                std::ifstream in(m_options.flow);
                f.text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                m_formula = -1;
            }
        }
        const auto use = [this](Flow to) {
            m_flow_before = m_flow ? m_flow : to;
            m_flow = to;
            m_flow_time = 0;
        };
        if( wanted != m_formula && !m_compiler.busy() ) {
            m_formula = wanted;
            if( m_compiler.there() ) {
                m_compiler.compile(f.text);
            } else if( f.flow ) {
                use(f.flow);
            }
        }
        if( const Flow made = m_compiler.ready() ) {
            use(made);
        }
        m_flow_time += dt;
        if( !m_flow ) {
            return;
        }
        m_flow(m_xy.data(), lights, m_time);
        const float k = smooth(0, 1.6f, m_flow_time);
        if( k < 1 ) {
            m_flow_before(m_xy_before.data(), lights, m_time);
        }
        for(size_t i = 0; i < m_xy.size(); ++i) {
            const float v = std::clamp(m_xy[i], -9.0f, 9.0f), before = std::clamp(m_xy_before[i], -9.0f, 9.0f);
            m_xy[i] = k < 1 ? mix(before, v, k) : v;
        }
    }

    //
    // Pictures
    //

    void draw(const Mesh& m, float x, float y, float size, float angle, Color c, float alpha, float light = 0, float xray = 0, GLenum mode = GL_TRIANGLES, float tips = 0) {
        if( alpha <= 0.002f || !m.count ) {
            return;
        }
        glUniform4f(m_curve["place"], size * std::cos(angle), size * std::sin(angle), x, y);
        glUniform4f(m_curve["color"], c.r * alpha, c.g * alpha, c.b * alpha, alpha * (1 - light));
        glUniform1f(m_curve["xray"], xray);
        glUniform1f(m_curve["tips"], tips);
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(mode, 0, m.count);
    }
    /** At its left end, or by align at its middle (0.5) or right end (1). */
    void write(const std::string& s, float x, float y, float size, float align, Color c, float alpha, bool wide = false) {
        if( alpha > 0.002f && !s.empty() ) {
            const Mesh& m = text(s, wide);
            draw(m, x - align * m.width * size, y, size, 0, c, alpha, 0, m_bare);
        }
    }
    void square() {
        glBindBuffer(GL_ARRAY_BUFFER, m_square.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    void use(Program& p) {
        glUseProgram(p.id);
        const float w = float(m_width) / m_unit / 2, h = float(m_height) / m_unit / 2;
        p.set("fit", 1 / w, 1 / h, w, h);
    }

    /** Where one stands, and looks: at the flower, or for the tour up to the sky. */
    void look() {
        const float up = smooth(0, 1, m_tour), b = verse_at(m_story);
        const auto during = [b](float from, float there, float leaves, float gone) { return smooth(from, there, b) * (1 - smooth(leaves, gone, b)); };
        // About the flower, closer, and down to the water: quick at first, and slowly to rest.
        const float about = (1 - up) * (0.07f * std::sin(m_time * 0.05f) - 0.42f * during(0.9f, 2.6f, 3.4f, 4.6f) + 0.50f * during(4.4f, 5.6f, 5.9f, 6.65f)
                                        - 0.22f * during(7.5f, 8.8f, 9.1f, 9.95f));
        const float close = 4.6f - 1.0f * during(1.6f, 2.9f, 3.6f, 4.8f) - 0.7f * during(5.6f, 6.1f, 6.2f, 6.8f) + 0.10f * std::cos(m_time * 0.06f);
        const float high = 1.45f - 0.62f * during(3.9f, 4.8f, 5.2f, 6.2f) + 0.55f * during(2.6f, 3.2f, 3.6f, 4.4f) + 0.04f * m_in;
        m_eye[0] = close * std::sin(about);
        m_eye[1] = high;
        m_eye[2] = close * std::cos(about);
        const float turn = -about, pitch = mix(std::atan2(0.86f + 0.10f * m_gather - high, close) + 0.47f * smooth(1.4f, 4.6f, m_intro) * (1 - smooth(intro_leaves - 0.5f, intro_seconds + 1.5f, m_intro)), 0.62f, up);
        const float ahead[3] = {std::sin(turn) * std::cos(pitch), std::sin(pitch), -std::cos(turn) * std::cos(pitch)};
        const float right[3] = {std::cos(turn), 0, std::sin(turn)};
        const float above[3] = {-std::sin(turn) * std::sin(pitch), std::cos(pitch), std::cos(turn) * std::sin(pitch)};
        std::copy(ahead, ahead + 3, m_ahead);
        std::copy(right, right + 3, m_right);
        std::copy(above, above + 3, m_above);
        const float w = 0.40f * float(m_width) / m_unit / 2, h = 0.40f * float(m_height) / m_unit / 2, near = 0.3f, far = 200;
        const auto row = [this](int i, const float* v, float by) {
            float d = 0;
            for(int k = 0; k < 3; ++k) { m_view[k * 4 + i] = v[k] * by, d -= v[k] * m_eye[k]; }
            m_view[12 + i] = d * by;
        };
        row(0, right, 1 / w);
        row(1, above, 1 / h);
        row(3, ahead, 1);
        row(2, ahead, (far + near) / (far - near));
        m_view[14] -= 2 * far * near / (far - near);
    }
    /** What all that is in the world wants to know. */
    void use(Program& p, float in, float dawn, float mirror, float alpha) {
        use(p);
        glUniformMatrix4fv(p["view"], 1, GL_FALSE, m_view);
        glUniform3f(p["eye"], m_eye[0], m_eye[1] * mirror, m_eye[2]);
        glUniform3fv(p["ahead"], 1, m_ahead);
        glUniform3fv(p["right"], 1, m_right);
        glUniform3fv(p["above"], 1, m_above);
        p.set("time", m_time);
        p.set("breath", in);
        p.set("dawn", dawn);
        p.set("mirror", mirror);
        p.set("alpha", alpha);
        p.set("pixels", m_unit);
        // Its wave, and three seconds behind it the picture closes again.
        const float drop = std::max(0.0f, m_drop);
        p.set("wave", m_drop_x, m_drop_z, drop < 25 ? drop * 1.35f : 0, drop < 25 ? std::max(0.0f, drop - 3.2f) * 1.35f : 0);
        // A shooting star is fast, and its trace takes its time.
        const float way = 1 - std::pow(1 - std::min(1.0f, m_comet / 1.1f), 3.0f), end = smooth(0.35f, 2.6f, m_comet);
        const float side = m_comets % 2 ? 1.0f : -1.0f;
        const auto point = [&](const char* name, float k) {
            const float x = side * mix(-0.52f, 0.36f, k) - 0.05f, y = mix(0.27f, 0.105f, k) + 0.02f * std::sin(k * pi), n = 1 / std::sqrt(x * x + y * y + 1);
            glUniform3f(p[name], x * n, y * n, -n);
        };
        point("comet", way);
        point("tail", way * end);
        // The ribbon is brightest at two places, and then all are in 2027.
        for(int i = 0; i < 2; ++i) {
            const float a = m_whirl + pi * float(i), k = smooth(0.3f, 1, m_gather), side2 = i ? 0.8f : -0.8f;
            const float x = std::cos(a) * (1.55f + 0.45f * std::sin(a * 2 + 1)), y = 0.85f + 0.50f * std::sin(a * 3), z = std::sin(a) * (1.45f + 0.35f * std::cos(a * 3));
            p.set(i ? "lamp2" : "lamp", mix(x, side2, k), mix(y, 1.9f, k), mix(z, -2.5f, k), 0.10f + 0.75f * m_dance * (1 - k) + 1.1f * k);
        }
        p.set("shining", m_comet < 2.6f ? 1.5f * (1 - end) * smooth(0, 0.1f, m_comet) : 0);
    }

    void draw() {
        const float in = m_in, dawn = 0.95f * smooth(0.1f, 1, m_gather) * (1 - 0.75f * m_tour), world = 1 - smooth(0.75f, 1, m_tour);
        look();
        glEnableVertexAttribArray(0);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const float stars = 1 - 0.92f * dawn;
        if( world > 0 ) {
            glBindFramebuffer(GL_FRAMEBUFFER, m_below.fbo);
            glViewport(0, 0, m_below.width, m_below.height);
            glClear(GL_DEPTH_BUFFER_BIT);
            use(m_mirror, in, dawn, 1, 1);
            square();
            glEnable(GL_BLEND);
            draw_stars(in, dawn, -1, 0.7f * stars, float(m_below.width) / float(m_width));
            glDisable(GL_BLEND);
            flowers(in, dawn, -1, 1);
            glEnable(GL_BLEND);
            cranes(in, dawn, -1);
            draw_lights(in, dawn, 0, -1, float(m_below.width) / float(m_width));
            glDisable(GL_BLEND);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_scene.fbo);
        glViewport(0, 0, m_scene.width, m_scene.height);
        use(m_world, in, dawn, 1, 1);
        glBindTexture(GL_TEXTURE_2D, m_below.texture);
        float rings[6 * 4] = {};
        for(size_t i = 0; i < m_ripples.size() && i < 6; ++i) {
            const Ripple& r = m_ripples[m_ripples.size() - 1 - i];
            rings[4 * i] = r.x, rings[4 * i + 1] = r.z, rings[4 * i + 2] = r.age, rings[4 * i + 3] = r.strength * (1 - smooth(1, 7, r.age));
        }
        glUniform4fv(m_world["rings"], 6, rings);
        square();
        glEnable(GL_BLEND);
        if( world > 0 ) {
            koi(in, dawn);
        }
        glDisable(GL_BLEND);

        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_screen_fbo));
        glViewport(0, 0, m_width, m_height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        use(m_screen);
        m_screen.set("slip", m_drop > 0 ? smooth(0, 0.08f, m_drop) * (1 - smooth(0.12f, 0.75f, m_drop)) : 0);
        glBindTexture(GL_TEXTURE_2D, m_scene.texture);
        square();
        glEnable(GL_BLEND);
        draw_stars(in, dawn, 1, stars, 1);
        cranes(in, dawn, 1);
        m_triangles = 0;
        if( world > 0 ) {
            leaves(in, dawn);
            glDisable(GL_BLEND);
            flowers(in, dawn, 1, 1);
            petals(in, dawn);
            glEnable(GL_BLEND);
        }
        const bool formula = compiler == m_page && m_flow && m_tour > 0;
        draw_lights(in, dawn, formula ? smooth(0.3f, 1.8f, m_page_time) * smooth(0.4f, 1, m_tour) : 0, 1, 1);

        use(m_curve);
        const float calm = (1 - m_tour) * smooth(intro_leaves, intro_leaves + 1.5f, m_intro);
        intro();
        if( calm > 0 ) {
            greeting(calm);
            hints(dawn, calm);
        }
        drop();
        if( m_tour > 0 ) {
            const float a = smooth(0.35f, 1, m_tour);
            page(m_page, a * smooth(0, 0.7f, m_page_time), in);
            frame(a);
        }
        const float hint = smooth(0, 2, m_hint) * calm * smooth(1, 4, m_time);
        write("H   the story behind it        D   what it really is        M   music        F   whole display        I   intro", 0, -0.93f, 0.046f, 0.5f, white, 0.8f * hint);
    }

    void sheets(Program& p) {
        glBindBuffer(GL_ARRAY_BUFFER, m_sheet_mesh.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glUseProgram(p.id);
    }

    void flowers(float in, float dawn, float mirror, float alpha) {
        glEnable(GL_DEPTH_TEST);
        // One that breathes, and two that have not opened yet
        flower_at(0, 0, 1, 0, in, dawn, mirror, alpha, false);
        flower_at(-2.55f, -2.6f, 0.62f, 1.3f, 0.10f + 0.12f * in, dawn, mirror, alpha, true);
        flower_at(3.05f, -4.0f, 0.70f, 2.7f, 0.30f + 0.25f * in, dawn, mirror, alpha, true);
        glDisable(GL_DEPTH_TEST);
    }
    void flower_at(float x, float z, float size, float turned, float in, float dawn, float mirror, float alpha, bool small) {
        struct Ring { int count; float length, width, shut, open, back_shut, back_open; };
        constexpr float degree = pi / 180;
        static constexpr Ring all[] = {
            {6, 0.56f, 0.200f, 10, 74, -34, -34}, {8, 0.76f, 0.245f, 18, 76, -40, -38}, {8, 0.92f, 0.285f, 26, 76, -46, -42},
            {10, 1.02f, 0.300f, 36, 84, -52, -46}, {11, 1.06f, 0.285f, 52, 101, -52, -44},
        };
        use(m_sheet, in, dawn, mirror, alpha);
        sheets(m_sheet);
        m_sheet.set("fall", 0, 0, 0, 0);
        int number = 0;
        for(int k = 0; k < 5; ++k) {
            const Ring& r = all[k];
            for(int i = 0; i < r.count; ++i, ++number) {
                const float own = std::fmod(float(number) * 0.61803f, 1.0f), other = std::fmod(float(number) * 0.75488f + 0.3f, 1.0f);
                // The outer ones go first, and none does what its neighbor does.
                const float late = 0.05f * float(4 - k) + 0.10f * own;
                const float open = 0.16f + 0.84f * smooth(late, 0.72f + late, in);
                const float lean = mix(r.shut, r.open, open) + 7 * (own - 0.5f), back = mix(r.back_shut, r.back_open, open) + 8 * (other - 0.5f);
                m_sheet.set("place", x, z, size, turned + 2 * pi * (float(i) + 0.5f * float(k % 2) + 0.22f * (other - 0.5f)) / float(r.count) + 0.35f * float(k));
                m_sheet.set("shape", r.length * (0.95f + 0.10f * own), r.width * (0.94f + 0.12f * other), lean * degree, back * degree);
                m_sheet.set("more", mix(0.62f, 0.36f, open), own, 0.055f + 0.012f * float(k), 0.13f - 0.012f * float(k));
                glDrawArrays(GL_TRIANGLES, 0, m_sheet_mesh.count);
                m_triangles += m_sheet_mesh.count / 3;
            }
        }
        if( small ) {
            return;
        }
        use(m_solid, in, dawn, mirror, alpha);
        m_solid.set("place", x, z, size, 0);
        glBindBuffer(GL_ARRAY_BUFFER, m_heart);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<const void*>(4 * sizeof(float)));  // NOLINT
        glDrawArrays(GL_TRIANGLES, 0, m_heart_count);
        glDisableVertexAttribArray(1);
    }

    /** Some that the wind has taken */
    void petals(float in, float dawn) {
        if( m_wind > 22 ) {
            return;
        }
        glEnable(GL_DEPTH_TEST);
        use(m_sheet, in, dawn, 1, 1);
        sheets(m_sheet);
        for(int i = 0; i < 16; ++i) {
            const float own = std::fmod(float(i) * 0.61803f, 1.0f), other = std::fmod(float(i) * 0.75488f, 1.0f), t = m_wind - 5.5f * own;
            if( t < 0 ) {
                continue;
            }
            // A gust, and then they only sink.
            const float gone = 2.6f * (1 - std::exp(-t * 0.55f)) + 0.27f * t, y = 2.6f + 0.9f * other - 0.20f * t - 0.35f * std::sin(t * 1.1f + own * 6) * std::exp(-t * 0.1f);
            if( y < 0.02f ) {
                continue;
            }
            m_sheet.set("place", 0, 0, 0.17f + 0.06f * other, own * 6);
            m_sheet.set("shape", 1, 0.27f, 1.4f, -0.9f);
            m_sheet.set("more", 0.28f, own, 0, 0);
            m_sheet.set("fall", 3.2f - gone * 1.15f + 2.6f * std::fmod(own * 7, 1.0f), y, 1.4f - 3.6f * other + 0.4f * std::sin(t * 0.8f + own * 9), 0.7f + own * 6 + 1.9f * (1 - std::exp(-t * 0.5f)) + 0.5f * t);
            glDrawArrays(GL_TRIANGLES, 0, m_sheet_mesh.count);
        }
        glDisable(GL_DEPTH_TEST);
    }

    void crane() {
        std::vector<Point> points;
        constexpr int parts = 10;
        for(const float side : {-1.0f, 1.0f}) {
            const auto wing = [side](int i, bool back) {
                const float w = float(i) / parts, chord = 0.30f * std::pow(1 - w, 0.45f) * (1 - 0.25f * w) + 0.02f, sweep = 0.10f * std::sin(w * 2.6f) - 0.16f * w * w;
                return Point{side * (0.04f + 0.98f * w), sweep + ( back ? -chord * 0.62f : chord * 0.38f ), w, 0};
            };
            for(int i = 0; i < parts; ++i) {
                for(const Point& p : {wing(i, false), wing(i + 1, false), wing(i, true), wing(i, true), wing(i + 1, false), wing(i + 1, true)}) { points.push_back(p); }
            }
        }
        // From the bill to the feet
        const float body[][2] = {{0.98f, 0}, {0.86f, 0.018f}, {0.80f, 0.030f}, {0.74f, 0.016f}, {0.40f, 0.020f}, {0.24f, 0.062f}, {0, 0.075f}, {-0.24f, 0.050f}, {-0.36f, 0.014f}, {-0.86f, 0.010f}, {-0.92f, 0}};
        for(size_t i = 0; i + 1 < std::size(body); ++i) {
            const float *p = body[i], *q = body[i + 1];
            for(const Point& c : {Point{-p[1], p[0], 0, 0}, Point{p[1], p[0], 0, 0}, Point{-q[1], q[0], 0, 0}, Point{-q[1], q[0], 0, 0}, Point{p[1], p[0], 0, 0}, Point{q[1], q[0], 0, 0},
                                 Point{0, p[0], 0, -p[1]}, Point{0, p[0], 0, p[1]}, Point{0, q[0], 0, -q[1]}, Point{0, q[0], 0, -q[1]}, Point{0, p[0], 0, p[1]}, Point{0, q[0], 0, q[1]}}) { points.push_back(c); }
        }
        m_crane = mesh(points);
    }
    void cranes(float in, float dawn, float mirror) {
        const float t = m_cranes;
        if( t > 26 || m_tour > 0.9f ) {
            return;
        }
        use(m_bird, in, dawn, mirror, smooth(0, 2, t) * (1 - smooth(22, 26, t)) * (1 - m_tour));
        glBindBuffer(GL_ARRAY_BUFFER, m_crane.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        for(int i = 0; i < 7; ++i) {
            const float k = float(( i + 1 ) / 2), side = i % 2 ? 1.0f : -1.0f, own = float(i) * 1.7f;
            const float x = -9.5f + 0.80f * t - 0.95f * k + 0.12f * std::sin(t * 0.5f + own), y = 2.05f + 0.30f * std::sin(t * 0.16f) + 0.13f * std::sin(t * 0.7f + own) + 0.05f * k;
            // Some beats, and then they glide.
            const float glide = smooth(-0.2f, 0.7f, std::sin(t * 0.62f - 0.35f * k)), phase = t * 5.2f - 0.7f * k + own * 0.15f;
            m_bird.set("place", x, y, -6.2f + side * 0.85f * k, 0.62f);
            m_bird.set("beat", phase, mix(0.52f, 0.05f, glide), std::cos(0.10f), std::sin(0.10f) * std::cos(t * 0.16f));
            glDrawArrays(GL_TRIANGLES, 0, m_crane.count);
        }
    }

    /** The drop before it arrives, and what its wave gives away. */
    void drop() {
        if( m_drop < 0 ) {
            const float k = (m_drop + 0.9f) / 0.9f, y = 3.1f * (1 - k * k);
            float q[4] = {};
            const float p[4] = {m_drop_x, y, m_drop_z, 1};
            for(int i = 0; i < 4; ++i) { for(int c = 0; c < 4; ++c) { q[i] += m_view[c * 4 + i] * p[c]; } }
            const float w = float(m_width) / m_unit / 2, h = float(m_height) / m_unit / 2, x = q[0] / q[3] * w, at = q[1] / q[3] * h;
            for(int i = 0; i < 9; ++i) {
                const float a = float(i) / 9;
                draw(m_disc, x, at + 0.09f * a * (0.4f + k), 0.011f * (1 - a), 0, {0.75f, 0.97f, 1}, 0.8f * (1 - m_tour) * (1 - a * 0.5f), 0.4f);
            }
        }
        const float seen = smooth(0.25f, 0.8f, m_drop) * (1 - smooth(4.6f, 6.2f, m_drop)) * (1 - m_tour);
        if( seen <= 0 ) {
            return;
        }
        const std::string all[3][6] = {
            {"gamp::render::gl", "3 flowers = " + std::to_string(m_triangles) + " triangles", "fireflies = " + std::to_string(lights) + " points", "water = 5 cosines", "sky = f(direction)", "you = real"},
            {"gamp::graph::OutlineShape", "letter = .moveTo().quadTo().closePath()", "curve = 1 triangle, 1 question", "font = Typecast2", "size = any", "this breath = real"},
            {"gamp::wt::Window", "shown by " + m_driver, "drawn by " + m_renderer, "keys, mouse, touch = events", "umbrella = 11 curves", "this moment = real"},
        };
        const auto& lines = all[m_drops % 3];
        for(int i = 0; i < 6; ++i) {
            // Letter by letter
            const std::string& l = lines[i];
            const size_t n = size_t(std::clamp((m_drop - 0.3f - 0.42f * float(i)) * 34, 0.0f, float(l.size())));
            write(l.substr(0, n), -1.5f, 0.82f - 0.085f * float(i), 0.052f, 0, i == 5 ? gold : Color{0.45f, 0.95f, 1}, 0.9f * seen);
        }
    }

    void leaves(float in, float dawn) {
        static constexpr float all[][4] = {
            {3.9f, -6.2f, 0.80f, 0.7f}, {-4.6f, -5.4f, 0.90f, 2.0f}, {-1.3f, -4.6f, 0.62f, 4.1f}, {3.2f, -3.7f, 0.72f, 5.2f}, {-2.7f, -2.3f, 0.66f, 1.1f},
            {1.75f, -1.75f, 0.60f, 3.0f}, {-1.55f, -0.55f, 0.56f, 0.3f}, {1.50f, 0.55f, 0.52f, 2.4f}, {-2.75f, 0.75f, 0.62f, 5.7f}, {2.75f, -0.35f, 0.46f, 4.4f},
            {-0.95f, 1.25f, 0.34f, 3.6f}
        };
        use(m_leafy, in, dawn, 1, 1);
        glBindBuffer(GL_ARRAY_BUFFER, m_square.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        for(const auto& l : all) {
            const float t = m_time * 0.11f + l[3] * 3;
            m_leafy.set("place", l[0] + 0.05f * std::sin(t), l[1] + 0.04f * std::cos(t * 1.3f), l[2], l[3] + 0.06f * std::sin(t * 0.7f));
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
    }

    void koi(float in, float dawn) {
        use(m_fish, in, dawn, 1, 1);
        sheets(m_fish);
        for(int i = 0; i < 4; ++i) {
            const float k = float(i), pace_ = 0.085f + 0.014f * k, t = m_time * pace_ + k * 1.9f;
            const auto x = [k](float a) { return ( 1.9f + 0.30f * k ) * std::sin(a) + 0.45f * std::sin(2.3f * a + k); };
            const auto z = [k](float a) { return 1.05f + ( 0.95f + 0.25f * k ) * std::cos(1.27f * a + 1.7f * k) - 0.35f * k; };
            const auto heading = [&](float a) { return std::atan2(z(a + 0.02f) - z(a), x(a + 0.02f) - x(a)); };
            const float turn = std::remainder(heading(t + 0.05f) - heading(t - 0.05f), 2 * pi);
            m_fish.set("place", x(t), z(t), 0.62f + 0.09f * float(i % 3), heading(t));
            m_fish.set("beat", m_time * (2.6f + 0.4f * k), std::clamp(-turn, -0.4f, 0.4f), 0, 0);
            m_fish.set("more", 0, x(t), k * 2.1f + 0.6f, z(t));
            glDrawArrays(GL_TRIANGLES, 0, m_sheet_mesh.count);
        }
    }

    void draw_stars(float in, float dawn, float mirror, float dim, float scale) {
        use(m_star, in, dawn, mirror, 1);
        glUniform3f(m_star["eye"], m_eye[0], m_eye[1], m_eye[2]);
        m_star.set("dim", dim);
        m_star.set("pixels", m_unit * scale);
        glBindBuffer(GL_ARRAY_BUFFER, m_stars);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(GL_POINTS, 0, m_star_count);
    }

    void draw_lights(float in, float dawn, float formula, float mirror, float scale) {
        use(m_light, in, dawn, mirror, 1);
        m_light.set("pixels", m_unit * scale);
        const bool named = m_intro < intro_leaves + 1.7f;
        m_light.set("gather", named ? introduced() : m_gather);
        m_light.set("formula", formula);
        m_light.set("beside", named ? 1 : m_beside);
        if( named ) {
            glUniform3f(m_light["flat_place"], letter_size, 0, letter_height);
        } else {
            glUniform3f(m_light["flat_place"], 0.64f, 0.55f, -0.02f);
        }
        m_light.set("dance", smooth(0, 1, m_dance));
        m_light.set("whirl", m_whirl);
        const bool ours = formula > 0 || ( together == m_page && m_touring );
        m_light.set("dim", ours ? 1 : mix(1, 0.35f, m_tour));
        glBindBuffer(GL_ARRAY_BUFFER, m_live);
        static std::vector<float> placed(size_t(lights) * 2);
        if( formula > 0 ) {
            const float w = float(m_width) / m_unit / 2, h = float(m_height) / m_unit / 2;
            for(size_t i = 0; i < lights; ++i) {
                placed[2 * i] = (0.70f + 0.70f * m_xy[2 * i]) / w;
                placed[2 * i + 1] = (-0.02f + 0.70f * m_xy[2 * i + 1]) / h;
            }
        }
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(placed.size() * sizeof(float)), placed.data(), GL_STREAM_DRAW);
        glEnableVertexAttribArray(2);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, named ? m_letters : m_lights);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<const void*>(4 * sizeof(float)));  // NOLINT
        glDrawArrays(GL_POINTS, 0, lights);
        glDisableVertexAttribArray(2);
        glDisableVertexAttribArray(3);
    }

    void lotus(float x, float y, float size, float in, float alpha, int petals, bool lines) {
        for(int layer = 3; layer >= 0; --layer) {
            const float k = float(layer), n = float(petals ? petals : layer < 2 ? 8 : 16);
            // The outer ones open later.
            const float open = smooth(0.06f * k, 0.76f + 0.08f * k, in);
            const float s = size * (0.20f + 0.115f * k + (0.06f + 0.05f * k) * open);
            const Color c = layer == 0 ? gold : layer == 1 ? rose : layer == 2 ? violet : teal;
            const float turn = ( layer % 2 ? 0.02f : -0.02f ) * m_time + k * pi / n;
            for(int i = 0; i < int(n); ++i) {
                const float a = turn + 2 * pi * float(i) / n;
                if( !lines ) {
                    draw(m_petal, x, y, s, a, c, alpha * (0.19f + 0.15f * open), 0.6f, 0, GL_TRIANGLES, 1);
                }
                draw(m_petal_line, x, y, s, a, mix(c, white, 0.2f), alpha * (0.40f + 0.30f * open), 0.5f, 0, GL_TRIANGLES, 0.85f);
            }
        }
    }

    /** Where in the picture a place in the world is, in units. False if it is behind. */
    bool seen_at(float x, float y, float z, float& to_x_, float& to_y_) const {
        float q[4] = {};
        const float p[4] = {x, y, z, 1};
        for(int i = 0; i < 4; ++i) { for(int c = 0; c < 4; ++c) { q[i] += m_view[c * 4 + i] * p[c]; } }
        to_x_ = q[0] / q[3] * float(m_width) / m_unit / 2;
        to_y_ = q[1] / q[3] * float(m_height) / m_unit / 2;
        return q[3] > 0.1f;
    }

    /** gamp's name, what it means, and who made it */
    void intro() {
        const float t = m_intro, leave = smooth(intro_leaves - 0.5f, intro_leaves + 1.0f, t), there = (1 - leave) * (1 - m_tour);
        // Out of the dark
        draw(m_square, 0, 0, 9, 0, {0, 0, 0}, 1 - smooth(0, 1.6f, t));
        if( there <= 0 ) {
            return;
        }
        static constexpr Color colors[] = {teal, gold, rose, violet};
        for(int i = 0; i < 4; ++i) {
            const size_t k = size_t(i);
            const float own = float(i) * 0.16f, bones = smooth(3.9f + own, 4.6f + own, t), full = smooth(4.9f + own, 6.1f + own, t);
            const float said = smooth(unfolds(i), unfolds(i) + 0.9f, t), rest = smooth(13.2f, 14.4f, t);
            // Each comes forward in its turn, and light runs over all of them once.
            const float turn = smooth(unfolds(i) - 0.2f, unfolds(i) + 0.4f, t) * (1 - smooth(unfolds(i) + 0.9f, unfolds(i) + 2.0f, t));
            const float x = column(k), size = letter_size * (1 + 0.10f * turn) * (1 + 0.25f * leave), run = std::exp(-8 * (x + 2.4f - 1.5f * (t - 12.4f)) * (x + 2.4f - 1.5f * (t - 12.4f)));
            const float y = letter_height - 0.36f * size + 0.05f * turn + 0.012f * std::sin(t * 0.9f + float(i));
            const Color c = mix(mix(colors[i], white, 0.18f), white, std::min(1.0f, 0.75f * turn + run));
            // Lit from behind
            for(int g = 3; g > 0; --g) { draw(m_title[k], x, y - 0.012f * float(g), size * (1 + 0.022f * float(g)), 0, colors[i], 0.07f * full * there * (1 + turn), 1); }
            draw(m_title[k], x, y, size, 0, mix(c, {0.05f, 0.05f, 0.18f}, 0.62f - 0.35f * std::min(1.0f, turn + run)), there * bones * (0.35f + 0.60f * full), 0, 1 - full);
            // Lighter towards the top, as glass is before the sky
            draw(m_title[k], x, y, size, 0, c, there * full * 1.25f, 1, 0, GL_TRIANGLES, 1);
            draw(m_title_edges[k], x, y, size, 0, c, there * bones * (1 - 0.92f * full), 0.4f, 0, GL_LINES);

            const float shift = 0.05f * (1 - said);
            write(meanings[i].word, x, 0.045f - shift, 0.105f, 0.5f, white, there * said * (0.72f + 0.28f * turn));
            write(meanings[i].more, x, -0.050f - shift, 0.044f, 0.5f, mix(colors[i], white, 0.35f), there * smooth(unfolds(i) + 0.5f, unfolds(i) + 1.3f, t) * 0.9f);
            draw(m_disc, x, 0.170f, 0.011f, 0, colors[i], there * said * (1 - rest * 0.5f));
        }
        const float next = smooth(17.6f, 18.5f, t);
        const float who = smooth(12.6f, 13.8f, t) * there * (1 - next), where = smooth(13.6f, 14.8f, t) * there * (1 - next);
        write("created by", 0, -0.33f, 0.055f, 0.5f, white, 0.75f * who);
        write("Jausoft", 0, -0.49f + 0.02f * (1 - who), 0.165f, 0.5f, gold, who, true);
        write("Göthel Software", 0, -0.60f, 0.058f, 0.5f, white, 0.85f * where);
        write("https://jausoft.com/cgit/gamp.git/about/", 0, -0.70f, 0.052f, 0.5f, teal, 0.95f * where);
        draw(m_umbrella, 0, -0.205f, 0.050f, -0.25f, gold, 0.9f * who);

        // Whom the greeting is from, and for whom
        const auto line = [&](const char* s, float y, float size, Color c, float from) {
            const float k = smooth(from, from + 1.2f, t);
            write(s, 0, y - 0.03f * (1 - k), size, 0.5f, c, there * k);
        };
        line("greetings sparked by", -0.25f, 0.055f, white, 18.4f);
        line("Xerxes Rånby", -0.40f, 0.140f, gold, 18.8f);
        line("with assistance from the digital awareness of Claude", -0.51f, 0.058f, white, 19.9f);
        line("for humanity and all sentient forms of awareness", -0.67f, 0.082f, teal, 21.3f);
    }

    /** Small traces of gamp: a line for each verse, and an umbrella among the stars. */
    void hints(float dawn, float alpha) {
        const float b = verse_at(m_story), t = b - std::floor(b);
        const Verse& v = verses[int(b) % verse_count];
        const float a = alpha * smooth(0.10f, 0.25f, t) * (1 - smooth(0.88f, 0.98f, t)) * (1 - smooth(0, 1, m_hint));
        const Mesh& m = text(v.hint, false);
        write(v.hint, 1.5f - m.width * 0.040f, -0.94f, 0.040f, 0, white, 0.60f * a);
        draw(m_umbrella, 1.5f - m.width * 0.040f - 0.055f, -0.922f, 0.022f, -0.25f, gold, 0.80f * a);

        // Its stars come forward as one breathes in.
        static constexpr float stars[][2] = {{-1, 0}, {-0.80f, 0.52f}, {-0.36f, 0.86f}, {0, 0.95f}, {0.36f, 0.86f}, {0.80f, 0.52f}, {1, 0}, {0.34f, 0.02f}, {-0.34f, 0.02f},
                                             {0, 0.05f}, {0, -0.45f}, {0, -0.90f}, {0.20f, -1.10f}, {0.40f, -0.92f}};
        static constexpr int lines[][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {6, 7}, {7, 8}, {8, 0}, {3, 9}, {9, 10}, {10, 11}, {11, 12}, {12, 13}};
        const float night = (1 - smooth(0, 0.4f, dawn)) * alpha;
        float at[std::size(stars)][2];
        for(size_t i = 0; i < std::size(stars); ++i) {
            const float x = -0.42f + 0.062f * (stars[i][0] * 0.95f + stars[i][1] * 0.30f), y = 0.185f + 0.056f * (stars[i][1] * 0.95f - stars[i][0] * 0.30f);
            if( !seen_at(m_eye[0] + 90 * x, m_eye[1] + 90 * y, m_eye[2] - 90, at[i][0], at[i][1]) ) {
                return;
            }
            const float own = 0.75f + 0.25f * std::sin(m_time * (0.9f + 0.13f * float(i)) + float(i));
            draw(m_disc, at[i][0], at[i][1], 0.0042f + 0.0016f * float(i % 3), 0, {0.86f, 0.92f, 1}, 0.9f * night * own, 0.8f);
        }
        for(const auto& l : lines) {
            for(int i = 1; i < 14; ++i) {
                const float k = float(i) / 14;
                draw(m_disc, mix(at[l[0]][0], at[l[1]][0], k), mix(at[l[0]][1], at[l[1]][1], k), 0.0016f, 0, {0.6f, 0.75f, 1}, 0.55f * night * m_in, 0.6f);
            }
        }
    }

    void greeting(float alpha) {
        const float b = verse_at(m_story);
        const int verse = int(b) % verse_count;
        const float t = b - std::floor(b);
        const float first = smooth(0.02f, 0.16f, t) * (1 - smooth(0.42f, 0.50f, t)), second = smooth(0.52f, 0.64f, t) * (1 - smooth(0.90f, 0.99f, t));
        const Verse& v = verses[verse];
        m_bare = smooth(0.8f, 1.6f, m_drop) * (1 - smooth(3.6f, 4.8f, m_drop));
        if( 7 == verse ) {
            write(v.line, 0, -0.76f, 0.155f, 0.5f, white, alpha * smooth(0.02f, 0.25f, t) * (1 - smooth(0.88f, 0.99f, t)));
        } else {
            write(v.line, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * first);
            write(v.below, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * second);
        }
        m_bare = 0;
    }

    /** What all pages have. */
    void frame(float alpha) {
        for(int i = 0; i < pages; ++i) {
            const bool here = i == m_page;
            draw(m_disc, (float(i) - float(pages - 1) / 2) * 0.09f, -0.835f, here ? 0.016f : 0.009f, 0, here ? gold : white, alpha * ( here ? 1 : 0.5f ));
        }
        std::string s = "←  →   pages        ↑  ↓   ";
        s += page_texts[m_page].knob;
        if( page_texts[m_page].toggle ) {
            s += std::string("        space   ") + page_texts[m_page].toggle;
        }
        write(s + "        esc   breathe", 0, -0.94f, 0.046f, 0.5f, white, 0.8f * alpha);
        write("×", 1.5f, 0.84f, 0.09f, 0.5f, white, 0.5f * alpha);
    }

    void clip(bool on, float alpha = 0) {
        if( on ) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(int(float(m_width) / 2 - 0.19f * m_unit), int(float(m_height) / 2 - 0.74f * m_unit), int(1.68f * m_unit), int(1.48f * m_unit));
        } else {
            glDisable(GL_SCISSOR_TEST);
            draw(m_frame, -0.2f, -0.75f, 1, 0, white, 0.25f * alpha);
        }
    }

    void page(int which, float a, float in) {
        const PageText& p = page_texts[which];
        const float x = -1.5f + 0.05f * (1 - a);
        write(p.title, x, 0.80f, 0.115f, 0, gold, a);
        float y = 0.58f;
        for(const char* line : p.lines) {
            if( line ) {
                const bool code = strstr(line, "java -cp") || strstr(line, "    Main");
                write(line, x, y, code ? 0.05f : 0.062f, 0, code ? teal : white, 0.92f * a);
                y -= 0.095f;
            }
        }
        const float v = m_shown[which];
        const int choice = int(std::lround(m_knob[which]));
        char s[200];
        switch( which ) {
            case history: page_history(x, a, v, choice); break;
            case zoom: {
                const float size = std::pow(10.0f, v / 16);
                const float scale = 1.75f * size, k = smooth(1, 2.2f, size);  // from its middle to its edge
                clip(true);
                draw(m_letter, 0.65f - k * m_letter_x * scale, -k * m_letter_y * scale, scale, 0, m_toggle[which] ? teal : white, a * ( m_toggle[which] ? 0.55f : 0.95f ),
                     0, m_toggle[which] ? 1 : 0);
                if( m_toggle[which] ) {
                    draw(m_letter_edges, 0.65f - k * m_letter_x * scale, -k * m_letter_y * scale, scale, 0, white, 0.8f * a, 0, 0, GL_LINES);
                }
                clip(false, a);
                snprintf(s, sizeof(s), "%.0f ×", double(size));
                write(s, x, -0.32f, 0.16f, 0, gold, a);
                snprintf(s, sizeof(s), "%d triangles, at any size", int(m_letter.count / 3));
                write(s, x, -0.45f, 0.055f, 0, white, 0.8f * a);
                break;
            }
            case side: page_side(a, v); break;
            case flower: {
                lotus(0.65f, 0.02f, 0.98f, in, a * std::min(1.0f, 11 / v), std::max(3, choice), m_toggle[which]);
                const int n = std::max(3, choice) * 4;
                snprintf(s, sizeof(s), "%d petals", n);
                write(s, x, 0.05f, 0.11f, 0, gold, a);
                snprintf(s, sizeof(s), "%d triangles", n * int(m_petal.count + m_petal_line.count) / 3);
                write(s, x, -0.07f, 0.055f, 0, white, 0.8f * a);
                break;
            }
            case compiler: page_compiler(x, a, choice); break;
            case stack: page_stack(x, a, v, choice); break;
            default: break;
        }
    }

    void page_history(float x, float a, float v, int choice) {
        const auto wave = [this](float at) { return -0.42f + 0.09f * std::sin(at * 1.9f + m_time * 0.25f); };
        const auto place = [](int i) { return -1.38f + 2.76f * float(i) / float(moment_count - 1); };
        for(int i = 0; i < 116; ++i) {
            const float at = -1.38f + 0.024f * float(i), done = -1.38f + 2.76f * v / float(moment_count - 1);
            draw(m_disc, at, wave(at), 0.0045f, 0, at <= done ? gold : white, a * ( at <= done ? 0.9f : 0.3f ));
        }
        for(int i = 0; i < moment_count; ++i) {
            const float near = std::max(0.0f, 1 - std::abs(v - float(i))), at = place(i);
            draw(m_disc, at, wave(at), 0.020f + 0.018f * near, 0, float(i) <= v + 0.5f ? gold : violet, a);
            draw(m_ring, at, wave(at), 0.045f + 0.035f * near * (1 + 0.15f * std::sin(m_time * 1.5f)), 0, white, a * near);
        }
        const Moment& m = moments[choice];
        const float k = a * std::max(0.0f, 1 - 2 * std::abs(v - float(choice)));
        write(m.when, x, 0.50f, 0.075f, 0, teal, k);
        write(m.what, x, 0.30f, 0.17f, 0, white, k);
        for(int i = 0; i < 3; ++i) { write(m.more[i], x, 0.12f - 0.095f * float(i), 0.065f, 0, white, 0.88f * k); }
    }

    void page_side(float a, float v) {
        clip(true);
        use(m_side);
        // The three points have the parameters (0, 0), (0.5, 0.5) and (1, 0).
        const float *A = m_handles[0], *C = m_handles[1], *B = m_handles[2];
        const float cx = C[0] - A[0], cy = C[1] - A[1], bx = B[0] - A[0], by = B[1] - A[1];
        float det = bx * cy - by * cx;
        if( std::abs(det) < 1e-4f ) {
            det = 1e-4f;
        }
        // p - A = beta (B - A) + gamma (C - A); across = beta + gamma / 2, up = gamma / 2
        const float b[2] = {cy / det, -cx / det}, g[2] = {-by / det, bx / det};
        const float s[2] = {b[0] + g[0] / 2, b[1] + g[1] / 2}, t[2] = {g[0] / 2, g[1] / 2};
        glUniform3f(m_side["across"], s[0], s[1], -s[0] * A[0] - s[1] * A[1]);
        glUniform3f(m_side["up"], t[0], t[1], -t[0] * A[0] - t[1] * A[1]);
        m_side.set("cell", v < 0.5f ? 0 : 0.012f * v);
        m_side.set("lines", m_toggle[side] ? 1 : 0);
        m_side.set("alpha", 0.92f * a);
        square();
        use(m_curve);
        clip(false, a);
        for(int i = 0; i < 3; ++i) {
            const float s2 = m_held == i ? 0.045f : 0.032f;
            draw(m_disc, m_handles[i][0], m_handles[i][1], s2, 0, i == 1 ? teal : white, a);
            draw(m_ring, m_handles[i][0], m_handles[i][1], s2 * 1.7f, 0, white, 0.7f * a);
        }
        draw(m_disc, -1.47f, -0.15f, 0.03f, 0, gold, a);
        write("inside: draw", -1.40f, -0.17f, 0.055f, 0, white, 0.85f * a);
        draw(m_disc, -1.47f, -0.25f, 0.03f, 0, {0.50f, 0.27f, 0.70f}, a);
        write("outside: leave", -1.40f, -0.27f, 0.055f, 0, white, 0.85f * a);
        write("if( v > u * (1 - u) )", -1.5f, -0.44f, 0.055f, 0, teal, a);
    }

    void page_compiler(float x, float a, int choice) {
        write("ftlc makes machine code of this", x, 0.62f, 0.055f, 0, white, 0.9f * a);
        write("formula while the lights move:", x, 0.53f, 0.055f, 0, white, 0.9f * a);
        const Formula& f = formulas[size_t(choice)];
        write(f.name, x, 0.36f, 0.095f, 0, teal, a);
        // At its semicolons, and then where there is room.
        float y = 0.25f;
        std::string line;
        const auto put = [&] {
            const size_t begin = line.find_first_not_of(" \n");
            if( begin != std::string::npos && y > -0.30f ) {
                write(line.substr(begin), x, y, 0.046f, 0, white, 0.95f * a);
                y -= 0.068f;
            }
            line.clear();
        };
        for(const char c : f.text) {
            line += c == '\n' ? ' ' : c;
            if( ';' == c || ( ' ' == c && line.size() > 42 ) ) {
                put();
            }
        }
        put();
        char s[200];
        if( !m_compiler.there() ) {
            write("No ftlc was found: these formulas were", x, -0.42f, 0.048f, 0, white, 0.75f * a);
            write("compiled with the program. Set FTLC to its path.", x, -0.50f, 0.048f, 0, white, 0.75f * a);
            return;
        }
        if( !m_compiler.error().empty() ) {
            write(m_compiler.error().substr(0, 60), x, -0.42f, 0.046f, 0, rose, a);
            return;
        }
        const float ms = float(m_compiler.milliseconds());
        if( ms <= 0 ) {
            return;
        }
        // To scale: 40 ms is all of it.
        const float unit = 1.15f / 40, k = smooth(0, 0.6f, m_flow_time);
        snprintf(s, sizeof(s), "compiled in %.1f ms", double(ms));
        write(s, x, -0.40f, 0.055f, 0, gold, a);
        bar(x, -0.45f, std::min(ms, 40.0f) * unit * k, gold, a);
        write("one picture at 60 a second: 16.7 ms", x, -0.56f, 0.048f, 0, white, 0.75f * a);
        bar(x, -0.61f, 16.7f * unit, teal, 0.7f * a);
#ifdef __FTLC__
        write("ftlc compiled this whole program, too.", x, -0.72f, 0.048f, 0, white, 0.6f * a);
#endif
    }
    void bar(float x, float y, float width, Color c, float a) {
        const int n = std::max(1, int(width / 0.018f));
        for(int i = 0; i < n; ++i) { draw(m_disc, x + 0.009f + 0.018f * float(i), y, 0.0075f, 0, c, a); }
    }

    void page_stack(float x, float a, float v, int choice) {
        for(int i = 0; i < layer_count; ++i) {
            const float near = std::max(0.0f, 1 - std::abs(v - float(i))), in = smooth(0.12f * float(i), 0.12f * float(i) + 0.8f, m_page_time);
            const float at = 0.02f - 0.09f * near + 0.3f * (1 - in), y = 0.40f - 0.235f * float(i);
            const Color c = mix(teal, violet, float(i) / float(layer_count - 1));
            draw(m_row, at, y, 1.12f, 0, c, a * in * (0.16f + 0.24f * near));
            draw(m_row_line, at, y, 1.12f, 0, near > 0.5f ? white : c, a * in * (0.5f + 0.5f * near));
            write(layers[i].name, at + 0.09f, y + 0.085f, 0.075f, 0, white, a * in * (0.7f + 0.3f * near));
        }
        const Layer& l = layers[choice];
        const float k = a * std::max(0.0f, 1 - 2 * std::abs(v - float(choice)));
        write(l.name, x, 0.42f, 0.09f, 0, teal, k);
        float y = 0.28f;
        for(const char* line : l.more) {
            write(line, x, y, 0.058f, 0, white, 0.9f * k);
            y -= 0.09f;
        }
        if( 3 == choice ) {
            write(m_driver, x, 0.09f, 0.062f, 0, gold, k);
        } else if( 4 == choice ) {
            write(m_renderer, x, 0.09f, 0.062f, 0, gold, k);
        } else if( 0 == choice ) {
#if defined(__FTLC__)
            write("Compiled by ftlc, in one pass.", x, 0.06f, 0.062f, 0, gold, k);
#elif defined(__clang__)
            write("Compiled by clang.", x, 0.06f, 0.062f, 0, gold, k);
#else
            write("Compiled by gcc.", x, 0.06f, 0.062f, 0, gold, k);
#endif
        }
    }

    void write(const std::string& path) const {
        std::vector<unsigned char> pixels(size_t(m_width) * size_t(m_height) * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << m_width << ' ' << m_height << "\n255\n";
        for(int y = m_height - 1; y >= 0; --y) {
            for(int x = 0; x < m_width; ++x) {
                out.write(reinterpret_cast<const char*>(&pixels[( size_t(y) * size_t(m_width) + size_t(x) ) * 4]), 3);  // NOLINT
            }
        }
        printf("%s\n", path.c_str());
    }
};
typedef std::shared_ptr<Greeting> GreetingRef;

class Keys : public KeyListener {
    GreetingRef m_to;
  public:
    Keys(GreetingRef to) : m_to(std::move(to)) {}
    void keyPressed(KeyEvent& e, const KeyboardTracker&) override {
        if( const WindowSRef win = e.source().lock() ) {
            m_to->key(win, e.keySym(), e.when());
        }
    }
};

class Pointer : public PointerListener {
    GreetingRef m_to;
    static float y(const PointerEvent& e) {
        const WindowSRef w = e.source().lock();
        return float(w && w->isPointerBLOriented() ? w->surfaceSize().y - 1 - e.position().y : e.position().y);
    }
  public:
    Pointer(GreetingRef to) : m_to(std::move(to)) {}
    void pointerPressed(PointerEvent& e) override { m_to->press(float(e.position().x), y(e)); }
    void pointerReleased(PointerEvent&) override { m_to->release(); }
    void pointerDragged(PointerEvent& e) override { m_to->drag(float(e.position().x), y(e)); }
    void pointerWheelMoved(PointerEvent& e) override {
        if( e.rotation().y != 0 ) {
            m_to->wheel(e.rotation().y);
        }
    }
};

}  // namespace

int main(int argc, char* argv[]) // NOLINT(bugprone-exception-escape)
{
    Options options;
    int width = 1280, height = 800;
    bool sized = false;
    for(int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        const char* const v = i + 1 < argc ? argv[i + 1] : "";
        if( a == "-toggle" || a == "-quiet" || a == "-nointro" ) {
            ( a == "-quiet" ? options.quiet : a == "-toggle" ? options.toggle : options.begin_at_pond ) = true;
            continue;
        }
        if( a == "-width" ) { width = atoi(v), sized = true; }
        else if( a == "-height" ) { height = atoi(v), sized = true; }
        else if( a == "-fps" ) { gamp::set_gpu_forced_fps(atoi(v)); }
        else if( a == "-shot" ) { options.shot = v; }
        else if( a == "-flow" ) { options.flow = v; }
        else if( a == "-time" ) { options.time = float(atof(v)); }
        else if( a == "-intro" ) { options.intro = float(atof(v)); }
        else if( a == "-page" ) { options.page = atoi(v) - 1; }
        else if( a == "-detail" ) { options.detail = std::clamp(atoi(v), 1, 4); }
        else if( a == "-knob" ) { options.knob = float(atof(v)); }
        else {
            printf("%s [-width W] [-height H] [-fps N] [-nointro] [-quiet] [-detail N] [-flow FILE] [-shot FILE [-time S] [-page N] [-knob V] [-toggle]]\n", argv[0]);
            return a == "-h" || a == "--help" ? 0 : 1;
        }
        ++i;
    }
    if( !gamp::init_gfx_subsystem(argv[0]) ) {
        return 1;
    }
    // On a console it has the whole display.
    if( SDL_DisplayMode mode; !sized && 0 == strcmp(SDL_GetCurrentVideoDriver(), "KMSDRM") && SDL_GetDesktopDisplayMode(0, &mode) == 0 ) {
        width = mode.w, height = mode.h;
    }
    const GreetingRef greeting = std::make_shared<Greeting>(options);
    if( !greeting->prepare(argv[0]) ) {
        return 1;
    }
    WindowSRef win;
    GLContextSRef context;
    for(const int samples : {8, 4, 0}) {
        GLCapabilities caps;
        caps.setMultiSamplesCount(samples);
        win = Window::create("Happy New Year", width, height, caps);
        context = win ? GLContext::create(win, GLProfile(GLProfile::GLES2), RenderContextFlags::none) : nullptr;
        if( context ) {
            break;
        }
    }
    if( !context ) {
        fprintf(stderr, "no window with OpenGL ES 2: %s\n", SDL_GetError());
        return 1;
    }
    win->addKeyListener(std::make_shared<Keys>(greeting));
    win->addPointerListener(std::make_shared<Pointer>(greeting));
    win->addRenderListener(greeting);
    win = nullptr;
    context = nullptr;
    while( gamp::mainloop_default() ) { }
    return 0;
}
