/*
 * SPDX-License-Identifier: MIT
 *
 * What gamp's programs use of <emscripten.h>, for ftlc: it makes a WebAssembly module of all sources in one pass, without
 * Emscripten or clang. See ftlc_web.cpp and examples/CMakeLists.txt.
 */
#ifndef FTLC_WEB_EMSCRIPTEN_H_
#define FTLC_WEB_EMSCRIPTEN_H_

#define EMSCRIPTEN_KEEPALIVE __attribute__((used))

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*em_callback_func)(void);

/** Has the page call `f` for each of its pictures. With `infinite` it does not return, and what is on the stack stays. */
void emscripten_set_main_loop(em_callback_func f, int fps, int infinite);
void emscripten_cancel_main_loop(void);

/** The value of some JavaScript, which says `return` */
double ftlc_web_js(const char* code);
/** Does what a script says, and has its value */
void emscripten_run_script(const char* script);
int emscripten_run_script_int(const char* script);

#ifdef __cplusplus
}
#endif

#define EM_ASM(...) ((void)ftlc_web_js(#__VA_ARGS__))
#define EM_ASM_INT(...) ((int)ftlc_web_js(#__VA_ARGS__))
#define EM_ASM_DOUBLE(...) (ftlc_web_js(#__VA_ARGS__))

#endif /* FTLC_WEB_EMSCRIPTEN_H_ */
