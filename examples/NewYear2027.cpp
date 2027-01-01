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

// A new year's greeting to breathe with: a lotus on a pond at night, and 2027 fireflies. Its breath begins at seven a minute and
// slows down to four. Now and then something wakes one up, and then lets go for longer: that is how bodies calm down.
//
// Each time the story begins again there is more life in it: mist, more flowers and dragonflies, then reeds, clouds and rain,
// and then the sun's rays.
//
// It begins with what gamp is: four letters. Any key goes on from there, and I shows them again.
//
// H starts a tour of what it is made of: left and right turn its pages, up and down (or the wheel, or a finger) change
// what a page shows, space shows it in another way, and Escape goes back to breathing. D lets a drop fall: where its wave
// is, one sees what all this really is. W, or a click on its address, opens gamp's web page. M is for the music, F for the whole display, and Escape ends it.
//
// One page has ftlc compile a formula to machine code while the picture moves. It is found by the environment variable
// FTLC, in gamp's directory or on the PATH; without it the page uses what was compiled with this program.
//   -flow FILE   a formula of yours, compiled again whenever the file is saved, like: x = r * cos(a); y = r * sin(a);
// G rolls the names of all who are to be thanked, with the licenses of what they made.
//
// T flies through a tunnel of letters, from the infinitely small to a single edge.
//
//   -nointro     begins at the pond, -quiet is without music
//   -detail N    1 to 6: how fine all is, and how much there is. Without it that follows from how fast the pictures come,
//                and from the free memory of the computer and its graphics.
//   -shot FILE [-time SECONDS | -intro SECONDS | -tunnel SECONDS] [-page N] [-knob V] [-toggle]   writes a picture (PPM), and ends

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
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
#if defined(__EMSCRIPTEN__)
    #include <emscripten.h>
#endif

#include "logos.hpp"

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

/** A closed line that is round everywhere, but for its corners */
struct Soft { float x, y; bool corner; };
Contour soft(const std::vector<Soft>& points, float dx = 0, float dy = 0) {
    Contour c;
    float area = 0;
    for(size_t i = 0; i < points.size(); ++i) {
        const Soft &a = points[i], &b = points[(i + 1) % points.size()];
        c.push_back({a.x + dx, a.y + dy, a.corner});
        if( !a.corner && !b.corner ) {
            c.push_back({(a.x + b.x) / 2 + dx, (a.y + b.y) / 2 + dy, true});
        }
        area += a.x * b.y - b.x * a.y;
    }
    if( area < 0 ) {
        std::reverse(c.begin(), c.end());
    }
    std::rotate(c.begin(), std::find_if(c.begin(), c.end(), [](const Corner& q) { return q.on; }), c.end());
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

/** With lines for its curves: those of logos may bend into each other. */
Contour straight(const Contour& c, int parts) {
    Contour to{c[0]};
    for(size_t k = 1; k < c.size(); ++k) {
        if( c[k].on ) {
            to.push_back(c[k]);
            continue;
        }
        const Corner a = to.back(), m = c[k], b = c[( k + 1 ) % c.size()];
        for(int i = 1; i < parts + ( k + 1 < c.size() ? 1 : 0 ); ++i) {
            const float t = float(i) / float(parts);
            to.push_back({mix(mix(a.x, m.x, t), mix(m.x, b.x, t), t), mix(mix(a.y, m.y, t), mix(m.y, b.y, t), t), true});
        }
        ++k;
    }
    // Nothing twice
    to.erase(std::unique(to.begin(), to.end(), [](const Corner& p, const Corner& q) { return std::abs(p.x - q.x) + std::abs(p.y - q.y) < 0.0015f; }), to.end());
    return to;
}

/** The triangles of a logo, see logos.hpp. That many are 1, x and y are its middle, and y goes up. */
std::vector<Point> logo(const char* s, float one, float middle_x, float middle_y) {
    std::vector<Point> points;
    std::vector<Contour> all;
    // Each outline with its holes is a shape of its own.
    const auto shape = [&] {
        for(Contour& c : all) { c = straight(c, 5); }
        if( !all.empty() ) {
            triangles(all, 0, points);
        }
        all.clear();
    };
    const auto point = [&] {
        char* end = nullptr;
        const float x = std::strtof(s, &end), y = std::strtof(end, &end);
        s = end;
        return Corner{(x - middle_x) / one, (middle_y - y) / one, true};
    };
    while( *s ) {
        switch( *s++ ) {
            case 'M':
                shape();
                [[fallthrough]];
            case 'H': all.push_back({point()}); break;
            case 'L': all.back().push_back(point()); break;
            case 'Q': {
                Corner c = point();
                c.on = false;
                all.back().push_back(c);
                all.back().push_back(point());
                break;
            }
            case 'Z': {
                // Its beginning is not to be there twice.
                Contour& c = all.back();
                if( c.size() > 2 && c.back().on && std::abs(c.back().x - c[0].x) + std::abs(c.back().y - c[0].y) < 0.002f ) { c.pop_back(); }
                break;
            }
            default: break;
        }
    }
    shape();
    return points;
}

struct LogoPart { const char* from; float one, x, y; };
const LogoPart logo_parts[] = {
    {logos::jogamp_dark, 1000, 3915, 793}, {logos::jogamp_light, 1000, 3915, 793},
    {logos::jausoft_bar, 9440, 4720, 4720}, {logos::jausoft_letters, 9440, 4720, 4720}, {logos::jausoft_hand, 9440, 4720, 4720},
};

/**
 * The triangles of all logos. To find them takes a modest computer half a minute, so they are kept in a file: for each logo
 * what it was made of, how many corners there are, and their x and y. All its lines are straight. -logos FILE writes it.
 */
class Logos {
    std::vector<std::vector<Point>> m_parts;

    static uint32_t mark(const LogoPart& part) {
        uint32_t h = 2166136261U;
        for(const char* c = part.from; *c; ++c) { h = ( h ^ static_cast<unsigned char>(*c) ) * 16777619U; }
        return h ^ uint32_t(part.one + part.x + part.y);
    }
    bool read(const std::string& file) {
        std::ifstream in(file, std::ios::binary);
        for(const LogoPart& part : logo_parts) {
            uint32_t head[2] = {0, 0};
            if( !in.read(reinterpret_cast<char*>(head), sizeof(head)) || head[0] != mark(part) || head[1] > 1000000 ) {  // NOLINT
                return false;
            }
            std::vector<float> xy(size_t(head[1]) * 2);
            if( !in.read(reinterpret_cast<char*>(xy.data()), std::streamsize(xy.size() * sizeof(float))) ) {  // NOLINT
                return false;
            }
            std::vector<Point>& points = m_parts.emplace_back();
            for(size_t i = 0; i < xy.size(); i += 2) { points.push_back({xy[i], xy[i + 1], 0, 0}); }
        }
        return true;
    }

  public:
    explicit Logos(const std::string& file) {
        if( file.empty() || !read(file) ) {
            m_parts.clear();
            for(const LogoPart& part : logo_parts) { m_parts.push_back(logo(part.from, part.one, part.x, part.y)); }
        }
    }
    const std::vector<Point>& operator[](size_t i) const { return m_parts[i]; }
    bool write(const std::string& file) const {
        std::ofstream out(file, std::ios::binary);
        for(size_t i = 0; i < m_parts.size(); ++i) {
            const uint32_t head[2] = {mark(logo_parts[i]), uint32_t(m_parts[i].size())};
            out.write(reinterpret_cast<const char*>(head), sizeof(head));  // NOLINT
            for(const Point& q : m_parts[i]) {
                if( q.u != 0 || q.v != 0 ) {
                    fprintf(stderr, "a logo with curves\n");
                    return false;
                }
                const float xy[2] = {q.x, q.y};
                out.write(reinterpret_cast<const char*>(xy), sizeof(xy));  // NOLINT
            }
        }
        return bool(out.flush());
    }
};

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
#if defined(__EMSCRIPTEN__)
        (void)program;  // a page starts no programs
        return;
#endif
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
            m_error = what == std::string::npos ? "FTLC cannot compile this" : m_error.substr(what);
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
uniform vec4 axes;    // where its x and its y go
uniform vec2 place;
uniform vec4 fit;     // from units to the window
varying vec2 curve;
varying float height;
void main() {
    curve = point.zw;
    height = point.y;
    vec2 p = point.x * axes.xy + point.y * axes.zw + place;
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

#define DERIVATIVES "#extension GL_OES_standard_derivatives : enable\n"
#define NOISE R"(
float lot(vec2 p) { p = fract(p * vec2(0.1031, 0.1130)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float cloudy(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(lot(i), lot(i + vec2(1.0, 0.0)), f.x), mix(lot(i + vec2(0.0, 1.0)), lot(i + vec2(1.0, 1.0)), f.x), f.y);
}
)"
// The same triangles in space, and what a shader makes of the inside of their curves
const char* const solid_letter_vertex = R"(
attribute vec4 point;
uniform mat3 turn;
uniform vec4 fit, place;   // where, its size, and how far behind its front
varying vec2 curve, on;
varying vec3 there;
void main() {
    curve = point.zw;
    on = point.xy;
    there = turn * vec3(point.xy, -place.w) * place.z;
    // Seen from three units away
    float w = 1.0 - there.z / 3.0;
    gl_Position = vec4((place.xy * w + there.xy) * fit.xy, 0.0, w);
}
)";
const char* const solid_letter_fragment = DERIVATIVES PRECISION NOISE R"(
varying vec2 curve, on;
varying vec3 there;
uniform mat3 turn;
uniform float kind, time, side, alpha;
vec3 around(vec3 d) {      // what is about it, for all that shines
    float up = d.y * 0.5 + 0.5;
    vec3 c = mix(vec3(0.10, 0.06, 0.14), vec3(0.32, 0.46, 0.80), smoothstep(0.35, 1.0, up));
    c += vec3(1.0, 0.85, 0.65) * (smoothstep(0.10, 0.0, abs(d.y - 0.12)) * 0.9 + 1.6 * pow(max(dot(d, normalize(vec3(0.5, 0.6, 0.65))), 0.0), 40.0));
    return c + vec3(0.25, 0.70, 0.60) * smoothstep(0.25, 0.0, abs(d.x + 0.45 + 0.2 * sin(d.y * 6.0 + time * 0.4)));
}
float rough(vec2 p) { return 0.55 * cloudy(p) + 0.28 * cloudy(p * 2.1 + 9.0) + 0.17 * cloudy(p * 4.3 + 31.0); }
void main() {
    float a = 1.0;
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
    }
    if( a <= 0.003 ) { discard; }
    vec3 eye = normalize(vec3(0.0, 0.0, 3.0) - there), n = turn * vec3(0.0, 0.0, 1.0), c;
    vec2 p = on + 20.0;
    if( kind < 0.5 ) {             // gold, a little hammered
        vec2 h = vec2(rough(p * 9.0) - rough(p * 9.0 + vec2(0.07, 0.0)), rough(p * 9.0) - rough(p * 9.0 + vec2(0.0, 0.07)));
        vec3 m = normalize(turn * vec3(h * 2.6, 1.0));
        vec3 d = around(reflect(-eye, m));
        c = (d * 0.9 + 0.30 + 0.55 * pow(max(dot(m, normalize(vec3(0.35, 0.5, 0.8))), 0.0), 6.0)) * vec3(1.45, 0.96, 0.36);
    } else if( kind < 1.5 ) {      // fire
        float t = rough(vec2(p.x * 5.0, p.y * 3.2 - time * 1.5)) + 0.55 - 0.85 * on.y;
        t *= 0.75 + 0.5 * rough(vec2(p.x * 11.0, p.y * 7.0 - time * 3.1));
        c = vec3(1.7, 0.62, 0.14) * smoothstep(0.18, 0.75, t) + vec3(0.6, 0.75, 0.45) * smoothstep(0.62, 1.05, t) + vec3(0.13, 0.01, 0.03);
    } else if( kind < 2.5 ) {      // water, and the light at its ground
        vec2 q = p * 7.0;
        for( int i = 0; i < 3; ++i ) { q += 0.55 * vec2(sin(q.y * 1.3 + time * 0.9 + float(i)), cos(q.x * 1.2 - time * 0.8)); }
        float net = pow(1.0 - abs(sin(q.x) * cos(q.y)), 5.0);
        vec3 m = normalize(turn * vec3(cos(q.x) * 0.22, sin(q.y) * 0.22, 1.0));
        c = vec3(0.01, 0.20, 0.32) + vec3(0.30, 0.85, 0.85) * net * 0.75 + around(reflect(-eye, m)) * 0.45;
    } else if( kind < 3.5 ) {      // a window: what is behind it stays behind while it turns
        vec3 in_ = eye * turn;     // as the letter sees one
        c = vec3(0.015, 0.01, 0.05);
        for( int i = 0; i < 4; ++i ) {
            float deep = 0.25 + 0.55 * float(i);
            vec2 s = (on - in_.xy / in_.z * deep) * (9.0 + 4.0 * float(i)) + 60.0, cell = floor(s), o = fract(s) - 0.5;
            float l = lot(cell + float(i) * 7.0);
            o -= (vec2(l, lot(cell + 5.0)) - 0.5) * 0.7;
            c += mix(vec3(0.7, 0.8, 1.0), vec3(1.0, 0.8, 0.6), l) * step(0.62, l) * exp(-dot(o, o) * 170.0) * (0.7 + 0.5 * sin(time * 2.0 + l * 40.0)) * 1.6;
        }
        vec2 g = (on - in_.xy / in_.z * 1.3) * 1.7 + 30.0;
        float dust = rough(g * 1.6 + time * 0.02);
        c += mix(vec3(0.45, 0.10, 0.50), vec3(0.08, 0.35, 0.60), rough(g * 0.9 + 12.0)) * smoothstep(0.42, 0.85, dust) * 1.4;
    } else if( kind < 4.5 ) {      // a hologram
        vec2 g = abs(fract(on * 14.0) - 0.5);
        float net = smoothstep(0.44, 0.49, max(g.x, g.y)), scan = 0.65 + 0.35 * sin(on.y * 190.0 - time * 9.0), edge = pow(1.0 - abs(dot(n, eye)), 2.0);
        c = (vec3(0.05, 0.42, 0.50) + vec3(0.30, 1.0, 0.95) * net + vec3(0.7, 0.3, 0.9) * edge) * scan + vec3(0.5, 1.0, 1.0) * exp(-pow((fract(time * 0.23) * 1.5 - 0.6 - on.y) * 9.0, 2.0)) * 0.7;
    } else {                       // marble
        float v = sin((on.x * 0.8 + on.y) * 9.0 + 7.0 * rough(p * 3.1));
        c = mix(vec3(0.90, 0.89, 0.86), vec3(0.20, 0.24, 0.32), pow(0.5 + 0.5 * v, 9.0) * 0.85) * (0.55 + 0.6 * max(dot(n, normalize(vec3(0.4, 0.7, 0.75))), 0.0));
        c += around(reflect(-eye, n)) * 0.16;
    }
    // Its side is darker, but for what glows.
    c *= mix(1.0, kind > 0.5 && kind < 1.5 ? 0.75 : 0.42, side);
    a *= alpha;
    gl_FragColor = vec4(c, 1.0) * a;
}
)";

const char* const quad_vertex = R"(
attribute vec4 point;
uniform vec4 fit;
varying vec2 at;       // units
varying vec2 part;     // 0 to 1
void main() { at = point.xy * fit.zw; part = point.xy * 0.5 + 0.5; gl_Position = vec4(point.xy, 0.0, 1.0); }
)";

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
#define SKY NOISE R"(
uniform float clouds;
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
    if( clouds > 0.0 ) {
        vec2 q = vec2(a * 1.7 + time * 0.012 + 40.0, e * 8.0 + 60.0);
        float n = 0.52 * cloudy(q) + 0.30 * cloudy(q * vec2(2.3, 2.6) + 7.0) + 0.18 * cloudy(q * vec2(5.1, 6.0) - time * 0.02 + 90.0);
        float k = smoothstep(0.46, 0.80, n) * smoothstep(0.03, 0.12, e) * clouds;
        float lit = pow(max(m, 0.0), 14.0);
        vec3 body = mix(vec3(0.030, 0.038, 0.070) + vec3(0.26, 0.29, 0.36) * lit, mix(vec3(1.0, 0.56, 0.36), vec3(0.46, 0.30, 0.42), smoothstep(0.05, 0.45, e)), dawn);
        // Their edges let light through.
        body += mix(vec3(0.05, 0.06, 0.09) + vec3(0.30, 0.32, 0.38) * lit, vec3(0.55, 0.30, 0.14), dawn) * k * (1.0 - k) * 2.0;
        c = mix(c, body, k * 0.82);
    }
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
uniform float mist, rain;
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
        vec3 air = mix(vec3(0.075, 0.105, 0.180), vec3(0.86, 0.52, 0.42), dawn);
        c = mix(c, air, mist * exp(-d.y * 13.0) * (0.35 + 0.55 * cloudy(vec2(a * 3.0 + time * 0.03 + 30.0, d.y * 14.0 + 10.0))) * (1.0 - u));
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
    if( rain > 0.0 ) {
        // Each drop has a square to itself, and there are three nets of them.
        for( int i = 0; i < 3; ++i ) {
            vec2 g = p * (2.1 + 0.6 * float(i)) + float(i) * 17.3 + 100.0, cell = floor(g);
            float when = time * 0.62 + lot(cell + 3.0), age = fract(when);
            vec2 o = fract(g) - 0.5 - 0.5 * (vec2(lot(cell + floor(when) * 0.7), lot(cell + 9.0 + floor(when) * 0.9)) - 0.5);
            float q = length(o) + 0.001, edge = (q - age * 0.42) * 26.0;
            s += o / q * cos(edge * 1.6) * exp(-edge * edge) * (1.0 - age) * 0.26 * rain * calm;
        }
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
    vec3 air = mix(vec3(0.075, 0.105, 0.180), vec3(0.86, 0.52, 0.42), dawn);
    float drift = 0.6 * cloudy(p * vec2(0.33, 0.8) + vec2(time * 0.10 + 50.0, 50.0)) + 0.4 * cloudy(p * vec2(0.9, 2.1) + vec2(time * 0.17 + 90.0, 20.0));
    c = mix(c, air, mist * (1.0 - exp(-far * 0.085)) * smoothstep(0.18, 0.85, drift) * 0.85);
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
uniform vec3 source;       // of light: where in the picture, and how strong its rays are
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
    if( source.z > 0.0 ) {
        vec2 by = (source.xy - part) * 0.075, at_ = part + by * noise * 1.5;
        vec3 sum = vec3(0.0);
        float much = 0.13;
        for( int i = 0; i < 12; ++i ) {
            at_ += by;
            vec3 l = texture2D(picture, clamp(at_, 0.0, 1.0)).rgb;
            sum += l * smoothstep(0.42, 0.95, max(l.r, l.g)) * much;
            much *= 0.93;
        }
        c += sum * source.z * (1.0 - 0.6 * c);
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
uniform float breath, dawn, alpha, shining, mist, dew;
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
    float least = 0.88 - 0.20 * dew, size = lot > least ? 0.10 + 0.45 * (lot - least) : 0.0, drop = 0.0;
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
    c = mix(c, mix(vec3(0.075, 0.105, 0.180), vec3(0.86, 0.52, 0.42), dawn), mist * (1.0 - exp(-max(length(eye - here) - 3.0, 0.0) * 0.13)) * 0.75);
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
uniform float breath, dawn, grown, lamp_lit;
void main() {
    vec3 p = point.xyz * vec3(1.0, grown, 1.0);
    p.x += point.w * 0.010 * sin(time * 1.1 + p.z * 40.0);
    p.z += point.w * 0.010 * cos(time * 0.9 + p.x * 40.0);
    color = mix(vec3(0.30, 0.42, 0.10), vec3(1.00, 0.74, 0.20), seed.y) * seed.x * mix(vec3(0.26, 0.34, 0.42) + vec3(0.30, 0.10, 0.0) * dawn, vec3(0.45 + 0.75 * breath + 0.4 * dawn), lamp_lit);
    gl_Position = view * vec4(p.x * place.z + place.x, p.y * place.z * mirror, p.z * place.z + place.y, 1.0);
}
)";
const char* const solid_fragment = PRECISION R"(
varying vec3 color;
uniform float alpha;
void main() { gl_FragColor = vec4(1.0 - exp(-color * 1.4), 1.0) * alpha; }
)";

// Fireworks: a rocket that rises, and then its sparks. Each spark is there some times, a little later, and that is its trail.
const char* const fire_vertex = R"(
attribute vec4 point;       // three by chance, and how much later
uniform mat4 view;
uniform vec3 place, tint, tint2;
uniform float mirror, pixels, alpha, age, kind, power;
varying vec4 color;
void main() {
    float t = age - point.w * 0.24, late = 1.0 - point.w, seen;
    vec3 p = place;
    float size = 0.055;
    if( t < 1.2 ) {
        float up = clamp(t / 1.2, 0.0, 1.0);
        p.y *= 1.0 - (1.0 - up) * (1.0 - up);
        p.x += 0.10 * sin(t * 9.0) * (1.0 - up) + 0.05 * (point.x - 0.5) * point.w;
        seen = step(point.x, 0.05) * step(0.0, t) * late * 0.8;
        color = vec4(1.0, 0.80, 0.50, 0.0);
    } else {
        float q = t - 1.2, z = point.x * 2.0 - 1.0, a = point.y * 6.2832, life = kind > 2.5 ? 4.2 : 2.7, k = clamp(q / life, 0.0, 1.0);
        vec3 way = vec3(sqrt(1.0 - z * z) * vec2(cos(a), sin(a)), z) * (0.80 + 0.25 * point.z);
        if( kind > 0.5 && kind < 1.5 ) {
            way = vec3(cos(a), 0.35 * sin(a) + 0.25 * cos(a), sin(a)) * (point.x < 0.3 ? 0.45 : 1.0);     // rings
        } else if( kind > 1.5 && kind < 2.5 ) {
            float s = sin(a);                                                                               // a heart
            way = vec3(16.0 * s * s * s, 13.0 * cos(a) - 5.0 * cos(2.0 * a) - 2.0 * cos(3.0 * a) - cos(4.0 * a), 0.0) / 17.0 * (0.92 + 0.08 * point.z);
        }
        // The air slows them, and then they fall.
        p += way * power * (1.0 - exp(-q * 1.9)) - vec3(0.0, (kind > 2.5 ? 0.30 : 0.20) * q * q, 0.0);
        seen = (0.12 + 1.15 * smoothstep(0.05, 0.55, q)) * (1.0 - k) * (1.0 - k * 0.6) * late * late * (0.75 + 0.25 * sin(q * 38.0 + point.z * 60.0) * smoothstep(0.45, 0.8, k));
        color = vec4(mix(vec3(1.0, 0.97, 0.90), mix(tint, tint2, step(0.5, point.z) * smoothstep(0.2, 0.7, k)) * 1.1 - 0.06, smoothstep(0.0, 0.10, k)), 0.0);
        size = 0.135 + 0.20 * exp(-q * 6.0);
        if( point.w == 0.0 && point.y < 0.012 ) {
            // A flash that lights the sky about it
            p = place, seen = 0.55 * exp(-q * 3.2), size = 3.4 + 1.6 * q;
            color = vec4(mix(vec3(1.0, 0.95, 0.85), tint, 0.65) * 0.42, 0.0);
        }
    }
    color *= seen * alpha;
    gl_Position = seen > 0.004 ? view * vec4(p.x, p.y * mirror, p.z, 1.0) : vec4(0.0, 0.0, 9.0, 1.0);
    gl_PointSize = clamp(pixels * size * (0.45 + 0.55 * late) / max(gl_Position.w * 0.40, 0.3), 2.0, size > 1.0 ? 420.0 : 48.0);
}
)";
const char* const fire_fragment = PRECISION R"(
varying vec4 color;
void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float d = max(0.0, 1.0 - dot(p, p));
    gl_FragColor = color * (d * d * d * 1.7);
}
)";

// A memory: a picture in a bubble
const char* const bubble_vertex = R"(
attribute vec4 point;
uniform vec4 fit, where;    // its middle, and half its width and height
varying vec2 on;
void main() {
    on = point.xy;
    gl_Position = vec4((where.xy + point.xy * where.zw) * fit.xy, 0.0, 1.0);
}
)";
const char* const bubble_fragment = PRECISION R"(
varying vec2 on;
uniform sampler2D picture;
uniform float time, alpha, soft, over;
void main() {
    float turn = atan(on.y, on.x), r = length(on) * (1.0 + 0.010 * sin(turn * 3.0 + time * 1.3) + 0.008 * sin(turn * 2.0 - time * 0.9));
    vec2 p = 0.5 + 0.5 * on * (0.92 + 0.08 * r * r);
    vec3 c = texture2D(picture, vec2(p.x, 1.0 - p.y)).rgb * vec3(0.84, 0.88, 0.95);
    float rim = smoothstep(0.70, 1.0, r);
    c = mix(c, 0.45 + 0.45 * cos(6.2832 * (vec3(0.0, 0.33, 0.67) + r * 1.3 + turn * 0.16 + time * 0.05)), rim * (0.55 + 0.25 * over));
    vec2 light = (on - vec2(-0.46, 0.56)) * vec2(1.0, 1.9);
    c += 0.55 * exp(-dot(light, light) * 22.0) + 0.10 * over;
    gl_FragColor = vec4(c, 1.0) * alpha * (1.0 - smoothstep(1.0 - soft, 1.0, r)) * (0.97 - 0.12 * rim);
}
)";
/** QOI, https://qoiformat.org/: a format of pictures that is small and simple. Four bytes for each pixel */
std::vector<unsigned char> read_qoi(const std::string& file, int& width, int& height) {
    std::ifstream in(file, std::ios::binary);
    const std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    width = height = 0;
    if( d.size() < 22 || std::memcmp(d.data(), "qoif", 4) != 0 ) {
        return {};
    }
    const auto number = [&d](size_t i) { return int(unsigned(d[i]) << 24 | unsigned(d[i + 1]) << 16 | unsigned(d[i + 2]) << 8 | unsigned(d[i + 3])); };
    const int w = number(4), h = number(8);
    if( w < 1 || h < 1 || w > 4096 || h > 4096 ) {
        return {};
    }
    std::vector<unsigned char> to;
    to.reserve(size_t(w) * size_t(h) * 4);
    unsigned char seen[64][4] = {}, c[4] = {0, 0, 0, 255};
    const size_t end = d.size() - 8, all = size_t(w) * size_t(h) * 4;
    for(size_t i = 14; to.size() < all && i < end; ) {
        const int b = d[i++];
        int run = 1;
        if( 0xfe == b || 0xff == b ) {
            for(int k = 0; k < ( 0xfe == b ? 3 : 4 ) && i < d.size(); ++k) { c[k] = d[i++]; }
        } else if( b < 0x40 ) {
            std::memcpy(c, seen[b], 4);
        } else if( b < 0x80 ) {
            c[0] = static_cast<unsigned char>(c[0] + ( b >> 4 & 3 ) - 2), c[1] = static_cast<unsigned char>(c[1] + ( b >> 2 & 3 ) - 2), c[2] = static_cast<unsigned char>(c[2] + ( b & 3 ) - 2);
        } else if( b < 0xc0 ) {
            const int g = ( b & 63 ) - 32, more = d[i++];
            c[0] = static_cast<unsigned char>(c[0] + g - 8 + ( more >> 4 )), c[1] = static_cast<unsigned char>(c[1] + g), c[2] = static_cast<unsigned char>(c[2] + g - 8 + ( more & 15 ));
        } else {
            run = ( b & 63 ) + 1;
        }
        std::memcpy(seen[(c[0] * 3 + c[1] * 5 + c[2] * 7 + c[3] * 11) % 64], c, 4);
        for(; run > 0 && to.size() < all; --run) { to.insert(to.end(), c, c + 4); }
    }
    to.resize(all, 255);
    width = w, height = h;
    return to;
}

#define HILL_HEIGHT R"(
float height(float a, float r) {
    return 0.42 * (r - 8.4) * (1.0 + 0.16 * sin(a * 3.0 + 0.8) + 0.10 * sin(a * 7.0 + r * 0.35)) + 0.35 * sin(a * 5.0 + 0.52 * r) * smoothstep(10.0, 16.0, r)
         + (1.7 + 1.2 * sin(a * 4.0 + 1.0) + 0.7 * sin(a * 11.0 + r * 0.4)) * smoothstep(21.0, 30.0, r);
}
)"
// All letters of the greetings: they get weight, rain down on the hills and lie there. Then each becomes something that
// grows: grass, a flower or a tree. It is the letter's own shape that is bent into it.
const char* const rain_vertex = R"(
attribute vec4 point;       // of the letter, with its middle at 0, and its curve
attribute vec4 seed;        // where it falls to: to the side and away from the lake. When, and by chance
uniform mat4 view;
uniform float grown, clock, time;
varying vec4 color;
varying vec2 curve;
varying float solid;
)" HILL_HEIGHT R"(
float chance(float n) { return fract(sin(n * 91.7 + seed.w * 47.3) * 437.5); }
void main() {
    float a = seed.x, r = seed.y, t = clock - seed.z, h = height(a, r), own = seed.w;
    float up = (height(a, r + 0.1) - h) * 10.0 * grown, along = (height(a + 0.1 / r, r) - h) * 10.0 * grown;
    vec3 ground = vec3(r * sin(a), h * grown - (1.0 - grown) * 0.4, -r * cos(a));
    vec3 right = normalize(vec3(cos(a), along, sin(a))), out_ = normalize(vec3(sin(a), up, -cos(a))), away = normalize(cross(right, out_));
    away *= sign(away.y);
    // It floats a moment, gets weight and falls faster and faster, and turns less and less until it lies.
    float fall = clamp(t / 1.9, 0.0, 1.0), high = (6.5 + 4.0 * chance(1.0)) * (1.0 - fall * fall * fall), left = 1.0 - fall;
    float bounce = t > 1.9 ? 0.30 * abs(sin((t - 1.9) * 7.0)) * exp(-(t - 1.9) * 4.5) : 0.0;
    float size = 0.62 + 0.46 * chance(2.0), turn = left * (3.0 + 6.0 * own) + (own - 0.5) * 0.7, tilt = left * (2.0 + 5.0 * chance(3.0));
    vec3 across = right * cos(turn) + out_ * sin(turn), upward = (out_ * cos(turn) - right * sin(turn)) * cos(tilt) + away * sin(tilt);
    vec3 letter = ground + away * (0.04 + bounce) + vec3(0.0, high, 0.0) + (across * point.x + upward * (point.y - 0.36)) * size;
    // And then it grows.
    float k = smoothstep(0.0, 1.0, (t - 2.6 - 1.6 * chance(4.0)) / 3.2), kind = chance(5.0), v = clamp(point.y / 0.72, 0.0, 1.0), u = clamp(point.x / 0.27, -1.0, 1.0);
    float wind = sin(time * 1.1 + r * 0.8 + a * 5.0) * 0.5 + sin(time * 2.3 + own * 40.0) * 0.2;
    vec3 side = vec3(cos(a), 0.0, sin(a)), thing;
    vec4 leaf;
    if( kind < 0.56 ) {
        // Blades of grass
        float tall = 0.45 + 0.45 * chance(6.0), blade = floor(u * 2.0 + 0.5);
        thing = side * (blade * 0.10 * (1.0 + v) + (u - blade * 0.5) * 0.13 * (1.0 - v) + wind * 0.10 * v * v) + vec3(0.0, tall * v, 0.0);
        leaf = vec4(mix(vec3(0.05, 0.22, 0.10), vec3(0.36, 0.72, 0.26), v), 1.0);
    } else if( kind < 0.86 ) {
        // A stem, and five petals
        float tall = 0.55 + 0.35 * chance(6.0), head = smoothstep(0.30, 0.40, v), around = (v - 0.40) / 0.60 * 6.2832, far = abs(u) * (0.13 + 0.09 * abs(cos(around * 2.5)));
        vec3 stem = side * (u * 0.018 + wind * 0.08 * v) + vec3(0.0, tall * min(v / 0.35, 1.0), 0.0);
        thing = mix(stem, side * (far * cos(around) + wind * 0.08) + vec3(0.0, tall + far * sin(around) * 0.8, 0.0) - out_ * 0.03, head);
        vec3 petal = kind < 0.66 ? vec3(1.0, 0.55, 0.68) : kind < 0.76 ? vec3(1.0, 0.82, 0.42) : vec3(0.72, 0.58, 1.0);
        leaf = vec4(mix(vec3(0.10, 0.34, 0.14), petal * (0.75 + 0.45 * abs(u)), head), 1.0);
    } else {
        // A tree: a trunk, and three storeys of leaves
        float tall = 1.5 + 1.5 * chance(6.0), crown = smoothstep(0.16, 0.20, v), w = (v - 0.18) / 0.82, storey = fract(w * 2.999);
        thing = side * (u * mix(0.06, (1.0 - w * 0.72) * (1.0 - 0.72 * storey) * 0.52, crown) * tall * 0.62 + wind * 0.10 * v * v) + vec3(0.0, tall * v, 0.0);
        leaf = vec4(mix(vec3(0.16, 0.10, 0.07), mix(vec3(0.03, 0.17, 0.11), vec3(0.13, 0.42, 0.22), storey * 0.6 + 0.4 * w), crown), 1.0);
    }
    vec3 here = mix(letter, ground + thing * (0.25 + 0.75 * k), k);
    // Bright as it falls, a flash when it lands, and then as stones are
    vec3 falling = own < 0.33 ? vec3(1.0, 0.80, 0.45) : own < 0.66 ? vec3(0.35, 0.85, 0.88) : vec3(1.0, 0.55, 0.66), stone = falling * 0.30 + vec3(0.05, 0.11, 0.12);
    float landed = smoothstep(1.9, 2.0, t), flash = landed * exp(-max(t - 1.9, 0.0) * 3.0);
    color = vec4(mix(mix(falling, stone, landed) + flash * 0.7, leaf.rgb, k), smoothstep(0.0, 0.5, t));
    curve = point.zw;
    solid = k;
    gl_Position = t > 0.0 ? view * vec4(here, 1.0) : vec4(0.0, 0.0, 9.0, 1.0);
    // Mist in the distance
    color.rgb = mix(color.rgb, vec3(0.060, 0.095, 0.170), clamp((1.0 - exp(-gl_Position.w * 0.018)) * 0.75, 0.0, 1.0));
}
)";
const char* const rain_fragment = PRECISION R"(
varying vec4 color;
varying vec2 curve;
varying float solid;
uniform float dawn, alpha;
void main() {
    vec2 r = vec2(abs(curve.x), abs(curve.y) - 0.1);
    if( solid < 0.35 && ( curve.x != 0.0 || curve.y != 0.0 ) && (r.y - r.x * (1.0 - r.x)) * sign(curve.y) > 0.0 ) {
        discard;
    }
    gl_FragColor = vec4(color.rgb * mix(vec3(0.85), vec3(1.55, 1.15, 0.95), dawn), 1.0) * color.a * alpha;
}
)";

// Hills and valleys about the lake: from its shore outwards, and to both sides. height_at() is the same.
const char* const hill_vertex = R"(
attribute vec4 point;      // -1 to 1 about the lake, and 0 to 1 away from it
uniform mat4 view;
uniform float mirror, grown;
varying vec3 here, slope;
varying vec2 polar;
)" HILL_HEIGHT R"(
void main() {
    float a = point.x * 2.05, r = 8.2 + 27.0 * point.y * point.y + 4.0 * point.y, h = height(a, r);
    float up = (height(a, r + 0.1) - h) * 10.0 * grown, along = (height(a + 0.1 / r, r) - h) * 10.0 * grown;
    slope = vec3(-up * sin(a) - along * cos(a), 1.0, up * cos(a) - along * sin(a));
    here = vec3(r * sin(a), h * grown - (1.0 - grown) * 0.4, -r * cos(a));
    polar = vec2(a, r);
    gl_Position = view * vec4(here.x, here.y * mirror, here.z, 1.0);
}
)";
const char* const hill_fragment = DERIVATIVES PRECISION NOISE R"(
varying vec3 here, slope;
varying vec2 polar;
uniform vec3 eye;
uniform float time, dawn, alpha, there;
void main() {
    vec3 n = normalize(slope);
    vec2 p = here.xz + 60.0;
    float meadow = 0.6 * cloudy(p * 0.55) + 0.4 * cloudy(p * 2.7), wood = smoothstep(0.52, 0.66, cloudy(p * 0.32 + 11.0)) * smoothstep(12.0, 19.0, polar.y);
    vec3 c = mix(vec3(0.030, 0.085, 0.070), vec3(0.085, 0.170, 0.095), meadow);
    c = mix(c, vec3(0.012, 0.040, 0.045), wood * (0.6 + 0.4 * cloudy(p * 5.0)));
    c *= 0.55 + 1.5 * max(dot(n, normalize(vec3(0.45, 0.62, -0.35))), 0.0);
    c = mix(c, c * vec3(3.4, 2.1, 1.5), dawn);
    // The shore is lit by the lake.
    c += vec3(0.10, 0.20, 0.20) * exp(-abs(polar.y - 8.5) * 2.2);
    // Lines of the same height, for hills are numbers as well
    float h = here.y * 1.7, f = abs(fract(h) - 0.5);
#ifdef GL_OES_standard_derivatives
    float w = fwidth(h);
#else
    // About as much as it is higher one pixel farther up
    float w = length(eye - here) * 0.0024;
#endif
    c += vec3(0.06, 0.34, 0.36) * (1.0 - smoothstep(w * 0.4, w * 1.5, 0.5 - f)) * 0.55 * (1.0 - smoothstep(0.12, 0.5, w));
    // Somebody is at home.
    vec2 g = vec2(polar.x * 13.0, polar.y * 0.75) + 40.0, cell = floor(g), o = fract(g) - 0.5 - 0.6 * (vec2(lot(cell), lot(cell + 7.0)) - 0.5);
    float home = step(0.86, lot(cell + 3.0)) * step(13.5, polar.y);
    c += vec3(1.0, 0.68, 0.30) * home * (exp(-dot(o, o) * 900.0) * 1.6 + exp(-dot(o, o) * 60.0) * 0.16) * (0.85 + 0.15 * sin(time * 1.7 + lot(cell) * 40.0)) * (1.0 - dawn);
    float far = length(eye - here), low = exp(-max(here.y, 0.0) * 0.8);
    c = mix(c, mix(vec3(0.060, 0.095, 0.170), vec3(0.80, 0.48, 0.38), dawn), clamp((1.0 - exp(-far * 0.018)) * 0.8 + low * 0.16, 0.0, 1.0));
    float a = alpha * smoothstep(0.0, 0.15, there) * smoothstep(8.25, 8.7, polar.y);
    gl_FragColor = vec4(c, 1.0) * a;
}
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
uniform float breath, dawn, alpha, mist;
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
    c = mix(c, mix(vec3(0.075, 0.105, 0.180), vec3(0.86, 0.52, 0.42), dawn), mist * (1.0 - exp(-max(length(eye - here) - 3.0, 0.0) * 0.13)) * 0.75);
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

const char* const fly_fragment = PRECISION R"(
varying float wing;
uniform float dawn, alpha;
void main() {
    vec3 body = mix(vec3(0.10, 0.62, 0.66), vec3(0.20, 0.55, 0.60), dawn);
    vec4 veil = vec4(mix(vec3(0.55, 0.78, 0.95), vec3(1.0, 0.80, 0.66), dawn), 0.35) * (0.30 + 0.25 * step(0.92, fract(wing * 9.0)));
    gl_FragColor = ( wing > 0.0 ? veil : vec4(body, 1.0) ) * alpha;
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

struct Moment { const char* when; const char* year; const char* what; const char* more[3]; const char* link; const char* picture; const char* whose; const char* film; };
/** From JOGL's README, the talks at jogamp.org and Sven's blog. The pictures of talks are JogAmp.org's, under CC BY 3.0. */
constexpr Moment moments[] = {
    {"March 1997", "1997", "Java meets OpenGL", {"Sven Göthel begins GL4Java: native 3D graphics for", "Java programs. It becomes his diploma thesis, and", "goes on until 2003."}, "https://github.com/JogAmp/jogl/blob/master/README.md#jogamp-history--milestones", nullptr, nullptr, nullptr},
    {"6 June 2003", "2003", "JOGL", {"At Sun Microsystems the ideas of GL4Java live on", "in JOGL, by Kenneth Russell and Christopher Kline,", "with others and in the open. Gears turn since."}, "https://jogamp.org/cgit/jogl.git/about/", "gears", "a gamp example", nullptr},
    {"2007", "2007", "An early JavaFX", {"At Sun, Sven works on an experimental JavaFX,", "drawn by the graphics hardware. Its windows", "live on in JOGL."}, "https://jausoft.com/team_en_sgothel.html", nullptr, nullptr, nullptr},
    {"May 2008", "2008", "3D on a chip for phones", {"At JavaOne JOGL runs on Nvidia's first Tegra. In June", "NEWT begins: windows, keys and touch for JOGL", "on any device."}, "https://github.com/JogAmp/jogl/blob/master/README.md#jogamp-history--milestones", "newt", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=DeupVAMnvFA"},
    {"9 November 2009", "2009", "JOGL is dead, long live JOGL!", {"So Sven's blog says when the project leaves Sun:", "its team goes on, in its \"open source and free", "spirit\". JOCL comes along."}, "https://jausoft.com/blog/2009/11/09/jogl-is-dead-long-live-jogl/", "years", "JogAmp.org, CC BY 3.0", nullptr},
    {"7 May 2010", "2010", "JogAmp", {"Oracle has acquired Sun. JOGL, JOAL and JOCL go on,", "free and independent, made by a community:", "Java graphics, audio, media and processing."}, "https://jogamp.org/", nullptr, nullptr, nullptr},
    {"5 October 2011", "2011", "Curves on the GPU", {"Rami Santina describes how a graphics processor can", "draw NURBS shapes that are sharp at any size.", "JogAmp draws its letters that way since."}, "https://jausoft.com/cgit/gamp.git/plain/doc/gpunurbs2011/p70-santina.pdf", "curves", "JogAmp.org, CC BY 3.0", nullptr},
    {"19 April 2012", "2012", "Pictures that move", {"GLMediaPlayer brings films into JOGL's 3D scenes:", "on desktops by FFmpeg, and on Android.", "JogAmp is for media, too."}, "https://jausoft.com/blog/2012/04/19/jogljogamp-status-update/", "media", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=7mBi7psP7VM"},
    {"2010 to 2014", "SIGGRAPH", "Five summers of SIGGRAPH", {"Los Angeles, Vancouver, Los Angeles, Anaheim, Vancouver:", "Sven, Rami, Xerxes, Wade Walker, Julien Gouesse and others", "show graphics, media and processing across devices."}, "https://jogamp.org/doc/siggraph2013/", "siggraph", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=X3Id2VGR1Ik"},
    {"3 February 2013", "2013", "FOSDEM: a love story", {"In Brussels Sven Göthel, Xerxes Rånby and Julien Gouesse", "speak of love in all shapes and colors: \"JogAmp makes", "the bare metal loveable.\" Also on a Raspberry Pi."}, "https://jogamp.org/doc/fosdem2013/", "love", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=SQUvzr3HVuc"},
    {"1 February 2014", "2014", "FOSDEM: Ji Gong", {"A vision, named after the monk who left the temple", "to help people with his own hands: Java \"on all", "platforms and devices, for real\", and in freedom."}, "https://jogamp.org/doc/fosdem2014/", "jigong", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=P7likkeV7ks"},
    {"11 August 2014", "Aug 2014", "Doing it for 11 years", {"In Vancouver the project's milestones make a tree,", "with a sign of peace beside it. The talk ends: \"Thank", "You & Love You ... all the many contributors & users\"."}, "https://jogamp.org/doc/siggraph2014/", "tree", "JogAmp.org, CC BY 3.0", "https://www.youtube.com/watch?v=BbbiUyeE0VU"},
    {"8 July 2019", "2019", "Even on an iPad", {"JOGL and NEWT run on iOS, with an OpenJDK that", "Sven has built for it. Two fingers zoom the gears.", ""}, "https://jausoft.com/blog/2019/07/08/jogamp-ios-arm64-port-newt/", nullptr, nullptr, nullptr},
    {"22 February 2023", "2023", "Java on bare metal", {"Sven wishes for a new start of Java on the desktop, and", "on devices without one. Xerxes shows it running on", "a Raspberry Pi 4, with no windows below it."}, "https://jausoft.com/blog/2023/02/22/reimagine-java-on-desktop-bare-metal-devices/", nullptr, nullptr, nullptr},
    {"18 August 2023", "Aug 2023", "JogAmp 2.5.0", {"Letters fly to their places: each one is curves on the", "graphics processor. 1296 of them take a Raspberry", "Pi 4 about 11 milliseconds."}, "https://jausoft.com/blog/2023/08/19/jogamp-2-5-0-released/", "jogamp250", "Jausoft", "https://jausoft.com/Files/media/20230818-JogAmp-2_5_0.mp4"},
    {"10 May 2024", "2024", "gamp begins", {"What JogAmp does for Java, in C++ and for", "WebAssembly: one source, for the desktop", "and for the browser. The film shows how."}, "https://jausoft.com/cgit/gamp.git/about/", "gamp", "Jausoft", "https://jausoft.com/Files/media/20250305-GampIntro01.html"},
    {"24 March 2025", "2025", "The first curves in gamp", {"GraphShapes01 shows them: triangles, and", "a small shader that bends their edges.", ""}, "https://jausoft.com/projects/gamp/GraphShapes01.html", "graph", "Jausoft", "https://jausoft.com/Files/media/20251102-Gamp-GraphShape01.html"},
    {"13 November 2025", "Nov 2025", "A sun", {"SolInSpace is made by a shader, as is", "the night sky of this greeting.", ""}, "https://jausoft.com/projects/gamp/SolInSpace.html", "sol", "Jausoft", "https://jausoft.com/Files/media/20251113-Gamp-SolInSpace.html"},
    {"25 January 2026", "2026", "Cobra MkIII", {"The ship of the game Elite, of 1984, flies", "again: by gamp's primitives.", ""}, "https://jausoft.com/projects/gamp/PrimitivesCobraMK3.html", "cobra", "Jausoft", "https://jausoft.com/Files/media/20260125-Gamp-CobraMK3-001.html"},
    {"20 December 2026", "Letters", "Letters", {"Typecast2 reads fonts for gamp's outlines.", "The letters of this sentence came that way.", ""}, "https://jausoft.com/cgit/typecast2.git/about/", nullptr, nullptr, nullptr},
    {"29 December 2026", "FTLC", "Faster Than Light Compiler", {"FTLC builds gamp as gcc and clang do, for PCs, the Pi and", "the web, and OpenJDK 25 with itself inside. It is made for", "rapid agentic workflow and iteration."}, "https://ftlc.sh/", nullptr, nullptr, nullptr},
    {"30 December 2026", "OpenJFX", "The circle closes", {"OpenJFX runs on gamp: its windows, touch and text, on", "a desktop or on a bare Linux console. It took", "almost twenty years, and many friends."}, "https://github.com/xranby/jfx/tree/jfx25-gamp/tools/gamp", nullptr, nullptr, nullptr},
    {"2027", "2027", "You are here", {"All that came before made this moment possible.", "What comes next is not written yet.", ""}, nullptr, nullptr, nullptr, nullptr},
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

enum Page { history, zoom, matter, side, flower, compiler, stack, together, thanks, pages };

struct PageText { const char* title; const char* lines[7]; const char* knob; const char* toggle; float first, last, start; };
constexpr PageText page_texts[pages] = {
    {"How we got here", {}, "pages", nullptr, 0, moment_count - 1, 0},
    {"Curves, not pixels", {"This letter is not a picture.", "It is a few triangles, and a", "shader that knows the curve.", "", "Come as close as you like:", "the edge stays an edge."}, "come closer", "triangles", 0, 48, 0},
    {"Shaders on curves, in 3D", {"The curve says where.", "The shader says what.", "", "Turned in space, the edge is", "still found for each pixel."}, "another shader", "triangles", 0, 5, 0},
    {"One small question", {"Every curve is one triangle.", "For each pixel the graphics", "processor asks only this:", "which side am I on?", "", "Move the three points."}, "size of a pixel", "lines", 0, 10, 6},
    {"Grow a flower", {"One petal is four curves.", "The rest is turning and", "breathing."}, "petals", "outlines", 3, 34, 13},
    {"Compiled between two breaths", {}, "another formula", "compile again", 0, 5, 0},
    {"What it stands on", {}, "another layer", nullptr, 0, layer_count - 1, 0},
    {"2027 lights, one year", {"There are exactly 2027 of them.", "Bring them together, and let", "them go again.", "", "The same curves draw OpenJFX:", "java -cp javafx-gamp.jar:test", "    Main NewYear"}, "gather", nullptr, 0, 20, 14},
    {"", {}, "faster and back", nullptr, 0, 0, 0},
};

/** Who and what is in this, and under which free license. Names are those of the projects' histories and acknowledgments. */
struct Thanks { const char* name; const char* license; const char* link; const char* people[7]; };
constexpr Thanks all_thanks[] = {
    {"Greetings", "to all who made this possible", nullptr, {}},
    {"gamp", "MIT License", "https://jausoft.com/cgit/gamp.git/about/", {"Sven Göthel,  Svenson Han Göthel,  Xerxes Rånby"}},
    {"NURBS curves on the GPU", "a paper, open to all", "https://jausoft.com/cgit/gamp.git/plain/doc/gpunurbs2011/p70-santina.pdf", {"Rami Santina"}},
    {"jaulib", "MIT License", "https://jausoft.com/cgit/jaulib.git/about/", {"Sven Göthel,  Petre Eftime,  Andrei Vasiliu,  Tzafrir Poupko,", "Chuck Claunch,  Vlad Kolotov,  pierantoniomerlino  and others"}},
    {"Typecast2", "Apache License 2.0 or MIT License", "https://jausoft.com/cgit/typecast2.git/about/", {"Sven Göthel,  after Typecast by David Schweinsberg"}},
    {"JogAmp", "BSD License", "https://jogamp.org/", {"Kenneth Russell,  Christopher Kline,  Sven Göthel,  Rami Santina,  Julien Gouesse,  Wade Walker,", "Harvey Harrison,  Xerxes Rånby,  Michael Bien,  Dominik Ströhlein,  Mark Raynsford,  Artur Biesiadowski,",
        "Travis Bryson,  Nathan Parker Burg,  Lilian Chamontin,  Alban Cousinié,  Pepijn Van Eeckhoudt,  Mathieu Féry,", "Athomas Goldberg,  Rob Grzywinski,  Yuri Vladimir Gushchin,  Martin Pernollet,  Gregory Pierce,",
        "Emmanuel Puybaret,  Alex Radeski,  Daniel Rice,  Kevin Rushforth,  Christopher Campbell,", "Dmitri Trembovetski,  James Walsh,  Carsten Weisse,  Gerard Ziemski  and the community"}},
    {"Those who build with JogAmp", "from its T-shirt of FOSDEM 2014", "https://jogamp.org/doc/fosdem2014/t-shirt/", {"Processing,  Gephi,  libGDX,  jMonkeyEngine,  Ardor3D,  Java3D,  NASA WorldWind,  Scilab,", "JaamSim,  GeoGebra,  Jake2,  Nifty GUI,  BioJava,  GLG2D,  jspatial,  FROG,  dyn4j,  jzy3D,", "jReality,  C3D,  Days of Wonder"}},
    {"FTLC, the Faster Than Light Compiler", "MIT License, with a runtime exception", "https://ftlc.sh/", {"for rapid agentic workflow and iteration", "Rysana,  and Xerxes Rånby for gamp and Java"}},
    {"GCC, the GNU Compiler Collection", "GNU GPL version 3 or later, with the Runtime Library Exception", "https://gcc.gnu.org/", {"Richard Stallman  and many others"}},
    {"Clang and LLVM", "Apache License 2.0, with LLVM Exceptions", "https://llvm.org/", {"Chris Lattner,  Vikram Adve  and many others"}},
    {"OpenJFX and OpenJDK", "GNU GPL version 2, with the Classpath Exception", "https://openjfx.io/", {"Oracle,  and communities all over the world"}},
    {"SDL", "zlib License", "https://libsdl.org/", {"Sam Lantinga  and many others"}},
    {"Mesa", "MIT License, mostly", "https://mesa3d.org/", {"Brian Paul  and many others"}},
    {"glutess2, in gamp", "SGI Free Software License B 2.0", "https://jausoft.com/cgit/glutess2.git/about/", {"Silicon Graphics,  Brian Paul,  Vinson Lee,  Matt Turner,  Karl Schultz,  José Fonseca  and others"}},
    {"Linux", "GNU GPL version 2", "https://kernel.org/", {"Linus Torvalds  and thousands of others"}},
    {"systemd, for the console", "GNU LGPL version 2.1 or later", "https://systemd.io/", {"its many authors"}},
    {"Lato", "SIL Open Font License 1.1", "https://www.latofonts.com/", {"Łukasz Dziedzic"}},
    {"GNU FreeFont", "GNU GPL version 3 or later, with the font exception", "https://www.gnu.org/software/freefont/", {"Steve White,  Primož Peterlin  and others"}},
    {"JogAmp's logo", "Creative Commons Attribution 3.0", "https://jogamp.org/", {"JogAmp.org"}},
    {"Emscripten, for the web", "MIT License", "https://emscripten.org/", {"Alon Zakai  and many others"}},
    {"Talks", "SIGGRAPH 2010 to 2014,  FOSDEM 2013 and 2014", "https://jogamp.org/doc/fosdem2014/", {"Sven Göthel,  Rami Santina,  Xerxes Rånby,  Julien Gouesse,  Wade Walker,", "Alan Sambol,  Harvey Harrison,  Mark Raynsford,  Dominik Ströhlein,  Erik Brayet,  Jens Hohmuth"}},
    {"This greeting", "MIT License", "https://github.com/xranby/gamp", {"sparked by Xerxes Rånby", "with assistance from the digital awareness of Claude"}},
    {"Free software", "is a matter of freedom", "https://www.gnu.org/philosophy/free-sw.html", {"to run it, for any purpose", "to study it, and to change it", "to share it with others", "and to share what you made better"}},
    {"And you", "", nullptr, {"for being here"}},
};

struct Verse { const char* line; const char* below; float seconds; const char* hint; };
constexpr Verse verses[] = {
    {"Breathe in", "Breathe out", 8, "gamp::wt::Window   opens the view"},
    {"Let the shoulders fall", "Let the light in", 10, "gamp::render::gl::GLContext   lets the light in"},
    {"This breath", "has never happened before", 11, "jau::fraction_timespec   keeps the time"},
    {"Every petal you see", "is being drawn right now", 12, "glDrawArrays(GL_TRIANGLES, ...)   again and again"},
    {"Nothing to finish", "Nothing to begin", 12, "gamp::graph::OutlineShape   draws these letters"},
    {"Only this", "and this", 12, "gamp::wt::event   feels your touch"},
    {"", "", 13, "glDrawArrays(GL_POINTS, 0, 2027)"},
    {"Happy New Year", "Happy New Year", 12, "gamp, by Sven Göthel and friends"},
    {"May it be kind to you", "and you to it", 13, "gamp   on a desktop, or on a bare console"},
    {"Thank you", "for being here", 14, "gamp, noun: a large umbrella. There is room beneath it."},
};
constexpr int verse_count = int(std::size(verses));
/** Each second time: visions of Ji Gong, and of love, from JogAmp's talks at FOSDEM in 2014 and 2013 */
struct Vision { const char* line; const char* below; const char* hint; };
constexpr Vision visions[verse_count] = {
    {"Breathe in", "Breathe out", "FOSDEM 2014   Ji Gong"},
    {"He left the temple", "to help with his own hands", "FOSDEM 2014   Ji Gong, a monk in tattered robes"},
    {"Kind hearted", "wherever he was needed", "a vision   free Java, on all platforms and devices"},
    {"Every petal you see", "is being drawn right now", "glDrawArrays(GL_TRIANGLES, ...)   again and again"},
    {"The answer is within", "look, and feel", "gamp   uses all the hardware there is: CPU and GPU"},
    {"The power was always there", "inside the most modest hardware", "a Raspberry Pi   as much as a PC"},
    {"", "", "glDrawArrays(GL_POINTS, 0, 2027)"},
    {"Happy New Year", "Happy New Year", "gamp, by Sven Göthel and friends"},
    {"Love in all shapes", "and colors", "FOSDEM 2013   JogAmp, a love story"},
    {"Freedom, for any purpose", "on all devices, for real", "gamp is free software: the MIT License"},
};

/** What the letters of gamp stand for, by its README */
struct Meaning { const char* letter; const char* word; const char* more; };
constexpr Meaning meanings[] = {
    {"G", "Graphics", "curves and light, by the GPU"},
    {"A", "Audio", "what one hears"},
    {"M", "Multimedia", "pictures that move"},
    {"P", "Processing", "of data, and with AI"},
};
constexpr const char* web_page = "https://jausoft.com/cgit/gamp.git/about/";
constexpr const char* paper = "https://jausoft.com/cgit/gamp.git/plain/doc/gpunurbs2011/p70-santina.pdf";
constexpr float intro_seconds = 53.5f, intro_leaves = 50, intro_jogamp = 20.5f, intro_curves = 28.5f, intro_from = 37;

struct Options {
    std::string shot, flow;
    float time = 0, knob = -1;
    int page = -1, detail = 0;
    float intro = -1, tunnel = -1;
    float new_year = 1e9f;                  // as if it were so many seconds until then, for a test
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
    float m_now = 0, m_deep = 0, m_up = 0, m_bend = 1, m_sea[4] = {}, m_beat = 0, m_step = 0, m_plip = 10, m_plip_f = 600, m_crush = 0, m_wet = 0, m_hiss = 0, m_song = 0, m_boom = 0, m_low = 0, m_crackle = 0;
    int m_booms = 0;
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
            // Rain is brighter than the sea, and a cricket is three short tones.
            m_wet += (rain - m_wet) * 0.00003f;
            const float hiss = chance() * 2 - 1;
            if( const int n = booms; n != m_booms ) {
                m_booms = n;
                m_boom = 1;
            }
            m_boom *= 0.99990f;
            m_low += (hiss - m_low) * 0.012f;
            m_crackle = chance() < 0.0012f * m_boom * (1 - m_boom) * 4 ? 1.0f : m_crackle * 0.985f;
            dry_left += m_low * m_boom * m_boom * 0.85f + hiss * m_crackle * 0.030f, dry_right += m_low * m_boom * m_boom * 0.85f - hiss * m_crackle * 0.026f;
            m_hiss += (hiss - m_hiss) * 0.45f;
            dry_left += (hiss - m_hiss) * 0.030f * m_wet, dry_right += (m_hiss - hiss * 0.4f) * 0.035f * m_wet;
            m_song += dt;
            for(int k = 0; k < 2; ++k) {
                const float t = std::fmod(m_song * (0.83f + 0.19f * float(k)), 1.0f) * 9;
                if( t < 3 ) {
                    const float x = wave(m_song * (4150 + 380 * float(k))) * std::max(0.0f, std::sin(pi * (t - std::floor(t)))) * 0.0055f * crickets;
                    ( k ? dry_right : dry_left ) += x, ( k ? dry_left : dry_right ) += x * 0.3f;
                }
            }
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
    std::atomic<float> verse{0}, breath{0}, awake{0}, bare{0}, beats_a_minute{66}, rain{0}, crickets{0};
    std::atomic<int> drops{0}, comets{0}, touches{0}, booms{0};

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
    bool on() const { return m_device && m_on; }
    void turn() {
        if( !m_device ) {
            open();
        } else {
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
    float m_scroll = 0;                    // of the names, in units
    float m_past = 0;                      // how much one looks at the history
    bool m_on_link = false;
    const Thanks* m_thanked = nullptr;     // whose name the mouse is at
    int m_near = -1;                       // the year that the mouse is at
    SDL_Cursor* m_hand = nullptr;
    int m_unfolded = 0;                    // letters that have said what they stand for
    Compiler m_compiler;
    Music m_music;

    Program m_fire, m_rain, m_bubble, m_hill, m_matter, m_fly, m_bird, m_curve, m_mirror, m_world, m_screen, m_light, m_star, m_side, m_leafy, m_solid, m_sheet, m_fish;
    std::map<std::string, Mesh> m_texts;
    Mesh m_petal, m_petal_line, m_ring, m_disc, m_row, m_row_line, m_frame, m_letter, m_letter_edges, m_square, m_sheet_mesh, m_crane, m_umbrella, m_dragonfly, m_sheet_small, m_streak, m_hills, m_temple, m_robe, m_leg, m_hat, m_fan;
    enum Being { deer, fox, hare, heron, owl, turtle, bank, butterfly, being_count };
    Mesh m_beings[being_count];
    std::vector<Point> m_cosmic_shapes[3];
    struct Pieces { std::vector<Point> points; Mesh whole; };
    Pieces m_jogamp[2], m_jausoft[3];
    Mesh m_card;
    GLuint m_moving = 0;
    float m_letter_x = 0, m_letter_y = 0;  // on a curve of it
    GLuint m_cosmic[3] = {};               // the lights as a whale, a bird and a mind
    GLuint m_letters = 0, m_lights = 0, m_live = 0, m_stars = 0, m_heart = 0, m_reeds = 0;
    GLsizei m_star_count = 0, m_heart_count = 0, m_reed_count = 0;
    struct Canvas { GLuint texture = 0, fbo = 0, depth = 0; int width = 1, height = 1; } m_below, m_scene;  // mirrored, and sky and water
    int m_detail = 3;                      // of six
    float m_look_at_memory = 0;
    bool m_measured = false;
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
    // What can be clicked with its key: of the last picture. And how long the button for the sound is still shown
    struct Button { float x, y, width, height; VKeyCode key; };
    std::vector<Button> m_buttons;
    std::map<std::pair<int, int>, std::pair<Mesh, Mesh>> m_boxes;
    Mesh m_speaker[2], m_play;
    // The pictures of the history, and which of its films is shown
    struct Memory { GLuint texture = 0; bool read = false; } m_memories[moment_count];
    int m_film = -1;
    bool m_film_music = false, m_over_memory = false;
    float m_playing = 0;
    float m_mouse_x = -9, m_mouse_y = -9, m_sound = 9;
    float m_tunnel = 1000, m_zoom = 0;     // since when one flies through it, and how often all has doubled
    float m_in = 0;                        // how deep the breath is
    float m_dance = 0, m_whirl = 0;
    // When these began, in seconds from now: long ago at first
    float m_drop = 1000, m_comet = 1000, m_cranes = 1000, m_wind = 1000;
    int m_comets = 0, m_drops = 3;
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

    const Button* button_at(float x, float y) const {
        for(const Button& b : m_buttons) {
            if( x > b.x && x < b.x + b.width && y > b.y && y < b.y + b.height ) {
                return &b;
            }
        }
        return nullptr;
    }
    void key(const WindowSRef& win, VKeyCode k, const jau::fraction_timespec& when) {
        m_sound = std::max(m_sound, 3.0f);
        if( m_film >= 0 && ( k == VKeyCode::VK_ESCAPE || k == VKeyCode::VK_V ) ) {
            close_memory();
            return;
        }
        if( k == VKeyCode::VK_V ) {
            if( const int i = memory(); i >= 0 ) {
                open_memory(i);
            }
            return;
        }
        if( k == VKeyCode::VK_W ) {
            open_page(web_page);
            return;
        }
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
            case VKeyCode::VK_G:
                if( !m_touring ) {
                    tour(true);
                }
                m_page = thanks;
                m_page_time = m_scroll = 0;
                break;
            case VKeyCode::VK_T: if( !m_touring ) { fly(); } break;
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
            // In the history they go through the years, and beyond its ends to other pages.
            case VKeyCode::VK_LEFT: if( !years(-1) ) { turn(-1); } break;
            case VKeyCode::VK_RIGHT: case VKeyCode::VK_ENTER: if( !years(1) ) { turn(1); } break;
            case VKeyCode::VK_UP: if( m_touring && history == m_page ) { turn(-1); } else { change(1); } break;
            case VKeyCode::VK_DOWN: if( m_touring && history == m_page ) { turn(1); } else { change(-1); } break;
            case VKeyCode::VK_PAGE_UP: turn(-1); break;
            case VKeyCode::VK_PAGE_DOWN: turn(1); break;
            case VKeyCode::VK_SPACE: toggle(); break;
            default: break;
        }
    }
    void hover(float px, float py) {
        m_hint = std::max(m_hint, 3.0f);
        m_sound = std::max(m_sound, 3.0f);
        m_mouse_x = to_x(px), m_mouse_y = to_y(py);
        m_near = year_at(to_x(px), to_y(py));
        m_over_memory = on_memory(m_mouse_x, m_mouse_y);
        const bool on = m_over_memory || button_at(m_mouse_x, m_mouse_y) || on_link(to_x(px), to_y(py)) || m_near >= 0 || ( m_thanked = thanked(to_x(px), to_y(py)) ) != nullptr;
        if( on != m_on_link ) {
            m_on_link = on;
            if( !m_hand ) {
                m_hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
            }
            SDL_SetCursor(on && m_hand ? m_hand : SDL_GetDefaultCursor());
        }
    }
    void wheel(float v) { change(v > 0 ? 1.0f : -1.0f); }

    void press(const WindowSRef& win, float px, float py, const jau::fraction_timespec& when) {
        const float x = to_x(px), y = to_y(py);
        m_sound = std::max(m_sound, 3.0f);
        if( const Button* const b = button_at(x, y) ) {
            key(win, b->key, when);
            return;
        }
        if( m_film >= 0 ) {
            close_memory();
            return;
        }
        if( on_memory(x, y) ) {
            open_memory(memory());
            return;
        }
        if( on_link(x, y) ) {
            open_page(link().to);
            return;
        }
        if( m_intro < intro_leaves ) {
            m_intro = intro_leaves;
            return;
        }
        m_hint = std::max(m_hint, 5.0f);
        m_pressed = true;
        m_held = -1;
        m_drag_y = y;
        m_drag_knob = thanks == m_page ? m_scroll : m_knob[m_page];
        if( !m_touring ) {
            touch(x, y);
            return;
        }
        if( const Thanks* const t = thanked(x, y); t && browsing() ) {
            open_page(t->link);
            m_pressed = false;
        } else if( const int year = year_at(x, y); year >= 0 ) {
            m_knob[history] = float(year);
            m_drag_knob = m_knob[history];
        } else if( y < -0.78f ) {
            turn(x < 0 ? -1 : 1);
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
        } else if( thanks == m_page ) {
            m_scroll = std::max(0.0f, m_drag_knob + y - m_drag_y);
        } else if( history == m_page ) {
            // Along the years
            if( y < -0.2f ) {
                m_knob[history] = std::clamp(std::round((x + 1.42f) / 2.84f * float(moment_count - 1)), 0.0f, float(moment_count - 1));
            }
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
        if( !m_curve.make(curve_vertex, curve_fragment) || !m_fire.make(fire_vertex, fire_fragment) || !m_rain.make(rain_vertex, rain_fragment) || !m_bubble.make(bubble_vertex, bubble_fragment) || !m_hill.make(hill_vertex, hill_fragment) || !m_matter.make(solid_letter_vertex, solid_letter_fragment) || !m_bird.make(bird_vertex, bird_fragment) || !m_fly.make(bird_vertex, fly_fragment) || !m_mirror.make(quad_vertex, mirror_fragment) || !m_world.make(quad_vertex, world_fragment) ||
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
        beings();
        scatter();
        m_intro = m_options.begin_at_pond || !m_options.shot.empty() ? 1000 : 0;
        heart();
        m_sheet_mesh = sheet(10, 18);
        m_sheet_small = sheet(5, 9);
        m_streak = mesh({{-0.0022f, 0, 0, 0}, {0.0022f, 0, 0, 0}, {-0.0012f, 0.15f, 0, 0}, {-0.0012f, 0.15f, 0, 0}, {0.0022f, 0, 0, 0}, {0.0012f, 0.15f, 0, 0}});
        m_hills = sheet(72, 44);
        speakers();
        crane();
        dragonfly();
        reeds();
        m_umbrella = filled(umbrella());
        // A temple: its roofs sweep up at their ends.
        {
            std::vector<Contour> all;
            const auto roof = [&all](float y, float w, float h) {
                all.push_back({{-w, y + 0.10f * w, true}, {-0.72f * w, y - 0.02f, false}, {-0.50f * w, y - 0.02f, true}, {0.50f * w, y - 0.02f, true}, {0.72f * w, y - 0.02f, false}, {w, y + 0.10f * w, true},
                               {0.55f * w, y + 0.12f * h, false}, {0.34f * w, y + h, true}, {-0.34f * w, y + h, true}, {-0.55f * w, y + 0.12f * h, false}});
            };
            const auto wall = [&all](float y, float w, float h) { all.push_back({{-w, y, true}, {w, y, true}, {w, y + h, true}, {-w, y + h, true}}); };
            wall(-0.05f, 1.05f, 0.09f); wall(0.05f, 0.62f, 0.40f); roof(0.47f, 1.0f, 0.24f); wall(0.72f, 0.40f, 0.26f); roof(1.0f, 0.70f, 0.20f); wall(1.21f, 0.25f, 0.20f); roof(1.43f, 0.48f, 0.26f); wall(1.69f, 0.025f, 0.22f);
            m_temple = filled(all);
        }
        // A robe with a torn hem, a leg or an arm, his cap, and his fan
        m_robe = filled({{{-0.17f, 0.02f, true}, {-0.12f, 0.07f, true}, {-0.07f, 0.0f, true}, {-0.01f, 0.06f, true}, {0.06f, -0.01f, true}, {0.11f, 0.05f, true}, {0.18f, 0.01f, true},
                           {0.17f, 0.42f, false}, {0.10f, 0.62f, true}, {0.05f, 0.70f, false}, {-0.03f, 0.69f, true}, {-0.12f, 0.67f, false}, {-0.14f, 0.55f, true}, {-0.13f, 0.30f, false}}});
        m_leg = filled({{{-0.13f, 0, true}, {-0.11f, -1, true}, {-0.42f, -1.02f, true}, {-0.40f, -1.12f, true}, {0.12f, -1.12f, true}, {0.15f, 0, true}}});
        m_hat = filled({{{-0.95f, 0, true}, {0.95f, 0, true}, {1.05f, 0.75f, false}, {0.62f, 1.05f, true}, {0.25f, 1.30f, false}, {-0.10f, 0.98f, true}, {-1.05f, 0.95f, false}}});
        m_fan = filled({{{-0.09f, -0.75f, true}, {0.09f, -0.75f, true}, {0.10f, 0, true}, {0.95f, 0.10f, false}, {0.86f, 0.62f, true}, {0.62f, 0.55f, true}, {0.52f, 1.02f, true}, {0.16f, 1.22f, false},
                          {-0.20f, 1.08f, true}, {-0.26f, 0.80f, true}, {-0.48f, 0.98f, true}, {-0.95f, 0.75f, false}, {-0.88f, 0.38f, true}, {-0.80f, 0.05f, false}, {-0.10f, 0, true}}});
        const Logos ready(gamp::resolve_asset("demos/images/newyear2027/logos.bin"));
        const auto pieces = [&ready](Pieces& to, size_t part) { to.points = ready[part]; to.whole = mesh(to.points); };
        for(size_t i = 0; i < 2; ++i) { pieces(m_jogamp[i], i); }
        for(size_t i = 0; i < 3; ++i) { pieces(m_jausoft[i], 2 + i); }
        m_card = filled({fine(rounded(1.16f, 1.10f, 0.10f, false), 4)});
        glGenBuffers(1, &m_moving);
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
                if( thanks == m_page && m_options.knob > 0 ) {
                    // so many seconds later
                    m_page_time = m_options.knob, m_scroll = 0.105f * m_page_time;
                }
                if( m_options.knob >= 0 ) {
                    m_knob[m_page] = m_options.knob;
                    m_scroll = m_options.knob;
                }
                m_toggle[m_page] = m_options.toggle;
            }
            if( m_options.intro >= 0 ) {
                m_intro = 0;
                m_options.time = m_options.intro;
            }
            const float begin = m_options.intro >= 0 ? 0 : std::max(0.0f, m_options.time - 12);
            m_time = m_story = begin;
            if( m_options.tunnel >= 0 ) {
                fly();
                m_options.time = begin + m_options.tunnel;
            }
            for(int i = 0; i < 60 * 60 && m_time < m_options.time; ++i) {
                update(1.0f / 60);
                if( m_compiler.busy() ) {
                    SDL_Delay(5);
                }
            }
        } else if( m_options.tunnel >= 0 ) {
            fly();
            m_tunnel = m_options.tunnel;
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
        if( !m_measured && !m_options.detail && m_options.shot.empty() ) {
            m_measured = true;
            measure();
            m_now = float(gamp::getElapsedMonotonicTime().to_double());
        }
        if( m_options.shot.empty() ) {
            // Whatever the pause was, nothing jumps.
            update(std::clamp(now - m_now, 0.0f, 0.1f));
            pace(now - m_now);
        }
        m_now = now;
        m_buttons.clear();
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
        m_page_time = m_scroll = 0;
    }
    /** Goes to another year of the history. False if there is none, or this is not the history. */
    bool years(int by) {
        if( !m_touring || history != m_page ) {
            return false;
        }
        const int to = int(std::lround(m_knob[history])) + by;
        if( to < 0 || to >= moment_count ) {
            return false;
        }
        m_knob[history] = float(to);
        return true;
    }
    static float moment_place(int i) { return -1.42f + 2.84f * float(i) / float(moment_count - 1); }
    float wave_at(float x) const { return -0.45f + 0.05f * std::sin(x * 1.9f + m_time * 0.25f); }
    /** The year that is there, or -1 */
    int year_at(float x, float y) const {
        const int i = std::clamp(int(std::lround((x + 1.42f) / 2.84f * float(moment_count - 1))), 0, moment_count - 1);
        return m_touring && history == m_page && std::abs(x - moment_place(i)) < 1.44f / float(moment_count) && y < wave_at(x) + 0.13f && y > wave_at(x) - 0.19f ? i : -1;
    }
    void change(float by) {
        if( m_touring && thanks == m_page ) {
            m_scroll = std::max(0.0f, m_scroll - 0.35f * by);
        } else if( m_touring ) {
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
    float outline(const std::string& s, float spacing, std::vector<Point>& points) { return outline(*m_font, s, spacing, points); }
    static float outline(Font& font, const std::string& s, float spacing, std::vector<Point>& points) {
        float x = 0;
        for(size_t i = 0; i < s.size(); ) {
            const unsigned char c = (unsigned char)s[i++];
            uint32_t code = c < 0x80 ? c : c < 0xe0 ? c & 31U : c & 15U;
            for(int more = c < 0x80 ? 0 : c < 0xe0 ? 1 : 2; more > 0 && i < s.size(); --more) {
                code = code << 6U | ( (unsigned char)s[i++] & 63U );
            }
            const auto g = font.glyphByCodepoint(code);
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
    /** Finds the nearest of many places without looking at all of them, which takes a modest computer many seconds */
    class Grid {
        static constexpr int side = 96;
        static constexpr float cell = 0.05f;
        std::vector<std::vector<Place>> m_cells = std::vector<std::vector<Place>>(size_t(side) * side);
        size_t m_count = 0;
        static int at(float v) { return std::clamp(int(std::floor(v / cell)) + side / 2, 0, side - 1); }
      public:
        void add(const Place& p) { m_cells[size_t(at(p.y)) * side + size_t(at(p.x))].push_back(p); ++m_count; }
        /** The square of the distance to the nearest */
        float near(const Place& p) const {
            float near = 1e9f;
            const int cx = at(p.x), cy = at(p.y);
            for(int ring = 0; ring < side && m_count > 0; ++ring) {
                // All in this ring of cells and beyond it are at least this far.
                const float least = float(ring - 1) * cell;
                if( ring > 0 && least * least >= near ) {
                    break;
                }
                for(int y = std::max(0, cy - ring); y <= std::min(side - 1, cy + ring); ++y) {
                    const bool edge = y == cy - ring || y == cy + ring;
                    for(int x = cx - ring; x <= cx + ring; x += edge || ring == 0 ? 1 : 2 * ring) {
                        if( x < 0 || x >= side ) {
                            continue;
                        }
                        for(const Place& g : m_cells[size_t(y) * side + size_t(x)]) { near = std::min(near, (g.x - p.x) * (g.x - p.x) + (g.y - p.y) * (g.y - p.y)); }
                    }
                }
            }
            return near;
        }
    };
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
        Grid grid;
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
                const float near = grid.near(p);
                if( near > far ) {
                    far = near, best = p;
                }
            }
            goals.push_back(best);
            grid.add(best);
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
        for(int k = 0; k < 3; ++k) {
            const std::vector<Place> being = places(m_cosmic_shapes[k], 0, random);
            for(size_t i = 0; i < lights; ++i) { data[8 * i + 4] = being[i].x, data[8 * i + 5] = being[i].y + 0.36f; }
            glGenBuffers(1, &m_cosmic[k]);
            glBindBuffer(GL_ARRAY_BUFFER, m_cosmic[k]);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
        }
        glGenBuffers(1, &m_live);

        std::vector<float> stars;
        for(int i = 0; i < 4000; ++i) {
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
        for(;;) {
            const Detail& d = details[m_detail - 1];
            while( glGetError() != GL_NO_ERROR ) { }
            canvas(m_scene, int(float(m_width) * d.scene), int(float(m_height) * d.scene), false);
            canvas(m_below, int(float(m_width) * d.mirror), int(float(m_height) * d.mirror), true);
            const bool whole = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR;
            for(Mesh* m : {&m_sheet_mesh, &m_sheet_small}) { glDeleteBuffers(1, &m->buffer); }
            m_sheet_mesh = sheet(d.across, d.along);
            m_sheet_small = sheet(d.small_across, d.small_along);
            if( ( whole && glGetError() == GL_NO_ERROR ) || m_detail == 1 ) {
                break;
            }
            --m_detail;  // the graphics have no memory for it
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_screen_fbo));
    }
    /** What there is of all, from modest hardware to powerful */
    struct Detail { float scene, mirror; int across, along, small_across, small_along, stars, flowers, flies, koi; float rays; };
    static constexpr Detail details[6] = {
        {0.25f, 0.20f, 4, 8, 2, 4, 250, 1, 1, 2, 0}, {0.34f, 0.25f, 8, 15, 3, 5, 500, 3, 2, 3, 0.6f}, {0.50f, 0.34f, 10, 18, 5, 9, 1100, 6, 3, 4, 1},
        {0.70f, 0.50f, 12, 22, 7, 12, 1800, 9, 4, 5, 1}, {1.0f, 0.70f, 16, 30, 9, 16, 3000, 16, 6, 7, 1}, {1.0f, 1.0f, 22, 40, 12, 22, 4000, 26, 8, 9, 1},
    };
    const Detail& detail() const { return details[m_detail - 1]; }

    /** The free memory in MB of the computer, and of its graphics where that is told. -1 if not known */
    static long free_memory() {
        long kb = -1;
#if defined(__linux__)
        std::ifstream in("/proc/meminfo");
        for(std::string word; in >> word; ) {
            if( word == "MemAvailable:" ) {
                in >> kb;
                break;
            }
        }
#endif
        const char* const all = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));  // NOLINT
        GLint graphics[4] = {-1, -1, -1, -1};
        if( all && strstr(all, "GL_NVX_gpu_memory_info") ) {
            glGetIntegerv(0x9049, graphics);
        } else if( all && strstr(all, "GL_ATI_meminfo") ) {
            glGetIntegerv(0x87FC, graphics);
        }
        if( graphics[0] > 0 && ( kb < 0 || graphics[0] < kb ) ) {
            kb = graphics[0];
        }
        return kb < 0 ? -1 : kb / 1024;
    }
    /** The most detail that memory allows */
    static int memory_allows() {
        const long free_mb = free_memory(), all_mb = SDL_GetSystemRAM();
        int most = all_mb > 0 && all_mb < 700 ? 2 : all_mb > 0 && all_mb < 1500 ? 3 : 6;
        if( free_mb >= 0 ) {
            most = std::min(most, free_mb < 100 ? 1 : free_mb < 220 ? 2 : free_mb < 450 ? 3 : free_mb < 900 ? 4 : 6);
        }
        return most;
    }

    /** While it is still dark: how long the fullest picture takes, with more and with less in it. */
    void measure() {
        const float story = m_story, intro_ = m_intro, time_ = m_time;
        m_story = 117.0f * 2 + 25;  // rain, reeds and all flowers
        m_intro = 1000;
        const int most = memory_allows();
        const auto takes = [&](int d) {
            m_detail = d;
            canvases();
            unsigned char pixel[4];
            double best = 1e9;
            for(int i = 0; i < 4; ++i) {
                const auto begin = std::chrono::steady_clock::now();
                m_time += 0.02f;
                draw();
                // Only then has it been drawn.
                glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
                if( i > 0 ) {
                    best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
                }
            }
            return best;
        };
        int d = std::min(3, most);
        double ms = takes(d);
        // Two thirds of a sixtieth of a second, for the rest of the computer wants to live as well.
        while( ms < 5.5 && d < most ) {
            const double more = takes(d + 1);
            if( more > 10 ) {
                break;
            }
            ++d, ms = more;
        }
        while( ms > 13 && d > 1 ) { ms = takes(--d); }
        m_detail = d;
        canvases();
        printf("detail %d of 6: %.1f ms a picture, %ld MB free, %s\n", d, ms, free_memory(), m_renderer.c_str());
        fflush(stdout);
        m_story = story, m_intro = intro_, m_time = time_;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    /** Less detail if the pictures come slowly for some time. It does not come back, for that would be seen. */
    void pace(float took) {
        // One that is hidden behind others gets its turn only once a second.
        if( m_options.detail || took > 0.4f || m_time < 2 ) {
            return;
        }
        m_look_at_memory += took;
        if( m_look_at_memory > 5 ) {
            m_look_at_memory = 0;
            if( memory_allows() < m_detail && m_detail > 1 ) {
                --m_detail;
                canvases();
            }
        }
        m_slow = std::max(0.0f, m_slow + ( took > 0.021f ? took : -took ));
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
    /** Of the history, 0 to 1 */
    float years_gone() const { return thanks == m_page ? 1 : m_shown[history] / float(moment_count - 1); }

    /** How much there is of what the story's cycle of that number brings, 0 to 1. The first is 0. */
    float level(int cycle) const {
        static const float all = [] { float sum = 0; for(const Verse& v : verses) { sum += v.seconds; } return sum; }();
        // In the history it comes with the years.
        const float then = smooth(0.12f + 0.20f * float(cycle), 0.30f + 0.20f * float(cycle), years_gone());
        return mix(smooth(float(cycle) - 0.10f, float(cycle) + 0.12f, m_story / all), then, m_past);
    }
    /** Whether this is one of the times for visions */
    bool visionary() const {
        float all = 0;
        for(const Verse& v : verses) { all += v.seconds; }
        return int(m_story / all) % 2 == 1;
    }
    float raining() const {
        const float b = verse_at(m_story);
        return level(2) * smooth(1.1f, 1.6f, b) * (1 - smooth(2.7f, 3.4f, b)) * (1 - m_tour);
    }

    static constexpr float tunnel_seconds = 38;
    // New Year, by the clock and time zone of this computer. Seconds until then; below 0: since then
    struct Rocket { float x, y, z, age, kind, power; Color tint, tint2; };
    std::vector<Rocket> m_rockets;
    GLuint m_sparks = 0;
    double m_until = 1e9;
    float m_asked = 1e9f, m_next_rocket = 0;
    int m_new_year = 2027;
    std::minstd_rand m_luck{2027};
    float luck() { return float(m_luck() - 1) / float(std::minstd_rand::max()); }
    static constexpr float party = 3600;    // so long there are fireworks
    static constexpr int spark_count = 320, spark_trail = 7;
    float m_rest = 0;                       // where it will stand still
    GLuint m_rain_letters = 0;
    std::vector<GLsizei> m_rain_ends;       // of each letter
    /** How fast: slowly in, then fast, and slower and slower until it is there */
    float zooming(float t, float zoom_) const {
        const float free_ = 0.35f + 3.3f * smooth(0.8f, 3.6f, t) * (1 - smooth(5.0f, 11.5f, t));
        return mix(free_, 0.9f * (m_rest - zoom_), smooth(8.0f, 9.5f, t));
    }
    void fly() {
        if( m_tunnel > tunnel_seconds ) {
            m_tunnel = 0;
            // Between two rings, where one that is free would be after some seconds
            float to = 0;
            for(int k = 0; k < 540; ++k) { to += (0.35f + 3.3f * smooth(0.8f, 3.6f, float(k) / 60) * (1 - smooth(5.0f, 11.5f, float(k) / 60))) / 60; }
            m_rest = std::floor(to + 1.4f) + 0.5f;
            m_zoom = 0;
        }
    }
    /** How much of the picture is the tunnel */
    float tunnelling() const { return smooth(0, 1.3f, m_tunnel) * (1 - smooth(9.0f, 12.0f, m_tunnel)) * (1 - m_tour); }
    /** How much the hills are there, on which its words come to rest */
    float hills() const { return smooth(7.0f, 9.0f, m_tunnel) * (1 - smooth(tunnel_seconds - 5, tunnel_seconds - 0.5f, m_tunnel)) * (1 - m_tour); }
    /** How high they are: they grow with what falls on them. */
    float growth() const { return hills() * mix(0.28f, 1.0f, smooth(10.5f, 17.5f, m_tunnel)); }
    /** How much one is not at the pond */
    float away() const { return std::max(tunnelling(), smooth(0, 0.5f, hills())); }

    /** A drop, whose wave shows what is behind all this. */
    void let_fall() {
        m_drop = -0.9f;
        ++m_drops;
        m_drop_x = 0.95f * std::sin(m_time * 1.7f);
        m_drop_z = 1.55f + 0.35f * std::cos(m_time);
    }
    //
    // gamp's web page
    //

    struct Link { float x, y, size, seen; const char* to; float align; };
    Link link() const {
        const auto shown = [this](float from, float until) { return smooth(from, from + 1, m_intro) * (1 - smooth(until, until + 0.8f, m_intro)) * (1 - m_tour); };
        if( m_tour > 0.9f ) {
            const Moment& m = moments[std::clamp(int(std::lround(m_shown[history])), 0, moment_count - 1)];
            const bool there = history == m_page && m.link;
            return {-1.5f, -0.19f, 0.050f, there ? smooth(0.2f, 0.8f, m_page_time) * std::max(0.0f, 1 - 2 * std::abs(m_shown[history] - std::round(m_shown[history]))) : 0, m.link ? m.link : web_page, 0};
        }
        if( m_intro < intro_jogamp + 0.8f ) { return {0, -0.70f, 0.052f, shown(13.6f, intro_jogamp), web_page, 0.5f}; }
        if( m_intro < intro_curves + 0.4f ) { return {0, -0.75f, 0.058f, shown(intro_jogamp + 2, intro_curves - 0.4f), "https://jogamp.org/", 0.5f}; }
        if( m_intro < intro_leaves ) { return {0, -0.70f, 0.046f, shown(intro_curves + 2.2f, intro_from - 0.4f), paper, 0.5f}; }
        return {1.5f, 0.90f, 0.046f, smooth(0, 1, m_hint) * smooth(intro_leaves + 0.5f, intro_leaves + 2, m_intro) * (1 - m_tour), web_page, 1};
    }
    bool on_link(float x, float y) {
        const Link l = link();
        const float width = text(l.to, false).width * l.size, left = l.x - l.align * width, room = 0.03f;
        return browsing() && l.seen > 0.3f && x > left - room && x < left + width + room && y > l.y - room && y < l.y + l.size + room;
    }
    void draw_link() {
        Link l = link();
        l.seen *= 1 - away();
        write(l.to, l.x, l.y, l.size, l.align, m_on_link && m_near < 0 && !m_thanked ? white : teal, 0.95f * l.seen);
        if( m_on_link && m_near < 0 && !m_thanked ) {
            const float width = text(l.to, false).width * l.size;
            for(int i = 0; i <= 100; ++i) { draw(m_disc, l.x - l.align * width + width * float(i) / 100, l.y - 0.014f, 0.0022f, 0, white, l.seen); }
        }
    }
    /** On a console there is no browser: there it is an address to read. */
    static bool browsing() { return strcmp(SDL_GetCurrentVideoDriver(), "KMSDRM") != 0; }
    void open_page(const char* page_) {
        if( browsing() ) {
            // The browser would be behind it.
            if( SDL_Window* const w = SDL_GetWindowFromID(1); w && ( SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN ) ) {
                SDL_SetWindowFullscreen(w, 0);
            }
            if( SDL_OpenURL(page_) != 0 ) {
                fprintf(stderr, "%s: %s\n", page_, SDL_GetError());
            }
        }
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
        if( at(5.68f) ) { fly(); }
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
        watch_memory(dt);
        midnight(dt);
        m_sound = std::max(0.0f, m_sound - dt);
        m_page_time += dt;
        m_intro += dt;
        const bool introducing = m_intro < intro_leaves;
        if( !introducing ) {
            m_hint = std::max(0.0f, m_hint - dt);
        }
        m_tour += std::clamp(( m_touring ? 1.0f : 0.0f ) - m_tour, -dt / 1.5f, dt / 1.5f);
        m_tunnel += dt;
        const bool flying = m_tunnel < tunnel_seconds - 1.5f;
        m_zoom += dt * zooming(m_tunnel, m_zoom);
        if( !m_touring && !introducing && !flying ) {
            m_story += dt;
        }
        for(int i = 0; i < pages; ++i) {
            m_shown[i] += (m_knob[i] - m_shown[i]) * (1 - std::exp(-dt * 6));
        }
        for(Ripple& r : m_ripples) { r.age += dt; }
        std::erase_if(m_ripples, [](const Ripple& r) { return r.age > 7; });
        const float b = verse_at(m_story);
        if( !m_touring && !introducing && !flying ) {
            events(verse_at(std::max(0.0f, m_story - dt)), b);
        }
        for(float* age : {&m_drop, &m_comet, &m_cranes, &m_wind}) { *age += dt; }
        if( m_drop >= 0 && m_drop < dt * 1.01f ) {
            m_ripples.push_back({m_drop_x, m_drop_z, 0, 1.4f});
            ++m_music.drops;
        }
        // It stays open while one looks inside.
        const float inside = visionary() ? smooth(4.05f, 4.35f, b) * (1 - smooth(4.9f, 5.12f, b)) : 0;
        m_in = mix(std::max(breath(b), inside), breath(m_time / breath_seconds), smooth(0.3f, 0.7f, m_tour));
        // A dance that begins fast, and slows down until 2027 stands still. They part in the tenth breath.
        m_dance += std::clamp(( m_touring ? 0 : m_intro < intro_seconds ? smooth(0.2f, 1.2f, m_intro) * (1 - smooth(3.2f, 5, m_intro)) : smooth(5.70f, 6.05f, b) * (1 - smooth(6.70f, 7.0f, b)) ) - m_dance, -dt, dt);
        m_whirl += dt * mix(0.35f, 2.9f, std::max(smooth(5.6f, 6.05f, b) * (1 - smooth(6.10f, 6.75f, b)), 1 - smooth(1, 4.5f, m_intro)));
        const float goal = smooth(6.42f, 6.97f, b) * (1 - smooth(9.30f, 9.95f, b));
        const float shown = m_tour > 0.5f ? together == m_page ? m_shown[together] / page_texts[together].last : 0 : goal;
        m_gather += std::clamp(shown - m_gather, -dt / 2, dt / 2);
        if( m_touring && thanks == m_page ) {
            m_scroll += dt * 0.105f;
            if( m_cranes > 34 ) {
                m_cranes = 0;
            }
        }
        m_past += std::clamp(( m_touring && ( history == m_page || thanks == m_page ) ? 1.0f : 0.0f ) - m_past, -dt / 1.2f, dt / 1.2f);
        m_beside += std::clamp(( m_tour > 0 ? 1.0f : 0.0f ) - m_beside, -dt / 2, dt / 2);
        if( !m_handled ) {
            m_handles[1][0] = 0.62f + 0.35f * std::sin(m_time * 0.4f);
            m_handles[1][1] = 0.35f + 0.27f * std::cos(m_time * 0.53f);
        }
        m_music.verse = b;
        if( introducing ) {
            // It rises to the letters, and rests at the name of who made it.
            m_music.verse = m_intro < 2.4f ? 6.1f : m_intro < 4.9f ? 6.6f : m_intro < 8.4f ? 7.1f : m_intro < 11.9f ? 7.6f : m_intro < 14.8f ? 8.1f : m_intro < intro_jogamp ? 8.6f : m_intro < intro_jogamp + 4 ? 4.1f : m_intro < intro_curves ? 4.6f : m_intro < intro_curves + 4 ? 7.1f : m_intro < intro_from ? 8.1f : m_intro < intro_from + 6 ? 9.1f : 8.6f;
            for(; m_unfolded < 4 && m_intro > unfolds(m_unfolded); ++m_unfolded) { ++m_music.touches; }
        }
        m_music.breath = std::max(m_in, 0.8f * tunnelling());
        m_music.rain = raining();
        m_music.crickets = level(1) * (1 - smooth(0.1f, 0.6f, m_gather)) * (1 - raining());
        // A dance and a shooting star wake one up.
        m_music.awake = m_touring ? 0 : introducing ? smooth(0, 1, m_intro) * (1 - smooth(3.2f, 5.5f, m_intro)) : std::max(smooth(5.55f, 6.0f, b) * (1 - smooth(6.25f, 6.85f, b)), 0.3f * smooth(0, 0.4f, m_comet) * (1 - smooth(0.6f, 3, m_comet)));
        if( flying && !m_touring ) {
            m_music.awake = smooth(0.5f, 3, m_tunnel) * (1 - smooth(6, 11, m_tunnel));
            m_music.verse = m_tunnel < 3 ? 5.6f : m_tunnel < 6.5f ? 6.1f : m_tunnel < 9.5f ? 6.6f : m_tunnel < 16 ? 7.1f : m_tunnel < 23 ? 8.1f : 8.6f;
        }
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
        const float cs = size * std::cos(angle), sn = size * std::sin(angle);
        draw_by(m, x, y, cs, sn, -sn, cs, c, alpha, light, xray, mode, tips);
    }
    /** With any axes, as when something is seen from the side */
    void draw_by(const Mesh& m, float x, float y, float ax, float ay, float bx, float by, Color c, float alpha, float light = 0, float xray = 0, GLenum mode = GL_TRIANGLES, float tips = 0) {
        glUniform4f(m_curve["axes"], ax, ay, bx, by);
        glUniform2f(m_curve["place"], x, y);
        glUniform4f(m_curve["color"], c.r * alpha, c.g * alpha, c.b * alpha, alpha * (1 - light));
        glUniform1f(m_curve["xray"], xray);
        glUniform1f(m_curve["tips"], tips);
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(mode, 0, m.count);
    }
    /** Puts it together: its triangles come flying, each from somewhere, and at 1 all are in their places. */
    void assemble(const Pieces& p, float x, float y, float size, Color c, float alpha, float k) {
        if( k >= 1 || alpha <= 0.002f || k <= 0 ) {
            draw(p.whole, x, y, size, 0, c, k > 0 ? alpha : 0);
            return;
        }
        static std::vector<Point> moved;
        moved = p.points;
        for(size_t i = 0; i + 2 < moved.size(); i += 3) {
            const float n = float(i / 3), own = std::fmod(n * 0.61803f, 1.0f), other = std::fmod(n * 0.75488f + 0.2f, 1.0f);
            const float there = smooth(own * 0.62f, own * 0.62f + 0.38f, k), away = 1 - there, turn = away * (other - 0.5f) * 9;
            Point* const t = &moved[i];
            const float mx = (t[0].x + t[1].x + t[2].x) / 3, my = (t[0].y + t[1].y + t[2].y) / 3, a = 2 * pi * other + away * 2.2f, far = away * (0.7f + 1.6f * own) / size * 0.55f;
            // Small ones are seen as well, on their way.
            const float cs = std::cos(turn) * (1 + 1.2f * away * there * 4), sn = std::sin(turn) * (1 + 1.2f * away * there * 4);
            for(int q = 0; q < 3; ++q) {
                const float dx = t[q].x - mx, dy = t[q].y - my;
                t[q].x = mx + dx * cs - dy * sn + far * std::cos(a);
                t[q].y = my + dx * sn + dy * cs + far * std::sin(a);
            }
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_moving);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(moved.size() * sizeof(Point)), moved.data(), GL_STREAM_DRAW);
        Mesh m;
        m.buffer = m_moving;
        m.count = GLsizei(moved.size());
        draw(m, x, y, size, 0, c, alpha * smooth(0, 0.25f, k));
    }
    void jogamp(float x, float y, float size, float alpha, float k) {
        assemble(m_jogamp[0], x, y, size, {0.90f, 0.94f, 1}, alpha, k);
        assemble(m_jogamp[1], x, y, size, {1, 0.36f, 0.50f}, alpha, k);
    }
    /** Dark on a light card, as it is made for that */
    void jausoft(float x, float y, float size, float alpha, float k) {
        draw(m_card, x - 0.58f * size, y - 0.55f * size, size, 0, {0.95f, 0.96f, 1}, alpha * smooth(0, 0.6f, k) * 0.94f);
        assemble(m_jausoft[0], x, y, size, {0.624f, 0.643f, 0.788f}, alpha, k);
        assemble(m_jausoft[1], x, y, size, {0.004f, 0.004f, 0.30f}, alpha, k);
        assemble(m_jausoft[2], x, y, size, {0.02f, 0.02f, 0.05f}, alpha, k);
    }

    /** At its left end, or by align at its middle (0.5) or right end (1). */
    void write(const std::string& s, float x, float y, float size, float align, Color c, float alpha, bool wide = false) {
        if( alpha > 0.002f && !s.empty() ) {
            const Mesh& m = text(s, wide);
            draw(m, x - align * m.width * size, y, size, 0, c, alpha, 0, m_bare);
        }
    }
    /** A key and what it does. Its border shows that it can be clicked, too. */
    struct Cap { const char* key; std::string what; VKeyCode code; };
    static constexpr float cap_height = 0.074f;
    void box(float x, float y, float width, float height, float alpha, bool strong) {
        auto& [area, edge] = m_boxes[{int(std::lround(width * 1000)), int(std::lround(height * 1000))}];
        if( !area.count ) {
            constexpr float line = 0.0036f;
            const float corner = std::min(0.018f, height / 3);
            area = filled({fine(rounded(width, height, corner, false), 3)});
            edge = filled({fine(rounded(width, height, corner, false), 3), fine(inset(width, height, corner, line), 3)});
        }
        draw(area, x, y, 1, 0, strong ? teal : Color{0.02f, 0.03f, 0.09f}, alpha * ( strong ? 0.35f : 0.45f ));
        draw(edge, x, y, 1, 0, strong ? white : teal, alpha * 0.9f);
    }
    bool pointed(float x, float y, float width, float height) const { return m_mouse_x > x && m_mouse_x < x + width && m_mouse_y > y && m_mouse_y < y + height; }
    /** A row of them, about the middle */
    void caps(const std::vector<Cap>& row, float y, float alpha) {
        if( alpha <= 0.002f ) {
            return;
        }
        constexpr float size = 0.046f, room = 0.020f, gap = 0.055f;
        const auto cap_width = [&](const Cap& c) { return std::max(cap_height, text(c.key, false).width * size + 0.044f); };
        float all = -gap;
        for(const Cap& c : row) { all += cap_width(c) + ( c.what.empty() ? 0.0f : room + text(c.what, false).width * size ) + ( c.what.empty() ? room : gap ); }
        float x = -all / 2;
        for(const Cap& c : row) {
            const float width = cap_width(c), said = c.what.empty() ? 0 : room + text(c.what, false).width * size, low = y - 0.021f;
            const bool over = pointed(x, low, width + said, cap_height);
            box(x, low, width, cap_height, alpha, over);
            write(c.key, x + width / 2, y, size, 0.5f, over ? white : gold, alpha);
            write(c.what, x + width + room, y, size, 0, white, alpha * ( over ? 1.0f : 0.8f ));
            if( alpha > 0.3f ) {
                m_buttons.push_back({x, low, width + said, cap_height, c.code});
            }
            x += width + said + ( c.what.empty() ? room : gap );
        }
    }
    //
    // Memories: pictures of the history. In a page some of them are films
    //
    static constexpr float memory_x = 1.07f, memory_y = 0.28f, memory_wide = 0.40f, memory_high = 0.30f;
    int memory() const {
        const int i = std::clamp(int(std::lround(m_shown[history])), 0, moment_count - 1);
        return m_touring && history == m_page && m_tour > 0.9f && moments[i].picture && std::abs(m_shown[history] - float(i)) < 0.2f ? i : -1;
    }
    bool on_memory(float x, float y) const {
        const float dx = (x - memory_x) / memory_wide, dy = (y - memory_y) / memory_high;
        return memory() >= 0 && dx * dx + dy * dy < 1;
    }
#if defined(__EMSCRIPTEN__)
    /** What a click does. In a page that knows it is a film that is played there, or a program that runs there. */
    enum Showing { elsewhere, plays, runs };
    static Showing showing(const Moment& m) {
        static std::map<const char*, int> known;
        if( !m.film ) {
            return elsewhere;
        }
        const auto i = known.find(m.film);
        return Showing(i != known.end() ? i->second : known[m.film] = emscripten_run_script_int(( std::string("window.memory ? memory.kind('") + m.film + "') : 0" ).c_str()));
    }
#else
    enum Showing { elsewhere, plays, runs };
    static constexpr Showing showing(const Moment&) { return elsewhere; }
#endif
    /** Shows its film: in the page, or else in a browser. Without a film it opens what tells more. */
    void open_memory(int i) {
        const Moment& m = moments[i];
        if( elsewhere == showing(m) ) {
            if( browsing() && ( m.film || m.link ) ) {
                open_page(m.film ? m.film : m.link);
            }
            return;
        }
#if defined(__EMSCRIPTEN__)
        m_film = i;
        // One hears the film, not both.
        m_film_music = m_music.on();
        if( m_film_music ) {
            m_music.turn();
        }
        emscripten_run_script(( std::string("memory.open('") + m.film + "')" ).c_str());
#endif
    }
    void close_memory() {
        if( m_film < 0 ) {
            return;
        }
        m_film = -1;
        if( m_film_music && !m_music.on() ) {
            m_music.turn();
        }
#if defined(__EMSCRIPTEN__)
        emscripten_run_script("memory.close()");
#endif
    }
    void watch_memory(float dt) {
#if defined(__EMSCRIPTEN__)
        // Somebody has closed it in the page, or went on.
        if( m_film >= 0 && ( memory() != m_film || emscripten_run_script_int("memory.playing ? 1 : 0") == 0 ) ) {
            close_memory();
        }
#endif
        m_playing += std::clamp(( m_film >= 0 ? 1.0f : 0.0f ) - m_playing, -dt * 2, dt * 2);
    }
    void bubble(int i, float x, float y, float wide, float high, float alpha, float over) {
        Memory& m = m_memories[i];
        if( !m.read ) {
            m.read = true;
            int w = 0, h = 0;
            const std::vector<unsigned char> pixels = read_qoi(gamp::resolve_asset(std::string("demos/images/newyear2027/") + moments[i].picture + ".qoi"), w, h);
            if( !pixels.empty() ) {
                glGenTextures(1, &m.texture);
                glBindTexture(GL_TEXTURE_2D, m.texture);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                for(const GLenum name : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) { glTexParameteri(GL_TEXTURE_2D, name, GL_LINEAR); }
                for(const GLenum name : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) { glTexParameteri(GL_TEXTURE_2D, name, GL_CLAMP_TO_EDGE); }
            }
        }
        if( !m.texture || alpha <= 0.002f ) {
            return;
        }
        use(m_bubble);
        glBindTexture(GL_TEXTURE_2D, m.texture);
        m_bubble.set("where", x, y, wide, high);
        m_bubble.set("time", m_time + float(i));
        m_bubble.set("alpha", alpha);
        m_bubble.set("over", over);
        m_bubble.set("soft", 2.0f / std::max(4.0f, high * m_unit));
        square();
        use(m_curve);
    }
    void memories(float a, float v) {
        // Each waits above its year, and comes when it is its turn.
        int great = -1;
        for(int i = 0; i < moment_count; ++i) {
            if( !moments[i].picture ) {
                continue;
            }
            if( std::abs(v - float(i)) < 0.98f && ( great < 0 || std::abs(v - float(i)) < std::abs(v - float(great)) ) ) {
                great = i;
            }
        }
        for(int turn = 0; turn < 2; ++turn) {
            for(int i = 0; i < moment_count; ++i) {
                if( !moments[i].picture || ( i == great ) != ( 1 == turn ) ) {
                    continue;
                }
                const float at = moment_place(i), k = smooth(0, 1, std::max(0.0f, 1 - std::abs(v - float(i)))), own = m_time * 0.8f + float(i) * 1.7f, over = m_over_memory && i == great ? 1.0f : 0.0f;
                const float low = wave_at(at) + 0.095f + 0.008f * std::sin(own);
                bubble(i, mix(at, memory_x, k), mix(low, memory_y + 0.010f * std::sin(own), k) + 0.12f * k * (1 - k), mix(0.036f, memory_wide, k) * (1 + 0.02f * over), mix(0.027f, memory_high, k) * (1 + 0.02f * over),
                       a * mix(0.75f, 1.0f, k) * (1 - 0.92f * m_playing), over);
            }
        }
        if( great >= 0 && moments[great].picture ) {
            const Moment& m = moments[great];
            const float k = a * std::max(0.0f, 1 - 3 * std::abs(v - float(great))) * (1 - m_playing);
            if( m.film ) {
                draw(m_disc, memory_x, memory_y - 0.205f, 0.056f, 0, {0.02f, 0.03f, 0.09f}, 0.80f * k);
                draw(m_play, memory_x, memory_y - 0.205f, 0.060f, 0, m_over_memory ? white : gold, k);
            }
            if( browsing() ) {
                write(!m.film ? "click it for more" : plays == showing(m) ? "click it to play the film" : runs == showing(m) ? "click it, and the program runs" : "click it to see the film in the browser", memory_x, -0.090f, 0.044f, 0.5f, m_over_memory ? white : teal, 0.95f * k);
            }
            write(m.whose, memory_x, -0.145f, 0.034f, 0.5f, white, 0.65f * k);
        }
    }

    /** For the music: seen at the beginning, and whenever the mouse moves */
    void sound_button() {
        const float alpha = smooth(0, 1, m_sound) * smooth(0.3f, 1.2f, m_time), x = 1.18f, y = -0.80f, width = 0.36f, height = 0.092f;
        if( alpha <= 0.002f ) {
            return;
        }
        const bool on = m_music.on(), over = pointed(x, y, width, height);
        box(x, y, width, height, alpha, over);
        draw(m_speaker[on ? 0 : 1], x + 0.052f, y + height / 2, 0.075f, 0, on ? gold : rose, alpha);
        write(on ? "sound on" : "sound off", x + 0.105f, y + 0.030f, 0.050f, 0, white, alpha * 0.95f);
        if( alpha > 0.3f ) {
            m_buttons.push_back({x, y, width, height, VKeyCode::VK_M});
        }
    }
    void speakers() {
        for(int off = 0; off < 2; ++off) {
            std::vector<Point> points;
            triangles({soft({{-0.40f, -0.15f, true}, {-0.22f, -0.15f, true}, {0.02f, -0.36f, true}, {0.02f, 0.36f, true}, {-0.22f, 0.15f, true}, {-0.40f, 0.15f, true}})}, 0, points);
            const auto stroke = [&points](float x0, float y0, float x1, float y1) {
                const float l = std::hypot(x1 - x0, y1 - y0) / 0.032f, dx = (x1 - x0) / l, dy = (y1 - y0) / l;
                for(const auto& [px, py] : {std::pair{x0 + dy, y0 - dx}, {x1 + dy, y1 - dx}, {x1 - dy, y1 + dx}, {x0 + dy, y0 - dx}, {x1 - dy, y1 + dx}, {x0 - dy, y0 + dx}}) { points.push_back({px, py, 0, 0}); }
            };
            if( off ) {
                stroke(0.14f, -0.15f, 0.44f, 0.15f);
                stroke(0.14f, 0.15f, 0.44f, -0.15f);
            } else {
                for(const float far : {0.18f, 0.34f}) {
                    for(int i = 0; i < 10; ++i) {
                        const float a = -0.85f + 0.17f * float(i), b = a + 0.175f;
                        stroke(0.02f + far * std::cos(a), far * std::sin(a), 0.02f + far * std::cos(b), far * std::sin(b));
                    }
                }
            }
            m_speaker[off] = mesh(points);
        }
        m_play = filled({soft({{-0.30f, -0.40f, true}, {0.45f, 0, true}, {-0.30f, 0.40f, true}})});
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
        // Looking within: over the open flower, and down to its heart
        const float within = visionary() ? during(4.02f, 4.40f, 4.85f, 5.5f) * (1 - up) : 0;
        const float down = mix(1, 0.36f, within);
        m_eye[0] = close * std::sin(about);
        m_eye[1] = high;
        m_eye[2] = close * std::cos(about);
        for(const int i : {0, 2}) { m_eye[i] *= down; }
        m_eye[1] = mix(m_eye[1], 1.55f, within);
        float turn = -about, pitch = mix(mix(std::atan2(0.86f + 0.10f * m_gather - high, close), -0.70f, within) + 0.47f * smooth(1.4f, 4.6f, m_intro) * (1 - smooth(intro_leaves - 0.5f, intro_seconds + 1.5f, m_intro)), mix(0.62f, 0.15f, smooth(0, 1, m_past)), up);
        pitch += 0.19f * party_now() * (1 - up) * (1 - hills());
        // Among the hills one stands higher, and farther away.
        if( const float there = smooth(0, 1, hills()); there > 0 ) {
            const float aside = 1.3f * std::sin((m_tunnel - 9) * 0.16f);
            m_eye[0] = mix(m_eye[0], aside, there);
            m_eye[1] = mix(m_eye[1], 5.6f, there);
            m_eye[2] = mix(m_eye[2], 12.6f, there);
            turn = mix(turn, -aside * 0.045f, there);
            pitch = mix(pitch, -0.105f, there);
        }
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
        if( m_past > 0.5f ) {
            // At first all was made of lines. What is real spreads from the middle.
            const float real = smooth(0.10f, 0.42f, years_gone());
            p.set("wave", 0, 0, real < 1 ? 100 : 0, real < 1 ? 32 * real : 0);
        } else {
            p.set("wave", m_drop_x, m_drop_z, drop < 25 ? drop * 1.35f : 0, drop < 25 ? std::max(0.0f, drop - 3.2f) * 1.35f : 0);
        }
        // A shooting star is fast, and its trace takes its time.
        const float way = 1 - std::pow(1 - std::min(1.0f, m_comet / 1.1f), 3.0f), end = smooth(0.35f, 2.6f, m_comet);
        const float side = m_comets % 2 ? 1.0f : -1.0f;
        const auto point = [&](const char* name, float k) {
            const float x = side * mix(-0.52f, 0.36f, k) - 0.05f, y = mix(0.27f, 0.105f, k) + 0.02f * std::sin(k * pi), n = 1 / std::sqrt(x * x + y * y + 1);
            glUniform3f(p[name], x * n, y * n, -n);
        };
        p.set("mist", 0.75f * level(1) * (1 - 0.6f * m_tour));
        p.set("clouds", level(2));
        p.set("rain", raining());
        p.set("dew", std::min(1.0f, 0.4f * level(1) + 0.6f * level(3)));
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
        const float in = m_in, dawn = std::max(0.42f * smooth(20, 30, m_tunnel) * hills(), mix(0.95f * smooth(0.1f, 1, m_gather) * (1 - 0.75f * m_tour), 0.92f * smooth(0.52f, 1, years_gone()), m_past)), world = tunnelling() >= 1 ? 0 : std::max(1 - smooth(0.75f, 1, m_tour), m_past);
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
            hill(in, dawn, -1);
            glEnable(GL_BLEND);
            cranes(in, dawn, -1);
            draw_lights(in, dawn, 0, -1, float(m_below.width) / float(m_width));
            fireworks(in, dawn, -1, float(m_below.width) / float(m_width));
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
        {
            // From the sun, or from the moon
            float x = 0, y = 0;
            const bool day = dawn > 0.35f, before = day ? seen_at(m_eye[0] - 4.5f, m_eye[1] + 4.05f, m_eye[2] - 89.8f, x, y) : seen_at(m_eye[0] + 31.5f, m_eye[1] + 18, m_eye[2] - 82.4f, x, y);
            const float rays = detail().rays * (0.30f + 0.25f * level(1) + 0.55f * level(3)) * std::abs(dawn - 0.35f) * (1 - m_tour) * ( day ? 0.55f : 1.0f );
            glUniform3f(m_screen["source"], x * m_unit / float(m_width) + 0.5f, y * m_unit / float(m_height) + 0.5f, before ? rays : 0);
        }
        m_screen.set("slip", m_drop > 0 ? smooth(0, 0.08f, m_drop) * (1 - smooth(0.12f, 0.75f, m_drop)) : 0);
        glBindTexture(GL_TEXTURE_2D, m_scene.texture);
        square();
        glEnable(GL_BLEND);
        draw_stars(in, dawn, 1, stars, 1);
        fireworks(in, dawn, 1, 1);
        cranes(in, dawn, 1);
        m_triangles = 0;
        if( world > 0 ) {
            hill(in, dawn, 1);
            leaves(in, dawn);
            glDisable(GL_BLEND);
            flowers(in, dawn, 1, 1);
            petals(in, dawn);
            glEnable(GL_BLEND);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);
            dragonflies(in, dawn);
            glDepthMask(GL_TRUE);
            glDisable(GL_DEPTH_TEST);
        }
        const bool formula = compiler == m_page && m_flow && m_tour > 0;
        if( tunnelling() < 1 ) {
            draw_lights(in, dawn, formula ? smooth(0.3f, 1.8f, m_page_time) * smooth(0.4f, 1, m_tour) : 0, 1, 1);
        }

        use(m_curve);
        const float calm = (1 - m_tour) * smooth(intro_leaves, intro_leaves + 1.5f, m_intro) * (1 - away()) * (1 - announced());
        temple(dawn, calm);
        tunnel();
        rain_in_the_air();
        // For what is written over it
        draw(m_square, 0, 0, 9, 0, {0.01f, 0.015f, 0.05f}, 0.42f * m_past);
        intro();
        draw_link();
        if( calm > 0 ) {
            greeting(calm);
            monk(dawn, calm);
            hints(dawn, calm);
        }
        drop();
        if( m_tour > 0 ) {
            const float a = smooth(0.35f, 1, m_tour);
            page(m_page, a * smooth(0, 0.7f, m_page_time), in);
            frame(a);
        }
        const float hint = smooth(0, 2, m_hint) * calm * smooth(1, 4, m_time);
        caps({{"H", "history", VKeyCode::VK_H}, {"D", "what it really is", VKeyCode::VK_D}, {"T", "tunnel", VKeyCode::VK_T}, {"M", "music", VKeyCode::VK_M},
              {"F", "whole display", VKeyCode::VK_F}, {"G", "greetings", VKeyCode::VK_G}, {"I", "intro", VKeyCode::VK_I}}, -0.93f, hint);
        count_down();
        sound_button();
    }

    void sheets(Program& p) { sheets(p, m_sheet_mesh); }
    static void sheets(const Program& p, const Mesh& m) {
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glUseProgram(p.id);
    }

    void flowers(float in, float dawn, float mirror, float alpha) {
        glEnable(GL_DEPTH_TEST);
        // One that breathes, and two that have not opened yet
        flower_at(0, 0, 1, 0, in, dawn, mirror, alpha, false);
        flower_at(-2.55f, -2.6f, 0.62f, 1.3f, 0.10f + 0.12f * in, dawn, mirror, alpha, true);
        flower_at(3.05f, -4.0f, 0.70f, 2.7f, 0.30f + 0.25f * in, dawn, mirror, alpha, true);
        // They come up out of the water, each in its time, and a cycle later they open.
        static constexpr float more[][4] = {{-1.30f, -4.1f, 0.50f, 0.4f}, {1.45f, -5.6f, 0.62f, 1.9f}, {-4.1f, -5.0f, 0.66f, 3.3f}, {4.9f, -6.6f, 0.75f, 4.6f}, {-1.75f, 1.05f, 0.36f, 5.5f}, {2.05f, 0.95f, 0.30f, 2.2f}};
        for(size_t i = 0; i < size_t(hills() > 0 ? std::min(detail().flowers, 6) : detail().flowers); ++i) {
            // And if there is power for it, a lake of them, farther and farther out
            const float n = float(i), away = 6.5f + 0.75f * n + 1.5f * std::fmod(n * 0.75488f, 1.0f);
            const float far_one[4] = {( std::fmod(n * 0.61803f, 1.0f) * 2 - 1 ) * away * 0.62f, -away, 0.55f + 0.30f * std::fmod(n * 0.56984f, 1.0f), n * 1.7f};
            const float* const f = i < std::size(more) ? more[i] : far_one;
            const float k = std::clamp(level(1) * 2.2f - 0.20f * std::min(float(i), 5.0f), 0.0f, 1.0f);
            if( k > 0 ) {
                flower_at(f[0], f[1], f[2] * smooth(0, 1, k), f[3], 0.05f * in + level(2) * (0.35f + 0.60f * breath(verse_at(m_story) - 0.05f * float(i))), dawn, mirror, alpha, true);
            }
        }
        if( const float k = level(2); k > 0 ) {
            use(m_solid, in, dawn, mirror, alpha);
            m_solid.set("place", 0, 0, 1, 0);
            m_solid.set("grown", k);
            m_solid.set("lamp_lit", 0);
            glBindBuffer(GL_ARRAY_BUFFER, m_reeds);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<const void*>(4 * sizeof(float)));  // NOLINT
            glDrawArrays(GL_TRIANGLES, 0, m_reed_count);
            glDisableVertexAttribArray(1);
        }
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
        const Mesh& petal_ = small ? m_sheet_small : m_sheet_mesh;
        sheets(m_sheet, petal_);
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
                glDrawArrays(GL_TRIANGLES, 0, petal_.count);
                m_triangles += petal_.count / 3;
            }
        }
        if( small ) {
            return;
        }
        use(m_solid, in, dawn, mirror, alpha);
        m_solid.set("place", x, z, size, 0);
        m_solid.set("grown", 1);
        m_solid.set("lamp_lit", 1);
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
        if( t > 26 || ( m_tour > 0.9f && thanks != m_page ) ) {
            return;
        }
        use(m_bird, in, dawn, mirror, smooth(0, 2, t) * (1 - smooth(22, 26, t)) * ( thanks == m_page ? 1 : 1 - m_tour ));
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

    void dragonfly() {
        std::vector<Point> points;
        for(const float side : {-1.0f, 1.0f}) {
            for(const float root : {0.16f, 0.02f}) {
                const float back = root > 0.1f ? 0.16f : -0.20f;
                const auto wing = [&](int i, bool hind) {
                    const float w = float(i) / 9, chord = 0.085f * std::sqrt(std::max(0.0f, std::sin(pi * std::pow(w, 0.72f)))) + 0.006f;
                    return Point{side * (0.02f + 0.68f * w), root + back * w + ( hind ? -chord : chord ), 0.02f + w, 0.02f};
                };
                for(int i = 0; i < 9; ++i) { for(const Point& p : {wing(i, false), wing(i + 1, false), wing(i, true), wing(i, true), wing(i + 1, false), wing(i + 1, true)}) { points.push_back(p); } }
            }
        }
        const float body[][2] = {{0.34f, 0}, {0.32f, 0.045f}, {0.25f, 0.050f}, {0.21f, 0.022f}, {0.14f, 0.052f}, {-0.02f, 0.048f}, {-0.12f, 0.022f}, {-0.70f, 0.015f}, {-0.76f, 0.022f}, {-0.80f, 0}};
        for(size_t i = 0; i + 1 < std::size(body); ++i) {
            const float *p = body[i], *q = body[i + 1];
            for(const Point& c : {Point{-p[1], p[0], 0, 0}, Point{p[1], p[0], 0, 0}, Point{-q[1], q[0], 0, 0}, Point{-q[1], q[0], 0, 0}, Point{p[1], p[0], 0, 0}, Point{q[1], q[0], 0, 0},
                                 Point{0, p[0], 0, -p[1]}, Point{0, p[0], 0, p[1]}, Point{0, q[0], 0, -q[1]}, Point{0, q[0], 0, -q[1]}, Point{0, p[0], 0, p[1]}, Point{0, q[0], 0, q[1]}}) { points.push_back(c); }
        }
        m_dragonfly = mesh(points);
    }
    /** They stand in the air, and in an instant they are elsewhere. */
    void dragonflies(float in, float dawn) {
        const float there = level(1) * (1 - m_tour) * (1 - raining());
        if( there <= 0 ) {
            return;
        }
        use(m_fly, in, dawn, 1, there);
        glBindBuffer(GL_ARRAY_BUFFER, m_dragonfly.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        for(int i = 0; i < detail().flies; ++i) {
            const float beat = m_time / (3.1f + 0.7f * float(i)) + float(i) * 0.4f, k = std::floor(beat), go = smooth(0, 0.13f, beat - k);
            const auto stay = [i](float n, int axis) {
                const float u = std::fmod(( n + 7 * float(i) ) * ( axis == 0 ? 0.61803f : axis == 1 ? 0.75488f : 0.56984f ), 1.0f);
                // Each fourth time it sits down on a petal.
                if( int(n) % 4 == i ) { return axis == 0 ? 0.52f - 0.95f * float(i % 2) : axis == 1 ? 0.92f : 0.42f; }
                return axis == 0 ? -1.7f + 3.4f * u : axis == 1 ? 0.65f + 0.85f * u : -0.9f + 2.2f * u;
            };
            float at[3], way[3];
            for(int a = 0; a < 3; ++a) { at[a] = mix(stay(k, a), stay(k + 1, a), go), way[a] = stay(k + 1, a) - stay(k, a); }
            const bool sits = int(k + 1) % 4 == i && go >= 1;
            const float look_ = std::atan2(way[2], way[0]) + 0.3f * std::sin(m_time * 0.7f + float(i));
            m_fly.set("place", at[0] + ( sits ? 0 : 0.02f * std::sin(m_time * 5.1f + float(i)) ), at[1] + ( sits ? 0 : 0.025f * std::sin(m_time * 3.7f + float(i) * 2) ), at[2], 0.21f);
            m_fly.set("beat", sits ? 0.4f : m_time * 61, sits ? 0.10f : 0.34f, std::cos(look_), std::sin(look_));
            glDrawArrays(GL_TRIANGLES, 0, m_dragonfly.count);
        }
    }

    /** At both sides, near by */
    void reeds() {
        std::vector<float> data;
        std::minstd_rand random(11);
        const auto any = [&random] { return float(random() - 1) / float(std::minstd_rand::max()); };
        for(int i = 0; i < 120; ++i) {
            const float side = i % 2 ? 1.0f : -1.0f, away = any(), x = side * (1.62f + 0.20f * away + 1.5f * any()), z = 1.55f - 2.3f * away, high = 0.7f + 1.25f * any(), lean = side * 0.10f + 0.55f * (any() - 0.5f);
            const bool cattail = i % 11 < 2;
            const float thick = cattail ? 0.008f : 0.011f + 0.010f * any(), light = 0.30f + 0.55f * any(), yellow = 0.05f + 0.30f * any();
            const auto at = [&](float t, float edge) {
                const float w = cattail ? ( t > 0.80f && t < 0.97f ? 0.026f : 0.006f ) : thick * (1 - t * t);
                const bool head = cattail && t > 0.80f && t < 0.97f;
                data.insert(data.end(), {x + lean * high * t * t + edge * w, high * t * (1 - ( cattail ? 0 : 0.12f * std::abs(lean) * t )), z, 5.5f * t * t, head ? 0.32f : light * (0.35f + 0.65f * t), head ? 0.85f : yellow});
            };
            constexpr int parts = 14;
            for(int k = 0; k < parts; ++k) {
                const float a = float(k) / parts, b = float(k + 1) / parts;
                at(a, -1); at(a, 1); at(b, -1); at(b, -1); at(a, 1); at(b, 1);
            }
        }
        m_reed_count = GLsizei(data.size() / 6);
        glGenBuffers(1, &m_reeds);
        glBindBuffer(GL_ARRAY_BUFFER, m_reeds);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
    }

    /** Rain that falls, with the curve program in use */
    void rain_in_the_air() {
        const float much = raining();
        if( much <= 0 ) {
            return;
        }
        const float w = float(m_width) / m_unit / 2;
        for(int i = 0; i < 110; ++i) {
            const float own = std::fmod(float(i) * 0.61803f, 1.0f), near = std::fmod(float(i) * 0.75488f, 1.0f), fall = std::fmod(m_time * (0.75f + 0.75f * near) + own * 7, 1.0f);
            draw(m_streak, -w + 2 * w * std::fmod(own * 13 + 0.03f * fall, 1.0f), 1.15f - 2.3f * fall, 0.45f + 0.9f * near, 0.03f, {0.72f, 0.82f, 0.95f}, much * (0.05f + 0.13f * near), 0.5f);
        }
    }

    /** A letter of the line that has curves, another one for each ring */
    static int curved(std::string_view line, int n) {
        const int size = int(line.size()), first = ( ( n * 7 ) % size + size ) % size;
        for(int i = 0; i < size; ++i) {
            const int at = ( first + i ) % size;
            if( strchr("GOSCURBDP", line[size_t(at)]) ) { return at; }
        }
        return first;
    }
    const Mesh& glyph(char c) {
        const std::string one(1, c);
        return text(one, false);
    }
    /**
     * A tunnel that bends as a torus does. Each ring of letters is half the size of the one before, and they never end.
     * When it comes to rest, six of the rings come out of it: as words on the hills about the lake.
     */
    void tunnel() {
        const float dark = tunnelling(), out = smooth(8.2f, 12.6f, m_tunnel), leave = smooth(tunnel_seconds - 6.5f, tunnel_seconds - 3.5f, m_tunnel);
        const float there = std::max(dark, out * (1 - leave) * (1 - m_tour)) * smooth(0, 1.3f, m_tunnel);
        if( there <= 0 || m_tunnel > tunnel_seconds ) {
            return;
        }
        draw(m_square, 0, 0, 9, 0, {0.006f, 0.008f, 0.035f}, dark);
        static constexpr const char* words[] = {"ONE CURVE AT ANY SIZE", "BREATHE IN  BREATHE OUT", "FREEDOM FOR ANY PURPOSE", "JOGAMP * GAMP * OPENJFX", "THE ANSWER IS WITHIN", "FOR ALL FORMS OF AWARENESS"};
        static constexpr const char* projects[] = {"PROCESSING * GEPHI * LIBGDX * ", "JMONKEY3 * ARDOR3D * JAVA3D * ", "NASA WORLDWIND * SCILAB * ", "JAAMSIM * GEOGEBRA * JAKE2 * ", "NIFTY GUI * BIOJAVA * GLG2D * ", "JSPATIAL * FROG * DYN4J * ", "JZY3D * JREALITY * C3D * ", "JAMVM * CACAO * AVIAN * DALVIK * ", "JRUBY * JYTHON * SCALA * ", "ICEDTEA * HOTSPOT * NEWT * "};
        static constexpr Color colors[] = {teal, gold, rose, violet};
        const float half_width = float(m_width) / m_unit / 2, half_height = float(m_height) / m_unit / 2;
        // Where it leads to: a light that is always as far away
        const float bend = m_time * 0.37f, deep_x = 0.55f * std::sin(bend), deep_y = 0.30f * std::cos(bend * 1.3f);
        const int glows = m_detail > 2 ? 40 : 16;
        for(int g = 1; dark > 0 && g <= glows; ++g) {
            const float k = float(g) / float(glows);
            draw(m_disc, deep_x, deep_y, 1.9f * k * k * k + 0.004f, 0, mix(Color{1, 0.86f, 0.62f}, Color{0.30f, 0.35f, 0.95f}, k), 2.2f / float(glows) * (1 - 0.72f * k) * dark, 1);
        }
        m_bare = smooth(0.2f, 1.0f, m_drop) * (1 - smooth(3.6f, 4.8f, m_drop));
        const int nearest = int(std::floor(m_zoom)) - 6;
        for(int n = nearest + 6 + 10; n >= nearest; --n) {
            const float scale = std::exp2(m_zoom - float(n)) * 0.62f;
            const int kind = ( ( n % 6 ) + 6 ) % 6;
            // It is written as often as there is room, and one of them goes to the hills.
            // The last six are for the hills. Before them come those who built with JogAmp.
            const bool last_ones = n >= int(m_rest) - 1 && n <= int(m_rest) + 4;
            const std::string_view word(last_ones ? words[kind] : projects[size_t(n + 1000) % std::size(projects)]);
            const std::string line = last_ones ? std::string(word) + "  " + std::string(word) + "  " : std::string(word);
            const int letters = last_ones ? int(word.size()) + 2 : 0, all = int(line.size());
            const float step = 2 * pi / float(all), size = 1.45f * step * 0.62f * scale;
            const float spin = float(n) * 0.9f + ( n % 2 ? 0.16f : -0.16f ) * std::min(m_time, m_time - std::max(0.0f, m_tunnel - 12));
            const float row = float(n) - m_zoom + 1.75f;       // of the hills, from the shore
            const bool goes = last_ones;
            // The far ones follow the bend. When one is near, the way leads through one of its letters.
            const float far = 1 / (1 + 5 * scale), pass = smooth(0.7f, 5, scale), to = spin - step * float(curved(line, n));
            const float x0 = deep_x * far * 1.15f - pass * scale * std::cos(to), y0 = deep_y * far * 1.15f - pass * scale * std::sin(to);
            const float seen = dark * std::min(1.0f, scale * 150) * (1 - smooth(9, 34, scale));
            if( seen <= 0.002f && !( goes && there > 0 ) ) {
                continue;
            }
            const Color bright = mix(colors[( ( n % 4 ) + 4 ) % 4], white, 0.25f);
            const Color c = mix(bright, {0.10f, 0.13f, 0.30f}, 0.75f * (1 - smooth(0.004f, 0.35f, scale)));
            // The wall
            for(int w = 0; w < 3; ++w) { draw(m_ring, x0, y0, scale * std::exp2(float(w) / 3) * 1.13f, 0, c, seen * 0.13f * (1 - smooth(0.6f, 3, scale)) * (1 - out), 0.8f); }
            // Where its row is
            const float away_ = 9.6f + 3.15f * row, high = 0.036f * (12.6f + away_), apart = high / 1.38f, level_ = 5.6f + (12.6f + away_) * (0.057f * row - 0.232f), last = 5 - row;
            const float turn_ = smooth(17.0f + 2 * last, 18.0f + 2 * last, m_tunnel) * (1 - smooth(19.4f + 2 * last, 20.8f + 2 * last, m_tunnel));
            for(int i = 0; i < all; ++i) {
                if( ' ' == line[size_t(i)] ) {
                    continue;
                }
                const Mesh& m = glyph(line[size_t(i)]);
                const float own = std::fmod(float(i) * 0.61803f, 1.0f), k = goes && i < letters ? smooth(0, 1, std::clamp(out * 1.6f - 0.6f * own, 0.0f, 1.0f)) : 0;
                // In the tunnel: read as a clock goes, with its middle on the ring and its foot turned inwards
                const float a = spin - step * float(i), turn = a - pi / 2, cs = std::cos(turn) * size, sn = std::sin(turn) * size;
                float x = x0 + scale * std::cos(a), y = y0 + scale * std::sin(a), ax = cs, ay = sn, bx = -sn, by = cs, alpha = seen * 0.95f * ( goes && i < letters ? 1 : 1 - out );
                Color tone = c;
                if( k > 0 ) {
                    const float about = (float(i) - 0.5f * float(word.size() - 1)) * apart / away_, up = leave * leave * (2.0f + 3 * own);
                    const float px = away_ * std::sin(about), py = (level_ + 0.35f * (height_at(about, away_) - height_at(0, away_))) * growth() + 0.10f + 0.36f * high + up, pz = -away_ * std::cos(about);
                    float qx = 0, qy = 0, rx = 0, ry = 0, ux = 0, uy = 0;
                    if( seen_at(px, py, pz, qx, qy) && seen_at(px + 0.2f * std::cos(about), py, pz + 0.2f * std::sin(about), rx, ry) && seen_at(px, py + 0.2f, pz, ux, uy) ) {
                        const float by_size = high / 0.2f;
                        x = mix(x, qx, k), y = mix(y, qy, k);
                        ax = mix(ax, (rx - qx) * by_size, k), ay = mix(ay, (ry - qy) * by_size, k), bx = mix(bx, (ux - qx) * by_size, k), by = mix(by, (uy - qy) * by_size, k);
                        alpha = mix(alpha, 0.95f * (1 - leave) * (1 - m_tour), k);
                        // Each line in its turn is brighter.
                        tone = mix(c, mix(bright, white, 0.35f + 0.65f * turn_), k);
                    }
                }
                if( std::abs(x) > half_width + size * (1 - k) + 0.3f || std::abs(y) > half_height + size * (1 - k) + 0.3f || alpha < 0.003f ) {
                    continue;
                }
                const float w = -0.5f * m.width, h = -0.36f;
                // Dark all about it, for much is behind it.
                for(const auto& [dx, dy] : {std::pair{0.007f, -0.007f}, {-0.005f, -0.004f}, {0.004f, 0.006f}}) {
                    if( k > 0.5f ) { draw_by(m, x + w * ax + h * bx + dx, y + w * ay + h * by + dy, ax, ay, bx, by, {0.01f, 0.02f, 0.05f}, alpha * 0.70f * (2 * k - 1)); }
                }
                draw_by(m, x + w * ax + h * bx, y + w * ay + h * by, ax, ay, bx, by, tone, alpha, 0.15f * (1 - k), m_bare);
            }
        }
        m_bare = 0;
        // How much larger all has become. A letter of the first ring would reach to the stars.
        const float said = dark * smooth(2.0f, 3.2f, m_tunnel);
        const int powers = int(m_zoom * 0.30103f);
        std::string much = "×  1";
        for(int i = 0; i < powers; ++i) { much += ( powers - i ) % 3 == 0 ? " 0" : "0"; }
        write(much, 0, -0.80f, 0.085f, 0.5f, gold, said);
        const float second = smooth(6.4f, 7.2f, m_tunnel);
        write("greetings to those who build with JogAmp, from its T-shirt of FOSDEM 2014", 0, -0.90f, 0.048f, 0.5f, white, 0.9f * said * (1 - second));
        write("the same few triangles, at any size", 0, -0.90f, 0.048f, 0.5f, white, 0.8f * said * second);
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
        const float seen = smooth(0.25f, 0.8f, m_drop) * (1 - smooth(8.5f, 10, m_drop)) * (1 - m_tour) * (1 - away());
        if( seen <= 0 ) {
            return;
        }
        const std::string all[4][6] = {
            {"gamp::render::gl", "flowers = " + std::to_string(m_triangles) + " triangles", "fireflies = " + std::to_string(lights) + " points", "water = 5 cosines", "sky = f(direction)", "you = real"},
            {"gamp::graph::OutlineShape", "letter = .moveTo().quadTo().closePath()", "curve = 1 triangle, 1 question", "font = Typecast2", "size = any", "this breath = real"},
            {"looking within, detail = " + std::to_string(m_detail) + " of 6", "processors = " + std::to_string(SDL_GetCPUCount()), "graphics = " + m_renderer, "windows = " + m_driver, "all of it, together", "the answer = here"},
            {"gamp::wt::Window", "shown by " + m_driver, "drawn by " + m_renderer, "keys, mouse, touch = events", "umbrella = 11 curves", "this moment = real"},
        };
        const auto& lines = all[m_drops % 4];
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

    static float height_at(float a, float r_) {
        return 0.42f * (r_ - 8.4f) * (1 + 0.16f * std::sin(a * 3 + 0.8f) + 0.10f * std::sin(a * 7 + r_ * 0.35f)) + 0.35f * std::sin(a * 5 + 0.52f * r_) * smooth(10, 16, r_)
               + (1.7f + 1.2f * std::sin(a * 4 + 1) + 0.7f * std::sin(a * 11 + r_ * 0.4f)) * smooth(21, 30, r_);
    }
    /** What the clock says, and its year when that begins */
    void ask_the_clock() {
        if( m_options.new_year < 1e8f ) {
            if( m_until > 1e8 ) { m_until = double(m_options.new_year); }
            return;
        }
#if defined(__EMSCRIPTEN__)
        m_until = emscripten_run_script_int("(() => { const now = new Date(), y = now.getFullYear(), since = now - new Date(y, 0, 1); return Math.round(since < 3.6e6 ? -since : Math.min(2e9, new Date(y + 1, 0, 1) - now)); })()") / 1000.0;
        m_new_year = emscripten_run_script_int("new Date(Date.now() + 3.7e6).getFullYear()");
#else
        const auto now = std::chrono::system_clock::now();
        const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
        const double part = std::chrono::duration<double>(now - std::chrono::system_clock::from_time_t(seconds)).count();
        std::tm here{};
        localtime_r(&seconds, &here);
        std::tm first{};
        first.tm_year = here.tm_year, first.tm_mday = 1, first.tm_isdst = -1;
        const double since = std::difftime(seconds, std::mktime(&first)) + part;
        std::tm next{};
        next.tm_year = here.tm_year + 1, next.tm_mday = 1, next.tm_isdst = -1;
        m_until = since < double(party) ? -since : std::difftime(std::mktime(&next), seconds) - part;
        m_new_year = 1900 + here.tm_year + ( since < double(party) ? 0 : 1 );
#endif
    }
    /** How much of the sky is for the fireworks: all at first, then as one breathes, and again all at the end of the hour */
    float party_now() const {
        const float e = -float(m_until);
        return m_until > 0 || e > party ? 0 : std::max({1 - smooth(60, 120, e), 0.25f + 0.55f * smooth(0.1f, 0.9f, 0.5f + 0.5f * std::sin(e * 0.16f)), smooth(party - 60, party - 50, e)});
    }
    void midnight(float dt) {
        const double before = m_until;
        m_until -= double(dt);
        m_asked += dt;
        if( m_asked > 2 ) {
            m_asked = 0;
            ask_the_clock();
        }
        // Whatever one looks at, for this one goes out to the lake.
        if( before > 15 && m_until <= 15 && m_until > -5 ) {
            close_memory();
            if( m_touring ) { tour(false); }
            m_tunnel = 1000;
            m_intro = std::max(m_intro, intro_leaves);
        }
        if( m_until <= 10.05 && m_until > -0.5 && std::floor(before) != std::floor(m_until) ) {
            ++m_music.touches;
        }
        for(Rocket& r : m_rockets) {
            if( r.age < 1.2f && r.age + dt >= 1.2f ) { ++m_music.booms; }
            r.age += dt;
        }
        std::erase_if(m_rockets, [](const Rocket& r) { return r.age > 5.6f; });
        const float much = party_now();
        m_next_rocket -= dt;
        if( much > 0 && m_next_rocket <= 0 && m_rockets.size() < ( m_detail > 2 ? 14U : 8U ) ) {
            static constexpr Color tints[] = {gold, teal, rose, violet, {0.55f, 1, 0.45f}, {1, 0.45f, 0.30f}, {0.95f, 0.95f, 1}};
            const float kind = luck();
            m_rockets.push_back({(luck() * 2 - 1) * 11.5f, 3.4f + 3.6f * luck(), -15 - 9 * luck(), 0, kind < 0.50f ? 0.0f : kind < 0.70f ? 1.0f : kind < 0.82f ? 2.0f : 3.0f, 2.2f + 1.7f * luck(),
                                 kind >= 0.70f && kind < 0.82f ? rose : kind >= 0.82f ? gold : tints[size_t(luck() * 6.99f)], tints[size_t(luck() * 6.99f)]});
            m_next_rocket = ( 0.18f + 0.42f * luck() ) / std::max(0.12f, much);
        }
    }
    void fireworks(float in, float dawn, float mirror, float scale) {
        if( m_rockets.empty() ) {
            return;
        }
        if( !m_sparks ) {
            std::vector<float> data;
            for(int i = 0; i < spark_count; ++i) {
                const float a = luck(), b = luck(), c = luck();
                for(int k = 0; k < spark_trail; ++k) { data.insert(data.end(), {a, b, c, float(k) / spark_trail}); }
            }
            glGenBuffers(1, &m_sparks);
            glBindBuffer(GL_ARRAY_BUFFER, m_sparks);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
        }
        use(m_fire, in, dawn, mirror, ( mirror < 0 ? 0.65f : 1.0f ) * (1 - 0.6f * m_tour) * (1 - tunnelling()));
        m_fire.set("pixels", m_unit * scale);
        glBindBuffer(GL_ARRAY_BUFFER, m_sparks);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        for(const Rocket& r : m_rockets) {
            glUniform3f(m_fire["place"], r.x, r.y, r.z);
            glUniform3f(m_fire["tint"], r.tint.r, r.tint.g, r.tint.b);
            glUniform3f(m_fire["tint2"], r.tint2.r, r.tint2.g, r.tint2.b);
            m_fire.set("age", r.age);
            m_fire.set("kind", r.kind);
            m_fire.set("power", r.power);
            glDrawArrays(GL_POINTS, 0, spark_count * spark_trail * ( m_detail > 1 ? 10 : 6 ) / 10);
        }
    }
    /** How much its large words are there */
    float announced() const {
        const float e = -float(m_until);
        return m_until > 60.5 || e > party ? 0 : m_until > 0 ? smooth(60.5f, 59.5f, float(m_until)) : e < 40 ? 1 - smooth(30, 36, e) : 0.75f * smooth(0, 2, std::fmod(e, 240.0f)) * (1 - smooth(14, 18, std::fmod(e, 240.0f)));
    }
    void count_down() {
        const std::string year = std::to_string(m_new_year);
        if( m_until > 60 && m_until <= double(party) ) {
            const int left = int(std::ceil(m_until));
            char text_[64];
            snprintf(text_, sizeof(text_), "%s  in  %d:%02d", year.c_str(), left / 60, left % 60);
            write(text_, 0, 0.915f, 0.062f, 0.5f, gold, 0.85f);
        }
        const float much = announced();
        if( much <= 0 ) {
            return;
        }
        if( m_until > 0 ) {
            // Each second comes forward and goes.
            const float left = float(m_until), own = left - std::floor(left), size = ( left <= 10 ? 0.62f : 0.30f ) * (1 + 0.22f * own * own * own);
            const std::string number = std::to_string(int(std::ceil(m_until)));
            write(year, 0, 0.66f, 0.13f, 0.5f, gold, much);
            write(number, 0.008f, 0.12f - 0.36f * size + 0.10f - 0.008f, size, 0.5f, {0.01f, 0.02f, 0.05f}, 0.6f * much, true);
            write(number, 0, 0.12f - 0.36f * size + 0.10f, size, 0.5f, left <= 10 ? mix(gold, white, own) : white, much * (0.35f + 0.65f * smooth(0, 0.35f, own)), true);
        } else {
            const float grow = 1 + 0.06f * std::sin(m_time * 0.8f), come = smooth(0, 1.2f, -float(m_until));
            write("Happy New Year", 0, 0.40f, 0.17f * come, 0.5f, white, much);
            write(year, 0.008f, -0.027f, 0.46f * come * grow, 0.5f, {0.01f, 0.02f, 0.05f}, 0.6f * much, true);
            write(year, 0, -0.020f, 0.46f * come * grow, 0.5f, gold, much, true);
        }
    }

    /** All letters of the greetings, each once, and by chance where it falls */
    void gather_rain() {
        std::minstd_rand random(2027);
        const auto any = [&random] { return float(random() - 1) / float(std::minstd_rand::max()); };
        std::vector<std::string> letters;
        for(const Thanks& t : all_thanks) {
            std::string all = std::string(t.name) + t.license;
            for(const char* const line : t.people) { if( line ) { all += line; } }
            for(size_t i = 0; i < all.size(); ) {
                size_t n = 1;
                while( i + n < all.size() && ( static_cast<unsigned char>(all[i + n]) & 0xc0U ) == 0x80U ) { ++n; }
                if( all[i] != ' ' && all[i] != ',' && all[i] != '.' ) { letters.push_back(all.substr(i, n)); }
                i += n;
            }
        }
        // Whoever is first is not always the one that is drawn on a slow computer.
        std::shuffle(letters.begin(), letters.end(), random);
        std::map<std::string, std::pair<std::vector<Point>, float>> known;
        std::vector<float> data;
        for(size_t i = 0; i < letters.size(); ++i) {
            auto& [points, width] = known[letters[i]];
            if( points.empty() ) { width = outline(*m_bold, letters[i], 0, points); }
            // Nearer to the lake there are fewer, for there is less ground. The first fall there, and the last on the heights.
            const float far = std::sqrt(any()), side = any() + any() - 1, a = side * 1.15f, r_ = 9.0f + 20 * far, when = 9.6f + 4.2f * far + 3.0f * any(), chance_ = any();
            for(const Point& q : points) { data.insert(data.end(), {q.x - width / 2, q.y, q.u, q.v, a, r_, when, chance_}); }
            m_rain_ends.push_back(GLsizei(data.size() / 8));
        }
        glGenBuffers(1, &m_rain_letters);
        glBindBuffer(GL_ARRAY_BUFFER, m_rain_letters);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
        if( !m_options.shot.empty() ) { printf("rain: %zu letters, %zu corners\n", letters.size(), data.size() / 8); }
    }
    void rain(float in, float dawn, float there) {
        if( m_tunnel < 9.5f ) {
            return;
        }
        if( !m_rain_letters ) {
            gather_rain();
        }
        if( m_rain_ends.empty() ) {
            return;
        }
        static constexpr float parts[6] = {0.30f, 0.45f, 0.65f, 0.85f, 1, 1};
        const size_t letters = std::max<size_t>(1, size_t(float(m_rain_ends.size()) * parts[m_detail - 1]));
        use(m_rain, in, dawn, 1, smooth(0, 0.3f, there));
        m_rain.set("grown", growth());
        m_rain.set("clock", m_tunnel);
        glBindBuffer(GL_ARRAY_BUFFER, m_rain_letters);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<const void*>(4 * sizeof(float)));  // NOLINT
        glDrawArrays(GL_TRIANGLES, 0, m_rain_ends[letters - 1]);
        glDisableVertexAttribArray(1);
    }
    void hill(float in, float dawn, float mirror) {
        const float there = hills();
        if( there <= 0 ) {
            return;
        }
        use(m_hill, in, dawn, mirror, 1);
        m_hill.set("grown", growth());
        m_hill.set("there", there);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        sheets(m_hill, m_hills);
        glDrawArrays(GL_TRIANGLES, 0, m_hills.count);
        if( mirror > 0 ) {
            rain(in, dawn, there);
            // The leaves lie flat before it.
            glClear(GL_DEPTH_BUFFER_BIT);
        }
        glDisable(GL_DEPTH_TEST);
    }

    void koi(float in, float dawn) {
        use(m_fish, in, dawn, 1, 1);
        sheets(m_fish);
        for(int i = 0; i < detail().koi; ++i) {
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
        glDrawArrays(GL_POINTS, 0, std::min(m_star_count, GLsizei(detail().stars)));
    }

    void draw_lights(float in, float dawn, float formula, float mirror, float scale) {
        use(m_light, in, dawn, mirror, 1);
        m_light.set("pixels", m_unit * scale);
        const bool named = m_intro < intro_leaves + 1.7f;
        const float great = named ? 0 : gathered();
        m_light.set("gather", named ? introduced() : great > 0 ? great : m_gather);
        m_light.set("formula", formula);
        m_light.set("beside", named ? 1 : m_beside);
        if( named ) {
            glUniform3f(m_light["flat_place"], letter_size, 0, letter_height);
        } else if( great > 0 ) {
            float x = 0, y = 0, size = 1;
            cosmic_place(x, y, size);
            glUniform3f(m_light["flat_place"], size, x, y);
        } else {
            glUniform3f(m_light["flat_place"], 0.64f, 0.55f, -0.02f);
        }
        m_light.set("dance", smooth(0, 1, m_dance));
        m_light.set("whirl", m_whirl);
        const bool ours = formula > 0 || great > 0 || ( together == m_page && m_touring );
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
        glBindBuffer(GL_ARRAY_BUFFER, named ? m_letters : great > 0 ? m_cosmic[cosmic()] : m_lights);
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
        const float next = smooth(intro_jogamp, intro_jogamp + 0.9f, t), last_ = 1 - smooth(intro_from - 0.3f, intro_from + 0.5f, t);
        const float who = smooth(12.6f, 13.8f, t) * there * (1 - next), where = smooth(13.6f, 14.8f, t) * there * (1 - next);
        write("created by", -0.16f, -0.265f, 0.055f, 0, white, 0.75f * who);
        write("Jausoft", -0.17f, -0.42f + 0.02f * (1 - who), 0.165f, 0, gold, who, true);
        write("Sven Göthel", -0.16f, -0.53f, 0.090f, 0, white, where);
        write("Göthel Software", -0.16f, -0.605f, 0.052f, 0, white, 0.8f * where);
        jausoft(-0.45f, -0.41f, 0.36f, there * (1 - next), std::clamp((t - 12.3f) / 2.6f, 0.0f, 1.0f));

        // Whose curves they are, and whom the greeting is from, and for whom
        const auto line = [&](const char* s, float y, float size, Color c, float from, float until = 1) {
            const float k = smooth(from, from + 1.2f, t) * until;
            write(s, 0, y - 0.03f * (1 - k), size, 0.5f, c, there * k);
        };
        {
            const float k = smooth(intro_jogamp + 0.6f, intro_jogamp + 1.2f, t) * (1 - smooth(intro_curves - 0.4f, intro_curves + 0.4f, t)) * there, size = 0.215f + 0.004f * (t - intro_jogamp);
            jogamp(0, -0.42f, size, k, std::clamp((t - intro_jogamp - 0.7f) / 2.6f, 0.0f, 1.0f));
        }
        line("in the spirit of", -0.21f, 0.055f, white, intro_jogamp + 0.7f, 1 - smooth(intro_curves - 0.4f, intro_curves + 0.4f, t));
        line("Java graphics, audio, media and processing:  free, and made by a community, since 2010", -0.655f, 0.050f, white, intro_jogamp + 1.8f, 1 - smooth(intro_curves - 0.4f, intro_curves + 0.4f, t));
        line("curves by", -0.25f, 0.055f, white, intro_curves + 0.7f, last_);
        line("Rami Santina", -0.40f, 0.140f, gold, intro_curves + 1.0f, last_);
        line("Resolution Independent NURBS Curves Rendering", -0.505f, 0.058f, white, intro_curves + 1.8f, last_);
        line("using Programmable Graphics Pipeline,  GraphiCon 2011", -0.585f, 0.058f, white, intro_curves + 2.0f, last_);
        line("greetings sparked by", -0.25f, 0.055f, white, intro_from + 0.8f);
        line("Xerxes Rånby", -0.40f, 0.140f, gold, intro_from + 1.2f);
        line("with assistance from the digital awareness of Claude", -0.51f, 0.058f, white, intro_from + 2.3f);
        line("supported by friends and family", -0.60f, 0.058f, white, intro_from + 3.7f);
        line("for humanity and all sentient forms of awareness", -0.75f, 0.082f, teal, intro_from + 5.4f);
    }

    void temple(float dawn, float alpha) {
        const float b = verse_at(m_story), there = std::max(alpha * smooth(0.55f, 1.0f, b) * (1 - smooth(4.4f, 5.4f, b)) * ( visionary() ? 1.0f : 0.0f ),
                                                            ( history == m_page ? m_past : 0 ) * std::max(0.0f, 1 - std::abs(m_shown[history] - 7)));
        float x = 0, y = 0, x2 = 0, y2 = 0;
        if( there <= 0 || !seen_at(mix(5.0f, 1.6f, m_past), 0, -9.0f, x, y) || !seen_at(mix(5.0f, 1.6f, m_past), 1, -9.0f, x2, y2) ) {
            return;
        }
        const float size = ( y2 - y ) * 1.15f;
        draw(m_temple, x, y, size, 0, mix(Color{0.20f, 0.25f, 0.38f}, Color{0.24f, 0.11f, 0.13f}, dawn), there * 0.95f);
        // Somebody has left the lamps on for him.
        for(const auto& w : {std::pair<float, float>{0, 0.20f}, {-0.36f, 0.22f}, {0.36f, 0.22f}, {0, 0.84f}, {0, 1.31f}}) {
            const float glow = 0.85f + 0.15f * std::sin(m_time * 1.9f + w.first * 9 + w.second * 5);
            for(int g = 1; g <= 3; ++g) { draw(m_disc, x + w.first * size, y + w.second * size, size * 0.045f * float(g), 0, {1, 0.70f, 0.32f}, there * glow * 0.55f / float(g), 0.8f); }
        }
    }
    /** Ji Gong, on his way along the other shore. */
    void monk(float dawn, float alpha) {
        const float b = verse_at(m_story), k = (b - 1.02f) / 1.95f, there = alpha * smooth(0, 0.12f, k) * (1 - smooth(0.88f, 1, k)) * ( visionary() ? 1.0f : 0.0f );
        if( there <= 0 ) {
            return;
        }
        float x = 0, y = 0, x2 = 0, y2 = 0;
        const float at = 4.6f - 7.2f * k, step = m_time * 3.0f, up = 0.02f * std::abs(std::sin(step));
        if( !seen_at(at, up, -7.4f, x, y) || !seen_at(at, 1.25f + up, -7.4f, x2, y2) ) {
            return;
        }
        const float size = y2 - y;
        const Color robe = mix(Color{0.50f, 0.58f, 0.72f}, Color{0.22f, 0.10f, 0.12f}, dawn), hat = mix(robe, white, 0.25f);
        for(const float way : {1.0f, -1.0f}) {
            // And in the water
            const float a = there * ( way > 0 ? 0.92f : 0.16f );
            const auto part = [&](const Mesh& m, float px, float py, float s, float turn, Color c) { draw(m, x + px * size * way, y + py * size * way, s * size * way, turn, c, a, 0.15f); };
            part(m_leg, 0.02f, 0.20f, 0.21f, 0.35f * std::sin(step), robe);
            part(m_leg, -0.02f, 0.20f, 0.21f, -0.35f * std::sin(step), robe);
            part(m_robe, 0, 0.10f, 1, 0.03f * std::sin(step), robe);
            part(m_disc, -0.02f, 0.845f, 0.075f, 0, mix(robe, {0.85f, 0.66f, 0.52f}, 0.5f));
            part(m_hat, -0.02f, 0.875f, 0.10f, 0.06f * std::sin(step), hat);
            // He fans himself, and greets.
            part(m_leg, -0.12f, 0.66f, 0.24f, -2.2f + 0.25f * std::sin(m_time * 1.7f), robe);
            part(m_fan, -0.30f - 0.03f * std::sin(m_time * 1.7f), 0.76f, 0.17f, 0.55f + 0.35f * std::sin(m_time * 1.7f), mix(gold, robe, 0.35f));
        }
    }

    /** Small traces of gamp: a line for each verse, and an umbrella among the stars. */
    void hints(float dawn, float alpha) {
        const float b = verse_at(m_story), t = b - std::floor(b);
        const char* const hint_ = visionary() ? visions[int(b) % verse_count].hint : verses[int(b) % verse_count].hint;
        const float a = alpha * smooth(0.10f, 0.25f, t) * (1 - smooth(0.88f, 0.98f, t)) * (1 - smooth(0, 1, m_hint));
        const Mesh& m = text(hint_, false);
        write(hint_, 1.5f - m.width * 0.040f, -0.94f, 0.040f, 0, white, 0.60f * a);
        draw(m_umbrella, 1.5f - m.width * 0.040f - 0.055f, -0.922f, 0.022f, -0.25f, gold, 0.80f * a);

        // Its stars come forward as one breathes in.
        static constexpr float fan[][2] = {{0, -1}, {-0.98f, 0.10f}, {-0.78f, 0.50f}, {-0.42f, 0.80f}, {0, 0.90f}, {0.42f, 0.80f}, {0.78f, 0.50f}, {0.98f, 0.10f}, {-0.45f, -0.02f}, {-0.16f, 0.16f}, {0.16f, 0.16f}, {0.45f, -0.02f}, {0, -1.25f}, {0, -1.5f}};
        static constexpr int ribs[][2] = {{1, 2}, {2, 3}, {3, 4}, {5, 6}, {6, 7}, {0, 1}, {0, 7}, {0, 3}, {0, 5}, {8, 9}, {10, 11}, {0, 12}, {12, 13}, {0, 4}};
        const bool his = visionary();
        static constexpr float stars[][2] = {{-1, 0}, {-0.80f, 0.52f}, {-0.36f, 0.86f}, {0, 0.95f}, {0.36f, 0.86f}, {0.80f, 0.52f}, {1, 0}, {0.34f, 0.02f}, {-0.34f, 0.02f},
                                             {0, 0.05f}, {0, -0.45f}, {0, -0.90f}, {0.20f, -1.10f}, {0.40f, -0.92f}};
        static constexpr int lines[][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {6, 7}, {7, 8}, {8, 0}, {3, 9}, {9, 10}, {10, 11}, {11, 12}, {12, 13}};
        const float night = (1 - smooth(0, 0.4f, dawn)) * alpha;
        float at[std::size(stars)][2];
        for(size_t i = 0; i < std::size(stars); ++i) {
            // His fan is torn, as his robe is.
            const float* const at_ = his ? fan[i] : stars[i];
            const float x = -0.42f + 0.062f * (at_[0] * 0.95f + at_[1] * 0.30f), y = 0.185f + 0.056f * (at_[1] * 0.95f - at_[0] * 0.30f);
            if( !seen_at(m_eye[0] + 90 * x, m_eye[1] + 90 * y, m_eye[2] - 90, at[i][0], at[i][1]) ) {
                return;
            }
            const float own = 0.75f + 0.25f * std::sin(m_time * (0.9f + 0.13f * float(i)) + float(i));
            draw(m_disc, at[i][0], at[i][1], 0.0042f + 0.0016f * float(i % 3), 0, {0.86f, 0.92f, 1}, 0.9f * night * own, 0.8f);
        }
        for(const auto& l : his ? ribs : lines) {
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
            write(visionary() ? visions[verse].line : v.line, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * first);
            write(visionary() ? visions[verse].below : v.below, 0, -0.79f, 0.105f, 0.5f, white, alpha * 0.92f * second);
        }
        m_bare = 0;
    }

    /** What all pages have. */
    void frame(float alpha) {
        for(int i = 0; i < pages; ++i) {
            const bool here = i == m_page;
            draw(m_disc, (float(i) - float(pages - 1) / 2) * 0.09f, -0.835f, here ? 0.016f : 0.009f, 0, here ? gold : white, alpha * ( here ? 1 : 0.5f ));
        }
        std::vector<Cap> row{{"←", "", VKeyCode::VK_LEFT}, {"→", history == m_page ? "years, or click them" : "pages", VKeyCode::VK_RIGHT}, {"↑", "", VKeyCode::VK_UP}, {"↓", page_texts[m_page].knob, VKeyCode::VK_DOWN}};
        if( page_texts[m_page].toggle ) {
            row.push_back({"space", page_texts[m_page].toggle, VKeyCode::VK_SPACE});
        }
        if( const int i = memory(); i >= 0 && moments[i].film && browsing() ) {
            row.push_back({"V", runs == showing(moments[i]) ? "run it" : "film", VKeyCode::VK_V});
        }
        row.push_back({"esc", "breathe", VKeyCode::VK_ESCAPE});
        caps(row, -0.94f, alpha);
        const float x = 1.462f, y = 0.826f;
        box(x, y, 0.08f, 0.08f, 0.8f * alpha, pointed(x, y, 0.08f, 0.08f));
        write("×", x + 0.04f, y + 0.014f, 0.09f, 0.5f, white, 0.8f * alpha);
        if( alpha > 0.3f ) {
            m_buttons.push_back({x, y, 0.08f, 0.08f, VKeyCode::VK_ESCAPE});
        }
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
            case thanks: page_thanks(a); break;
            case matter: page_matter(x, a, v, choice, in); break;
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
        const float done = -1.42f + 2.84f * v / float(moment_count - 1);
        for(int i = 0; i < 119; ++i) {
            const float at = -1.42f + 0.024f * float(i);
            draw(m_disc, at, wave_at(at), 0.0045f, 0, at <= done ? gold : white, a * ( at <= done ? 0.9f : 0.3f ));
        }
        for(int i = 0; i < moment_count; ++i) {
            const float near = std::max(0.0f, 1 - std::abs(v - float(i))), at = moment_place(i), over = i == m_near ? 1.0f : 0.0f;
            draw(m_disc, at, wave_at(at), 0.018f + 0.016f * near + 0.008f * over, 0, float(i) <= v + 0.5f ? gold : violet, a);
            draw(m_ring, at, wave_at(at), 0.040f + 0.030f * near * (1 + 0.15f * std::sin(m_time * 1.5f)), 0, white, a * std::max(near, 0.8f * over));
            // In two rows, for there are many.
            write(moments[i].year, at, wave_at(at) - ( i % 2 ? 0.170f : 0.115f ), 0.037f, 0.5f, near > 0.5f ? gold : white, a * std::max(over, 0.60f + 0.40f * near));
        }
        memories(a, v);
        const Moment& m = moments[choice];
        const float k = a * std::max(0.0f, 1 - 2 * std::abs(v - float(choice))) * (1 - 0.85f * m_playing);
        write(m.when, x, 0.52f, 0.070f, 0, teal, k);
        write(m.what, x, 0.33f, std::min(0.165f, 2.02f / std::max(1.0f, text(m.what, false).width)), 0, white, k);
        for(int i = 0; i < 3; ++i) { write(m.more[i], x, 0.17f - 0.092f * float(i), 0.064f, 0, white, 0.88f * k); }
        if( 0 == strcmp(m.what, "JogAmp") ) {
            jogamp(0.80f, 0.30f, 0.165f, k, k);
        } else if( choice == 0 ) {
            jausoft(1.10f, 0.25f, 0.46f, k, k);
        }
    }

    static float height_of(const Thanks& t) {
        float h = 0.40f;
        for(const char* line : t.people) { h += line ? 0.082f : 0; }
        return h;
    }
    static float thanks_height() {
        float all = 0;
        for(const Thanks& t : all_thanks) { all += height_of(t); }
        return all;
    }
    /** Which of them is there, or nullptr. Calls f with each that can be seen. */
    template <typename F> void rolling(const F& f) const {
        // From below the picture to above it, and then again
        float y = -0.55f + std::fmod(m_scroll, thanks_height() + 1.9f);
        for(const Thanks& t : all_thanks) {
            const float h = height_of(t);
            if( y > -1.1f && y - h < 1.0f ) { f(t, y, h); }
            y -= h;
        }
    }
    const Thanks* thanked(float px, float py) const {
        const Thanks* found = nullptr;
        if( m_touring && thanks == m_page && std::abs(px) < 1.0f && py > -0.72f ) {
            rolling([&](const Thanks& t, float y, float) { if( t.link && py < y + 0.11f && py > y - 0.12f ) { found = &t; } });
        }
        return found;
    }
    /** Who lives here, as outlines. Each looks to the right. */
    void beings() {
        const auto make = [this](Being b, const std::vector<std::vector<Soft>>& parts) {
            std::vector<Point> points;
            // Each part is a shape of its own, for they overlap.
            for(const auto& part : parts) { triangles({fine(soft(part), 3)}, 0, points); }
            m_beings[b] = mesh(points);
        };
        const auto leg = [](float x, float top, float lean, float w) { return std::vector<Soft>{{x - w, top, true}, {x + w, top, true}, {x + w * 0.5f + lean * 0.5f, top * 0.45f, false}, {x + lean + w * 0.55f, 0, true}, {x + lean - w * 0.55f, 0, true}, {x - w * 0.6f + lean * 0.4f, top * 0.5f, false}}; };
        const auto line = [](float x0, float y0, float x1, float y1, float w) { const float dx = x1 - x0, dy = y1 - y0, l = std::hypot(dx, dy) / w; return std::vector<Soft>{{x0 + dy / l, y0 - dx / l, true}, {x1, y1, true}, {x0 - dy / l, y0 + dx / l, true}}; };
        make(deer, {{{-0.36f, 0.62f, false}, {-0.10f, 0.66f, false}, {0.18f, 0.63f, false}, {0.34f, 0.72f, false}, {0.42f, 0.92f, false}, {0.47f, 1.05f, false}, {0.56f, 1.10f, false}, {0.68f, 1.02f, false}, {0.78f, 0.95f, false}, {0.75f, 0.89f, false},
                     {0.62f, 0.90f, false}, {0.55f, 0.82f, false}, {0.50f, 0.62f, false}, {0.42f, 0.44f, false}, {0.22f, 0.38f, false}, {-0.05f, 0.40f, false}, {-0.28f, 0.36f, false}, {-0.42f, 0.46f, false}},
                    leg(0.32f, 0.50f, 0.02f, 0.042f), leg(0.20f, 0.46f, -0.05f, 0.038f), leg(-0.28f, 0.50f, -0.06f, 0.055f), leg(-0.20f, 0.46f, 0.03f, 0.045f),
                    {{-0.38f, 0.60f, false}, {-0.47f, 0.56f, true}, {-0.40f, 0.50f, false}}, {{0.47f, 1.04f, true}, {0.36f, 1.12f, false}, {0.33f, 1.10f, true}, {0.42f, 1.00f, true}},
                    line(0.50f, 1.05f, 0.42f, 1.42f, 0.016f), line(0.47f, 1.18f, 0.32f, 1.30f, 0.012f), line(0.45f, 1.28f, 0.56f, 1.40f, 0.011f), line(0.54f, 1.06f, 0.62f, 1.40f, 0.016f), line(0.57f, 1.18f, 0.72f, 1.29f, 0.012f)});
        make(fox, {{{-0.30f, 0.40f, false}, {0, 0.42f, false}, {0.22f, 0.44f, false}, {0.34f, 0.56f, false}, {0.40f, 0.62f, false}, {0.52f, 0.58f, false}, {0.70f, 0.47f, true}, {0.52f, 0.42f, false}, {0.38f, 0.36f, false}, {0.28f, 0.24f, false}, {0, 0.24f, false}, {-0.28f, 0.22f, false}, {-0.36f, 0.32f, false}},
                   leg(0.24f, 0.32f, 0.03f, 0.034f), leg(0.14f, 0.30f, -0.04f, 0.030f), leg(-0.24f, 0.32f, -0.04f, 0.042f), leg(-0.16f, 0.28f, 0.04f, 0.034f),
                   {{0.36f, 0.58f, true}, {0.36f, 0.76f, true}, {0.45f, 0.60f, true}}, {{0.43f, 0.58f, true}, {0.47f, 0.75f, true}, {0.52f, 0.57f, true}},
                   {{-0.30f, 0.36f, true}, {-0.46f, 0.38f, false}, {-0.72f, 0.22f, false}, {-0.95f, 0.26f, true}, {-0.80f, 0.08f, false}, {-0.50f, 0.12f, false}, {-0.30f, 0.27f, true}}});
        make(hare, {{{-0.26f, 0.08f, false}, {-0.30f, 0.30f, false}, {-0.12f, 0.44f, false}, {0.10f, 0.38f, false}, {0.20f, 0.22f, false}, {0.18f, 0, false}, {-0.20f, 0, false}},
                    {{0.02f, 0.38f, false}, {0.06f, 0.56f, false}, {0.20f, 0.60f, false}, {0.33f, 0.50f, false}, {0.32f, 0.40f, false}, {0.16f, 0.32f, false}},
                    {{0.09f, 0.54f, true}, {0.00f, 0.72f, false}, {-0.04f, 0.96f, false}, {0.06f, 0.92f, false}, {0.15f, 0.56f, true}}, {{0.14f, 0.55f, true}, {0.12f, 0.76f, false}, {0.14f, 0.98f, false}, {0.24f, 0.90f, false}, {0.21f, 0.55f, true}},
                    {{-0.30f, 0.16f, false}, {-0.40f, 0.18f, false}, {-0.38f, 0.06f, false}, {-0.27f, 0.05f, false}}, leg(0.15f, 0.26f, 0.03f, 0.034f)});
        make(heron, {{{-0.34f, 0.62f, true}, {-0.10f, 0.80f, false}, {0.12f, 0.84f, false}, {0.17f, 0.74f, false}, {0.04f, 0.60f, false}},
                     {{0.07f, 0.72f, true}, {0.20f, 0.84f, false}, {0.08f, 1.02f, false}, {0.10f, 1.22f, false}, {0.20f, 1.30f, false}, {0.30f, 1.25f, true}, {0.24f, 1.20f, false}, {0.17f, 1.18f, false}, {0.14f, 1.04f, false}, {0.28f, 0.84f, false}, {0.14f, 0.66f, true}},
                     line(0.24f, 1.24f, 0.60f, 1.16f, 0.022f), line(0.18f, 1.28f, -0.06f, 1.20f, 0.014f), leg(0.00f, 0.66f, 0.01f, 0.014f), leg(0.05f, 0.66f, 0.08f, 0.014f)});
        make(owl, {{{0, 0.02f, false}, {-0.22f, 0.06f, false}, {-0.27f, 0.40f, false}, {-0.24f, 0.66f, false}, {-0.20f, 0.86f, true}, {-0.10f, 0.76f, false}, {0.10f, 0.76f, false}, {0.20f, 0.86f, true}, {0.24f, 0.66f, false}, {0.27f, 0.40f, false}, {0.22f, 0.06f, false}}});
        make(turtle, {{{-0.42f, 0.12f, true}, {-0.40f, 0.36f, false}, {-0.05f, 0.50f, false}, {0.30f, 0.34f, false}, {0.36f, 0.12f, true}},
                      {{0.28f, 0.14f, true}, {0.44f, 0.30f, false}, {0.62f, 0.34f, false}, {0.64f, 0.20f, false}, {0.46f, 0.10f, false}}, leg(0.22f, 0.16f, 0.06f, 0.055f), leg(-0.26f, 0.16f, -0.06f, 0.055f), {{-0.40f, 0.16f, true}, {-0.54f, 0.08f, true}, {-0.38f, 0.10f, true}}});
        make(bank, {{{-1.4f, -0.9f, true}, {-1.0f, -0.02f, false}, {-0.4f, 0.03f, false}, {0.2f, 0.00f, false}, {0.7f, -0.06f, false}, {1.3f, -0.9f, true}}});
        make(butterfly, {{{0, 0.02f, true}, {0.20f, 0.42f, false}, {0.62f, 0.52f, false}, {0.62f, 0.12f, false}, {0.24f, -0.02f, false}}, {{0, 0, true}, {0.30f, 0, false}, {0.48f, -0.22f, false}, {0.24f, -0.46f, false}, {0.05f, -0.20f, false}}});

        // What the lights can be
        const auto cosmic = [this](int k, const std::vector<std::vector<Soft>>& parts) { for(const auto& part : parts) { triangles({fine(soft(part), 3)}, 0, m_cosmic_shapes[k]); } };
        cosmic(0, {{{-1.10f, 0.02f, false}, {-1.04f, 0.30f, false}, {-0.62f, 0.42f, false}, {-0.10f, 0.40f, false}, {0.40f, 0.24f, false}, {0.80f, 0.10f, false}, {1.02f, 0.12f, false}, {1.12f, 0.32f, false}, {1.42f, 0.46f, true}, {1.30f, 0.20f, false}, {1.22f, 0.08f, false},
                    {1.36f, -0.04f, false}, {1.44f, -0.22f, true}, {1.10f, -0.08f, false}, {0.85f, -0.05f, false}, {0.40f, -0.18f, false}, {-0.10f, -0.30f, false}, {-0.60f, -0.28f, false}, {-1.00f, -0.16f, false}},
                   {{-0.42f, -0.24f, true}, {-0.12f, -0.26f, true}, {-0.02f, -0.46f, false}, {0.10f, -0.70f, true}, {-0.24f, -0.56f, false}}});
        std::vector<Soft> bird{{0, 0.60f, false}, {0.10f, 0.44f, false}, {0.34f, 0.50f, false}, {0.80f, 0.86f, false}, {1.32f, 0.84f, true}, {1.02f, 0.62f, false}, {1.14f, 0.46f, true}, {0.82f, 0.38f, false}, {0.86f, 0.20f, true}, {0.52f, 0.14f, false}, {0.20f, 0, false}, {0.22f, -0.30f, false}, {0.42f, -0.78f, true}, {0.14f, -0.50f, false}, {0, -0.92f, true}};
        for(size_t i = bird.size() - 2; i > 0; --i) { bird.push_back({-bird[i].x, bird[i].y, bird[i].corner}); }
        cosmic(1, {bird});
        // A face that is only a circle, two eyes and rays: it thinks with what is between them.
        for(int i = 0; i < 24; ++i) {
            const float a = 2 * pi * float(i) / 24, b = a + 0.12f, far = i % 2 ? 0.80f : 0.98f;
            cosmic(2, {{{0.60f * std::cos(a), 0.60f * std::sin(a), true}, {0.60f * std::cos(b), 0.60f * std::sin(b), true}, {far * std::cos(a + 0.06f), far * std::sin(a + 0.06f), true}}});
        }
        for(const float side : {-0.23f, 0.23f}) { cosmic(2, {{{side - 0.11f, 0.08f, false}, {side, 0.19f, false}, {side + 0.11f, 0.08f, false}, {side, -0.02f, false}}}); }
    }

    static constexpr float cosmic_seconds = 15;
    /** How much the lights are one of the great ones, on the page with the names */
    float gathered() const {
        const float t = std::fmod(m_page_time, cosmic_seconds);
        return thanks == m_page && m_touring ? smooth(1.5f, 5, t) * (1 - smooth(cosmic_seconds - 3.2f, cosmic_seconds - 0.4f, t)) : 0;
    }
    int cosmic() const { return int(m_page_time / cosmic_seconds) % 3; }
    void cosmic_place(float& x, float& y, float& size) const {
        const float t = std::fmod(m_page_time, cosmic_seconds) / cosmic_seconds;
        x = cosmic() == 0 ? 0.55f - 1.1f * t : cosmic() == 1 ? -0.5f + 1.0f * t : 0;
        y = 0.22f + 0.05f * std::sin(m_time * 0.6f);
        size = cosmic() == 2 ? 0.72f : 0.86f;
    }

    /** They all come to be greeted: animals at the shore, birds, great ones of light, and a mind that is made of connections. */
    void show_beings(float a) {
        const Color dark{0.050f, 0.030f, 0.065f}, rim{1, 0.62f, 0.36f};
        // The great ones: what the lights cannot tell
        const float there = a * gathered();
        float x = 0, y = 0, size = 1;
        cosmic_place(x, y, size);
        if( there > 0 ) {
            const float blink = 1 - smooth(0.93f, 0.97f, std::fmod(m_time * 0.21f, 1.0f)) * (1 - smooth(0.98f, 1, std::fmod(m_time * 0.21f, 1.0f)));
            if( cosmic() == 0 ) {
                draw(m_disc, x - 0.80f * size, y + 0.08f * size, 0.015f * size * blink + 0.002f, 0, white, there, 0.5f);
            } else if( cosmic() == 2 ) {
                // Its thoughts go from one to the other, slowly.
                float at[26][2];
                for(int i = 0; i < 26; ++i) {
                    const float d = 0.56f * std::sqrt((float(i) + 0.5f) / 26), w = float(i) * golden_angle + m_time * 0.05f;
                    at[i][0] = x + size * d * std::cos(w), at[i][1] = y + size * d * std::sin(w);
                }
                for(int i = 0; i < 26; ++i) {
                    for(const int by : {3, 5, 8}) {
                        if( i + by >= 26 ) { continue; }
                        const float pulse = std::fmod(m_time * 0.45f + float(i) * 0.31f, 1.0f);
                        for(int q = 0; q <= 10; ++q) {
                            const float k = float(q) / 10;
                            draw(m_disc, mix(at[i][0], at[i + by][0], k), mix(at[i][1], at[i + by][1], k), 0.0022f, 0, teal, there * (0.18f + 0.80f * std::exp(-60 * (k - pulse) * (k - pulse))), 0.7f);
                        }
                    }
                    draw(m_disc, at[i][0], at[i][1], 0.009f, 0, mix(teal, white, 0.5f + 0.5f * std::sin(m_time * 1.3f + float(i))), there * 0.8f, 0.6f);
                }
                for(const float side : {-0.23f, 0.23f}) { draw_by(m_disc, x + size * side, y + size * 0.08f, 0.075f * size, 0, 0, 0.085f * size * blink + 0.004f, mix(teal, white, 0.4f), there * 0.38f, 0.3f); }
            }
            static constexpr const char* names[] = {"a whale, of 2027 lights", "a bird, of 2027 lights", "a mind, of connections"};
            write(names[cosmic()], -1.52f, -0.90f, 0.044f, 0, white, there * 0.75f);
        }
        // Two banks, and who comes to them
        struct Guest { Being who; float size; const char* name; };
        static constexpr Guest guests[] = {{deer, 0.42f, "deer"}, {hare, 0.30f, "hare"}, {heron, 0.40f, "heron"}, {fox, 0.38f, "fox"}, {owl, 0.36f, "owl"}, {turtle, 0.34f, "turtle"}};
        for(const float side : {-1.0f, 1.0f}) { draw(m_beings[bank], side * 1.45f, -0.60f, 0.62f, 0, dark, a * 0.96f); }
        for(int i = 0; i < 2; ++i) {
            // One goes when the other has come.
            const float side = i ? 1.0f : -1.0f, t = m_page_time + float(i) * 6, turn = std::fmod(t, 12.0f) / 12;
            const Guest& g = guests[size_t(( int(t / 12) * 2 + i ) % 6)];
            const float come = smooth(0.02f, 0.20f, turn) * (1 - smooth(0.84f, 0.98f, turn)), px = side * (1.24f + 0.42f * (1 - come)), step = (1 - come) * std::sin(m_time * 9) * 0.008f, breath_ = 1 + 0.012f * std::sin(m_time * 1.6f);
            const float py = -0.605f + step, look_ = -side;     // to the names
            draw_by(m_beings[g.who], px - 0.004f * side, py + 0.006f, look_ * g.size, 0, 0, g.size * breath_, rim, a * come * 0.55f);
            draw_by(m_beings[g.who], px, py, look_ * g.size, 0, 0, g.size * breath_, dark, a * come);
            const float wink = std::fmod(m_time * 0.27f + float(i) * 0.5f, 1.0f) > 0.95f ? 0.15f : 1.0f;
            const auto eye = [&](float ex, float ey, float s, Color c) { draw_by(m_disc, px + look_ * ex * g.size, py + ey * g.size, s, 0, 0, s * wink, c, a * come); };
            switch( g.who ) {
                case deer: eye(0.585f, 1.015f, 0.0050f, rim); break;
                case fox: eye(0.485f, 0.535f, 0.0045f, rim); break;
                case hare: eye(0.225f, 0.505f, 0.0050f, rim); break;
                case heron: eye(0.215f, 1.245f, 0.0040f, rim); break;
                case turtle: eye(0.555f, 0.265f, 0.0045f, rim); break;
                case owl:
                    for(const float e : {-0.095f, 0.095f}) {
                        eye(e, 0.60f, 0.028f, gold);
                        eye(e + 0.02f * std::sin(m_time * 0.5f), 0.60f, 0.014f, dark);
                    }
                    break;
                default: break;
            }
        }
        // Butterflies, which do not care for a way
        for(int i = 0; i < 3; ++i) {
            const float k = float(i), t = m_time * (0.31f + 0.05f * k) + k * 2.1f, bx = 1.15f * std::sin(t) + 0.20f * std::sin(t * 3.7f), by = -0.22f + 0.24f * std::sin(t * 1.7f + k) + 0.03f * std::sin(m_time * 5 + k), flap = 0.25f + 0.75f * std::abs(std::sin(m_time * 6.5f + k * 1.3f));
            const Color c = mix(i == 0 ? rose : i == 1 ? gold : violet, white, 0.2f);
            for(const float w : {-1.0f, 1.0f}) { draw_by(m_beings[butterfly], bx, by, w * 0.052f * flap, 0.012f * w, 0.010f, 0.052f, c, a * 0.85f, 0.2f); }
        }
    }

    void page_thanks(float a) {
        show_beings(a);
        rolling([&](const Thanks& t, float y, float h) {
            // They come out of the water, and go into the sky.
            const auto seen = [a](float at) { return a * smooth(-0.76f, -0.52f, at) * (1 - smooth(0.74f, 0.95f, at)); };
            const bool over = &t == m_thanked, first = &t == &all_thanks[0];
            (void)h;
            write(t.name, 0, y, first ? 0.17f : 0.105f, 0.5f, over ? white : gold, seen(y));
            write(t.license, 0, y - 0.085f, 0.052f, 0.5f, over ? white : Color{0.78f, 0.97f, 1}, seen(y - 0.08f));
            float at = y - 0.185f;
            for(const char* line : t.people) {
                if( line ) {
                    write(line, 0, at, 0.058f, 0.5f, white, seen(at) * 0.92f);
                    at -= 0.082f;
                }
            }
        });
    }
    void page_matter(float x, float a, float v, int choice, float in) {
        static constexpr const char* names[] = {"Gold", "Fire", "Water", "A window", "Hologram", "Marble"};
        const float there = a * std::max(0.0f, 1 - 2 * std::abs(v - float(choice)));
        const Mesh& m = m_title[choice % 4];
        const float about = 0.75f * std::sin(m_time * 0.55f) + 0.25f * std::sin(m_time * 0.21f), nod = 0.28f * std::sin(m_time * 0.37f), size = 1.55f * (0.9f + 0.1f * there);
        const float cy = std::cos(about), sy = std::sin(about), cx = std::cos(nod), sx = std::sin(nod);
        // Columns: about its height, and then nodding
        const float turn[9] = {cy, sx * sy, -cx * sy, 0, cx, sx, sy, -sx * cy, cx * cy};
        use(m_matter);
        glUniformMatrix3fv(m_matter["turn"], 1, GL_FALSE, turn);
        m_matter.set("time", m_time);
        m_matter.set("kind", float(choice));
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        // It is as many letters as make it thick, from the back to the front.
        const int deep = 10 + 8 * m_detail;
        const float middle = -0.36f * size;
        for(int i = deep; i >= 0; --i) {
            const float back = 0.15f * float(i) / float(deep);
            // Its middle stays where it is.
            m_matter.set("place", 0.66f, middle * cx, size, back - 0.075f);
            m_matter.set("side", i > 0 ? 1 : 0);
            m_matter.set("alpha", there);
            glDrawArrays(GL_TRIANGLES, 0, m.count);
        }
        use(m_curve);
        if( m_toggle[matter] ) {
            // The triangles, where they are in space
            use(m_matter);
            glUniformMatrix3fv(m_matter["turn"], 1, GL_FALSE, turn);
            m_matter.set("kind", 4);
            m_matter.set("side", 0);
            m_matter.set("alpha", there);
            m_matter.set("place", 0.66f, middle * cx, size, -0.085f);
            const Mesh& e = m_title_edges[choice % 4];
            glBindBuffer(GL_ARRAY_BUFFER, e.buffer);
            glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
            glDrawArrays(GL_LINES, 0, e.count);
            use(m_curve);
        }
        write(names[choice], x, -0.05f, 0.13f, 0, gold, there);
        char s[80];
        snprintf(s, sizeof(s), "%d triangles, %d times", int(m.count / 3), deep + 1);
        write(s, x, -0.16f, 0.055f, 0, white, 0.8f * there);
        write("gl_FragColor = shader(where) * curve(u, v)", x, -0.32f, 0.050f, 0, teal, a * (0.8f + 0.2f * in));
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
        write("FTLC, the Faster Than Light Compiler,", x, 0.64f, 0.055f, 0, gold, a);
        write("for rapid agentic workflow and iteration,", x, 0.56f, 0.055f, 0, white, 0.9f * a);
        write("compiles this while the lights move:", x, 0.48f, 0.055f, 0, white, 0.9f * a);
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
            write("No FTLC was found: these formulas were", x, -0.42f, 0.048f, 0, white, 0.75f * a);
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
        write("This whole greeting: 2.1 s. By gcc: 84 s.", x, -0.72f, 0.048f, 0, white, 0.75f * a);  // measured on a Core i7-5600U, gcc with 4 jobs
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
            write("Compiled by FTLC, in one pass.", x, 0.06f, 0.062f, 0, gold, k);
#elif defined(__clang__)
            write("Compiled by clang.", x, 0.06f, 0.062f, 0, gold, k);
#else
            write("Compiled by gcc.", x, 0.06f, 0.062f, 0, gold, k);
#endif
            write("FTLC, gcc and clang all can.", x, -0.03f, 0.055f, 0, white, 0.8f * k);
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
    void pointerPressed(PointerEvent& e) override {
        if( const WindowSRef win = e.source().lock() ) {
            m_to->press(win, float(e.position().x), y(e), e.when());
        }
    }
    void pointerReleased(PointerEvent&) override { m_to->release(); }
    void pointerMoved(PointerEvent& e) override { m_to->hover(float(e.position().x), y(e)); }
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
        else if( a == "-logos" ) { return Logos("").write(v) ? 0 : 1; }
        else if( a == "-flow" ) { options.flow = v; }
        else if( a == "-time" ) { options.time = float(atof(v)); }
        else if( a == "-intro" ) { options.intro = float(atof(v)); }
        else if( a == "-newyear" ) { options.new_year = float(atof(v)); }
        else if( a == "-tunnel" ) { options.tunnel = float(atof(v)); }
        else if( a == "-page" ) { options.page = atoi(v) - 1; }
        else if( a == "-detail" ) { options.detail = std::clamp(atoi(v), 1, 6); }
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
#if defined(__EMSCRIPTEN__)
    if( !sized ) {
        // All of the page
        width = EM_ASM_INT({ return window.innerWidth; });
        height = EM_ASM_INT({ return window.innerHeight; });
    }
#endif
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
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop(gamp::mainloop_void, 0, 1);
#else
    while( gamp::mainloop_default() ) { }
#endif
    return 0;
}
