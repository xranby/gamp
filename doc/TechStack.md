# The presentation TechStack: where its numbers and pictures are from

All was measured from 31 December 2026 to 2 January 2027 on one laptop: Core i7-5600U (2 cores, 4 threads), 8 GB, HD Graphics 5500, Ubuntu,
gcc 15.2, Emscripten 3.1.69, OpenJDK 25, FTLC 0.6.1 with the changes of the submodule. Another computer has other numbers, and they change
with each of these projects. "The greeting" is `NewYear2027` of gamp, or its sibling `NewYear.java` for OpenJFX on gamp.

| Page | Number | How |
|---|---|---|
| one window | 30, 30, 12 and 35 s | estimates for this laptop, from power off. Measured: `systemd-analyze` says 7.1 s for its firmware, 1.9 s for the loader, 2.6 s for the kernel and 14.2 s until the login screen. Added: some 4 s to log in and start, and 5 s for a browser and the page. The bare console is the system image below: firmware, loader, and 2.5 s, which were measured in a virtual machine |
| one window | 1, 1, 0.2 and 1.4 GB | estimates of all that is in use then. Measured: an empty browser has 353 MB, GNOME's shell 112 MB, this presentation 124 MB on the desktop and 46 MB in the system image |
| FTLC: another toolbox | 4.1, 219 and 210 s | `NewYear2027.cpp` with the 30 files of jaulib, Typecast2 and gamp that it needs, at `-O3`, without `ccache` and link-time optimization, each compiler on one thread of one core by `taskset`: FTLC (the middle of three), gcc 15.2 and clang 21.1 (once each). With all four threads FTLC takes 3.3 s. So threads are not what makes it quick. It reads each header once, where the others read them for each of 31 files, but that is only a part of it: `NewYear2027.cpp` alone takes gcc 47 s |
| FTLC: another toolbox | 1.7 and 2.6 MB | the programs of that measurement, as they are; clang's has 2.2 MB |
| Two toolboxes | 8 pictures | `NewYear2027 -shot` by these three programs, at the same eight moments, 1000x620: no pixel differs by more than 2 of 255, except in the line that says which compiler it was |
| Two toolboxes | 14 of 82 | programs in `jaulib/test` that FTLC 0.6.1 with our changes refuses to compile, all with an error message. Two more need files that were not there. 62 pass. Of the other 4, `test_fileutils01` fails with gcc as well, as test files are missing; `test_functional2` fails in one case more than with gcc, as FTLC gives lambdas of different functions the same name, and `test_functional3` in as many; `test_math_mat4f_02_mul` did not end in 50 s, see the next row |
| Two toolboxes | 3 times faster, 4 times slower | the best of five: `std::sort` of a million numbers 27 ms by FTLC, 87 by gcc and 79 by clang; four million products of jaulib's `Mat4f` 166, 56 and 44 ms. All results are the same to the bit |
| What gamp added to FTLC 0.6.1 | 30 changes, 18 800 lines | `git log --oneline 0.6.1..ftlc-gamp-build` and `git diff --shortstat` of the same, at `ea7588b` |
| FTLC: all at once | 2.1 and 84 s, 1.9 and 116 s | `NewYear2027` with all of gamp at `-O3`, from nothing and without `ccache`; gcc and Emscripten with 4 jobs. Once more a day later, on a busier and warmer computer: 2.9 and 108 s, 2.9 and 186 s |
| FTLC: while you watch | milliseconds, KB | measured on your computer, each time |
| how to fold an umbrella | triangles, milliseconds | measured on your computer, each time |
| shared libraries | 0.5 and 6 ms, 43 files, 2 and 418 questions | `ftlc/docs/shared-libraries.md`, "Cost" |
| only what is reached | 5197 files | `.java` files of OpenJDK's `java.base` and of OpenJFX's `javafx.base`, `javafx.graphics` and `javafx.controls`; generated ones are not in it |
| only what is reached | 4962 classes, 24 876 methods, 40 MB, 24 MB, 26 s | on 1 January, before the plugin took class files: what it tells of `NewYear.java`, the size of the program for x86-64 (its native libraries are 2 MB more), and the time of `tools/gamp/aot/build.sh NewYear` of OpenJFX on gamp |
| gives, and what it takes | 1.51, 0.26 and 0.10 s | `Umbrella`, without a display, from the start until a picture with the umbrella in it is given to `SDL_GL_SwapWindow`: the middle of nine starts, in turn, on 2 January. On OpenJDK 25 (1.13 to 1.97 s), by FTLC's java plugin, and `examples/Umbrella.cpp`. The day before, with the processor at 99 °C, it was 1.75, 0.29 and 0.11 s |
| gives, and what it takes | 0.62 s | `Umbrella.html` from a server on the same computer, in headless Chrome by the GPU, from the beginning of the page until the first `drawArrays`: the middle of five |
| gives, and what it takes | 384, 248 and 82 MB | resident memory of the greeting after 20 s at 1280x800, on 2 January; the mean of two runs, and one of gamp's |
| told again | 37 and 189 lines | `wc -l` of `resources/demos/source/Umbrella.java` and `examples/Umbrella.cpp`, which are the same program. 58 of the 189 are the shaders and the way from a glyph to its curves, which OpenJFX has in itself |
| told again | 182, 129 and 67 MB | the proportional set size (`Pss` in `/proc/PID/smaps_rollup`) after seven seconds, without a display, two runs each. It is less if other programs have the same libraries open: on OpenJDK 25, by FTLC's java plugin, and only gamp |
| told again | 10 of 256 000 pixels | differ by more than 64 of 255 in brightness, both before the first press and after the third |
| gives, and what it takes | 103 pictures a second | `NewYear2027 -quiet -nointro -detail 3`, the middle of its six levels, without a display at 1280x800. With `-detail 6`, which has more than OpenJFX's, it is 28 to 49. It is another program with the same scene, not the same one faster |
| gives, and what it takes | 40 pictures a second | the same with `-detail 3` as a web page, in headless Chrome by the same GPU at 1280x800: 38 to 41 in four times five seconds |
| gives, and what it takes | 30, 26 and 12 pictures a second | `NewYear` at 1280x800 with `-Ddetail=2`, without a display, and without OpenJFX's limit of 60 (`-Djavafx.animation.fullspeed=true -Dprism.vsync=false`), which changes nothing here: the middle of the seconds' rates, counted at `SDL_GL_SwapWindow`, each from a processor below 65 °C. With `-Ddetail=1` it is the same on the JVM and with the plugin, so the processor is the limit, and it slows down as it gets hot. The page is in headless Chrome by the same GPU, where the detail follows from the speed |
| gives, and what it takes | 860, 900 and 7100 pictures a second, at most | the small umbrella at 640x400, without a display and without these limits: 824 and 904 on the JVM, 900 and 890 by the java plugin, 6902 and 7321 by gamp alone. In OpenJFX it turns, as OpenJFX draws only what changes. `examples/Umbrella.cpp` draws all of its picture each time, but the umbrella stands still |
| gives, and what it takes | fonts by Typecast2 | OpenJFX on gamp with them, and with FreeType and Pango as before (`-Dgamp.font=freetype`), in turn: 1.51 and 1.41 s, 0.26 and 0.26 s until the first picture on the JVM and by the plugin; the greeting's rates are 29.0 and 30.1, then 26.5 and 27.0 on the JVM, 24.2 and 24.5 by the plugin. That is no difference beyond what two runs of the same have |
| step by step, a device | 7.5, 3.2 and 1.6 s | from the kernel's start until the display shows a picture of the greeting: the kernel's own clock, in a virtual machine with this GPU; the middle of three, five and five. The time of the firmware is not in it |
| step by step, a device | 54, 27 and 19 MB; 264, 171 and 57 MB | the packed files without the kernel, which has 17 MB; resident memory of the application four seconds later. The JVM is one that `jlink` made small |
| a device | 314, 53 and 16 MB, and 13 | the root file system of a reduced Debian for a Raspberry Pi 3, only the files that the greeting opens, and these without what is linked but never called; kernel and firmware. Each part ran in an emulator. It has not yet been started on a real Raspberry Pi |
| four homes | 11, 24, 26 and 6 MB | `javafx-gamp.jar`; the programs for x86-64 and arm64; `NewYear.wasm` as GitHub's server sends it compressed, which is 28 MB, without its fonts of 1.7 MB |

"To the pixel" compares what the greeting draws at the same moment on OpenJDK's JVM and compiled by FTLC, both on gamp: of 1 024 000 pixels
none differs by more than 2 of 255. The pictures of "Before and after" are those, and were taken from the running programs:
`resources/demos/images/techstack`.

gamp itself is Sven Göthel's, <https://jausoft.com/cgit/gamp.git/about/>, and is built by gcc, clang and Emscripten. This presentation, FTLC as one more
compiler, and OpenJFX on gamp are experiments on a branch of it, and decide nothing for gamp. For a program that has to be right, such as one that
measures, checks and keeps data, take gcc or clang, and run its tests with them.

"Six layers" are a simplification. Below GTK there are more, and OpenJFX's other parts, such as media and web, are left out. OpenJFX on gamp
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
