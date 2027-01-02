# Gamp: Graphics, Audio, Multimedia and AI-Processing Framework

[Original document location](https://jausoft.com/cgit/gamp.git/about/).

*gamp /gămp/* noun
- A large baggy umbrella.
> said to allude to Mrs. Gamp's umbrella, in Dickens's *Martin Chuzzlewit.*
- often: one that is untidily or loosely tied up
> if you carry an umbrella use it tightly rolled and never as a gamp
> — S. D. Barney

... further *Gamp* stands for *Graphics, Audio, Multimedia and Processing*,
the same way as [JogAmp](https://jogamp.org/), but natively plus using [WebAssembly](https://webassembly.org/).

## Git Repository
This project's canonical repositories is hosted on [Gothel Software](https://jausoft.com/cgit/gamp.git/).

## Goals
*Gamp* addresses hardware accelerated graphics, audio, multimedia and AI-processing.
It is implemented in C++, supports WebAssembly and perhaps interfacing w/ other languages/systems.

*Gamp* replicates [JogAmp](https://jogamp.org/)'s experience natively via C++ in a condensed form,
allowing a similar workflow on native targets *and* within the browser via [WebAssembly](https://webassembly.org/).

Ironically this will bring back *runs everywhere* including *the web*.

Initial goal is to reimplement [Graph/GraphUI](https://jausoft.com/blog/tag/graph_type_rendering/)
utilizing Rami Santina's *Resolution independent NURBS curves rendering using programmable graphics pipeline*
2011 ([paper](https://jausoft.com/cgit/gamp.git/plain/doc/gpunurbs2011/p70-santina.pdf), [slides](https://jausoft.com/cgit/gamp.git/plain/doc/gpunurbs2011/graphicon2011-slides.pdf)).

*Gamp* featuring AI agentic *LLM* processing via *ggml* tensor-library or REST API to e.g. *llama.cpp* is in development.

*Gamp* uses
- [jaulib](https://jausoft.com/cgit/jaulib.git/about/) for general purpose
functionality including linear algebra and geometry.
- [Typecast2](https://jausoft.com/cgit/typecast2.git/about/) for OpenType font support.

### Coverage
#### Video Clips

  ----------------------------------------------------------------------------------------  --------------------------------------------------------------------------------------------
  [Early Introduction](https://jausoft.com/Files/media/20250305-GampIntro01.html)           [2025-11-02 GraphShape01](https://jausoft.com/Files/media/20251102-Gamp-GraphShape01.html)
  [2025-11-13 SolInSpace](https://jausoft.com/Files/media/20251113-Gamp-SolInSpace.html)    [2026-01-25 CobraMK3](https://jausoft.com/Files/media/20260125-Gamp-CobraMK3-001.html)
  ----------------------------------------------------------------------------------------  --------------------------------------------------------------------------------------------

## Online WebAssembly Examples
* Graph Rendering
  - [GraphShapes01](https://jausoft.com/projects/gamp/GraphShapes01.html) ([source](https://jausoft.com/projects/gamp/build/documentation/cpp/html/GraphShapes01_8cpp-example.html))
    - This is the first C++ example demonstrating [Graph resolution independent GPU curve rendering](https://jausoft.com/blog/tag/graph_type_rendering/).
      Multiple complex shapes are rotated with front- and back-face using per-pixel-lighting.
* Primitive Tesselation
  - [Cobra MKIII](https://jausoft.com/projects/gamp/PrimitivesCobraMK3.html) ([source](https://jausoft.com/projects/gamp/build/documentation/cpp/html/PrimitivesCobraMK3_8cpp-example.html))
    - This C++ example demonstrates an interactive 3D mesh using the the GLU tesselator and per-pixel-lighting.
  - [Primitives02](https://jausoft.com/projects/gamp/Primitives02.html) ([source](https://jausoft.com/projects/gamp/build/documentation/cpp/html/Primitives02_8cpp-example.html))
    - This C++ example demonstrates simple polylines using the the GLU tesselator and per-pixel-lighting.
* Primitive Shader
  - [SolInSpace](https://jausoft.com/projects/gamp/SolInSpace.html) ([source](https://jausoft.com/projects/gamp/build/documentation/cpp/html/SolInSpace_8cpp-example.html))
    - Simple solar fragment-shader w/ core- and halo-radius.
* Simple Classics
  - [Gears](https://jausoft.com/projects/gamp/GearsES2.html) (source: [rendering](https://jausoft.com/projects/gamp/build/documentation/cpp/html/GearsES2_8hpp-example.html), [input](https://jausoft.com/projects/gamp/build/documentation/cpp/html/GearsES2_8cpp-example.html))
    - The infamous gears example, here with per-pixel-lighting and ray-cast AABBox selection.
  - [RedSquare](https://jausoft.com/projects/gamp/RedSquareES2.html) (source: [rendering](https://jausoft.com/projects/gamp/build/documentation/cpp/html/RedSquareES2_8hpp-example.html), [input](https://jausoft.com/projects/gamp/build/documentation/cpp/html/RedSquareES2_8cpp-example.html))
    - The mandatory most simple example.

## Earlier Work
[gfxbox2](https://jausoft.com/cgit/cs_class/gfxbox2.git/about/) of our CS class
evaluated the C++ to WebAssembly path earlier.

## Status
This project is currently very much unstable and heavily *WIP*.

All APIs, if any, will change - but I thought it is nice to share the
development with whoever might be interested.

### TODO List
- [x] Providing linear algebra and geometry in jaulib
- [x] Windowing Toolkit (WT) abstraction w/ `Surface `and `Window`
- [x] Basic `OpenGL` abstraction w/ `GLProfile` and `GL `context (bound to `Surface`)
- [x] Event and listener (Window, Key, Pointer and Render)
  - `RenderListener` covers `GLEventListener` semantics
- [x] `SDL2` based mainloop implementation for the above
  - Compatible with WebAssembly / emscripten
- [x] `OpenGL` attribute array data objects for client and VBO server objects + interleaved sub-arrays
  - `GLArrayData`, ... `GLArrayDataServer<T>`
- [x] `OpenGL` uniform data objects
  - `GLUniformData`, ... `GLUniformSyncMatrices4f`
- [x] Shader support: `ShaderCode`, `-Program`, `-State`
  - Seamless shader file reading, configuration to match OpenGL profile
  - Shader state management: Shader switching and keeping attributes and uniforms in sync
    - Requires using above `GLArrayData` and `GLUniformData`
- [ ] Offscreen `Surface` / `FBObject`
- [ ] Shared `OpenGL` Context
  - Prepared, untested
- [x] Primitive rendering API (poly-lines, circle/ball, boxes, textures)
  - Allow supporting simple applications like gfxbox2 utilizing Gamp
  - [ ] Enhance and test primitives, porting some gfxbox2 demos/games
- [ ] `OpenAL` Support
  - Add OO abstraction to simplify usage
- [x] `GraphUI` Support
  - [x] Basic Graph
  - [ ] `TTF` Font
  - [ ] `FFMpeg` video playback
  - [ ] `GraphUI` Scenegraph
- [ ] Replace `SDL2` with `SDL3`

## API Documentation
[C++ API](https://jausoft.com/projects/gamp/build/documentation/cpp/html/index.html) documentation,
with [topics](https://jausoft.com/projects/gamp/build/documentation/cpp/html/topics.html):

* [Gamp](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp.html)
  * [Windowing Toolkit](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__WT.html)
  * [Graph](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__Graph.html)
  * [GL Rendering](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__GL.html)
  * [GL Data](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__GLData.html)
  * [GL Shader](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__GLSL.html)
  * [GL Implementation Details](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Gamp__GLImpl.html)
* jaulib (standalone [topics](https://jausoft.com/projects/jaulib/build/documentation/cpp/html/topics.html)), excerpts:
  * [Data Structures](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__DataStructs.html)
  * [File Utilities](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__FileUtils.html)
  * [Fraction Arithmetic and Time](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Fractions.html)
  * [Function Wrapper](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__FunctionWrap.html)
  * [IO Utilities](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__IOUtils.html)
  * [Math](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Math.html)
    * [Integer types and arithmetic](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Integer.html)
    * [Float types and arithmetic](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__Floats.html)
    * [Constant Time (CT) Operations](https://jausoft.com/projects/gamp/build/documentation/cpp/html/group__ConstantTime.html)

## Supported Platforms
- C++20 or better, see [jaulib C++ Minimum Requirements](https://jausoft.com/cgit/jaulib.git/about/README.md#cpp_min_req).
- [SDL2 library](https://www.libsdl.org/) is supported
- [emscripten](https://emscripten.org/) for [WebAssembly](https://webassembly.org/) (*optional*)

### Build Dependencies
- CMake >= 3.21 (2021-07-14)
- C++ compiler
  - gcc >= 11 (C++20), recommended >= 12.2.0
  - clang >= 13 (C++20), recommended >= 18.1.6
- Optional for `lint` validation
  - clang-tidy >= 18.1.6
- Optional for `eclipse` and `vscodium` integration
  - clangd >= 18.1.6
  - clang-tools >= 18.1.6
  - clang-format >= 18.1.6
- Optional
  - libunwind8 >= 1.2.1
  - libcurl4 >= 7.74 (tested, lower may work)
- [jaulib](https://jausoft.com/cgit/jaulib.git/about/) *submodule*
- [Typecast2](https://jausoft.com/cgit/typecast2.git/about/) *submodule*
- [SDL2 library](https://www.libsdl.org/) is supported
- [emscripten](https://emscripten.org/) for [WebAssembly](https://webassembly.org/) (*optional*)

#### Install on Debian or Ubuntu

Installing build dependencies for Debian >= 12 and Ubuntu >= 22:

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~{.sh}
apt install git
apt install build-essential g++ gcc libc-dev libpthread-stubs0-dev
apt install clang-18 clang-tidy-18 clangd-18 clang-tools-18 clang-format-18
apt install libunwind8 libunwind-dev
apt install cmake cmake-extras extra-cmake-modules pkg-config
apt install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-mixer-dev
apt install doxygen graphviz
apt install emscripten
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

If using optional clang toolchain,
perhaps change the clang version-suffix of above clang install line to the appropriate version.

After complete clang installation, you might want to setup the latest version as your default.
For Debian you can use this [clang alternatives setup script](https://jausoft.com/cgit/jaulib.git/tree/scripts/setup_clang_alternatives.sh).

### Build Procedure

#### Build preparations

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~{.sh}
git clone --recurse-submodules git://jausoft.com/srv/scm/gamp.git
cd gamp
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

<a name="cmake_presets_optional"></a>

#### CMake Build via Presets
Analog to [jaulib CMake build presets](https://jausoft.com/cgit/jaulib.git/about/README.md#cmake_presets_optional) ...

Following debug presets are defined in `CMakePresets.json`
- `debug`
  - default generator
  - default compiler
  - C++20
  - debug enabled
  - disabled `clang-tidy`
- `debug-gcc`
  - inherits from `debug`
  - compiler: `gcc`
  - disabled `clang-tidy`
- `debug-clang`
  - inherits from `debug`
  - compiler: `clang`
  - enabled `clang-tidy`
- `release`
  - inherits from `debug`
  - debug disabled
  - disabled `clang-tidy`
- `release-gcc`
  - compiler: `gcc`
  - disabled `clang-tidy`
- `release-clang`
  - compiler: `clang`
  - enabled `clang-tidy`
- `release-wasm`
  - compiler: `clang / emscripten`
  - disabled `clang-tidy`
  - needs to be run by `emcmake`
- `release-ftlc`
  - compiler: `ftlc`, built from the submodule
  - compiles and links each example in one pass, together with the library's sources; `-DGAMP_EXAMPLES_ONE_PASS=OFF` for object files
  - to be run by `scripts/build-preset.sh`, which builds the compiler first
  - makes each example a web page as well, in `build/release-ftlc/web`: WebAssembly by `ftlc` in one pass, without `emscripten` or `clang`.
    To see them run `python3 -m http.server` there. `web/` is what gamp needs of SDL2 and OpenGL ES in a page; `-DGAMP_EXAMPLES_WEB=OFF`
    leaves them out
  - on a Core i7-5600U `NewYear2027` with all of gamp takes `ftlc` 2.1 seconds and `gcc` 84, and as a web page 1.9 and `emscripten` 116,
    each at `-O3`, without `ccache`, and the latter two with 4 jobs
  - an addition for quick changes: `gcc`, `clang` and `emscripten` stay the reference, and are to be used for releases
- `release-ftlc-arm64`
  - inherits from `release-ftlc`
  - cross-builds the library and all examples for arm64 Linux, without tests
  - run `scripts/build-preset.sh release-ftlc-arm64`, the result is in `dist/release-ftlc-linux-arm64-gcc`
  - needs no arm64 packages here; the arm64 machine needs `libsdl2-2.0-0`, `libgles2` and `libgl1`

### A greeting for 2027
The example `NewYear2027` tells what gamp stands for and whom it comes from, and then is a lotus on a pond at night, to breathe with,
and 2027 fireflies. The breath and the music, which is made as it goes, begin fast and become slow, and there is more life in it each
time the story begins again.
- `D` lets a drop fall, whose wave shows the triangles and formulas behind the picture
- `T` flies through a tunnel of letters, each ring twice as large as the next and as sharp, until it opens to valleys and hills about
  the lake, where its words can be read
- `H` starts a tour: the history of gamp, how curves are drawn and shaded in 3D, and FTLC, the Faster Than Light Compiler,
  compiling formulas for the lights
- its history has bubbles with pictures of the time. `V`, or a click, plays the film of a talk or runs a program of gamp in a page; elsewhere it opens
  a browser. [Who is named, and where all that is from](doc/NewYear2027-references.md)
- in the last hour of the year, by the clock and time zone of the computer or of whoever visits the page, it counts down, and then there are
  fireworks for an hour. `-newyear 20` tries it, as if it were 20 seconds until then, and `?-newyear&20` in a page
- `M`, or the button that is there at the beginning and when the mouse moves, turns the sound off and on. All keys that are shown can be
  clicked as well
- `G` rolls the names of all who are to be thanked, and the free licenses of what they made, and animals, birds and greater beings come
  to be greeted
- it finds out how much detail the computer and its memory have room for; `-detail 1` to `-detail 6` hold it
- run `build/release-ftlc/examples/NewYear2027`, or that of `gcc` or `clang`; `-flow FILE` takes a formula of yours, and compiles it whenever the file is saved; `-nointro` begins at the pond, `-quiet` is without music
- for the web: `cmake --build --preset release-ftlc --target NewYear2027-web`, and then `python3 -m http.server` in `build/release-ftlc/web`
  and `NewYear2027.html`. Or with `emscripten`: `emcmake cmake --preset release-wasm`, and the target `NewYear2027` of that preset. That of
  Debian and Ubuntu wants a cache that it may write to: a copy of `/usr/share/emscripten/cache`, named by `EM_CACHE`, and `EM_FROZEN_CACHE=0`
- the same for OpenJFX, where the formula is typed in: `java --enable-native-access=ALL-UNNAMED -cp javafx-gamp.jar:test Main NewYear`
  in `dist/openjfx-ftlc`, which the build target `openjfx-ftlc` makes

### A presentation of the stack
The example `TechStack` tells what becomes of the layers below a program with a window: by gamp, by FTLC, by OpenJFX on gamp, and by FTLC's
plugin for OpenJDK, step by step until only gamp is left. It is drawn by gamp, and its pages do what they tell of: a letter to come close to,
an umbrella to fold, compilers that race at the speed that was measured, and formulas that FTLC compiles while the picture moves. Animals
help, and say something if they are poked.
- left and right, a click, a swipe or the dots below turn the pages; up, down and the wheel change what a page shows, and space does what its
  blue line says; `A`, or `-auto`, goes on by itself, `F` takes the whole display, and Escape ends it
- `1` is casual, `2` is advanced, and `3` is for experts, with the real plumbing of the running program; so is `-level N`
- run `build/release-ftlc/examples/TechStack`; `-page N` begins at that page
- for the web: `cmake --build --preset release-ftlc --target TechStack-web`, then `python3 -m http.server` in `build/release-ftlc/web`, and
  `TechStack.html`, or `TechStack.html?-page&9&-level&3`. There FTLC itself is in the page: it compiles itself to WebAssembly for that, which takes
  a minute and 1.5 GB of memory. `web/ftlc_compiler.js` runs it in a worker, and other pages can use it, too
- `examples/Umbrella.cpp` is the small program of its page "One source, told again": the same as `resources/demos/source/Umbrella.java`, which is
  for OpenJFX, in C++ with only gamp
- [where its numbers and pictures are from](doc/TechStack.md)

### A system that is one program
`scripts/build-system-image.sh` makes a system for x86-64 computers with nothing but a kernel, a small program that it starts first, and one of the
examples, `TechStack` if none is named. The result is in `dist/system-image`:
- `run.sh` starts it in a window, in a virtual machine: needs `qemu-system-x86`
- `BOOTX64.EFI` is the same as one file of 44 MB for a real computer: copy it to `EFI/BOOT/BOOTX64.EFI` on a USB stick with a FAT file system, and start
  from that. It is for graphics by Intel, and Secure Boot has to be off. All is in memory: no disk is used. It was tested with the UEFI
  firmware of a virtual machine, and not yet on a real computer
- the computer is turned off when the program ends; there is no sound yet
- the parts are in `system-image`. Whoever gives such an image to others has to offer the source of the kernel, and gives the licenses along

### Without X11 or Wayland
On a Linux console `gamp` uses the whole display, with keyboard, mouse, touchpad and touchscreen.
- log in on the console and start the program there: systemd's `logind` then grants the input devices, which otherwise only root and the group `input` may use
- `Control-Alt-Backspace` closes the program, as `Control-C` does not reach the terminal meanwhile
- `Control-Alt-F1` to `Control-Alt-F12` switch to another console; the program goes on without being seen, at up to 20 frames per second
- `GAMP_POINTER=hidden` in the environment, or `gamp::set_pointer_visible(false)`, hides the mouse pointer, e.g. for a touchscreen; for OpenJFX `-Dgamp.pointer=false`
- `GAMP_CONSOLE_DEBUG=1` tells which devices are used and what they report; the example `Input01` prints the events

The build target `openjdk-ftlc` builds all of OpenJDK 25 with the `ftlc` submodule in the place of `gcc`: the VM, the native
libraries, the launchers and the Java classes. The VM has `ftlc`'s code generator in it, and uses it as a JIT compiler for
methods that compute.
- run `cmake --build --preset release-ftlc --target openjdk-ftlc`, or `scripts/build-openjdk-ftlc.sh`
- the result is in `dist/openjdk-ftlc-linux-amd64/jdk`; `java -XX:+PrintFtlc` tells what `ftlc` compiles
- for x86-64 Linux; needs a JDK 25 (`openjdk-25-jdk`), `make`, `autoconf`, `zip`, `unzip`, `libasound2-dev`, `libcups2-dev`,
  `libfontconfig-dev`, `libx11-dev`, `libxext-dev`, `libxrender-dev`, `libxrandr-dev`, `libxtst-dev`, `libxt-dev`, `libxi-dev`,
  `zlib1g-dev`, 4 GB of memory and about 3 GB of disk
- arguments of the script are for OpenJDK's `configure`: `--enable-headless-only` needs fewer packages
- the VM has the C1 compiler and all garbage collectors, but not C2, Flight Recorder or class data archives

The build target `openjfx-ftlc` builds OpenJFX 25 on `gamp`: its window, input and text drawn by NURBS curves, with all native
code compiled by the `ftlc` submodule. The result is one jar for the class path of a Java 25 application.
- run `cmake --build --preset release-ftlc --target openjfx-ftlc`, or `scripts/build-openjfx-ftlc.sh`
- the result is `dist/openjfx-ftlc/javafx-gamp.jar`, with the native libraries for x86-64 and arm64 Linux; its `README.md` tells how to use it
- target `openjfx-ftlc-arm64`, or `--arch aarch64`, cross-compiles for arm64 only, such as a Raspberry Pi 3B+, into
  `dist/openjfx-ftlc-linux-arm64`; `-DGAMP_OPENJFX_ARCH=amd64`, `aarch64` or `all` chooses for `openjfx-ftlc`
- `-DGAMP_OPENJFX_ARM64_COMPILER=ON`, or `--compiler`, adds `ftlc` as an arm64 program, to compile with on the arm64 computer
- `scripts/build-openjfx-ftlc.sh natives jar` does only the native code again, in seconds
- OpenJFX applications can be compiled ahead of time by `ftlc`'s java plugin, without a JVM: to a program by `tools/gamp/aot/build.sh` in OpenJFX's
  source, and to a web page by `tools/gamp/aot/web.sh`, which uses `web/` and `scripts/bootstrap-ftlc-wasm.sh --java` of `gamp`
- on x86-64 Linux; needs a JDK 25 and for Gradle one of 17 to 24 (`openjdk-25-jdk`, `openjdk-21-jdk`), `pkg-config`, `libgtk-3-dev`, `libxtst-dev`,
  `libpango1.0-dev`, `libfreetype-dev`, `libsdl2-dev`, `libgles-dev`, `libegl-dev`, `libgl-dev`, `libx11-dev`; no arm64 packages
- the arm64 computer needs Java 25, `libsdl2-2.0-0`, `libgles2`, `libegl1`, `libgbm1`, `libgl1-mesa-dri` and `libpangoft2-1.0-0`

Kick-off the workflow by e.g. using preset `release-gcc` to configure, build, test, install and building documentation.
You may skip `install` and `doc` by dropping it from `--target`.

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~{.sh}
cmake --preset release-gcc
cmake --build --preset release-gcc --parallel
cmake --build --preset release-gcc --target test install doc
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

You may utilize `scripts/build-preset.sh` for an initial build, install and test workflow.

<a name="cmake_presets_hardcoded"></a>

#### CMake Build via Hardcoded Presets
Analog to [jaulib CMake hardcoded presets](https://jausoft.com/cgit/jaulib.git/about/README.md#cmake_presets_hardcoded) ...

Besides above `CMakePresets.json` presets,
`JaulibSetup.cmake` contains hardcoded presets for *undefined variables* if
- `CMAKE_INSTALL_PREFIX` and `CMAKE_CXX_CLANG_TIDY` cmake variables are unset, or
- `JAU_CMAKE_ENFORCE_PRESETS` cmake- or environment-variable is set to `TRUE` or `ON`

The hardcoded presets resemble `debug-clang` [presets](README.md#cmake_presets_optional).

Kick-off the workflow to configure, build, test, install and building documentation.
You may skip `install` and `doc` by dropping it from `--target`.

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~{.sh}
rm -rf build/default
cmake -B build/default
cmake --build build/default --parallel
cmake --build build/default --target test install doc
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The install target of the last command will create the include/ and lib/ directories with a copy of
the headers and library objects respectively in your dist location.

#### CMake Variables
Our cmake configure has a number of options, *cmake-gui* or *ccmake* can show
you all the options. The interesting ones are detailed below:

See [jaulib CMake variables](https://jausoft.com/cgit/jaulib.git/about/README.md#cmake_variables) for details.

<a name="unit_testing"></a>

### JogAmp on gamp
`ports/newt` has a driver for NEWT, JogAmp's window toolkit, whose windows and events are gamp's, and `scripts/build-jogamp-ftlc.sh` builds GlueGen, JOGL and
NEWT with the `ftlc` submodule. Their tests are a thorough check of both: see [its README](ports/newt/README.md).

### Unit Testing
*TBD*

## Build Status
*Will be updated*

## IDE Integration

### Eclipse
Tested Eclipse 2024-03 (4.31).

IDE integration configuration files are provided for
- [Eclipse](https://download.eclipse.org/eclipse/downloads/) with extensions
  - [CDT](https://github.com/eclipse-cdt/) or [CDT @ eclipse.org](https://projects.eclipse.org/projects/tools.cdt)
  - [CDT-LSP](https://github.com/eclipse-cdt/cdt-lsp) *recommended*
    - Should work with clang toolchain >= 16
    - Utilizes clangd, clang-tidy and clang-format to support C++20 and above
    - Add to available software site: `https://download.eclipse.org/tools/cdt/releases/cdt-lsp-latest`
    - Install `C/C++ LSP Support` in the `Eclipse CDT LSP Category`
  - `CMake Support`, install `C/C++ CMake Build Support` with ID `org.eclipse.cdt.cmake.feature.group`
    - Usable via via [Hardcoded CMake Presets](README.md#cmake_presets_hardcoded) with `debug-clang`

The [Hardcoded CMake Presets](README.md#cmake_presets_hardcoded) will
use `build/default` as the default build folder with debug enabled.

Make sure to set the environment variable `CMAKE_BUILD_PARALLEL_LEVEL`
to a suitable high number, best to your CPU core count.
This will enable parallel build with the IDE.

You can import the project to your workspace via `File . Import...` and `Existing Projects into Workspace` menu item.

For Eclipse one might need to adjust some setting in the `.project` and `.cproject` (CDT)
via Eclipse settings UI, but it should just work out of the box.

Otherwise recreate the Eclipse project by
- delete `.project` and `.cproject`
- `File . New . C/C++ Project` and `Empty or Existing CMake Project` while using this project folder.

### VSCodium or VS Code

IDE integration configuration files are provided for
- [VSCodium](https://vscodium.com/) or [VS Code](https://code.visualstudio.com/) with extensions
  - [vscode-clangd](https://github.com/clangd/vscode-clangd)
  - [twxs.cmake](https://github.com/twxs/vs.language.cmake)
  - [ms-vscode.cmake-tools](https://github.com/microsoft/vscode-cmake-tools)
  - [notskm.clang-tidy](https://github.com/notskm/vscode-clang-tidy)
  - [cschlosser.doxdocgen](https://github.com/cschlosser/doxdocgen)
  - [jerrygoyal.shortcut-menu-bar](https://github.com/GorvGoyl/Shortcut-Menu-Bar-VSCode-Extension)

For VSCodium one might copy the [example root-workspace file](.vscode/gamp.code-workspace_example)
to the parent folder of this project (*note the filename change*) and adjust the `path` to your filesystem.

~~~~~~~~~~~~~
cp .vscode/gamp.code-workspace_example ../gamp.code-workspace
vi ../gamp.code-workspace
~~~~~~~~~~~~~

Then you can open it via `File . Open Workspace from File...` menu item.
- All listed extensions are referenced in this workspace file to be installed via the IDE
- Select one of the [CMake Presets](README.md#cmake_presets_optional) for
  - Configuration
  - Build
  - Test

## Support & Sponsorship
*Gamp* is lead by [Gothel Software](https://jausoft.com/).

If you like to utilize *Gamp* in a commercial setting,
please contact [Gothel Software](https://jausoft.com/) to setup a potential support contract
or *just* help to fund the ongoing effort.

## Common issues
*Bugtracker etc to be setup at a later stage*.

## Changes

See [Changes](CHANGES.md).

