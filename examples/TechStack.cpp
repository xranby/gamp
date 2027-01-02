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

// A presentation: what becomes of the many layers below a program with a window by gamp, by OpenJFX on gamp, and by
// FTLC AOT for OpenJDK, step by step. It is drawn by gamp itself, and its pages do what they tell of, where that is possible.
//
// Left and right, a click, a finger that swipes, or a dot below turn the pages. Up and down, or the wheel, change what a page shows, and
// space does what its blue line says. 1, 2 and 3 tell the story, how it works as well, and show the real plumbing of this very program.
// A goes on by itself, F takes the whole display, and Escape ends it. The animals like to be poked.
//
//   -page N      begins there, -level N is 1 or 2, -auto goes on by itself, -graph shows its own frames and memory at level 2
//   -shot FILE [-page N] [-level N] [-time SECONDS] [-knob V] [-toggle] [-poke]   writes a picture (PPM), and ends
//
// Where the numbers are from: doc/TechStack.md

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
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

#include "duke.hpp"

using namespace gamp::wt;
using namespace gamp::wt::event;
using namespace gamp::render;
using namespace gamp::render::gl;

namespace {

constexpr float pi = 3.14159265f;

float smooth(float a, float b, float v) {
    v = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
    return v * v * (3 - 2 * v);
}
float mix(float a, float b, float k) { return a + (b - a) * k; }

struct Color { float r, g, b; };
Color mix(Color a, Color b, float k) { return {mix(a.r, b.r, k), mix(a.g, b.g, k), mix(a.b, b.b, k)}; }

// Each has one color on all pages.
constexpr Color paper{0.945f, 0.950f, 0.975f}, ink{0.04f, 0.05f, 0.27f}, white{1, 1, 1};
constexpr Color of_gamp{0.17f, 0.27f, 0.84f}, of_ftlc{0.87f, 0.28f, 0.12f}, of_openjfx{0.03f, 0.47f, 0.46f}, of_java{0.95f, 0.66f, 0.16f};
constexpr Color of_system{0.70f, 0.73f, 0.82f}, of_others{0.47f, 0.40f, 0.58f}, of_gcc{0.50f, 0.53f, 0.64f};

//
// Measured: see doc/TechStack.md for how, and on what
//

namespace measured {
    constexpr float first_picture[4] = {1.51f, 0.26f, 0.10f, 0.62f};    // seconds, of the small umbrella: on the JVM, by FTLC AOT, by gamp alone, and that in a page
    constexpr float memory[3] = {182, 129, 67};            // MB, of the same: and by gamp alone
    // Frames per second, of one umbrella that turns and of a thousand: on the JVM, by FTLC AOT, that in a page, by gamp alone, and that in a page
    constexpr float one_umbrella[5] = {829, 859, 249, 19665, 1032}, many_umbrellas[5] = {114, 58, 24, 1092, 404};
    // The same of a thousand, since the program was started, for each quarter of a second; and its resident memory in MB, but of pages
    constexpr int quarters = 48;
    struct Curve { const char* name; Color c; short frames[quarters], memory[quarters]; };
    constexpr Curve curves[] = {
        {"HotSpot", of_java, {0, 0, 0, 0, 0, 6, 6, 8, 8, 7, 8, 32, 71, 88, 100, 103, 95, 102, 110, 107, 98, 114, 112, 101, 105, 109, 118, 104, 112, 114, 115, 107, 112, 119, 111, 118, 116, 115, 113, 111, 109, 103, 121, 113, 117, 118, 115, 108}, {63, 146, 175, 194, 219, 229, 232, 235, 236, 237, 237, 239, 244, 247, 248, 250, 257, 267, 272, 268, 270, 270, 272, 278, 283, 288, 296, 285, 275, 275, 274, 280, 287, 293, 296, 297, 301, 309, 293, 292, 298, 303, 305, 305, 306, 313, 319, 324}},
        {"HotSpot with FTLC", {0.50f, 0.34f, 0.10f}, {0, 0, 0, 0, 0, 24, 36, 38, 36, 37, 37, 37, 37, 38, 37, 37, 33, 37, 37, 37, 39, 37, 38, 38, 37, 39, 37, 35, 35, 34, 37, 37, 38, 37, 34, 37, 33, 37, 38, 36, 34, 38, 37, 35, 36, 37, 36, 36}, {60, 142, 151, 185, 196, 201, 203, 204, 203, 203, 204, 204, 205, 205, 204, 205, 205, 205, 204, 205, 205, 204, 204, 204, 204, 205, 205, 206, 205, 205, 204, 205, 205, 204, 205, 205, 206, 204, 204, 206, 205, 206, 205, 204, 204, 204, 205, 206}},
        {"libjvm.so by FTLC", {0.62f, 0.12f, 0.35f}, {0, 42, 54, 56, 54, 47, 59, 55, 55, 54, 50, 56, 54, 54, 54, 53, 47, 36, 55, 59, 49, 56, 46, 56, 51, 49, 55, 54, 53, 52, 53, 51, 51, 57, 51, 52, 51, 55, 55, 53, 51, 54, 57, 53, 54, 46, 44, 46}, {155, 164, 171, 177, 181, 181, 183, 186, 191, 197, 203, 208, 210, 212, 214, 217, 219, 221, 222, 222, 223, 226, 228, 231, 233, 234, 234, 235, 237, 240, 243, 245, 247, 247, 247, 249, 251, 254, 257, 259, 260, 260, 262, 264, 266, 270, 273, 274}},
        {"FTLC AOT", of_ftlc, {63, 66, 63, 60, 63, 61, 62, 55, 57, 58, 52, 60, 60, 59, 59, 59, 61, 62, 65, 61, 62, 64, 59, 62, 59, 58, 63, 56, 63, 55, 40, 58, 54, 63, 63, 62, 58, 58, 60, 61, 55, 55, 54, 60, 56, 60, 60, 56}, {136, 146, 153, 160, 162, 162, 167, 171, 177, 186, 191, 192, 192, 196, 198, 202, 204, 208, 210, 210, 212, 214, 218, 220, 224, 226, 226, 226, 230, 234, 234, 238, 240, 240, 240, 244, 246, 250, 254, 254, 254, 256, 258, 260, 264, 266, 270, 270}},
        {"FTLC AOT, WebAssembly", {0.95f, 0.58f, 0.46f}, {0, 0, 0, 0, 0, 8, 8, 12, 12, 12, 20, 20, 12, 16, 12, 20, 20, 20, 20, 20, 24, 20, 20, 20, 20, 24, 20, 20, 20, 24, 24, 20, 24, 20, 24, 24, 24, 20, 20, 20, 24, 20, 24, 24, 24, 24, 24, 20}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {"only gamp", of_gamp, {1637, 1278, 1219, 1151, 1255, 1168, 1215, 1162, 1159, 1164, 1216, 1094, 1201, 1150, 1091, 1251, 1083, 1045, 1093, 1118, 1122, 1109, 1317, 1172, 1250, 1317, 1042, 1150, 1110, 1095, 1073, 1049, 1046, 1099, 1135, 1222, 1055, 1221, 1126, 1109, 1200, 1044, 1038, 1089, 1049, 1062, 1062, 1170}, {86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86, 86}},
        {"only gamp, WebAssembly", {0.55f, 0.62f, 0.93f}, {0, 0, 76, 424, 408, 388, 400, 440, 428, 460, 504, 444, 304, 276, 336, 336, 332, 388, 412, 404, 476, 428, 348, 452, 436, 372, 420, 388, 428, 356, 376, 408, 400, 372, 408, 420, 384, 420, 388, 424, 424, 412, 344, 436, 380, 412, 396, 284}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}
    };
    // Of a system with nothing but one application, in a virtual machine: seconds since the kernel began until it starts the first program,
    // until there are graphics, and until the first picture; and its size in MB, without the kernel
    struct Boot { const char* name; float first, graphics, picture, size, memory; };
    constexpr Boot boots[] = {{"OpenJFX on a JVM", 1.2f, 1.3f, 7.5f, 54, 264}, {"OpenJFX by FTLC", 0.8f, 0.9f, 3.2f, 27, 171}, {"gamp alone", 0.5f, 0.7f, 1.6f, 19, 57}};
}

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
            std::rotate(c.begin(), std::find_if(c.begin(), c.end(), [](const Corner& q) { return q.on; }), c.end());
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
    constexpr int parts = 24;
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

Contour dome() { return {{-1, 0, true}, {1, 0, true}, {1, 0.56f, false}, {0.70f, 0.78f, true}, {0.42f, 1, false}, {0, 1, true}, {-0.42f, 1, false}, {-0.70f, 0.78f, true}, {-1, 0.56f, false}}; }
/** With round corners; its left and low one is at 0. */
Contour rounded(float w, float h, float r) {
    return {{r, 0, true}, {w - r, 0, true}, {w, 0, false}, {w, r, true}, {w, h - r, true}, {w, h, false}, {w - r, h, true},
            {r, h, true}, {0, h, false}, {0, h - r, true}, {0, r, true}, {0, 0, false}};
}

/** Whether (x, y) is within the contours of a glyph. */
bool within(const std::vector<Contour>& contours, float x, float y) {
    int turns = 0;
    const auto edge = [&](float ax, float ay, float bx, float by) {
        if( ( ay <= y ) != ( by <= y ) && ( x < ax + ( y - ay ) / ( by - ay ) * ( bx - ax ) ) ) {
            turns += by > ay ? 1 : -1;
        }
    };
    for(const Contour& c : contours) {
        for(size_t k = 0; k < c.size(); ++k) {
            const Corner &a = c[k], &b = c[(k + 1) % c.size()];
            if( b.on ) {
                edge(a.x, a.y, b.x, b.y);
                continue;
            }
            const Corner& e = c[(k + 2) % c.size()];
            float px = a.x, py = a.y;
            for(int i = 1; i <= 8; ++i) {
                const float t = float(i) / 8, qx = mix(mix(a.x, b.x, t), mix(b.x, e.x, t), t), qy = mix(mix(a.y, b.y, t), mix(b.y, e.y, t), t);
                edge(px, py, qx, qy);
                px = qx, py = qy;
            }
            ++k;
        }
    }
    return turns != 0;
}

//
// Shaders
//

#define PRECISION "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"

const char* const curve_vertex = R"(
attribute vec4 point;
uniform vec4 axes;    // where its x and its y go
uniform vec2 place;
uniform vec2 fit;     // from units to the window
uniform vec3 light;    // how bright it is where y is 0, and how much that changes with y and x
varying vec2 curve;
varying float lit;
void main() {
    curve = point.zw;
    lit = light.x + light.y * point.y + light.z * point.x;
    gl_Position = vec4((point.x * axes.xy + point.y * axes.zw + place) * fit, 0.0, 1.0);
}
)";
// gamp's curverenderer01-pass1-curve_simple.glsl
const char* const curve_fragment = "#extension GL_OES_standard_derivatives : enable\n" PRECISION R"(
varying vec2 curve;
varying float lit;
uniform vec4 color, outer;   // premultiplied. The second is for what of a curve's triangle is outside of it.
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
    gl_FragColor = mix(outer, vec4(min(color.rgb * lit, vec3(color.a)), color.a), a);
}
)";
// Something round: a ball that is pressed flat, or a limb, which is a ball that was moved along a line. The light comes from the left and above.
const char* const round_vertex = R"(
attribute vec4 point;        // a unit square
uniform vec4 axes;           // in units of its radius
uniform vec2 place, fit;
uniform float along;         // half the way it was moved
varying vec2 at;
void main() {
    at = (point.xy * 2.0 - 1.0) * vec2(1.06 + along, 1.06);
    gl_Position = vec4((at.x * axes.xy + at.y * axes.zw + place) * fit, 0.0, 1.0);
}
)";
const char* const round_fragment = PRECISION R"(
varying vec2 at;
uniform vec4 color;
uniform vec4 sun;            // where the light is, turned as this is, and how much it shines
uniform float along, edge, fur, soft;
void main() {
    vec2 p = vec2(at.x - clamp(at.x, -along, along), at.y);
    float r = length(p);
    if( soft > 0.0 ) {       // a shadow on the ground, or a light in the air
        float a = max(0.0, 1.0 - r);
        gl_FragColor = color * (a * a * (3.0 - 2.0 * a));
        return;
    }
    float a = clamp((1.0 - r) / edge + 0.5, 0.0, 1.0);
    vec3 n = normalize(vec3(p, 0.75 * sqrt(max(0.0, 1.02 - r * r))));
    float d = dot(n, sun.xyz);
    float l = 0.66 + 0.42 * max(d, 0.0) + 0.10 * smoothstep(0.55, 1.0, r) * max(-d, 0.0);
    vec2 h = fract(floor(at * vec2(9.0, 26.0)) * vec2(0.1031, 0.1130));
    h += dot(h, h.yx + 33.33);
    l *= 1.0 + fur * (fract((h.x + h.y) * h.x) - 0.5);
    float shine = sun.w * pow(max(0.0, dot(n, normalize(sun.xyz + vec3(0.0, 0.0, 1.0)))), 28.0);
    gl_FragColor = vec4(min(color.rgb * l + shine * color.a, vec3(color.a)), color.a) * a;
}
)";
// A glass prism. For each pixel a ray goes into it, is bent by each face as glass bends red, green and blue, is thrown back where it comes too flat, and
// sees in the end what is around: a bright room with a window. What the first face mirrors is added to that.
const char* const glass_vertex = R"(
attribute vec4 point;        // a unit square
uniform vec4 axes;
uniform vec2 place, fit;
varying vec2 at;
void main() {
    at = point.xy * 2.0 - 1.0;
    gl_Position = vec4((at.x * axes.xy + at.y * axes.zw + place) * fit, 0.0, 1.0);
}
)";
const char* const glass_fragment = PRECISION R"(
varying vec2 at;
uniform float time, alpha, layer, beam;   // layer: 0 the glass, 1 what shines on it, 2 light behind it that has been taken apart
const vec3 right = vec3(0.882, 0.471, 0.0), left = vec3(-0.882, 0.471, 0.0), below = vec3(0.0, -1.0, 0.0), front = vec3(0.0, 0.0, 1.0);
const float side = 0.2586, foot = 0.5, deep = 0.30;
vec3 spectrum(float v) {     // from red at -1 to violet at 1
    float x = clamp(v * 0.5 + 0.5, 0.0, 1.0);
    return clamp(vec3(1.5 - abs(4.0 * x - 0.55) + 0.55 * smoothstep(0.82, 1.0, x), 1.5 - abs(4.0 * x - 1.75), 1.5 - abs(4.0 * x - 3.1)), 0.0, 1.0);
}
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 h = fract(sin(vec4(dot(i, vec2(12.99, 78.23)), dot(i + vec2(1.0, 0.0), vec2(12.99, 78.23)), dot(i + vec2(0.0, 1.0), vec2(12.99, 78.23)), dot(i + 1.0, vec2(12.99, 78.23)))) * 437.585);
    return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}
vec3 turned(vec3 v) {        // the prism is seen a little from above and from its right
    v = vec3(v.x, 0.985 * v.y + 0.174 * v.z, 0.985 * v.z - 0.174 * v.y);
    return vec3(0.906 * v.x + 0.423 * v.z, v.y, 0.906 * v.z - 0.423 * v.x);
}
vec3 around(vec3 d) {
    vec3 c = mix(vec3(0.50, 0.54, 0.76), vec3(0.98, 0.985, 1.0), smoothstep(-0.7, 0.6, d.y));
    c *= 1.0 - 0.50 * smoothstep(0.22, 0.0, abs(d.y + 0.10));
    c += vec3(0.50, 0.32, 0.02) * smoothstep(0.55, 1.0, -d.x) + vec3(0.52, 0.10, 0.03) * smoothstep(0.5, 1.0, d.x);
    vec2 w = vec2(dot(d, vec3(0.78, 0.0, -0.62)), d.y) - vec2(-0.30, 0.52);       // a window with four panes
    float pane = smoothstep(0.24, 0.21, abs(w.x)) * smoothstep(0.24, 0.21, abs(w.y)) * smoothstep(0.008, 0.022, abs(w.x)) * smoothstep(0.008, 0.022, abs(w.y));
    float strip = smoothstep(0.05, 0.0, abs(d.x * 0.8 + d.y * 0.35 - 0.34 - 0.10 * sin(time * 0.5)));
    c += 1.1 * pane + 0.55 * strip;
    return mix(c, vec3(0.955, 0.962, 0.990), 0.94 * smoothstep(0.80, 0.985, dot(d, vec3(-0.423 * 0.985, -0.174, -0.906 * 0.985))));  // straight behind it is the page
}
void face(vec3 n, float r, vec3 o, vec3 d, inout float near, inout float next, inout float far, inout vec3 normal) {
    float a = dot(n, d), t = (r - dot(n, o)) / (abs(a) < 1e-5 ? 1e-5 : a);
    if( a < 0.0 ) { if( t > near ) { next = near; near = t; normal = n; } else { next = max(next, t); } } else { far = min(far, t); }
}
void wall(vec3 n, float r, vec3 o, vec3 d, inout float far, inout vec3 normal) {
    float a = dot(n, d), t = (r - dot(n, o)) / max(a, 1e-5);
    if( a > 1e-4 && t < far ) { far = t; normal = n; }
}
vec3 through(vec3 o, vec3 d, vec3 n, float bends, out float way) {  // the direction in which it leaves
    d = refract(d, n, 1.0 / bends);
    way = 0.0;
    for(int i = 0; i < 4; ++i) {
        float far = 9.0;
        vec3 m = front;
        o += d * 0.002;
        wall(right, side, o, d, far, m); wall(left, side, o, d, far, m); wall(below, foot, o, d, far, m); wall(front, deep, o, d, far, m); wall(-front, deep, o, d, far, m);
        o += d * far;
        way += far;
        vec3 out_ = refract(d, -m, bends);
        if( dot(out_, out_) > 0.5 ) { return out_; }
        d = reflect(d, -m);
    }
    return d;
}
void main() {
    if( layer > 1.5 ) {
        float x = at.x * 0.5 + 0.5, v = at.y / mix(0.10, 0.95, x);
        float a = (1.0 - smoothstep(0.55, 1.0, abs(v))) * smoothstep(0.0, 0.06, x) * (1.0 - smoothstep(0.35, 1.0, x)) * (0.86 + 0.14 * noise(vec2(x * 9.0 - time * 2.5, v * 5.0)));
        gl_FragColor = vec4(spectrum(v), 1.0) * (0.50 * a * alpha);
        return;
    }
    vec3 o = turned(vec3(at * 0.85, 3.0)), d = turned(vec3(0.0, 0.0, -1.0)), n = front;
    float near = -99.0, next = -99.0, far = 99.0;
    face(right, side, o, d, near, next, far, n); face(left, side, o, d, near, next, far, n); face(below, foot, o, d, near, next, far, n);
    face(front, deep, o, d, near, next, far, n); face(-front, deep, o, d, near, next, far, n);
    float there = smoothstep(0.0, 0.020, far - near);
    if( there <= 0.0 ) { discard; }
    vec3 p = o + d * near;
    float flat_ = 1.0 + dot(d, n), mirror = 0.05 + 0.95 * flat_ * flat_ * flat_ * flat_ * flat_;
    float edge = smoothstep(0.050, 0.0, near - next) + 0.6 * smoothstep(0.045, 0.0, far - near);
    vec3 shine = around(reflect(d, n)) * mirror;
    // Where the dots come in and go out it glimmers, and the light between has its colors.
    float s = clamp((p.x + 0.34) / 0.68, 0.0, 1.0), v = (p.y - beam) / (0.040 + 0.10 * s);
    vec2 g = p.xy * 46.0 + vec2(time * 1.3, -time * 0.9);
    float glint = pow(noise(g) * noise(g * 1.9 + 7.0 - time), 4.0) * exp(-v * v * 0.35) * (0.35 + smoothstep(0.35, 0.0, s) + smoothstep(0.65, 1.0, s));
    if( layer > 0.5 ) {
        vec3 c = 0.60 * shine + vec3(1.0, 0.97, 0.94) * (0.55 * edge + 9.0 * glint) + 0.13 * spectrum(-v * 0.8) * exp(-v * v * 0.9) * (0.8 + 0.2 * sin(time * 4.0 - p.x * 26.0));
        gl_FragColor = vec4(c, 0.12 * edge) * (there * alpha);
        return;
    }
    float way, w1, w2;
    vec3 c = vec3(around(through(p, d, n, 1.46, way)).r, around(through(p, d, n, 1.53, w1)).g, around(through(p, d, n, 1.61, w2)).b);
    c *= exp(-way * vec3(0.06, 0.40, 0.44));   // the glass is a little red
    c = c * (1.0 - mirror) + shine;
    gl_FragColor = vec4(min(c, vec3(1.0)), 1.0) * (0.90 * there * alpha);
}
)";
const char* const dot_vertex = R"(
attribute vec4 point;        // where, how large, and which of two colors
uniform vec2 place, fit;
uniform float size, pixels;
varying float tone;
void main() {
    tone = point.w;
    gl_Position = vec4((point.xy * size + place) * fit, 0.0, 1.0);
    gl_PointSize = point.z * pixels;
}
)";
const char* const dot_fragment = PRECISION R"(
varying float tone;
uniform vec4 first, second;
void main() {
    gl_FragColor = mix(first, second, clamp(tone, 0.0, 1.0)) * (1.0 - smoothstep(0.38, 0.5, length(gl_PointCoord - 0.5))) * min(1.0, 2.0 - tone);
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
        glLinkProgram(id);
        GLint ok = 0;
        glGetProgramiv(id, GL_LINK_STATUS, &ok);
        return ok != 0;
    }
    GLint operator[](const char* name) {
        const auto i = at.find(name);
        return i != at.end() ? i->second : at[name] = glGetUniformLocation(id, name);
    }
    void color(const char* name, Color c, float alpha) { glUniform4f((*this)[name], c.r * alpha, c.g * alpha, c.b * alpha, alpha); }
};

struct Mesh {
    GLuint buffer = 0;
    GLsizei count = 0;
    float width = 0;
};

//
// The pages
//

enum Page { opening, intro, before, replaced, inside, window, curves, fold, on_gamp, compiler, no_jvm, reached, by_name, later, beside, only_gamp, rewritten, steps, speed, prices, device, homes, possible, uses, licenses, support, now, credits, pages };
enum Level { advanced, expert, levels };
enum Kind { own, side, full };

struct PageText { const char* title; const char* text; const char* more; const char* does; float seconds; Kind kind; };
constexpr PageText page_texts[pages] = {
    {"", "", "", nullptr, 37, own},
    {"", "", "", nullptr, 38, own},
    {"What a window stands on",
     "An application for OpenJDK on Linux. Its window is made by OpenJFX, a toolkit for that. Each layer says what it is on its left side, and what compiled it on its right side.",
     "GTK opens the window. FreeType makes pixels of the letters. The JVM, which is the heart of OpenJDK, compiles the application while it runs. The GPU is no program: it is the electronics that draw.", nullptr, 22, side},
    {"gamp takes the place of two layers", "GTK opens the window, and FreeType makes pixels of the letters. gamp does both: it opens the window, and lets the GPU draw the letters from their curves.",
     "All that is above stays, and so do Linux and the GPU below. gamp is C++: gcc or clang compile it, and Emscripten makes WebAssembly of it, which are programs for the web.", "space shows it again", 24, full},
    {"Inside gamp", "Four parts of its own, and two things it stands on, so that the same source is at home in many places.", "", nullptr, 30, full},
    {"gamp: one window, wherever one is", "The same C++ source opens a window on a desktop, has all of a console, or is on the web.",
     "SDL2 knows how to get the window in each place, and OpenGL ES 2 is the same in all of them.", nullptr, 19, full},
    {"gamp: a letter is its curves", "One letter, twice. The left half was made of pixels once. The right half is drawn from its curves by the GPU, each time anew: it is sharp at any size.",
     "gamp cuts the outline into triangles. Those at its edge carry a curve, and the GPU decides for each pixel on which side of it that is.", "space shows its triangles", 27, side},
    {"gamp: how to fold an umbrella", "A gamp is an umbrella, and this one is made of 24 curves. While it folds all of them change, and gamp cuts them into triangles anew for each frame.",
     "The umbrella is also the test program here. Later a simple one, drawn once or a thousand times, shows how fast each of the ways is.", "a click or space folds and opens it, or pull at it", 30, side},
    {"Step one: OpenJFX on gamp", "The same application, moved onto gamp: the window, the keys, the mouse and all letters are gamp's now. No line of it changes.",
     "Typecast2, a part of gamp, reads the fonts. All of it is one file, a jar, for the processors of PCs and of phones, x86-64 and arm64. A console is enough.", nullptr, 22, side},
    {"FTLC: a new compiler", "It compiles C and C++, and speeds up agentic loops: an AI agent writes, compiles, looks, and begins again. A round takes seconds, not minutes.", "It is young. But cubs grow fast.", nullptr, 34, full},
    {"Step two: one program", "FTLC AOT for OpenJDK compiles the application, OpenJFX and OpenJDK's library ahead of time, with gamp, to one program. No JVM is needed.",
     "What is left of the JVM is small: a collector for the memory, threads, and exceptions.", nullptr, 22, side},
    {"How FTLC AOT compiles OpenJFX programs", "All the source goes into FTLC AOT. It begins where your program starts, at main, and follows each call. Java that is called becomes C++, and that the program. What nobody calls is left out.", "", nullptr, 22, full},
    {"How FTLC AOT resolves hard JVM features", "The hardest one: a JVM can look up a class by its name while it runs. FTLC AOT has to know such names before, and has them in a list. The others are below.",
     "", "space asks for another name", 27, full},
    {"A running program loads a jar", "It asks for a class that it does not have. FTLC finds that on the class path, and compiles it just then: JIT, just in time.",
     "The rest of the program goes on. Large ones, such as those with OpenJFX, cannot do this yet.", "space asks for the next one", 30, full},
    {"If it has to be a JVM", "HotSpot is the JVM that OpenJDK has. FTLC can work inside it, or stand beside it and take its place.", "", nullptr, 30, full},
    {"Step three: directly on gamp", "Your application opens its window by gamp, and draws with it. Nothing is between them: no toolkit, no library of a language, no JVM.",
     "One can get here one view after the other, as Java can call C++ that is compiled into the same program. This presentation is one: 1.5 MB.", nullptr, 22, side},
    {"One source, told again", "The same small program twice: an umbrella that counts how often it is pressed. Each color is the same thought on both sides.",
     "OpenJFX brings a scene that draws itself. With only gamp the program draws, and has the shader and the letters in its own source.", "space presses it", 30, full},
    {"Step by step to only gamp", "No step has to be the last, and each one pays for itself. This is the same application each time, on a system with nothing else.",
     "Between the last two, one view after the other can become C++ that gamp draws, while the rest stays.", nullptr, 27, full},
    {"From the start to full speed", "The test program with 1000 umbrellas, as fast as each way can draw them: frames per second and memory since it was started, in real time.",
     "A JVM learns while it runs. What is compiled ahead of time has nothing to learn.", "space starts again", 30, full},
    {"What it gives, and what it takes", "Measured by the test program, the umbrella: how it starts, what it takes, and how often it can be drawn.", "", nullptr, 30, full},
    {"A device of its own", "Linux, one small program that starts first, and the application. No login, no desktop, no package manager to look after.",
     "", "space boots again", 30, full},
    {"One source, four homes", "One application for OpenJDK. Its source is one file for all of them:", "", nullptr, 22, full},
    {"What is possible now", "", "", nullptr, 27, full},
    {"Who gains what", "", "", nullptr, 30, full},
    {"Before you ship it: licenses", "", "", nullptr, 30, full},
    {"Support", "gamp was created by Jausoft. Who wants to build on it finds help there.", "", nullptr, 24, full},
    {"The stack now", "", "", nullptr, 32, full},
    {"", "", "", nullptr, 81, own},
};
constexpr const char* level_names[] = {"advanced", "expert"};

constexpr const char* web_jausoft = "https://jausoft.com/";
constexpr const char* web_gamp = "https://jausoft.com/cgit/gamp.git/about/";
constexpr const char* web_pages = "https://xranby.github.io/gamp/";

struct Options {
    std::string shot;
    int page = 0, level = advanced;
    float time = 20, knob = -1;
    bool toggle = false, automatic = false, poke = false, graph = false;
};

struct Rect { float x, y, w, h; };

/** A card of text: on the pages that have many */
struct Card { const char* title; const char* text; Color c; };
constexpr Card use_cards[] = {
    {"A kiosk, a machine, an instrument", "has a system of its own that is there in seconds, and nothing to log in to. Compiled, or only gamp.", of_gamp},
    {"A tool that starts many times a day", "is there in a quarter of a second, and not after one and a half. Compiled, with no line changed.", of_ftlc},
    {"Forms, tables and data", "keep OpenJFX and all that is written for it. The new jar is enough, and may be the last step.", of_openjfx},
    {"Something to show", "goes to the web: nobody has to install it, and no server has to run it.", of_gamp},
    {"Plots, maps, drawing", "are a view of their own. That one becomes gamp, and the forms about it stay.", of_gamp},
    {"Long computing on many cores", "stays on the JVM: it compiles for what it sees, and uses all cores.", of_java},
};
constexpr Card license_cards[] = {
    {"gamp and Typecast2: MIT", "So is jaulib, the library below them. Use them for anything. Keep the notice with your copies.", of_gamp},
    {"FTLC: MIT", "What its library leaves in your program asks for nothing, not even a notice.", of_ftlc},
    {"OpenJDK, OpenJFX: GPL 2", "with the Classpath Exception: your application has its own license. For theirs, offer the source with your changes, and give the text along.", of_openjfx},
    {"The web is shipping, too", "Each visitor gets a copy. So the licenses, and where the source is, belong beside it.", of_gamp},
    {"Fonts have licenses", "Lato, which you read here, has the SIL Open Font License. Give its text along, and do not sell a font by itself.", of_others},
    {"A device has more of them", "Linux is GPL 2: offer its source. GTK and the system's C library are LGPL, the GPU's driver is MIT, and firmware has its own terms.", of_system},
    {"Names are not code", "Java and OpenJDK are trademarks of Oracle. The license of a source gives no right to a name.", of_java},
    {"A reminder, no legal advice", "The files themselves are what counts. Read them before you ship, and again when a part is new.", of_gcc},
};
struct Item { const char* what; const char* more; };
struct List { const char* name; Color c; Item items[3]; };
/** What FTLC is, and what came to it here */
constexpr List of_the_compiler[2] = {
    {"What it is", of_ftlc, {{"A single pass.", "It reads all C and C++ sources and writes the program: no object files, no assembler, no linker."},
                             {"AOT, ahead of time.", "It makes programs and libraries for Linux, and WebAssembly."},
                             {"JIT, just in time.", "It makes code for a program that is running already."}}},
    {"What gamp added to it", of_gamp, {{"Shared libraries.", "Programs load them, and FTLC makes them, on Linux for x86-64 and arm64."},
                                        {"FTLC AOT for OpenJDK.", "Java and OpenJFX applications become one program, also as WebAssembly, and need no JVM."},
                                        {"A library for JIT compilers.", "libftlcjit.so is its optimizer and code generator."}}}};
/** Two ways to have it where a JVM is wanted */
constexpr List of_the_jvm[2] = {
    {"Inside HotSpot", of_java, {{"FTLC is its JIT compiler.", "HotSpot runs a method step by step at first. What runs often FTLC compiles, while the application runs."},
                                 {"Its garbage collectors stay.", "Each of them works with FTLC's code."},
                                 {"All else stays, too.", "What FTLC cannot compile yet still runs step by step."}}},
    {"Beside HotSpot", of_ftlc, {{"Another libjvm.so.", "The java command loads it in HotSpot's place: java -XXaltjvm=DIR."},
                                 {"Compiled at the first start, and kept.", "FTLC AOT does it, once. The next start has nothing to compile."},
                                 {"A garbage collector of its own.", "It marks what is in use, and sweeps the rest. One thread runs Java at a time."}}}};
struct Change { const char* what; const char* before; const char* now; };
constexpr Change changes[] = {
    {"OpenJFX on the web", "a server runs it, and the browser shows it", "the browser runs it by itself, as WebAssembly: 6 MB to load"},
    {"One jar for all Linux", "a build for desktops, and others for devices", "the same jar on a desktop and on a console, x86-64 and arm64"},
    {"A system on a card", "314 MB of files, and a service for everything", "16 MB for a Raspberry Pi 3, and 13 to boot it"},
    {"A letter that grows", "pixels, made anew for each size", "the same triangles, from a dot to a wall"},
};
struct Thanks { const char* name; const char* license; const char* people; };
constexpr Thanks all_thanks[] = {
    {"gamp", "MIT License", "Sven Göthel, Svenson Han Göthel, Xerxes Rånby"},
    {"jaulib", "MIT License", "Sven Göthel"},
    {"Curves by the GPU", "a paper on NURBS", "Rami Santina"},
    {"Typecast2", "Apache License 2.0 or MIT License", "David Schweinsberg, Sven Göthel"},
    {"FTLC", "MIT License", "Rysana"},
    {"OpenJDK and OpenJFX", "GPL 2 with the Classpath Exception", "all who write, review and test them"},
    {"GCC, LLVM and Emscripten", "GPL 3, Apache License 2.0, MIT License", "Richard Stallman, Chris Lattner, Vikram Adve, Alon Zakai, and very many others"},
    {"SDL", "zlib License", "Sam Lantinga and contributors"},
    {"Mesa", "MIT License", "Brian Paul and contributors"},
    {"Linux", "GPL 2", "Linus Torvalds and contributors"},
    {"Lato", "SIL Open Font License", "Łukasz Dziedzic"},
    {"Duke", "BSD License", "Joe Palrang"},
    {"JogAmp", "where gamp comes from", "Sven Göthel and the community, since 2009"},
    {"This presentation", "MIT License", "Xerxes Rånby, with Claude: an experiment on a branch. gamp itself is Sven Göthel's."},
    {"and you", "", "for watching"},
};

//
// All of it
//

class Deck : public RenderListener {
    typedef jau::font::typecast2::Font<Contours> Font;

    Options m_options;
    Builder m_builder;
    std::unique_ptr<Font> m_font, m_bold;
    Program m_curve, m_dot, m_round, m_glass;
    float m_fur = 0.05f, m_shine = 0.10f;    // of what is round
    std::map<std::string, Mesh> m_texts;
    std::map<std::string, std::vector<std::string>> m_wrapped;
    std::map<std::pair<int, int>, Mesh> m_boxes;
    Mesh m_square, m_disc, m_ring, m_umbrella, m_dome, m_tail, m_letter, m_letter_edges, m_cells[8];
    GLuint m_flying = 0;
    float m_letter_x = 0, m_letter_y = 0;   // on a curve of it
    static constexpr int cells = 24;

    int m_width = 1, m_height = 1;
    float m_unit = 1;                       // pixels
    bool m_tall = false;                    // as a phone is held
    std::string m_renderer, m_version, m_driver;
    float m_now = 0, m_time = 0, m_page_time = 0, m_still = 9;
    float m_frame_ms = 16;
    std::string m_numbers[2];               // of the pictures, as shown until then
    float m_numbers_until = 0;
    int m_draws = 0, m_drawn = 0, m_draws_shown = 0, m_drawn_shown = 0;
    int m_page = intro, m_from = -1, m_level = advanced;
    bool m_auto = false, m_toggled[pages] = {};
    int m_presses = 0;
    float m_pressed_for = 9;
    Mesh m_small, m_jausoft[3];
    std::vector<Point> m_jausoft_points[3];
    GLuint m_moving = 0;
    float m_knob[pages] = {}, m_shown[pages] = {};
    float m_mouse_x = -9, m_mouse_y = -9, m_pressed_x = 0, m_pressed_y = 0;
    bool m_pressed = false, m_sliding = false;
    SDL_Cursor* m_hand = nullptr;
    struct Button { float x, y, width, height; std::function<void()> press; };
    std::vector<Button> m_buttons;
    Rect m_slider{0, 0, 0, 0};              // the umbrella that is pulled at
    bool m_pulled = false;                  // somebody did
    float m_held = 0;

    int m_poked = -1;                       // which animal of the page speaks, and since when
    float m_poked_time = 99;
    int m_thought = 0;                      // which of its thoughts
    int m_animal = 0;                       // the next on this page

    float m_picked_time = 9;
    int m_loaded = 1;                       // jars that the running program has asked for

    /** A layer of the stack: it goes to where the page has it. */
    enum Layer { hardware, system, gtk, pixels, curves_, vm, openjfx, application, layers };
    struct Place { float y = 0, there = 0, x = 0; };
    Place m_layers[layers];
    float m_fused = 0;                      // how much they are one

    /** Where what is drawn goes: to a place, as large, and turned. */
    struct Frame { float x = 0, y = 0, ax = 1, ay = 0, bx = 0, by = 1; } m_frame;
    std::vector<Frame> m_frames;
    void push(float x, float y, float sx, float sy, float angle = 0) {
        m_frames.push_back(m_frame);
        const Frame f = m_frame;
        const float c = std::cos(angle), s = std::sin(angle);
        m_frame.x = f.x + x * f.ax + y * f.bx, m_frame.y = f.y + x * f.ay + y * f.by;
        m_frame.ax = sx * ( c * f.ax + s * f.bx ), m_frame.ay = sx * ( c * f.ay + s * f.by );
        m_frame.bx = sy * ( -s * f.ax + c * f.bx ), m_frame.by = sy * ( -s * f.ay + c * f.by );
    }
    void pop() { m_frame = m_frames.back(); m_frames.pop_back(); }
    /** What is drawn for a width and a height, as large as it can be in r. */
    void fitted(const Rect& r, float w, float h, const std::function<void()>& f, float align = 0.5f, float across = 0) {
        const float s = std::max(0.05f, std::min(r.w / w, r.h / h));
        push(r.x + ( r.w - w * s ) * across, r.y + ( r.h - h * s ) * align, s, s);
        f();
        pop();
    }

  public:
    Deck(Options o) : RenderListener(RenderListener::Private()), m_options(std::move(o)) {
        m_level = m_options.level;
        m_page = m_options.page;
        m_auto = m_options.automatic;
        m_meter = m_options.graph;
        m_knob[curves] = m_shown[curves] = 1.2f;
    }

    bool prepare() {
        const std::string own_font = gamp::resolve_asset("fonts/freefont/FreeSansBold.ttf");
        const auto load = [&](std::unique_ptr<Font>& to, const char* name) {
            for(const std::string& path : {getenv("GAMP_OWN_FONT") ? std::string() : std::string("/usr/share/fonts/truetype/lato/") + name, own_font}) {
                if( ::access(path.c_str(), R_OK) == 0 ) {
                    to = std::make_unique<Font>(m_builder, path);
                    if( to->isValid() ) {
                        return true;
                    }
                }
            }
            return false;
        };
        if( !load(m_font, "Lato-Regular.ttf") || !load(m_bold, "Lato-Black.ttf") ) {
            fprintf(stderr, "no font\n");
            return false;
        }
        return true;
    }

    bool init(const WindowSRef& win, const jau::fraction_timespec& when) override {
        m_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));               // NOLINT
        m_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));                 // NOLINT
        if( const size_t end = m_renderer.find(" ("); end != std::string::npos ) {
            m_renderer.resize(end);
        }
        m_driver = SDL_GetCurrentVideoDriver();
        if( !m_curve.make(curve_vertex, curve_fragment) || !m_dot.make(dot_vertex, dot_fragment) || !m_round.make(round_vertex, round_fragment) || !m_glass.make(glass_vertex, glass_fragment) ) {
            win->dispose(when);
            return false;
        }
        m_square = mesh({{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {1, 1, 0, 0}});
        m_disc = filled({ellipse(1, false)});
        m_ring = filled({ellipse(1, false), ellipse(0.78f, true)});
        m_umbrella = filled(umbrella());
        // Jausoft's logo as triangles: the last three parts of what NewYear2027 keeps, see there and logos.hpp
        std::ifstream logo(gamp::resolve_asset("demos/images/techstack/jausoft.bin"), std::ios::binary);
        for(int i = 0; i < 3; ++i) {
            uint32_t head[2] = {0, 0};
            if( !logo.read(reinterpret_cast<char*>(head), sizeof(head)) || head[1] > 100000 ) { break; }  // NOLINT
            for(uint32_t k = 0; k < head[1]; ++k) {
                float xy[2] = {0, 0};
                logo.read(reinterpret_cast<char*>(xy), sizeof(xy));  // NOLINT
                m_jausoft_points[i].push_back({xy[0], xy[1], 0, 0});
            }
            m_jausoft[i] = mesh(m_jausoft_points[i]);
        }
        glGenBuffers(1, &m_flying);
        // That of Umbrella.cpp and Umbrella.java
        m_small = filled({{{-1, 0, true}, {-0.67f, 0.24f, false}, {-0.34f, 0, true}, {0, 0.24f, false}, {0.34f, 0, true}, {0.67f, 0.24f, false}, {1, 0, true}, {1, 1, false}, {0, 1, true}, {-1, 1, false}}});
        m_dome = filled({dome()});
        m_tail = filled({{{-0.5f, 0.10f, true}, {-0.12f, -0.42f, false}, {-0.75f, -1, true}, {0.52f, -0.62f, false}, {0.5f, 0.10f, true}}});
        glGenBuffers(1, &m_moving);
        letter();
        place(1000);
        glDisable(GL_DEPTH_TEST);
        if( !m_options.shot.empty() ) {
            if( m_options.knob >= 0 ) { m_knob[m_page] = m_shown[m_page] = m_options.knob; }
            m_toggled[m_page] = m_options.toggle;
            m_picked_time = 9;
            for(int i = 0; i < int(m_options.time * 30); ++i) { update(1.0f / 30); }
            if( m_options.poke ) { m_poked = 0, m_poked_time = 1; }
        }
        return true;
    }
    void dispose(const WindowSRef&, const jau::fraction_timespec&) override {}

    void reshape(const WindowSRef&, const jau::math::Recti& view, const jau::fraction_timespec&) override {
        m_width = std::max(1, view.width());
        m_height = std::max(1, view.height());
        m_tall = float(m_width) < 0.95f * float(m_height);
        m_unit = m_tall ? std::min(float(m_width) / 1.74f, float(m_height) / 2.75f) : std::min(float(m_width) / 3.2f, float(m_height) / 2);
    }

    void display(const WindowSRef& win, const jau::fraction_timespec& when) override {
        const float now_ = float(when.to_double());
        if( m_options.shot.empty() ) {
            // Whatever the pause was, nothing jumps.
            update(std::clamp(now_ - m_now, 0.0f, 0.1f));
            m_frame_ms = mix(m_frame_ms, std::clamp(now_ - m_now, 0.0f, 1.0f) * 1000, 0.05f);
            watch(std::clamp(now_ - m_now, 0.0f, 1.0f));
        }
        m_now = now_;
        draw();
        if( !m_options.shot.empty() ) {
            draw();  // now it is known how much that was
            write_picture(m_options.shot);
            win->dispose(when);
        }
    }

    void key(const WindowSRef& win, VKeyCode k, const jau::fraction_timespec& when) {
        switch( k ) {
            case VKeyCode::VK_RIGHT: case VKeyCode::VK_PAGE_DOWN: case VKeyCode::VK_ENTER: turn(1); break;
            case VKeyCode::VK_LEFT: case VKeyCode::VK_PAGE_UP: case VKeyCode::VK_BACK_SPACE: turn(-1); break;
            case VKeyCode::VK_HOME: go(intro); break;
            case VKeyCode::VK_END: go(pages - 1); break;
            case VKeyCode::VK_UP: change(1); break;
            case VKeyCode::VK_DOWN: change(-1); break;
            case VKeyCode::VK_SPACE: toggle(); break;
            case VKeyCode::VK_1: case VKeyCode::VK_2: tune(k == VKeyCode::VK_1 ? advanced : expert); break;
            case VKeyCode::VK_A: m_auto = !m_auto; break;
            case VKeyCode::VK_G: if( expert == m_level ) { m_meter = !m_meter; } break;
            case VKeyCode::VK_P: poke(0); break;
            case VKeyCode::VK_F: {
                SDL_Window* const w = reinterpret_cast<SDL_Window*>(win->windowHandle());  // NOLINT
                SDL_SetWindowFullscreen(w, SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                break;
            }
            case VKeyCode::VK_ESCAPE:
#if !defined(__EMSCRIPTEN__)
                win->dispose(when);
#endif
                (void)when;
                break;
            default: if( opening == m_page ) { turn(1); } break;
        }
    }
    void hover(float px, float py) {
        m_mouse_x = to_x(px), m_mouse_y = to_y(py);
        m_still = 0;
        if( m_meter_held ) { m_meter_by = {m_meter_from.x + m_mouse_x - m_pressed_x, m_meter_from.y + m_mouse_y - m_pressed_y}; }
        if( m_sliding ) {
            if( fold == m_page ) {
                m_knob[fold] = std::clamp(m_held - 1.3f * ( m_mouse_y - m_pressed_y ), 0.0f, 1.0f);
            }
        }
        if( !m_hand ) {
            m_hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
        }
        SDL_SetCursor(pointed() || on_slider() ? m_hand : SDL_GetDefaultCursor());
    }
    void press(float px, float py) {
        hover(px, py);
        m_pressed = true;
        m_pressed_x = m_mouse_x, m_pressed_y = m_mouse_y;
        const Rect& g = m_meter_is;
        m_meter_held = m_meter && expert == m_level && m_mouse_x > g.x && m_mouse_x < g.x + g.w && m_mouse_y > g.y && m_mouse_y < g.y + g.h;
        m_meter_from = m_meter_by;
        m_sliding = on_slider() && !pointed();
        m_held = m_knob[fold];
        m_pulled |= m_sliding;
        hover(px, py);
    }
    void release() {
        if( !m_pressed ) {
            return;
        }
        m_pressed = false;
        if( m_meter_held ) {
            m_meter_held = false;
            if( std::abs(m_mouse_x - m_pressed_x) + std::abs(m_mouse_y - m_pressed_y) < 0.03f ) { m_meter = false; }  // not dragged, but pressed
            return;
        }
        if( m_sliding ) {
            m_sliding = false;
            if( fold == m_page && std::abs(m_mouse_x - m_pressed_x) + std::abs(m_mouse_y - m_pressed_y) < 0.03f ) {
                m_knob[fold] = m_held > 0.5f ? 0.0f : 1.0f;  // not pulled, but pressed
            }
            return;
        }
        const float dx = m_mouse_x - m_pressed_x, dy = m_mouse_y - m_pressed_y;
        if( std::abs(dx) > 0.18f && std::abs(dx) > 1.5f * std::abs(dy) ) {
            turn(dx > 0 ? -1 : 1);
        } else if( std::abs(dy) > 0.18f ) {
            change(dy > 0 ? 1 : -1);
        } else if( const Button* const b = pointed() ) {
            // It may turn the page, and then there are other buttons.
            const std::function<void()> does = b->press;
            does();
        } else if( intro != m_page || m_mouse_x > 0.9f * half_width() ) {
            turn(m_mouse_x < -0.6f * half_width() ? -1 : 1);
        }
    }
    void change(float by) {
        if( curves == m_page ) {
            m_knob[curves] = std::clamp(m_knob[curves] + by * 0.5f, 0.0f, 6.0f);
        } else if( fold == m_page ) {
            m_pulled = true;
            m_knob[fold] = std::clamp(m_knob[fold] - by * 0.15f, 0.0f, 1.0f);
        } else if( by_name == m_page ) {
            m_knob[m_page] += by > 0 ? 1 : 2;
        }
    }

  private:
    float to_x(float px) const { return (px - float(m_width) / 2) / m_unit; }
    float to_y(float py) const { return (float(m_height) / 2 - py) / m_unit; }
    const Button* pointed() const {
        // The last is on top.
        for(size_t i = m_buttons.size(); i-- > 0; ) {
            const Button& b = m_buttons[i];
            if( m_mouse_x > b.x && m_mouse_x < b.x + b.width && m_mouse_y > b.y && m_mouse_y < b.y + b.height ) {
                return &b;
            }
        }
        return nullptr;
    }
    bool on_slider() const {
        return fold == m_page && m_mouse_x > m_slider.x - 0.03f && m_mouse_x < m_slider.x + m_slider.w + 0.03f && m_mouse_y > m_slider.y && m_mouse_y < m_slider.y + m_slider.h;
    }

    void tune(int level) { m_level = level; }
    void turn(int by) { go(m_page + by); }
    void go(int to) {
        to = std::clamp(to, 0, pages - 1);
        if( to == m_page ) {
            return;
        }
        m_from = m_page;
        m_page = to;
        m_page_time = 0;
        m_toggled[to] = false;
        m_loaded = 1;
        m_poked = -1;
    }
    void toggle() {
        switch( m_page ) {
            case later: m_loaded = m_loaded % 3 + 1; m_picked_time = 0; break;
            case by_name: m_knob[m_page] += 1; m_page_time = std::max(1.0f, m_page_time); m_picked_time = 0; break;
            case rewritten: ++m_presses; m_pressed_for = 0; break;
            case device: case replaced: case speed: m_page_time = 0.7f; break;
            case fold: m_pulled = true; m_knob[fold] = m_knob[fold] > 0.5f ? 0.0f : 1.0f; break;
            case curves: m_toggled[m_page] = !m_toggled[m_page]; break;
            default: turn(1); break;
        }
    }
    void poke(int which) {
        // Who is asked again has another thought.
        m_thought = which == m_poked ? m_thought + 1 : 0;
        m_poked = which;
        m_poked_time = 0;
    }


    //
    // The stack
    //

    static constexpr float thick = 0.135f, apart = 0.185f, tower_wide = 1.34f, tower_high = 1.675f;
    enum State { usual, with_gamp, one, alone };
    static constexpr float intro_step = 9.5f;  // seconds for each of them in the intro: one change at a time, and time to read
    State state() const {
        switch( m_page ) {
            // The intro tells it all, again and again.
            case intro: { const float at = std::fmod(m_page_time, 4 * intro_step); return State(int(at / intro_step)); }
            case before: return usual;
            case on_gamp: case compiler: return with_gamp;
            case only_gamp: return alone;
            default: return m_page < on_gamp ? usual : one;
        }
    }
    static Place wanted(Layer l, State s) {
        static constexpr int at[4][layers] = {{0, 1, 2, 3, -1, 4, 5, 6}, {0, 1, -1, -1, 2, 3, 4, 5}, {0, 1, -1, -1, 2, 3, 4, 5}, {0, 1, -1, -1, 2, -1, -1, 3}};
        Place p;
        const int level = at[s][l];
        p.there = level < 0 ? 0 : 1;
        p.x = level < 0 ? ( curves_ == l ? -0.5f : 0.5f ) : 0;
        p.y = level < 0 ? ( curves_ == l ? 2.0f : 2.5f ) * apart : s >= one && level > 1 ? 2 * apart + float(level - 2) * thick : float(level) * apart;
        return p;
    }
    void place(float dt) {
        const State s = state();
        const float k = 1 - std::exp(-dt * ( intro == m_page ? 1.7f : 3.5f ));
        for(int l = 0; l < layers; ++l) {
            const Place to = wanted(Layer(l), s);
            m_layers[l].x = mix(m_layers[l].x, to.x, k);
            m_layers[l].y = mix(m_layers[l].y, to.y, k);
            m_layers[l].there = mix(m_layers[l].there, to.there, k);
        }
        m_fused = mix(m_fused, s >= one ? 1.0f : 0.0f, k);
    }
    /** A plate seen from above its corner: its left side has what it is, its right side what compiled it. */
    void plate(float x, float y, float size, const char* what, const char* by, Color c, Color by_color, float alpha) {
        if( alpha <= 0.004f ) {
            return;
        }
        const float w = 0.66f * size, d = 0.215f * size, h = thick * size;
        const auto dark = [](Color q) { return 0.3f * q.r + 0.59f * q.g + 0.11f * q.b < 0.55f; };
        lit(0.90f, 0.16f);
        draw_by(m_square, x - w, y, w, -d, w, d, mix(c, white, 0.34f), alpha);
        lit(0.82f, 0.26f, -0.04f);
        draw_by(m_square, x - w, y - h, w, -d, 0, h, c, alpha);
        lit(0.72f, 0.22f, -0.06f);
        draw_by(m_square, x, y - d - h, w, d, 0, h, by_color, alpha);
        lit(1, 0);
        // The light catches its edges.
        line(x - w, y, x, y - d, 0.007f * size, white, 0.45f * alpha);
        line(x, y - d, x + w, y, 0.007f * size, white, 0.28f * alpha);
        line(x, y - d, x, y - d - h, 0.006f * size, white, 0.22f * alpha);
        const auto engrave = [&](const char* s, float from_x, float from_y, float ay, Color on, float letters) {
            const Mesh& m = text(s, true);
            letters = std::min(letters, ( w - 0.10f * size ) / std::max(0.1f, m.width));
            draw_by(m, from_x + 0.055f * size, from_y + ay * 0.055f * size + 0.040f * size, letters, ay * letters, 0, letters, dark(on) ? white : ink, alpha);
        };
        engrave(what, x - w, y - h, -d / w, c, 0.074f * size);
        engrave(by, x, y - d - h, d / w, by_color, 0.060f * size);
    }
    struct Look { const char* what; const char* by; Color c, by_color; };
    static Look look(Layer l, State s) {
        const bool all = s >= one;
        switch( l ) {
            case hardware: return {"The GPU", "hardware", mix(of_gcc, ink, 0.55f), mix(of_gcc, ink, 0.70f)};
            case system: return {"Linux", "gcc", of_system, of_gcc};
            case gtk: return {"GTK", "gcc", of_others, of_gcc};
            case pixels: return {"FreeType's pixels", "gcc", of_others, of_gcc};
            case curves_: return all ? Look{"gamp", "FTLC", of_gamp, of_ftlc} : Look{"gamp", "gcc, clang or Emscripten", of_gamp, of_gcc};
            case vm: return one == s ? Look{"OpenJDK's library", "FTLC", of_java, of_ftlc} : Look{"OpenJDK, the JVM", "gcc and javac", of_java, of_gcc};
            case openjfx: return one == s ? Look{"OpenJFX", "FTLC", of_openjfx, of_ftlc} : Look{"OpenJFX", "javac and gcc", of_openjfx, of_gcc};
            default: return {"Your application", all ? "FTLC" : "javac", ink, all ? of_ftlc : of_gcc};
        }
    }
    /** The moving one, in r. */
    void tower(const Rect& r) {
        const State s = state();
        fitted(r, tower_wide, tower_high, [&] {
            haze(tower_wide / 2 + 0.06f, 0.20f, 0.90f, 0.30f, ink, 0.42f);
            for(int l = 0; l < layers; ++l) {
                Look k = look(Layer(l), s);
                if( vm <= l ) {
                    k.by_color = mix(of_gcc, of_ftlc, m_fused);
                }
                // In the intro they come down one after the other.
                const float fall = intro == m_page ? 1 - smooth(0.3f + 0.50f * float(l), 1.3f + 0.50f * float(l), m_page_time) : 0;
                plate(tower_wide / 2 + m_layers[l].x, 0.215f + m_layers[l].y + thick + 3.4f * fall * fall, 1, k.what, k.by, k.c, k.by_color, smooth(0.02f, 0.9f, m_layers[l].there));
            }
        }, 0, 0.5f);
    }
    void still_tower(State s, const Rect& r) {
        fitted(r, tower_wide, tower_high, [&] {
            haze(tower_wide / 2 + 0.06f, 0.20f, 0.90f, 0.30f, ink, 0.42f);
            for(int l = 0; l < layers; ++l) {
                const Place p = wanted(Layer(l), s);
                const Look k = look(Layer(l), s);
                plate(tower_wide / 2, 0.215f + p.y + thick, 1, k.what, k.by, k.c, k.by_color, p.there);
            }
        }, 0, 0.5f);
    }

    void update(float dt) {
        m_time += dt;
        m_page_time += dt;
        m_still += dt;
        m_picked_time += dt;
        m_poked_time += dt;
        m_pressed_for += dt;
        // After a while one of them says something by itself.
        // One of them begins to talk, but not where it would cover what is to be read.
        if( m_poked < 0 && side != page_texts[m_page].kind && intro < m_page && credits != m_page && by_name != m_page && prices != m_page && possible != m_page && reached != m_page && compiler != m_page && speed != m_page && m_page_time > 3.2f && m_page_time - dt <= 3.2f ) { poke(0); }
        // In a page it may have come meanwhile.
        place(dt);
        if( fold == m_page && !m_pulled ) { m_knob[fold] = std::fmod(m_page_time, 9.0f) > 4.5f ? 1.0f : 0.0f; }
        for(int i = 0; i < pages; ++i) { m_shown[i] = mix(m_shown[i], m_knob[i], 1 - std::exp(-dt * 5)); }
        if( ( m_auto || ( opening == m_page && m_options.shot.empty() ) ) && m_page_time > page_texts[m_page].seconds ) {
            m_page == pages - 1 ? go(opening) : turn(1);
        }
    }

    //
    // Meshes
    //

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
    static float outline(Font& font, const std::string& s, std::vector<Point>& points) {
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
                // To cut a letter into triangles takes longer than all else here. So that is done once for each.
                static std::map<std::pair<const Font*, uint32_t>, std::vector<Point>> letters;
                const auto [i_, is_new] = letters.try_emplace({&font, code});
                if( is_new ) { triangles(g->shape()->all, 0, i_->second); }
                for(Point q : i_->second) { q.x += x; points.push_back(q); }
            }
            x += g->advanceWidth();
        }
        return x;
    }
    const Mesh& text(const std::string& s, bool bold) {
        const std::string name = ( bold ? "b" : "r" ) + s;
        if( const auto i = m_texts.find(name); i != m_texts.end() ) {
            return i->second;
        }
        std::vector<Point> points;
        const float width = outline(bold ? *m_bold : *m_font, s, points);
        Mesh m = mesh(points);
        m.width = width;
        return m_texts[name] = m;
    }
    float wide(Font& font, const std::string& s) const {
        float x = 0;
        for(size_t i = 0; i < s.size(); ) {
            const unsigned char c = (unsigned char)s[i++];
            uint32_t code = c < 0x80 ? c : c < 0xe0 ? c & 31U : c & 15U;
            for(int more = c < 0x80 ? 0 : c < 0xe0 ? 1 : 2; more > 0 && i < s.size(); --more) { code = code << 6U | ( (unsigned char)s[i++] & 63U ); }
            if( const auto g = font.glyphByCodepoint(code) ) { x += g->advanceWidth(); }
        }
        return x;
    }
    /** In lines that are not longer than that, in units of the letters' size. */
    const std::vector<std::string>& wrapped(const std::string& s, float width, bool bold) {
        const std::string name = std::to_string(int(width * 50)) + ( bold ? "b" : "r" ) + s;
        if( const auto i = m_wrapped.find(name); i != m_wrapped.end() ) {
            return i->second;
        }
        std::vector<std::string> lines;
        std::string line_;
        for(size_t at = 0; at < s.size(); ) {
            const size_t end = std::min(s.find(' ', at), s.size());
            const std::string longer = line_.empty() ? s.substr(at, end - at) : line_ + " " + s.substr(at, end - at);
            if( !line_.empty() && wide(bold ? *m_bold : *m_font, longer) > width ) {
                lines.push_back(line_);
                line_ = s.substr(at, end - at);
            } else {
                line_ = longer;
            }
            at = end + 1;
        }
        lines.push_back(line_);
        return m_wrapped[name] = lines;
    }
    /** The letter to come close to: by its curves, and by pixels, which are of eight shades. */
    void letter() {
        const auto g = m_bold->glyphByCodepoint('a');
        if( !g || !g->shape() ) {
            return;
        }
        const std::vector<Contour>& shape = g->shape()->all;
        const auto& box = g->shape()->box;
        const float middle = ( box.low().x + box.high().x ) / 2, low = ( box.low().y + box.high().y ) / 2;
        std::vector<Point> points, edges, squares[8];
        triangles(shape, -middle, points);
        for(Point& p : points) { p.y -= low; }
        float top = 0;
        for(size_t i = 0; i + 2 < points.size(); i += 3) {
            const Point* const t = &points[i];
            for(int k = 0; k < 3; ++k) {
                edges.push_back({t[k].x, t[k].y, 0, 0});
                edges.push_back({t[(k + 1) % 3].x, t[(k + 1) % 3].y, 0, 0});
                // The middle of a curve is half its middle point, and a quarter of each end.
                const Point &c = t[k], &a = t[(k + 1) % 3], &b = t[(k + 2) % 3];
                const float size = std::hypot(a.x - b.x, a.y - b.y);
                if( std::abs(std::abs(c.u) - 0.5f) < 0.01f && std::abs(c.v) > 0.5f && size - std::abs(c.x) > top ) {
                    top = size - std::abs(c.x);
                    m_letter_x = c.x / 2 + ( a.x + b.x ) / 4;
                    m_letter_y = c.y / 2 + ( a.y + b.y ) / 4;
                }
            }
        }
        m_letter = mesh(points);
        m_letter_edges = mesh(edges);
        constexpr float one_ = 1.0f / cells;
        for(int y = -cells; y < cells; ++y) {
            for(int x = -cells; x < cells; ++x) {
                int in = 0;
                for(int k = 0; k < 64; ++k) {
                    in += within(shape, ( float(x) + ( float(k % 8) + 0.5f ) / 8 ) * one_ + middle, ( float(y) + ( float(k / 8) + 0.5f ) / 8 ) * one_ + low);  // NOLINT
                }
                const int shade = ( in * 8 + 32 ) / 64;
                if( shade > 0 ) {
                    const float l = float(x) * one_, b = float(y) * one_, r = l + one_, t = b + one_;
                    for(const Point& p : {Point{l, b, 0, 0}, {r, b, 0, 0}, {l, t, 0, 0}, {l, t, 0, 0}, {r, b, 0, 0}, {r, t, 0, 0}}) { squares[shade - 1].push_back(p); }
                }
            }
        }
        for(int i = 0; i < 8; ++i) { m_cells[i] = mesh(squares[i]); }
    }

    //
    // Drawing
    //

    void draw(const Mesh& m, float x, float y, float size, Color c, float alpha) { draw_by(m, x, y, size, 0, 0, size, c, alpha); }
    void draw_by(const Mesh& m, float x, float y, float ax, float ay, float bx, float by, Color c, float alpha, GLenum mode = GL_TRIANGLES, float outside = 0) {
        if( alpha <= 0.002f || !m.count ) {
            return;
        }
        const Frame& f = m_frame;
        glUniform4f(m_curve["axes"], ax * f.ax + ay * f.bx, ax * f.ay + ay * f.by, bx * f.ax + by * f.bx, bx * f.ay + by * f.by);
        glUniform2f(m_curve["place"], f.x + x * f.ax + y * f.bx, f.y + x * f.ay + y * f.by);
        m_curve.color("color", c, alpha);
        m_curve.color("outer", of_ftlc, outside);
        glBindBuffer(GL_ARRAY_BUFFER, m.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(mode, 0, m.count);
        ++m_draws;
        m_drawn += m.count / 3;
    }
    void area(float x, float y, float width, float height, Color c, float alpha) { draw_by(m_square, x, y, width, 0, 0, height, c, alpha); }
    /** With round corners */
    void box(float x, float y, float width, float height, Color c, float alpha, float round = 0.03f) {
        Mesh& m = m_boxes[{int(std::lround(width * 500)), int(std::lround(height * 500))}];
        if( !m.count ) {
            m = filled({rounded(width, height, std::min(round, std::min(width, height) / 2.01f))});
        }
        if( width > 0.5f && c.r > 0.9f ) { haze(x + width / 2, y - 0.005f, 0.56f * width, 0.05f, ink, 0.30f * alpha); }
        draw(m, x, y, 1, c, alpha);
    }
    void line(float ax, float ay, float bx, float by, float thick_, Color c, float alpha) {
        const float l = std::max(1e-5f, std::hypot(bx - ax, by - ay)), nx = -( by - ay ) / l * thick_, ny = ( bx - ax ) / l * thick_;
        draw_by(m_square, ax - nx / 2, ay - ny / 2, bx - ax, by - ay, nx, ny, c, alpha);
    }
    /** At its left end, or by align at its middle (0.5) or right end (1). Returns where it ends. */
    float write(const std::string& s, float x, float y, float size, Color c, float alpha, bool bold = false, float align = 0) {
        const Mesh& m = text(s, bold);
        draw(m, x - align * m.width * size, y, size, c, alpha);
        return x + ( 1 - align ) * m.width * size;
    }
    /** As many lines as it takes: y is that of the first, and that of the next after it is returned. */
    float tell(const std::string& s, float x, float y, float width, float size, Color c, float alpha, bool bold = false, float leading = 1.42f, float align = 0) {
        if( s.empty() ) {
            return y;
        }
        for(const std::string& l : wrapped(s, width / size, bold)) {
            write(l, x, y, size, c, alpha, bold, align);
            y -= leading * size;
        }
        return y;
    }
    /** What changes with each picture: letter by letter, as those are kept. */
    float count(const std::string& s, float x, float y, float size, Color c, float alpha, float align = 0, bool bold = true) {
        float w = 0;
        for(const char q : s) { w += text(std::string(1, q), bold).width * size; }
        x -= align * w;
        for(const char q : s) { x = write(std::string(1, q), x, y, size, c, alpha, bold); }
        return x;
    }
    void points(const std::vector<Point>& all, float x, float y, float size, Color first, Color second, float alpha) {
        glUseProgram(m_dot.id);
        fit(m_dot);
        glUniform2f(m_dot["place"], m_frame.x + x * m_frame.ax, m_frame.y + y * m_frame.by);
        glUniform1f(m_dot["size"], size * m_frame.ax);
        glUniform1f(m_dot["pixels"], m_unit * m_frame.ax);
        m_dot.color("first", first, alpha);
        m_dot.color("second", second, alpha);
        glBindBuffer(GL_ARRAY_BUFFER, m_moving);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(all.size() * sizeof(Point)), all.data(), GL_STREAM_DRAW);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(GL_POINTS, 0, GLsizei(all.size()));
        ++m_draws;
        glUseProgram(m_curve.id);
    }
    /** Rain: all of it at once. It is thin above and thick below, as drops are in a photograph. */
    void streaks(const std::vector<Point>& all, float x, float y, Color c, float alpha) {
        static std::vector<Point> to;
        to.clear();
        for(const Point& q : all) {
            const float h = 3.6f * q.u, w = 0.30f * q.u;
            for(const Point& k : {Point{q.x - w, q.y, 0, 0}, {q.x + w, q.y, 0, 0}, {q.x + 0.15f * h, q.y + h, 0, 0}}) { to.push_back(k); }
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_moving);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(to.size() * sizeof(Point)), to.data(), GL_STREAM_DRAW);
        Mesh m;
        m.buffer = m_moving, m.count = GLsizei(to.size());
        draw(m, x, y, 1, c, alpha);
    }
    void fit(Program& p) const { glUniform2f(p["fit"], 2 * m_unit / float(m_width), 2 * m_unit / float(m_height)); }
    float half_width() const { return float(m_width) / m_unit / 2; }
    float half_height() const { return float(m_height) / m_unit / 2; }
    /** Only what is drawn by f in there is seen. */
    void between(float x, float y, float w, float h, const std::function<void()>& f) const {
        const auto px = [this](float q) { return GLint(std::lround(( m_frame.x + q * m_frame.ax ) * m_unit + float(m_width) / 2)); };
        const auto py = [this](float q) { return GLint(std::lround(( m_frame.y + q * m_frame.by ) * m_unit + float(m_height) / 2)); };
        glEnable(GL_SCISSOR_TEST);
        glScissor(px(x), py(y), std::max(0, px(x + w) - px(x)), std::max(0, py(y + h) - py(y)));
        f();
        glDisable(GL_SCISSOR_TEST);
    }
    void button(float x, float y, float w, float h, std::function<void()> does) {
        m_buttons.push_back({m_frame.x + x * m_frame.ax, m_frame.y + y * m_frame.by, w * m_frame.ax, h * m_frame.by, std::move(does)});
    }
    void link(const char* shown_, const char* address, float x, float y, float size, Color c, float alpha) {
        const float end = write(shown_, x, y, size, c, alpha);
        area(x, y - 0.20f * size, end - x, 0.05f * size, c, 0.55f * alpha);
        button(x, y - 0.3f * size, end - x, 1.2f * size, [address] { SDL_OpenURL(address); });
    }
    //
    // Duke, see duke.hpp
    //

    struct Part { Color c; Mesh inside, edge; };
    std::vector<Part> m_dukes[3];
    static std::vector<Part> dukes(const char* s) {
        std::vector<Part> all;
        while( *s ) {
            Part part{{0, 0, 0}, {}, {}};
            bool is_filled = false;
            if( *s == 'F' ) {
                ++s;
                if( *s == '-' ) { ++s; } else {
                    char* end = nullptr;
                    const unsigned long rgb = std::strtoul(s, &end, 16);
                    part.c = {float(rgb >> 16U & 255U) / 255, float(rgb >> 8U & 255U) / 255, float(rgb & 255U) / 255};
                    is_filled = true;
                    s = end;
                }
            }
            while( *s && *s != 'S' ) { ++s; }
            char* end = nullptr;
            const float half = *s ? std::strtof(s + 1, &end) / 2000 : 0;
            s = end ? end : s;
            std::vector<Contour> outlines;
            std::vector<Point> edge;
            while( *s && *s != 'F' ) {
                if( *s != 'M' && *s != 'N' ) { ++s; continue; }
                const bool closed = *s++ == 'M';
                Contour c;
                while( *s && *s != 'M' && *s != 'N' && *s != 'F' ) {
                    const float x = std::strtof(s, &end);
                    if( end == s ) { ++s; continue; }
                    s = end;
                    c.push_back({x / 1000, std::strtof(s, &end) / 1000, true});
                    s = end;
                }
                for(size_t i = 0; half > 0 && i + ( closed ? 0 : 1 ) < c.size(); ++i) {
                    const Corner &a = c[i], &b = c[(i + 1) % c.size()];
                    const float l = std::max(1e-5f, std::hypot(b.x - a.x, b.y - a.y)), nx = -( b.y - a.y ) / l * half, ny = ( b.x - a.x ) / l * half;
                    for(const Point& q : {Point{a.x - nx, a.y - ny, 0, 0}, {b.x - nx, b.y - ny, 0, 0}, {a.x + nx, a.y + ny, 0, 0}, {a.x + nx, a.y + ny, 0, 0}, {b.x - nx, b.y - ny, 0, 0}, {b.x + nx, b.y + ny, 0, 0}}) { edge.push_back(q); }
                    for(int k = 0; k < 10; ++k) {  // a round corner
                        const float v = float(k) * pi / 5, w = float(k + 1) * pi / 5;
                        for(const Point& q : {Point{a.x, a.y, 0, 0}, {a.x + half * std::cos(v), a.y + half * std::sin(v), 0, 0}, {a.x + half * std::cos(w), a.y + half * std::sin(w), 0, 0}}) { edge.push_back(q); }
                    }
                }
                float turns = 0;
                for(size_t i = 0; i < c.size(); ++i) { turns += c[i].x * c[(i + 1) % c.size()].y - c[(i + 1) % c.size()].x * c[i].y; }
                if( turns < 0 ) { std::reverse(c.begin(), c.end()); }
                if( c.size() > 2 ) { outlines.push_back(c); }
            }
            if( is_filled ) {
                std::vector<Point> inside;
                for(const Contour& c : outlines) { triangles({c}, 0, inside); }
                part.inside = mesh(inside);
            }
            if( !edge.empty() ) { part.edge = mesh(edge); }
            all.push_back(part);
        }
        return all;
    }

    //
    // Animals. Each stands at 0 and is about 1 high, and looks to the right.
    //

    enum Animal { duck, hare, tortoise, snail, owl, cat, elephant, penguin, fox, cub, duck_dry, duke_waves, duke_naps, duke_thinks };
    static constexpr Color fur{0.80f, 0.62f, 0.44f}, cream{0.99f, 0.95f, 0.87f}, yellow{1, 0.80f, 0.24f}, orange{0.96f, 0.52f, 0.14f}, grey{0.62f, 0.66f, 0.76f}, green{0.36f, 0.62f, 0.38f},
        pink{0.98f, 0.66f, 0.68f}, rust{0.88f, 0.42f, 0.17f}, lilac{0.66f, 0.56f, 0.93f};

    /** A ball with its axes, moved along the first one. */
    void solid(float x, float y, float ax, float ay, float bx, float by, float along, Color c, float alpha, float soft = 0) {
        if( alpha <= 0.002f ) {
            return;
        }
        const Frame& f = m_frame;
        const float ux = ax * f.ax + ay * f.bx, uy = ax * f.ay + ay * f.by, vx = bx * f.ax + by * f.bx, vy = bx * f.ay + by * f.by;
        const float lu = std::max(1e-6f, std::hypot(ux, uy)), lv = std::max(1e-6f, std::hypot(vx, vy));
        glUseProgram(m_round.id);
        fit(m_round);
        glUniform4f(m_round["axes"], ux, uy, vx, vy);
        glUniform2f(m_round["place"], f.x + x * f.ax + y * f.bx, f.y + x * f.ay + y * f.by);
        constexpr float sx = -0.46f, sy = 0.66f, sz = 0.59f;
        glUniform4f(m_round["sun"], ( sx * ux + sy * uy ) / lu, ( sx * vx + sy * vy ) / lv, sz, m_shine);
        glUniform1f(m_round["along"], along);
        glUniform1f(m_round["edge"], std::max(0.02f, 1.4f / ( std::min(lu, lv) * m_unit )));
        glUniform1f(m_round["fur"], m_fur);
        glUniform1f(m_round["soft"], soft);
        m_round.color("color", c, alpha);
        glBindBuffer(GL_ARRAY_BUFFER, m_square.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ++m_draws, m_drawn += 2;
        glUseProgram(m_curve.id);
    }
    void oval(float x, float y, float rx, float ry, Color c, float angle = 0, float alpha = 1) {
        const float s = std::sin(angle), k = std::cos(angle);
        solid(x, y, rx * k, rx * s, -ry * s, ry * k, 0, c, alpha);
    }
    void limb(float ax, float ay, float bx, float by, float thick_, Color c) {
        const float r = thick_ / 2, l = std::max(1e-5f, std::hypot(bx - ax, by - ay)), ux = ( bx - ax ) / l * r, uy = ( by - ay ) / l * r;
        solid(( ax + bx ) / 2, ( ay + by ) / 2, ux, uy, -uy, ux, l / 2 / r, c, 1);
    }
    /** On the ground, or a light in the air */
    void haze(float x, float y, float rx, float ry, Color c, float alpha) { solid(x, y, rx, 0, 0, ry, 0, c, alpha, 1); }
    void lit(float at0, float by_y, float by_x = 0) { glUniform3f(m_curve["light"], at0, by_y, by_x); }
    /** It blinks now and then, each at its own time. */
    void eye(float x, float y, float r, float seed, bool asleep = false) {
        const float open = asleep ? 0 : 1 - smooth(0.93f, 0.96f, std::fmod(m_time * 0.27f + seed, 1.0f)) * ( 1 - smooth(0.96f, 1, std::fmod(m_time * 0.27f + seed, 1.0f)) );
        if( open < 0.2f ) {
            limb(x - r, y, x + r, y, 0.35f * r, ink);
            return;
        }
        m_shine = 0.7f;
        oval(x, y, r, r * open, ink);
        m_shine = 0.10f;
        oval(x + 0.32f * r, y + 0.35f * r * open, 0.32f * r, 0.32f * r * open, white);
    }

    void animal(Animal which, float t, bool busy) {
        switch( which ) {
            case duck: case duck_dry: {
                const float bob = 0.015f * std::sin(t * 3);
                limb(-0.05f, 0.14f, -0.05f, 0.02f, 0.035f, orange); limb(0.09f, 0.14f, 0.09f, 0.02f, 0.035f, orange);
                oval(-0.01f, 0.02f, 0.08f, 0.025f, orange); oval(0.13f, 0.02f, 0.08f, 0.025f, orange);
                push(0, bob, 1, 1);
                oval(-0.30f, 0.38f, 0.14f, 0.06f, yellow, 2.5f);
                oval(0, 0.31f, 0.31f, 0.20f, yellow);
                oval(0.22f, 0.50f, 0.10f, 0.16f, yellow, -0.4f);
                // The umbrella is held by its wing.
                const float sway = 0.08f * std::sin(t * 1.3f), flap = duck_dry == which && busy ? 0.7f * std::abs(std::sin(t * 9)) : 0;
                if( duck == which ) {
                    push(-0.02f, 0.97f, 0.50f, 0.50f, sway);
                    lit(0.80f, 0.34f, -0.14f);
                    draw(m_umbrella, 0, 0, 1, of_gamp, 1);
                    lit(1, 0);
                    pop();
                }
                oval(-0.02f - 0.05f * flap, 0.36f + 0.12f * flap, 0.15f, 0.085f, mix(yellow, orange, 0.45f), 0.55f - 1.5f * flap + 0.1f * std::sin(t * 3));
                oval(0.27f, 0.66f, 0.155f, 0.145f, yellow);
                oval(0.44f, 0.635f, 0.10f, 0.045f, orange, -0.08f);
                oval(0.20f, 0.60f, 0.035f, 0.024f, pink);
                eye(0.31f, 0.70f, 0.026f, 0.1f);
                pop();
                break;
            }
            case hare: {
                const Color c = mix(fur, white, 0.18f);
                if( !busy ) {  // it has won, and sleeps
                    oval(0, 0.19f, 0.34f, 0.19f, c); oval(-0.34f, 0.22f, 0.08f, 0.08f, cream);
                    oval(0.33f, 0.19f, 0.16f, 0.13f, c);
                    oval(0.18f, 0.30f, 0.17f, 0.05f, c, -0.25f); oval(0.18f, 0.24f, 0.18f, 0.05f, mix(c, pink, 0.5f), -0.05f);
                    oval(0.10f, 0.14f, 0.05f, 0.13f, of_ftlc, 0.2f);
                    oval(0.49f, 0.18f, 0.022f, 0.018f, pink);
                    eye(0.38f, 0.22f, 0.024f, 0, true);
                    for(int i = 0; i < 3; ++i) {
                        const float k = std::fmod(t * 0.4f + float(i) / 3, 1.0f);
                        write("z", 0.50f + 0.20f * k, 0.36f + 0.55f * k, 0.13f + 0.10f * k, ink, std::sin(k * pi), true);
                    }
                    break;
                }
                const float g = t * 13, stretch = std::sin(g);
                push(0, 0.08f + 0.07f * std::abs(std::cos(g / 2)), 1, 1, 0.10f * std::cos(g));
                limb(-0.20f, 0.28f, -0.24f - 0.22f * stretch, 0.06f, 0.07f, mix(c, ink, 0.12f)); limb(0.20f, 0.26f, 0.22f + 0.22f * stretch, 0.06f, 0.055f, mix(c, ink, 0.12f));
                oval(0, 0.36f, 0.32f + 0.03f * stretch, 0.155f, c); oval(-0.20f, 0.36f, 0.16f, 0.15f, c); oval(-0.38f, 0.44f, 0.075f, 0.075f, cream);
                limb(-0.16f, 0.27f, -0.18f - 0.24f * stretch, 0.05f, 0.08f, c); limb(0.24f, 0.26f, 0.28f + 0.24f * stretch, 0.07f, 0.06f, c);
                oval(0.22f, 0.66f, 0.20f, 0.045f, c, -0.55f); oval(0.18f, 0.60f, 0.20f, 0.045f, mix(c, pink, 0.5f), -0.35f);
                oval(0.36f, 0.50f, 0.15f, 0.12f, c, -0.1f);
                oval(0.25f, 0.41f, 0.05f, 0.11f, of_ftlc, 0.6f); oval(0.08f, 0.52f, 0.16f, 0.032f, of_ftlc, 2.9f + 0.25f * std::sin(t * 17));  // its scarf
                oval(0.505f, 0.49f, 0.022f, 0.018f, pink);
                eye(0.41f, 0.53f, 0.026f, 0.5f);
                pop();
                break;
            }
            case tortoise: {
                const float g = busy ? t * 2.2f : 0, a = 0.05f * std::sin(g), b = 0.05f * std::cos(g);
                const Color c = mix(green, white, 0.25f);
                limb(-0.24f + a, 0.03f, -0.20f, 0.16f, 0.10f, mix(c, ink, 0.15f)); limb(0.26f + b, 0.03f, 0.20f, 0.16f, 0.10f, mix(c, ink, 0.15f));
                oval(-0.46f, 0.14f, 0.07f, 0.03f, c, 0.3f);
                limb(0.34f, 0.18f, 0.48f, 0.30f + 0.01f * std::sin(g), 0.11f, c);
                oval(0.52f, 0.33f + 0.01f * std::sin(g), 0.105f, 0.085f, c);
                eye(0.56f, 0.36f + 0.01f * std::sin(g), 0.021f, 0.3f);
                limb(0.56f, 0.285f, 0.60f, 0.295f, 0.012f, ink);
                lit(0.68f, 0.45f, -0.10f); draw_by(m_dome, 0, 0.13f, 0.40f, 0, 0, 0.40f, green, 1); lit(1, 0);
                oval(0, 0.36f, 0.10f, 0.085f, mix(green, ink, 0.25f)); oval(-0.21f, 0.27f, 0.075f, 0.075f, mix(green, ink, 0.25f)); oval(0.21f, 0.27f, 0.075f, 0.075f, mix(green, ink, 0.25f));
                limb(-0.40f, 0.14f, 0.40f, 0.14f, 0.05f, mix(green, cream, 0.5f));
                limb(-0.18f - a, 0.03f, -0.22f, 0.14f, 0.10f, c); limb(0.16f - b, 0.03f, 0.22f, 0.14f, 0.10f, c);
                break;
            }
            case snail: {
                const float g = 0.02f * std::sin(t * 2);
                const Color c = mix(fur, cream, 0.45f);
                limb(-0.46f - g, 0.045f, 0.36f + g, 0.045f, 0.09f, c);
                limb(0.33f + g, 0.06f, 0.44f + g, 0.30f, 0.12f, c);
                oval(0.46f + g, 0.33f, 0.085f, 0.075f, c);
                limb(0.44f + g, 0.38f, 0.42f + 2 * g, 0.53f, 0.024f, c); limb(0.50f + g, 0.38f, 0.54f + 2 * g, 0.52f, 0.024f, c);
                eye(0.42f + 2 * g, 0.55f, 0.030f, 0.2f); eye(0.54f + 2 * g, 0.54f, 0.030f, 0.2f);
                // Its house, with a door and a window
                oval(-0.06f, 0.36f, 0.31f, 0.31f, of_gamp); oval(-0.03f, 0.34f, 0.225f, 0.225f, mix(of_gamp, white, 0.35f)); oval(0, 0.33f, 0.145f, 0.145f, of_gamp); oval(0.02f, 0.32f, 0.07f, 0.07f, mix(of_gamp, white, 0.35f));
                oval(-0.15f, 0.55f, 0.045f, 0.045f, yellow);
                break;
            }
            case owl: {
                oval(-0.10f, 0.03f, 0.07f, 0.03f, orange); oval(0.10f, 0.03f, 0.07f, 0.03f, orange);
                const Color c = mix(fur, ink, 0.22f);
                oval(-0.20f, 0.90f, 0.05f, 0.11f, c, 0.45f); oval(0.20f, 0.90f, 0.05f, 0.11f, c, -0.45f);
                oval(0, 0.42f, 0.30f, 0.39f, c); oval(0, 0.33f, 0.20f, 0.26f, cream);
                for(int i = 0; i < 5; ++i) { oval(-0.09f + 0.09f * float(i % 3) + ( i > 2 ? 0.045f : 0 ), 0.40f - 0.10f * float(i / 3), 0.022f, 0.014f, c); }  // NOLINT
                oval(-0.29f, 0.42f, 0.08f, 0.24f, mix(c, ink, 0.25f), -0.15f - ( busy ? 0.25f * std::abs(std::sin(t * 6)) : 0.0f )); oval(0.29f, 0.42f, 0.08f, 0.24f, mix(c, ink, 0.25f), 0.15f + ( busy ? 0.25f * std::abs(std::sin(t * 6)) : 0.0f ));
                // Its eyes follow the mouse.
                const float ex = std::clamp(( m_mouse_x - m_frame.x ) * 0.05f, -0.035f, 0.035f), ey = std::clamp(( m_mouse_y - m_frame.y ) * 0.05f, -0.03f, 0.03f);
                for(const float x : {-0.125f, 0.125f}) {
                    oval(x, 0.68f, 0.125f, 0.125f, white);
                    oval(x, 0.68f, 0.085f, 0.085f, yellow);
                    eye(x + ( m_still < 5 ? ex : 0.02f * std::sin(t * 0.7f) ), 0.68f + ( m_still < 5 ? ey : 0 ), 0.048f, 0.6f);
                }
                oval(0, 0.59f, 0.028f, 0.05f, orange);
                break;
            }
            case cat: {  // that looks out of something: from its paws up
                const Color c = mix(orange, cream, 0.25f);
                for(const float x : {-1.0f, 1.0f}) {
                    push(x * 0.20f, 0.52f, x, 1);
                    draw_by(m_dome, 0, 0, 0.11f, 0.02f, 0.05f, 0.24f, c, 1); draw_by(m_dome, 0.005f, 0.02f, 0.06f, 0.01f, 0.03f, 0.15f, pink, 1);
                    pop();
                }
                oval(0, 0.35f, 0.34f, 0.27f, c);
                oval(0, 0.57f, 0.03f, 0.055f, mix(c, ink, 0.3f)); oval(-0.09f, 0.55f, 0.02f, 0.045f, mix(c, ink, 0.3f), 0.2f); oval(0.09f, 0.55f, 0.02f, 0.045f, mix(c, ink, 0.3f), -0.2f);
                oval(-0.05f, 0.26f, 0.075f, 0.055f, cream); oval(0.05f, 0.26f, 0.075f, 0.055f, cream);
                oval(0, 0.295f, 0.028f, 0.02f, pink);
                eye(-0.135f, 0.37f, 0.042f, 0.8f, !busy); eye(0.135f, 0.37f, 0.042f, 0.8f, !busy);
                for(const float x : {-1.0f, 1.0f}) { for(const float y : {0.24f, 0.28f}) { line(x * 0.13f, y, x * 0.40f, y + ( y > 0.25f ? 0.03f : -0.02f ), 0.008f, ink, 0.6f); } }
                oval(-0.19f, 0.05f, 0.085f, 0.06f, c); oval(0.19f, 0.05f, 0.085f, 0.06f, c);
                break;
            }
            case elephant: {
                const Color d = mix(grey, ink, 0.16f);
                const float lift = busy ? 0.5f + 0.5f * std::sin(t * 2.2f) : 0;
                limb(-0.20f, 0.06f, -0.20f, 0.30f, 0.15f, d); limb(0.16f, 0.06f, 0.16f, 0.30f, 0.15f, d);
                limb(-0.47f, 0.52f, -0.55f + 0.03f * std::sin(t * 3), 0.30f, 0.03f, d);
                oval(-0.06f, 0.48f, 0.43f, 0.31f, grey);
                limb(-0.32f, 0.06f, -0.32f, 0.30f, 0.16f, grey); limb(0.06f, 0.06f, 0.06f, 0.30f, 0.16f, grey);
                oval(0.36f, 0.66f, 0.22f, 0.21f, grey);
                // Its trunk
                float x = 0.53f, y = 0.60f, a = -1.25f;
                for(int i = 0; i < 9; ++i) {
                    oval(x, y, 0.072f - 0.004f * float(i), 0.072f - 0.004f * float(i), grey);
                    a += mix(0.02f, 0.38f, lift) + 0.03f * std::sin(t * 1.7f + float(i) * 0.5f);
                    x += 0.055f * std::cos(a), y += 0.055f * std::sin(a);
                }
                oval(0.50f, 0.53f, 0.018f, 0.075f, cream, 0.5f);
                oval(0.22f, 0.64f, 0.135f, 0.20f, d, 0.12f * std::sin(t * 2.1f)); oval(0.22f, 0.63f, 0.085f, 0.14f, mix(pink, grey, 0.45f), 0.12f * std::sin(t * 2.1f));
                eye(0.44f, 0.71f, 0.024f, 0.4f);
                break;
            }
            case penguin: {
                oval(-0.10f, 0.03f, 0.10f, 0.035f, orange); oval(0.12f, 0.03f, 0.10f, 0.035f, orange);
                const float w = busy ? 0.6f + 0.35f * std::sin(t * 7) : 0;
                oval(-0.28f, 0.45f, 0.055f, 0.20f, ink, -0.25f); oval(0.29f, 0.48f + 0.10f * w, 0.055f, 0.20f, ink, 0.25f + 1.6f * w);
                oval(0, 0.42f, 0.28f, 0.37f, ink); oval(0.03f, 0.36f, 0.20f, 0.28f, white);
                oval(0.02f, 0.80f, 0.175f, 0.165f, ink); oval(0.05f, 0.78f, 0.125f, 0.105f, white);
                eye(0, 0.82f, 0.024f, 0.7f); eye(0.11f, 0.82f, 0.024f, 0.7f);
                oval(0.065f, 0.755f, 0.06f, 0.026f, orange);
                break;
            }
            case duke_waves: case duke_naps: case duke_thinks: {
                std::vector<Part>& parts = m_dukes[which - duke_waves];
                if( parts.empty() ) { parts = dukes(which == duke_waves ? duke::wave : which == duke_naps ? duke::snooze : duke::thinking); }
                push(0, 0, 1, which == duke_naps ? 1 + 0.02f * std::sin(t * 1.6f) : 1, which == duke_naps ? 0 : 0.045f * std::sin(t * ( busy ? 4.5f : 1.7f )));
                for(const Part& q : parts) {
                    draw(q.inside, 0, 0, 1, q.c, 1);
                    draw(q.edge, 0, 0, 1, {0, 0, 0}, 1);
                }
                pop();
                if( which == duke_naps ) {
                    for(int i = 0; i < 3; ++i) {
                        const float k = std::fmod(t * 0.3f + float(i) / 3, 1.0f);
                        write("z", 0.10f + 0.34f * k, 0.72f + 0.5f * k, 0.12f + 0.12f * k, ink, std::sin(k * pi), true);
                    }
                }
                break;
            }
            case cub: {  // a young lion: its mane is still to come
                constexpr Color sand{0.96f, 0.74f, 0.38f}, mane{0.80f, 0.47f, 0.18f};
                const float wag = 0.20f * std::sin(t * 2.6f), nod = 0.012f * std::sin(t * 2);
                for(int i = 0; i < 16; ++i) { const float k = float(i) / 15, bend = 0.5f + wag * k; oval(-0.18f - 0.24f * k * std::cos(bend), 0.07f + 0.30f * k * std::sin(bend + 0.4f * k), 0.045f, 0.040f, sand); }
                oval(-0.19f - 0.26f * std::cos(0.5f + wag), 0.09f + 0.32f * std::sin(0.9f + wag), 0.065f, 0.060f, mane, wag);
                oval(-0.02f, 0.21f, 0.21f, 0.21f, sand); oval(0.04f, 0.21f, 0.12f, 0.15f, cream);
                oval(-0.16f, 0.06f, 0.11f, 0.065f, sand);
                for(const float x : {-0.01f, 0.13f}) { limb(x, 0.22f, x + 0.02f, 0.06f, 0.095f, sand); oval(x + 0.04f, 0.035f, 0.072f, 0.038f, cream); }
                // Large paws, a large head, round ears, and a tuft where the mane begins
                for(const float x : {-0.15f, 0.21f}) { oval(x, 0.72f + nod, 0.085f, 0.085f, sand); oval(x + 0.005f, 0.715f + nod, 0.048f, 0.050f, mix(mane, cream, 0.45f)); }
                for(int i = 0; i < 9; ++i) { const float w_ = 0.35f + 2.45f * float(i) / 8; oval(0.03f + 0.215f * std::cos(w_), 0.555f + nod + 0.205f * std::sin(w_), 0.050f, 0.038f, mane, w_); }
                oval(0.03f, 0.55f + nod, 0.225f, 0.195f, sand);
                for(const float x : {-0.045f, 0.105f, 0.03f}) { oval(x, 0.735f + nod - 0.25f * std::abs(x - 0.03f), 0.030f, 0.058f, mane, -5.0f * ( x - 0.03f )); }
                oval(0.02f, 0.475f + nod, 0.075f, 0.058f, cream); oval(0.10f, 0.475f + nod, 0.075f, 0.058f, cream); oval(0.06f, 0.520f + nod, 0.036f, 0.026f, mix(rust, ink, 0.55f));
                limb(0.06f, 0.505f + nod, 0.06f, 0.475f + nod, 0.010f, mix(rust, ink, 0.55f));
                eye(-0.045f, 0.585f + nod, 0.032f, 0.3f); eye(0.145f, 0.585f + nod, 0.032f, 0.3f);
                break;
            }
            case fox: {  // it sits, and looks up
                oval(-0.34f, 0.16f, 0.27f, 0.10f, rust, 0.5f + 0.12f * std::sin(t * 2)); oval(-0.53f, 0.06f + 0.02f * std::sin(t * 2), 0.09f, 0.055f, cream, 0.5f);
                oval(-0.05f, 0.24f, 0.19f, 0.24f, rust); limb(0.06f, 0.34f, 0.10f, 0.05f, 0.09f, rust); oval(0.06f, 0.33f, 0.08f, 0.13f, cream);
                oval(0.11f, 0.03f, 0.07f, 0.03f, ink);
                for(const float x : {-0.06f, 0.14f}) { draw_by(m_dome, x, 0.68f, 0.07f, 0.01f, x < 0 ? -0.03f : 0.03f, 0.19f, rust, 1); draw_by(m_dome, x + 0.003f, 0.69f, 0.035f, 0, x < 0 ? -0.02f : 0.02f, 0.11f, ink, 1); }
                oval(0.05f, 0.60f, 0.175f, 0.145f, rust); oval(0.16f, 0.545f, 0.13f, 0.065f, cream, 0.12f); oval(0.285f, 0.565f, 0.026f, 0.022f, ink);
                eye(0.11f, 0.635f, 0.026f, 0.9f);
                break;
            }
        }
    }
    /** One that stands somewhere on the page. It comes by a hop, and says something if it is poked. */
    void stands(Animal which, float x, float y, float size, int way, const char* fact, float a, bool busy = false) {
        const int mine = m_animal++;
        const float hop = mine == m_poked ? std::max(0.0f, 0.5f * std::sin(std::min(m_poked_time * 7, pi))) + 0.08f * std::abs(std::sin(m_poked_time * 5)) * ( 1 - smooth(0, 2, m_poked_time) ) : 0;
        const float grown = a < 1 ? a * ( 1.35f - 0.35f * a ) : 1;
        haze(x + 0.03f * size, y + 0.015f * size, ( 0.62f - 0.25f * hop ) * size * grown, 0.11f * size * grown, ink, ( credits == m_page ? 0.8f : 0.5f ) * ( 1 - 0.6f * hop ));
        push(x, y + 0.35f * hop * size, float(way) * size * grown, size * grown * ( 1 + 0.03f * std::sin(m_time * 2 + float(mine)) ));
        animal(which, m_time + float(mine), busy);
        pop();
        button(x - 0.45f * size, y, 0.9f * size, size, [this, mine] { poke(mine); });
        if( mine == m_poked && fact && m_poked_time < 6 ) {
            const Frame f = m_frame;
            m_said = {fact, {f.x + x * f.ax, f.y + ( y + ( duck == which ? 1.50f : 1.02f ) * size ) * f.by}, std::min(smooth(0.1f, 0.4f, m_poked_time), 1 - smooth(5.4f, 6, m_poked_time))};
        }
    }
    struct Said { const char* what = nullptr; /* thoughts with | between them; ~ before one that is not said aloud */ struct { float x, y; } at{0, 0}; float alpha = 0; } m_said;
    void speak() {
        if( !m_said.what ) {
            return;
        }
        if( m_said.alpha <= 0.02f ) { return; }
        std::vector<std::string> thoughts;
        const std::string all = m_said.what;
        for(size_t at = 0; at <= all.size(); ) { const size_t end = std::min(all.find('|', at), all.size()); thoughts.push_back(all.substr(at, end - at)); at = end + 1; }
        const size_t which = size_t(m_thought) % thoughts.size();
        const bool aloud = thoughts[which][0] != '~';
        const std::string what = thoughts[which].substr(aloud ? 0 : 1);
        const float size = m_tall ? 0.072f : 0.056f, most = m_tall ? 1.2f : 0.95f, a = 1, pop_ = 1 + 0.10f * std::sin(pi * std::clamp(( m_poked_time - 0.22f ) / 0.30f, 0.0f, 1.0f)), rim = 0.009f;
        push(m_said.at.x, m_said.at.y, m_said.alpha * pop_, m_said.alpha * pop_);
        push(-m_said.at.x, -m_said.at.y, 1, 1);
        const std::vector<std::string>& lines = wrapped(what, most / size, false);
        float w = 0;
        for(const std::string& l : lines) { w = std::max(w, text(l, false).width * size); }
        w += 0.13f;
        const float h = float(lines.size()) * 1.35f * size + 0.065f + ( thoughts.size() > 1 ? 0.022f : 0 ), y = std::min(m_said.at.y + 0.135f, half_height() - h - 0.02f);
        // It is a little to the side, so that the tail has a way to go.
        const float aside = m_said.at.x + w / 2 + 0.05f < half_width() ? 0.16f : -0.16f, x = std::clamp(m_said.at.x - w / 2 + aside * std::min(1.0f, w), -half_width() + 0.03f, half_width() - w - 0.03f);
        const float root = std::clamp(m_said.at.x + 0.35f * aside, x + 0.11f, x + w - 0.11f), way = root > m_said.at.x ? 1.0f : -1.0f, reach = y - m_said.at.y + 0.015f;
        if( aloud ) { draw_by(m_tail, root, y, way * 0.118f, 0, 0, reach + 0.020f, ink, a); }
        box(x - rim, y - rim, w + 2 * rim, h + 2 * rim, ink, a, 0.080f);
        box(x, y, w, h, white, a, 0.072f);
        if( aloud ) { draw_by(m_tail, root, y, way * 0.090f, 0, 0, reach - 0.012f, white, a); }
        else {
            for(int i = 0; i < 3; ++i) {  // They rise, one larger than the other.
                const float k = ( float(i) + 0.5f ) / 3, q = 0.030f - 0.008f * float(i), cx = mix(root, m_said.at.x, k) + 0.006f * std::sin(m_time * 3 + float(i)), cy = mix(y - 0.030f, m_said.at.y - 0.02f, k);
                draw(m_disc, cx, cy, q + rim, ink, a);
                draw(m_disc, cx, cy, q, white, a);
            }
        }
        float ly = y + h - 0.050f - 0.72f * size;
        for(const std::string& l : lines) { write(l, x + 0.065f, ly, size, ink, a); ly -= 1.35f * size; }
        // How many there are, and which it is
        for(size_t i = 0; thoughts.size() > 1 && i < thoughts.size(); ++i) { draw(m_disc, x + w - 0.06f - 0.030f * float(thoughts.size() - 1 - i), y + 0.032f, 0.0075f, i == which ? of_ftlc : mix(white, ink, 0.25f), a); }
        pop();
        pop();
    }

    //
    // And cosmic ones
    //

    /** A whale among the stars. They shine through it. */
    void star_whale(float x, float y, float size, float a) {
        // Its nose follows its way up and down.
        push(x, y + 0.05f * size * std::sin(m_time * 0.5f), size, size, 0.09f * std::cos(m_time * 0.5f));
        // The beat runs from the body to the flukes, which come later and turn further. Each part hangs at the end of the one before it.
        const float beat = m_time * 1.5f;
        push(-0.46f, 0.01f, 1, 1, -0.05f - 0.20f * std::sin(beat));
        oval(-0.20f, 0, 0.30f, 0.085f, lilac, 0, 0.45f * a);
        push(-0.44f, 0, 1, 1, -0.34f * std::sin(beat - 1.1f));
        for(const float side_ : {1.0f, -1.0f}) { oval(-0.10f, side_ * 0.10f, 0.16f, 0.055f, lilac, side_ * 2.36f, 0.55f * a); }
        pop();
        pop();
        oval(0, 0, 0.60f, 0.25f, lilac, 0, 0.5f * a);
        oval(0.10f, -0.09f, 0.46f, 0.145f, mix(lilac, white, 0.55f), 0.03f, 0.35f * a);
        push(0.14f, -0.13f, 1, 1, 0.75f + 0.22f * std::sin(beat * 0.5f));  // from its shoulder, down and back
        oval(-0.17f, 0, 0.20f, 0.06f, lilac, 0, 0.6f * a);
        pop();
        oval(0.40f, 0.02f, 0.026f, 0.026f, white, 0, a); oval(0.405f, 0.02f, 0.015f, 0.015f, ink, 0, a);
        std::vector<Point> stars;
        for(int i = 0; i < 70; ++i) {
            const float u = ( float(i) + 0.5f ) / 70, r = std::sqrt(u), q = float(i) * 2.39996f;
            stars.push_back({0.55f * r * std::cos(q), 0.21f * r * std::sin(q), 0.014f + 0.014f * std::abs(std::sin(m_time * 1.5f + float(i) * 1.7f)), 0});
        }
        for(int i = 0; i < 22; ++i) {  // its spout is of stars, too
            const float k = std::fmod(m_time * 0.45f + float(i) / 22, 1.0f);
            stars.push_back({0.22f + ( i % 2 ? 0.22f : -0.22f ) * k * ( 0.4f + 0.6f * float(i % 5) / 4 ), 0.24f + 0.5f * k - 0.35f * k * k, 0.03f * ( 1 - k ), 0});
        }
        points(stars, 0, 0, 1, white, white, a);
        pop();
    }
    /** What all this stands on */
    void cosmic_turtle(float x, float y, float size, float a) {
        push(x, y, size, size);
        const float g = m_time * 0.9f, f = 0.25f * std::sin(g);
        const Color c = mix(of_openjfx, lilac, 0.45f);
        oval(-0.62f, -0.02f, 0.26f, 0.085f, c, 0.35f + f, a); oval(0.60f, -0.04f, 0.30f, 0.09f, c, -0.45f - f, a);
        oval(0.98f, 0.13f + 0.02f * std::sin(g), 0.17f, 0.13f, c, 0, a);
        if( a > 0.5f ) { eye(1.04f, 0.17f + 0.02f * std::sin(g), 0.028f, 0.35f); }
        oval(0, 0.09f, 0.86f, 0.23f, mix(c, ink, 0.45f), 0, a);
        std::vector<Point> stars;
        for(int i = 0; i < 90; ++i) {
            const float u = ( float(i) + 0.5f ) / 90, r = std::sqrt(u), q = float(i) * 2.39996f + 0.03f * m_time;
            stars.push_back({0.80f * r * std::cos(q), 0.09f + 0.19f * r * std::sin(q), 0.011f + 0.012f * std::abs(std::sin(m_time + float(i) * 2.1f)), 0});
        }
        points(stars, 0, 0, 1, white, white, a);
        pop();
    }
    void night(float a) {
        std::vector<Point> stars;
        for(int i = 0; i < 260; ++i) {
            const float x = std::fmod(float(i) * 0.61803f, 1.0f) * 2 - 1, y = std::fmod(float(i) * 0.75488f, 1.0f) * 2 - 1, n = std::fmod(float(i) * 0.56984f, 1.0f);
            stars.push_back({x * half_width(), y * half_height(), ( 0.006f + 0.014f * n * n * n ) * ( 0.7f + 0.3f * std::sin(m_time * ( 1 + n ) + float(i)) ), n});
        }
        points(stars, 0, 0, 1, white, mix(lilac, white, 0.5f), a);
    }

    //
    // A page: its words, and what is shown with them
    //

    /** Where things are on this window: a page is wide, or tall as on a phone. */
    struct Layout { float left, width, size, bottom; };
    Layout layout() const {
        Layout l{};
        l.width = m_tall ? 1.60f : 2.88f;
        l.left = -l.width / 2;
        l.size = m_tall ? 0.076f : 0.062f;
        l.bottom = -half_height() + ( m_tall ? 0.17f : 0.16f );
        return l;
    }

    void draw() {
        m_draws_shown = m_draws, m_drawn_shown = m_drawn;
        m_draws = m_drawn = 0;
        m_buttons.clear();
        m_slider = {0, 0, 0, 0};
        m_said = {};
        m_frame = Frame();
        m_frames.clear();
        const float storm = opening == m_page ? 1 - smooth(5.6f, 7.4f, told(m_page_time)) : 0;
        const float dark = opening == m_page ? 0.86f * storm : credits == m_page ? smooth(0, 0.8f, m_page_time) : credits == m_from ? 1 - smooth(0, 0.8f, m_page_time) : 0;
        const Color ground = mix(paper, Color{0.02f, 0.02f, 0.10f}, dark);
        glViewport(0, 0, m_width, m_height);
        glClearColor(ground.r, ground.g, ground.b, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glEnableVertexAttribArray(0);
        glUseProgram(m_curve.id);
        fit(m_curve);
        lit(1, 0);
        // Light comes in from the left and above.
        if( dark < 1 ) { haze(-0.5f * half_width(), 0.9f * half_height(), 1.7f * half_width(), 1.9f * half_height(), white, 0.75f * ( 1 - dark )); haze(0, -half_height(), 1.5f * half_width(), 0.55f, of_system, 0.28f * ( 1 - dark )); }

        // The one that goes cannot be pressed any more, and its animals do not speak.
        if( m_from >= 0 && m_page_time < 0.18f ) {
            const int poked = m_poked;
            m_poked = -1;
            m_animal = 0;
            page(m_from, 1 - smooth(0, 0.16f, m_page_time), 99);
            m_buttons.clear();
            m_poked = poked;
        }
        m_animal = 0;
        page(m_page, smooth(0.08f, 0.34f, m_page_time), m_page_time);
        foot(dark);
        speak();
        if( m_meter && expert == m_level ) { meter(); }
    }

    void page(int p, float a, float t) {
        const PageText& texts = page_texts[p];
        const Layout l = layout();
        Rect body{l.left, l.bottom, l.width, 2 * half_height() - 0.34f};
        if( expert == m_level && credits != p && opening != p ) {
            body.y += plumbing(p, a, l);
            body.h = half_height() - 0.1f - body.y;
        }
        // The same tower goes from page to page: it comes from the right and leaves there. One could see through it if it faded.
        const auto has = [](int q) { return before == q || on_gamp == q || no_jvm == q || only_gamp == q || intro == q; };
        if( own == texts.kind ) {
            opening == p ? page_opening(a, told(t), t / slower) : intro == p ? page_intro(body, a) : page_credits(a, t);
            return;
        }
        float y = half_height() - ( m_tall ? 0.24f : 0.26f );
        y = tell(texts.title, l.left, y, l.width, m_tall ? 0.118f : 0.130f, ink, a, true, 1.1f) - ( m_tall ? 0.0f : 0.035f );
        const float width = side == texts.kind && !m_tall ? 1.36f : l.width, top = y + l.size;
        y = tell(texts.text, l.left, y, width, l.size, ink, 0.88f * a);
        // The plumbing takes the place of that on a wide page.
        if( *texts.more && ( advanced == m_level || ( expert == m_level && side == texts.kind ) ) ) {
            y = tell(texts.more, l.left, y - 0.030f, width, l.size, ink, 0.88f * a);
        }
        if( texts.does ) {
            const float end = write(texts.does, l.left, y - 0.01f, 0.86f * l.size, of_gamp, a);
            button(l.left, y - 0.04f, end - l.left, 0.11f, [this] { toggle(); });
            y -= 1.5f * l.size;
        }
        Rect under{body.x, body.y, width, y + 0.4f * l.size - body.y}, main = under;
        if( side == texts.kind ) {
            if( m_tall ) {
                // What is under the words, and then the picture
                const float part = curves == p ? 0.27f : fold == p ? 0.14f : 0;
                under = {body.x, body.y + ( 1 - part ) * main.h, main.w, part * main.h - 0.04f};
                main.h *= 1 - part;
            } else {
                main = {0.08f, body.y, l.width / 2 - 0.08f, top - body.y};
            }
        }
        switch( p ) {
            case before: case on_gamp: case no_jvm: case only_gamp: {
                const bool stays = has(m_page) && ( m_from < 0 || has(m_from) );
                const float k = stays ? 1 : a;
                if( p != m_page && has(m_page) ) { break; }
                const float beside = ( 1 - k ) * ( half_width() + 0.4f );
                Rect r{main.x + beside, main.y, main.w, main.h};
                if( before == p ) {
                    // It is turtles all the way down.
                    cosmic_turtle(r.x + r.w / 2, r.y + 0.10f, 0.52f, 1);
                    button(r.x + r.w / 2 - 0.4f, r.y, 1.0f, 0.2f, [this] { poke(99); });
                    if( 99 == m_poked ) { m_said = {"And what do I stand on? On another turtle. It is turtles all the way down.|~If I move, everybody has to reboot.|I have carried mainframes. You are light.", {r.x + 0.7f * r.w, r.y + 0.3f}, 1 - smooth(5.4f, 6, m_poked_time)}; }
                    r.y += 0.16f, r.h -= 0.16f;
                }
                tower(r);
                if( m_tall ) {
                    // Above the tower, if there is room
                    const float y_ = r.y + r.w / tower_wide * ( tower_high - 0.20f ), room = r.y + r.h - y_;
                    if( room > 0.35f && before != p ) {
                        const float size = std::min(( no_jvm == p ? 0.9f : 0.68f ) * room, 0.50f);
                        if( on_gamp == p || only_gamp == p ) { stands(duck, l.left + 0.30f, y_, size, 1, "A gamp is an old word for a large umbrella, after Mrs Gamp in a novel by Charles Dickens.|Above me it may rain toolkits. Below me it is dry.|Quack. That is a word, too.", a); }
                        else { stands(duke_naps, l.left + 0.28f, y_, size, 1, "~No JVM to run today? Then I have time for a nap.|~Zzz ... write once ... zzz ... run anywhere ...|~Five more minutes. I am still warm.", a); }
                    }
                } else {
                    if( on_gamp == p ) { stands(duck, l.left + 0.24f, body.y, 0.44f, 1, "A gamp is an old word for a large umbrella, after Mrs Gamp in a novel by Charles Dickens.|Above me it may rain toolkits. Below me it is dry.|Quack. That is a word, too.", a); }
                    if( before == p ) { stands(fox, l.left + 0.28f, body.y, 0.40f, 1, "Layers. Like an onion. Somebody always cries when they have to be updated.|Seven layers. A cake with that many is a party.|And the turtle below? It never complains.", a); }
                    if( only_gamp == p ) { stands(duck, l.left + 0.26f, body.y, 0.46f, 1, "Keep calm, and carry a gamp.|Less to carry, less to drop.|I have a window, curves and a pond. What else is there?", a); stands(snail, l.left + 0.86f, body.y, 0.28f, 1, "You travel light. I like that.|My house has one layer. It was never out of date.|Fast is when nothing is in the way.", a, true); }
                    if( no_jvm == p ) { stands(duke_naps, l.left + 0.24f, body.y, 0.42f, 1, "~No JVM to run today? Then I have time for a nap.|~Zzz ... write once ... zzz ... run anywhere ...|~Five more minutes. I am still warm.", a); stands(hare, l.left + 0.80f, body.y, 0.34f, 1, "Much startup. Very quick. Wow.|I was there before you pressed the key.|Warm up? I do that by running.", a, true); }
                }
                break;
            }
            case replaced: page_replaced(main, a, t); break;
            case inside: page_inside(main, a, t); break;
            case window: page_window(main, a, t); break;
            case curves: page_curves(under, main, a); break;
            case fold: page_fold(under, main, a); break;
            case compiler: {
                // Who to ask, and above that the lists
                const float size = m_tall ? 0.058f : 0.062f;
                const float end = write(m_tall ? "To have your use case verified: " : "To verify and validate your use case, program and hardware, reach out to ", main.x, main.y + 0.02f, size, ink, 0.9f * a);
                link("Jausoft", web_jausoft, end, main.y + 0.02f, size, of_gamp, a);
                two_lists(of_the_compiler, {main.x, main.y + 0.12f, main.w, main.h - 0.12f}, a, t);
                stands(cub, main.x + main.w - 0.20f, main.y + ( m_tall ? 0.10f : 0.02f ), m_tall ? 0.30f : expert == m_level ? 0.26f : 0.36f, -1, "I am small, and I am quick. Cubs grow fast.|Your agent asked me 41 times today. I like to play fetch.|One pass. Then I play.|~No object files. No linker. What does everybody else do all day?|My mane is still compiling.", a);
                break;
            }
            case later: page_later(main, a, t); break;
            case beside: two_lists(of_the_jvm, main, a, t); break;
            case reached: page_reached(main, a, t); break;
            case by_name: page_by_name(main, a, t); break;
            case rewritten: page_rewritten(main, a, t); break;
            case steps: page_steps(main, a, t); break;
            case speed: page_speed(main, a, t); break;
            case prices: page_prices(main, a, t); break;
            case possible: page_possible(main, a, t); break;
            case uses: cards(main, use_cards, int(std::size(use_cards)), m_tall ? 1 : 3, a, t); break;
            case device: page_device(main, a, t); break;
            case homes: page_homes(main, a, t); break;
            case licenses: page_licenses(main, a, t); break;
            case support: page_support(main, a, t); break;
            case now: page_now(main, a); break;
            default: break;
        }
    }

    /** What the program really is and does just now. Returns how high that is. */
    float plumbing(int p, float a, const Layout& l) {
        // What changes is set letter by letter, and now and then: to cut a new text into triangles takes longer than all else in a picture.
        if( m_time > m_numbers_until || m_numbers[0].empty() ) {
            char s[200];
            snprintf(s, sizeof(s), "%.1f ms a frame, %d draw calls, ", double(m_frame_ms), m_draws_shown);
            m_numbers[0] = s;
            snprintf(s, sizeof(s), "%d triangles, %d x %d pixels", m_drawn_shown, m_width, m_height);
            m_numbers[1] = s;
            m_numbers_until = m_draws_shown > 0 ? m_time + 0.5f : 0;
        }
        const std::string numbers = "#";
        std::string all = numbers;
        switch( p ) {
            case intro: all += m_version + ", " + m_renderer + ". Nothing here is a picture or a video: each letter and each animal is drawn from its outline, again for each frame."; break;
            case before: case on_gamp: all = on_gamp == p ? "glass.platform=gamp: MonoclePlatformFactory makes a GampPlatform. Its thread waits in SDL_PollEvent and hands over keys, pointer and sizes. For text, CurveText gives each outline that Typecast2 reads to gamp once, and nDraw(fbo, width, height, jobs) draws from then on."
                                              : "libgtk-3, libgdk-3 and libX11 for the window; libfreetype and libpangoft2 for text; libjvm.so, libjava.so and a folder of class files, which the interpreter runs until the JVM has compiled them. Each comes with its own version and its own updates."; break;
            case inside: all += "Namespaces: gamp::wt has Window and its events, gamp::graph has OutlineShape and its triangulation, gamp::render::gl has the context. jau::font::typecast2 reads the tables of OpenType. libSDL2 loads the driver of the GPU, and through it come the functions of OpenGL ES: GLES2/gl2.h."; break;
            case window: all += "SDL_GetCurrentVideoDriver() = " + m_driver + ", " + m_version + ", " + m_renderer; break;
            case curves: all += "The fragment shader has u and v of the curve's triangle, and f = v - u (1 - u): outside is where f > 0. One step of the screen in f, by dFdx and dFdy, makes the edge soft: clamp(0.5 - f / length(grad f), 0, 1)."; break;
            case fold: all += "For each panel on this side: OutlineShape, moveTo, three times quadTo, closePath, getTriangles(). Then one buffer with x, y, u and v of each corner goes to the GPU. The far side bends over itself as seen from here, which no outline can say: it is a net of plain triangles, and not in these numbers."; break;
            case compiler: all = "One process: it parses, lowers, optimizes across all sources, and writes ELF or WebAssembly. JIT: #include <ftl/jit.h> compiles C++ source while the program runs. gamp's branch has 32 changes on top of release 0.6.3, with 19 200 new lines, of which three in four are FTLC AOT for OpenJDK."; break;
            case no_jvm: all = "Objects have a number for their class, and a table by that number finds the method. The collector marks and sweeps: it looks at the stacks and registers word by word, and knows the references in each object exactly. Threads are the system's, and hand one lock to each other."; break;
            case reached: all = "From main: direct calls, and for each call of a virtual method those of all classes that are made somewhere reachable. Lambdas become classes, generics are erased, strings are constants in the program. The result is one C++ file of 40 103 KB. As WebAssembly gamp is compiled with it; on Linux gamp is a library beside the program."; break;
            case by_name: all = "//// reflect app.Plugin <init> start     becomes a row in method_table[]: {class number, \"start\", \"()V\", address}. Class.forName compares names with a table of all classes that are in the program. //// resource app/images puts the files in as bytes, and getResource finds them there."; break;
            case later: all = "FTLC_JAVA_OPEN=1 ftlc-plugins -fdlopen Main.java -o main, and then CLASSPATH=plugins.jar ./main. The compiler is a process of its own, or with FTLC_JAVA_OPEN=all a part of the program. It gets a list of all that the program has, compiles the class and what it needs beyond that to a shared library, and dlopen loads it. The class can extend classes of the program, and be used by those that come after it."; break;
            case beside: all = "Inside: -XX:+UseFtlc is the default of that build of OpenJDK 25, whose C++ is compiled by FTLC as well. Beside: plugins/java/jvm of the branch. A class that comes by name at run time is compiled then, or in a large application noted for the next start. It has no debugger, no agents and no list of callers yet."; break;
            case steps: all = "FTLC_JAVA_NATIVE=view.cpp ftlc-plugins -include ftlc_jni.h view.cpp Main.java -o app: a native method Java_View_draw is called directly, without a library to load. It can use the same gamp, the same window and the same OpenGL ES context as the rest."; break;
            case rewritten: all = "resources/demos/source/Umbrella.java and examples/Umbrella.cpp, here without what is between. Of the 189 lines of C++ 58 are what OpenJFX has in itself: two shaders, and the way from a glyph to its curves. FTLC AOT: Umbrella.java compiled ahead of time by FTLC AOT for OpenJDK, with OpenJFX, without a JVM. Medians of nine starts; proportional set size."; break;
            case speed: all = "Core i7-5600U, HD Graphics 5500, 640 x 400, drawn offscreen and without the limit of a display; the middle of three runs, each from a cool processor. OpenJFX: -Djavafx.animation.fullspeed=true -Dprism.vsync=false. resources/demos/source/Umbrellas.java and examples/Umbrellas.cpp."; break;
            case prices: all = "Core i7-5600U, HD Graphics 5500, drawn offscreen; the processor was at 2.6 to 3.1 GHz for its heat. Medians of nine starts, proportional set size after seven seconds, and the middle of each second's frames. A display shows 60 frames per second: what is above that is time left for the application."; break;
            case possible: case uses: all += "All numbers of this presentation, and how they were measured: doc/TechStack.md in gamp."; break;
            case device: all = "Kernel 7.0 with -initrd. /init is 65 KB: it mounts proc, sys and dev, loads virtio-gpu and virtio_input, writes what udev would have written to /run/udev/data, and starts /bin/app. libLLVM, 150 MB, is only linked: a stand-in with its names takes its place."; break;
            case homes: all = "x86-64 and arm64 by the same C++ from the plugin. On the web: WebAssembly with JavaScript Promise Integration for threads, a collector that reads linear memory, WebGL 2 with a framebuffer of its own, and fonts by Typecast2 as elsewhere."; break;
            case licenses: all = "SPDX: MIT; Apache-2.0 OR MIT; GPL-2.0-only WITH Classpath-exception-2.0; OFL-1.1; Zlib; LGPL-2.1-or-later. Files of the JVM itself are GPL-2.0-only without the exception: FTLC AOT has nothing of them in a program."; break;
            case now: all += "This is one C++ file of 2800 lines, and gamp."; break;
            default: break;
        }
        const float size = m_tall ? 0.056f : 0.044f, pad = 0.035f;
        const bool live = all[0] == numbers[0];
        if( live ) { all.erase(0, 1); }
        const float above = !live ? 0.0f : m_tall ? 2.0f : 1.0f;
        static const std::vector<std::string> none;
        const std::vector<std::string>& lines = all.empty() ? none : wrapped(all, ( l.width - 2 * pad ) / size, false);
        const float h = ( above + float(lines.size()) ) * 1.36f * size + 2 * pad - 0.01f;
        push(0, ( 1 - a ) * -0.3f, 1, 1);
        area(l.left, l.bottom, l.width, h, ink, 1);
        area(l.left, l.bottom, 0.012f, h, of_ftlc, 1);
        float y = l.bottom + h - pad - 0.8f * size;
        if( live ) {
            const float end = count(m_numbers[0], l.left + pad, y, size, mix(white, paper, 0.5f), 1, 0, false);
            if( m_tall ) { y -= 1.36f * size; }
            count(m_numbers[1], m_tall ? l.left + pad : end, y, size, mix(white, paper, 0.5f), 1, 0, false);
            y -= 1.36f * size;
        }
        for(const std::string& line_ : lines) { write(line_, l.left + pad, y, size, mix(white, paper, 0.5f), 1); y -= 1.36f * size; }
        pop();
        return h + 0.05f;
    }

    void page_intro(const Rect& r, float a) {
        const float w = m_tall ? r.w : 1.42f, big = m_tall ? 0.190f : 0.183f, left = r.x, size = m_tall ? 0.080f : 0.072f, top = half_height();
        float y = top - ( m_tall ? 0.30f : 0.42f );
        write("From many layers", left, y, big, ink, a, true);
        write("to one program", left, y - 1.18f * big, big, ink, a, true);
        y -= 2.15f * big;
        float x = write("gamp", left, y, size, of_gamp, a, true);
        x = write(",  ", x, y, size, ink, a);
        write("OpenJFX on gamp", x, y, size, of_openjfx, a, true);
        write("FTLC AOT for OpenJDK", write("and  ", left, y - 1.4f * size, size, ink, a), y - 1.4f * size, size, of_ftlc, a, true);
        y -= 3.3f * size;
        // How deep one wants to go
        constexpr const char* more[] = {"how it works", "the real plumbing, too"};
        const float gap = 0.04f, bw = ( w - gap ) / 2, bh = m_tall ? 0.25f : 0.20f;
        for(int i = 0; i < levels; ++i) {
            const float bx = left + float(i) * ( bw + gap );
            const bool on = m_level == i;
            box(bx, y - bh + 0.06f, bw, bh, on ? ink : white, a);
            write(level_names[i], bx + bw / 2, y - 0.38f * bh + 0.06f, m_tall ? 0.078f : 0.064f, on ? white : ink, a, true, 0.5f);
            write(more[i], bx + bw / 2, y - 0.76f * bh + 0.06f, m_tall ? 0.056f : 0.044f, on ? white : ink, 0.85f * a, false, 0.5f);
            button(bx, y - bh + 0.06f, bw, bh, [this, i] { m_level = i; });
        }
        y -= bh + 0.02f;
        write(m_tall ? "Swipe to go on. Poke the animals." : "The arrow keys or a click at the arrow go on. Poke the animals.", left, y, 0.74f * size, ink, 0.75f * a);
        const float stage = y - 0.10f;
        // What changes, in words
        const auto step = [&](float where, float at, float letters) {
            constexpr const char* steps_[] = {"As it usually is: seven layers", "gamp takes the place of GTK and FreeType", "FTLC AOT makes one program of it", "Or only gamp, and your application"};
            constexpr Color colors[] = {ink, of_gamp, of_ftlc, of_gamp};
            const float since = std::fmod(m_page_time, intro_step);
            const int s = state();
            write(steps_[s], where, at, letters, colors[s], a * smooth(0.1f, 0.7f, since) * ( 1 - smooth(intro_step - 0.4f, intro_step, since) ), true, 0.5f);
        };
        if( m_tall ) {
            const float high = std::min(stage - r.y - 0.14f, 1.35f);
            tower({r.x + 0.42f, r.y + 0.02f, r.w - 0.42f, high});
            step(r.x + r.w / 2, r.y + 0.08f + std::min(high, ( r.w - 0.42f ) / tower_wide * tower_high), 0.062f);
            star_whale(r.x + 0.35f, stage - 0.30f, 0.30f, 0.9f * a);
        } else {
            const float away = ( 1 - a ) * ( half_width() + 0.2f );
            tower({0.08f + away, r.y, r.x + r.w - 0.08f, 2 * half_height() - 0.34f - ( r.y + half_height() )});
            step(( 0.08f + r.x + r.w ) / 2 + away, half_height() - 0.25f, 0.066f);
        }
        // They go by, one after the other, to see what this is.
        const float span = 2 * half_width() + 1.2f;
        constexpr Animal who[] = {duck, snail, penguin, tortoise, fox, duke_waves};
        constexpr const char* says[] = {"A gamp is an old word for a large umbrella, after Mrs Gamp in a novel by Charles Dickens.|Press me again. I have more to say.|Quack.", "I am not slow. I carry a whole system.|One step at a time. That is also how this story goes.", "I come along wherever there is a kernel.|It is warm in here. Is that the GPU?",
                                        "I was compiled by gcc. I am careful, and that takes time.|I won against a hare once. People still talk about it.", "What is below that layer? And below that one?|I like questions that have a bottom.", "Hello! I am Duke, and I come with OpenJDK.|I have waved since 1995. My arm is fine, thank you."};
        const float path = m_tall ? w : 1.42f, high = m_tall ? 0.30f : std::min(0.30f, std::max(0.05f, stage - r.y));
        for(int i = 0; i < ( m_tall ? 3 : 6 ); ++i) {
            const float k = std::fmod(m_page_time * 0.045f + float(i) / ( m_tall ? 3.0f : 6.0f ), 1.0f);
            (void)span;
            const float px = left + ( m_tall ? 0.22f : path ) * ( m_tall ? 1.0f : k ), edge = smooth(0, 0.08f, k) * ( 1 - smooth(0.92f, 1, k) );
            if( m_tall ) {
                stands(who[i], px, r.y + 0.02f + 0.33f * float(i), high, 1, says[i], a);
            } else {
                stands(who[i], px, r.y, high * ( 0.3f + 0.7f * edge ), 1, says[i], a * edge, true);
            }
        }
    }

    /** Where it can be: the same duck in the same rain each time, and behind its window all that has to run before. */
    /** The button that switches something on and off */
    void power(float x, float y, float r, float a) {
        constexpr Color on{0.45f, 0.92f, 0.60f};
        constexpr int n = 24;
        const auto at = [](int i) { return pi / 2 + 0.62f + ( 2 * pi - 1.24f ) * float(i) / float(n); };
        for(int i = 0; i < n; ++i) { line(x + r * std::cos(at(i)), y + r * std::sin(at(i)), x + r * std::cos(at(i + 1)), y + r * std::sin(at(i + 1)), 0.19f * r, on, a); }
        line(x, y + 0.15f * r, x, y + 1.12f * r, 0.19f * r, on, a);
    }
    /** Two stacks: in the second gamp comes for GTK and FreeType. */
    void page_replaced(const Rect& r, float a, float t) {
        const float between_ = 0.62f, w = 2 * tower_wide + between_ + ( m_tall ? 0 : 1.15f ), second = tower_wide + between_, go_ = smooth(2.2f, 4.2f, t), come = smooth(4.0f, 6.0f, t);
        fitted(r, w, tower_high + 0.10f, [&] {
            for(int side_ = 0; side_ < 2; ++side_) {
                const float x = side_ ? second : 0;
                haze(x + tower_wide / 2 + 0.06f, 0.20f, 0.90f, 0.30f, ink, 0.42f * a);
                write(side_ ? "with gamp" : "as it usually is", x + tower_wide / 2, tower_high + 0.02f, 0.080f, side_ ? of_gamp : ink, a, true, 0.5f);
                for(int l = 0; l < layers; ++l) {
                    const Place p = wanted(Layer(l), usual), q = wanted(Layer(l), with_gamp);
                    const Look k = look(Layer(l), side_ && openjfx == l && come > 0.5f ? with_gamp : usual);
                    const float k1 = !side_ ? 0 : curves_ == l ? come : q.there < p.there ? go_ : come;
                    const float pulled = !side_ && ( gtk == l || pixels == l ) ? -0.07f * go_ : 0;
                    plate(x + tower_wide / 2 + mix(p.x, q.x, k1) + pulled, 0.215f + mix(p.y, q.y, k1) + thick, 1, k.what, k.by, k.c, k.by_color, a * mix(p.there, q.there, k1));
                }
            }
            // Both of these became this one.
            const float low = 0.215f + 2 * apart, x0 = tower_wide - 0.02f, x1 = second - 0.01f, in = a * come;
            line(x0, low + apart + thick, mix(x0, x1, come), mix(low + apart + thick, low + thick, come), 0.008f, of_gamp, in);
            line(x0, low, mix(x0, x1, come), low, 0.008f, of_gamp, in);
            if( !m_tall ) { stands(duck, w - 0.48f, 0.02f, 0.62f, -1, "Two out, one in.|One umbrella for two. Cozy.|Tidy. That sparks joy.", a); }
        });
    }
    /** What gamp is made of, drawn as it stands: from the application down to the hardware */
    void page_inside(const Rect& r, float a, float t) {
        struct Piece { const char* name; const char* what; };
        static constexpr Piece parts[] = {{"windows, events", "a window, keys, pointer"}, {"curves", "shapes become triangles"}, {"Typecast2", "fonts become curves"}, {"jaulib", "geometry, time, files"}};
        struct Base { const char* name; const char* what; const char* why; const char* on; Color c, below; };
        static constexpr Base bases[] = {{"SDL2", "A library that opens a window, and hears keys, pointer and sound.", "Why: it knows desktops, the bare console and the web. gamp asks once, and has them all.", "Linux", of_others, of_system},
                                         {"OpenGL ES 2", "The language in which a program tells the GPU what to draw.", "Why: the GPUs of PCs, phones and small devices understand it, and so does the web.", "The GPU", of_openjfx, {0.27f, 0.29f, 0.45f}}};
        const float w = m_tall ? 1.60f : 2.88f, gap = 0.05f, bar = 0.14f, ph = m_tall ? 0.24f : 0.26f, gh = 0.16f + ( m_tall ? 2 * ph + gap : ph ) + 0.05f, bh = m_tall ? 0.47f : 0.49f;
        const float h = bar + gap + gh + gap + ( m_tall ? 2 * ( bh + bar ) + gap : bh + bar );
        fitted(r, w, h, [&] {
            const auto in = [&](int i) { return a * smooth(0.25f + 0.7f * float(i), 0.95f + 0.7f * float(i), t); };
            const auto slab = [&](const char* s, float x, float y, float sw, Color c, float alpha) { box(x, y, sw, bar, c, alpha); write(s, x + sw / 2, y + 0.045f, 0.066f, 0.3f * c.r + 0.59f * c.g + 0.11f * c.b < 0.55f ? white : ink, alpha, true, 0.5f); };
            // From below, as it is built
            float y = h - bar;
            slab("Your application", 0, y, w, ink, in(3));
            y -= gap + gh;
            box(0, y, w, gh, of_gamp, in(2));
            write("gamp", 0.06f, y + gh - 0.115f, 0.090f, white, in(2), true);
            const int across = m_tall ? 2 : 4;
            const float pw = ( w - 0.10f - gap * float(across - 1) ) / float(across);
            for(int i = 0; i < 4; ++i) {
                const float x = 0.05f + float(i % across) * ( pw + gap ), py = y + 0.05f + ( m_tall && i < 2 ? ph + gap : 0 );
                box(x, py, pw, ph, white, in(2));
                write(parts[i].name, x + 0.04f, py + ph - 0.10f, 0.066f, of_gamp, in(2), true);
                tell(parts[i].what, x + 0.04f, py + ph - 0.185f, pw - 0.06f, 0.048f, ink, 0.86f * in(2), false, 1.2f);
            }
            for(int i = 0; i < 2; ++i) {
                const float bw = m_tall ? w : ( w - gap ) / 2, x = m_tall ? 0 : float(i) * ( bw + gap ), top = y - gap - ( m_tall ? float(i) * ( bh + bar + gap ) : 0 );
                box(x, top - bh, bw, bh, white, in(1));
                area(x + 0.02f, top - 0.012f, bw - 0.04f, 0.012f, bases[i].c, in(1));
                write(bases[i].name, x + 0.05f, top - 0.110f, 0.078f, bases[i].c, in(1), true);
                const float y2 = tell(bases[i].what, x + 0.05f, top - 0.195f, bw - 0.10f, 0.054f, ink, in(1), false, 1.25f);
                tell(bases[i].why, x + 0.05f, y2 - 0.012f, bw - 0.10f, 0.054f, ink, 0.80f * in(1), false, 1.25f);
                slab(bases[i].on, x, top - bh - bar, bw, bases[i].below, in(0));
            }
        });
    }
    void page_window(const Rect& r, float a, float t) {
        // Linux and its console are no windows: the one is switched on, and the other asks what to do.
        enum Form { framed, machine, prompt };
        struct Behind { const char* name; const char* says[3]; Color c; Form form = framed; };
        static constexpr Color screen{0.07f, 0.08f, 0.12f};
        static constexpr Behind kernel{"Linux", {"", "", ""}, screen, machine}, console{"$ ./your-application", {"", "", ""}, {0.01f, 0.01f, 0.02f}, prompt},
            xorg{"X server", {"X.Org X Server 1.21", "(II) modeset(0): glamor", "(II) event3: keyboard"}, {0.20f, 0.20f, 0.24f}}, manager{"window manager", {"panel, icons, search", "files, settings", "updates: 47"}, {0.38f, 0.33f, 0.48f}},
            composer{"Wayland desktop", {"wl_compositor, xdg_shell", "panel, icons, search", "updates: 47"}, {0.38f, 0.33f, 0.48f}}, browser{"browser", {"V8, Blink, WebGL", "23 other tabs", "GPU process"}, {0.16f, 0.36f, 0.52f}};
        struct Home { const char* name; const char* driver; const Behind* behind[3]; const char* time; const char* memory; const char* good; };
        static constexpr Home all[] = {{"X11", "x11", {&kernel, &xorg, &manager}, "30 s", "1 GB", "older desktops, and windows over a network"}, {"Wayland", "wayland", {&kernel, &composer, nullptr}, "30 s", "1 GB", "desktops and laptops of today"},
                                       {"the bare console", "KMSDRM", {&kernel, &console, nullptr}, "12 s", "0.2 GB", "kiosks, machines, instruments"}, {"the web", "page", {&kernel, &composer, &browser}, "35 s", "1.4 GB", "showing, teaching, trying out"}};
#if defined(__EMSCRIPTEN__)
        const std::string here = "page";
#else
        const std::string here = m_driver;
#endif
        constexpr float w = 0.67f, gap = 0.067f, row = 1.16f, fw = 0.53f, fh = 0.36f, bar = 0.062f;
        const int across = m_tall ? 2 : 4;
        fitted(r, float(across) * ( w + gap ) - gap, ( m_tall ? 2 * row + 0.04f : row ) + 0.06f, [&] {
            for(int i = 0; i < 4; ++i) {
                const Home& q = all[i];
                const float x = float(i % across) * ( w + gap ), y = ( m_tall && i < 2 ? row + 0.04f : 0 ) + 0.50f;  // NOLINT
                int n = 0;
                while( n < 3 && q.behind[n] ) { ++n; }
                // One after the other, as they start
                for(int k = 0; k <= n; ++k) {
                    const float from = 0.3f + 0.25f * float(i) + 1.1f * float(k), in = smooth(from, from + 0.5f, t), back = float(n - k);
                    if( in <= 0 ) { continue; }
                    const float wx = x + 0.046f * back, wy = y + ( bar + 0.012f ) * back + 0.10f * ( 1 - in );
                    const Behind* const b = k < n ? q.behind[k] : nullptr;
                    const Color c = b ? b->c : ink;
                    haze(wx + fw / 2, wy, 0.56f * fw, 0.06f, ink, 0.55f * in * a);
                    const Form form = b ? b->form : 1 < n && &console == q.behind[1] ? prompt : framed;
                    const float high = framed == form ? fh : fh + bar;
                    area(wx, wy, fw, high, !b ? of_gamp : framed == form ? mix(c, ink, 0.25f) : c, in * a);
                    if( framed == form ) {
                        lit(0.9f, 0.5f);
                        area(wx, wy + fh, fw, bar, c, in * a);
                        lit(1, 0);
                        for(int d = 0; d < 3; ++d) { oval(wx + fw - 0.032f - 0.032f * float(d), wy + fh + bar / 2, 0.009f, 0.009f, d ? paper : rust, 0, in * a); }
                    } else if( machine == form ) {
                        power(wx + fw / 2, wy + 0.48f * fh, 0.085f, in * a);
                        power(wx + fw - 0.036f, wy + fh + bar / 2, 0.017f, in * a);
                    }
                    if( b || framed == form ) {
                        const float end = write(b ? b->name : "your application", wx + 0.025f, wy + fh + 0.019f, 0.036f, white, in * a, !b);
                        if( prompt == form && std::fmod(m_time, 1.0f) < 0.6f ) { area(end + 0.010f, wy + fh + 0.014f, 0.016f, 0.034f, white, in * a); }
                    }
                    if( b ) {
                        // What it says while it starts; the next window soon covers it
                        for(int l = 0; l < 3; ++l) { write(b->says[l], wx + 0.025f, wy + fh - 0.055f - 0.052f * float(l), 0.033f, {0.62f, 0.92f, 0.66f}, in * a * smooth(from + 0.05f * float(l), from + 0.05f * float(l) + 0.05f, t)); }
                        continue;
                    }
                    between(wx, wy, fw, high, [&] {
                        std::vector<Point> rain;
                        for(int d = 0; d < 60; ++d) {
                            const float z = float(d), rx = std::fmod(z * 0.61803f, 1.0f), ry = std::fmod(z * 0.75488f - m_time * ( 0.7f + 0.3f * rx ) + 1000, 1.0f);
                            if( std::abs(rx - 0.49f) * fw > 0.125f || ry > 0.88f ) { rain.push_back({rx * fw, ry * high, 0.011f, 0}); }
                        }
                        streaks(rain, wx, wy, white, 0.55f * in * a);
                        push(wx + fw / 2, wy + 0.012f, 0.225f, 0.225f);
                        haze(0, 0.02f, 0.6f, 0.10f, ink, 0.6f);
                        animal(duck, m_time, false);
                        push(-0.02f, 0.97f + 0.015f * std::sin(m_time * 3), 0.50f, 0.50f, 0.08f * std::sin(m_time * 1.3f));
                        lit(0.82f, 0.20f, -0.05f);
                        draw(m_umbrella, 0, 0, 1, white, 1);
                        lit(1, 0);
                        pop();
                        pop();
                    });
                }
                const int mine = m_animal++;
                button(x, y, w, fh, [this, mine] { poke(mine); });
                if( mine == m_poked ) {
                    m_said = {i == 2 ? "No desktop? More room for me.|A prompt and I are old friends.|It is quiet here. I like it." : i == 3 ? "I am in a tab. Please do not open 23 others.|I came over the network. It was damp.|Nobody installed me." : "Write once, quack anywhere.|The same feathers in every window.|Have you tried to move me? I come along.", {m_frame.x + ( x + fw / 2 ) * m_frame.ax, m_frame.y + ( y + 0.32f ) * m_frame.by}, 1 - smooth(5.4f, 6, m_poked_time)};
                }
                const bool this_one = here == q.driver;
                const float in = a * smooth(0.08f * float(i) + 0.3f, 0.08f * float(i) + 0.6f, t), end = write(q.name, x, y - 0.105f, 0.074f, ink, in, true);
                if( this_one ) { write("you are here", end + 0.03f, y - 0.100f, 0.044f, of_ftlc, in, true); }
                float e = write(q.time, x, y - 0.205f, 0.072f, of_ftlc, in, true);
                e = write(" and ", e, y - 0.203f, 0.050f, ink, 0.8f * in);
                write(q.memory, e, y - 0.205f, 0.072f, of_gamp, in, true);
                write("Suitable for", x, y - 0.290f, 0.050f, ink, in, true);
                tell(q.good, x, y - 0.355f, w, 0.050f, ink, 0.86f * in, false, 1.25f);
            }
            tell("About: from power off to the working application, and the memory of all that runs then, on a laptop of 2015.", 0, m_tall ? 0.03f : 0, m_tall ? 1.40f : 2.9f, 0.044f, ink, 0.72f * a);
        });
    }

    void page_curves(const Rect& under, const Rect& r, float a) {
        const float size = 0.98f * std::min(r.w, r.h) * 1.25f * std::pow(2.0f, m_shown[curves] - 1), x = r.x + r.w / 2, near = 1 - std::pow(0.5f, m_shown[curves]);
        // To the middle of a curve at its edge
        const float names = 0.09f, h = r.h - names, ox = x - m_letter_x * size * near, oy = r.y + h / 2 - m_letter_y * size * near;
        const bool lines = m_toggled[curves];
        between(r.x, r.y, r.w / 2, h, [&] {
            area(r.x, r.y, r.w, h, white, a);
            for(int i = 0; i < 8; ++i) { draw(m_cells[i], ox, oy, size, mix(white, ink, float(i + 1) / 8), a); }
        });
        between(x, r.y, r.w / 2, h, [&] {
            area(x, r.y, r.w, h, white, a);
            draw_by(m_letter, ox, oy, size, 0, 0, size, of_gamp, a, GL_TRIANGLES, lines ? 0.30f * a : 0);
            if( lines ) { draw_by(m_letter_edges, ox, oy, size, 0, 0, size, ink, 0.8f * a, GL_LINES); }
        });
        area(x - 0.002f, r.y, 0.004f, h, ink, a);
        write("pixels", x - 0.03f, r.y + h + 0.025f, 0.060f, ink, a, true, 1);
        write("curves", x + 0.03f, r.y + h + 0.025f, 0.060f, of_gamp, a, true);
        fitted(under, 1.36f, m_tall ? 0.52f : 0.66f, [&] {
            const float dy = m_tall ? 0.20f : 0.235f, one_ = m_tall ? 0.16f : 0.18f;
            float y = m_tall ? 0.37f : 0.49f;
            char s[32];
            snprintf(s, sizeof(s), "%.0f", double(size * m_unit));
            float end = count(s, 0, y, one_, ink, a);
            write(" pixels large, now", end, y, 0.064f, ink, 0.86f * a);
            y -= dy;
            end = count(std::to_string(m_letter.count / 3), 0, y, one_, of_gamp, a);
            write(" triangles, at any size", end, y, 0.064f, ink, 0.86f * a);
            // Closer, and back
            for(int i = 0; i < 2; ++i) {
                const float bx = float(i) * 0.46f;
                draw(m_ring, bx + 0.05f, 0.06f, 0.05f, of_gamp, a);
                write(i ? "–" : "+", bx + 0.05f, 0.037f, 0.070f, of_gamp, a, true, 0.5f);
                write(i ? "back" : "closer", bx + 0.13f, 0.040f, 0.064f, of_gamp, a);
                button(bx, 0, 0.42f, 0.13f, [this, i] { change(i ? -2 : 2); });
            }
        }, 1);
        if( !m_tall ) { stands(snail, under.x + 1.16f, under.y, 0.22f, 1, "Zoom in. Enhance! ... and here it really works.|I have seen pixels from close by. They have corners.|Curves are my thing. Look at my house.", a); }
    }

    /** 0 is open and 1 is folded: eight panels of cloth on eight ribs, seen a little from above. Returns how many corners it has. */
    int open_umbrella(float cx, float cy, float size, float k, float a, bool points_too) {
        struct Spot { float x, y; };
        constexpr int ribs = 8;
        const float half_way = 4 * k * ( 1 - k );
        // A rib is a curve from the top to its tip, by how far it is from the stick, and how high
        const Spot pull{mix(0.84f, 0.085f, k), mix(-0.05f, -0.50f, k) - 0.10f * half_way}, tip{mix(1.0f, 0.105f, k), mix(-0.50f, -1.18f, k) - 0.16f * half_way};
        // It is twisted at the very end. Until then there is a rib at each side, so that no panel is bent over itself.
        const float twist = 1.2f * std::pow(k, 9.0f);
        const auto seen = [&](float angle, Spot q, float turned) {
            const float v = angle + turned * twist;
            return Spot{q.x * std::cos(v), q.y + 0.13f * q.x * std::sin(v)};
        };
        const auto at = [&](int i) { return 2 * pi * float(i) / ribs; };
        push(cx, cy, size, size, 0.03f * std::sin(m_time * 0.9f));
        const auto begin = std::chrono::steady_clock::now();
        struct Panel { std::vector<Point> points; float back; Color c; };
        std::vector<Panel> panels;
        int corners = 0;
        for(int i = 0; i < ribs; ++i) {
            const float a0 = at(i), a1 = at(i + 1), am = ( a0 + a1 ) / 2;
            const Spot top{0, 0}, p0 = seen(a0, pull, 0.5f * k), t0 = seen(a0, tip, k), p1 = seen(a1, pull, 0.5f * k), t1 = seen(a1, tip, k);
            const Spot hem = seen(am, {tip.x * mix(0.82f, 1.0f, k), tip.y + mix(0.17f, 0.06f, k)}, k);
            const Color outside = i % 2 ? of_gamp : mix(of_gamp, white, 0.22f);
            if( const float back = std::sin(am + twist); back > 0 ) {
                // The far side bends over itself, as seen from here: up over the crown, and down again inside. An outline cannot say that. So it is
                // a net of the same surface, and each piece of it shows its outside or its inside.
                constexpr int along = 20, around = 8;
                const auto cloth_at = [&](int m, int n) {
                    const float q = float(m) / along, u = float(n) / around, e = 1 - q, sag = 4 * u * ( 1 - u ) * q * q;
                    const Spot l{2 * q * e * p0.x + q * q * t0.x, 2 * q * e * p0.y + q * q * t0.y}, r{2 * q * e * p1.x + q * q * t1.x, 2 * q * e * p1.y + q * q * t1.y};
                    return Point{mix(l.x, r.x, u) + sag * ( hem.x / 2 - ( t0.x + t1.x ) / 4 ), mix(l.y, r.y, u) + sag * ( hem.y / 2 - ( t0.y + t1.y ) / 4 ), 0, 0};
                };
                Panel in{{}, back + 0.01f, mix(of_gamp, ink, 0.55f)}, out{{}, back, outside};
                for(int m = 0; m < along; ++m) {
                    for(int n = 0; n < around; ++n) {
                        const Point q[4] = {cloth_at(m, n), cloth_at(m + 1, n), cloth_at(m + 1, n + 1), cloth_at(m, n + 1)};
                        for(const int k0 : {1, 2}) {
                            const Point &b = q[k0], &d = q[k0 + 1];
                            const bool faces = ( b.x - q[0].x ) * ( d.y - q[0].y ) - ( b.y - q[0].y ) * ( d.x - q[0].x ) > 0;
                            for(const Point& z : {q[0], b, d}) { ( faces ? out : in ).points.push_back(z); }
                        }
                    }
                }
                panels.push_back(std::move(in));
                panels.push_back(std::move(out));
                continue;
            }
            Contour c{{top.x, top.y, true}, {p0.x, p0.y, false}, {t0.x, t0.y, true}, {hem.x, hem.y, false}, {t1.x, t1.y, true}, {p1.x, p1.y, false}};
            float turns = 0;
            for(size_t q = 0; q < c.size(); ++q) { turns += c[q].x * c[(q + 1) % c.size()].y - c[(q + 1) % c.size()].x * c[q].y; }
            if( std::abs(turns) < 0.004f ) {
                continue;  // one sees only its edge
            }
            const bool inside = turns < 0;
            if( turns < 0 ) { std::reverse(c.begin() + 1, c.end()); }
            Panel p{{}, std::sin(am + twist), inside ? mix(of_gamp, ink, 0.55f) : outside};
            triangles({c}, 0, p.points);
            corners += int(p.points.size());
            panels.push_back(std::move(p));
        }
        m_fold_ms = mix(m_fold_ms, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begin).count(), 0.06f);
        std::sort(panels.begin(), panels.end(), [](const Panel& p, const Panel& q) { return p.back > q.back; });
        const auto cloth = [&](bool behind) {
            for(const Panel& p : panels) {
                if( ( p.back > 0 ) != behind ) { continue; }
                glBindBuffer(GL_ARRAY_BUFFER, m_moving);
                glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(p.points.size() * sizeof(Point)), p.points.data(), GL_STREAM_DRAW);
                Mesh m;
                m.buffer = m_moving, m.count = GLsizei(p.points.size());
                lit(behind ? 0.80f : 1.12f, 0.45f, behind ? 0.05f : -0.16f);
                draw(m, 0, 0, 1, p.c, a);
            }
            lit(1, 0);
        };
        cloth(true);
        // The stick, and the runner that pushes the ribs out
        const float runner = mix(-0.42f, -0.98f, k);
        for(int i = 0; i < ribs; ++i) {
            const Spot q = seen(at(i), {mix(0.56f, 0.07f, k), mix(-0.16f, -0.60f, k)}, 0.5f * k);
            line(0, runner, q.x, q.y, 0.011f, mix(ink, white, 0.45f), a);
        }
        limb(0, 0.10f, 0, -1.36f, 0.036f, mix(fur, ink, 0.35f));
        for(int i = 0; i < 12; ++i) {  // its handle
            const float v = pi * float(i) / 12, w = pi * float(i + 1) / 12;
            limb(0.10f - 0.10f * std::cos(v), -1.36f - 0.10f * std::sin(v), 0.10f - 0.10f * std::cos(w), -1.36f - 0.10f * std::sin(w), 0.045f, mix(fur, ink, 0.35f));
        }
        line(0, runner - 0.05f, 0, runner + 0.03f, 0.070f, ink, a);
        // A rib is under each seam on this side: between two soft edges the light would shine through.
        for(int i = 0; i < ribs; ++i) {
            if( std::sin(at(i) + twist) < -0.1f ) {
                const Spot p = seen(at(i), pull, 0.5f * k), q = seen(at(i), tip, k);
                float x = 0, y = 0;
                for(int m = 1; m <= 16; ++m) {
                    const float z = float(m) / 16, e = 1 - z, nx = 2 * z * e * p.x + z * z * q.x, ny = 2 * z * e * p.y + z * z * q.y;
                    line(x, y, nx, ny, 0.007f, mix(of_gamp, ink, 0.25f), a);
                    x = nx, y = ny;
                }
            }
        }
        cloth(false);
        oval(0, 0.10f, 0.022f, 0.022f, ink, 0, a);
        if( points_too ) {
            // The points that pull
            for(int i = 0; i < ribs; ++i) {
                const Spot p = seen(at(i), pull, 0.5f * k), q = seen(at(i), tip, k);
                line(0, 0, p.x, p.y, 0.004f, of_ftlc, 0.5f * a); line(p.x, p.y, q.x, q.y, 0.004f, of_ftlc, 0.5f * a);
                oval(p.x, p.y, 0.020f, 0.020f, of_ftlc, 0, a); oval(q.x, q.y, 0.016f, 0.016f, ink, 0, a);
            }
        }
        pop();
        return corners;
    }
    /** How it began: it rained. */
    /** Puts a part of Jausoft's logo together, as NewYear2027 does: its triangles come flying, and at 1 all are in their places. */
    void assemble(int part, float x, float y, float size, Color c, float alpha, float k) {
        if( k <= 0 || m_jausoft_points[part].empty() ) { return; }
        if( k >= 1 ) { draw(m_jausoft[part], x, y, size, c, alpha); return; }
        std::vector<Point> moved = m_jausoft_points[part];
        for(size_t i = 0; i + 2 < moved.size(); i += 3) {
            const float n = float(i / 3), own_ = std::fmod(n * 0.61803f, 1.0f), other = std::fmod(n * 0.75488f + 0.2f, 1.0f);
            const float there = smooth(own_ * 0.62f, own_ * 0.62f + 0.38f, k), away = 1 - there, turn = away * ( other - 0.5f ) * 9, angle = 2 * pi * other + away * 2.2f, far = away * ( 0.7f + 1.6f * own_ ) / size * 0.55f;
            const float grow = 1 + 4.8f * away * there, cs = std::cos(turn) * grow, sn = std::sin(turn) * grow;
            Point* const q = &moved[i];
            const float cx = ( q[0].x + q[1].x + q[2].x ) / 3, cy = ( q[0].y + q[1].y + q[2].y ) / 3;
            for(int l = 0; l < 3; ++l) {
                const float dx = q[l].x - cx, dy = q[l].y - cy;
                q[l].x = cx + dx * cs - dy * sn + far * std::cos(angle), q[l].y = cy + dx * sn + dy * cs + far * std::sin(angle);
            }
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_flying);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(moved.size() * sizeof(Point)), moved.data(), GL_STREAM_DRAW);
        Mesh m;
        m.buffer = m_flying, m.count = GLsizei(moved.size());
        draw(m, x, y, size, c, alpha * smooth(0, 0.25f, k));
    }

    /** The time in the story of the opening: slower than the clock, and where there is something to read the next scene waits. What moves does not: it has a
        clock that never stops. */
    static constexpr float slower = 1.5f;
    static float told(float seconds) {
        struct Wait { float at, seconds; };
        constexpr Wait waits[] = {{7.6f, 1.2f}, {10.9f, 1.2f}, {14.7f, 2.5f}};
        float t = seconds / slower;
        for(const Wait& w : waits) { t = t < w.at ? t : std::max(w.at, t - w.seconds / slower); }
        return t;
    }
    void page_opening(float a, float t, float moving) {
        const float ground = -half_height() + ( m_tall ? 0.55f : 0.34f ), big = m_tall ? 0.118f : 0.150f, wide_ = half_width();
        const float open = smooth(5.2f, 6.1f, t), bright = smooth(5.6f, 7.4f, t), aside = m_tall ? 0 : smooth(11.0f, 12.2f, t), duck_x = mix(-wide_ - 0.4f, 0, smooth(1.0f, 2.8f, t)) - ( wide_ - 0.62f ) * aside, size = m_tall ? 0.52f : 0.60f;
        const Color words = bright < 0.45f ? white : ink;
        haze(0, ground - 0.02f, 1.6f * wide_, 0.20f, mix(of_system, ink, 0.3f), 0.45f);
        // Rain, and rings where it falls
        std::vector<Point> rain;
        for(int i = 0; i < 260; ++i) {
            const float n = float(i), x = wide_ * ( 2 * std::fmod(n * 0.61803f, 1.0f) - 1 ), k = std::fmod(n * 0.75488f + m_time * ( 0.9f + 0.4f * std::fmod(std::abs(std::sin(n * 12.9898f)) * 437.585f, 1.0f) ), 1.0f), y = mix(half_height() + 0.1f, ground - 0.06f, k);
            if( open < 0.4f || std::abs(x - duck_x) > 0.62f * open || y > ground + 1.28f ) { rain.push_back({x, y, 0.022f, 0}); }
            if( k > 0.96f && i % 4 == 0 ) { haze(x, ground - 0.06f, 0.07f * ( k - 0.94f ) * 16, 0.02f, white, 0.5f); }
        }
        streaks(rain, 0, 0, mix(Color{0.75f, 0.82f, 1}, of_gamp, bright), 0.65f * ( 1 - 0.6f * bright ) * ( 1 - 0.7f * smooth(11, 12, t) ));
        // And then it rains other things
        const float above = half_height() - ( m_tall ? 0.72f : 0.46f );
        constexpr const char* things[] = {"update 3 of 47", "libfoo.so.6", "restart now?", "a new toolkit", "JVM 8, 11, 17, 21, 25", "missing font", "works for me", "node_modules", "deprecated"};
        for(int i = 0; i < int(std::size(things)); ++i) {
            const float q = moving - 2.5f - 0.52f * float(i), x0 = duck_x + 0.26f * float(( i * 5 ) % 3 - 1), hit = ground + ( moving > 5.5f ? 1.10f : 0.44f );
            if( q < 0 || q > 2.6f ) { continue; }
            const float fall = above - 1.9f * q * q, when = std::sqrt(std::max(0.01f, ( above - hit ) / 1.9f)), after = std::max(0.0f, q - when), way = i % 2 ? 1.0f : -1.0f;
            const float x = x0 + way * 0.95f * after, y = after > 0 ? hit + 1.1f * after - 2.2f * after * after : fall, turn_ = way * ( 0.10f - 1.7f * after );
            if( y < ground - 0.5f ) { continue; }
            const float lw = text(things[i], true).width * 0.064f + 0.08f;
            const float here = smooth(0, 0.15f, q);
            push(x, y, here, here, turn_);
            box(-lw / 2, -0.055f, lw, 0.11f, i % 3 == 0 ? of_java : i % 3 == 1 ? of_others : of_ftlc, a, 0.02f);
            write(things[i], 0, -0.022f, 0.064f, i % 3 == 0 ? ink : white, a, true, 0.5f);
            pop();
        }
        if( t > 4.6f ) { open_umbrella(duck_x - 0.02f, ground + 1.00f, 0.66f - 0.08f * aside, 1 - open, 1, false); }
        const bool walks = ( t > 1.0f && t < 2.8f ) || ( aside > 0 && aside < 1 ), flinches = t > 2.9f && t < 5.2f;
        haze(duck_x, ground + 0.01f, 0.62f * size, 0.10f * size, ink, 0.6f);
        // From one way to move to the next without a jerk
        const float stride = smooth(1.0f, 1.3f, t) * ( 1 - smooth(2.4f, 2.8f, t) ) + smooth(0, 0.15f, aside) * ( 1 - smooth(0.80f, 1, aside) ), shiver = smooth(2.8f, 3.0f, t) * ( 1 - smooth(4.9f, 5.2f, t) );
        push(duck_x + 0.02f, ground + 0.03f * stride * std::abs(std::sin(moving * 11)) + 0.018f * shiver * std::sin(moving * 31) + 0.03f * ( 1 - stride ) * bright * std::abs(std::sin(m_page_time * 4)), size, size * ( 1 - 0.07f * shiver ),
             0.09f * stride * std::sin(moving * 11));
        animal(duck_dry, m_page_time, walks || flinches);
        pop();
        const auto say = [&](const char* s, float from, float to, float y, float letters, Color c, bool bold) {
            const float k = smooth(from, from + 0.35f, t) * ( 1 - smooth(to - 0.3f, to, t) );
            if( k > 0 ) { tell(s, 0, y + 0.04f * ( 1 - smooth(from, from + 0.35f, t) ), 1.85f * wide_, letters, c, k * a, bold, 1.2f, 0.5f); }
        };
        const float top = half_height() - ( m_tall ? 0.42f : 0.30f );
        say("It rained.", 0.3f, 2.4f, top, big, words, true);
        say("First water. Then updates.", 2.5f, 5.3f, top, big, words, true);
        say("Until somebody opened an umbrella.", 5.5f, 8.2f, top, m_tall ? 0.100f : big, words, true);
        say("An old word for that is", 8.4f, 11.3f, top, 0.6f * big, words, false);
        say("gamp", 8.9f, 11.3f, top - 1.45f * big, 1.6f * big, of_gamp, true);
        // And what else it stands for, and whose it is
        struct Meaning { const char* letter; const char* word; const char* more; Color c; };
        static constexpr Meaning meanings[] = {{"G", "Graphics", "curves and light, by the GPU", of_gamp}, {"A", "Audio", "what one hears", of_openjfx}, {"M", "Multimedia", "pictures that move", of_ftlc}, {"P", "Processing", "of data, and with AI", of_others}};
        const float step = m_tall ? 0.43f : 0.49f, x0 = m_tall ? -1.5f * step : wide_ - 0.28f - 3 * step, ly = m_tall ? half_height() - 0.72f : 0.44f;
        for(int i = 0; i < 4; ++i) {
            const Meaning& m = meanings[i];
            const float from = 11.5f + 0.16f * float(i), k = smooth(from, from + 0.6f, t), said = smooth(12.5f + 0.5f * float(i), 13.1f + 0.5f * float(i), t), x = x0 + step * float(i), turn = said * ( 1 - said ) * 4;
            if( k <= 0 ) { continue; }
            write(m.letter, x, ly + 0.25f * ( 1 - k ) * ( 1 - k ), ( m_tall ? 0.42f : 0.46f ) * ( 1 + 0.10f * turn ), m.c, a * k, true, 0.5f);
            write(m.word, x, ly - 0.13f - 0.04f * ( 1 - said ), m_tall ? 0.074f : 0.082f, ink, a * said, true, 0.5f);
            tell(m.more, x, ly - 0.21f - 0.04f * ( 1 - said ), step - 0.05f, m_tall ? 0.050f : 0.053f, ink, 0.8f * a * said, false, 1.2f, 0.5f);
        }
        const float who = a * smooth(15.0f, 15.9f, t), where = a * smooth(15.8f, 16.6f, t), mark = m_tall ? 0.46f : 0.50f, mx = m_tall ? -0.44f : x0 + 0.10f, my = m_tall ? ly - 0.72f : -0.16f, wx = mx + 0.68f * mark;
        if( who > 0 ) {
            static constexpr Color shades[] = {{0.624f, 0.643f, 0.788f}, {0.004f, 0.004f, 0.30f}, {0.02f, 0.02f, 0.05f}};
            for(int i = 0; i < 3; ++i) { assemble(i, mx, my, mark, shades[i], a, std::clamp(( t - 14.8f ) / 2.2f, 0.0f, 1.0f)); }
            write("created by", wx, my + 0.155f, 0.066f, ink, 0.8f * who);
            write("Jausoft", wx, my - 0.010f, 0.185f, of_gamp, who, true);
            write("Sven Göthel", wx, my - 0.125f, 0.090f, ink, where);
            write("Göthel Software", wx, my - 0.205f, 0.060f, ink, 0.8f * where);
            button(mx - mark / 2, my - mark / 2, wx - mx + 0.9f, mark, [] { SDL_OpenURL(web_gamp); });
        }
    }

    /** 0 is open and 1 is folded: eight panels of cloth on eight ribs, seen a little from above. */
    void page_fold(const Rect& under, const Rect& r, float a) {
        const float k = smooth(0, 1, m_shown[fold]), half_way = 4 * k * ( 1 - k );
        const struct { float x, y; } tip{mix(1.0f, 0.105f, k), mix(-0.50f, -1.18f, k) - 0.16f * half_way};
        m_slider = {r.x, r.y, r.w, r.h};
        const float size = std::min(r.w / 2.10f, r.h / 2.05f), cx = r.x + r.w / 2, cy = r.y + r.h - 0.42f * size;
        // It rains, but not below it.
        const float dry = tip.x * size, edge = cy + ( tip.y + 0.1f ) * size;
        std::vector<Point> rain;
        for(int i = 0; i < 170; ++i) {
            const float n = float(i), x = r.x + r.w * std::fmod(n * 0.61803f, 1.0f), y = r.y + r.h * std::fmod(n * 0.75488f - m_time * ( 0.55f + 0.2f * std::fmod(n * 0.3819f, 1.0f) ) + 1000, 1.0f);
            if( std::abs(x - cx) > dry || y > cy + 0.1f * size || ( k > 0.9f && y < edge ) ) { rain.push_back({x, y, 0.015f, 0}); }
        }
        streaks(rain, 0, 0, of_gamp, 0.50f * a);

        const int corners = open_umbrella(cx, cy, size, k, a, true);
        fitted(under, 1.36f, m_tall ? 0.24f : 0.50f, [&] {
            char s[32];
            float y = m_tall ? 0.06f : 0.30f;
            float end = count(std::to_string(corners / 3), 0, y, 0.15f, of_gamp, a);
            end = write(" triangles,", end, y, 0.064f, ink, 0.86f * a);
            if( !m_tall ) { end = 0, y -= 0.20f; } else { end += 0.05f; }
            snprintf(s, sizeof(s), "%.2f", double(m_fold_ms));
            end = count(s, end, y, 0.15f, of_gamp, a);
            write(m_tall ? " ms" : " milliseconds to cut them", end, y, 0.064f, ink, 0.86f * a);
        }, 1);
        stands(duck_dry, m_tall ? r.x + 0.16f : under.x + 1.16f, m_tall ? r.y : under.y, m_tall ? 0.26f : 0.36f, 1, k > 0.5f ? "Much better. I am a duck. I like rain.|Tell me about your bug. I listen.|Folded is also a kind of finished." : "Fold it, please. I am a rubber duck: rain is fine, and I listen to bugs.|Later there will be a thousand of these. I counted.|24 curves, and not one of them needs an update.", a, k > 0.5f);
    }
    float m_fold_ms = 0.3f;

    /** Two lists, side by side or on a phone one below the other. What they say comes one after the other, with time to read. */
    void two_lists(const List (&lists)[2], const Rect& r, float a, float t) {
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 2.14f : 1.25f, wide_ = m_tall ? w : 1.32f, size = 0.068f;
        fitted(r, w, h, [&] {
            float y = h - 0.12f;
            for(int i = 0; i < 2; ++i) {
                const float x = m_tall ? 0 : float(i) * ( w - wide_ );
                if( !m_tall ) { y = h - 0.12f; }
                write(lists[i].name, x, y, 0.084f, lists[i].c, a, true);
                y -= 0.140f;
                for(int k = 0; k < 3; ++k) {
                    const float from = 0.4f + 1.1f * float(3 * i + k), in = a * smooth(from, from + 0.6f, t);
                    oval(x + 0.022f, y + 0.024f, 0.017f, 0.017f, lists[i].c, 0, in);
                    y = tell(lists[i].items[k].what, x + 0.075f, y, wide_ - 0.075f, size, ink, in, true, 1.28f);
                    y = tell(lists[i].items[k].more, x + 0.075f, y, wide_ - 0.075f, 0.88f * size, ink, 0.86f * in, false, 1.30f) - 0.045f;
                }
                y -= 0.05f;
            }
        }, 1);
    }
    /** The prism, or one of its lights: around x, y, and as large to each side */
    void glass(float x, float y, float rx, float ry, int layer, float beam, float t, float alpha) {
        const Frame& f = m_frame;
        glUseProgram(m_glass.id);
        fit(m_glass);
        glUniform4f(m_glass["axes"], rx * f.ax, rx * f.ay, ry * f.bx, ry * f.by);
        glUniform2f(m_glass["place"], f.x + x * f.ax + y * f.bx, f.y + x * f.ay + y * f.by);
        glUniform1f(m_glass["time"], t);
        glUniform1f(m_glass["alpha"], alpha);
        glUniform1f(m_glass["layer"], float(layer));
        glUniform1f(m_glass["beam"], beam);
        glBindBuffer(GL_ARRAY_BUFFER, m_square.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ++m_draws, m_drawn += 2;
        glUseProgram(m_curve.id);
    }

    /** Java and C++ go into FTLC AOT as light goes into a prism. What is called leaves it as one beam, and is the program; the other falls out of it. */
    void page_reached(const Rect& r, float a, float t) {
        struct Step { const char* number; const char* what; const char* more; Color c; };
        constexpr Step steps_[] = {{"68 MB", "of Java", "5203 files: OpenJDK, OpenJFX", of_java}, {"4.2 MB", "of C++", "267 files: gamp and its parts", of_gamp},
                                   {"24 876", "methods are reached", "now 40 MB of C++, in memory", of_openjfx}, {"24 MB", "is the program", "after 26 seconds", of_ftlc}};
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 1.95f : 1.34f, low = m_tall ? 1.12f : 0.58f;
        fitted(r, w, h, [&] {
            const float middle = ( m_tall ? 0.46f : 0.44f ) * w, wide_ = m_tall ? 0.52f : 0.74f, high = 0.70f, beam = low + 0.30f, target = w - ( m_tall ? 0.40f : 0.56f ), falls = low + 0.02f;
            // The prism is one unit high and a bit in its shader, and there is some room around it.
            const float unit = high / 1.05f;
            const float cy = low + 0.02f + 0.5f * unit, gx = 0.85f * unit * wide_ / 0.74f, gy = 0.85f * unit, at_beam = ( beam - cy ) / unit;
            haze(middle + 0.02f, low + 0.03f, 0.60f * wide_, 0.06f, ink, 0.60f * a);
            glass(middle + 0.24f * wide_ + 0.5f * ( target - middle ), beam + 0.01f, 0.5f * ( target - middle ), 0.26f, 2, 0, t, a);  // what it takes apart
            glass(middle + 0.10f, low + 0.02f, 0.46f * wide_, 0.035f, 2, 0, t, 0.8f * a);                                                // and some of that on the ground
            glass(middle, cy, gx, gy, 0, at_beam, t, a);
            std::vector<Point> java_to_cpp, cpp_to_program, yours, colors, flashes;
            constexpr int n = 1100;
            for(int i = 0; i < n; ++i) {
                const bool java = i % 8 != 0, mine = java && i % 29 == 3;  // (few are the program's own)
                const float number = float(java ? i : i / 8), own_ = std::fmod(number * 0.61803f, 1.0f), other = std::fmod(number * 0.75488f, 1.0f), third = std::fmod(number * 0.56984f, 1.0f);
                const bool called = mine || ( java ? i % 9 < 4 : i % 3 != 0 );  // (there is far more Java)
                const float life = std::fmod(t * 0.13f + own_, 1.0f), from = java ? beam + 0.02f + 0.35f * other : beam - 0.20f + 0.12f * other, inside = beam + ( java ? 0.15f * ( other - 0.4f ) : -0.06f + 0.05f * other );
                constexpr float in = 0.40f, out = 0.62f;
                const float lean = ( inside - beam ) * 0.50f, left_ = middle - 0.215f * wide_ + lean + 0.02f * ( third - 0.5f ), right = middle + 0.265f * wide_;
                float x = 0, y = 0, alpha = smooth(0, 0.05f, life), turned = 0, made = 0;
                if( life < in ) {  // All of it goes in,
                    const float k = life / in;
                    x = mix(-0.08f, left_, k), y = mix(from, inside, smooth(0.25f, 1, k));
                } else if( called ) {
                    if( life < out ) {  // and Java that is called turns into C++,
                        const float k = ( life - in ) / ( out - in );
                        x = mix(left_, right, k), y = mix(inside, beam, smooth(0.1f, 1, k)), turned = smooth(0.10f, 0.60f, k);
                    } else {  // and that into the program.
                        const float k = ( life - out ) / ( 1 - out );
                        x = mix(right, target, k), y = mix(beam, low + 0.27f, k) + 0.045f * ( other - 0.5f ), turned = 1, made = smooth(0, 0.35f, k), alpha = 1 - smooth(0.90f, 1, k);
                    }
                } else {
                    const float k = ( life - in ) / ( 1 - in );
                    x = left_ + ( 0.02f + 0.46f * third ) * wide_ * smooth(0, 0.35f, k), y = mix(inside, falls - 0.05f, smooth(0.15f, 0.60f, k) * smooth(0.15f, 0.60f, k)), alpha = 1 - smooth(0.50f, 0.68f, k);
                }
                if( !java ) { turned = 1; }
                // In the glass each has a red and a violet seam, and it flashes at both faces.
                if( life > in && life < out ) { colors.push_back({x, y + 0.009f, 0.013f * alpha, 0}); colors.push_back({x, y - 0.009f, 0.013f * alpha, 1}); }
                const float to_face = std::min(std::abs(life - in), called ? std::abs(life - out) : 1.0f);
                if( i % 3 == 0 && to_face < 0.010f ) { flashes.push_back({x, y, ( mine ? 0.060f : 0.032f ) * ( 1 - to_face / 0.010f ), 0}); }
                ( made > 0 || !java ? cpp_to_program : mine ? yours : java_to_cpp ).push_back({x, y, ( mine ? 0.034f : 0.017f ) * alpha, made > 0 || !java ? made : turned});
            }
            const float there = a * smooth(0, 0.8f, t);
            points(colors, 0, 0, 1, {1.0f, 0.30f, 0.25f}, {0.45f, 0.25f, 1.0f}, 0.45f * there);
            points(java_to_cpp, 0, 0, 1, of_java, of_gamp, there);
            points(cpp_to_program, 0, 0, 1, of_gamp, of_ftlc, there);
            points(yours, 0, 0, 1, ink, of_gamp, there);
            points(flashes, 0, 0, 1, white, white, 0.80f * there);
            glass(middle, cy, gx, gy, 1, at_beam, t, a);
            write("FTLC AOT", middle + 0.19f * wide_, low + high - 0.08f, 0.076f, of_ftlc, a, true);
            write("and your program", write("Java ", 0, beam + 0.405f, 0.060f, mix(of_java, ink, 0.25f), a, true) + 0.012f, beam + 0.405f, 0.060f, ink, a, true);
            write("C++", 0, beam - 0.27f, 0.060f, of_gamp, a, true);
            plate(w - ( m_tall ? 0.26f : 0.44f ), low + 0.43f, m_tall ? 0.40f : 0.64f, "One program", "FTLC", of_ftlc, of_ftlc, a);
            for(int i = 0; i < 4; ++i) {
                const Step& s = steps_[i];
                const float in = a * smooth(0.2f + 0.7f * float(i), 0.9f + 0.7f * float(i), t);
                const float x = m_tall ? float(i % 2) * 0.82f : float(i) * 0.74f, y = m_tall ? 0.78f - 0.48f * float(i / 2) : 0.28f;  // NOLINT
                area(x, y + 0.14f, m_tall ? 0.76f : 0.64f, 0.008f, s.c, in);
                write(s.number, x, y, 0.125f, ink, in, true);
                write(s.what, x, y - 0.10f, 0.062f, ink, 0.9f * in);
                write(s.more, x, y - 0.18f, 0.050f, ink, 0.74f * in);
            }
            stands(fox, w - ( m_tall ? 0.20f : 0.34f ), low + 0.02f, m_tall ? 0.18f : 0.21f, -1, "I followed each call from main. More than I thought, and less than half of what there is.|What nobody calls is not lonely. It is just not here.|I can smell dead code from far away.", a);
        });
    }

    /** A program that runs asks for a class. Its jar goes through a small prism, and what comes out becomes a part of the program. */
    void page_later(const Rect& r, float a, float t) {
        struct Jar { const char* name; const char* asked; Color c; };
        static constexpr Jar jars[] = {{"umbrella.jar", "Class.forName(\"Umbrella\")", of_java}, {"star.jar", "Class.forName(\"Star\")", of_openjfx}, {"moon.jar", "Class.forName(\"Moon\")", of_others}};
        struct Step { const char* number; const char* what; const char* more; Color c; };
        static constexpr Step steps_[] = {{"it asks", "", "for a class that is in a jar", of_java}, {"0.3 s", "for a small class", "compiled, loaded, and there", of_ftlc},
                                          {"8 s", "for one that needs", "4000 more methods of OpenJDK", of_others}, {"it runs", "on all the time", "its other threads do not wait", of_gamp}};
        const float w = m_tall ? 1.60f : 3.50f, h = m_tall ? 1.95f : 1.26f, low = m_tall ? 1.10f : 0.56f, s = std::min(t - 0.8f, m_picked_time);
        fitted(r, w, h, [&] {
            const float shelf = m_tall ? 0.19f : 0.30f, middle = ( m_tall ? 0.50f : 0.45f ) * w, px = w - ( m_tall ? 0.30f : 0.62f ), size = m_tall ? 0.42f : 0.74f, unit = m_tall ? 0.36f : 0.52f, cy = low + 0.30f, beam = cy - 0.02f;
            const auto jar = [&](const Jar& j, float x, float y, float k, float alpha) {
                push(x, y, k, k);
                haze(0, 0.005f, 0.13f, 0.03f, ink, 0.45f * alpha);
                box(-0.105f, 0, 0.21f, 0.145f, mix(j.c, white, 0.10f), alpha, 0.030f);
                box(-0.088f, 0.012f, 0.176f, 0.080f, mix(j.c, white, 0.85f), alpha, 0.016f);
                box(-0.088f, 0.138f, 0.176f, 0.036f, mix(j.c, ink, 0.30f), alpha, 0.014f);
                write(j.name, 0, 0.038f, 0.036f, ink, alpha, true, 0.5f);
                pop();
            };
            write("the class path", shelf, low + 0.64f, 0.058f, ink, a, true, 0.5f);
            // Those that were asked for have left the shelf.
            const int now_ = m_loaded - 1;
            const float go_ = smooth(0.0f, 0.9f, s), flows = s, docked = smooth(2.3f, 2.8f, s);
            for(int i = 0; i < 3; ++i) {
                const float y = low + 0.43f - 0.205f * float(i);
                area(shelf - 0.15f, y - 0.008f, 0.30f, 0.008f, mix(ink, white, 0.45f), a);
                if( i > now_ ) { jar(jars[i], shelf, y, 1, a); }
                else if( i == now_ && go_ < 1 ) { jar(jars[i], mix(shelf, middle - 0.24f * unit, go_), mix(y, beam - 0.05f, go_) + 0.10f * std::sin(pi * go_), 1 - 0.75f * smooth(0.55f, 1, go_), a * ( 1 - smooth(0.85f, 1, go_) )); }
            }
            haze(middle, cy - 0.52f * unit, 0.60f * unit, 0.04f, ink, 0.55f * a);
            glass(middle + 0.22f * unit + 0.5f * ( px - middle - 0.35f * size ), beam, 0.5f * ( px - middle - 0.35f * size ), 0.15f, 2, 0, t, a * smooth(0.7f, 1.2f, flows) * ( 1 - smooth(2.4f, 3.0f, flows) ));
            glass(middle, cy, 0.85f * unit, 0.85f * unit, 0, ( beam - cy ) / unit, t, a);
            // The class, as it is turned into code and goes to the program
            std::vector<Point> dots_, code;
            for(int i = 0; i < 130; ++i) {
                const float own_ = std::fmod(float(i) * 0.61803f, 1.0f), other = std::fmod(float(i) * 0.75488f, 1.0f) - 0.5f, k = ( flows - 0.75f - 0.75f * own_ ) / 1.1f;
                if( k <= 0 || k >= 1 ) { continue; }
                const float x = mix(middle - 0.26f * unit, px - 0.15f * size, k), made = smooth(0.25f, 0.50f, k), y = beam + other * mix(0.11f, 0.035f, smooth(0, 0.35f, k)) + mix(0, 0.06f * size, smooth(0.5f, 1, k));
                ( k < 0.36f ? dots_ : code ).push_back({x, y, 0.017f * smooth(0, 0.05f, k) * ( 1 - smooth(0.93f, 1, k) ), k < 0.36f ? smooth(0.08f, 0.30f, k) : made});
            }
            points(dots_, 0, 0, 1, jars[now_].c, of_gamp, a);
            points(code, 0, 0, 1, of_gamp, of_ftlc, a);
            glass(middle, cy, 0.85f * unit, 0.85f * unit, 1, ( beam - cy ) / unit, t, a * mix(0.45f, 1.0f, smooth(0.6f, 0.9f, flows) * ( 1 - smooth(2.0f, 2.6f, flows) )));
            write("FTLC JIT", middle + 0.20f * unit, cy + 0.48f * unit, m_tall ? 0.060f : 0.070f, of_ftlc, a, true);
            // The program, which has an umbrella that turns all the time, and one more layer for each jar
            haze(px + 0.03f, low + 0.03f, 0.80f * size, 0.09f, ink, 0.5f * a);
            plate(px, low + 0.13f + 0.215f * size, size, "Your program", "FTLC AOT", ink, of_ftlc, a);
            float top = low + 0.13f + 0.215f * size;
            for(int i = 0; i <= now_; ++i) {
                const float k = i < now_ ? 1 : docked;
                if( k <= 0 ) { continue; }
                top += 0.155f * size * k;
                plate(px, top + 0.12f * ( 1 - k ), size, jars[i].name, "FTLC JIT", jars[i].c, of_ftlc, a * k);
            }
            push(px, top + 0.02f + 0.02f * std::abs(std::sin(m_time * 3.2f)), 0.155f, 0.155f, 0.22f * std::sin(m_time * 3.2f));
            lit(0.90f, 0.20f, -0.05f);
            draw(m_umbrella, 0, 0.86f, 1, of_gamp, a);
            lit(1, 0);
            pop();
            for(int i = 0; i < 4; ++i) {
                const Step& q = steps_[i];
                const float in = a * smooth(0.2f + 0.7f * float(i), 0.9f + 0.7f * float(i), t), x = m_tall ? float(i % 2) * 0.82f : float(i) * 0.91f, y = m_tall ? 0.78f - 0.48f * float(i / 2) : 0.26f;  // NOLINT
                area(x, y + 0.13f, m_tall ? 0.76f : 0.77f, 0.008f, q.c, in);
                write(q.number, x, y, 0.115f, ink, in, true);
                write(i ? q.what : jars[now_].asked, x, y - 0.095f, 0.058f, ink, 0.9f * in);
                write(q.more, x, y - 0.17f, 0.050f, ink, 0.74f * in);
            }
        });
    }

    /** The owl has the list. */
    void page_by_name(const Rect& r, float a, float t) {
        struct Ask { const char* code; const char* name; bool there; const char* answer; };
        constexpr Ask asks[] = {{"Class.forName(\"app.Plugin\")", "app.Plugin", true, "It is in the program, with its constructor and start()."},
                                {"Class.forName(\"app.Secret\")", "app.Secret", false, "ClassNotFoundException, as on a JVM without that file."},
                                {"getResource(\"images/duck.png\")", "images/duck.png", true, "The file is in the program, as bytes."}};
        struct Topic { const char* what; const char* how; int is; };
        constexpr Topic topics[] = {{"Reflection, resources", "listed, and then in the program", 1}, {"Lambdas, records, generics", "as on the JVM", 2}, {"Threads and locks", "as on the JVM, but one runs at a time", 1},
                                    {"Native methods", "compiled with it, or loaded", 2}, {"Exceptions", "yes, without the lines they came from", 1}, {"New classes while it runs", "if asked for: FTLC compiles them then", 1}, {"Serialization", "no", 0}};
        const int which = int(m_knob[by_name]) % 3;
        const Ask& q = asks[which];
        const float s = std::min(t, m_picked_time), k1 = smooth(0.3f, 0.9f, s), k2 = smooth(1.3f, 1.9f, s);
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 2.05f : 1.22f, half = m_tall ? w : 1.44f;
        fitted(r, w, h, [&] {
            // What the program asks for
            box(0, h - 0.17f, half - 0.06f, 0.17f, white, a);
            area(0, h - 0.17f, 0.014f, 0.17f, of_java, a);
            write(q.code, 0.05f, h - 0.105f, 0.064f, ink, a);
            // The owl, and the list
            const float ly = h - 0.72f;
            stands(owl, 0.26f, ly - 0.02f, 0.48f, 1, "There are two hard things: naming things, forgetting caches, and being off by one.|Who? I mean: which class?|If it is on the list, it may come in.", a, s < 1.2f);
            box(0.54f, ly, half - 0.60f, 0.45f, mix(white, of_java, 0.14f), a);
            stands(duke_thinks, half - 0.20f, ly + 0.02f, 0.27f, 1, "~I had it on the tip of my classpath ...|~Was it app.Plugin, or plugin.App?|~It works if nobody asks by name.", a);
            write("the list", 0.60f, ly + 0.36f, 0.056f, ink, a, true);
            constexpr const char* names[] = {"app.Plugin <init> start", "app.Theme <init>", "images/*"};
            for(int i = 0; i < 3; ++i) {
                const bool hit = q.there && i == ( which == 2 ? 2 : 0 );
                if( hit ) { box(0.57f, ly + 0.255f - 0.105f * float(i), half - 0.66f, 0.095f, of_openjfx, a * 0.28f * k1); }
                write(names[i], 0.60f, ly + 0.280f - 0.105f * float(i), 0.056f, ink, a);
            }
            draw(m_disc, 0.035f, ly - 0.115f, 0.030f * k2, q.there ? Color{0.20f, 0.62f, 0.30f} : of_ftlc, a);
            tell(q.answer, 0.09f, ly - 0.135f, half - 0.15f, 0.058f, ink, a * k2);
            // And the other things that a JVM does while it runs
            const float tx = m_tall ? 0 : 1.52f, ty = m_tall ? 0.94f : h - 0.06f, step = m_tall ? 0.128f : 0.158f;
            for(int i = 0; i < int(std::size(topics)); ++i) {
                const float in = a * smooth(0.10f * float(i), 0.10f * float(i) + 0.5f, t), y = ty - step * float(i);
                const Topic& o = topics[i];
                draw(o.is == 0 ? m_ring : m_disc, tx + 0.025f, y + 0.02f, 0.022f, o.is == 2 ? Color{0.20f, 0.62f, 0.30f} : o.is == 1 ? of_java : of_gcc, in);
                write(o.what, tx + 0.08f, y, 0.056f, ink, in, true);
                write(o.how, tx + 0.08f, y - 0.066f, 0.050f, ink, 0.82f * in);
            }
        });
    }

    /** One small program for OpenJFX, and with only gamp. */
    void page_rewritten(const Rect& r, float a, float t) {
        struct Thought { const char* name; const char* java[3]; const char* cpp[3]; Color c; };
        static constexpr Thought all[] = {
            {"its shape", {"new Path(new MoveTo(-100, 0),", "    new QuadCurveTo(-100, -100, 0, -100), ...", "gamp.setFill(Color.web(\"#2b45d6\"));"}, {"m_gamp.moveTo(-100, 0, 0);", "m_gamp.quadTo(-67, 24, 0, -34, 0, 0); ...", "draw(m_gamp, x, y, scale, 0.17f, 0.27f, 0.84f);"}, of_gamp},
            {"its words", {"text.setFont(Font.font(\"Lato\", 32));", "text.setText(\"Pressed \" + ++count + \" times\");", ""}, {"auto glyph = m_font.glyphByCodepoint(c);", "draw(*glyph->shape(), x, 90, 32, 0, 0, 0);", ""}, of_openjfx},
            {"a press", {"scene.setOnMousePressed(e -> { ... });", "", ""}, {"void pointerPressed(PointerEvent&) { ++m_count; }", "", ""}, of_ftlc},
            {"its window", {"stage.setScene(new Scene(group, 640, 400));", "stage.show();", ""}, {"Window::create(\"Umbrella\", 640, 400, caps);", "while( gamp::mainloop_default() ) { }", ""}, of_java}};
        const float code = m_tall ? 1.60f : 1.10f, gap = 0.04f, size = m_tall ? 0.050f : 0.0455f, line_h = 1.42f * size, side_w = m_tall ? 0 : 0.64f;
        const float w = m_tall ? code : 2 * code + gap + side_w + 0.08f;
        float rows = 0;
        const auto lines = [](const Thought& q) { return *q.java[2] ? 3 : *q.java[1] ? 2 : 1; };
        for(const Thought& q : all) { rows += m_tall ? 2 * float(lines(q)) * line_h + 0.145f : float(lines(q)) * line_h + 0.125f; }
        const float show = m_tall ? 0.56f : 0, h = rows + 0.11f + show;
        fitted(r, w, h, [&] {
            float y = h - 0.08f;
            write("for OpenJFX", 0.02f, y, 0.066f, of_openjfx, a, true);
            write("with only gamp", m_tall ? code - 0.02f : code + gap + 0.02f, y, 0.066f, of_gamp, a, true, m_tall ? 1.0f : 0.0f);
            y -= 0.03f;
            int i = 0;
            for(const Thought& q : all) {
                const float one_high = float(lines(q)) * line_h, high = ( m_tall ? 2 * one_high + 0.02f : one_high ) + 0.105f, in = a * smooth(0.25f * float(i), 0.25f * float(i) + 0.5f, t);
                // A press lights the lines that answer to it.
                const float lit_ = i == 1 || i == 2 ? 1 - smooth(0.2f, 1.2f, m_pressed_for) : 0;
                for(int k = 0; k < 2; ++k) {
                    // Side by side, or on a phone one below the other
                    const float x = m_tall ? 0 : float(k) * ( code + gap ), down = m_tall ? float(k) * ( one_high + 0.02f ) : 0;
                    if( !m_tall || 0 == k ) {
                        box(x, y - high, code, high, mix(white, q.c, 0.22f * lit_), in, 0.02f);
                        area(x, y - high, 0.012f, high, q.c, in);
                        write(q.name, x + 0.035f, y - 0.050f, 0.86f * size, q.c, in, true);
                    }
                    for(int l = 0; l < lines(q); ++l) { write(( k ? q.cpp : q.java )[l], x + 0.035f, y - 0.050f - down - line_h * float(l + 1), size, m_tall ? ( k ? of_gamp : of_openjfx ) : ink, in); }
                }
                y -= high + 0.02f;
                ++i;
            }
            // What both of them show; this one is drawn by the presentation
            const float ww = m_tall ? 0.72f : side_w, wh = ww * 0.625f, wx = m_tall ? 0 : w - side_w, wy = m_tall ? 0.0f : h - 0.11f - wh - 0.05f, u = ww / 640;
            haze(wx + ww / 2, wy, 0.55f * ww, 0.05f, ink, 0.5f * a);
            area(wx, wy, ww, wh, white, a);
            area(wx, wy + wh, ww, 0.05f, ink, a);
            write("Umbrella", wx + 0.02f, wy + wh + 0.014f, 0.032f, white, a, true);
            const float scale = 1 + 0.1f * float(m_presses % 5) + 0.06f * std::exp(-6 * m_pressed_for) * std::cos(22 * m_pressed_for);
            draw(m_small, wx + 320 * u, wy + ( 220 - 50 * scale ) * u, 100 * scale * u, {0.17f, 0.27f, 0.84f}, a);
            write("Pressed " + std::to_string(m_presses) + " times", wx + ww / 2, wy + 90 * u, 32 * u, {0, 0, 0}, a, false, 0.5f);
            button(wx, wy, ww, wh, [this] { toggle(); });
            const float nx = m_tall ? ww + 0.06f : wx;
            float ny = m_tall ? wh - 0.05f : wy - 0.13f;
            write("first frame", nx + 0.40f, ny, 0.038f, ink, 0.8f * a, false, 1);
            write("memory", nx + 0.62f, ny, 0.038f, ink, 0.8f * a, false, 1);
            struct Line { const char* name; const char* first; const char* memory; Color c; };
            static constexpr Line lines_[] = {{"JVM", "1.51 s", "182 MB", of_openjfx}, {"FTLC AOT", "0.26 s", "129 MB", of_ftlc}, {"only gamp", "0.10 s", "67 MB", of_gamp}};
            for(const Line& q : lines_) {
                ny -= 0.072f;
                write(q.name, nx, ny, 0.038f, ink, a);
                write(q.first, nx + 0.40f, ny, 0.055f, q.c, a, true, 1);
                write(q.memory, nx + 0.62f, ny, 0.055f, q.c, a, true, 1);
            }
            ny -= 0.10f;
            write("lines of source", nx, ny, 0.038f, ink, a);
            write("189", write(" / ", write("37", nx + 0.29f, ny, 0.055f, of_openjfx, a, true), ny, 0.05f, ink, 0.5f * a), ny, 0.055f, of_gamp, a, true);
        });
    }

    void page_steps(const Rect& r, float a, float t) {
        struct Step { const char* name; const char* change; const char* gain; State s; };
        constexpr Step all[] = {{"Today", "GTK, FreeType and a JVM", "where one is", usual}, {"1. One jar", "no line of the application", "a window and letters by gamp, and no desktop needed", with_gamp},
                                {"2. One program", "no line either, but a list of names", "no JVM to install, half the time to start", one}, {"3. Only gamp", "one view after the other, in C++", "the smallest and the quickest", alone}};
        const int across = m_tall ? 2 : 4;
        const float w = m_tall ? 0.78f : 0.68f, gap = m_tall ? 0.04f : 0.053f, h = m_tall ? 1.18f : 1.22f;
        fitted(r, float(across) * ( w + gap ) - gap, m_tall ? 2 * h + 0.04f : h, [&] {
            for(int i = 0; i < 4; ++i) {
                const float in = a * smooth(0.25f * float(i), 0.25f * float(i) + 0.6f, t), x = float(i % across) * ( w + gap ), y = m_tall && i < 2 ? h + 0.04f : 0;  // NOLINT
                box(x, y, w, h, white, in);
                still_tower(all[i].s, {x + 0.10f, y + h - 0.60f - 1.2f * ( 1 - in ), w - 0.20f, 0.55f});
                float ty = tell(all[i].name, x + 0.05f, y + h - 0.71f, w - 0.10f, 0.076f, ink, in, true, 1.1f);
                ty = tell(all[i].change, x + 0.05f, ty, w - 0.10f, 0.049f, ink, 0.86f * in, false, 1.25f);
                tell(all[i].gain, x + 0.05f, ty - 0.012f, w - 0.10f, 0.049f, of_openjfx, in, false, 1.25f);
                if( i > 0 ) {
                    const auto& b = measured::boots[i - 1];
                    char s[64];
                    snprintf(s, sizeof(s), b.picture < 9.95f ? "%.1f s" : "%.0f s", double(b.picture));
                    const float end = write(s, x + 0.05f, y + 0.055f, 0.105f, of_ftlc, in, true);
                    snprintf(s, sizeof(s), "%.0f MB of files,", double(b.size));
                    write(s, end + 0.025f, y + 0.100f, 0.042f, ink, 0.8f * in);
                    snprintf(s, sizeof(s), "%.0f MB of memory", double(b.memory));
                    write(s, end + 0.025f, y + 0.050f, 0.042f, ink, 0.8f * in);
                } else {
                    write("not measured here", x + 0.05f, y + 0.055f, 0.049f, ink, 0.6f * in);
                }
            }
        });
    }

    /** Asks for the same thousand umbrellas, out of sight */
    void thousand(float time) {
        constexpr int wide_ = 640, high = 400, n = 1000, across = 40, down = 25;
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(m_curve.id);
        glUniform2f(m_curve["fit"], 2.0f / wide_, 2.0f / high);
        const GLint axes = m_curve["axes"], place_ = m_curve["place"];
        m_curve.color("color", of_gamp, 1);
        glBindBuffer(GL_ARRAY_BUFFER, m_umbrella.buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        for(int i = 0; i < n; ++i) {
            const float turn = -( 100 * time + float(7 * i) ) * pi / 180, c = 7.3f * std::cos(turn), d = 7.3f * std::sin(turn);
            glUniform4f(axes, c, d, -d, c);
            glUniform2f(place_, wide_ * ( ( float(i % across) + 0.5f ) / across - 0.5f ), high * ( ( float(i / across) + 0.5f ) / down - 0.5f ));  // NOLINT
            glDrawArrays(GL_TRIANGLES, 0, m_umbrella.count);
        }
    }
    /**
     * How many frames per second with them this computer would draw. That is measured before the replay begins, as the GPU has to be waited for, and the replay
     * would stutter. Of the memory it has a look all the time.
     */
    void try_here(float t) {
        const float at = t - 0.7f;
        if( at * 4 >= float(measured::quarters) ) { return; }
        GLint shown = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &shown);
        if( !m_hidden ) {
            GLuint texture = 0;
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 640, 400, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glGenFramebuffers(1, &m_hidden);
            glBindFramebuffer(GL_FRAMEBUFFER, m_hidden);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        }
        const bool first = at < 0;
        const int k = std::max(0, int(at * 4));
        if( first ? m_tried : k == m_here_at ) { return; }
        if( first ) {
            glBindFramebuffer(GL_FRAMEBUFFER, m_hidden);
            glViewport(0, 0, 640, 400);
            m_tried = true;
            std::fill(std::begin(m_here), std::end(m_here), 0.0f);
            std::fill(std::begin(m_here_memory), std::end(m_here_memory), 0.0f);
            m_here_at = -1;
            unsigned char pixel[4];
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);  // what was asked for before is done then
            const auto begin = std::chrono::steady_clock::now();
            float all = 0;
            int frames = 0;
            for(; all < 0.040f || frames < 8; frames += 4) {
                for(int i = 0; i < 4; ++i) { thousand(float(frames + i) / 60); }
                glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
                all = std::chrono::duration<float>(std::chrono::steady_clock::now() - begin).count();
            }
            m_rate = float(frames) / all;
        } else {
            m_tried = false;
            m_here[k] = m_rate;
            m_here_memory[k] = resident();
            m_here_at = k;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(shown));
        glViewport(0, 0, m_width, m_height);
        fit(m_curve);
    }
    bool m_tried = false;
    float m_turned[std::size(measured::curves) + 1] = {}, m_turned_at = 0;  // the umbrellas, in degrees, and when
    float m_rate = 0;                       // as it was measured
    GLuint m_hidden = 0;
    float m_here[measured::quarters] = {}, m_here_memory[measured::quarters] = {};
    int m_here_at = -1;

    /** A line through points, all of it at once */
    void ribbon(const std::vector<Point>& way, float thick_, Color c, float alpha) {
        if( way.size() < 2 || alpha <= 0.002f ) { return; }
        std::vector<Point> all;
        all.reserve(way.size() * 6);
        Point l{}, q{};
        for(size_t i = 0; i < way.size(); ++i) {
            const Point &from = way[i ? i - 1 : 0], &to = way[std::min(i + 1, way.size() - 1)];
            const float dx = to.x - from.x, dy = to.y - from.y, len = std::max(1e-6f, std::hypot(dx, dy)), nx = -dy / len * thick_ / 2, ny = dx / len * thick_ / 2;
            const Point l2{way[i].x + nx, way[i].y + ny, 0, 0}, q2{way[i].x - nx, way[i].y - ny, 0, 0};
            if( i ) { all.insert(all.end(), {l, q, l2, l2, q, q2}); }
            l = l2, q = q2;
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_flying);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(all.size() * sizeof(Point)), all.data(), GL_STREAM_DRAW);
        Mesh m;
        m.buffer = m_flying, m.count = GLsizei(all.size());
        draw(m, 0, 0, 1, c, alpha);
    }
    /** Frames per second and memory over time. They are drawn as they were measured: a second here was a second there. */
    void page_speed(const Rect& r, float a, float t) {
        if( speed == m_page ) { try_here(t); }
        constexpr int n = int(std::size(measured::curves)) + 1;  // and the one of this computer
        constexpr float seconds = float(measured::quarters) / 4;
        const float now_ = std::clamp(t - 0.7f, 0.0f, seconds);
        const int shown = std::min(measured::quarters, int(now_ * 4 + 0.5f));  // so many points are there
        const auto color = [&](int i) { return i == n - 1 ? ink : measured::curves[i].c; };
        const auto frames = [&](int i, int k) { return i == n - 1 ? m_here[k] : float(measured::curves[i].frames[k]); };
        const auto memory = [&](int i, int k) { return i == n - 1 ? m_here_memory[k] : float(measured::curves[i].memory[k]); };
        const int across = m_tall ? 1 : 4;
        const float w = m_tall ? 1.60f : 2.88f, row = m_tall ? 0.088f : 0.115f, legend = row * std::ceil(float(n) / float(across)) + 0.04f, gh_ = m_tall ? 0.64f : 0.84f, h = ( m_tall ? 2 * gh_ + 0.06f : gh_ ) + legend;
        fitted(r, w, h, [&] {
            const auto graph = [&](const char* title, float x, float y, float gw_, const std::function<float(int, int)>& value, bool steps, float low, float high, std::initializer_list<float> lines_) {
                const float x0 = x + 0.16f, y0 = y + 0.09f, gw = gw_ - 0.18f, gh = gh_ - 0.20f;
                const auto at_y = [&](float f) { return y0 + gh * ( steps ? std::log(std::max(f, low) / low) / std::log(high / low) : std::clamp(f / high, 0.0f, 1.0f) ); };
                const auto at_x = [&](float s) { return x0 + gw * s / seconds; };
                write(title, x0, y0 + gh + 0.035f, 0.062f, ink, a, true);
                for(const float f : lines_) {
                    area(x0, at_y(f) - 0.002f, gw, 0.004f, ink, 0.22f * a);
                    char s[16];
                    snprintf(s, sizeof(s), "%.0f", double(f));
                    write(s, x0 - 0.02f, at_y(f) - 0.014f, 0.046f, ink, 0.85f * a, false, 1);
                }
                for(int s = 0; s <= int(seconds); s += 2) { write(std::to_string(s) + ( s ? "" : " s" ), at_x(float(s)), y0 - 0.066f, 0.046f, ink, 0.85f * a, false, 0.5f); }
                if( steps ) {  // What a display shows
                    for(int i = 0; i < 40; i += 2) { area(x0 + gw * float(i) / 40, at_y(60) - 0.002f, gw / 40, 0.005f, of_openjfx, 0.8f * a); }
                }
                for(int i = 0; i < n; ++i) {
                    std::vector<Point> way;
                    for(int k = 0; k < shown; ++k) {
                        if( const float f = value(i, k); f > 0 ) { way.push_back({at_x(( float(k) + 0.5f ) / 4), at_y(f), 0, 0}); }
                    }
                    // The end goes on between two points, so that it moves evenly.
                    if( const float ahead = now_ * 4 + 0.5f - float(shown); !way.empty() && shown < measured::quarters && ahead > 0 ) {
                        if( const float f = value(i, shown); f > 0 ) { way.push_back({mix(way.back().x, at_x(( float(shown) + 0.5f ) / 4), ahead), mix(way.back().y, at_y(f), ahead), 0, 0}); }
                    }
                    ribbon(way, 0.013f, color(i), a);
                    if( !way.empty() ) { oval(way.back().x, way.back().y, 0.017f, 0.017f, color(i), 0, a); }
                }
            };
            const float gw = m_tall ? w : ( w - 0.08f ) / 2;
            stands(duck, 0.16f + ( gw - 0.18f ) * now_ / seconds, ( m_tall ? legend + gh_ + 0.06f : legend ) + 0.092f, m_tall ? 0.10f : 0.13f, 1, "I walk one second per second.|Early frames catch the worm.|I am faster than HotSpot. For about three seconds.", a, now_ > 0 && now_ < seconds);
            graph("Frames per second (a display: 60)", 0, m_tall ? legend + gh_ + 0.06f : legend, gw, frames, true, 1, 2000, {1, 10, 100, 1000});
            graph("Memory, MB", m_tall ? 0 : gw + 0.08f, legend, gw, memory, false, 0, 500, {0, 100, 200, 300, 400, 500});
            // Who it is, and how it does at this moment
            const int k = std::max(0, shown - 1);
            float fastest = 1;
            for(int i = 0; i < n; ++i) { fastest = std::max(fastest, frames(i, k)); }
            const float passed = std::clamp(m_time - m_turned_at, 0.0f, 0.1f);
            m_turned_at = m_time;
            for(int i = 0; i < n; ++i) {
                const float cw = w / float(across), x = cw * float(i % across), y = legend - 0.075f - row * float(i / across);  // NOLINT
                // Its umbrella turns as fast as it draws, relative to the fastest of them, which turns twice a second. Who has not drawn yet stands still.
                const float rate = now_ > 0 ? frames(i, k) : 0;
                m_turned[i] = std::fmod(m_turned[i] + 720 * rate / fastest * passed, 360.0f);
                const float turn = -m_turned[i] * pi / 180, us = m_tall ? 0.030f : 0.036f;
                draw_by(m_umbrella, x + 0.030f, y + ( m_tall ? 0.018f : -0.008f ), us * std::cos(turn), us * std::sin(turn), -us * std::sin(turn), us * std::cos(turn), rate > 0 ? color(i) : mix(color(i), white, 0.75f), a);
                write(i == n - 1 ? "your computer" : measured::curves[i].name, x + 0.085f, y, 0.052f, ink, a, true);
                // Each with its unit, and apart: two numbers with a comma between them look like one.
                char s[40], q[40] = "";
                const float f = frames(i, k), m = memory(i, k), ny = m_tall ? y : y - 0.050f;
                snprintf(s, sizeof(s), "%.0f fps", double(f));
                if( m > 0 ) { snprintf(q, sizeof(q), "%.0f MB", double(m)); }
                count(s, m_tall ? w - 0.36f : x + 0.085f, ny, 0.048f, color(i), a, m_tall ? 1.0f : 0.0f);
                count(q, m_tall ? w - 0.02f : x + 0.335f, ny, 0.048f, mix(color(i), ink, 0.35f), a, m_tall ? 1.0f : 0.0f);
            }
        }, 1);
    }
    void page_prices(const Rect& r, float a, float t) {
        struct Row { const char* name; const char* what; std::vector<float> v; std::vector<int> who; int digits; bool less; };
        struct Who { const char* name; Color c; };
        static constexpr Color in_page{0.55f, 0.62f, 0.93f}, plugin_in_page{0.95f, 0.58f, 0.46f};
        static constexpr Who whos[] = {{"on the JVM", of_java}, {"FTLC AOT", of_ftlc}, {"... as WebAssembly", plugin_in_page}, {"only gamp", of_gamp}, {"... as WebAssembly", in_page}};
        const auto& first = measured::first_picture;
        const auto& memory = measured::memory;
        const Row rows[] = {{"Until the first frame", "one umbrella, seconds", {first[0], first[1], first[2], first[3]}, {0, 1, 3, 4}, 2, true},
                            {"Memory", "one umbrella, MB", {memory[0], memory[1], memory[2]}, {0, 1, 3}, 0, true},
                            {"Frames per second, at most", "one umbrella turns; more is better", {std::begin(measured::one_umbrella), std::end(measured::one_umbrella)}, {0, 1, 2, 3, 4}, 0, false},
                            {"Frames per second, at most", "1000 umbrellas turn; more is better", {std::begin(measured::many_umbrellas), std::end(measured::many_umbrellas)}, {0, 1, 2, 3, 4}, 0, false}};
        const float w = m_tall ? 1.60f : 2.88f, one_h = m_tall ? 0.67f : 0.64f;
        fitted(r, w, m_tall ? 4 * one_h : 2 * one_h, [&] {
            for(int i = 0; i < 4; ++i) {
                const Row& q = rows[i];
                const float x = !m_tall && i % 2 ? 1.52f : 0, y = ( m_tall ? float(4 - i) : float(2 - i / 2) ) * one_h - 0.075f, in = smooth(0.15f * float(i), 0.15f * float(i) + 1.0f, t);  // NOLINT
                write(q.name, x, y, 0.076f, ink, a, true);
                write(q.what, x, y - 0.072f, 0.052f, ink, 0.76f * a);
                const float most = *std::max_element(q.v.begin(), q.v.end()), least = *std::min_element(q.v.begin(), q.v.end()), full_ = 0.54f;
                float by = y - 0.175f;
                for(size_t k = 0; k < q.v.size(); ++k) {
                    const Who& b = whos[q.who[k]];
                    write(b.name, x, by, 0.054f, ink, 0.9f * a);
                    area(x + 0.50f, by - 0.016f, std::max(0.004f, full_ * q.v[k] / most * in), 0.066f, b.c, a);
                    char s[32];
                    snprintf(s, sizeof(s), "%.*f", q.digits, double(q.v[k]));
                    write(s, x + 0.52f + full_ * q.v[k] / most * in, by, 0.060f, ink, a, q.v[k] == ( q.less ? least : most ));
                    by -= 0.092f;
                }
            }
            if( !m_tall ) { stands(duke_waves, 1.36f, 0.02f, 0.33f, 1, "Not slow. Warming up! Have you tried not turning it off and on again?|Give me five seconds and I am hard to catch.|Memory? I keep it, in case you need it again.", a, true); }
        });
    }

    void page_possible(const Rect& r, float a, float t) {
        const int n = int(std::size(changes));
        const float w = m_tall ? 1.60f : 2.88f, step = m_tall ? 0.345f : 0.205f, h = float(n) * step + ( m_tall ? 0 : 0.12f );
        fitted(r, w, h, [&] {
            if( !m_tall ) { write("before", 0.88f, h - 0.06f, 0.056f, ink, 0.7f * a, true); write("now", 1.92f, h - 0.06f, 0.056f, of_ftlc, a, true); }
            for(int i = 0; i < n; ++i) {
                const Change& c = changes[i];
                const float in = a * smooth(0.22f * float(i), 0.22f * float(i) + 0.6f, t), y = h - ( m_tall ? 0 : 0.12f ) - step * float(i);
                area(0, y - 0.012f, w, 0.004f, ink, 0.25f * in);
                if( m_tall ) {
                    write(c.what, 0, y - 0.095f, 0.074f, ink, in, true);
                    write(c.before, 0.05f, y - 0.185f, 0.058f, ink, 0.66f * in);
                    write(c.now, 0.05f, y - 0.270f, 0.058f, of_ftlc, in);
                } else {
                    tell(c.what, 0, y - 0.085f, 0.84f, 0.062f, ink, in, true, 1.15f);
                    tell(c.before, 0.88f, y - 0.085f, 0.92f, 0.054f, ink, 0.72f * in, false, 1.25f);
                    line(1.80f, y - 0.065f, 1.80f + 0.07f * in, y - 0.065f, 0.008f, of_ftlc, in);
                    tell(c.now, 1.92f, y - 0.085f, 0.96f, 0.054f, ink, in, false, 1.25f);
                }
            }
        }, 1);
        if( !m_tall ) {
            star_whale(1.02f, half_height() - 0.20f, 0.24f, a);
            const int mine = m_animal++;
            button(0.70f, half_height() - 0.34f, 0.60f, 0.26f, [this, mine] { poke(mine); });
            if( mine == m_poked ) { m_said = {"Others can do parts of this, such as programs without a JVM, or a server that shows OpenJFX in a browser. New is that one small stack does it all.|~I am a whale, and even I find this stack small.|From a console to a cosmos: mind the gap.", {1.0f, 0.30f}, 1 - smooth(5.4f, 6, m_poked_time)}; }
        }
    }

    void cards(const Rect& r, const Card* all, int n, int across, float a, float t) {
        const float gap = 0.05f, w = ( r.w - gap * float(across - 1) ) / float(across), rows = std::ceil(float(n) / float(across)), h = ( r.h - gap * ( rows - 1 ) ) / rows;
        // As large as the longest text allows
        const auto high = [&](float size) {
            float most = 0;
            for(int i = 0; i < n; ++i) {
                most = std::max(most, 0.08f + 1.15f * 1.15f * size * float(wrapped(all[i].title, ( w - 0.12f ) / ( 1.15f * size ), true).size()) + 1.3f * size * float(wrapped(all[i].text, ( w - 0.12f ) / size, false).size()));
            }
            return most;
        };
        float size = m_tall ? 0.070f : 0.066f;
        while( size > 0.040f && high(size) > h ) { size -= 0.002f; }
        for(int i = 0; i < n; ++i) {
            const float in = a * smooth(0.10f * float(i), 0.10f * float(i) + 0.5f, t), x = r.x + float(i % across) * ( w + gap ), y = r.y + r.h - float(i / across + 1) * ( h + gap ) + gap;  // NOLINT
            box(x, y, w, h, white, in);
            area(x + 0.02f, y + h - 0.012f, w - 0.04f, 0.012f, all[i].c, in);
            const float ty = tell(all[i].title, x + 0.06f, y + h - 0.05f - 0.95f * size, w - 0.12f, 1.15f * size, ink, in, true, 1.15f);
            tell(all[i].text, x + 0.06f, ty - 0.05f * size, w - 0.12f, size, ink, 0.88f * in, false, 1.3f);
        }
    }

    void page_licenses(const Rect& r, float a, float t) {
        const float side_ = m_tall ? 0 : 0.34f;
        cards({r.x, r.y, r.w - side_, r.h}, license_cards, int(std::size(license_cards)), m_tall ? 1 : 4, a, t);
        if( !m_tall ) { stands(penguin, r.x + r.w - 0.13f, r.y, 0.46f, -1, "One does not simply ship a kernel. Not without its source.|Read the license. It is shorter than most menus.|Free as in fish.", a, true); }
    }

    void page_device(const Rect& r, float a, float t) {
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 2.0f : 1.20f, half = m_tall ? w : 1.20f;
        fitted(r, w, h, [&] {
            // How large it is: of a Raspberry Pi 3
            float y = h - 0.07f;
            write("The files of a Raspberry Pi 3's system", 0, y, 0.066f, ink, a, true);
            struct Size { const char* name; float mb; };
            constexpr Size sizes[] = {{"a small Debian", 314}, {"only what the application needs", 53}, {"without what is never used", 15.6f}};
            for(const Size& s : sizes) {
                y -= 0.155f;
                const float k = s.mb / 314 * smooth(0, 1.2f, t), full_ = half - 0.26f;
                write(s.name, 0, y + 0.012f, 0.054f, ink, 0.9f * a);
                area(0, y - 0.045f, full_ * k, 0.038f, s.mb < 20 ? of_ftlc : of_gcc, a);
                char n[32];
                snprintf(n, sizeof(n), "%.0f MB", double(s.mb));
                write(n, full_ * k + 0.025f, y - 0.050f, 0.060f, ink, a, s.mb < 20);
            }
            tell("And 13 MB for the kernel and the firmware. That one was tested in parts, and has not yet begun on a real one.", 0, y - 0.155f, half, 0.050f, ink, 0.76f * a, false, 1.3f);
            // How long it takes: a replay
            const float x = m_tall ? 0 : 1.36f, full_ = ( m_tall ? w : w - x ) - 0.28f, last = 8.6f, now_ = std::max(0.0f, t - 0.8f);
            y = m_tall ? 1.00f : h - 0.07f;
            write("From Linux's start to the first frame", x, y, 0.066f, ink, a, true);
            write("x86-64 in a virtual machine on a Core i7-5600U, in real time", x, y - 0.075f, 0.046f, ink, 0.74f * a);
            y -= m_tall ? 0.20f : 0.24f;
            for(const auto& b : measured::boots) {
                const float k = std::min(now_, b.picture);
                write(b.name, x, y, 0.058f, ink, a, true);
                const float by = y - 0.075f;
                area(x, by, full_ * std::min(k, b.graphics) / last, 0.045f, of_system, a);
                if( k > b.graphics ) { area(x + full_ * b.graphics / last, by, full_ * ( k - b.graphics ) / last, 0.045f, &b == &measured::boots[0] ? of_java : &b == &measured::boots[1] ? of_ftlc : of_gamp, a); }
                const float end = x + full_ * k / last;
                if( now_ < b.picture ) {
                    push(end + 0.05f, by, 0.13f, 0.13f); animal(snail, m_time * 2, true); pop();
                } else {
                    char n[32];
                    snprintf(n, sizeof(n), "%.1f s", double(b.picture));
                    write(n, end + 0.025f, by, 0.066f, ink, a, true);
                }
                y -= m_tall ? 0.20f : 0.235f;
            }
            area(x, y + 0.045f, 0.05f, 0.03f, of_system, a);
            write("the kernel", x + 0.065f, y + 0.043f, 0.046f, ink, 0.8f * a);
            write("then the application", x + 0.34f, y + 0.043f, 0.046f, ink, 0.8f * a);
            stands(snail, w - 0.16f, 0.0f, 0.34f, -1, "It works on my machine? Then we ship the machine.|16 MB. I have carried heavier shells.|No login. I know who I am.", a);
        });
    }

    void page_homes(const Rect& r, float a, float t) {
        struct Home { const char* name; const char* number; const char* lines[3]; Color c; };
        constexpr Home all[] = {{"The JVM", "11 MB", {"the jar, for x86-64", "and arm64", "needs OpenJDK 25"}, of_java},
                                {"Linux, x86-64", "24 MB", {"one program", "and its libraries", "needs no JVM"}, of_ftlc},
                                {"Linux, arm64", "26 MB", {"the same, compiled", "on an x86-64 computer", "needs no JVM"}, of_ftlc},
                                {"The web", "6 MB", {"as much as is sent", "WebAssembly, for", "Chrome or Edge, 137 on"}, of_gamp}};
        const int across = m_tall ? 2 : 4;
        const float w = m_tall ? 0.77f : 0.66f, gap = m_tall ? 0.06f : 0.08f, ch = 0.66f, all_w = float(across) * ( w + gap ) - gap, h = m_tall ? 1.86f : 1.18f;
        fitted(r, all_w, h, [&] {
            const float sx = all_w / 2, sy = h - 0.13f;
            std::vector<Point> flow;
            for(int i = 0; i < 4; ++i) {
                const float x = float(i % across) * ( w + gap ), y = m_tall && i < 2 ? ch + 0.10f : 0, in = smooth(0.2f + 0.2f * float(i), 1.0f + 0.2f * float(i), t), top = y + ch;  // NOLINT
                // From the source to each; on a phone the lower ones get theirs by the middle
                const float mx = m_tall && i > 1 ? sx + ( i == 2 ? -0.015f : 0.015f ) : x + w / 2;
                const auto at = [&](float k) { return Point{mix(sx, mx, k * k * ( 3 - 2 * k )), mix(sy, m_tall && i > 1 ? ch : top, k), 0, 0}; };
                for(int k = 0; k < 24; ++k) {
                    const Point p = at(float(k) / 24 * in), q = at(float(k + 1) / 24 * in);
                    line(p.x, p.y, q.x, q.y, 0.005f, all[i].c, a);
                }
                for(int k = 0; k < 7; ++k) {
                    const float where = std::fmod(m_time * 0.25f + float(k) / 7, 1.0f);
                    if( where < in ) { const Point p = at(where); flow.push_back({p.x, p.y, 0.022f, 0}); }
                }
                box(x, y, w, ch, white, a * in);
                area(x + 0.02f, top - 0.012f, w - 0.04f, 0.012f, all[i].c, a * in);
                write(all[i].name, x + 0.05f, top - 0.115f, 0.074f, ink, a * in, true);
                write(all[i].number, x + 0.05f, top - 0.275f, 0.130f, ink, a * in, true);
                for(int k = 0; k < 3; ++k) { write(all[i].lines[k], x + 0.05f, top - 0.385f - 0.083f * float(k), 0.053f, ink, 0.84f * a * in); }
            }
            points(flow, 0, 0, 1, ink, ink, a);
            box(sx - 0.30f, sy, 0.60f, 0.125f, ink, a);
            write("Application.java", sx, sy + 0.040f, 0.070f, white, a, true, 0.5f);
            stands(duck, sx + ( m_tall ? 0.42f : 0.48f ), sy - 0.03f, 0.22f, 1, "The first one needs a JVM beside it, which is not in its number. The last is what a visitor loads.|One egg, four nests.|I am at home in all of them. Ask the post office.", a);
        });
    }

    void page_support(const Rect& r, float a, float t) {
        static constexpr const char* topics[] = {"gamp, and its parts Typecast2 and jaulib", "an application of yours that is to use them", "verifying and validating use case, program and hardware"};
        static constexpr Color shades[] = {{0.624f, 0.643f, 0.788f}, {0.004f, 0.004f, 0.30f}, {0.02f, 0.02f, 0.05f}};
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 1.95f : 1.15f, mark = m_tall ? 0.56f : 0.72f, x = m_tall ? 0 : 1.10f;
        fitted(r, w, h, [&] {
            const float lx = m_tall ? w / 2 : 0.50f, ly = m_tall ? h - 0.34f : h / 2 + 0.02f;
            for(int i = 0; i < 3; ++i) { draw(m_jausoft[i], lx, ly, mark, shades[i], a); }
            button(lx - mark / 2, ly - mark / 2, mark, mark, [] { SDL_OpenURL(web_jausoft); });
            float y = m_tall ? h - 0.86f : h - 0.16f;
            write("Jausoft", x, y, 0.150f, of_gamp, a, true);
            write("Sven Göthel, Göthel Software", x, y - 0.110f, 0.066f, ink, 0.86f * a);
            y -= 0.30f;
            write("Ask there about", x, y, 0.066f, ink, a, true);
            for(int i = 0; i < 3; ++i) {
                const float in = a * smooth(0.4f + 0.7f * float(i), 1.0f + 0.7f * float(i), t);
                y -= 0.105f;
                oval(x + 0.022f, y + 0.022f, 0.017f, 0.017f, of_gamp, 0, in);
                write(topics[i], x + 0.075f, y, 0.064f, ink, in);
            }
            y -= 0.19f;
            link("jausoft.com", web_jausoft, x, y, 0.084f, of_gamp, a);
            link("gamp at Jausoft", web_gamp, x + 0.72f, y, 0.084f, of_gamp, a);
        });
    }
    void page_now(const Rect& r, float a) {
        struct Who { const char* name; const char* does; Color c; };
        constexpr Who all[] = {{"gamp", "opens the window anywhere, and draws curves", of_gamp}, {"gcc, clang, FTLC", "the first two for what you ship, the third while you work", of_ftlc},
                               {"OpenJFX on gamp", "needs no GTK and no desktop, and works on a JVM as before", of_openjfx}, {"FTLC AOT for OpenJDK", "needs no JVM, where a quick start or the web counts", of_ftlc}};
        const float w = m_tall ? 1.60f : 2.88f, h = m_tall ? 2.05f : 1.30f, size = m_tall ? 0.62f : 0.80f;
        fitted(r, w, h, [&] {
            const float rise = ( 1 - a ) * 1.9f, ty = h - size - 0.02f;
            const float each = m_tall ? 0.53f : 0.66f;
            constexpr State three[] = {usual, one, alone};
            constexpr const char* big[] = {"Seven layers", "One program", "Only gamp"};
            constexpr const char* small[] = {"by gcc and javac", "by one compiler", "and your application"};
            for(int i = 0; i < 3; ++i) {
                const float cx = ( float(i) + 0.5f ) * each, by = ty + 0.02f;
                still_tower(three[i], {cx - 0.46f * each, by - rise, 0.92f * each, size - 0.02f});
                write(big[i], cx, ty - 0.10f, m_tall ? 0.066f : 0.070f, ink, a, true, 0.5f);
                write(small[i], cx, ty - 0.18f, 0.050f, ink, 0.84f * a, false, 0.5f);
            }
            const float x = m_tall ? 0 : 3 * each + 0.06f;
            float y = m_tall ? ty - 0.33f : h - 0.08f;
            for(const Who& q : all) {
                write(q.name, x, y, 0.074f, q.c, a, true);
                y = tell(q.does, x, y - 0.078f, w - x, 0.054f, ink, 0.88f * a, false, 1.25f) - ( m_tall ? 0.030f : 0.050f );
            }
            const float end = write("Try it in a browser: ", 0, 0.02f, 0.058f, ink, 0.86f * a);
            link("xranby.github.io/gamp", web_pages, end, 0.02f, 0.058f, of_gamp, a);
            if( !m_tall ) { link("gamp, by Jausoft", web_gamp, x, 0.02f, 0.058f, of_gamp, a); }
        });
    }

    /** Names among the stars, and all animals look up. */
    void page_credits(float a, float t) {
        night(a);
        const float top = half_height(), low = -half_height() + ( m_tall ? 0.62f : 0.56f ), size = m_tall ? 0.090f : 0.084f;
        // It swims through, and comes again from where it came.
        star_whale(( half_width() + 0.6f ) * ( 2 * std::fmod(0.25f + t * 0.03f, 1.0f) - 1 ), top - 0.34f, m_tall ? 0.42f : 0.50f, a);
        between(-half_width(), low, 2 * half_width(), top - low - 0.62f, [&] {
            const float all_high = float(std::size(all_thanks)) * 3.9f * size, y0 = low - 0.10f + 0.10f * std::max(0.0f, t - 0.5f);
            const float lap = all_high + ( top - low );
            float y = low - 0.05f + std::fmod(y0 - low + 0.10f + ( t > 90 ? 0 : 0.35f ), lap);
            for(const Thanks& q : all_thanks) {
                if( y > low - 0.4f && y < top ) {
                    write(q.name, 0, y, size, yellow, a, true, 0.5f);
                    write(q.license, 0, y - 0.95f * size, 0.60f * size, lilac, a, false, 0.5f);
                    tell(q.people, 0, y - 1.85f * size, m_tall ? 1.55f : 2.6f, 0.72f * size, white, a, false, 1.25f, 0.5f);
                }
                y -= 3.9f * size;
            }
        });
        // A hill with everybody
        const Color ground{0.05f, 0.07f, 0.22f};
        oval(0, -half_height() - 0.62f, 1.25f * half_width(), 0.95f, ground);
        // The moon is behind the one that is as dark as the night.
m_fur = 0;
        oval(-( m_tall ? 0.83f : 0.875f ) * std::min(0.92f * half_width(), 1.5f), -half_height() + ( m_tall ? 0.36f : 0.40f ), m_tall ? 0.24f : 0.34f, m_tall ? 0.24f : 0.34f, {0.95f, 0.92f, 0.80f}, 0, a);
        for(int i = 0; i < 7; ++i) { const float v = float(i) * 2.4f, q = ( m_tall ? 0.24f : 0.34f ) * 0.78f * std::sqrt(float(i + 1) / 8); haze(-( m_tall ? 0.83f : 0.875f ) * std::min(0.92f * half_width(), 1.5f) + q * std::cos(v), -half_height() + ( m_tall ? 0.36f : 0.40f ) + q * std::sin(v), 0.05f + 0.02f * float(i % 3), 0.045f + 0.02f * float(i % 3), grey, 0.5f * a); }
        m_fur = 0.05f;
        constexpr Animal who[] = {duke_waves, fox, duck, owl, hare, tortoise, penguin, elephant};
        constexpr const char* says[] = {"Thank you, and good night!|It was nice to be compiled for you.", "And what is behind the stars?|~Is that one a pixel?", "Keep dry!|May your umbrella always open.", "Who? Oh. You know your name.|Whoever wrote a line of this: thank you.", "I was here first.|Slept a little in between.", "So was I, in 1987.|Careful, as always.", "All of this is free software. Take it along.|Mind the license. And the ice.", "I will remember you.|I remember everything. Even the first beta."};
        const int n = m_tall ? 6 : 8;
        for(int i = 0; i < n; ++i) {
            const float k = ( float(i) + 0.5f ) / float(n) * 2 - 1, x = k * std::min(0.92f * half_width(), 1.5f);
            const float y = -half_height() - 0.62f + 0.95f * std::sqrt(std::max(0.0f, 1 - x * x / ( 1.5625f * half_width() * half_width() ))) - 0.02f;
            stands(who[i], x, y, ( who[i] == elephant || who[i] == duke_waves ? 0.36f : who[i] == snail || who[i] == tortoise ? 0.22f : 0.29f ) * ( m_tall ? 0.85f : 1.0f ), i < n / 2 ? 1 : -1, says[i], a, who[i] != hare);
        }
    }

    /** Which page it is, and how deep. What can be pressed is clearer when the mouse moves. */
    void foot(float dark) {
        if( opening == m_page ) {
            const Layout o = layout();
            write("any key goes on", o.left + o.width, -half_height() + 0.06f, m_tall ? 0.056f : 0.044f, mix(ink, white, dark), 0.5f, false, 1);
            return;
        }
        const Layout l = layout();
        const Color c = mix(ink, white, dark);
        const float y = -half_height() + ( m_tall ? 0.085f : 0.07f ), step = m_tall ? 0.050f : 0.048f, from = -step * float(pages - 1) / 2;
        for(int i = 0; i < pages; ++i) {
            const float x = from + step * float(i);
            draw(i == m_page ? m_disc : m_ring, x, y, i == m_page ? 0.014f : 0.010f, c, i == m_page ? 1.0f : 0.5f);
            button(x - step / 2, y - 0.03f, step, 0.06f, [this, i] { go(i); });
        }
        const float shown = intro == m_page || m_tall ? 1 : 0.35f + 0.65f * ( 1 - smooth(2.0f, 3.0f, m_still) ), edge = l.width / 2;
        if( m_page > 0 ) { arrow(-edge, y, -1, c, shown); }
        if( m_page < pages - 1 ) { arrow(edge, y, 1, c, shown); }
        if( intro != m_page && !m_tall ) {
            float x = -edge + 0.10f;
            for(int i = 0; i < levels; ++i) {
                const float end = write(level_names[i], x, y - 0.014f, 0.042f, c, m_level == i ? 1.0f : 0.45f, m_level == i);
                button(x - 0.015f, y - 0.04f, end - x + 0.03f, 0.08f, [this, i] { tune(i); });
                x = end + 0.035f;
            }
            if( expert == m_level ) { meter_button(x, y - 0.014f, 0.042f, c, 0); }
        } else if( intro != m_page ) {
            // On a phone one button for both
            const float end = write(level_names[m_level], -edge, half_height() - 0.085f, 0.050f, c, 0.7f, true);
            button(-edge - 0.03f, half_height() - 0.13f, end + edge + 0.06f, 0.12f, [this] { tune(( m_level + 1 ) % levels); });
            if( expert == m_level ) { meter_button(edge, half_height() - 0.085f, 0.050f, c, 1); }
        }
        if( m_auto ) { write("A ends the show", edge - 0.10f, y - 0.014f, 0.042f, c, 0.6f, false, 1); }
    }
    /** Opens the window with the two graphs, as G does */
    void meter_button(float x, float y, float size, Color c, float align) {
        const float w = text("graph", m_meter).width * size, from = x - align * w;
        write("graph", from, y, size, m_meter ? of_ftlc : c, m_meter ? 1.0f : 0.45f, m_meter);
        button(from - 0.02f, y - 0.03f, w + 0.04f, 0.09f, [this] { m_meter = !m_meter; });
    }
    /** The memory of this program in MB, as the system counts it, or in a browser what WebAssembly has */
    static float resident() {
#if defined(__EMSCRIPTEN__)
        return float(EM_ASM_DOUBLE({ return (Module.memory ? Module.memory().buffer : HEAP8.buffer).byteLength / 1048576; }));
#else
        long size = 0, pages_ = 0;
        std::ifstream("/proc/self/statm") >> size >> pages_;
        return float(pages_) * 4 / 1024;
#endif
    }
    /** Notes each frame, also when nobody looks: then there is a past to be seen. */
    void watch(float took) {
        m_since += took;
        ++m_frames_since;
        m_longest = std::max(m_longest, took);
        if( m_since < 0.1f ) { return; }
        if( m_seen % 5 == 0 ) { m_memory_now = resident(); }
        m_past[m_seen % moments] = {float(m_frames_since) / m_since, m_longest * 1000, m_memory_now};
        ++m_seen;
        m_since = 0, m_frames_since = 0, m_longest = 0;
    }
    /** Frames per second and memory of this program in the last twelve seconds, above all else on the page */
    void meter() {
        const float w = m_tall ? 1.10f : 0.98f, h = 0.46f, x = half_width() - w - 0.04f, y = half_height() - h - ( m_tall ? 0.15f : 0.04f ), gw = w / 2 - 0.10f, gh = 0.20f;
        // It is where it was dragged to, and always on the page.
        m_meter_by = {std::clamp(m_meter_by.x, -half_width() + 0.04f - x, 0.0f), std::clamp(m_meter_by.y, -half_height() + 0.04f - y, half_height() - h - 0.04f - y)};
        meter_at(x + m_meter_by.x, y + m_meter_by.y, w, h, gw, gh);
    }
    void meter_at(float x, float y, float w, float h, float gw, float gh) {
        m_meter_is = {x, y, w, h};
        box(x - 0.006f, y - 0.006f, w + 0.012f, h + 0.012f, ink, 1, 0.045f);
        box(x, y, w, h, white, 1, 0.040f);
        const int there = std::min(m_seen, moments);
        float most_fps = 60, most_mb = 50, slow = 0;
        for(int i = 0; i < there; ++i) { const Moment& q = m_past[i]; most_fps = std::max(most_fps, q.fps); most_mb = std::max(most_mb, q.mb); slow = std::max(slow, q.longest); }
        const auto graph = [&](float gx, const char* unit, Color c, float top, float Moment::* value) {
            const float gy = y + 0.085f;
            area(gx, gy, gw, 0.004f, ink, 0.35f);
            area(gx, gy + gh, gw, 0.003f, ink, 0.15f);
            std::vector<Point> way;
            for(int i = 0; i < there; ++i) { way.push_back({gx + gw * float(moments - there + i) / float(moments - 1), gy + gh * std::min(1.0f, m_past[( m_seen - there + i ) % moments].*value / top), 0, 0}); }
            ribbon(way, 0.011f, c, 1);
            if( !way.empty() ) { oval(way.back().x, way.back().y, 0.013f, 0.013f, c); }
            char s[32];
            snprintf(s, sizeof(s), "%.0f", there ? double(m_past[( m_seen - 1 ) % moments].*value) : 0);
            const float end = count(s, gx, y + h - 0.085f, 0.078f, c, 1);
            write(unit, end + 0.015f, y + h - 0.083f, 0.046f, ink, 0.86f);
            snprintf(s, sizeof(s), "%.0f", double(top));
            count(s, gx + gw, gy + gh + 0.012f, 0.032f, ink, 0.6f, 1, false);
        };
        graph(x + 0.055f, "fps", of_gamp, 1.1f * most_fps, &Moment::fps);
        graph(x + w / 2 + 0.045f, "MB", of_ftlc, 1.25f * most_mb, &Moment::mb);
        char s[64];
        snprintf(s, sizeof(s), "%.0f", double(slow));
        float end = write("the last 12 s, longest frame ", x + 0.055f, y + 0.030f, 0.036f, ink, 0.75f);
        end = count(s, end, y + 0.030f, 0.036f, ink, 0.9f);
        write(" ms", end, y + 0.030f, 0.036f, ink, 0.75f);
        write("G", x + w - 0.055f, y + 0.030f, 0.036f, ink, 0.5f, true, 1);
        button(x, y, w, h, [] {});
    }
    struct By { float x = 0, y = 0; } m_meter_by, m_meter_from;
    Rect m_meter_is{0, 0, 0, 0};
    bool m_meter_held = false;
    static constexpr int moments = 120;     // of a tenth of a second
    struct Moment { float fps = 0, longest = 0, mb = 0; };
    Moment m_past[moments];
    int m_seen = 0, m_frames_since = 0;
    float m_since = 0, m_longest = 0, m_memory_now = 0;
    bool m_meter = false;

    void arrow(float x, float y, int way, Color c, float alpha) {
        const float w = float(way) * 0.026f;
        line(x - w, y + 0.026f, x, y, 0.009f, c, alpha);
        line(x - w, y - 0.026f, x, y, 0.009f, c, alpha);
        button(x - 0.08f, y - 0.07f, 0.16f, 0.14f, [this, way] { turn(way); });
    }

    void write_picture(const std::string& path) const {
        std::vector<unsigned char> pixels_(size_t(m_width) * size_t(m_height) * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_BYTE, pixels_.data());
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << m_width << ' ' << m_height << "\n255\n";
        for(int y = m_height - 1; y >= 0; --y) {
            for(int x = 0; x < m_width; ++x) {
                out.write(reinterpret_cast<const char*>(&pixels_[( size_t(y) * size_t(m_width) + size_t(x) ) * 4]), 3);  // NOLINT
            }
        }
        printf("%s\n", path.c_str());
    }
};
typedef std::shared_ptr<Deck> DeckRef;

class Keys : public KeyListener {
    DeckRef m_to;
  public:
    Keys(DeckRef to) : m_to(std::move(to)) {}
    void keyPressed(KeyEvent& e, const KeyboardTracker&) override {
        if( const WindowSRef win = e.source().lock() ) {
            m_to->key(win, e.keySym(), e.when());
        }
    }
};

class Pointer : public PointerListener {
    DeckRef m_to;
    static float y(const PointerEvent& e) {
        const WindowSRef w = e.source().lock();
        return float(w && w->isPointerBLOriented() ? w->surfaceSize().y - 1 - e.position().y : e.position().y);
    }
  public:
    Pointer(DeckRef to) : m_to(std::move(to)) {}
    void pointerPressed(PointerEvent& e) override { m_to->press(float(e.position().x), y(e)); }
    void pointerReleased(PointerEvent& e) override { m_to->hover(float(e.position().x), y(e)); m_to->release(); }
    void pointerMoved(PointerEvent& e) override { m_to->hover(float(e.position().x), y(e)); }
    void pointerDragged(PointerEvent& e) override { m_to->hover(float(e.position().x), y(e)); }
    void pointerWheelMoved(PointerEvent& e) override {
        if( e.rotation().y != 0 ) {
            m_to->change(e.rotation().y);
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
        if( a == "-toggle" || a == "-auto" || a == "-poke" || a == "-graph" ) {
            ( a == "-graph" ? options.graph : a == "-auto" ? options.automatic : a == "-poke" ? options.poke : options.toggle ) = true;
            continue;
        }
        if( a == "-width" ) { width = atoi(v), sized = true; }
        else if( a == "-height" ) { height = atoi(v), sized = true; }
        else if( a == "-fps" ) { gamp::set_gpu_forced_fps(atoi(v)); }
        else if( a == "-shot" ) { options.shot = v; }
        else if( a == "-time" ) { options.time = float(atof(v)); }
        else if( a == "-knob" ) { options.knob = float(atof(v)); }
        else if( a == "-level" ) { options.level = std::clamp(atoi(v) - 1, 0, levels - 1); }
        else if( a == "-page" ) { options.page = std::clamp(atoi(v) - 1, 0, pages - 1); }
        else {
            printf("%s [-width W] [-height H] [-fps N] [-page N] [-level N] [-auto] [-graph] [-shot FILE [-time S] [-knob V] [-toggle] [-poke]]\n", argv[0]);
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
    const DeckRef deck = std::make_shared<Deck>(options);
    if( !deck->prepare() ) {
        return 1;
    }
    WindowSRef win;
    GLContextSRef context;
    for(const int samples : {4, 0}) {
        GLCapabilities caps;
        caps.setMultiSamplesCount(samples);
        win = Window::create("From many layers to one program", width, height, caps);
        context = win ? GLContext::create(win, GLProfile(GLProfile::GLES2), RenderContextFlags::none) : nullptr;
        if( context ) {
            break;
        }
    }
    if( !context ) {
        fprintf(stderr, "no window with OpenGL ES 2: %s\n", SDL_GetError());
        return 1;
    }
    win->addKeyListener(std::make_shared<Keys>(deck));
    win->addPointerListener(std::make_shared<Pointer>(deck));
    win->addRenderListener(deck);
    win = nullptr;
    context = nullptr;
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop(gamp::mainloop_void, 0, 1);
#else
    while( gamp::mainloop_default() ) { }
#endif
    return 0;
}
