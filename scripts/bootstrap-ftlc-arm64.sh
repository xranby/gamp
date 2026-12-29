#! /bin/sh
#
# Builds the ftlc that compiles for arm64 Linux and runs here, for the release-ftlc-arm64 preset, and
# leaves it at ftlc/build/cross/arm64/ftlc. A later build finds it there and does nothing. Needs the
# compiler bootstrap-ftlc.sh builds.
#
# The examples load SDL2 and GLESv2, and to link them ftlc reads those libraries' names and symbols. An
# arm64 library found in the system is used. Where there is none, this machine's own is copied to
# ftlc/build/cross/arm64/lib and marked as arm64: enough to link with, since both have the same names,
# but not to run. The machine that runs the examples needs the real ones.

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
ftlcdir=$rootdir/ftlc
ftlc=$ftlcdir/build/bin/ftlc
crossdir=$ftlcdir/build/cross/arm64
out=$crossdir/ftlc

. $sdir/ftlc-march.sh

if [ ! -x $ftlc ] ; then
    echo "ERROR: no $ftlc, run $sdir/bootstrap-ftlc.sh first"
    exit 1
fi

mkdir -p $crossdir/gen $crossdir/lib

# Up to date if newer than its sources and than the compiler that builds it.
if [ -x $out ] && [ -z "`find $ftlcdir/src $ftlc -newer $out -print -quit`" ] ; then
    echo "bootstrap-ftlc-arm64: $out is up to date ($($out --version 2>&1 | head -1))"
else
    echo "bootstrap-ftlc-arm64: building $out"
    cd $ftlcdir
    # The compiler runs here, so it gets this machine's -march. What it compiles does not.
    march=${FTLC_MARCH:+-march=$FTLC_MARCH}
    target="-DFTL_ARCH_A64 -DFTL_OS_LINUX"
    gen=$crossdir/gen
    rm -f $out
    $ftlc -std=c++23 -w $march src/tools/mkembed.cpp -o $crossdir/mkembed
    $crossdir/mkembed src $gen a64-linux
    $ftlc -std=c++23 -w $march $target -Isrc -I$gen src/tools/mkimage.cpp -o $crossdir/mkimage
    $crossdir/mkimage $gen/libimage.bin $gen/libimage_embed.cpp
    $ftlc -std=c++23 -O3 -w $march $target -Isrc -I$gen src/unity.cpp -static -o $crossdir/ftlc.new
    mv $crossdir/ftlc.new $out
    echo "bootstrap-ftlc-arm64: $out ready ($($out --version 2>&1 | head -1))"
fi

for name in SDL2 GLESv2 ; do
    lib=lib$name.so
    rm -f $crossdir/lib/$lib
    for dir in /usr/lib/aarch64-linux-gnu /usr/local/lib/aarch64-linux-gnu ; do
        if [ -e $dir/$lib ] ; then
            ln -s $dir/$lib $crossdir/lib/$lib
            echo "bootstrap-ftlc-arm64: $lib from $dir"
            break
        fi
    done
    [ -e $crossdir/lib/$lib ] && continue
    for dir in /usr/local/lib /usr/lib/`uname -m`-linux-gnu /usr/lib64 /usr/lib ; do
        if [ -e $dir/$lib ] ; then
            cp -L $dir/$lib $crossdir/lib/$lib
            chmod u+w $crossdir/lib/$lib
            # e_machine, at offset 18 of the ELF header: EM_AARCH64, 183
            printf '\267\000' | dd of=$crossdir/lib/$lib bs=1 seek=18 conv=notrunc 2>/dev/null
            echo "bootstrap-ftlc-arm64: no arm64 $lib here, linking with the names in $dir/$lib"
            break
        fi
    done
    if [ ! -e $crossdir/lib/$lib ] ; then
        echo "ERROR: no $lib, for arm64 or this machine. Install its development package."
        exit 1
    fi
done
