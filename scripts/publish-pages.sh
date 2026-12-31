#! /bin/sh
#
# Puts the examples as web pages, which the release-ftlc preset makes in build/release-ftlc/web, on the branch gh-pages of
# a remote, origin if none is given. GitHub Pages serves them from there. That branch has one commit only, for what is in
# it is made from the sources: each time it is replaced.
#
#   scripts/publish-pages.sh [remote]

set -e

sdir=`dirname $(readlink -f $0)`
rootdir=`dirname $sdir`
web=$rootdir/build/release-ftlc/web
url=`git -C $rootdir remote get-url ${1:-origin}`

[ -f $web/index.html ] && [ -f $web/NewYear2027.wasm ] || { echo "ERROR: build the preset release-ftlc first" ; exit 1 ; }
if grep -l -a "$HOME" $web/*.wasm $web/*.js $web/*.html ; then
    echo "ERROR: these have names of your directories in them"
    exit 1
fi

tmp=`mktemp -d`
trap 'rm -rf $tmp' EXIT
cp -r $web/. $tmp
rm -f $tmp/*.d
# All files as they are
touch $tmp/.nojekyll
cd $tmp
git init -q -b gh-pages
git config user.name "`git -C $rootdir config user.name`"
git config user.email "`git -C $rootdir config user.email`"
git add -A
git commit -q -m "The examples as web pages, from `git -C $rootdir describe --always --dirty`"
git push -q --force $url gh-pages
echo "publish-pages: `git rev-parse --short HEAD`, `du -sh --exclude=.git . | cut -f1`, is on gh-pages of $url"
