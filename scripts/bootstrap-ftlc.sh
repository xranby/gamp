#! /bin/sh
#
# Builds the ftlc submodule's compiler, once, and leaves it at ftlc/build/bin/ftlc for the
# release-ftlc preset to use. A later build finds it there and does nothing.
#
# ftlc compiles itself, so any ftlc that works here builds it: the one from an earlier build, or one
# on the PATH. Only where there is none, or it fails, is a C++ compiler needed for the first one:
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

cd $ftlcdir
mkdir -p build/gen build/bin
march=${FTLC_MARCH:+-march=$FTLC_MARCH}
# ftlc is written for a signed char, which arm64 Linux does not have by itself.
[ "`uname -m`" = aarch64 ] && march="$march -fsigned-char"

# Whether $1 is an ftlc that can build here: not only starts, but compiles a program that runs.
works() {
    [ -x "$1" ] && "$1" --version 2>/dev/null | grep -q '^ftlc ' || return 1
    echo '#include <string>
          int main(int argc, char**) { return std::to_string(argc) == "1" ? 0 : 1; }' > build/try.cpp
    rm -f build/try
    "$1" -std=c++23 $march build/try.cpp -o build/try >/dev/null 2>&1 && ./build/try
}

# The two tools that generate sources, built with the command given.
tools() {
    echo "bootstrap-ftlc: mkembed" &&
    "$@" -std=c++23 -w src/tools/mkembed.cpp -o build/mkembed &&
    ./build/mkembed src build/gen &&
    echo "bootstrap-ftlc: mkimage" &&
    "$@" -std=c++23 -w -Isrc -Ibuild/gen src/tools/mkimage.cpp -o build/mkimage &&
    ./build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
}

# The compiler the build uses, built with the ftlc given.
stage1() {
    echo "bootstrap-ftlc: stage1, for ${FTLC_MARCH:-the default CPU}" &&
    rm -f build/stage1 &&
    "$1" -std=c++23 -O3 -w $march -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage1 &&
    works build/stage1
}

install() {
    rm -f $stamp
    cp build/stage1 $out
    echo "$FTLC_MARCH" > $stamp
    echo "bootstrap-ftlc: $out ready ($($out --version 2>&1 | head -1))"
    exit 0
}

for ftlc in $out "`command -v ftlc || true`" build/stage0 ; do
    works "$ftlc" || continue
    echo "bootstrap-ftlc: building with $ftlc ($("$ftlc" --version 2>&1 | head -1))"
    if tools "$ftlc" $march && stage1 "$ftlc" ; then
        install
    fi
    echo "bootstrap-ftlc: $ftlc could not build it"
done

CXX=${CXX_BOOTSTRAP:-g++}
if ! $CXX --version >/dev/null 2>&1 ; then
    echo "ERROR: no working ftlc and no $CXX to build the first compiler with."
    echo "       Install ftlc, or GCC 14 or later, or set CXX_BOOTSTRAP."
    exit 1
fi

echo "bootstrap-ftlc: building with $CXX ($($CXX --version | head -1))"
tools $CXX -O0 $march

# The one slow step. -O0 keeps it inside about 5 GB; -O1 wants more than a 7 GB machine has.
echo "bootstrap-ftlc: stage0, with $CXX -- a few minutes, and the memory-hungry step"
$CXX -std=c++23 -O0 -w $march -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage0
if stage1 build/stage0 ; then
    install
fi
echo "ERROR: could not build ftlc for ${FTLC_MARCH:-the default CPU}"
exit 1
