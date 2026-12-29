#! /bin/sh
#
# Builds OpenJDK 25 with the ftlc submodule's compiler: the java launcher, the VM and java.base's native
# libraries. The VM has ftlc in it and uses it as a JIT compiler. The build target openjdk-ftlc runs this.
#
# The result is dist/openjdk-ftlc-linux-amd64/jdk, for x86-64 Linux. Its Java classes and other libraries come
# from the installed JDK 25, which has to be of the same version as the source.
#
#   BOOT_JDK     that JDK                          (default: what javac is from, or one in /usr/lib/jvm)
#   OPENJDK_DIR  a checkout of the source to use   (default: build/openjdk, fetched if it is not there)
#   JOBS         how many libraries to compile at once

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`

url=https://github.com/xranby/jdk
branch=jdk25-ftlc
revision=86caedeaf0cb808d88a9592b47caf28adc18e0a9

if [ "`uname -sm`" != "Linux x86_64" ] ; then
    echo "ERROR: openjdk-ftlc builds for x86-64 Linux, there"
    exit 1
fi

if [ -z "$BOOT_JDK" ] ; then
    javac=`command -v javac || true`
    for jdk in ${javac:+$(dirname $(dirname $(readlink -f $javac)))} /usr/lib/jvm/* ; do
        if [ -x $jdk/bin/javac ] && $jdk/bin/javac -version 2>&1 | grep -q '^javac 25\.' ; then
            BOOT_JDK=$jdk
            break
        fi
    done
    if [ -z "$BOOT_JDK" ] ; then
        echo "ERROR: no JDK 25 found: install openjdk-25-jdk, or set BOOT_JDK"
        exit 1
    fi
fi
export BOOT_JDK
echo "build-openjdk-ftlc: with the classes of $BOOT_JDK"

$sdir/bootstrap-ftlc.sh

if [ -n "$OPENJDK_DIR" ] ; then
    src=$OPENJDK_DIR
else
    src=$rootdir/build/openjdk
    if [ ! -d $src/.git ] ; then
        echo "build-openjdk-ftlc: fetching $branch of $url, about 200 MB, into $src"
        git init -q $src
        git -C $src remote add origin $url
    fi
    if [ "`git -C $src rev-parse -q --verify HEAD 2>/dev/null`" != "$revision" ] ; then
        git -C $src fetch -q --depth 1 origin $revision
        git -C $src checkout -q $revision
    fi
fi

# ftlc's optimizer and code generator as a library, for the VM.
ftlc=$rootdir/ftlc/build/bin/ftlc
jit=$rootdir/ftlc/build/libftlcjit.so
if [ ! -f $jit ] || [ $ftlc -nt $jit ] ; then
    echo "build-openjdk-ftlc: libftlcjit.so"
    (cd $rootdir/ftlc && $ftlc -std=c++23 -O3 -w -DFTLC_JIT -fvisibility=hidden -Isrc -Ibuild/gen src/unity.cpp \
        -shared -Wl,-soname,libftlcjit.so -o $jit)
fi

FTLC=$ftlc FTLC_JIT=$jit $src/make/ftlc/build.sh -o $rootdir/dist/openjdk-ftlc-linux-amd64
