#!/bin/sh
# Build the Java port of kobento-tap: classes into build/classes, a jar at build/kobento-tap.jar,
# and the unit-test classes into build/test-classes. Needs only a JDK (javac 17 or later).
set -eu
cd "$(dirname "$0")"
rm -rf build/classes build/test-classes
mkdir -p build/classes build/test-classes
javac --release 17 -encoding UTF-8 -Xlint:all,-serial -d build/classes $(find src -name '*.java' | sort)
jar --create --file build/kobento-tap.jar --main-class dev.kobento.tap.tools.Tapc -C build/classes .
javac --release 17 -encoding UTF-8 -cp build/classes -d build/test-classes $(find test -name '*.java' | sort)
echo "built build/kobento-tap.jar"
