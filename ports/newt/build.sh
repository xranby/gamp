#! /bin/sh
#
# Builds NEWT's driver on gamp: newt-gamp.jar, and libnewt_gamp.so compiled by ftlc, in DIR (default: build here).
#
#   JOGAMP   the folder with JogAmp's jars: gluegen-rt.jar and jogl-all.jar
#   FTLC     the compiler                      (default: that of gamp's submodule)
#   GAMP_LIB gamp's library and that of glutess2 (default: build/release-ftlc)
#
#   java -Dnewt.driver=jogamp.newt.driver.gamp -Djava.library.path=DIR -cp newt-gamp.jar:gluegen-rt.jar:jogl-all.jar ...
set -e
here=$(dirname "$(readlink -f "$0")") gamp=$(readlink -f "$(dirname "$(readlink -f "$0")")/../..")
out=${1:-$here/build} ftlc=${FTLC:-$gamp/ftlc/build/bin/ftlc} lib=${GAMP_LIB:-$gamp/build/release-ftlc}
: "${JOGAMP:?names the folder with gluegen-rt.jar and jogl-all.jar}"
jdk=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}
mkdir -p "$out/classes"
"$jdk/bin/javac" -nowarn --release 8 -Xlint:-options -cp "$JOGAMP/gluegen-rt.jar:$JOGAMP/jogl-all.jar" -d "$out/classes" "$here"/jogamp/newt/driver/gamp/*.java
"$jdk/bin/jar" cf "$out/newt-gamp.jar" -C "$out/classes" jogamp
sdl=$(for x in /usr/include/*-linux-gnu; do [ ! -d "$x/SDL2" ] || echo "-idirafter $x"; done)
# shellcheck disable=SC2086
"$ftlc" -O2 -w -shared -std=c++23 -I"$jdk/include" -I"$jdk/include/linux" -I"$gamp/include" -I"$gamp/jaulib/include" -idirafter /usr/include/SDL2 -idirafter /usr/include $sdl \
    "$here/newt_gamp.cpp" "$lib/src/libgamp_gl.a" "$(find "$lib" -name libglutess2.a | head -1)" -lSDL2 -lGLESv2 -o "$out/libnewt_gamp.so"
ls -l "$out/newt-gamp.jar" "$out/libnewt_gamp.so" | awk '{ print $5, $NF }'
