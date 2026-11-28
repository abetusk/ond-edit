#!/bin/sh
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# The whole test suite.  Run from anywhere:
#
#   sh test/run_tests.sh          quick suite, about 20 s
#   sh test/run_tests.sh --long   adds larger randomized runs (minutes)
#
# Needs cc, python3 and node (>= 18).
#

set -e
cd "$(dirname "$0")/.."
LONG=0
if [ "$1" = "--long" ]; then LONG=1; fi
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

step() { echo; echo "== $1"; }

step "build"
make -s -C c
cc -O2 -Wall -Wextra -Ic -o test/test_c test/test_c.c c/ondedit.c
cc -O2 -Wall -Wextra -Ic -o test/ctest test/ctest.c c/ondedit.c

step "C unit tests (test/test_c.c)"
./test/test_c test/cases.tsv

step "Python unit tests (test/test_python.py)"
python3 test/test_python.py

step "JS unit tests (test/test_js.mjs, test/test_js_legacy.js)"
node --test test/test_js.mjs
node test/test_js_legacy.js

step "command line and examples (test/test_cli.py)"
python3 test/test_cli.py

step "C randomized against the plain DP (test/ctest.c)"
./test/ctest 1 20000 12
./test/ctest 2 5000 60
./test/ctest 3 300 600

step "C, Python and JS identical output (test/cross.py)"
python3 test/cross.py "$WORK/cross" 1 200 40
python3 test/cross.py "$WORK/cross600" 2 40 600

step "the method without the reduction fails (test/counterexample.py)"
python3 test/counterexample.py

step "documentation references and license tags"
python3 test/check_docs.py
python3 test/check_license.py

if [ "$LONG" = 1 ]; then
  step "long: C randomized"
  ./test/ctest 11 100000 12
  ./test/ctest 12 30000 60
  ./test/ctest 13 2000 600
  ./test/ctest 14 3000 1500
  ./test/ctest 15 400 3000
  step "long: cross-language with 30000-character cases"
  python3 test/cross.py "$WORK/crossbig" 16 400 600 12 30000
fi

echo
echo "all tests passed"
