#! /bin/sh
#
# Builds the ftlc that compiles to WebAssembly and runs here, and leaves it at ftlc/build/cross/wasm32/ftlc.
# The release-ftlc preset does this, for the examples as web pages. A later build finds it there and does nothing. Needs the compiler
# bootstrap-ftlc.sh builds. Neither Emscripten nor clang takes part.

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
ftlcdir=$rootdir/ftlc
ftlc=$ftlcdir/build/bin/ftlc
crossdir=$ftlcdir/build/cross/wasm32
out=$crossdir/ftlc

. $sdir/ftlc-march.sh

if [ ! -x $ftlc ] ; then
    echo "ERROR: no $ftlc, run $sdir/bootstrap-ftlc.sh first"
    exit 1
fi

# Up to date if newer than its sources and than the compiler that builds it.
if [ -x $out ] && [ -z "`find $ftlcdir/src $ftlc -newer $out -print -quit`" ] ; then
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
$ftlc -std=c++23 -O3 -w $march $target -Isrc -I$gen src/unity.cpp -static -o $crossdir/ftlc.new
mv $crossdir/ftlc.new $out
echo "bootstrap-ftlc-wasm: $out ready ($($out --version 2>&1 | head -1))"
