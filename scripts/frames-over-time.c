/*
 * Author: Xerxes Rånby
 *
 * SPDX-License-Identifier: MIT
 */
/*
 * Records when each frame of a program with SDL2 is there, and how much memory it has then: for the graphs of the presentation TechStack.
 *
 *   cc -shared -fPIC -O1 scripts/frames-over-time.c -o frames.so -ldl -lpthread
 *   NAME=gamp CURVE=frames.txt SECONDS_=12 T0=$(date +%s.%N) LD_PRELOAD=$PWD/frames.so build/release-ftlc/examples/Umbrellas 1000
 *
 * The program ends after SECONDS_, and a line is added to CURVE: the name, its resident memory in MB for each quarter of a second, a bar,
 * and for each frame seconds:MB since T0. With SDL_VIDEODRIVER=offscreen no display holds it back.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double t0; static int memory[400], until; enum { Most = 600000 }; static struct { float at; unsigned short mb; } each[Most]; static int n;
static int resident(void) { static __thread int f = -1; if (f < 0) f = open("/proc/self/statm", O_RDONLY); char b[100] = {0}; long size = 0, res = 0; if (f >= 0 && pread(f, b, 99, 0) > 0) sscanf(b, "%ld %ld", &size, &res); return (int)(res * 4 / 1024); }
static void* sample(void* p) {
    for (;;) {
        int k = (int)((now() - t0) * 4);
        if (k >= until) break;
        if (k >= 0) memory[k] = resident();
        usleep(60000);
    }
    return p;
}
__attribute__((constructor)) static void begin(void) {
    const char* t = getenv("T0"); if (!t || !getenv("NAME") || getenv("CURVE_ON")) return;
    char exe[500] = {0}; if (readlink("/proc/self/exe", exe, 499) > 0 && (strstr(exe, "/timeout") || strstr(exe, "/env") || strstr(exe, "sh"))) return;
    t0 = atof(t); until = atoi(getenv("SECONDS_")) * 4; pthread_t h; pthread_create(&h, 0, sample, 0);
}
void SDL_GL_SwapWindow(void* w) {
    static void (*real)(void*);
    if (!real) real = dlsym(dlopen("libSDL2-2.0.so.0", RTLD_LAZY | RTLD_GLOBAL), "SDL_GL_SwapWindow");
    real(w); double at = now() - t0;
    /* the time and the memory of each frame; of more than one in a millisecond, the memory of the last that was asked for */
    static double asked; static int mb;
    if (at - asked > 0.001) mb = resident(), asked = at;
    if (n < Most) each[n].at = (float)at, each[n].mb = (unsigned short)mb, n++;
    if (at * 4 < until) return;
    FILE* f = fopen(getenv("CURVE"), "a"); fprintf(f, "%s", getenv("NAME")); for (int i = 0; i < until; i++) fprintf(f, " %d", memory[i]); fprintf(f, " |"); for (int i = 0; i < n; i++) { const int x = (int)(each[i].at * 10000); fprintf(f, " %d.%04d:%d", x / 10000, x % 10000, each[i].mb); } fprintf(f, "\n"); fclose(f); _exit(0);
}
