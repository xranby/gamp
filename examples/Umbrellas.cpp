/*
 * Author: Xerxes Rånby
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */

// Umbrellas that turn, as many as the first argument says: to count frames per second. The same for OpenJFX is resources/demos/source/Umbrellas.java.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include <gamp/Gamp.hpp>
#include <gamp/graph/OutlineShape.hpp>
#include <gamp/render/gl/GLCapabilities.hpp>
#include <gamp/render/gl/GLContext.hpp>
#include <gamp/wt/Window.hpp>

#include <GLES2/gl2.h>

using namespace gamp::wt;
using namespace gamp::render;
using namespace gamp::render::gl;
using gamp::graph::OutlineShape;

namespace {

// What OpenJFX has in itself: how a curve is filled.

const char* const vertex_shader = R"(
attribute vec4 point;   // x, y, and where that is on its curve
uniform vec4 place;     // x, y, and how it is turned and scaled; of 640 x 400
varying vec2 curve;
void main() {
    curve = point.zw;
    gl_Position = vec4((mat2(place.z, place.w, -place.w, place.z) * point.xy + place.xy) / vec2(320.0, 200.0) - 1.0, 0.0, 1.0);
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

// The application

class Umbrellas : public RenderListener {
    OutlineShape m_gamp;
    GLuint m_program = 0;
    GLint m_place = 0;
    GLsizei m_corners = 0;
    const int m_umbrellas;

  public:
    Umbrellas(int n) : RenderListener(RenderListener::Private()), m_umbrellas(n) {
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
        std::vector<float> points;
        for(const auto& t : m_gamp.getTriangles()) {
            for(const auto& v : t->vertices()) { points.insert(points.end(), {v.coord().x, v.coord().y, v.texCoord().x, v.texCoord().y}); }
        }
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(points.size() * sizeof(float)), points.data(), GL_STATIC_DRAW);
        m_corners = GLsizei(points.size() / 4);
        m_place = glGetUniformLocation(m_program, "place");
        glUniform3f(glGetUniformLocation(m_program, "color"), 0.17f, 0.27f, 0.84f);
        GLint ok = 0;
        glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        return ok;
    }
    void display(const WindowSRef&, const jau::fraction_timespec& when) override {
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        const int across = int(std::ceil(std::sqrt(1.6f * float(m_umbrellas)))), down = (m_umbrellas + across - 1) / across;
        const float scale = std::min(640.0f / float(across), 400.0f / float(down)) / 220, time = float(std::fmod(when.to_double(), 3.6));
        for(int i = 0; i < m_umbrellas; ++i) {
            const float angle = -(100 * time + float(7 * i)) * 3.14159265f / 180;
            glUniform4f(m_place, 640 * (float(i % across) + 0.5f) / float(across), 400 - 400 * (float(i / across) + 0.5f) / float(down), scale * std::cos(angle), scale * std::sin(angle));  // NOLINT
            glDrawArrays(GL_TRIANGLES, 0, m_corners);
        }
    }
    void reshape(const WindowSRef&, const jau::math::Recti& r, const jau::fraction_timespec&) override { glViewport(r.x(), r.y(), r.width(), r.height()); }
    void dispose(const WindowSRef&, const jau::fraction_timespec&) override {}
};

}  // namespace

int main(int argc, char* argv[]) // NOLINT(bugprone-exception-escape)
{
    if( !gamp::init_gfx_subsystem(argv[0]) ) { return 1; }
    GLCapabilities caps;
    caps.setMultiSamplesCount(4);
    const WindowSRef win = Window::create("Umbrellas", 640, 400, caps);
    if( !win || !GLContext::create(win, GLProfile(GLProfile::GLES2), RenderContextFlags::none) ) { return 1; }
    win->addRenderListener(std::make_shared<Umbrellas>(argc > 1 ? std::max(1, atoi(argv[1])) : 1));
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop(gamp::mainloop_void, 0, 1);
#else
    while( gamp::mainloop_default() ) { }
#endif
    return 0;
}
