#! /bin/bash
#
# Measures gamp built by ftlc and by gcc on the same machine, one after the other, and writes a line for each value:
#
#   revision <tab> ftlc's revision <tab> date <tab> what <tab> compiler <tab> value <tab> unit
#
#   benchmark.sh [OUT]           (default: build/benchmark/results.tsv)
#
#   COMPILERS   presets to measure            (default: "release-ftlc release-gcc")
#   ROUNDS      times everything is measured  (default: 5); the value is the median
#   SECONDS_    how long the umbrellas are drawn each time  (default: 12)
#
# .github/workflows/benchmark.yml runs it for each push. Those machines are not equally fast and have no graphics hardware: compare
# ftlc with gcc of the same revision, not the values of two revisions. Nothing is shown on a display.

set -e
cd "$(dirname "$(readlink -f "$0")")/.."
out=$(readlink -m "${1:-build/benchmark/results.tsv}")
compilers=${COMPILERS:-release-ftlc release-gcc}
rounds=${ROUNDS:-5}
export SECONDS_=${SECONDS_:-12} SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy LC_ALL=C
work=$PWD/build/benchmark
perf="test_math_int_perf test_math_float_perf01 test_hashset_perf01 test_cow_darray_perf01 test_stringfmt_perf test_functional1_perf"
mkdir -p "$work" "$(dirname "$out")"
: > "$out"
rev=$(git rev-parse --short=10 HEAD) frev=$(git -C ftlc rev-parse --short=10 HEAD) date=$(date -u +%Y-%m-%dT%H:%MZ)

put() { printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$rev" "$frev" "$date" "$1" "${2#release-}" "$3" "$4" | tee -a "$out"; }
median() { sort -n | awk '{ v[NR] = $1 } END { if (NR) print NR % 2 ? v[(NR + 1) / 2] : (v[NR / 2] + v[NR / 2 + 1]) / 2 }'; }
seconds() { local t0; t0=$(date +%s.%N); "$@" > "$work/last.log" 2>&1 || { tail -30 "$work/last.log" >&2; return 1; }; echo "$(date +%s.%N) $t0" | awk '{ printf "%.3f\n", $1 - $2 }'; }

# jaulib and its performance tests, with the same options for each compiler. ftlc compiles for processors with AVX2 by default, so gcc does too.
compile() { mkdir -p "$(dirname "$1")"; $CXX_ $flags "$2" -c -o "$1"; }
build_perf() {
    local d=$work/$1 j=$PWD/jaulib
    export CXX_ flags="-O3 -DNDEBUG -DCATCH_AMALGAMATED_CUSTOM_MAIN -std=gnu++23 -w -I$j/include -I$j/include/catch2_jau -I$j/include/catch2 -I$j/test"
    case $1 in *ftlc*) CXX_=$PWD/ftlc/build/bin/ftlc ;; *clang*) CXX_=clang++ flags="$flags -march=x86-64-v3" ;; *) CXX_=g++ flags="$flags -march=x86-64-v3" ;; esac
    export -f compile
    rm -rf "${d:?}"/o
    {
        find "$j/src" -name '*.cpp' | grep -vE 'windows|java|jni|/jau/'
        echo "$j/include/catch2/catch_amalgamated.cpp"
        for p in $perf; do echo "$j/test/$p.cpp"; done
    } | while read -r s; do echo "$d/o/$(echo "${s#"$j"/}" | tr / _).o $s"; done | xargs -P "$(nproc)" -L 1 bash -ec 'compile "$0" "$1"' || return 1
    for p in $perf; do
        # shellcheck disable=SC2046
        $CXX_ -O3 "$d/o/test_$p.cpp.o" $(find "$d/o" -name '*.o' ! -name 'test_test_*') -latomic -o "$d/$p" || return 1
    done
}

cc -shared -fPIC -O1 scripts/frames-over-time.c -o "$work/frames.so" -ldl -lpthread

for c in $compilers; do
    cmake --preset "$c" > "$work/$c.configure.log" 2>&1 || { tail -30 "$work/$c.configure.log"; exit 1; }
    t=$(seconds cmake --build --preset "$c" --parallel --target Umbrellas)
    put "build of gamp with Umbrellas" "$c" "$t" s
    put "size of Umbrellas" "$c" "$(stat -L -c %s "build/$c/examples/Umbrellas")" bytes
    t=$(seconds build_perf "$c")
    put "build of jaulib and its performance tests" "$c" "$t" s
done

rm -f "$work"/*.time "$work"/*.frames "$work"/*.failed
for i in $(seq "$rounds"); do
    for c in $compilers; do
        for n in 1 1000; do
            NAME=$c CURVE=$work/$c-$n.frames T0=$(date +%s.%N) LD_PRELOAD=$work/frames.so timeout $((SECONDS_ + 30)) "build/$c/examples/Umbrellas" $n > "$work/last.log" 2>&1 \
                || { echo "Umbrellas $n by $c ended with $? in round $i" | tee -a "$work/$c.failed"; tail -5 "$work/last.log"; }
        done
        for p in $perf; do
            seconds "$work/$c/$p" >> "$work/$c-$p.time"
        done
    done
done

for c in $compilers; do
    put "umbrellas that ended early" "$c" "$(cat "$work/$c.failed" 2>/dev/null | wc -l)" runs
    for n in 1 1000; do
        [ -s "$work/$c-$n.frames" ] || continue
        # the first second is the start; then frames a second, and the most memory
        awk -F'|' '{ k = split($2, f, " "); split(f[1], a, ":"); print a[1] }' "$work/$c-$n.frames" | median | { read -r v; put "first frame, umbrellas $n" "$c" "$v" s; }
        awk -F'|' '{ k = split($2, f, " "); n = 0; split(f[1], a, ":"); s = a[1] + 1; for (i = 1; i <= k; i++) { split(f[i], a, ":"); if (a[1] >= s) { if (!n++) b = a[1]; e = a[1] } } if (n > 1) printf "%.1f\n", (n - 1) / (e - b) }' \
            "$work/$c-$n.frames" | median | { read -r v; put "frames per second, umbrellas $n" "$c" "$v" fps; }
        awk -F'|' '{ k = split($1, m, " "); x = 0; for (i = 2; i <= k; i++) if (m[i] + 0 > x) x = m[i] + 0; print x }' "$work/$c-$n.frames" | median | { read -r v; put "memory, umbrellas $n" "$c" "$v" MB; }
    done
    for p in $perf; do put "$p" "$c" "$(median < "$work/$c-$p.time")" s; done
done
