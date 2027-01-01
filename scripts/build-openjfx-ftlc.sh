#! /bin/sh
#
# Builds OpenJFX 25 with gamp for its window, input and text, and with the ftlc submodule's compiler for all of its
# native code: as one jar with the libraries for x86-64 and arm64 Linux, such as a Raspberry Pi's, for the class path of
# an application. The build target openjfx-ftlc runs this, and openjfx-ftlc-arm64 with --arch aarch64.
#
#   build-openjfx-ftlc.sh [--arch amd64|aarch64|all] [--compiler] [java] [natives] [jar]
#
#   --arch      what the jar has libraries for         (default: all, or OPENJFX_ARCH)
#               aarch64 is cross-compiled by ftlc, and needs no arm64 packages here
#   --compiler  also ftlc itself as an arm64 program, to compile with on a Raspberry Pi
#
# The result is dist/openjfx-ftlc/javafx-gamp.jar, for one architecture dist/openjfx-ftlc-linux-<amd64|arm64>, with
# test programs beside it.
#
#   JDK_HOME     a JDK 25                              (default: what javac is from, or one in /usr/lib/jvm)
#   GRADLE_JDK   a JDK 17 to 24, for Gradle to run on  (default: what javac is from, or one in /usr/lib/jvm)
#   OPENJFX_DIR  a checkout of the source to use       (default: build/openjfx, fetched if it is not there)
#
# The steps are java, natives and jar, all by default. After the first time "natives jar" is enough if only gamp was
# changed, and takes seconds.
#
# Needs a JDK 25 and one of 17 to 24, git, cmake, pkg-config, and libgtk-3-dev, libxtst-dev, libpango1.0-dev, libfreetype-dev, libsdl2-dev,
# libgles-dev, libegl-dev, libgl-dev, libx11-dev.

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`

url=https://github.com/xranby/jfx
branch=jfx25-gamp
revision=dad15589706a266027b486d1bf516298abcee42f

if [ "`uname -sm`" != "Linux x86_64" ] ; then
    echo "ERROR: openjfx-ftlc builds on x86-64 Linux, for that and for arm64 Linux"
    exit 1
fi

arch=${OPENJFX_ARCH:-all}
compiler=
steps=
while [ $# -gt 0 ] ; do
    case $1 in
        --arch) arch=$2 ; shift ;;
        --arch=*) arch=${1#--arch=} ;;
        --compiler) compiler=yes ;;
        java|natives|jar) steps="$steps $1" ;;
        *) echo "ERROR: $1 is no option or step, see $0" ; exit 1 ;;
    esac
    shift
done
[ -n "$steps" ] || steps="java natives jar"
case $arch in
    amd64|x86_64|x64) archs=x64 ; out=$rootdir/dist/openjfx-ftlc-linux-amd64 ;;
    aarch64|arm64)    archs=arm64 ; out=$rootdir/dist/openjfx-ftlc-linux-arm64 ;;
    all)              archs="x64 arm64" ; out=$rootdir/dist/openjfx-ftlc ;;
    *) echo "ERROR: --arch is amd64, aarch64 or all, not $arch" ; exit 1 ;;
esac

# OpenJFX's Gradle files want GTK's, although its library is not built here.
for module in gtk+-3.0 xtst pangoft2 freetype2 ; do
    if ! pkg-config --exists $module ; then
        echo "ERROR: pkg-config finds no $module: install libgtk-3-dev libxtst-dev libpango1.0-dev libfreetype-dev"
        exit 1
    fi
done

# The first JDK of a version from $1 to $2.
find_jdk() {
    javac=`command -v javac || true`
    for jdk in ${javac:+$(dirname $(dirname $(readlink -f $javac)))} /usr/lib/jvm/* ; do
        [ -x $jdk/bin/javac ] || continue
        version=`$jdk/bin/javac -version 2>&1 | sed -n 's/^javac \([0-9]*\).*/\1/p'`
        if [ "${version:-0}" -ge $1 ] && [ "$version" -le $2 ] ; then
            echo $jdk
            return
        fi
    done
}
[ -n "$JDK_HOME" ] || JDK_HOME=`find_jdk 25 25`
if [ -z "$JDK_HOME" ] ; then
    echo "ERROR: no JDK 25 found: install openjdk-25-jdk, or set JDK_HOME"
    exit 1
fi
case " $steps " in *" java "*)
    [ -n "$GRADLE_JDK" ] || GRADLE_JDK=`find_jdk 17 24`
    if [ -z "$GRADLE_JDK" ] ; then
        echo "ERROR: no JDK 17 to 24 found, which Gradle runs on: install openjdk-21-jdk, or set GRADLE_JDK"
        exit 1
    fi
    echo "build-openjfx-ftlc: Gradle on $GRADLE_JDK" ;;
esac
echo "build-openjfx-ftlc: classes compiled by $JDK_HOME"

$sdir/bootstrap-ftlc.sh
case "$archs$compiler" in *arm64*|*yes) $sdir/bootstrap-ftlc-arm64.sh ;; esac

if [ -n "$OPENJFX_DIR" ] ; then
    src=$OPENJFX_DIR
else
    src=$rootdir/build/openjfx
    if [ ! -d $src/.git ] ; then
        echo "build-openjfx-ftlc: fetching $branch of $url into $src"
        git init -q $src
        git -C $src remote add origin $url
        # WebKit, GStreamer and the tests are most of it, and not built here.
        git -C $src sparse-checkout set --no-cone '/*' '!/modules/javafx.web/src/main/native/' \
            '!/modules/javafx.media/src/main/native/gstreamer/3rd_party/' '!/tests/' '!/apps/'
    fi
    if [ "`git -C $src rev-parse -q --verify HEAD 2>/dev/null`" != "$revision" ] ; then
        git -C $src fetch -q --depth 1 --filter=blob:none origin $revision
        git -C $src checkout -q $revision
    fi
fi

# gamp as OpenJFX's scripts expect it, with only its libraries built: whatever else is built or not stays as it is.
view=$rootdir/build/openjfx-gamp
mkdir -p $view
for name in include jaulib ftlc ; do
    ln -sfn $rootdir/$name $view/$name
done
gamp_libs() {
    preset=$1
    lib=$view/dist/$2/lib
    echo "build-openjfx-ftlc: gamp, by preset $preset"
    cmake -S $rootdir --preset $preset -B $view/$preset -DBUILD_TESTING=OFF >$view/$preset.log 2>&1 &&
    cmake --build $view/$preset --target gamp_gl glutess2 --parallel >>$view/$preset.log 2>&1 || {
        tail -30 $view/$preset.log
        echo "ERROR: gamp was not built, see $view/$preset.log"
        exit 1
    }
    mkdir -p $lib
    cp `find $view/$preset -name libgamp_gl.a -o -name libglutess2.a` $lib/
}
export JDK_HOME GAMP=$view FTLC=$rootdir/ftlc/build/bin/ftlc FTLC_ARM64=$rootdir/ftlc/build/cross/arm64/ftlc
JAVA_HOME=${GRADLE_JDK:-$JDK_HOME}
export JAVA_HOME

for step in $steps ; do
    echo "build-openjfx-ftlc: $step"
    case $step in
    java) $src/tools/gamp/build.sh java ;;
    natives)
        for target in $archs ; do
            case $target in
                x64)   gamp_libs release-ftlc release-ftlc-linux-amd64-gcc ;;
                arm64) gamp_libs release-ftlc-arm64 release-ftlc-linux-arm64-gcc ;;
            esac
            $src/tools/gamp/natives.sh $target
        done ;;
    jar)
        # Libraries of an architecture that is not asked for may be there from another time.
        for target in x64:amd64 arm64:aarch64 ; do
            case " $archs " in *" ${target%:*} "*) ;; *) rm -rf $src/build/gamp/Linux/${target#*:} ;; esac
        done
        $src/tools/gamp/build.sh jar ;;
    esac
done
if [ -n "$compiler" ] ; then
    $src/tools/gamp/build.sh ftlc-arm64
    mkdir -p $out
    cp $src/build/gamp/ftlc-arm64 $out/
fi

case " $steps " in *" jar "*)
    rm -rf $out/test
    mkdir -p $out
    cp $src/build/gamp/javafx-gamp.jar $src/tools/gamp/README.md $out/
    cp -r $src/build/gamp/test $out/test
    echo "build-openjfx-ftlc: $out/javafx-gamp.jar ready, for $archs. To try it there, in that directory:"
    echo "  java --enable-native-access=ALL-UNNAMED -cp javafx-gamp.jar:test Main Hello" ;;
esac
