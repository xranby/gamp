#! /bin/sh
#
# Builds the ftlc submodule's compiler, once, and leaves it at ftlc/build/bin/ftlc for the
# release-ftlc preset to use. A later build finds it there and does nothing.
#
# ftlc compiles itself, so the only thing a C++ compiler is needed for is the first one:
#
#   g++ -O0  ->  stage0   a working compiler, unoptimized and slow
#   stage0   ->  stage1   the compiler the build uses, optimized by stage0
#
# docs/build.md goes further for a release, recording a cache of precompiled runtime code and
# building twice more to a fixpoint. stage1 is a working compiler and is what this stops at.
#
# FTLC_MARCH picks the CPU stage1 is built to run on, see ftlc-march.sh.

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
ftlcdir=$rootdir/ftlc
out=$ftlcdir/build/bin/ftlc
stamp=$out.march

. $sdir/ftlc-march.sh

if [ ! -f $ftlcdir/src/unity.cpp ] ; then
    echo "ERROR: $ftlcdir has no sources."
    echo "       The ftlc submodule is not checked out. From $rootdir:"
    echo "         git submodule update --init --recursive"
    exit 1
fi

# Up to date if the compiler is newer than every source it is built from, was built for the same
# CPU, and starts on this one.
if [ -x $out ] && [ "`cat $stamp 2>/dev/null`" != "$FTLC_MARCH" ] ; then
    echo "bootstrap-ftlc: $out was built for another CPU, building again for ${FTLC_MARCH:-the default}"
elif [ -x $out ] && ! $out --version >/dev/null 2>&1 ; then
    echo "bootstrap-ftlc: $out does not run on this CPU, building again"
elif [ -x $out ] ; then
    newer=`find $ftlcdir/src -newer $out -print -quit 2>/dev/null`
    if [ -z "$newer" ] ; then
        echo "bootstrap-ftlc: $out is up to date ($($out --version 2>&1 | head -1))"
        exit 0
    fi
    echo "bootstrap-ftlc: $ftlcdir/src is newer than $out, building again"
fi

CXX=${CXX_BOOTSTRAP:-g++}
if ! $CXX --version >/dev/null 2>&1 ; then
    echo "ERROR: no $CXX to build the first compiler with. GCC 14 or later, or set CXX_BOOTSTRAP."
    exit 1
fi

cd $ftlcdir
mkdir -p build/gen build/bin

echo "bootstrap-ftlc: $($CXX --version | head -1)"
echo "bootstrap-ftlc: [1/4] mkembed"
$CXX -std=c++23 -O0 -w src/tools/mkembed.cpp -o build/mkembed
./build/mkembed src build/gen

echo "bootstrap-ftlc: [2/4] mkimage"
$CXX -std=c++23 -O0 -w -Isrc -Ibuild/gen src/tools/mkimage.cpp -o build/mkimage
./build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp

# The one slow step. -O0 keeps it inside about 5 GB; -O1 wants more than a 7 GB machine has. Any
# ftlc that starts here can do stage0's job, so skip it when there is one; remove build/bin/ftlc and
# build/stage0 to begin from $CXX again.
if $out --version >/dev/null 2>&1 ; then
    stage0=$out
    echo "bootstrap-ftlc: [3/4] stage0 not needed, using the ftlc already built"
elif [ -x build/stage0 ] && [ -z "`find src -newer build/stage0 -print -quit`" ] ; then
    stage0=build/stage0
    echo "bootstrap-ftlc: [3/4] stage0 is up to date"
else
    stage0=build/stage0
    echo "bootstrap-ftlc: [3/4] stage0, with $CXX -- a few minutes, and the memory-hungry step"
    $CXX -std=c++23 -O0 -w -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage0
fi

echo "bootstrap-ftlc: [4/4] stage1, with stage0, for ${FTLC_MARCH:-the default CPU}"
$stage0 -std=c++23 -O3 -w ${FTLC_MARCH:+-march=$FTLC_MARCH} -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage1

rm -f $stamp
cp build/stage1 $out
echo "$FTLC_MARCH" > $stamp
echo "bootstrap-ftlc: $out ready ($($out --version 2>&1 | head -1))"
