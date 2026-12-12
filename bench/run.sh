#!/bin/sh
# Compare the C++ and Java Tap runtimes on the benchmark cases (bench/README.md).
#
#   bench/run.sh [--shared-jvm] [--warmup N] [--reps N] [case-dir ...]   default: bench/cases/*
#
# Each case runs in its own process on both sides, so the JIT's profile of one workload does not
# slow down the next. --shared-jvm runs every Java case in one JVM instead, as a host running many
# different Taps would. The raw lines go to bench/results/<date>-<arch>-<mode>.txt.
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
shared=0 warmup=10 reps=20
while [ $# -gt 0 ]; do
    case "$1" in
        --shared-jvm) shared=1; shift ;;
        --warmup) warmup="$2"; shift 2 ;;
        --reps) reps="$2"; shift 2 ;;
        *) break ;;
    esac
done
if [ $# -eq 0 ]; then set -- bench/cases/*; fi

tapc="$root/build-core/tapc"
jar="$root/java/build/kobento-tap.jar"
[ -x "$tapc" ] || { echo "build-core/tapc is not built (cmake --build build-core)"; exit 2; }
if ! grep -q 'CMAKE_BUILD_TYPE:STRING=Release' "$root/build-core/CMakeCache.txt" 2>/dev/null; then
    echo "build-core is not a Release build: its timings would mean nothing"; exit 2
fi
"$root/java/build.sh" >/dev/null || { echo "java build failed"; exit 2; }

mkdir -p bench/results
mode=isolated; [ "$shared" = 1 ] && mode=shared-jvm
out="bench/results/$(date +%Y-%m-%d-%H%M%S)-$(uname -m)-$mode.txt"
{
    echo "# machine: $(sysctl -n machdep.cpu.brand_string 2>/dev/null || uname -m), $(uname -sr)"
    echo "# java: $(java -version 2>&1 | head -1)"
    echo "# warmup=$warmup reps=$reps shared_jvm=$shared"
    for dir in "$@"; do
        "$tapc" bench --warmup "$warmup" --reps "$reps" "$dir" | sed 's/^/c++ /'
    done
    if [ "$shared" = 1 ]; then
        java -jar "$jar" bench --warmup "$warmup" --reps "$reps" "$@" | sed 's/^/java /'
    else
        for dir in "$@"; do
            java -jar "$jar" bench --warmup "$warmup" --reps "$reps" "$dir" | sed 's/^/java /'
        done
    fi
} > "$out"
python3 "$root/bench/report.py" "$out"
echo
echo "raw: $out"
