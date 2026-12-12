#!/bin/sh
# ==============================================================================
# QuantaGlia Installer Wrapper (Linux / macOS / WSL / Git Bash)
#
# Delegates to the repository's root install.sh when run from a local checkout,
# or downloads and runs it when invoked standalone.
#
# Usage:
#   sh scripts/install.sh [OPTIONS]
# ==============================================================================

set -eu

INSTALLER_URL="${GLIA_INSTALLER_URL:-https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh}"

if [ -f "$0" ]; then
    SCRIPT_DIR=$(cd "$(dirname "$0")" 2>/dev/null && pwd || printf '')
    if [ -n "$SCRIPT_DIR" ] && [ -f "${SCRIPT_DIR}/../install.sh" ]; then
        exec sh "${SCRIPT_DIR}/../install.sh" "$@"
    fi
fi

TMP_SCRIPT=$(mktemp "${TMPDIR:-/tmp}/quanta_glia-install.XXXXXX.sh")
trap 'rm -f "$TMP_SCRIPT"' EXIT INT TERM

if command -v curl >/dev/null 2>&1; then
    curl -fsSL "$INSTALLER_URL" -o "$TMP_SCRIPT"
elif command -v wget >/dev/null 2>&1; then
    wget -qO "$TMP_SCRIPT" "$INSTALLER_URL"
else
    printf 'Error: curl or wget is required to download %s\n' "$INSTALLER_URL" >&2
    exit 1
fi

sh "$TMP_SCRIPT" "$@"
