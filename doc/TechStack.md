# The presentation TechStack: where its numbers and pictures are from

All was measured on 31 December 2026 and 1 January 2027 on one laptop: Core i7-5600U (2 cores, 4 threads), 8 GB, HD Graphics 5500, Ubuntu,
gcc 15.2, Emscripten 3.1.69, OpenJDK 25, FTLC 0.6.1 with the changes of the submodule. Another computer has other numbers, and they change
with each of these projects. "The greeting" is `NewYear2027` of gamp, or its sibling `NewYear.java` for OpenJFX on gamp.

| Page | Number | How |
|---|---|---|
| one window | 30, 30, 12 and 35 s | estimates for this laptop, from power off. Measured: `systemd-analyze` says 7.1 s for its firmware, 1.9 s for the loader, 2.6 s for the kernel and 14.2 s until the login screen. Added: some 4 s to log in and start, and 5 s for a browser and the page. The bare console is the system image below: firmware, loader, and 2.5 s, which were measured in a virtual machine |
| one window | 1, 1, 0.2 and 1.4 GB | estimates of all that is in use then. Measured: an empty browser has 353 MB, GNOME's shell 112 MB, this presentation 124 MB on the desktop and 46 MB in the system image |
| FTLC: the Faster Than Light Compiler | all | by its makers: <https://rysana.com/ftlc>, read on 1 January 2027, to which <https://ftlc.sh>, its installer, refers. Nothing of that was measured here |
| What gamp added to FTLC 0.6.1 | 29 changes, 15 900 lines | `git log --oneline 0.6.1..ftlc-gamp-build` and `git diff --shortstat` of the same, at `0906f8a` |
| FTLC: all at once | 2.1 and 84 s, 1.9 and 116 s | `NewYear2027` with all of gamp at `-O3`, from nothing and without `ccache`; gcc and Emscripten with 4 jobs. Once more a day later, on a busier and warmer computer: 2.9 and 108 s, 2.9 and 186 s |
| FTLC: while you watch | milliseconds, KB | measured on your computer, each time |
| how to fold an umbrella | triangles, milliseconds | measured on your computer, each time |
| shared libraries | 0.5 and 6 ms, 43 files, 2 and 418 questions | `ftlc/docs/shared-libraries.md`, "Cost" |
| only what is reached | 5197 files | `.java` files of OpenJDK's `java.base` and of OpenJFX's `javafx.base`, `javafx.graphics` and `javafx.controls`; generated ones are not in it |
| only what is reached | 4962 classes, 24 876 methods, 40 MB, 24 MB, 26 s | what the plugin tells of `NewYear.java`, the size of the program for x86-64 (its native libraries are 2 MB more), and the time of `tools/gamp/aot/build.sh NewYear` of OpenJFX on gamp |
| gives, and what it takes | 1.75, 0.29 and 0.11 s | `Umbrella`, without a display, from the start until a picture with the umbrella in it is given to `SDL_GL_SwapWindow`: the middle of seven starts, in turn. On OpenJDK 25, by FTLC's java plugin, and `examples/Umbrella.cpp`; the processor was hot, at 99 °C |
| gives, and what it takes | 0.62 s | `Umbrella.html` from a server on the same computer, in headless Chrome by the GPU, from the beginning of the page until the first `drawArrays`: the middle of five |
| gives, and what it takes | 414, 258 and 101 MB | resident memory of the greeting after 20 s at 1280x800 |
| told again | 37 and 189 lines | `wc -l` of `resources/demos/source/Umbrella.java` and `examples/Umbrella.cpp`, which are the same program. 58 of the 189 are the shaders and the way from a glyph to its curves, which OpenJFX has in itself |
| told again | 201, 151 and 85 MB | the proportional set size (`Pss` in `/proc/PID/smaps_rollup`) after seven seconds, without a display, one run each: on OpenJDK 25, by FTLC's java plugin, and only gamp |
| told again | 10 of 256 000 pixels | differ by more than 64 of 255 in brightness, both before the first press and after the third |
| gives, and what it takes | 87 pictures a second | `NewYear2027 -quiet -nointro -detail 3`, the middle of its six levels, without a display at 1280x800. With `-detail 6`, which has more than OpenJFX's, it is 28 to 49. It is another program with the same scene, not the same one faster |
| gives, and what it takes | 40 pictures a second | the same with `-detail 3` as a web page, in headless Chrome by the same GPU at 1280x800: 38 to 41 in four times five seconds |
| gives, and what it takes | 35, 23 and 9 pictures a second | `NewYear -Dfps=true` at 1280x800 with `-Ddetail=2`, without a display; the page in headless Chrome by the same GPU, where the detail follows from the speed |
| gives, and what it takes | 40 and 1 ms | a program that prints one line, from start to end, the mean of 15 and 30 |
| step by step, a device | 7.5, 3.2 and 1.6 s | from the kernel's start until the display shows a picture of the greeting: the kernel's own clock, in a virtual machine with this GPU; the middle of three, five and five. The time of the firmware is not in it |
| step by step, a device | 54, 27 and 19 MB; 264, 171 and 57 MB | the packed files without the kernel, which has 17 MB; resident memory of the application four seconds later. The JVM is one that `jlink` made small |
| a device | 314, 53 and 16 MB, and 13 | the root file system of a reduced Debian for a Raspberry Pi 3, only the files that the greeting opens, and these without what is linked but never called; kernel and firmware. Each part ran in an emulator. It has not yet been started on a real Raspberry Pi |
| four homes | 11, 24, 26 and 6 MB | `javafx-gamp.jar`; the programs for x86-64 and arm64; `NewYear.wasm` as GitHub's server sends it compressed, which is 28 MB, without its fonts of 1.7 MB |

"To the pixel" compares what the greeting draws at the same moment on OpenJDK's JVM and compiled by FTLC, both on gamp: of 1 024 000 pixels
none differs by more than 2 of 255. The pictures of "Before and after" are those, and were taken from the running programs:
`resources/demos/images/techstack`.

"Six layers" are a simplification. Below GTK there are more, and OpenJFX's other parts, such as media and web, are left out. OpenJFX on gamp
still asks Pango and FreeType which glyphs a text has and where they go, on Linux. In a page a part in Java does that.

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
