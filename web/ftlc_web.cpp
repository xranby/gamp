/*
 * SPDX-License-Identifier: MIT
 *
 * A page of a browser as gamp's platform, for ftlc: the part of SDL2 that gamp uses, OpenGL ES by WebGL, and the loop of
 * <emscripten.h>. The other half is ftlc_web.js. examples/CMakeLists.txt compiles this with a program and all of gamp.
 */
#include <algorithm>
#include <cstring>
#include <string>

#include <SDL2/SDL.h>
#include <GLES2/gl2.h>
#include <GLES3/gl3.h>

#include <emscripten.h>

#define FROM_PAGE(name) __attribute__((import_module("page"), import_name(#name)))
#define TO_PAGE(name) __attribute__((export_name(#name), used))

//
// OpenGL ES: each function is one of the page, with the same name and arguments
//

#define GL(name) extern "C" __attribute__((import_module("gl"), import_name(#name))) decltype(name) name;
GL(glActiveTexture) GL(glAttachShader) GL(glBindAttribLocation) GL(glBindBuffer) GL(glBindBufferBase) GL(glBindFramebuffer) GL(glBindRenderbuffer)
GL(glBindTexture) GL(glBlendEquation) GL(glBlendFunc) GL(glBlendFuncSeparate) GL(glBufferData) GL(glBufferSubData) GL(glCheckFramebufferStatus)
GL(glClear) GL(glClearColor) GL(glClearDepthf) GL(glColorMask) GL(glCompileShader) GL(glCreateProgram) GL(glCreateShader) GL(glCullFace)
GL(glDeleteBuffers) GL(glDeleteFramebuffers) GL(glDeleteProgram) GL(glDeleteRenderbuffers) GL(glDeleteShader) GL(glDeleteTextures) GL(glDepthFunc)
GL(glDepthMask) GL(glDetachShader) GL(glDisable) GL(glDisableVertexAttribArray) GL(glDrawArrays) GL(glDrawElements) GL(glEnable)
GL(glEnableVertexAttribArray) GL(glFinish) GL(glFlush) GL(glFramebufferRenderbuffer) GL(glFramebufferTexture2D) GL(glFrontFace) GL(glGenBuffers)
GL(glGenFramebuffers) GL(glGenRenderbuffers) GL(glGenTextures) GL(glGenerateMipmap) GL(glGetAttribLocation) GL(glGetBooleanv) GL(glGetError)
GL(glBlendEquationSeparate) GL(glUniform2i) GL(glUniform3i) GL(glUniform4i) GL(glGetFloatv) GL(glGetVertexAttribPointerv) GL(glIsEnabled)
GL(glGetIntegerv) GL(glGetProgramInfoLog) GL(glGetProgramiv) GL(glGetShaderInfoLog) GL(glGetShaderiv) GL(glGetUniformBlockIndex)
GL(glGetUniformLocation) GL(glGetVertexAttribiv) GL(glIsProgram) GL(glLineWidth) GL(glLinkProgram) GL(glPixelStorei) GL(glReadPixels)
GL(glRenderbufferStorage) GL(glScissor) GL(glShaderSource) GL(glTexImage2D) GL(glTexParameteri) GL(glTexSubImage2D) GL(glUniform1f)
GL(glUniform1fv) GL(glUniform1i) GL(glUniform1iv) GL(glUniform2f) GL(glUniform2fv) GL(glUniform2iv) GL(glUniform3f) GL(glUniform3fv)
GL(glUniform3iv) GL(glUniform4f) GL(glUniform4fv) GL(glUniform4iv) GL(glUniformBlockBinding) GL(glUniformMatrix2fv) GL(glUniformMatrix3fv)
GL(glUniformMatrix4fv) GL(glUseProgram) GL(glValidateProgram) GL(glVertexAttribPointer) GL(glViewport)
#undef GL

namespace {
FROM_PAGE(gl_string) void page_gl_string(unsigned name, char* to, int room);
FROM_PAGE(gl_context) int page_gl_context(int width, int height, int alpha, int samples);
FROM_PAGE(canvas_size) int page_canvas_size(int height);
FROM_PAGE(set_size) void page_set_size(int width, int height);
FROM_PAGE(run) double page_run(const char* code);
FROM_PAGE(loop) void page_loop(int on, int infinite);
FROM_PAGE(event) int page_event(double* to);
FROM_PAGE(ticks) double page_ticks();
FROM_PAGE(cursor) void page_cursor(int kind);
FROM_PAGE(whole_display) void page_whole_display(int on);
FROM_PAGE(open_page) void page_open(const char* address);
FROM_PAGE(audio_open) int page_audio_open(int rate, int frames);
FROM_PAGE(audio_close) void page_audio_close();
FROM_PAGE(audio_pause) void page_audio_pause(int on);
FROM_PAGE(memory) int page_memory();

em_callback_func each_picture = nullptr;
}

extern "C" {

const GLubyte* glGetString(GLenum name) {
    static std::string known[5];
    std::string& s = known[name == GL_VENDOR ? 0 : name == GL_RENDERER ? 1 : name == GL_VERSION ? 2 : name == GL_EXTENSIONS ? 3 : 4];
    if( s.empty() ) {
        char text[4096] = "";
        page_gl_string(name, text, int(sizeof(text)));
        s = text;
    }
    return reinterpret_cast<const GLubyte*>(s.c_str());
}

// There is no compiled form of a shader for WebGL.
void glShaderBinary(GLsizei, const GLuint*, GLenum, const void*, GLsizei) {}

// What pages by Emscripten call as well, see HTMLLauncher01.html and gamp_sdl2.cpp
TO_PAGE(set_window_size) void set_window_size(int, int, float, float) noexcept;
TO_PAGE(set_forced_fps) void set_forced_fps(int) noexcept;
TO_PAGE(get_forced_fps) int get_forced_fps() noexcept;

double ftlc_web_js(const char* code) { return page_run(code); }
void emscripten_run_script(const char* script) { page_run(script); }
int emscripten_run_script_int(const char* script) { return int(page_run(( std::string("return ") + script ).c_str())); }
void emscripten_set_main_loop(em_callback_func f, int, int infinite) {
    each_picture = f;
    page_loop(1, infinite);
}
void emscripten_cancel_main_loop() {
    each_picture = nullptr;
    page_loop(0, 0);
}
TO_PAGE(picture) void ftlc_web_picture() {
    if( each_picture ) {
        each_picture();
    }
}

//
// SDL2: one window, which is the canvas
//

struct SDL_Window { int width = 0, height = 0; Uint32 flags = 0; };

namespace {
SDL_Window window;
bool there = false;
int attributes[64] = {}, mouse_x = 0, mouse_y = 0, shown = SDL_ENABLE;
Uint32 buttons = 0;
SDL_AudioSpec sound;
std::string error_text;
double begun = -1;
bool typing = false;
SDL_EventFilter event_filter = nullptr;
void* event_filter_data = nullptr;
}

// Its clock begins here.
int SDL_Init(Uint32) {
    if( begun < 0 ) { begun = page_ticks(); }
    return 0;
}
int SDL_InitSubSystem(Uint32) { return 0; }
void SDL_QuitSubSystem(Uint32) {}
void SDL_Quit() {}
const char* SDL_GetError() { return error_text.c_str(); }
SDL_bool SDL_SetHint(const char*, const char*) { return SDL_TRUE; }
SDL_bool SDL_GetHintBoolean(const char*, SDL_bool otherwise) { return otherwise; }
Uint32 SDL_GetTicks() { return begun < 0 ? 0 : Uint32(page_ticks() - begun); }
#ifdef FTLC_JAVA
// A program of ftlc's java plugin has stacks that the page can put aside, see plugins/java/ftlc_java.js there.
void ftlc_java_sleep(double milliseconds);
void ftlc_java_frame();
void SDL_Delay(Uint32 ms) { ftlc_java_sleep(ms); }
#else
void SDL_Delay(Uint32) {}  // a page cannot wait
#endif
int SDL_GetCPUCount() { return 1; }
int SDL_GetSystemRAM() { return page_memory(); }
const char* SDL_GetCurrentVideoDriver() { return "web"; }
void* SDL_LoadObject(const char*) { return nullptr; }
void* SDL_LoadFunction(void*, const char*) { return nullptr; }
void SDL_UnloadObject(void*) {}
int SDL_OpenURL(const char* address) { page_open(address); return 0; }

SDL_Window* SDL_CreateWindow(const char*, int, int, int width, int height, Uint32 flags) {
    window = {width, height, flags | SDL_WINDOW_SHOWN | SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS};
    there = true;
    page_set_size(width, height);
    return &window;
}
void SDL_DestroyWindow(SDL_Window*) { there = false; }
Uint32 SDL_GetWindowID(SDL_Window* w) { return w ? 1 : 0; }
SDL_Window* SDL_GetWindowFromID(Uint32 id) { return there && 1 == id ? &window : nullptr; }
Uint32 SDL_GetWindowFlags(SDL_Window* w) { return w->flags; }
void SDL_GetWindowSize(SDL_Window* w, int* width, int* height) {
    if( width ) { *width = w->width; }
    if( height ) { *height = w->height; }
}
void SDL_SetWindowSize(SDL_Window* w, int width, int height) {
    w->width = width, w->height = height;
    page_set_size(width, height);
}
void SDL_SetWindowTitle(SDL_Window*, const char*) {}
int SDL_SetWindowFullscreen(SDL_Window* w, Uint32 flags) {
    w->flags = ( w->flags & ~Uint32(SDL_WINDOW_FULLSCREEN_DESKTOP) ) | ( flags & SDL_WINDOW_FULLSCREEN_DESKTOP );
    page_whole_display(flags & SDL_WINDOW_FULLSCREEN ? 1 : 0);
    return 0;
}
struct SDL_SysWMinfo;
SDL_bool SDL_GetWindowWMInfo(SDL_Window*, SDL_SysWMinfo*) { return SDL_FALSE; }
int SDL_GetWindowDisplayIndex(SDL_Window*) { return 0; }
int SDL_GetDesktopDisplayMode(int, SDL_DisplayMode* mode) {
    *mode = {SDL_PIXELFORMAT_RGB888, window.width, window.height, 60, nullptr};
    if( !there ) {  // what the page can have
        mode->w = std::max(1, int(page_run("return innerWidth"))), mode->h = std::max(1, int(page_run("return innerHeight")));
    }
    return 0;
}
int SDL_GetCurrentDisplayMode(int i, SDL_DisplayMode* mode) { return SDL_GetDesktopDisplayMode(i, mode); }
int SDL_GetWindowDisplayMode(SDL_Window*, SDL_DisplayMode* mode) { return SDL_GetDesktopDisplayMode(0, mode); }

int SDL_GL_SetAttribute(SDL_GLattr a, int value) { return attributes[a & 63] = value, 0; }
int SDL_GL_GetAttribute(SDL_GLattr a, int* value) { return *value = attributes[a & 63], 0; }
SDL_GLContext SDL_GL_CreateContext(SDL_Window* w) {
    if( attributes[SDL_GL_CONTEXT_PROFILE_MASK] != SDL_GL_CONTEXT_PROFILE_ES ) {
        error_text = "a page has OpenGL ES only";
        return nullptr;
    }
    const int version = page_gl_context(w->width, w->height, attributes[SDL_GL_ALPHA_SIZE], attributes[SDL_GL_MULTISAMPLESAMPLES]);
    if( 0 == version ) {
        error_text = "this browser has no WebGL";
        return nullptr;
    }
    attributes[SDL_GL_CONTEXT_MAJOR_VERSION] = version + 1;
    attributes[SDL_GL_CONTEXT_MINOR_VERSION] = 0;
    attributes[SDL_GL_DOUBLEBUFFER] = attributes[SDL_GL_ACCELERATED_VISUAL] = 1;
    return &attributes;
}
void SDL_GL_DeleteContext(SDL_GLContext) {}
int SDL_GL_MakeCurrent(SDL_Window*, SDL_GLContext) { return 0; }
int SDL_GL_SetSwapInterval(int) { return 0; }
#ifdef FTLC_JAVA
FROM_PAGE(swap) void page_swap();
void SDL_GL_SwapWindow(SDL_Window*) { page_swap(), ftlc_java_frame(); }
#else
void SDL_GL_SwapWindow(SDL_Window*) {}
#endif
void SDL_GL_GetDrawableSize(SDL_Window*, int* width, int* height) { *width = page_canvas_size(0), *height = page_canvas_size(1); }

int SDL_ShowCursor(int how) {
    const int before = shown;
    if( how != SDL_QUERY ) {
        shown = how;
        page_cursor(how == SDL_ENABLE ? SDL_SYSTEM_CURSOR_ARROW : -1);
    }
    return before;
}
SDL_Cursor* SDL_CreateSystemCursor(SDL_SystemCursor kind) { return reinterpret_cast<SDL_Cursor*>(intptr_t(kind) + 1); }
SDL_Cursor* SDL_GetDefaultCursor() { return SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW); }
void SDL_SetCursor(SDL_Cursor* c) { page_cursor(int(reinterpret_cast<intptr_t>(c)) - 1); }
Uint32 SDL_GetMouseState(int* x, int* y) {
    if( x ) { *x = mouse_x; }
    if( y ) { *y = mouse_y; }
    return buttons;
}
void SDL_WarpMouseInWindow(SDL_Window*, int, int) {}
SDL_Window* SDL_GetMouseFocus() { return there ? &window : nullptr; }
SDL_Window* SDL_GetKeyboardFocus() { return SDL_GetMouseFocus(); }
SDL_bool SDL_IsTextInputActive() { return typing ? SDL_TRUE : SDL_FALSE; }
void SDL_StartTextInput() { typing = true; }
void SDL_StopTextInput() { typing = false; }
void SDL_SetEventFilter(SDL_EventFilter f, void* with) { event_filter = f, event_filter_data = with; }
void SDL_SetWindowPosition(SDL_Window*, int, int) {}
void SDL_SetWindowResizable(SDL_Window*, SDL_bool) {}
void SDL_RestoreWindow(SDL_Window*) {}
void SDL_MaximizeWindow(SDL_Window*) {}
void SDL_HideWindow(SDL_Window*) {}
int SDL_WaitEventTimeout(SDL_Event*, int) { return 0; }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode s) {
    return s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z ? SDL_Keycode('a' + s - SDL_SCANCODE_A) : s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9 ? SDL_Keycode('1' + s - SDL_SCANCODE_1)
         : s == SDL_SCANCODE_0 ? SDLK_0 : s == SDL_SCANCODE_SPACE ? SDLK_SPACE : s == SDL_SCANCODE_RETURN ? SDLK_RETURN : s == SDL_SCANCODE_ESCAPE ? SDLK_ESCAPE : SDL_SCANCODE_TO_KEYCODE(s);
}
int SDL_PushEvent(SDL_Event*) { return 0; }

int SDL_PollEvent(SDL_Event* to) {
    enum { nothing, resized, moved, pressed, released, wheel, key_down, key_up, focus, visible, typed };
    double v[6] = {};
    const int kind = there ? page_event(v) : 0;
    if( nothing == kind ) {
        return 0;
    }
    SDL_Event e;
    std::memset(&e, 0, sizeof(e));
    const Uint32 now = SDL_GetTicks();
    switch( kind ) {
        case resized: case focus: case visible:
            e.window.type = SDL_WINDOWEVENT;
            e.window.windowID = 1;
            if( resized == kind ) {
                window.width = int(v[0]), window.height = int(v[1]);
                e.window.event = SDL_WINDOWEVENT_RESIZED;
                e.window.data1 = window.width, e.window.data2 = window.height;
            } else if( focus == kind ) {
                e.window.event = v[0] != 0 ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
            } else {
                e.window.event = v[0] != 0 ? SDL_WINDOWEVENT_SHOWN : SDL_WINDOWEVENT_HIDDEN;
            }
            break;
        case moved:
            e.motion.type = SDL_MOUSEMOTION;
            e.motion.windowID = 1;
            e.motion.xrel = Sint32(v[0]) - mouse_x, e.motion.yrel = Sint32(v[1]) - mouse_y;
            e.motion.x = mouse_x = int(v[0]), e.motion.y = mouse_y = int(v[1]);
            e.motion.state = buttons;
            break;
        case pressed: case released:
            e.button.type = pressed == kind ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
            e.button.windowID = 1;
            e.button.x = mouse_x = int(v[0]), e.button.y = mouse_y = int(v[1]);
            e.button.button = Uint8(v[2]);
            e.button.state = pressed == kind ? SDL_PRESSED : SDL_RELEASED;
            e.button.clicks = Uint8(std::max(1.0, v[3]));
            if( pressed == kind ) { buttons |= SDL_BUTTON(int(v[2])); } else { buttons &= ~Uint32(SDL_BUTTON(int(v[2]))); }
            break;
        case wheel:
            e.wheel.type = SDL_MOUSEWHEEL;
            e.wheel.windowID = 1;
            e.wheel.preciseX = float(v[2]), e.wheel.preciseY = float(v[3]);
            e.wheel.x = Sint32(v[2]), e.wheel.y = Sint32(v[3]);
            e.wheel.mouseX = int(v[0]), e.wheel.mouseY = int(v[1]);
            break;
        case typed: {  // one character, as UTF-8
            if( !typing ) {
                return SDL_PollEvent(to);
            }
            e.text.type = SDL_TEXTINPUT;
            e.text.windowID = 1;
            const Uint32 c = Uint32(v[0]);
            char* t = e.text.text;
            if( c < 0x80 ) { *t = char(c); }
            else if( c < 0x800 ) { t[0] = char(0xc0 | c >> 6), t[1] = char(0x80 | ( c & 63 )); }
            else if( c < 0x10000 ) { t[0] = char(0xe0 | c >> 12), t[1] = char(0x80 | ( c >> 6 & 63 )), t[2] = char(0x80 | ( c & 63 )); }
            else { t[0] = char(0xf0 | c >> 18), t[1] = char(0x80 | ( c >> 12 & 63 )), t[2] = char(0x80 | ( c >> 6 & 63 )), t[3] = char(0x80 | ( c & 63 )); }
            break;
        }
        default:
            e.key.type = key_down == kind ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.windowID = 1;
            e.key.state = key_down == kind ? SDL_PRESSED : SDL_RELEASED;
            e.key.repeat = v[1] != 0;
            e.key.keysym.scancode = SDL_Scancode(int(v[0]));
            e.key.keysym.sym = SDL_GetKeyFromScancode(e.key.keysym.scancode);
            e.key.keysym.mod = Uint16(v[2]);
            break;
    }
    e.common.timestamp = now;
    if( event_filter ) {
        if( resized == kind ) {
            SDL_Event changed = e;
            changed.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
            event_filter(event_filter_data, &changed);
        }
        if( !event_filter(event_filter_data, &e) ) {
            return SDL_PollEvent(to);
        }
    }
    *to = e;
    return 1;
}

//
// Sound: the page asks for as much as it needs, between two pictures
//

SDL_AudioDeviceID SDL_OpenAudioDevice(const char*, int, const SDL_AudioSpec* want, SDL_AudioSpec* have, int) {
    if( want->channels != 2 || ( want->format != AUDIO_F32SYS && want->format != AUDIO_S16SYS ) || want->samples > 4096 || !page_audio_open(want->freq, want->samples) ) {
        error_text = "no such sound in a page";
        return 0;
    }
    sound = *want;
    sound.size = Uint32(want->samples) * 2 * ( want->format == AUDIO_F32SYS ? 4 : 2 );
    if( have ) {
        *have = sound;
    }
    return 2;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID) { page_audio_close(); }
void SDL_PauseAudioDevice(SDL_AudioDeviceID, int on) { page_audio_pause(on); }
void SDL_LockAudioDevice(SDL_AudioDeviceID) {}  // all is one thread
void SDL_UnlockAudioDevice(SDL_AudioDeviceID) {}
TO_PAGE(sound) float* ftlc_web_sound() {
    static float to[2 * 4096];
    if( sound.format == AUDIO_F32SYS ) {
        sound.callback(sound.userdata, reinterpret_cast<Uint8*>(to), int(sound.size));
    } else {
        static Sint16 from[2 * 4096];
        sound.callback(sound.userdata, reinterpret_cast<Uint8*>(from), int(sound.size));
        for(int i = 0; i < 2 * int(sound.samples); ++i) { to[i] = float(from[i]) / 32768; }
    }
    return to;
}

}  // extern "C"
