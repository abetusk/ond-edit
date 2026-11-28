# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

# Build the C program and library, run the tests, rebuild the docs.
#
#   make             c/ondedit and c/libondedit.a
#   make test        the quick test suite (about 20 s)
#   make test-long   the quick suite plus larger randomized runs
#   make docs        figures from real runs, then docs/ALGORITHM.md
#   make esm         js/ondedit.mjs from js/ondedit.js
#

all:
	$(MAKE) -C c

test: all
	sh test/run_tests.sh

test-long: all
	sh test/run_tests.sh --long

esm:
	node js/make_esm.js

docs:
	python3 docs/figures/make_figures.py
	python3 docs/tools/build_docs.py

clean:
	$(MAKE) -C c clean
	rm -f test/ctest test/test_c examples/c/example

.PHONY: all test test-long esm docs clean
