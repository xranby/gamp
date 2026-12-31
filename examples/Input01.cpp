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

// Prints what arrives of the keyboard, the mouse and touch. The color follows the pointer.
// P shows and hides the mouse pointer, Escape ends it.

#include <cstdio>
#include <memory>

#include <gamp/Gamp.hpp>
#include <gamp/render/gl/GLCapabilities.hpp>
#include <gamp/render/gl/GLContext.hpp>
#include <gamp/wt/Window.hpp>

#include <GLES2/gl2.h>

using namespace gamp::wt;
using namespace gamp::wt::event;
using namespace gamp::render;
using namespace gamp::render::gl;

static float red = 0.2f, green = 0.2f;

class Keys : public KeyListener {
    void keyPressed(KeyEvent& e, const KeyboardTracker&) override {
        printf("key pressed  0x%x\n", (unsigned)*e.keySym());
        fflush(stdout);
        const WindowSRef win = e.source().lock();
        if( VKeyCode::VK_ESCAPE == e.keySym() && win ) {
            win->dispose(e.when());
        } else if( VKeyCode::VK_P == e.keySym() ) {
            gamp::set_pointer_visible(!gamp::is_pointer_visible());
            printf("pointer %s\n", gamp::is_pointer_visible() ? "visible" : "hidden");
        }
    }
    void keyReleased(KeyEvent& e, const KeyboardTracker&) override {
        printf("key released 0x%x\n", (unsigned)*e.keySym());
        fflush(stdout);
    }
};

class Pointer : public PointerListener {
    static void print(const char* what, const PointerEvent& e) {
        const WindowSRef win = e.source().lock();
        if( !win ) {
            return;
        }
        const jau::math::Vec2i size = win->surfaceSize();
        red = float(e.position().x) / float(size.x);
        green = float(e.position().y) / float(size.y);
        printf("%s %d/%d button %d clicks %d wheel %.1f\n", what, e.position().x, e.position().y, (int)*e.button(),
               (int)e.clickCount(), (double)e.rotation().y);
        fflush(stdout);
    }
    void pointerPressed(PointerEvent& e) override { print("pressed ", e); }
    void pointerReleased(PointerEvent& e) override { print("released", e); }
    void pointerMoved(PointerEvent& e) override { print("moved   ", e); }
    void pointerDragged(PointerEvent& e) override { print("dragged ", e); }
    void pointerWheelMoved(PointerEvent& e) override { print("wheel   ", e); }
};

class Render : public RenderListener {
  public:
    Render() : RenderListener(RenderListener::Private()) {}
    bool init(const WindowSRef&, const jau::fraction_timespec&) override { return true; }
    void dispose(const WindowSRef&, const jau::fraction_timespec&) override {}
    void display(const WindowSRef&, const jau::fraction_timespec&) override {
        ::glClearColor(red, green, 0.4f, 1.0f);
        ::glClear(GL_COLOR_BUFFER_BIT);
    }
    void reshape(const WindowSRef&, const jau::math::Recti&, const jau::fraction_timespec&) override {}
};

int main(int argc, char* argv[]) {
    int width = 1024, height = 600;
    if( argc > 2 ) {
        width = atoi(argv[1]);
        height = atoi(argv[2]);
    }
    if( !gamp::init_gfx_subsystem(argv[0]) ) {
        return 1;
    }
    WindowSRef win = Window::create("gamp Input01", width, height, GLCapabilities());
    GLContextSRef ctx = win ? GLContext::create(win, GLProfile(GLProfile::GLES2), RenderContextFlags::none) : nullptr;
    if( !ctx ) {
        return 1;
    }
    win->addKeyListener(std::make_shared<Keys>());
    win->addPointerListener(std::make_shared<Pointer>());
    win->addRenderListener(std::make_shared<Render>());
    printf("ready\n");
    fflush(stdout);
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop(gamp::mainloop_void, 0, 1);
#else
    while( gamp::mainloop_default() ) { }
#endif
    return 0;
}
