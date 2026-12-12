#!/bin/sh
# The Java RC test: the Java Tap host driving tests/rc/gauge.rc in androidx's remote-core.
# Needs the remote-core jar (an androidx checkout's build output) and jspecify; set AX_ROOT if
# the checkout is not at ~/code/androidx-main3.
set -eu
cd "$(dirname "$0")"
AX_ROOT="${AX_ROOT:-$HOME/code/androidx-main3}"
CORE="$(find "$AX_ROOT/out/androidx/compose/remote/remote-core/build/libs" -name 'remote-core-*.jar' ! -name '*sources*' | sort -V | tail -1)"
JSPEC="$(find "$AX_ROOT/prebuilts/androidx/external/org/jspecify" -name 'jspecify-*.jar' ! -name '*sources*' | sort | tail -1)"
[ -f build/kobento-tap.jar ] || ./build.sh
mkdir -p build/rc-test-classes
javac --release 17 -nowarn -cp "build/kobento-tap.jar:$CORE:$JSPEC" -d build/rc-test-classes $(find rc-test -name '*.java')
java -cp "build/rc-test-classes:build/kobento-tap.jar:$CORE:$JSPEC" dev.kobento.tap.rc.RcTest ..
