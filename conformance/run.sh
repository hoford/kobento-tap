#!/bin/sh
# Run every conformance case through both runners and report each:
#   C++   build-core/tapc conform     (skipped, and said so, if it is not built)
#   Java  java/build/kobento-tap.jar  (built by java/build.sh if missing)
# A case passes a runner when its trace is byte-identical to expected.txt.
#   conformance/run.sh [case-dir ...]     default: conformance/cases/*
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
if [ $# -gt 0 ]; then set -- "$@"; else set -- conformance/cases/*; fi

tapc="$root/build-core/tapc"
jar="$root/java/build/kobento-tap.jar"
if [ ! -f "$jar" ]; then "$root/java/build.sh" >/dev/null || { echo "java build failed"; exit 2; }; fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# Java: one JVM for all cases; --verbose lists each pass.
java -cp "$jar" dev.kobento.tap.tools.Conform --verbose "$@" > "$tmp/java.txt" 2>&1
grep '^pass ' "$tmp/java.txt" | sed 's/^pass //' > "$tmp/java.pass"

status=0
cpp_pass=0 cpp_fail=0 java_pass=0 java_fail=0
printf '%-28s %-6s %-6s\n' case c++ java
for dir in "$@"; do
    dir="${dir%/}"
    if [ -x "$tapc" ]; then
        if "$tapc" conform "$dir" > /dev/null 2>&1; then c=pass; cpp_pass=$((cpp_pass + 1)); else c=FAIL; cpp_fail=$((cpp_fail + 1)); status=1; fi
    else
        c=-
    fi
    if grep -qxF "$dir" "$tmp/java.pass"; then j=pass; java_pass=$((java_pass + 1)); else j=FAIL; java_fail=$((java_fail + 1)); status=1; fi
    printf '%-28s %-6s %-6s\n' "$(basename "$dir")" "$c" "$j"
done
echo
if [ -x "$tapc" ]; then echo "c++:  $cpp_pass passed, $cpp_fail failed"; else echo "c++:  not run (build-core/tapc is not built)"; fi
echo "java: $java_pass passed, $java_fail failed"
if [ "$java_fail" -gt 0 ]; then
    echo
    echo "Java failures (expected vs got):"
    grep -v '^pass ' "$tmp/java.txt" | grep -v '^conformance: '
fi
exit $status
