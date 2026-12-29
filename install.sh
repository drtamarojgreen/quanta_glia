#!/bin/sh
# ==============================================================================
# QuantaGlia Standalone Installer (Linux / macOS / WSL / Git Bash)
#
# Installs the `glia` binary and its rules.xml from any directory, either from
# an existing local checkout or by automatically cloning QuantaGlia.
#
# Quick install from anywhere:
#   curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh
#
# Or with options:
#   curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh -s -- --bin-dir "$HOME/.local/bin"
#
# Local install from any working directory:
#   sh /path/to/quanta_glia/install.sh
# ==============================================================================

set -eu

DEFAULT_TISSDB_URL="https://github.com/drtamarojgreen/quanta_tissu.git"
DEFAULT_REPO_URL="https://github.com/drtamarojgreen/quanta_glia.git"
PATH_MARKER="# Added by QuantaGlia installer"

# --- Color / output helpers ---
init_colors() {
    if [ -t 1 ] && [ -z "${NO_COLOR:-}" ]; then
        C_RED=$(printf '\033[0;31m')
        C_GREEN=$(printf '\033[0;32m')
        C_YELLOW=$(printf '\033[0;33m')
        C_BLUE=$(printf '\033[0;34m')
        C_NC=$(printf '\033[0m')
    else
        C_RED=""
        C_GREEN=""
        C_YELLOW=""
        C_BLUE=""
        C_NC=""
    fi
}

info() {
    printf '%s%s%s\n' "$C_BLUE" "$1" "$C_NC"
}

step() {
    printf '\n%s%s%s\n' "$C_YELLOW" "$1" "$C_NC"
}

ok() {
    printf '%s[ok]%s %s\n' "$C_GREEN" "$C_NC" "$1"
}

warn() {
    printf '%s[warn]%s %s\n' "$C_YELLOW" "$1" "$C_NC" >&2
}

die() {
    printf '%s[error]%s %s\n' "$C_RED" "$C_NC" "$1" >&2
    exit 1
}

usage() {
    cat <<EOF
QuantaGlia (glia) Installer

Usage:
  sh install.sh [OPTIONS]
  curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh -s -- [OPTIONS]

Options:
  --bin-dir DIR     Directory to install glia, sorrel and visionlint (default: \$HOME/.local/bin)
  --prefix DIR      Install prefix; sets bin dir to DIR/bin
  --glia-home DIR   Directory for glia data/rules.xml (default: \$GLIA_HOME or \$HOME/.glia)
  --source DIR      Build from a specific local quanta_glia checkout
  --repo URL        Git repository URL to clone (default: ${DEFAULT_REPO_URL})
  --ref REF         Git branch, tag, or commit SHA to install
  --with-tests      Build and run sorrel_test verification suite before installing
  --no-path         Do not modify shell profile files to add bin dir to PATH
  --uninstall       Remove glia, sorrel and visionlint from the bin dir (with the TissDB plugin on,
                    its database is exported into the data directory first)
  --with-tissdb     Install TissDB before glia, and turn the TissDB plugin on
  --tissdb-source DIR      A quanta_tissu checkout to build TissDB from (default: clone
                           ${DEFAULT_TISSDB_URL} into \$GLIA_HOME/tissdb/src)
  --tissdb-port N          The port for TissDB (default: 9876)
  --tissdb-repository DIR  The repository whose data directory goes into TissDB (default:
                           the glia checkout being installed, unless it is a temporary clone)
  -h, --help        Show this help message

Environment variables:
  GLIA_BIN_DIR, GLIA_HOME, GLIA_SOURCE_DIR, GLIA_REPO_URL, GLIA_REF,
  GLIA_WITH_TESTS=1, GLIA_NO_PATH=1, GLIA_WITH_TISSDB=1, GLIA_TISSDB_SOURCE,
  GLIA_TISSDB_PORT, GLIA_TISSDB_REPOSITORY
EOF
}

expand_tilde() {
    case "$1" in
        "~") printf '%s\n' "$HOME" ;;
        "~/"*) printf '%s\n' "$HOME/${1#~/}" ;;
        *) printf '%s\n' "$1" ;;
    esac
}

is_quanta_glia_repo() {
    [ -n "$1" ] &&
        [ -f "$1/CMakeLists.txt" ] &&
        [ -f "$1/src/app/glia_main.cpp" ] &&
        [ -f "$1/data/rules.xml" ]
}

# The top of a quanta_tissu checkout, given it or its tissdb directory.
tissdb_checkout() {
    for candidate in "$1" "$1/.."; do
        if [ -f "$candidate/tissdb/Makefile" ] && [ -f "$candidate/tissdb/main.cpp" ] && [ -d "$candidate/quanta_tissu" ]; then
            (cd "$candidate" && pwd)
            return 0
        fi
    done
    return 1
}

# Whether something answers on the port of this computer. Unknown (2) without curl or wget.
port_in_use() {
    if command -v curl >/dev/null 2>&1; then
        curl -s -o /dev/null --max-time 2 "http://127.0.0.1:$1/"
        [ $? -ne 7 ]
        return $?
    fi
    if command -v wget >/dev/null 2>&1; then
        wget -q -T 2 -t 1 -O /dev/null "http://127.0.0.1:$1/" 2>/dev/null
        [ $? -ne 4 ]
        return $?
    fi
    return 2
}

# A line of glia tissdb status, such as tissdb_plugin_on.
tissdb_fact() {
    GLIA_HOME="$GLIA_HOME_DIR" "$1" tissdb status 2>/dev/null | sed -n "s/^$2 = //p"
}

detect_cores() {
    if command -v nproc >/dev/null 2>&1; then
        nproc 2>/dev/null || printf '1\n'
    elif command -v sysctl >/dev/null 2>&1; then
        sysctl -n hw.ncpu 2>/dev/null || printf '1\n'
    elif command -v getconf >/dev/null 2>&1; then
        getconf _NPROCESSORS_ONLN 2>/dev/null || printf '1\n'
    else
        printf '1\n'
    fi
}

is_windows_shell() {
    case "$(uname -s 2>/dev/null || printf '')" in
        MINGW*|MSYS*|CYGWIN*) return 0 ;;
        *) return 1 ;;
    esac
}

clone_source() {
    clone_url="$1"
    clone_ref="$2"
    clone_dest="$3"

    command -v git >/dev/null 2>&1 || die "git is required to download QuantaGlia. Install git or pass --source <local-checkout>."

    if [ -n "$clone_ref" ]; then
        info "Cloning ${clone_url} (ref: ${clone_ref})..."
        if git clone --depth 1 --branch "$clone_ref" "$clone_url" "$clone_dest" >/dev/null 2>&1; then
            return 0
        fi
        rm -rf "$clone_dest"
        mkdir -p "$clone_dest"
        git -C "$clone_dest" init -q
        git -C "$clone_dest" remote add origin "$clone_url"
        if git -C "$clone_dest" fetch --depth 1 origin "$clone_ref" >/dev/null 2>&1; then
            git -C "$clone_dest" checkout -q --detach FETCH_HEAD
            return 0
        fi
        git -C "$clone_dest" fetch origin >/dev/null 2>&1 || die "Failed to fetch ref '${clone_ref}' from ${clone_url}."
        git -C "$clone_dest" checkout -q --detach "$clone_ref" || die "Failed to check out ref '${clone_ref}'."
    else
        info "Cloning ${clone_url}..."
        git clone --depth 1 "$clone_url" "$clone_dest" || die "Failed to clone ${clone_url}."
    fi
}

install_rules_file() {
    rules_src="$1"
    rules_home="$2"
    rules_dest="${rules_home}/rules.xml"

    mkdir -p "$rules_home"
    if [ -f "$rules_dest" ]; then
        if cmp -s "$rules_src" "$rules_dest"; then
            ok "Rules already up to date at ${rules_dest}"
            return 0
        fi
        cp "$rules_dest" "${rules_dest}.bak"
        cp "$rules_src" "$rules_dest"
        ok "Updated ${rules_dest} (previous copy backed up to ${rules_dest}.bak)"
    else
        cp "$rules_src" "$rules_dest"
        ok "Installed rules to ${rules_dest}"
    fi
}

path_contains_dir() {
    target_dir="$1"
    real_target=$(cd "$target_dir" 2>/dev/null && pwd || printf '%s' "$target_dir")

    old_ifs="$IFS"
    IFS=":"
    for entry in $PATH; do
        [ -n "$entry" ] || continue
        if [ "$entry" = "$target_dir" ] || [ "$entry" = "$real_target" ]; then
            IFS="$old_ifs"
            return 0
        fi
        if [ -d "$entry" ]; then
            real_entry=$(cd "$entry" 2>/dev/null && pwd || printf '%s' "$entry")
            if [ "$real_entry" = "$real_target" ]; then
                IFS="$old_ifs"
                return 0
            fi
        fi
    done
    IFS="$old_ifs"
    return 1
}

append_path_line() {
    rc_file="$1"
    path_line="$2"
    check_dir="$3"

    rc_parent=$(dirname "$rc_file")
    [ -d "$rc_parent" ] || mkdir -p "$rc_parent"

    if [ -f "$rc_file" ] && grep -Fq "$check_dir" "$rc_file" 2>/dev/null; then
        ok "PATH entry for ${check_dir} already present in ${rc_file}"
        return 0
    fi

    {
        printf '\n%s\n' "$PATH_MARKER"
        printf '%s\n' "$path_line"
    } >> "$rc_file"
    ok "Added ${check_dir} to ${rc_file}"
}

configure_shell_path() {
    target_bin="$1"

    if path_contains_dir "$target_bin"; then
        ok "${target_bin} is already in your PATH"
        return 0
    fi

    shell_name=$(basename "${SHELL:-sh}")
    case "$shell_name" in
        zsh)
            rc_target="${ZDOTDIR:-$HOME}/.zshrc"
            append_path_line "$rc_target" "export PATH=\"${target_bin}:\$PATH\"" "$target_bin"
            ;;
        bash)
            if [ "$(uname -s 2>/dev/null || printf '')" = "Darwin" ]; then
                rc_target="$HOME/.bash_profile"
            else
                rc_target="$HOME/.bashrc"
            fi
            append_path_line "$rc_target" "export PATH=\"${target_bin}:\$PATH\"" "$target_bin"
            ;;
        fish)
            rc_target="${XDG_CONFIG_HOME:-$HOME/.config}/fish/config.fish"
            append_path_line "$rc_target" "fish_add_path \"${target_bin}\"" "$target_bin"
            ;;
        *)
            rc_target="$HOME/.profile"
            append_path_line "$rc_target" "export PATH=\"${target_bin}:\$PATH\"" "$target_bin"
            ;;
    esac

    printf '\nTo use glia in this current shell right now, run:\n'
    if [ "$shell_name" = "fish" ]; then
        printf '  set -gx PATH "%s" $PATH\n' "$target_bin"
    else
        printf '  export PATH="%s:$PATH"\n' "$target_bin"
    fi
}

main() {
    init_colors

    BIN_DIR="${GLIA_BIN_DIR:-$HOME/.local/bin}"
    GLIA_HOME_DIR="${GLIA_HOME:-$HOME/.glia}"
    SOURCE_DIR="${GLIA_SOURCE_DIR:-}"
    REPO_URL="${GLIA_REPO_URL:-$DEFAULT_REPO_URL}"
    REPO_REF="${GLIA_REF:-}"
    WITH_TESTS="${GLIA_WITH_TESTS:-0}"
    NO_PATH="${GLIA_NO_PATH:-0}"
    UNINSTALL=0
    FORCE_CLONE=0
    WITH_TISSDB="${GLIA_WITH_TISSDB:-0}"
    TISSDB_SOURCE="${GLIA_TISSDB_SOURCE:-}"
    TISSDB_PORT="${GLIA_TISSDB_PORT:-}"
    TISSDB_REPOSITORY="${GLIA_TISSDB_REPOSITORY:-}"

    if [ -n "${GLIA_REPO_URL:-}" ]; then
        FORCE_CLONE=1
    fi
    if [ -n "${GLIA_REF:-}" ]; then
        FORCE_CLONE=1
    fi

    while [ $# -gt 0 ]; do
        case "$1" in
            --bin-dir)
                [ $# -ge 2 ] || die "--bin-dir requires a directory argument"
                BIN_DIR="$2"
                shift 2
                ;;
            --bin-dir=*)
                BIN_DIR="${1#--bin-dir=}"
                shift
                ;;
            --prefix)
                [ $# -ge 2 ] || die "--prefix requires a directory argument"
                BIN_DIR="${2%/}/bin"
                shift 2
                ;;
            --prefix=*)
                BIN_DIR="${1#--prefix=}"
                BIN_DIR="${BIN_DIR%/}/bin"
                shift
                ;;
            --glia-home)
                [ $# -ge 2 ] || die "--glia-home requires a directory argument"
                GLIA_HOME_DIR="$2"
                shift 2
                ;;
            --glia-home=*)
                GLIA_HOME_DIR="${1#--glia-home=}"
                shift
                ;;
            --source)
                [ $# -ge 2 ] || die "--source requires a directory argument"
                SOURCE_DIR="$2"
                FORCE_CLONE=0
                shift 2
                ;;
            --source=*)
                SOURCE_DIR="${1#--source=}"
                FORCE_CLONE=0
                shift
                ;;
            --repo)
                [ $# -ge 2 ] || die "--repo requires a URL or path argument"
                REPO_URL="$2"
                FORCE_CLONE=1
                shift 2
                ;;
            --repo=*)
                REPO_URL="${1#--repo=}"
                FORCE_CLONE=1
                shift
                ;;
            --ref)
                [ $# -ge 2 ] || die "--ref requires a branch, tag, or commit argument"
                REPO_REF="$2"
                FORCE_CLONE=1
                shift 2
                ;;
            --ref=*)
                REPO_REF="${1#--ref=}"
                FORCE_CLONE=1
                shift
                ;;
            --with-tests)
                WITH_TESTS=1
                shift
                ;;
            --no-path)
                NO_PATH=1
                shift
                ;;
            --uninstall)
                UNINSTALL=1
                shift
                ;;
            --with-tissdb)
                WITH_TISSDB=1
                shift
                ;;
            --tissdb-source|--tissdb-port|--tissdb-repository)
                [ $# -ge 2 ] || die "$1 needs a value"
                case "$1" in
                    --tissdb-source) TISSDB_SOURCE="$2" ;;
                    --tissdb-port) TISSDB_PORT="$2" ;;
                    --tissdb-repository) TISSDB_REPOSITORY="$2" ;;
                esac
                shift 2
                ;;
            -h|--help)
                usage
                exit 0
                ;;
            *)
                die "Unknown option: $1 (run with --help for usage)"
                ;;
        esac
    done

    # Any of the TissDB options asks for TissDB.
    if [ -n "${TISSDB_SOURCE}${TISSDB_PORT}${TISSDB_REPOSITORY}" ]; then
        WITH_TISSDB=1
    fi
    TISSDB_PORT="${TISSDB_PORT:-9876}"
    case "$TISSDB_PORT" in
        *[!0-9]*|"") die "--tissdb-port needs a number from 1024 to 65535, not '${TISSDB_PORT}'" ;;
    esac
    if [ "$TISSDB_PORT" -lt 1024 ] || [ "$TISSDB_PORT" -gt 65535 ]; then
        die "--tissdb-port needs a number from 1024 to 65535, not '${TISSDB_PORT}'"
    fi
    if [ -n "$TISSDB_SOURCE" ]; then
        TISSDB_SOURCE=$(expand_tilde "$TISSDB_SOURCE")
    fi
    if [ -n "$TISSDB_REPOSITORY" ]; then
        TISSDB_REPOSITORY=$(expand_tilde "$TISSDB_REPOSITORY")
    fi

    BIN_DIR=$(expand_tilde "$BIN_DIR")
    GLIA_HOME_DIR=$(expand_tilde "$GLIA_HOME_DIR")
    if [ -n "$SOURCE_DIR" ]; then
        SOURCE_DIR=$(expand_tilde "$SOURCE_DIR")
    fi

    BIN_NAME="glia"
    BIN_EXT=""
    if is_windows_shell; then
        BIN_NAME="glia.exe"
        BIN_EXT=".exe"
    fi
    # What the Sips and VisionLint panels run. They are built with glia and installed beside it.
    COMPANIONS="sorrel visionlint"

    if [ "$UNINSTALL" -eq 1 ]; then
        target_bin="${BIN_DIR}/${BIN_NAME}"
        # The data goes back into the data directory, with a backup, before glia goes.
        if [ -x "$target_bin" ] && [ "$(tissdb_fact "$target_bin" tissdb_plugin_on)" = "1" ]; then
            info "The TissDB plugin is on: exporting its database into the data directory first..."
            GLIA_HOME="$GLIA_HOME_DIR" "$target_bin" tissdb off --yes ||
                die "The TissDB plugin couldn't be turned off, so nothing was removed."
        fi
        if [ -f "$target_bin" ]; then
            rm -f "$target_bin"
            ok "Removed ${target_bin}"
        else
            warn "No installed binary found at ${target_bin}"
        fi
        for companion in $COMPANIONS; do
            companion_bin="${BIN_DIR}/${companion}${BIN_EXT}"
            if [ -f "$companion_bin" ]; then
                rm -f "$companion_bin"
                ok "Removed ${companion_bin}"
            fi
        done
        printf 'Note: user data in %s was left untouched.\n' "$GLIA_HOME_DIR"
        exit 0
    fi

    info "===================================================="
    info "              QuantaGlia (glia) Installer           "
    info "===================================================="

    WORK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/quanta_glia-install.XXXXXX")
    cleanup() {
        rm -rf "$WORK_DIR"
    }
    trap cleanup EXIT INT TERM

    STEP=0
    STEPS=5
    if [ "$WITH_TISSDB" -eq 1 ]; then
        STEPS=8
    fi
    next_step() {
        STEP=$((STEP + 1))
        step "[${STEP}/${STEPS}] $1"
    }

    # --- Step 1: Locate or fetch source ---
    next_step "Locating QuantaGlia source..."
    RESOLVED_SRC=""
    if [ -n "$SOURCE_DIR" ]; then
        is_quanta_glia_repo "$SOURCE_DIR" || die "Directory '${SOURCE_DIR}' does not look like a QuantaGlia checkout."
        RESOLVED_SRC=$(cd "$SOURCE_DIR" && pwd)
        ok "Using local source: ${RESOLVED_SRC}"
    elif [ "$FORCE_CLONE" -eq 0 ]; then
        if [ -f "$0" ]; then
            script_dir=$(cd "$(dirname "$0")" 2>/dev/null && pwd || printf '')
            if is_quanta_glia_repo "$script_dir"; then
                RESOLVED_SRC="$script_dir"
            elif [ -n "$script_dir" ]; then
                parent_dir=$(cd "$script_dir/.." 2>/dev/null && pwd || printf '')
                if is_quanta_glia_repo "$parent_dir"; then
                    RESOLVED_SRC="$parent_dir"
                fi
            fi
        fi
        if [ -z "$RESOLVED_SRC" ] && is_quanta_glia_repo "$PWD"; then
            RESOLVED_SRC="$PWD"
        fi
        if [ -n "$RESOLVED_SRC" ]; then
            ok "Detected local checkout: ${RESOLVED_SRC}"
        fi
    fi

    if [ -z "$RESOLVED_SRC" ]; then
        RESOLVED_SRC="${WORK_DIR}/src"
        clone_source "$REPO_URL" "$REPO_REF" "$RESOLVED_SRC"
        is_quanta_glia_repo "$RESOLVED_SRC" || die "Cloned repository does not appear to contain QuantaGlia source files."
        ok "Downloaded source to temporary workspace"
    fi

    # --- TissDB comes first, as it is what most often fails ---
    if [ "$WITH_TISSDB" -eq 1 ]; then
        install_tissdb_source
        build_tissdb
    fi

    # --- Step 2: Check toolchain & build ---
    next_step "Checking toolchain and building glia..."
    CXX_BIN=""
    if command -v g++ >/dev/null 2>&1; then
        CXX_BIN="g++"
    elif command -v clang++ >/dev/null 2>&1; then
        CXX_BIN="clang++"
    elif command -v c++ >/dev/null 2>&1; then
        CXX_BIN="c++"
    fi
    [ -n "$CXX_BIN" ] || die "No C++17 compiler found (g++, clang++, or c++). Install a C++ compiler and try again."
    ok "Compiler: ${CXX_BIN}"

    JOBS=$(detect_cores)
    export GLIA_HOME="$GLIA_HOME_DIR"
    BUILT_BIN=""
    TEST_BIN=""

    if command -v cmake >/dev/null 2>&1; then
        CMAKE_VER=$(cmake --version | head -n 1)
        ok "Build system: ${CMAKE_VER}"

        BUILD_DIR="${WORK_DIR}/build"
        mkdir -p "$BUILD_DIR"

        if ! cmake -S "$RESOLVED_SRC" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release; then
            CONFIGURED=0
            if is_windows_shell; then
                for gen in "Ninja" "MinGW Makefiles" "MSYS Makefiles" "Unix Makefiles"; do
                    warn "Retrying CMake configuration with generator '${gen}'..."
                    rm -rf "$BUILD_DIR"
                    mkdir -p "$BUILD_DIR"
                    if cmake -G "$gen" -S "$RESOLVED_SRC" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release; then
                        ok "Configured CMake with generator '${gen}'"
                        CONFIGURED=1
                        break
                    fi
                done
            fi
            [ "$CONFIGURED" -eq 1 ] || die "CMake configuration failed. Ensure a C++17 toolchain (g++, clang++, MinGW-w64, or Visual Studio) is installed."
        fi
        if is_windows_shell && grep -Eq 'CMAKE_CXX_COMPILER:FILEPATH=.*(g\+\+|c\+\+)(\.exe)?$' "${BUILD_DIR}/CMakeCache.txt" 2>/dev/null; then
            if ! grep -Eq 'CMAKE_GENERATOR:INTERNAL=Visual Studio' "${BUILD_DIR}/CMakeCache.txt" 2>/dev/null; then
                cmake -S "$RESOLVED_SRC" -B "$BUILD_DIR" \
                    "-DCMAKE_EXE_LINKER_FLAGS=-static -static-libgcc -static-libstdc++"
            fi
        fi

        cmake --build "$BUILD_DIR" --target glia --config Release -j "$JOBS" ||
            cmake --build "$BUILD_DIR" --target glia --config Release

        for candidate in \
            "${BUILD_DIR}/${BIN_NAME}" \
            "${BUILD_DIR}/Release/${BIN_NAME}" \
            "${BUILD_DIR}/glia" \
            "${BUILD_DIR}/Release/glia" \
            "${BUILD_DIR}/glia.exe" \
            "${BUILD_DIR}/Release/glia.exe"; do
            if [ -f "$candidate" ]; then
                BUILT_BIN="$candidate"
                break
            fi
        done

        if [ "$WITH_TESTS" -eq 1 ]; then
            cmake --build "$BUILD_DIR" --target sorrel_test --config Release -j "$JOBS" ||
                cmake --build "$BUILD_DIR" --target sorrel_test --config Release
            for candidate in \
                "${BUILD_DIR}/sorrel_test" \
                "${BUILD_DIR}/Release/sorrel_test" \
                "${BUILD_DIR}/sorrel_test.exe" \
                "${BUILD_DIR}/Release/sorrel_test.exe"; do
                if [ -f "$candidate" ]; then
                    TEST_BIN="$candidate"
                    break
                fi
            done
        fi
    elif command -v make >/dev/null 2>&1; then
        ok "Build system: make (CMake not found; using Makefile fallback)"
        MAKE_SRC="${WORK_DIR}/make-src"
        mkdir -p "$MAKE_SRC"
        cp -R "${RESOLVED_SRC}/Makefile" "${RESOLVED_SRC}/src" "${RESOLVED_SRC}/include" \
            "${RESOLVED_SRC}/data" "${RESOLVED_SRC}/scripts" \
            "${RESOLVED_SRC}/tests" "$MAKE_SRC/"
        make -C "$MAKE_SRC" CXX="$CXX_BIN" -j "$JOBS" glia
        if [ -f "${MAKE_SRC}/${BIN_NAME}" ]; then
            BUILT_BIN="${MAKE_SRC}/${BIN_NAME}"
        elif [ -f "${MAKE_SRC}/glia" ]; then
            BUILT_BIN="${MAKE_SRC}/glia"
        fi
        if [ "$WITH_TESTS" -eq 1 ]; then
            make -C "$MAKE_SRC" CXX="$CXX_BIN" -j "$JOBS" sorrel_test
            if [ -f "${MAKE_SRC}/sorrel_test" ]; then
                TEST_BIN="${MAKE_SRC}/sorrel_test"
            elif [ -f "${MAKE_SRC}/sorrel_test.exe" ]; then
                TEST_BIN="${MAKE_SRC}/sorrel_test.exe"
            fi
        fi
    else
        die "Neither cmake nor make was found. Please install CMake (3.16+) or GNU Make and try again."
    fi

    [ -n "$BUILT_BIN" ] && [ -f "$BUILT_BIN" ] || die "Build completed without producing the glia executable."
    ok "Built ${BUILT_BIN}"

    # --- Step 3: Optional verification tests ---
    if [ "$WITH_TESTS" -eq 1 ]; then
        next_step "Running verification tests..."
        if [ -n "$TEST_BIN" ] && [ -f "$TEST_BIN" ]; then
            if (cd "$RESOLVED_SRC" && "$TEST_BIN" < /dev/null); then
                ok "Verification tests passed"
            else
                warn "Some verification tests reported failures; continuing installation."
            fi
        else
            warn "sorrel_test binary not found; skipping verification suite."
        fi
    else
        next_step "Skipping optional SDD test suite (pass --with-tests to run it)..."
    fi

    # --- Step 4: Install binary and rules ---
    next_step "Installing glia binary and rules..."
    mkdir -p "$BIN_DIR"
    BIN_DIR=$(cd "$BIN_DIR" && pwd)
    DEST_BIN="${BIN_DIR}/${BIN_NAME}"
    TMP_INSTALL="${BIN_DIR}/.${BIN_NAME}.tmp.$$"

    cp "$BUILT_BIN" "$TMP_INSTALL"
    chmod 755 "$TMP_INSTALL"
    mv -f "$TMP_INSTALL" "$DEST_BIN"
    ok "Installed binary to ${DEST_BIN}"

    BUILT_DIR=$(dirname "$BUILT_BIN")
    for companion in $COMPANIONS; do
        companion_built="${BUILT_DIR}/${companion}${BIN_EXT}"
        [ -f "$companion_built" ] || die "Build completed without producing the ${companion} executable."
        companion_tmp="${BIN_DIR}/.${companion}${BIN_EXT}.tmp.$$"
        cp "$companion_built" "$companion_tmp"
        chmod 755 "$companion_tmp"
        mv -f "$companion_tmp" "${BIN_DIR}/${companion}${BIN_EXT}"
        ok "Installed ${companion} to ${BIN_DIR}/${companion}${BIN_EXT}"
    done

    install_rules_file "${RESOLVED_SRC}/data/rules.xml" "$GLIA_HOME_DIR"

    if [ "$WITH_TISSDB" -eq 1 ]; then
        turn_tissdb_on
    fi

    # --- Step 5: Configure PATH and verify execution from outside repo ---
    next_step "Configuring PATH and verifying installation..."
    if [ "$NO_PATH" -eq 0 ]; then
        configure_shell_path "$BIN_DIR"
    else
        ok "Skipped PATH modification (--no-path)"
    fi

    SMOKE_DIR="${WORK_DIR}/verify"
    mkdir -p "$SMOKE_DIR"
    ABOUT_OUT=$(cd "$SMOKE_DIR" && GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" about) ||
        die "Installed binary failed smoke test ('glia about')."
    (cd "$SMOKE_DIR" && GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" help >/dev/null) ||
        die "Installed binary failed smoke test ('glia help')."
    (cd "$SMOKE_DIR" && GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" plan status >/dev/null) ||
        die "Installed binary failed smoke test ('glia plan status')."
    (cd "$SMOKE_DIR" && printf 'q\n' | GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" status >/dev/null) ||
        die "Installed binary failed smoke test ('glia status')."

    ok "Verified executable: $(printf '%s' "$ABOUT_OUT" | head -n 1)"
    if [ "$WITH_TISSDB" -eq 1 ] && [ "$TISSDB_EXPECTED_ON" -eq 1 ]; then
        [ "$(tissdb_fact "$DEST_BIN" tissdb_plugin_on)" = "1" ] || die "The TissDB plugin isn't on after installing."
        [ "$(tissdb_fact "$DEST_BIN" tissdb_server_answers)" = "1" ] || die "The TissDB server doesn't answer on port ${TISSDB_PORT}."
        ok "Verified TissDB: the plugin is on, and the server answers on port ${TISSDB_PORT}"
    fi

    printf '\n%s====================================================%s\n' "$C_GREEN" "$C_NC"
    printf '%s   QuantaGlia is installed and ready to run!        %s\n' "$C_GREEN" "$C_NC"
    printf '%s====================================================%s\n' "$C_GREEN" "$C_NC"
    printf 'Binary:  %s\n' "$DEST_BIN"
    printf 'Rules:   %s/rules.xml\n' "$GLIA_HOME_DIR"
    printf 'Run TUI: glia              (press 0 for the Planning panel, H for keys, Q to quit)\n'
    printf 'Agent:   glia plan status  (edit ~/.glia/workflow/workflow.md concurrently)\n'
    printf 'Help:    glia --help\n'
    if [ "$WITH_TISSDB" -eq 1 ]; then
        printf 'TissDB:  %s\n' "$TISSDB_SUMMARY"
    fi
    printf '\n'
}

# --- With --with-tissdb: the source and the build, before glia's ---
install_tissdb_source() {
    next_step "Locating the TissDB source..."
    TISSDB_EXPECTED_ON=0
    # A port in use is found out now, before anything is built. Glia's own server can use its port.
    if [ "$(tissdb_fact "${BIN_DIR}/${BIN_NAME}" tissdb_plugin_on 2>/dev/null)" != "1" ]; then
        port_state=0
        port_in_use "$TISSDB_PORT" || port_state=$?
        case $port_state in
            0) die "Port ${TISSDB_PORT} is in use. Give another with --tissdb-port." ;;
            2) warn "Neither curl nor wget was found, so port ${TISSDB_PORT} wasn't checked." ;;
        esac
    fi
    if [ -n "$TISSDB_SOURCE" ]; then
        TISSDB_SRC=$(tissdb_checkout "$TISSDB_SOURCE") ||
            die "'${TISSDB_SOURCE}' isn't a quanta_tissu checkout: it needs tissdb/Makefile, tissdb/main.cpp and quanta_tissu/."
        ok "Using the TissDB source at ${TISSDB_SRC}"
        return
    fi
    TISSDB_SRC="${GLIA_HOME_DIR}/tissdb/src"
    if tissdb_checkout "$TISSDB_SRC" >/dev/null; then
        ok "Using the TissDB source cloned before, at ${TISSDB_SRC}"
        return
    fi
    command -v git >/dev/null 2>&1 || die "git is needed to clone TissDB. Install git, or give --tissdb-source DIR."
    mkdir -p "${GLIA_HOME_DIR}/tissdb"
    rm -rf "${TISSDB_SRC}.new"
    info "Cloning ${DEFAULT_TISSDB_URL}..."
    git clone --depth 1 "$DEFAULT_TISSDB_URL" "${TISSDB_SRC}.new" || die "Failed to clone ${DEFAULT_TISSDB_URL}."
    tissdb_checkout "${TISSDB_SRC}.new" >/dev/null || die "The clone isn't a quanta_tissu checkout."
    rm -rf "$TISSDB_SRC"
    mv "${TISSDB_SRC}.new" "$TISSDB_SRC"
    ok "Cloned TissDB into ${TISSDB_SRC}"
}

build_tissdb() {
    next_step "Building TissDB (a few minutes)..."
    TISSDB_MAKE=""
    for candidate in make mingw32-make gmake; do
        if command -v "$candidate" >/dev/null 2>&1; then
            TISSDB_MAKE="$candidate"
            break
        fi
    done
    [ -n "$TISSDB_MAKE" ] || die "make is needed to build TissDB, with a C++17 compiler."
    TISSDB_BUILD="${GLIA_HOME_DIR}/tissdb/build"
    mkdir -p "$TISSDB_BUILD"
    if ! "$TISSDB_MAKE" -C "${TISSDB_SRC}/tissdb" "BUILD_DIR=${TISSDB_BUILD}" all > "${GLIA_HOME_DIR}/tissdb/build.log" 2>&1; then
        tail -n 8 "${GLIA_HOME_DIR}/tissdb/build.log" >&2
        die "TissDB didn't build, so glia wasn't installed. The whole output is in ${GLIA_HOME_DIR}/tissdb/build.log."
    fi
    [ -f "${TISSDB_BUILD}/tissdb${BIN_EXT}" ] || die "TissDB's build made no ${TISSDB_BUILD}/tissdb${BIN_EXT}."
    ok "Built ${TISSDB_BUILD}/tissdb${BIN_EXT}"
}

# The plugin is turned on by glia itself, as File > Plugins does it. It is the default from now on.
turn_tissdb_on() {
    next_step "Turning the TissDB plugin on..."
    on=$(tissdb_fact "$DEST_BIN" tissdb_plugin_on)
    installed=$(tissdb_fact "$DEST_BIN" tissdb_installed)
    if [ "$on" = "1" ]; then
        # Importing again would put the files over records changed in TissDB.
        GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" tissdb restart || { warn "TissDB couldn't be restarted."; exit 3; }
        TISSDB_EXPECTED_ON=1
        TISSDB_SUMMARY="on: the new server holds the records it had"
        return
    fi
    if [ "$installed" = "1" ]; then
        ok "The TissDB plugin was installed before and is off. 'glia tissdb on' restores a backup or installs afresh."
        TISSDB_SUMMARY="installed, off: run 'glia tissdb on' to restore a backup or install afresh"
        return
    fi
    repository="$TISSDB_REPOSITORY"
    case "$RESOLVED_SRC" in
        "$WORK_DIR"/*) ;;                  # a temporary clone, removed at the end
        *) [ -n "$repository" ] || repository="$RESOLVED_SRC" ;;
    esac
    if [ -z "$repository" ]; then
        warn "glia was installed from a temporary clone, so there is no repository to keep in TissDB."
        TISSDB_SUMMARY="built: run 'glia tissdb on' in your glia checkout to turn it on"
        return
    fi
    [ -d "$repository/data" ] || die "'${repository}' has no data directory to keep in TissDB."
    if ! (cd "$repository" && GLIA_HOME="$GLIA_HOME_DIR" "$DEST_BIN" tissdb on --source=local "--path=${TISSDB_SRC}" "--port=${TISSDB_PORT}" --yes); then
        warn "glia is installed, but the TissDB plugin couldn't be turned on. It stays off."
        exit 3
    fi
    TISSDB_EXPECTED_ON=1
    TISSDB_SUMMARY="on: ${repository}/data is kept in TissDB on port ${TISSDB_PORT}"
}

main "$@"
