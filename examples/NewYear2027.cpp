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

// A new year's greeting to breathe with, six times a minute: a lotus of NURBS curves, and 2027 lights.
//
// H starts a tour of what it is made of: left and right turn its pages, up and down (or the wheel, or a finger) change
// what a page shows, space shows it in another way, and Escape goes back to breathing. M is for a quiet tone, F for the
// whole display, and Escape ends it.
//
// One page has ftlc compile a formula to machine code while the picture moves. It is found by the environment variable
// FTLC, in gamp's directory or on the PATH; without it the page uses what was compiled with this program.
//   -flow FILE   a formula of yours, compiled again whenever the file is saved, like: x = r * cos(a); y = r * sin(a);
//   -shot FILE [-time SECONDS] [-page N] [-knob V] [-toggle]   writes a picture (PPM), and ends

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
constexpr float breath_seconds = 10;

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
const char* const sky_fragment = PRECISION R"(
varying vec2 at;
uniform float time, breath, dawn;
void main() {
    float y = at.y * 0.5 + 0.5;
    vec3 night = mix(vec3(0.075, 0.035, 0.13), vec3(0.008, 0.014, 0.055), smoothstep(0.0, 0.9, y));
    vec3 morning = mix(vec3(0.66, 0.33, 0.30), vec3(0.10, 0.12, 0.34), smoothstep(-0.05, 0.75, y));
    vec3 c = mix(night, morning, dawn);
    for( int i = 0; i < 3; ++i ) {
        float k = float(i);
        float w = at.y - 0.50 + 0.30 * k + 0.24 * sin(at.x * 1.2 + time * 0.09 + k * 2.1 + 0.8 * sin(at.x * 0.7 - time * 0.06 + k));
        float band = exp(-w * w * (15.0 - 4.0 * k)) * (0.6 + 0.4 * sin(at.x * (2.1 + k) + time * 0.13 + 2.5 * sin(at.x * 0.8 + time * 0.07)));
        vec3 tint = i == 0 ? vec3(0.05, 0.34, 0.30) : i == 1 ? vec3(0.13, 0.13, 0.42) : vec3(0.30, 0.08, 0.28);
        c += tint * band * (0.45 + 0.35 * breath) * (1.0 - 0.6 * dawn);
    }
    float d = dot(at, at);
    c += vec3(0.75, 0.42, 0.34) * exp(-d * 2.6) * (0.06 + 0.13 * breath + 0.18 * dawn);
    gl_FragColor = vec4(c, 1.0);
}
)";
// A little noise, for a dark sky has fewer shades than steps.
const char* const screen_fragment = PRECISION R"(
varying vec2 part;
uniform sampler2D picture;
void main() {
    float noise = fract(52.9829 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584)))) - 0.5;
    gl_FragColor = vec4(texture2D(picture, part).rgb + noise / 160.0, 1.0);
}
)";

const char* const light_vertex = R"(
attribute vec4 point;   // in the spiral, and in 2027
attribute vec2 seed;
attribute vec2 live;    // by a formula
uniform vec4 fit;
uniform float time, gather, spread, formula, pixels, dim;
uniform vec4 number;    // where 2027 is, and how large
varying vec4 tint;
void main() {
    float turn = time * 0.025;
    vec2 p = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * point.xy * spread;
    float k = clamp(gather * 1.7 - seed.x * 0.7, 0.0, 1.0);
    k = k * k * (3.0 - 2.0 * k);
    float swirl = k * (1.0 - k) * 3.2;
    p = mix(p, point.zw * number.z + number.xy, k);
    p = mat2(cos(swirl), sin(swirl), -sin(swirl), cos(swirl)) * p;
    p += (1.0 - k) * 0.02 * vec2(sin(time * 0.31 + seed.x * 40.0), cos(time * 0.27 + seed.y * 40.0));
    p = mix(p, live, formula);
    float twinkle = 0.62 + 0.38 * sin(time * (0.5 + seed.y) + seed.x * 60.0);
    float near = max(k, formula);
    tint = vec4(mix(mix(vec3(0.55, 0.72, 1.0), vec3(1.0, 0.72, 0.62), seed.y), vec3(1.0, 0.84, 0.56), near), 1.0)
           * mix(0.25 + 0.55 * twinkle * seed.x, 0.65 + 0.25 * twinkle, near) * dim;
    gl_Position = vec4(p * fit.xy, 0.0, 1.0);
    gl_PointSize = max(2.0, pixels * mix(0.012 + 0.016 * seed.x * seed.x, 0.026, near));
}
)";
const char* const light_fragment = PRECISION R"(
varying vec4 tint;
void main() {
    float d = 1.0 - min(1.0, 2.0 * length(gl_PointCoord - 0.5));
    gl_FragColor = vec4(tint.rgb * (d * d * 0.8 + smoothstep(0.55, 0.85, d) * 0.6), 0.0);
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
    {"2011", "Curves on the GPU", {"Rami Santina describes how a graphics processor can", "draw NURBS shapes that are sharp at any size.", "JogAmp's Graph is built on it."}},
    {"10 May 2024", "gamp begins", {"Sven Göthel brings what JogAmp does to C++ and", "WebAssembly: one source, for the desktop", "and for the browser."}},
    {"24 March 2025", "The first curves in gamp", {"GraphShapes01 shows them: triangles, and", "a small shader that bends their edges.", ""}},
    {"20 December 2026", "Letters", {"Typecast2 reads fonts for gamp's outlines.", "The letters of this sentence came that way.", ""}},
    {"28 December 2026", "Another compiler", {"ftlc, the Faster Than Light Compiler, builds gamp,", "for PCs and for the Raspberry Pi.", ""}},
    {"29 December 2026", "Java, too", {"ftlc compiles OpenJDK 25, and is put inside it:", "as the JIT compiler for Java's methods.", ""}},
    {"30 December 2026", "JavaFX on gamp", {"Its windows, touch and text come from gamp now, on a", "desktop or on a bare Linux console.", ""}},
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

struct Verse { const char* line; const char* below; };
constexpr Verse verses[] = {
    {"Breathe in", "Breathe out"},
    {"Let the shoulders fall", "Let the light in"},
    {"This breath", "has never happened before"},
    {"Every curve you see", "is being drawn right now"},
    {"Nothing to finish", "Nothing to begin"},
    {"Only this", "and this"},
    {"", ""},
    {"Happy New Year", "Happy New Year"},
    {"May it be kind to you", "and you to it"},
    {"Thank you", "for being here"},
};
constexpr int verse_count = int(std::size(verses));

struct Options {
    std::string shot, flow;
    float time = 0, knob = -1;
    int page = -1;
    bool toggle = false;
};

//
// The tone: a fifth, and its octave, as loud as the breath is deep
//

struct Tone {
    std::atomic<float> loud{0};
    float now = 0;
    double at = 0;
    SDL_AudioDeviceID device = 0;
    bool on = false;

    static void fill(void* self, Uint8* to, int bytes) {
        Tone& t = *static_cast<Tone*>(self);
        float* s = static_cast<float*>(static_cast<void*>(to));
        for(int i = 0; i < bytes / int(sizeof(float)); ++i) {
            t.now += (t.loud - t.now) * 0.0002f;
            t.at += 1.0 / 44100;
            const double w = t.at * 2 * 3.141592653589793;
            s[i] = t.now * float(0.5 * std::sin(w * 110) + 0.3 * std::sin(w * 165.2) + 0.2 * std::sin(w * 220.4) * (1 + std::sin(w * 0.13)));
        }
    }
    void turn() {
        if( !device && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0 ) {
            SDL_AudioSpec want{};
            want.freq = 44100;
            want.format = AUDIO_F32SYS;
            want.channels = 1;
            want.samples = 1024;
            want.callback = fill;
            want.userdata = this;
            device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        }
        on = !on && device;
        if( device ) {
            SDL_PauseAudioDevice(device, 0);
        }
    }
    void close() {
        if( device ) {
            SDL_CloseAudioDevice(device);
        }
        device = 0;
    }
};

//
// All of it
//

class Greeting : public RenderListener {
    typedef jau::font::typecast2::Font<Contours> Font;

    Options m_options;
    Builder m_builder;
    std::unique_ptr<Font> m_font;
    Compiler m_compiler;
    Tone m_tone;

    Program m_curve, m_sky, m_screen, m_light, m_side;
    std::map<std::string, Mesh> m_texts;
    Mesh m_petal, m_petal_line, m_ring, m_disc, m_row, m_row_line, m_frame, m_letter, m_letter_edges, m_square;
    float m_letter_x = 0, m_letter_y = 0;  // on a curve of it
    GLuint m_lights = 0, m_live = 0, m_texture = 0, m_fbo = 0;
    int m_width = 1, m_height = 1, m_sky_width = 1, m_sky_height = 1;
    GLint m_screen_fbo = 0;
    float m_unit = 1;                      // pixels
    std::string m_renderer, m_driver;

    float m_time = 0, m_story = 0, m_tour = 0, m_hint = 12, m_page_time = 10, m_gather = 0, m_beside = 0;
    bool m_touring = false;
    int m_page = 0;
    float m_knob[pages] = {}, m_shown[pages] = {};
    bool m_toggle[pages] = {};

    struct Ripple { float x, y, age; };
    std::vector<Ripple> m_ripples;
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
        m_compiler.find(program);
        if( !m_options.flow.empty() ) {
            formulas.push_back({"Yours", "", nullptr});
            m_knob[compiler] = m_shown[compiler] = float(formulas.size() - 1);
        }
        return true;
    }

    void key(const WindowSRef& win, VKeyCode k, const jau::fraction_timespec& when) {
        m_hint = std::max(m_hint, 5.0f);
        switch( k ) {
            case VKeyCode::VK_H: tour(!m_touring); break;
            case VKeyCode::VK_M: m_tone.turn(); break;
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
                m_ripples.push_back({x, y, 0});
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

    bool init(const WindowSRef&, const jau::fraction_timespec&) override {
        const std::string version(reinterpret_cast<const char*>(glGetString(GL_VERSION)));  // NOLINT
        m_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));               // NOLINT
        if( const size_t end = m_renderer.find(" ("); end != std::string::npos ) {
            m_renderer.resize(end);
        }
        m_driver = SDL_GetCurrentVideoDriver();
        m_driver = m_driver == "x11" ? "X11" : m_driver == "wayland" ? "Wayland" : m_driver == "KMSDRM" ? "the bare Linux console, by KMS"
                 : "no display at all: " + m_driver;
        if( !m_curve.make(curve_vertex, curve_fragment) || !m_sky.make(quad_vertex, sky_fragment) || !m_screen.make(quad_vertex, screen_fragment) ||
            !m_light.make(light_vertex, light_fragment) || !m_side.make(quad_vertex, side_fragment) ) {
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
        scatter();
        glGenTextures(1, &m_texture);
        glGenFramebuffers(1, &m_fbo);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_screen_fbo);
        glDisable(GL_DEPTH_TEST);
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
            const float begin = std::max(0.0f, m_options.time - 12);
            m_time = m_story = begin;
            for(int i = 0; i < 12 * 60 && m_time < m_options.time; ++i) {
                update(1.0f / 60);
                if( m_compiler.busy() ) {
                    SDL_Delay(5);
                }
            }
        }
        return true;
    }

    void dispose(const WindowSRef&, const jau::fraction_timespec&) override { m_tone.close(); }

    void reshape(const WindowSRef&, const jau::math::Recti& view, const jau::fraction_timespec&) override {
        m_width = std::max(1, view.width());
        m_height = std::max(1, view.height());
        m_unit = std::min(float(m_width) / 3.2f, float(m_height) / 2);
        // The sky has no edges, so a sixteenth of the pixels are enough.
        m_sky_width = std::max(1, m_width / 4);
        m_sky_height = std::max(1, m_height / 4);
        glBindTexture(GL_TEXTURE_2D, m_texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, m_sky_width, m_sky_height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        for(const GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) {
            glTexParameteri(GL_TEXTURE_2D, f, GL_LINEAR);
        }
        for(const GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) {
            glTexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_screen_fbo));
    }

    void display(const WindowSRef& win, const jau::fraction_timespec& when) override {
        const float now = float(when.to_double());
        if( m_options.shot.empty() ) {
            // Whatever the pause was, nothing jumps.
            update(std::clamp(now - m_now, 0.0f, 0.1f));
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

    /** Where the lights are at rest, and where in 2027. */
    void scatter() {
        std::vector<Point> number;
        const float width = outline("2027", 0.03f, number), size = 2.3f / width;
        std::vector<float> areas;
        float sum = 0;
        for(size_t i = 0; i + 2 < number.size(); i += 3) {
            const Point* const t = &number[i];
            sum += std::abs((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y));
            areas.push_back(sum);
        }
        std::minstd_rand random(2027);
        const auto any = [&random] { return float(random() - 1) / float(std::minstd_rand::max()); };
        struct Place { float x, y; };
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
                const Place p{(at(&Point::x) - width / 2) * size, (at(&Point::y) - 0.36f) * size + 0.08f};
                float near = 1e9f;
                for(const Place& g : goals) { near = std::min(near, (g.x - p.x) * (g.x - p.x) + (g.y - p.y) * (g.y - p.y)); }
                if( near > far ) {
                    far = near, best = p;
                }
            }
            goals.push_back(best);
        }
        std::vector<Place> rest;
        for(int i = 0; i < lights; ++i) {
            const float r = 2.1f * std::sqrt((float(i) + 0.5f) / lights), a = float(i) * golden_angle;
            rest.push_back({r * std::cos(a), r * std::sin(a)});
        }
        // By their direction, so that they need not cross each other.
        const auto turned = [](const Place& a, const Place& b) { return std::atan2(a.y, a.x) < std::atan2(b.y, b.x); };
        std::sort(goals.begin(), goals.end(), turned);
        std::sort(rest.begin(), rest.end(), turned);
        std::vector<float> data;
        for(size_t i = 0; i < lights; ++i) {
            data.insert(data.end(), {rest[i].x, rest[i].y, goals[i].x, goals[i].y, any(), any()});
        }
        glGenBuffers(1, &m_lights);
        glBindBuffer(GL_ARRAY_BUFFER, m_lights);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &m_live);
    }

    //
    // Time
    //

    static float breath(float t) { return 0.5f - 0.5f * std::cos(2 * pi * t / breath_seconds); }

    void update(float dt) {
        m_time += dt;
        m_page_time += dt;
        m_hint = std::max(0.0f, m_hint - dt);
        m_tour += std::clamp(( m_touring ? 1.0f : 0.0f ) - m_tour, -dt / 1.5f, dt / 1.5f);
        if( !m_touring ) {
            m_story += dt;
        }
        for(int i = 0; i < pages; ++i) {
            m_shown[i] += (m_knob[i] - m_shown[i]) * (1 - std::exp(-dt * 6));
        }
        for(Ripple& r : m_ripples) { r.age += dt; }
        std::erase_if(m_ripples, [](const Ripple& r) { return r.age > 4; });
        // The lights come together in the seventh breath, and part in the tenth.
        const float b = std::fmod(m_story / breath_seconds, float(verse_count));
        const float goal = smooth(6, 6.95f, b) * (1 - smooth(9.0f, 9.9f, b));
        const float shown = m_tour > 0.5f ? together == m_page ? m_shown[together] / page_texts[together].last : 0 : goal;
        m_gather += std::clamp(shown - m_gather, -dt / 2, dt / 2);
        m_beside += std::clamp(( m_tour > 0 ? 1.0f : 0.0f ) - m_beside, -dt / 2, dt / 2);
        if( !m_handled ) {
            m_handles[1][0] = 0.62f + 0.35f * std::sin(m_time * 0.4f);
            m_handles[1][1] = 0.35f + 0.27f * std::cos(m_time * 0.53f);
        }
        m_tone.loud = m_tone.on ? 0.02f + 0.07f * breath(m_time) : 0;
        if( m_touring && compiler == m_page ) {
            flow(dt);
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
            draw(m, x - align * m.width * size, y, size, 0, c, alpha);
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

    void draw() {
        const float in = breath(m_time), dawn = 0.85f * m_gather * (1 - 0.6f * m_tour);
        glEnableVertexAttribArray(0);
        glDisable(GL_BLEND);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, m_sky_width, m_sky_height);
        use(m_sky);
        m_sky.set("time", m_time);
        m_sky.set("breath", in);
        m_sky.set("dawn", dawn);
        square();
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_screen_fbo));
        glViewport(0, 0, m_width, m_height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        use(m_screen);
        glBindTexture(GL_TEXTURE_2D, m_texture);
        square();

        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const bool formula = compiler == m_page && m_flow && m_tour > 0;
        draw_lights(in, formula ? smooth(0.3f, 1.8f, m_page_time) * smooth(0.4f, 1, m_tour) : 0);

        use(m_curve);
        lotus(0, 0.10f, 1, in, (1 - 0.78f * m_gather) * (1 - m_tour), 0, false);
        const float calm = 1 - m_tour;
        for(const Ripple& r : m_ripples) {
            for(int i = 0; i < 3; ++i) {
                const float age = r.age - 0.35f * float(i);
                if( age > 0 ) {
                    draw(m_ring, r.x, r.y, 0.05f + age * 0.28f, 0, teal, 0.6f * calm * std::max(0.0f, 1 - age / 3), 1);
                }
            }
        }
        if( calm > 0 ) {
            greeting(calm);
        }
        if( m_tour > 0 ) {
            const float a = smooth(0.2f, 1, m_tour);
            page(m_page, a * smooth(0, 0.7f, m_page_time), in);
            frame(a);
        }
        const float hint = smooth(0, 2, m_hint) * calm * smooth(1, 4, m_time);
        write("H   the story behind it        M   sound        F   whole display", 0, -0.93f, 0.046f, 0.5f, white, 0.8f * hint);
    }

    void draw_lights(float in, float formula) {
        use(m_light);
        m_light.set("time", m_time);
        m_light.set("gather", m_gather);
        // On its page there is text beside it.
        m_light.set("number", 0.55f * m_beside, -0.02f * m_beside, 1 - 0.36f * m_beside, 0);
        m_light.set("spread", mix(0.92f, 1.0f, in));
        m_light.set("formula", formula);
        m_light.set("pixels", m_unit);
        const bool ours = formula > 0 || ( together == m_page && m_touring );
        m_light.set("dim", ours ? 1 : mix(1, 0.45f, m_tour));
        glBindBuffer(GL_ARRAY_BUFFER, m_live);
        static std::vector<float> placed(size_t(lights) * 2);
        if( formula > 0 ) {
            for(size_t i = 0; i < lights; ++i) {
                placed[2 * i] = 0.70f + 0.70f * m_xy[2 * i];
                placed[2 * i + 1] = -0.02f + 0.70f * m_xy[2 * i + 1];
            }
        }
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(placed.size() * sizeof(float)), placed.data(), GL_STREAM_DRAW);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, m_lights);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<const void*>(4 * sizeof(float)));  // NOLINT
        glDrawArrays(GL_POINTS, 0, lights);
        glDisableVertexAttribArray(1);
        glDisableVertexAttribArray(2);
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

    void greeting(float alpha) {
        const float b = m_story / breath_seconds;
        const int verse = int(b) % verse_count;
        const float t = b - std::floor(b);
        const float first = smooth(0.02f, 0.16f, t) * (1 - smooth(0.42f, 0.50f, t)), second = smooth(0.52f, 0.64f, t) * (1 - smooth(0.90f, 0.99f, t));
        const Verse& v = verses[verse];
        if( 7 == verse ) {
            write(v.line, 0, -0.76f, 0.155f, 0.5f, white, alpha * smooth(0.02f, 0.25f, t) * (1 - smooth(0.88f, 0.99f, t)));
        } else {
            write(v.line, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * first);
            write(v.below, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * second);
        }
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

    void clip(bool on) {
        if( on ) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(int(float(m_width) / 2 - 0.19f * m_unit), int(float(m_height) / 2 - 0.74f * m_unit), int(1.68f * m_unit), int(1.48f * m_unit));
        } else {
            glDisable(GL_SCISSOR_TEST);
            draw(m_frame, -0.2f, -0.75f, 1, 0, white, 0.25f);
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
                clip(false);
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
        clip(false);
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
        if( a == "-toggle" ) {
            options.toggle = true;
            continue;
        }
        if( a == "-width" ) { width = atoi(v), sized = true; }
        else if( a == "-height" ) { height = atoi(v), sized = true; }
        else if( a == "-fps" ) { gamp::set_gpu_forced_fps(atoi(v)); }
        else if( a == "-shot" ) { options.shot = v; }
        else if( a == "-flow" ) { options.flow = v; }
        else if( a == "-time" ) { options.time = float(atof(v)); }
        else if( a == "-page" ) { options.page = atoi(v) - 1; }
        else if( a == "-knob" ) { options.knob = float(atof(v)); }
        else {
            printf("%s [-width W] [-height H] [-fps N] [-flow FILE] [-shot FILE [-time S] [-page N] [-knob V] [-toggle]]\n", argv[0]);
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
