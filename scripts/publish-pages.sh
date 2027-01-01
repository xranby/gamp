#! /bin/sh
#
# Puts the examples as web pages, which the release-ftlc preset makes in build/release-ftlc/web, on the branch gh-pages of
# a remote, origin if none is given. GitHub Pages serves them from there. That branch has one commit only, for what is in
# it is made from the sources: each time it is replaced.
#
#   scripts/publish-pages.sh [remote]
#   scripts/publish-pages.sh --openjfx DIR [remote]
#
# The second leaves the examples there as they are, and puts OpenJFX's pages beside them, in openjfx: DIR is what
# tools/gamp/aot/web.sh made in OpenJFX's source, build/gamp/web.

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
web=$rootdir/build/release-ftlc/web
openjfx=
if [ "$1" = --openjfx ] ; then
    openjfx=`readlink -f $2`
    shift 2
fi
url=`git -C $rootdir remote get-url ${1:-origin}`

tmp=`mktemp -d`
trap 'rm -rf $tmp' EXIT
what="The examples as web pages"
if [ -n "$openjfx" ] ; then
    [ -f $openjfx/NewYear.wasm ] && [ -f $openjfx/licenses/index.html ] || { echo "ERROR: no pages in $openjfx" ; exit 1 ; }
    git -C $rootdir fetch -q $url gh-pages
    git -C $rootdir archive FETCH_HEAD | tar -x -C $tmp
    rm -rf $tmp/openjfx
    cp -r $openjfx $tmp/openjfx
    cp $rootdir/web/index.html $tmp/
    what="The examples and OpenJFX applications as web pages"
else
    [ -f $web/index.html ] && [ -f $web/NewYear2027.wasm ] || { echo "ERROR: build the preset release-ftlc first" ; exit 1 ; }
    cp -r $web/. $tmp
    # Those of OpenJFX stay.
    if git -C $rootdir fetch -q $url gh-pages && git -C $rootdir cat-file -e FETCH_HEAD:openjfx 2>/dev/null ; then
        git -C $rootdir archive FETCH_HEAD openjfx | tar -x -C $tmp
    fi
    rm -f $tmp/*.d
fi
if grep -r -l -a "$HOME" $tmp ; then
    echo "ERROR: these have names of your directories in them"
    exit 1
fi
# All files as they are
touch $tmp/.nojekyll
cd $tmp
git init -q -b gh-pages
git config user.name "`git -C $rootdir config user.name`"
git config user.email "`git -C $rootdir config user.email`"
git add -A
git commit -q -m "$what, from `git -C $rootdir describe --always --dirty`"
git push -q --force $url gh-pages
echo "publish-pages: `git rev-parse --short HEAD`, `du -sh --exclude=.git . | cut -f1`, is on gh-pages of $url"
