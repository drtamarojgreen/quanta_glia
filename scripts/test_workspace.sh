#!/bin/bash

# test_workspace.sh
# Purpose: Run the tests of every git repository under workspace/.
# Run this from the quanta_glia directory. Set up repositories with scripts/bootstrap.sh.

set -e # Exit immediately if a command exits with a non-zero status.

WORKSPACE_DIR="workspace"

# --- Colors for output ---
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# --- Main Logic ---
REPOS=()
for dir in "$WORKSPACE_DIR"/*/; do
    [ -e "$dir/.git" ] && REPOS+=("$(basename "$dir")")
done

if [ ${#REPOS[@]} -eq 0 ]; then
    echo -e "${YELLOW}No repositories under $WORKSPACE_DIR/. Add some with scripts/bootstrap.sh --repo URL.${NC}"
    exit 0
fi

echo -e "${YELLOW}Starting workspace test suite...${NC}"
echo "This script will iterate through the repositories in $WORKSPACE_DIR/ and run their tests."
echo "---------------------------------------------------------------------"

cd "$WORKSPACE_DIR"

FAILED_REPOS=()
SUCCESS_COUNT=0
SKIPPED_COUNT=0

for repo in "${REPOS[@]}"; do
    echo -e "\n${YELLOW}>>> Checking repository: $repo${NC}"

    cd "$repo"

    # Heuristic to find and run tests
    TEST_COMMAND=""
    if [ -f "test.sh" ]; then
        TEST_COMMAND="./test.sh"
    elif [ -f "pytest.ini" ] || [ -d "tests" ] || [ -d "test" ]; then
        TEST_COMMAND="pytest"
    elif [ -f "Makefile" ] && grep -q -E "^test:" "Makefile"; then
        TEST_COMMAND="make test"
    else
        echo -e "${YELLOW}Warning: No standard test script found for '$repo'. Skipping.${NC}"
        SKIPPED_COUNT=$((SKIPPED_COUNT + 1))
        cd ..
        continue
    fi

    echo "Found test command: '$TEST_COMMAND'. Executing..."

    if ! $TEST_COMMAND; then
        echo -e "${RED}Error: Tests failed in repository '$repo'.${NC}"
        FAILED_REPOS+=("$repo")
    else
        echo -e "${GREEN}Success: All tests passed in '$repo'.${NC}"
        SUCCESS_COUNT=$((SUCCESS_COUNT + 1))
    fi

    cd .. # Return to the workspace root for the next iteration
done

# --- Summary ---
echo -e "\n---------------------------------------------------------------------"
echo -e "${YELLOW}Test Suite Summary:${NC}"
echo -e "---------------------------------------------------------------------"

echo "Total repositories checked: ${#REPOS[@]}"
echo -e "${GREEN}Successful repositories: $SUCCESS_COUNT${NC}"
echo -e "${YELLOW}Skipped repositories: $SKIPPED_COUNT${NC}"

if [ ${#FAILED_REPOS[@]} -ne 0 ]; then
    echo -e "${RED}Failed repositories (${#FAILED_REPOS[@]}):${NC}"
    for failed_repo in "${FAILED_REPOS[@]}"; do
        echo -e "  - ${RED}$failed_repo${NC}"
    done
    echo -e "\n${RED}Workspace tests finished with errors.${NC}"
    exit 1
else
    echo -e "\n${GREEN}No repository tests failed.${NC}"
    exit 0
fi