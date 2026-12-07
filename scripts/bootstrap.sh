#!/bin/bash

# ==============================================================================
# QuantaGlia Bootstrap Script
#
# Sets up a development workspace for the repositories named on the command
# line. Each one goes through `glia workflow --repo`, which clones it into
# ./workspace/<name>, optionally pins it to a commit on a new branch, and creates
# a task list at ~/.glia/workflow/repos/<name>/<template>.md.
#
# A repository that fails does not stop the others. All output is logged to
# bootstrap_setup.log, and the script exits non-zero if any repository failed.
#
# Usage (from the quanta_glia directory):
#   bash scripts/bootstrap.sh --repo URL [--commit SHA] [--template NAME] [--repo URL ...]
#
# --commit and --template apply to the --repo before them. The template is
# assessment (default), feature, testing, merge or a custom one. The glia binary is taken from
# $GLIA_BIN, then ./glia, ./build/glia and PATH, and is built with `make glia`
# if none of those exist.
# ==============================================================================

SCRIPT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LOG_FILE="$(pwd)/bootstrap_setup.log"
WORKSPACE_DIR="workspace"

usage() {
    echo "Usage: bash scripts/bootstrap.sh --repo URL [--commit SHA] [--template NAME] [--repo URL ...]"
}

# --- Arguments ---
# Parallel arrays: COMMITS[i] and TEMPLATES[i] belong to REPOS[i], empty if not given.
REPOS=()
COMMITS=()
TEMPLATES=()
while [ $# -gt 0 ]; do
    case "$1" in
        --repo)
            if [ -z "${2:-}" ]; then echo "❌ ERROR: --repo needs a repository URL or path." >&2; usage >&2; exit 2; fi
            REPOS+=("$2")
            COMMITS+=("")
            TEMPLATES+=("")
            shift 2
            ;;
        --commit)
            if [ -z "${2:-}" ]; then echo "❌ ERROR: --commit needs a commit." >&2; usage >&2; exit 2; fi
            if [ ${#REPOS[@]} -eq 0 ]; then echo "❌ ERROR: --commit must follow a --repo." >&2; usage >&2; exit 2; fi
            COMMITS[${#REPOS[@]}-1]="$2"
            shift 2
            ;;
        --template)
            if [ -z "${2:-}" ]; then echo "❌ ERROR: --template needs a template name." >&2; usage >&2; exit 2; fi
            if [ ${#REPOS[@]} -eq 0 ]; then echo "❌ ERROR: --template must follow a --repo." >&2; usage >&2; exit 2; fi
            TEMPLATES[${#REPOS[@]}-1]="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "❌ ERROR: Unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

if [ ${#REPOS[@]} -eq 0 ]; then
    echo "❌ ERROR: No repositories given." >&2
    usage >&2
    exit 2
fi

# --- Dependency Check ---
true > "$LOG_FILE"

if ! command -v git &> /dev/null; then
    echo "❌ ERROR: git could not be found." | tee -a "$LOG_FILE"
    echo "   Please install git and ensure it is in your PATH." | tee -a "$LOG_FILE"
    exit 1
fi

# An older glia would ignore these flags and report success without cloning anything.
supports_repo() {
    "$1" workflow help < /dev/null 2> /dev/null | grep -q -e '--template'
}

find_glia() {
    local candidate
    for candidate in "${GLIA_BIN:-}" "$SCRIPT_ROOT/glia" "$SCRIPT_ROOT/build/glia" "$(command -v glia)"; do
        if [ -n "$candidate" ] && [ -f "$candidate" ] && [ -x "$candidate" ] && supports_repo "$candidate"; then
            echo "$candidate"
            return 0
        fi
    done
}

GLIA="$(find_glia)"
if [ -z "$GLIA" ]; then
    echo "Building the glia binary..." | tee -a "$LOG_FILE"
    if ! make -C "$SCRIPT_ROOT" glia >> "$LOG_FILE" 2>&1; then
        echo "❌ ERROR: Failed to build glia. Check '$LOG_FILE' for details." | tee -a "$LOG_FILE"
        exit 1
    fi
    GLIA="$SCRIPT_ROOT/glia"
fi

# --- Script Logic ---
echo "🚀 Starting QuantaGlia workspace bootstrap..." | tee -a "$LOG_FILE"
echo "Full log will be saved to: $LOG_FILE" | tee -a "$LOG_FILE"
echo "Using glia: $GLIA" | tee -a "$LOG_FILE"
echo "--------------------------------------------------" | tee -a "$LOG_FILE"

SUCCESS_COUNT=0
FAIL_COUNT=0

for i in "${!REPOS[@]}"; do
    repo="${REPOS[$i]}"
    commit="${COMMITS[$i]}"
    args=(workflow --repo "$repo")
    [ -n "$commit" ] && args+=(--commit "$commit")
    [ -n "${TEMPLATES[$i]}" ] && args+=(--template "${TEMPLATES[$i]}")

    echo "Setting up '$repo'${commit:+ at $commit}..." | tee -a "$LOG_FILE"
    # stdin is closed so a fully completed list cannot wait on the archive prompt.
    if "$GLIA" "${args[@]}" < /dev/null >> "$LOG_FILE" 2>&1; then
        echo "✅ Ready: '$repo'." | tee -a "$LOG_FILE"
        ((SUCCESS_COUNT++))
    else
        echo "❌ ERROR: Failed to set up '$repo'." | tee -a "$LOG_FILE"
        echo "   Check '$LOG_FILE' for details." | tee -a "$LOG_FILE"
        ((FAIL_COUNT++))
    fi
    echo "--------------------------------------------------" | tee -a "$LOG_FILE"
done

echo "Summary:" | tee -a "$LOG_FILE"
echo "  - Ready:  $SUCCESS_COUNT" | tee -a "$LOG_FILE"
echo "  - Failed: $FAIL_COUNT" | tee -a "$LOG_FILE"
echo "Workspace: $(pwd)/$WORKSPACE_DIR/" | tee -a "$LOG_FILE"
echo "Task lists: glia workflow --repo <name>" | tee -a "$LOG_FILE"

if [ "$FAIL_COUNT" -gt 0 ]; then
    echo "⚠️ Some repositories failed. Please review '$LOG_FILE'." | tee -a "$LOG_FILE"
    exit 1
fi

echo "🎉 Bootstrap complete!" | tee -a "$LOG_FILE"
