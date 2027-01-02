# The presentation TechStack: where its numbers and pictures are from

All was measured from 31 December 2026 to 2 January 2027 on one laptop: Core i7-5600U (2 cores, 4 threads), 8 GB, HD Graphics 5500, Ubuntu,
gcc 15.2, Emscripten 3.1.69, OpenJDK 25, FTLC 0.6.1 with the changes of the submodule, which is on 0.6.3 since. Another computer has other numbers, and they change
with each of these projects. "FTLC AOT" is FTLC AOT for OpenJDK, the plugin `java` of FTLC. "The application" of the pages on steps, devices and homes is a New Year's greeting, `NewYear.java` for OpenJFX on gamp, and `NewYear2027` with only gamp. "The test program" is `Umbrella` and `Umbrellas`, each for OpenJFX (`resources/demos/source`) and with only gamp (`examples`).

| Page | Number | How |
|---|---|---|
| one window | 30, 30, 12 and 35 s | estimates for this laptop, from power off. Measured: `systemd-analyze` says 7.1 s for its firmware, 1.9 s for the loader, 2.6 s for the kernel and 14.2 s until the login screen. Added: some 4 s to log in and start, and 5 s for a browser and the page. The bare console is the system image below: firmware, loader, and 2.5 s, which were measured in a virtual machine |
| one window | 1, 1, 0.2 and 1.4 GB | estimates of all that is in use then. Measured: an empty browser has 353 MB, GNOME's shell 112 MB, this presentation 124 MB on the desktop and 46 MB in the system image |
| FTLC: a new compiler | seconds, not minutes | `NewYear2027.cpp` of gamp with the 30 files that it needs, at `-O3` and each on one thread of one core: FTLC 4.1 s, gcc 15.2 219 s, clang 21.1 210 s |
| FTLC: a new compiler | 32 changes, 19 200 lines | `git log --oneline 0.6.3..ftlc-gamp-build` and `git diff --shortstat` of the same, with `plugins/java/jvm` the last of them; 14440 of the lines are in `plugins/java` |
| how to fold an umbrella | triangles, milliseconds | measured on your computer, each time |
| how FTLC AOT compiles | 68 MB in 5203 files, 4.2 MB in 267 | the `.java` files of OpenJDK's `java.base` (`share/classes`: 45.7 MB) and of OpenJFX's `javafx.base`, `javafx.graphics` and `javafx.controls` (22.6 MB), without generated ones; and the C++ of gamp (`src`, `include`), jaulib and Typecast2. With their comments |
| how FTLC AOT compiles | 4962 classes, 24 876 methods, 40 MB, 24 MB, 26 s | on 1 January, before the plugin took class files: what it tells of `NewYear.java`, the size of the program for x86-64 (its native libraries are 2 MB more), and the time of `tools/gamp/aot/build.sh NewYear` of OpenJFX on gamp |
| a running program loads a jar | 0.3 and 8 s | from `Class.forName` until there is an object, in a program of 1.5 MB compiled with `FTLC_JAVA_OPEN=1`: 0.33 to 0.47 s for a class with two short methods, and 7.6 to 8.7 s for one that uses `List` and streams, for which 4042 methods are compiled; three runs. Another thread of the program went on all the time. HotSpot takes 1 and 12 ms for the same, as it begins without compiling |
| gives, and what it takes | 1.51, 0.26 and 0.10 s | `Umbrella`, without a display, from the start until a picture with the umbrella in it is given to `SDL_GL_SwapWindow`: the middle of nine starts, in turn, on 2 January. On OpenJDK 25 (1.13 to 1.97 s), by FTLC AOT for OpenJDK, and `examples/Umbrella.cpp`. The day before, with the processor at 99 °C, it was 1.75, 0.29 and 0.11 s |
| gives, and what it takes | 0.62 s | `Umbrella.html` from a server on the same computer, in headless Chrome by the GPU, from the beginning of the page until the first `drawArrays`: the middle of five |
| told again | 37 and 189 lines | `wc -l` of `resources/demos/source/Umbrella.java` and `examples/Umbrella.cpp`, which are the same program. 58 of the 189 are the shaders and the way from a glyph to its curves, which OpenJFX has in itself |
| told again | 182, 129 and 67 MB | the proportional set size (`Pss` in `/proc/PID/smaps_rollup`) after seven seconds, without a display, two runs each. It is less if other programs have the same libraries open: on OpenJDK 25, by FTLC AOT, and only gamp |
| from the start to full speed | two graphs | `Umbrellas` with 1000 of them at 640x400 on 2 January, without a display and its limit (OpenJFX: `-Djavafx.animation.fullspeed=true -Dprism.vsync=false`): `scripts/frames-over-time.c` noted the time and the resident memory of each frame since the start. A point is a quarter of a second, and the middle of three runs, in turn, each after eight seconds of rest; the processor was at 86 to 100 °C. The first frame was there after 1.2 s (HotSpot of OpenJDK 25.0.5), 1.3 s (HotSpot with FTLC's JIT, `scripts/build-openjdk-ftlc.sh`), 0.3 s (`libjvm.so` by FTLC, not its first start: that takes about 35 s, as it compiles), 0.2 s (FTLC AOT), 0.1 s (only gamp). WebAssembly: in headless Chrome by the same GPU, without its limit, since the page was opened |
| from the start to full speed | your computer | before the replay begins the presentation draws the same 1000 umbrellas out of sight for a 25th of a second, without smoothing of edges by several samples, and waits for the GPU after each four. A GPU that had little to do is slower. The memory is that of the presentation |
| gives, and what it takes | 829, 859, 249, 19665 and 1032 frames per second | `Umbrellas` with one umbrella, the same way, the middle of the last four seconds of two runs: HotSpot, FTLC AOT, that as WebAssembly, only gamp, and that as WebAssembly |
| gives, and what it takes | 114, 58, 24, 1092 and 404 frames per second | the same with 1000 umbrellas, the last five seconds of the graph |
| gives, and what it takes | fonts by Typecast2 | OpenJFX on gamp with them, and with FreeType and Pango as before (`-Dgamp.font=freetype`), in turn: 1.51 and 1.41 s, 0.26 and 0.26 s until the first picture on the JVM and by the plugin; the greeting's rates are 29.0 and 30.1, then 26.5 and 27.0 on the JVM, 24.2 and 24.5 by the plugin. That is no difference beyond what two runs of the same have |
| step by step, a device | 7.5, 3.2 and 1.6 s | from the kernel's start until the display shows a picture of the greeting: the kernel's own clock, in a virtual machine with this GPU; the middle of three, five and five. The time of the firmware is not in it |
| step by step, a device | 54, 27 and 19 MB; 264, 171 and 57 MB | the packed files without the kernel, which has 17 MB; resident memory of the application four seconds later. The JVM is one that `jlink` made small |
| a device | 314, 53 and 16 MB, and 13 | the root file system of a reduced Debian for a Raspberry Pi 3, only the files that the greeting opens, and these without what is linked but never called; kernel and firmware. Each part ran in an emulator. It has not yet been started on a real Raspberry Pi |
| four homes | 11, 24, 26 and 6 MB | `javafx-gamp.jar`; the programs for x86-64 and arm64; `NewYear.wasm` as GitHub's server sends it compressed, which is 28 MB, without its fonts of 1.7 MB |

gamp itself is Sven Göthel's, <https://jausoft.com/cgit/gamp.git/about/>, and is built by gcc, clang and Emscripten. This presentation, FTLC as one more
compiler, and OpenJFX on gamp are experiments on a branch of it. To verify and validate that your use case, your program and your hardware
work together correctly, reach out to [Jausoft](https://jausoft.com/) for support.

"Seven layers" are a simplification. Below GTK there are more, and OpenJFX's other parts, such as media and web, are left out. OpenJFX on gamp
has its fonts read by Typecast2. It asks Pango and FreeType only for Arabic, Devanagari and the like, and for fonts with PostScript outlines, if they are
there, and fontconfig which fonts there are.

"What is possible now" is about this stack. Others can do parts of it: GraalVM makes programs of Java without a JVM, servers show OpenJFX in a browser,
and OpenJFX's own Monocle draws without a desktop.

## Duke

Duke is the mascot of Java and OpenJDK, drawn by Joe Palrang. [Oracle's page about him](https://dev.java/duke/) says that he was "officially
open sourced under a BSD license" in 2006, and encourages to play with him. `examples/duke.hpp` has the outlines of three drawings of
[the OpenJDK project Duke](https://github.com/openjdk/duke/tree/master/vector): `Wave`, `Snooze`, without its letters and with a white body, and `Thinking`.
That repository has no file with the license.

All other animals are of this presentation, and under the MIT License as it is.

## Licenses

What the page on licenses says is from the files `COPYING` of gamp, jaulib and typecast2, `ftlc/LICENSE`, and `LICENSE` of OpenJDK and OpenJFX.
It is a reminder of what to look for, and no legal advice.
