#!/bin/bash
# BDD runner for the workflow/taskbox/review/clean scenarios.
# Builds the glia binary (if needed) and runs the pytest scenarios.
set -e
cd "$(dirname "$0")/../.."
if [ -z "$GLIA_BIN" ]; then
    mkdir -p build
    (cd build && cmake .. > /dev/null && make glia sorrel sorrel_test > /dev/null)
    export GLIA_BIN="$PWD/build/glia"
    export SORREL_BIN="$PWD/build/sorrel"
    export SDD_BIN="$PWD/build/sorrel_test"
fi
python3 -m pytest -q \
    tests/bdd/test_workflow_commands_bdd.py \
    tests/bdd/test_cli_fixes_bdd.py \
    tests/bdd/test_commands_bdd.py \
    tests/bdd/test_dashboard_bdd.py \
    tests/bdd/test_shell_injection_bdd.py \
    tests/bdd/test_bypass_bdd.py \
    tests/bdd/test_help_bdd.py \
    tests/bdd/test_mouse_bdd.py \
    tests/bdd/test_container_workspace_bdd.py \
    tests/bdd/test_container_editing_bdd.py \
    tests/bdd/test_diff_bdd.py \
    tests/bdd/test_push_bdd.py \
    tests/bdd/test_themes_and_prompts_bdd.py \
    tests/bdd/test_legibility_bdd.py \
    tests/bdd/test_sdd_suite_bdd.py
