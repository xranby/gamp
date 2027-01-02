#! /bin/sh
#
# Builds JogAmp (GlueGen, JOGL with NEWT, their demos and tests) with the ftlc submodule in the place of gcc, and NEWT's driver on
# gamp, ports/newt. The result is in dist/jogamp-ftlc: the jars, and libnewt_gamp.so.
#
#   build-jogamp-ftlc.sh [gluegen] [jogl] [driver]     all by default
#
#   JOGAMP_DIR   a folder with checkouts of gluegen and jogl    (default: build/jogamp, fetched if they are not there)
#   ANT_JDK      a JDK 11 to 21 for ant                         (default: JAVA_HOME, or what javac is from)
#
# Needs ant, git, a JDK, and libx11-dev, libxrandr-dev, libxcursor-dev, libxi-dev, libxinerama-dev, libxxf86vm-dev, libxt-dev, libgl-dev,
# libgles-dev, libegl-dev, libdrm-dev, libgbm-dev, libsdl2-dev. NEWT's driver for the former graphics of the Raspberry Pi is left out.
#
#   java -Dnewt.driver=jogamp.newt.driver.gamp -Djava.library.path=dist/jogamp-ftlc -cp "dist/jogamp-ftlc/*" CLASS

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
dir=${JOGAMP_DIR:-$rootdir/build/jogamp}
out=$rootdir/dist/jogamp-ftlc
JAVA_HOME=${ANT_JDK:-${JAVA_HOME:-$(dirname $(dirname $(readlink -f $(command -v javac))))}}
export JAVA_HOME
steps=${*:-gluegen jogl driver}

mkdir -p $dir/toolchain $out
dir=`readlink -f $dir`
for p in gluegen jogl ; do
    [ -d $dir/$p ] || git clone --depth 1 https://github.com/JogAmp/$p $dir/$p
done
[ -d $dir/gluegen/jcpp/src ] || git clone --depth 1 https://github.com/JogAmp/jcpp $dir/gluegen/jcpp
# A property that names NEWT's driver
grep -q '"newt.driver"' $dir/jogl/src/newt/classes/com/jogamp/newt/NewtFactory.java || git -C $dir/jogl apply $rootdir/ports/newt/jogl-newt.driver.patch

# ftlc as the build expects gcc: with the macros that gcc has by itself, and without what only matters to GNU's tools
cat > $dir/toolchain/gcc <<EOF
#!/bin/bash
case " \$* " in *" --version "*) echo "gcc (ftlc) 14.2.0"; exit 0 ;; *" -dumpversion "*) echo 14.2.0; exit 0 ;; esac
args=(-Dlinux=1 -Dunix=1) optimised= link=
case " \$* " in *" -shared "*) link=1 ;; esac
while [ \$# -gt 0 ]; do
  case \$1 in
    -O*) optimised=1; args+=("\$1") ;;
    -z) shift ;;
    -Wl,*|-static-libgcc|-static-libstdc++|-fPIC|-g|-ggdb|-fno-omit-frame-pointer|-fstack-protector*|-ffunction-sections|-fdata-sections|-W*) ;;
    -I/usr/include|-I/usr/include/) ;;
    # These ask for functions of a library that only that system has, and ftlc leaves no name open
    *bcm_egl.o|*bcm_vc_iv.o) [ \$link ] || args+=("\$1") ;;
    *) args+=("\$1") ;;
  esac
  shift
done
[ \$optimised ] || args+=(-O2)
exec $rootdir/ftlc/build/bin/ftlc -w "\${args[@]}" -idirafter /usr/include -idirafter /usr/include/$(uname -m)-linux-gnu
EOF
cp $dir/toolchain/gcc $dir/toolchain/g++
printf '#!/bin/sh\nexit 0\n' > $dir/toolchain/strip
chmod +x $dir/toolchain/*
PATH=$dir/toolchain:$JAVA_HOME/bin:$PATH
export PATH
export ANT_OPTS="${ANT_OPTS:--Xmx1200m}"
build=build-`uname -m`

for step in $steps ; do
    case $step in
        gluegen) ( cd $dir/gluegen/make && ant -Drootrel.build=$build -Dant.compiler=modern ) ;;
        jogl)    ( cd $dir/jogl/make && ant -Drootrel.build=$build -Dant.compiler=modern -Dgluegen.root=$dir/gluegen ) ;;
        driver)  ;;
        *) echo "ERROR: $step is no step, see $0" ; exit 1 ;;
    esac
done
cp $dir/gluegen/$build/gluegen-rt*.jar $dir/gluegen/$build/gluegen-test-util.jar $out/
cp $dir/jogl/$build/jar/jogl-all.jar $dir/jogl/$build/jar/jogl-all-natives-*.jar $dir/jogl/$build/jar/jogl-test.jar $dir/jogl/$build/jar/jogl-demos.jar $dir/jogl/$build/jar/jogl-fonts-p0.jar $out/
JOGAMP=$out $rootdir/ports/newt/build.sh $out
rm -rf $out/classes
