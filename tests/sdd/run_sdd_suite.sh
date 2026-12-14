#!/bin/bash
# Builds the SDD cards, runs them and checks their measurements against tests/sdd/facts.
# Fails if any fact doesn't hold.
set -e
cd "$(dirname "$0")/../.."
cmake -S . -B build > /dev/null
cmake --build build --target sorrel_test > /dev/null
# One card asks questions, and the facts are found from the root of the repository.
./build/sorrel_test < /dev/null
echo "SDD SUITE PASSED"
