#!/bin/bash
# BDD runner for the workflow/taskbox/review/clean scenarios.
# Builds the glia binary (if needed) and runs the pytest scenarios.
set -e
cd "$(dirname "$0")/../.."
if [ -z "$GLIA_BIN" ]; then
    mkdir -p build
    (cd build && cmake .. > /dev/null && make glia > /dev/null)
    export GLIA_BIN="$PWD/build/glia"
fi
python3 -m pytest -q tests/bdd/test_workflow_commands_bdd.py
