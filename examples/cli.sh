#!/bin/sh
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Command-line examples.  Runs the C program by default; pass another
# implementation as the first argument, e.g.
#
#   sh examples/cli.sh "python3 python/ondedit.py"
#   sh examples/cli.sh "node js/cli.js"
#
# Run from the repository root.  examples/cli.expected holds the output.
#

ONDEDIT=${1:-./c/ondedit}

# Print the command with its arguments quoted where they contain spaces,
# then run it.
#
run() {
  printf '$ ondedit'
  for arg in "$@"; do
    case "$arg" in
      *" "*) printf " '%s'" "$arg" ;;
      *)     printf " %s" "$arg" ;;
    esac
  done
  echo
  $ONDEDIT "$@"
  echo
}

run -s kitten sitting -p
run -s kitten sitting -d -c examples/costs/indel-only.txt
run -s "Hello World" "hELLO wORLD" -c examples/costs/case-insensitive.txt
run -s GATTACA GCATGCA -c examples/costs/similarity.txt
run -c examples/costs/dna.txt examples/data/a.txt examples/data/b.txt -p
run -s ACGT AGGT -t 'sub C G 0'
run -s "a b" "a_b" -t 'sub 0x20 _ 0'
