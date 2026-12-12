#!/bin/sh
# Test the Java port: the unit tests (test/dev/kobento/tap/TapTests.java, mirroring
# tests/tap_tests.cpp), then every conformance case through the Java runner. Builds first.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
"$here/build.sh"
cd "$here/.."   # the unit tests and the cases use paths from the repository root
status=0
java -cp "$here/build/classes:$here/build/test-classes" dev.kobento.tap.TapTests || status=1
java -cp "$here/build/kobento-tap.jar" dev.kobento.tap.tools.Conform conformance/cases/* || status=1
exit $status
