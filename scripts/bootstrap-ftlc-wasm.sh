#! /bin/sh
#
# Builds the ftlc that compiles to WebAssembly and runs here, and leaves it at ftlc/build/cross/wasm32/ftlc.
# The release-ftlc preset does this, for the examples as web pages. A later build finds it there and does nothing. Needs the compiler
# bootstrap-ftlc.sh builds. Neither Emscripten nor clang takes part.
#
#   bootstrap-ftlc-wasm.sh --java    also one with ftlc's java plugin, at ftlc/build/cross/wasm32/ftlc-java

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
ftlcdir=$rootdir/ftlc
ftlc=$ftlcdir/build/bin/ftlc
crossdir=$ftlcdir/build/cross/wasm32
out=$crossdir/ftlc
plugin=
if [ "$1" = --java ] ; then
    plugin=java
    out=$crossdir/ftlc-java
fi

. $sdir/ftlc-march.sh

if [ ! -x $ftlc ] ; then
    echo "ERROR: no $ftlc, run $sdir/bootstrap-ftlc.sh first"
    exit 1
fi

# Up to date if newer than its sources and than the compiler that builds it.
if [ -x $out ] && [ -z "`find $ftlcdir/src ${plugin:+$ftlcdir/plugins/java} $ftlc -newer $out -print -quit`" ] ; then
    echo "bootstrap-ftlc-wasm: $out is up to date ($($out --version 2>&1 | head -1))"
    exit 0
fi

echo "bootstrap-ftlc-wasm: building $out"
mkdir -p $crossdir/gen
cd $ftlcdir
# The compiler runs here, so it gets this machine's -march. What it compiles does not.
march=${FTLC_MARCH:+-march=$FTLC_MARCH}
target="-DFTL_ARCH_WASM32 -DFTL_OS_WASI"
gen=$crossdir/gen
rm -f $out
$ftlc -std=c++23 -w $march src/tools/mkembed.cpp -o $crossdir/mkembed
$crossdir/mkembed src $gen wasm32-wasi
$ftlc -std=c++23 -w $march $target -Isrc -I$gen src/tools/mkimage.cpp -o $crossdir/mkimage
$crossdir/mkimage $gen/libimage.bin $gen/libimage_embed.cpp
plugins=
if [ -n "$plugin" ] ; then
    mkdir -p $gen/plugins
    echo '#include "java/java.cpp"' >$gen/plugins/ftlc_plugins.inc
    plugins="-DFTLC_PLUGINS -I$gen/plugins -Iplugins"
fi
$ftlc -std=c++23 -O3 -w $march $target $plugins -Isrc -I$gen src/unity.cpp -static -o $out.new
mv $out.new $out
echo "bootstrap-ftlc-wasm: $out ready ($($out --version 2>&1 | head -1))"
