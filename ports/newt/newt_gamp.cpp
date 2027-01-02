/*
 * Author: Xerxes Rånby
 * Copyright © 2027 Xerxes Rånby
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */
// NEWT's windows by gamp: the native side of jogamp.newt.driver.gamp.Gamp

#include <jni.h>

#include <dlfcn.h>

#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>

#include <SDL2/SDL.h>

#include <gamp/Gamp.hpp>
#include <gamp/render/gl/GLCapabilities.hpp>

using namespace gamp::wt;
using namespace gamp::wt::event;

namespace {

// As in Gamp.java. Keys and the pointer have the numbers that NEWT and gamp have in common.
enum : jint { RESIZED = 1, MOVED, CLOSE, FOCUS, REPAINT, VISIBLE, MAXIMIZED };
// com.jogamp.newt.Window's bits
enum : jint {
    S_VISIBLE = 1, S_AUTOPOSITION = 1 << 1, S_CHILDWIN = 1 << 2, S_UNDECORATED = 1 << 4, S_ALWAYSONTOP = 1 << 5, S_RESIZABLE = 1 << 8, S_MAX_VERT = 1 << 9, S_MAX_HORZ = 1 << 10,
    S_FULLSCREEN = 1 << 11
};
// and jogamp.newt.WindowImpl's, of what is to change
enum : jint {
    C_VISIBILITY = jint(1u << 31), C_PARENTING = 1 << 29, C_DECORATION = 1 << 28, C_ALWAYSONTOP = 1 << 27, C_RESIZABLE = 1 << 24, C_MAX_VERT = 1 << 23, C_MAX_HORZ = 1 << 22, C_FULLSCREEN = 1 << 21
};

struct Event { jint v[10]; };
std::deque<Event> events;
std::map<Uint32, WindowSRef> windows;

// SDL_SysWMinfo, as far as it is asked here: its header brings X11's along, whose names are in the way of gamp's
struct SysWMinfo {
    SDL_version version;
    int subsystem;  // 2 X11, 6 Wayland
    void* display;
    unsigned long window;
    char rest[256];
};
bool native_window(SDL_Window* w, SysWMinfo& info) {
    static const auto get = reinterpret_cast<SDL_bool (*)(SDL_Window*, void*)>(dlsym(dlopen("libSDL2-2.0.so.0", RTLD_LAZY), "SDL_GetWindowWMInfo"));
    info = {};
    SDL_VERSION(&info.version);
    return w && get && get(w, &info);
}

SDL_Window* sdl(jint id) {
    const auto i = windows.find(Uint32(id));
    return i == windows.end() || !i->second->isValid() ? nullptr : reinterpret_cast<SDL_Window*>(i->second->windowHandle());
}
void add(jint kind, Uint32 id, jint a = 0, jint b = 0, jint c = 0, jint d = 0, jint e = 0, jint f = 0) { events.push_back({{kind, jint(id), a, b, c, d, e, f, 0, 0}}); }

jint newt_modifiers(InputModifier m) {
    jint r = 0;
    if (is_set(m, InputModifier::lshift) || is_set(m, InputModifier::rshift)) r |= 1;
    if (is_set(m, InputModifier::lctrl) || is_set(m, InputModifier::rctrl)) r |= 1 << 1;
    if (is_set(m, InputModifier::lmeta) || is_set(m, InputModifier::rmeta)) r |= 1 << 2;
    if (is_set(m, InputModifier::lalt)) r |= 1 << 3;
    if (is_set(m, InputModifier::ralt)) r |= 1 << 4;
    for (int b = 0; b < 9; ++b) if (uint32_t(m) & uint32_t(InputModifier::button1) << b) r |= 1 << (5 + b);
    if (is_set(m, InputModifier::repeat)) r |= 1 << 29;
    return r;
}
jint held_buttons() {  // those that are down, as NEWT has them
    const Uint32 b = SDL_GetMouseState(nullptr, nullptr);
    jint r = 0;
    for (int k = 0; k < 5; ++k) if (b & SDL_BUTTON(k + 1)) r |= 1 << (5 + k);
    return r;
}

class Pointer : public PointerListener {
    Uint32 m_id;
    void tell(const PointerEvent& e, float rx = 0, float ry = 0) {
        const WindowSRef w = e.source().lock();
        if (!w) return;
        const int y = w->isPointerBLOriented() ? w->surfaceSize().y - 1 - e.position().y : e.position().y;  // NEWT counts from the top
        jint x_, y_;
        memcpy(&x_, &rx, 4), memcpy(&y_, &ry, 4);
        add(jint(e.type()), m_id, newt_modifiers(e.modifier()) | (e.type() == EVENT_POINTER_DRAGGED ? held_buttons() : 0), e.position().x, y, jint(e.button()), x_, y_);
    }
    void pointerEntered(PointerEvent& e) override { tell(e); }
    void pointerExited(PointerEvent& e) override { tell(e); }
    void pointerPressed(PointerEvent& e) override { tell(e); }
    void pointerReleased(PointerEvent& e) override { tell(e); }
    void pointerMoved(PointerEvent& e) override { tell(e); }
    void pointerDragged(PointerEvent& e) override { tell(e); }
    void pointerWheelMoved(PointerEvent& e) override { tell(e, e.rotation().x, e.rotation().y); }
  public:
    explicit Pointer(Uint32 id) : m_id(id) {}
};
class Keys : public KeyListener {
    Uint32 m_id;
    void keyPressed(KeyEvent& e, const KeyboardTracker&) override { add(EVENT_KEY_PRESSED, m_id, newt_modifiers(e.modifier()), jint(e.keySym()), jint(e.keyChar())); }
    void keyReleased(KeyEvent& e, const KeyboardTracker&) override { add(EVENT_KEY_RELEASED, m_id, newt_modifiers(e.modifier()), jint(e.keySym()), jint(e.keyChar())); }
  public:
    explicit Keys(Uint32 id) : m_id(id) {}
};

// Windows tell NEWT, and it is NEWT that closes them
int filter(void*, SDL_Event* e) {
    if (e->type == SDL_QUIT) return 0;
    if (e->type != SDL_WINDOWEVENT) return 1;
    const Uint32 id = e->window.windowID;
    switch (e->window.event) {
        case SDL_WINDOWEVENT_CLOSE: add(CLOSE, id); return 0;
        case SDL_WINDOWEVENT_SIZE_CHANGED: add(RESIZED, id, e->window.data1, e->window.data2); break;
        case SDL_WINDOWEVENT_MOVED: add(MOVED, id, e->window.data1, e->window.data2); break;
        case SDL_WINDOWEVENT_FOCUS_GAINED: add(FOCUS, id, 1); break;
        case SDL_WINDOWEVENT_FOCUS_LOST: add(FOCUS, id, 0); break;
        case SDL_WINDOWEVENT_SHOWN: add(VISIBLE, id, 1); break;
        case SDL_WINDOWEVENT_HIDDEN: add(VISIBLE, id, 0); break;
        case SDL_WINDOWEVENT_MAXIMIZED: add(MAXIMIZED, id, 1); break;
        case SDL_WINDOWEVENT_RESTORED: add(MAXIMIZED, id, 0); break;
        case SDL_WINDOWEVENT_EXPOSED: add(REPAINT, id); break;
        default: break;
    }
    return 1;
}
// Into another window, or out of it: SDL has no windows inside of others, but X11 does
void reparent(SDL_Window* w, jlong parent, jint x, jint y) {
    static void* const x11 = dlopen("libX11.so.6", RTLD_LAZY);
    static const auto put = reinterpret_cast<int (*)(void*, unsigned long, unsigned long, int, int)>(dlsym(x11, "XReparentWindow"));
    static const auto root = reinterpret_cast<unsigned long (*)(void*)>(dlsym(x11, "XDefaultRootWindow"));
    static const auto sync = reinterpret_cast<int (*)(void*, int)>(dlsym(x11, "XSync"));
    SysWMinfo info;
    if (!put || !root || !sync || !native_window(w, info) || info.subsystem != 2) return;
    put(info.display, info.window, parent ? static_cast<unsigned long>(parent) : root(info.display), x, y);
    sync(info.display, 0);
}
void apply(SDL_Window* w, jint x, jint y, jint width, jint height, jint flags, jlong parent) {
    if (flags & C_PARENTING) {
        const bool shown = SDL_GetWindowFlags(w) & SDL_WINDOW_SHOWN;
        if (shown) SDL_HideWindow(w);
        SDL_SetWindowBordered(w, parent || flags & S_UNDECORATED ? SDL_FALSE : SDL_TRUE);
        reparent(w, parent, x, y);
        if (shown || flags & S_VISIBLE) SDL_ShowWindow(w);
    }
    if (flags & C_DECORATION) SDL_SetWindowBordered(w, flags & S_UNDECORATED ? SDL_FALSE : SDL_TRUE);
    if (flags & C_ALWAYSONTOP) SDL_SetWindowAlwaysOnTop(w, flags & S_ALWAYSONTOP ? SDL_TRUE : SDL_FALSE);
    if (flags & C_RESIZABLE) SDL_SetWindowResizable(w, flags & S_RESIZABLE ? SDL_TRUE : SDL_FALSE);
    if (flags & C_FULLSCREEN) SDL_SetWindowFullscreen(w, flags & S_FULLSCREEN ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (flags & (C_MAX_VERT | C_MAX_HORZ)) { if (flags & (S_MAX_VERT | S_MAX_HORZ)) SDL_MaximizeWindow(w); else SDL_RestoreWindow(w); }
    if (!(flags & (S_FULLSCREEN | S_MAX_VERT | S_MAX_HORZ))) {
        int ow, oh, ox, oy;
        SDL_GetWindowSize(w, &ow, &oh);
        if (width > 0 && height > 0 && (ow != width || oh != height)) SDL_SetWindowSize(w, width, height);
        SDL_GetWindowPosition(w, &ox, &oy);
        if (!(flags & S_AUTOPOSITION) && (ox != x || oy != y)) SDL_SetWindowPosition(w, x, y);
    }
    if (flags & C_VISIBILITY) { if (flags & S_VISIBLE) SDL_ShowWindow(w), SDL_RaiseWindow(w); else SDL_HideWindow(w); }
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_jogamp_newt_driver_gamp_Gamp_start(JNIEnv* env, jclass, jstring jdisplay, jlongArray into) {
    if (static bool named = false; jdisplay && !named) {  // SDL has one display, and hears of it here
        named = true;
        const char* name = env->GetStringUTFChars(jdisplay, nullptr);
        if (name && *name) setenv("DISPLAY", name, 1);
        env->ReleaseStringUTFChars(jdisplay, name);
    }
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    static bool had = false;
    if (!had && !gamp::init_gfx_subsystem("java")) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), SDL_GetError());
        return 0;
    }
    had = true;
    SDL_SetEventFilter(filter, nullptr);
    // The display's handle is only told of a window
    SDL_Window* const w = SDL_CreateWindow("", 0, 0, 1, 1, SDL_WINDOW_HIDDEN);
    SysWMinfo info;
    jint kind = 0;
    jlong handle = 0;
    if (native_window(w, info)) kind = info.subsystem == 2 ? 1 : info.subsystem == 6 ? 2 : 0, handle = kind ? jlong(reinterpret_cast<intptr_t>(info.display)) : 0;
    if (w) SDL_DestroyWindow(w);
    env->SetLongArrayRegion(into, 0, 1, &handle);
    return kind;
}

JNIEXPORT jintArray JNICALL Java_jogamp_newt_driver_gamp_Gamp_monitors(JNIEnv* env, jclass) {
    const int n = SDL_GetNumVideoDisplays();
    const jintArray r = env->NewIntArray(n * 7);
    for (int i = 0; i < n; ++i) {
        SDL_Rect b{};
        SDL_DisplayMode m{};
        float dpi = 96, dpi_x = 96, dpi_y = 96;
        SDL_GetDisplayBounds(i, &b), SDL_GetCurrentDisplayMode(i, &m);
        if (SDL_GetDisplayDPI(i, &dpi, &dpi_x, &dpi_y) != 0 || dpi_x <= 0 || dpi_y <= 0) dpi_x = dpi_y = 96;
        const jint v[] = {b.x, b.y, b.w, b.h, (m.refresh_rate > 0 ? m.refresh_rate : 60) * 100, jint(float(b.w) / dpi_x * 25.4f), jint(float(b.h) / dpi_y * 25.4f)};
        env->SetIntArrayRegion(r, i * 7, 7, v);
    }
    return r;
}

JNIEXPORT jint JNICALL Java_jogamp_newt_driver_gamp_Gamp_create(JNIEnv* env, jclass, jstring jtitle, jint x, jint y, jint width, jint height, jint flags, jint visual, jboolean placed, jlong parent) {
    // JOGL's surface needs the visual of its own choice
    SDL_SetHint("SDL_VIDEO_X11_WINDOW_VISUALID", visual > 0 ? std::to_string(visual).c_str() : "");
    gamp::render::gl::GLCapabilities caps;
    const char* title = jtitle ? env->GetStringUTFChars(jtitle, nullptr) : nullptr;
    const WindowSRef w = Window::create(title ? title : "", width, height, caps);
    if (title) env->ReleaseStringUTFChars(jtitle, title);
    if (!w) return 0;
    SDL_Window* const s = reinterpret_cast<SDL_Window*>(w->windowHandle());
    const Uint32 id = SDL_GetWindowID(s);
    windows[id] = w;
    w->addPointerListener(std::make_shared<Pointer>(id));
    w->addKeyListener(std::make_shared<Keys>(id));
    if (!(flags & S_VISIBLE)) SDL_HideWindow(s);
    apply(s, x, y, width, height, (flags & ~S_AUTOPOSITION) | (placed ? 0 : S_AUTOPOSITION) | (flags & S_UNDECORATED ? C_DECORATION : 0) | (flags & S_ALWAYSONTOP ? C_ALWAYSONTOP : 0)
                                      | (flags & S_RESIZABLE ? 0 : C_RESIZABLE) | (flags & S_FULLSCREEN ? C_FULLSCREEN : 0) | (flags & (S_MAX_VERT | S_MAX_HORZ) ? C_MAX_VERT : 0) | (parent ? C_PARENTING : 0), parent);
    return jint(id);
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_destroy(JNIEnv*, jclass, jint id) {
    const auto i = windows.find(Uint32(id));
    if (i == windows.end()) return;
    const WindowSRef w = i->second;
    windows.erase(i);
    w->dispose(gamp::getElapsedMonotonicTime());
}

JNIEXPORT jlong JNICALL Java_jogamp_newt_driver_gamp_Gamp_handle(JNIEnv*, jclass, jint id) {
    SysWMinfo info;
    return native_window(sdl(id), info) && info.subsystem == 2 ? jlong(info.window) : 0;
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_bounds(JNIEnv* env, jclass, jint id, jintArray into) {
    jint b[8] = {};
    if (SDL_Window* const w = sdl(id)) {
        SDL_GetWindowPosition(w, &b[0], &b[1]), SDL_GetWindowSize(w, &b[2], &b[3]);
        int top = 0, left = 0, bottom = 0, right = 0;
        if (!(SDL_GetWindowFlags(w) & SDL_WINDOW_BORDERLESS) && SDL_GetWindowBordersSize(w, &top, &left, &bottom, &right) == 0) b[4] = left, b[5] = right, b[6] = top, b[7] = bottom;
    }
    env->SetIntArrayRegion(into, 0, 8, b);
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_reconfigure(JNIEnv*, jclass, jint id, jint x, jint y, jint width, jint height, jint flags, jlong parent) {
    if (SDL_Window* const w = sdl(id)) apply(w, x, y, width, height, flags, parent);
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_title(JNIEnv* env, jclass, jint id, jstring jtitle) {
    SDL_Window* const w = sdl(id);
    if (!w || !jtitle) return;
    const char* title = env->GetStringUTFChars(jtitle, nullptr);
    SDL_SetWindowTitle(w, title);
    env->ReleaseStringUTFChars(jtitle, title);
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_focus(JNIEnv*, jclass, jint id) {
    if (SDL_Window* const w = sdl(id)) SDL_RaiseWindow(w), SDL_SetWindowInputFocus(w);
}

JNIEXPORT jboolean JNICALL Java_jogamp_newt_driver_gamp_Gamp_pointer(JNIEnv*, jclass, jint, jboolean visible) {
    gamp::set_pointer_visible(visible);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_jogamp_newt_driver_gamp_Gamp_confine(JNIEnv*, jclass, jint id, jboolean confined) {
    SDL_Window* const w = sdl(id);
    if (!w) return JNI_FALSE;
    SDL_SetWindowGrab(w, confined ? SDL_TRUE : SDL_FALSE);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL Java_jogamp_newt_driver_gamp_Gamp_warp(JNIEnv*, jclass, jint id, jint x, jint y) {
    if (SDL_Window* const w = sdl(id)) SDL_WarpMouseInWindow(w, x, y);
}

JNIEXPORT jint JNICALL Java_jogamp_newt_driver_gamp_Gamp_poll(JNIEnv* env, jclass, jintArray into) {
    gamp::handle_events();
    const jint fields = 10, room = env->GetArrayLength(into) / fields;
    jint n = 0;
    for (; n < room && !events.empty(); ++n, events.pop_front()) env->SetIntArrayRegion(into, n * fields, fields, events.front().v);
    return n;
}

}  // extern "C"
