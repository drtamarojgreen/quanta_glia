#!/bin/bash

# ==============================================================================
# QuantaGlia Master Test Script
#
# This script is the main entry point for all tests. It orchestrates the setup
# and execution of the entire test suite for the QuantaGlia workspace.
#
# It performs the following steps:
#   1. Sets up the workspace with bootstrap.sh, passing along this script's arguments
#      (--repo URL [--commit SHA] ...). With none, the existing workspace is used.
#   2. Runs a self-contained integration test for the main script.
#   3. Runs quanta_glia.py against each repository in the workspace.
#   4. Runs the test suites for all repositories in the workspace.
#
# The script will exit immediately if any command fails.
# ==============================================================================

set -e # Exit immediately if a command exits with a non-zero status.

# --- Helper to print section headers ---
print_header() {
    echo ""
    echo "=============================================================================="
    echo "  $1"
    echo "=============================================================================="
    echo ""
}

# --- Main Test Execution ---

print_header "STEP 1: BOOTSTRAP - Setting up the workspace"
if [ $# -gt 0 ]; then
    bash scripts/bootstrap.sh "$@"
else
    echo "No repositories given; using the existing workspace."
fi

print_header "STEP 2: UNIT TESTS"
echo "🔬 Running unit tests for quanta_glia..."
python3 -m unittest discover tests/unit/

print_header "STEP 3: SELF-CONTAINED INTEGRATION TEST"
bash scripts/test_integration.sh

print_header "STEP 4: WORKPLACE INTEGRATION TEST (each repository in workspace/)"

KNOWLEDGE_BASE_DIR="knowledge_base"
SCRIPT_TO_TEST="scripts/quanta_glia.py"

echo "🧹 Cleaning up previous test run by removing '$KNOWLEDGE_BASE_DIR'..."
rm -rf "$KNOWLEDGE_BASE_DIR"

WORKPLACE_REPOS=0
for dir in workspace/*/; do
    [ -e "$dir/.git" ] || continue
    repo="$(basename "$dir")"
    WORKPLACE_REPOS=$((WORKPLACE_REPOS + 1))
    echo "🔬 Running $SCRIPT_TO_TEST against workspace/$repo..."
    python3 "$SCRIPT_TO_TEST" "workspace/$repo"
    if [ -d "$KNOWLEDGE_BASE_DIR/$repo" ]; then
        echo "✅ Workplace test PASSED for $repo."
    else
        echo "❌ Workplace test FAILED: nothing was extracted to $KNOWLEDGE_BASE_DIR/$repo."
        exit 1
    fi
done

if [ "$WORKPLACE_REPOS" -eq 0 ]; then
    echo "⚠️ Skipped: no repositories in workspace/."
fi

print_header "STEP 5: WORKSPACE-WIDE TESTS (running tests in all repos)"
bash scripts/test_workspace.sh

print_header "🎉 ALL TESTS COMPLETED SUCCESSFULLY 🎉"
echo "The QuantaGlia test suite has passed for the repositories in workspace/."
