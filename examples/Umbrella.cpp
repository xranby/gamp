/*
 * Author: Xerxes Rånby
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */

// An umbrella that counts how often it was pressed, with only gamp. The same for OpenJFX is resources/demos/source/Umbrella.java.

#include <unistd.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gamp/Gamp.hpp>
#include <gamp/graph/OutlineShape.hpp>
#include <gamp/render/gl/GLCapabilities.hpp>
#include <gamp/render/gl/GLContext.hpp>
#include <gamp/wt/Window.hpp>
#include <jau/font/typecast2/font.hpp>

#include <GLES2/gl2.h>

using namespace gamp::wt;
using namespace gamp::wt::event;
using namespace gamp::render;
using namespace gamp::render::gl;
using gamp::graph::OutlineShape;

namespace {

// What OpenJFX has in itself: how a curve is filled, and how a letter becomes curves.

const char* const vertex_shader = R"(
attribute vec4 point;   // x, y, and where that is on its curve
uniform vec4 place;     // x, y, scale; of 640 x 400
varying vec2 curve;
void main() {
    curve = point.zw;
    gl_Position = vec4((point.xy * place.z + place.xy) / vec2(320.0, 200.0) - 1.0, 0.0, 1.0);
}
)";
const char* const fragment_shader = R"(#extension GL_OES_standard_derivatives : enable
precision highp float;
uniform vec3 color;
varying vec2 curve;
void main() {
    vec2 r = vec2(abs(curve.x), abs(curve.y) - 0.1);
    float side = (r.y - r.x * (1.0 - r.x)) * sign(curve.y);
#ifdef GL_OES_standard_derivatives
    float inside = clamp(0.5 - side / max(length(vec2(dFdx(side), dFdy(side))), 1e-6), 0.0, 1.0);
#else
    float inside = side < 0.0 ? 1.0 : 0.0;
#endif
    gl_FragColor = vec4(color, curve == vec2(0.0) ? 1.0 : inside);
}
)";

struct Letters : public jau::font::typecast2::OutlineShapeBuilder<OutlineShape> {
    Letters() {
        buildEmptyShape = [](float, const jau::math::geom::AABBox3f&) { return std::make_shared<OutlineShape>(); };
        buildShape = [](float em, const jau::font::typecast2::ot::Glyph& g) {
            auto shape = std::make_shared<OutlineShape>();
            shape->setIsQuadraticNurbs();
            struct Corner { float x, y; bool on; };
            std::vector<Corner> c;
            for(uint32_t i = g.pointCount(); i-- > 0; ) {  // TrueType turns the other way than gamp
                const auto& p = g.point(i);
                const Corner now{float(p.x()) / em, float(p.y()) / em, p.onCurve()};
                if( !c.empty() && !c.back().on && !now.on ) { c.push_back({(c.back().x + now.x) / 2, (c.back().y + now.y) / 2, true}); }
                c.push_back(now);
                if( i > 0 && !g.point(i - 1).endOfContour() ) { continue; }
                if( !c.front().on && !c.back().on ) { c.push_back({(c.back().x + c[0].x) / 2, (c.back().y + c[0].y) / 2, true}); }
                std::rotate(c.begin(), std::find_if(c.begin(), c.end(), [](const Corner& q) { return q.on; }), c.end());
                c.push_back(c.front());
                shape->moveTo(c[0].x, c[0].y, 0);
                for(size_t k = 1; k < c.size(); ++k) {
                    if( c[k].on ) { shape->lineTo(c[k].x, c[k].y, 0); continue; }
                    shape->quadTo(c[k].x, c[k].y, 0, c[k + 1].x, c[k + 1].y, 0);
                    ++k;
                }
                shape->closePath();
                c.clear();
            }
            return shape;
        };
    }
};

// The application

class Umbrella : public RenderListener, public PointerListener {
    Letters m_letters;
    jau::font::typecast2::Font<OutlineShape> m_font;
    OutlineShape m_gamp;
    GLuint m_program = 0;
    int m_count = 0;

    void draw(OutlineShape& shape, float x, float y, float scale, float r, float g, float b) {
        std::vector<float> points;
        for(const auto& t : shape.getTriangles()) {
            for(const auto& v : t->vertices()) { points.insert(points.end(), {v.coord().x, v.coord().y, v.texCoord().x, v.texCoord().y}); }
        }
        glUniform4f(glGetUniformLocation(m_program, "place"), x, y, scale, 0);
        glUniform3f(glGetUniformLocation(m_program, "color"), r, g, b);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(points.size() * sizeof(float)), points.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(points.size() / 4));
    }

  public:
    Umbrella(const std::string& font) : RenderListener(RenderListener::Private()), m_font(m_letters, font) {
        m_gamp.setIsQuadraticNurbs();
        m_gamp.moveTo(-100, 0, 0);
        for(const auto& q : {std::array<float, 4>{-67, 24, -34, 0}, {0, 24, 34, 0}, {67, 24, 100, 0}, {100, 100, 0, 100}, {-100, 100, -100, 0}}) {
            m_gamp.quadTo(q[0], q[1], 0, q[2], q[3], 0);
        }
        m_gamp.closePath();
    }
    bool init(const WindowSRef&, const jau::fraction_timespec&) override {
        m_program = glCreateProgram();
        for(const auto& [kind, source] : {std::pair{GL_VERTEX_SHADER, vertex_shader}, std::pair{GL_FRAGMENT_SHADER, fragment_shader}}) {
            const GLuint s = glCreateShader(GLenum(kind));
            glShaderSource(s, 1, &source, nullptr);
            glCompileShader(s);
            glAttachShader(m_program, s);
        }
        glBindAttribLocation(m_program, 0, "point");
        glLinkProgram(m_program);
        glUseProgram(m_program);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        GLuint buffer = 0;
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(0);
        GLint ok = 0;
        glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        return ok && m_font.isValid();
    }
    void display(const WindowSRef&, const jau::fraction_timespec&) override {
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        const float scale = 1 + 0.1f * float(m_count % 5);
        draw(m_gamp, 320, 220 - 50 * scale, scale, 0.17f, 0.27f, 0.84f);

        const std::string text = "Pressed " + std::to_string(m_count) + " times";
        float width = 0;
        for(const char c : text) { width += 32 * m_font.glyphByCodepoint(uint32_t(c))->advanceWidth(); }
        float x = 320 - width / 2;
        for(const char c : text) {
            const auto glyph = m_font.glyphByCodepoint(uint32_t(c));
            if( glyph->shape() ) { draw(*glyph->shape(), x, 90, 32, 0, 0, 0); }  // a space has none
            x += 32 * glyph->advanceWidth();
        }
    }
    void pointerPressed(PointerEvent&) override { ++m_count; }
    void reshape(const WindowSRef&, const jau::math::Recti& r, const jau::fraction_timespec&) override { glViewport(r.x(), r.y(), r.width(), r.height()); }
    void dispose(const WindowSRef&, const jau::fraction_timespec&) override {}
};

}  // namespace

int main(int, char* argv[]) // NOLINT(bugprone-exception-escape)
{
    if( !gamp::init_gfx_subsystem(argv[0]) ) { return 1; }
    std::string font = "/usr/share/fonts/truetype/lato/Lato-Regular.ttf";
    if( ::access(font.c_str(), R_OK) != 0 ) { font = gamp::resolve_asset("fonts/freefont/FreeSansBold.ttf"); }
    const auto umbrella = std::make_shared<Umbrella>(font);
    GLCapabilities caps;
    caps.setMultiSamplesCount(4);
    const WindowSRef win = Window::create("Umbrella", 640, 400, caps);
    if( !win || !GLContext::create(win, GLProfile(GLProfile::GLES2), RenderContextFlags::none) ) { return 1; }
    win->addPointerListener(umbrella);
    win->addRenderListener(umbrella);
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop(gamp::mainloop_void, 0, 1);
#else
    while( gamp::mainloop_default() ) { }
#endif
    return 0;
}
