#!/bin/bash
# Builds the SDD cards, runs them and checks their measurements against tests/sdd/facts.
# Fails if any fact doesn't hold.
set -e
cd "$(dirname "$0")/../.."
export GLIA_HOME="$PWD/build/sdd-glia-home"
cmake -S . -B build > /dev/null
cmake --build build --target sorrel_test sdd_agent_utils sdd_evaluators sdd_pruner sdd_quanta_glia > /dev/null
# One card asks questions, and the facts are found from the root of the repository.
./build/sorrel_test < /dev/null
./build/sdd_agent_utils
./build/sdd_evaluators
./build/sdd_pruner
./build/sdd_quanta_glia
echo "SDD SUITE PASSED"
