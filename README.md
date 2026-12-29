# QuantaGlia: Dynamic Knowledge Pruner

> **Disclaimer:** Part of this README describes where QuantaGlia is going. The dashboard, the `glia`, `sorrel` and `visionlint` commands described below, the bootstrapper and the pruner work. These don't yet:
>
> - Repository spawning, the knowledge curator and trigger-based behavior aren't implemented.
> - `glia annotate` looks for three words and the headings in Markdown files, then discards what it finds.
> - `glia genome` writes a mock payload.
> - The pruner's usage, redundancy and ethics scores are fixed values, so age alone decides what it archives.

---

See [CHANGELOG.md](CHANGELOG.md) for what has changed in each release. The dashboard shows it on its Changelog page (`7`).

## ✨ Latest features

| Feature | What it does | Where |
|---------|--------------|-------|
| [Timed sips](#timed-sips) | Development in small increments, each with a targeted test, a time limit and a completion time in the checkout | `sorrel sip` |
| [Sips panel](#sips-panel) | Shows the completed sips, when each was completed and how long it took | Work menu, `$`, or `sorrel sips` |
| [VisionLint panel](#visionlint-panel) | Shows the errors and warnings of a build or test log, and can try fixes in copies of the project | Work menu, `@`, or `visionlint --report LOG` |
| [TissDB plugin](#tissdb-plugin) | Keeps the data directory in a TissDB database, installed from a local checkout or the repository | File > Plugins, or `glia tissdb on` |
| [Update Local](#update-local) | Mirrors an untracked source directory into a local repository, then asks to commit | Workspace, `U`, or `glia update-local` |
| [Taskbox](#taskbox) | Tasks with time frames on a timeline, with bars to drag and warnings when late | Work menu, `J` |
| [Workflows](#workflows) | Edits workflow templates and sends their tasks to the Taskbox | Work menu, `Z` |
| [Plan to Taskbox](#plan-to-taskbox) | Turns lines selected in the shared plan into tasks | Plan (`0`), `t` or a right-click |
| [Archive limit](#pruning) | Archives by the date of the newest file. The limit is 10 years in this repository | `pruning.age_threshold_days` in `config.yaml` |
| Version | Prints the version without needing rules or writing files | `glia --version`, `sorrel --version` |

**Upgrading:** install again with `sh install.sh` or `install.ps1`. The panels need the `sorrel` and `visionlint` that come with `glia`, Update Local needs the new `rules.xml`, and an older `glia` ignores the archive limit and `--dry-run`.

## 🚀 Quickstart

Get up and running with QuantaGlia from any directory.

1.  **Install `glia`, `sorrel` and `visionlint` (no manual clone required):**
    - **Linux / macOS / WSL / Git Bash:**
      ```bash
      curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh
      ```
    - **Windows (PowerShell):**
      ```powershell
      irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
      ```
    Verify the installation with `glia --version` and `glia --help` (see [Build and Installation](#️-build-and-installation-quantaglia-c-toolkit) for all options and local installation instructions).

2.  **Clone the repository (optional, for workspace scripts & development):**
    ```bash
    git clone https://github.com/drtamarojgreen/quanta_glia.git
    cd quanta_glia
    ```

3.  **Run the bootstrap script:**
    Name each repository to set up. Each is cloned into `workspace/` and gets a task list (see [Repository task lists](#repository-task-lists)). The [command reference](docs/instructions.md) lists every command.
    ```bash
    bash scripts/bootstrap.sh --repo https://github.com/org/project.git
    ```

4.  **Perform a dry run of the pruner:**
    This shows what would be pruned, without pruning anything. `glia init` makes the knowledge base first, as a new clone has none and the dry run exits 1 without it.
    ```bash
    glia init
    python3 scripts/pruner.py --dry-run
    ```

---

## 🛠️ Build and Installation (QuantaGlia C++ Toolkit)

`glia` and its companions `sorrel` and `visionlint` are compiled natively from C++ source files, ensuring extreme performance, low resource footprints, and platform-native integration.

We provide automated installation tools and explicit manual guidelines for **Linux, macOS, and Windows**.

### 📋 Prerequisites

Ensure you have the following installed on your system:
- **Git** (required when installing from outside an existing checkout)
- **CMake** (v3.16 or newer; on Linux/macOS, GNU `make` is also supported as a fallback)
- **C++ Compiler** with C++17 support:
  - **Linux:** GCC (g++ 9+) or Clang (clang++ 9+)
  - **macOS:** Xcode Command Line Tools / Clang
  - **Windows:** Visual Studio 2022 (with "Desktop development with C++" workload) or MinGW-w64

---

### ⚡ Running the Installer Script (From Any Location)

The root installer scripts (`install.sh` for Linux/macOS/WSL/Git Bash and `install.ps1` for cross-platform PowerShell on Windows/Linux/macOS) handle the entire setup automatically:
1. Locate an existing local checkout (or clone QuantaGlia into a temporary directory if run outside a checkout).
2. Auto-detect the available C++17 toolchain (Visual Studio, Ninja, MinGW-w64 Makefiles, or GNU Make) and compile the release `glia`, `sorrel` and `visionlint` binaries (statically linked under MinGW on Windows so it runs in any terminal).
3. Install the three of them (`.exe` on Windows) to `$HOME/.local/bin` (Linux/macOS) or `%USERPROFILE%\.glia\bin` (Windows) and install `data/rules.xml` to `~/.glia/rules.xml`.
4. Add the install directory to your `PATH` and run smoke checks (`glia about`, `glia help`, `glia plan status`, and `glia status`).

#### Remote One-Line Install (No Clone Required)

- **Linux / macOS / WSL / Git Bash (`curl`):**
  ```bash
  curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh
  ```
  *(Or with `wget`: `wget -qO- https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh`)*

- **Windows (PowerShell):**
  ```powershell
  irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
  ```

#### Running the Script Locally (From Any Working Directory)

- **Linux / macOS / WSL / Git Bash:**
  ```bash
  # From inside the repository:
  sh install.sh

  # From any other directory:
  sh /path/to/quanta_glia/install.sh
  ```
- **Windows:**
  ```powershell
  # From inside the repository:
  powershell -ExecutionPolicy Bypass -File install.ps1

  # From any other directory:
  powershell -ExecutionPolicy Bypass -File C:\path\to\quanta_glia\install.ps1
  ```
  *(Or double-click / run `scripts\install.bat`.)*

#### Passing Options & Examples

With `curl | sh`, pass flags after `sh -s --`. With `irm | iex`, set environment variables before running (or download/invoke `install.ps1` directly with PowerShell flags):

```bash
# Install to a custom bin directory and run the SDD verification suite
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh -s -- --bin-dir "$HOME/bin" --with-tests

# Install a specific branch, tag, or commit SHA
sh install.sh --ref main

# Uninstall glia, sorrel and visionlint
sh install.sh --uninstall
```

```powershell
# Piped install with custom settings via environment variables
$env:GLIA_BIN_DIR = "$HOME\bin"; $env:GLIA_REF = "main"
irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex

# Local install with CLI parameters
powershell -ExecutionPolicy Bypass -File install.ps1 -BinDir "$HOME\bin" -WithTests

# Uninstall glia.exe, sorrel.exe and visionlint.exe
powershell -ExecutionPolicy Bypass -File install.ps1 -Uninstall
```

| `install.sh` Flag | `install.ps1` Parameter | Environment Variable | Description |
|-------------------|-------------------------|----------------------|-------------|
| `--bin-dir DIR` | `-BinDir DIR` | `GLIA_BIN_DIR` | Directory to install `glia`, `sorrel` and `visionlint` (default: `~/.local/bin` on Unix, `~/.glia/bin` on Windows) |
| `--prefix DIR` | `-Prefix DIR` | — | Install prefix; installs the binaries into `DIR/bin` |
| `--glia-home DIR` | `-GliaHome DIR` | `GLIA_HOME` | Directory for `rules.xml` and workflow data (default: `~/.glia`) |
| `--source DIR` | `-SourceDir DIR` | `GLIA_SOURCE_DIR` | Build from a specific local QuantaGlia checkout |
| `--repo URL` | `-RepoUrl URL` | `GLIA_REPO_URL` | Git repository URL to clone (default: `https://github.com/drtamarojgreen/quanta_glia.git`) |
| `--ref REF` | `-Ref REF` | `GLIA_REF` | Git branch, tag, or commit SHA to install |
| `--with-tests` | `-WithTests` | `GLIA_WITH_TESTS=1` | Build and run `sorrel_test` before installing |
| `--no-path` | `-NoPath` | `GLIA_NO_PATH=1` | Skip modifying shell profile files / User `PATH` |
| `--with-tissdb` | `-WithTissdb` | `GLIA_WITH_TISSDB=1` | Install [TissDB](#tissdb-plugin) before glia, and turn the TissDB plugin on |
| `--tissdb-source DIR` | `-TissdbSource DIR` | `GLIA_TISSDB_SOURCE` | A quanta_tissu checkout to build TissDB from (default: clone it into `~/.glia/tissdb/src`) |
| `--tissdb-port N` | `-TissdbPort N` | `GLIA_TISSDB_PORT` | TissDB's port (default: 9876). A port in use stops the installer before it builds anything |
| `--tissdb-repository DIR` | `-TissdbRepository DIR` | `GLIA_TISSDB_REPOSITORY` | Whose `data` directory goes into TissDB (default: the checkout being installed, unless it is a temporary clone) |
| `--uninstall` | `-Uninstall` | — | Remove the installed `glia`, `sorrel` and `visionlint` (leaves `~/.glia` data untouched). With the TissDB plugin on, its database is exported into the data directory first |
| `-h`, `--help` | `-Help` | — | Print installer usage information |

---

### 💻 1. Linux & macOS Installation

You can build and install QuantaGlia using our automated installer or manually.

#### Option A: Automated Installation (Recommended)
Run the standalone installer from the repository (or from any working directory by passing its path). It builds release executables of `glia`, `sorrel` and `visionlint`, installs `rules.xml` to `~/.glia`, places all three in `$HOME/.local/bin`, and updates your shell `PATH`.

```bash
sh install.sh
# or via the wrapper:
sh scripts/install.sh
```

#### Option B: Manual Compilation & Path Setup
If you prefer to perform the compilation steps manually:

1. **Compile the binaries** (this also writes `~/.glia/rules.xml`):
   ```bash
   mkdir -p build && cd build
   cmake -DCMAKE_BUILD_TYPE=Release ..
   cmake --build . --config Release -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 1)
   ```
2. **Copy the executables to your local bin directory.** Keep them together: the Sips and VisionLint panels look for the other two beside `glia`.
   ```bash
   mkdir -p "$HOME/.local/bin"
   cp glia sorrel visionlint "$HOME/.local/bin/"
   ```
3. **Configure your shell PATH:**
   - **For Zsh (default on macOS):**
     ```bash
     echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.zshrc
     source ~/.zshrc
     ```
   - **For Bash (default on most Linux distros):**
     ```bash
     echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc
     source ~/.bashrc
     ```

---

### 🪟 2. Windows Installation

You can build and install QuantaGlia under Windows via PowerShell or Developer Command Prompt.

#### Option A: Automated PowerShell Installation (Recommended)
Run the automated installation script from anywhere. It compiles standalone `glia.exe`, `sorrel.exe` and `visionlint.exe` binaries, installs `rules.xml` to `~/.glia`, copies the three to `~/.glia/bin`, and adds that folder to both your User `PATH` and current PowerShell session.

1. Open PowerShell as a standard user.
2. Run directly from the web:
   ```powershell
   irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
   ```
   Or from a local checkout:
   ```cmd
   scripts\install.bat
   ```
   *(Or via PowerShell: `powershell -ExecutionPolicy Bypass -File install.ps1`)*

#### Option B: Manual Command Prompt Compilation & Path Setup
1. Open the **Developer Command Prompt for VS 2022** (or standard cmd if MinGW is in your path).
2. **Compile the binaries:**
   ```cmd
   mkdir build
   cd build
   cmake ..
   cmake --build . --config Release
   ```
3. **Copy the binaries to an installation folder.** Keep them together. With MinGW they are in `build` itself rather than `Release`.
   ```cmd
   mkdir "%USERPROFILE%\.glia\bin"
   copy Release\glia.exe "%USERPROFILE%\.glia\bin\glia.exe"
   copy Release\sorrel.exe "%USERPROFILE%\.glia\bin\sorrel.exe"
   copy Release\visionlint.exe "%USERPROFILE%\.glia\bin\visionlint.exe"
   ```
4. **Append to your User PATH environment variable:**
   ```cmd
   setx PATH "%PATH%;%USERPROFILE%\.glia\bin"
   ```
   *(Restart your command prompt or IDE for changes to take effect).*

---

### 🔍 3. Verifying the Installation & Running the TUI

To confirm that `glia` is installed correctly and is accessible from any terminal, open a shell (on Windows, **Windows Terminal** with PowerShell is recommended for full Virtual Terminal mouse, 256-color, and UTF-8 support) and run:

```bash
glia --version      # glia 1.1.0
sorrel --version    # sorrel 1.1.0
glia --help
```

If configured correctly, this displays the available QuantaGlia commands and the dashboard's keys. `glia COMMAND --help` shows a command's arguments without running it.

#### Running the Interactive TUI & Testing the Planning Panel

1. **Launch the TUI** (Windows Terminal / PowerShell, Linux, macOS, or WSL):
   ```bash
   glia
   ```
   *(Equivalent to `glia status`. On Windows, run from Windows Terminal, PowerShell, or Command Prompt — if using Git Bash `mintty`, run `winpty glia`. Open the menus (File, Work, Monitor, Reference, Session, Macro) with the mouse, `F10`, `F9` or the Left/Right arrows, `I` to change the language, Up/Down arrows or the scroll wheel to scroll, `T` to switch themes, `H` for the full key cheat sheet, and `Q` to quit.)*
2. **Open the Shared Planning Panel:** Press **`0`** (or select **Plan** in the Work menu). By default it opens `~/.glia/workflow/workflow.md` outside your repository, with lock-free presence and activity metadata stored under `~/.glia/collab/<hash>/`.
3. **Edit live in place:** Press **`i`** (or click any line) to enter multi-line edit mode (`Enter` splits lines, arrows/`Home`/`End`/`PgUp`/`PgDn` move, `Ctrl+S` saves immediately, `Ctrl+Z`/`Ctrl+Y` undo/redo, `Esc` returns to view mode).
4. **Test real-time concurrent human + agent editing:** Keep the Planning panel open in Terminal 1, and in a second terminal window run:
   ```bash
   glia plan append --actor=agent --note="co-authoring" --text="- [ ] Concurrent agent task"
   glia plan cursor --line=5 --actor=agent --note="reviewing line 5"
   ```
   Terminal 1 merges and displays the agent's line (`A`, yellow) and live cursor (`>A`) alongside your edits (`H`, blue) automatically within ~80ms with zero lockfiles. If both sides edit the same line concurrently, both edits stay clean and color-coded inline (`H!` blue for human, `A!` orange for agent — no `<<<<<<<` conflict markers), and you can optionally click or type `c:human`, `c:agent`, or `c:both`.

---

QuantaGlia is a modular subsystem within the PrismQuanta framework designed to autonomously collect, curate, and evolve knowledge repositories through intelligent spawning and pruning. It ensures the knowledge base remains relevant, efficient, and focused on the mission at hand.

---

## 🚀 Workspace Setup and Testing

This project serves as the primary entry point for setting up and testing the entire PrismQuanta ecosystem.

### Workflow and Directory Structure

The bootstrapping and testing process is designed to create a clean, multi-repository workspace.

1.  **Initial Clone**: First, clone the `quanta_glia` repository into a dedicated workspace directory.
    ```bash
    git clone https://github.com/drtamarojgreen/quanta_glia.git
    ```

2.  **Run the Bootstrapper**: Navigate into the new directory and run `bootstrap.sh` with the repositories you want. There is no default list. `--commit` pins the repository before it to a new branch, and `--template` chooses its task list.
    ```bash
    cd quanta_glia
    bash scripts/bootstrap.sh \
        --repo https://github.com/org/one.git \
        --repo https://github.com/org/two.git --commit <sha> --template feature
    ```

3.  **Run Tests**:
    Each repository you bootstrap gets a directory in `workspace/`, which git ignores:
    ```text
    quanta_glia/
    └── workspace/
        ├── <repository>/
        └── <repository>/
    ```

    Run the tests of every repository in the workspace from the `quanta_glia` directory:
    ```bash
    bash scripts/test_workspace.sh
    ```

## 🗂️ Workflow, Taskbox, Review and Clean Commands

These commands keep a personal development workflow under `~/.glia` (set `GLIA_HOME` to use another base directory). For every `glia` command, script and build target, see the [command reference](docs/instructions.md).

| Path | Purpose |
|------|---------|
| `~/.glia/workflow/workflow.md` | Workflow, one `# heading` per stage |
| `~/.glia/workflow/repos/<name>/<template>.md` | Task list for a repository cloned with `--repo` |
| `~/.glia/workflow/taskbox.env` | Wildcards (`*1 "~/1/out.txt"`) and review terms (`review "term1" "term2"`) |
| `~/.glia/workflow/taskbox.tasks` | The dashboard Taskbox's tasks and their time frames, one tab-separated line each |
| `~/.glia/command.history` | Each command run, with its exit code and duration, for the dashboard's History and Analytics |
| `~/.glia/archive/YYYY-MM-DD-N/` | Archived workflows (N increments per date) |
| `~/.glia/rules.xml` | Command definitions, installed from `data/rules.xml` by every build |
| `data/bypass.xml` | This repository's justified exceptions to the SDD rules ([details](docs/instructions.md#bypasses)) |
| `~/.glia/workflow.conf` | Optional stage/template configuration for `workflow.md` |
| `~/.glia/templates/<name>.conf` | Custom or replacement repository templates |
| `~/.glia/collab/<hash>/` | Lock-free per-actor presence (`presence.<actor>.dat`) and activity log (`ops.log`) for the Planning panel |

In `workflow.md`, each task line starts with `*` (completed) or `-` (still queued). If the directory or file is missing, it is created from the default C++ template. That template uses the five SDLC stages `requirements`, `design`, `development`, `test` and `maintenance`. Tasks are referenced by stage alias and position: `req`, `des`, `dev`, `test` and `main`, so `dev2` is the second development task.

```bash
glia workflow                              # status (offers to archive when everything is done)
glia workflow edit                         # step through tasks; type new text + Enter to save, Enter keeps, :b back, :q quit
glia workflow edit dev2 "Add XML parser."  # replace the second development line
glia workflow delete req1                  # delete the first requirement
glia workflow add des                      # prompt for a new design step
glia workflow add des "Create a UML chart."
glia workflow update                       # cycle through tasks, answer * or - for each
glia workflow update dev1 "*"              # set one task's status (omit the sign to toggle)
glia workflow archive                      # archive now and start a fresh workflow

glia taskbox store "*1" "~/1/out.txt"      # store a wildcard in taskbox.env
glia taskbox store "*2" "~/2/out.txt"
glia taskbox list
glia taskbox compare [*1 *2]               # diff two files or directories
glia taskbox search "keyword"              # side-by-side matches (half terminal width each)
glia taskbox context "keyword"             # matches with 10 lines of context

glia review [file|wildcard]                # search the review terms (default: *1)
glia review store "term1" "term2"          # replace the review terms ("add" appends)

glia clean                                 # archive ~/.glia/workflow and reset it

glia workflow extract proj_end.tar         # unpack a repository archive from a container
glia workflow ssh proj                     # make that repository use SSH for origin
```

**Custom formats.** To use stages other than the SDLC, either replace the `stages` (`name|alias`) and `template` (`stage|task`) lists on the `workflow` command in `data/rules.xml` and rebuild, or create `~/.glia/workflow.conf`:

```text
stage plan pl
stage do
stage check chk
stage act
task plan Define the objective
```

Any `# heading` already present in `workflow.md` is also kept, and can be referenced by an unambiguous prefix of its name.

### Repository task lists

`--repo` clones a repository into `workspace/<name>` and gives it a task list made from a template. Any workflow action then applies to that list.

```bash
glia workflow --repo https://github.com/org/project.git                  # clone and create an assessment list
glia workflow --repo https://github.com/org/project.git --commit 1a2b3c --template feature
glia workflow --repo project --template feature update dev1 "*"          # work through the list
glia workflow templates                                                  # list the templates
```

`--commit` pins the checkout to that commit on a new branch, `glia/<template>-<sha>`. Running the command again switches back to the branch without resetting it, and keeps the list's progress.

| Template | Use it for | Stages |
|----------|-----------|--------|
| `assessment` (default) | Evaluating a repository | survey, analysis, report |
| `feature` | Adding a feature | requirements, design, development, test, release |
| `testing` | Improving test coverage | baseline, coverage, implementation, automation |
| `merge` | Merging a branch | preparation, verification, integration, cleanup |

Each repository keeps one list per template, at `~/.glia/workflow/repos/<name>/<template>.md`. To add a template or replace a built-in one, create `~/.glia/templates/<name>.conf`. `{repo}`, `{commit}`, `{branch}` and `{path}` are filled in when the list is created:

```text
stage review rev
task review Audit {repo} at {commit} on {branch}
```

See the [command reference](docs/instructions.md#repository-task-lists) for the details.

**Tests:** `tests/unit/test_workflow.cpp` (unit, target `test_workflow`), `tests/bdd/test_workflow_commands.sh` / `tests/bdd/test_workflow_commands_bdd.py` (BDD; the same runner covers the other commands), and the `workflow_commands` SDD card (`tests/sdd/cards/WorkflowCommandsClass.cpp`, facts in `tests/sdd/facts/workflow_commands.fact`).

## 🖥️ Dashboard, Planning Panel, and Container Workspace

Run `glia` without arguments to open the dashboard. In Linux, macOS, and Windows Virtual Terminal consoles it works interactively with the mouse and keyboard: each group of panels has a drop-down in the menu bar at the top (File and Session both have Quit), next to a File menu for [configurations](docs/instructions.md#file-menu-configurations) and a Macro menu for [macros](docs/instructions.md#macro-menu), a [file browser](docs/instructions.md#file-browser) picks files on the host or in the container (`Ctrl+O`), File > Plugins [selects the plugins](docs/instructions.md#plugins) that are on, the bottom line explains what is highlighted, and the panels between them fill the terminal and follow its size. The interface is in English, Spanish, French, German, Simplified Chinese and Japanese (`I` changes it; see [Languages](docs/instructions.md#languages)). `H` lists the keys, `T` changes the color theme, and `Q` quits after asking. The Work menu has Dashboard (`1`), Plan (`0`), Taskbox (`J`), Workflows (`Z`), Workspace (`2`), Container (`C`), Diff (`9`), Sips (`$`) and VisionLint (`@`). When input/output is piped or scripted, it falls back cleanly to plain pages and typed line commands.

**Shared Planning Panel (`0`).** Collaboratively edit a plan in real time with an agent — lock-free and outside the repository (`~/.glia/workflow/workflow.md` by default, with presence and activity stored under `~/.glia/collab/<hash>/`):

![Shared Planning Panel: live multi-line editor showing human edits (H), concurrent agent edits (A and >), live collaborator cursor presence, and recent activity](images/planning.png)

- **Real-time lock-free sync:** Human edits flush atomically and external agent updates (whether via `glia plan` or direct edits to `workflow.md`) merge automatically every 80ms using a 3-way LCS line merge that shifts the human cursor accurately — zero lockfiles are created.
- **In-place multi-line editing:** Press `i` (or click any line) to edit directly with arrows, Enter, Backspace/Delete, `Ctrl+S`, `Ctrl+Z`/`Ctrl+Y`, and `Esc`. In scripts or plain mode, use `set:N:TEXT`, `ins:N:TEXT`, `add:TEXT`, `del:N`, `w`, `r`, `a`, and `file:PATH`.
- <a id="plan-to-taskbox"></a>**Selecting text for the Taskbox:** Drag across lines with the mouse, or hold `Shift` with the arrows, `Home` and `End` while editing. Right-click the selection (or press `Shift+F10` or the Menu key) and pick **Add to Taskbox** for one task, or **Add Each Line** for one task per line. List marks, check boxes and heading marks are left out. `t` adds the selection, or the line at the cursor, without asking. In plain mode, `task:N-M` adds lines N to M as one task and `tasks:N-M` as a task each.

![Plan page with three lines selected and the Selection menu over it, offering Cancel, Add Each Line and Add to Taskbox](images/plan-to-taskbox.png)
- **Color-coded concurrent edits (no `<<<<<<<` markers):** Human edits are color-coded in blue (`H`), agent edits in yellow (`A` / `>A`), and if both edit the exact same line simultaneously, both versions stay clean and readable inline (`H!` blue for human, `A!` orange for agent) with one-step `c:human`, `c:agent`, or `c:both` buttons:

![Shared Planning Panel overlapping edits: human line color-coded in blue (H!) and concurrent agent line in orange (A!) without conflict markers, with Keep Human, Keep Agent, and Keep Both buttons](images/planning-conflict.png)

Agents can participate directly from the shell with `glia plan`:

```bash
glia plan status                                                       # revision, conflicts, and live human/agent presence
glia plan read                                                         # numbered lines with current revision
glia plan append --actor=claude-agent --note="adding benchmarks" --text="- [ ] Run latency benchmark"
glia plan edit --line=6 --actor=claude-agent --text="- [x] Multi-line live editor"
glia plan cursor --line=11 --actor=claude-agent --note="reviewing"     # updates live cursor badge in the TUI
glia plan patch ~/.glia/workflow/workflow.md --base=base.md --to=revised.md --actor=claude-agent
```

<a id="taskbox"></a>**Taskbox (`J`).** Tasks with time frames, in two panes: the list of tasks with a check box and the time frame of each, and below it a timeline that draws each task as a bar, Gantt-style, with the current time marked. Each bar has a handle at each end: drag the start or end handle to make the task longer or shorter, or drag the bar itself to move it. While you drag, the bar and the status bar show where it will go. The time unit is **minutes**, **hours** or **days** (`u`, or the Unit buttons): it sets how far the handles and `[` `]` (start), `<` `>` (end) and `{` `}` (whole task) move a task, how long an added task is, and the scale of the timeline. Drags snap to steps of a minute (minutes), 15 minutes (hours) or an hour (days), and a task of one unit or less is shortened by steps, so an hour can become 45 or 30 minutes. `+` and `-` zoom the timeline in and out to show less or more time, and `0` fits it to the tasks again. An open task past the end of its time frame is drawn red, with a hatched bar up to the current time (shaded rather than colored in the monochrome theme), is tagged `over 25m` in the list, and sends one warning to Notifications (`3`), on whichever page is open. `f` (**From Workflows**) opens the Workflows page to add tasks from a template. `a` adds a task after the last one, `e` or a second click edits its text, start (`09:30`, `12-28 14:00`, `2026-12-28`, `now`, `+2`) and length (`3`, `90m`, `1h30m`, `2d`), `x` or the check box marks it done, `r` removes it, and a right-click on a task opens the same actions. Tasks are kept in `~/.glia/workflow/taskbox.tasks`, which is read again when something else changes it. In plain mode: `add:TEXT`, `done:ID`, `text:ID:TEXT`, `at:ID:WHEN`, `len:ID:LENGTH`, `start:ID:+N`, `end:ID:-N`, `move:ID:+N`, `unit:NAME` and `del:ID`.

![Taskbox: five tasks of a feature with check boxes and time frames above, and their timeline below, where one is done, the late one is red and hatched up to the current time, and the selected one is highlighted](images/taskbox.png)

<a id="workflows"></a>**Workflows (`Z`).** Select a workflow template on the right: the main workflow (whose stages `workflow.md` uses) or a repository template (`assessment`, `feature`, `testing`, `merge`, or one of your own). Its stages and tasks are listed on the left. Select a stage or task, then `e` (or select it again) to change it; `s` adds a stage and `a` (lower case) a task after the one selected, `r` removes, and `[` `]` move them. Each change is saved at once: the main workflow to `~/.glia/workflow.conf`, and a template to `~/.glia/templates/NAME.conf`, which replaces a built-in template of that name. `x` removes that file again, which restores a built-in template or the default stages, or removes a template of your own. `c` copies the template under another name, and `b` starts a blank one. To plan with a template, click **+** at the end of a task's row to add that task to the Taskbox, or at the end of a stage's row to add the stage's tasks that aren't there yet; rows already in the Taskbox show a check mark instead, and stages say how many of their tasks are there. `t` does the same for the selected task or stage, a right-click on one offers it with Edit and Remove, and `A` adds all of the template's tasks after asking. Each added task is one unit long, follows the last task, and shows where it came from, such as `workflow feature/test`. In plain mode: `tpl:NAME`, `addstage:NAME ALIAS`, `addtask:STAGE:TEXT`, `settask:STAGE:N:TEXT`, `deltask:STAGE:N`, `delstage:STAGE`, `copy:NAME`, `blank:NAME`, `restore` and `totaskbox:STAGE[:N]`.

![Workflows page: the stages and tasks of the feature template, with a check mark on the rows already in the Taskbox and a + on the others, and the list of templates on the right](images/workflows.png)

**Container workspace (`C`).** Edit a repository inside a running Docker container, from the host:

![Container page: fields for the container, repository URL and commit on the left, and the steps of a finished archive on the right](images/container.png)

1. Enter the container ID, the repository URL and a commit hash. `W` saves them to `glia_container.yaml`, which is loaded the next time glia starts in that directory.
2. `S` **Setup** clones the repository in the container, checks out the commit, and copies `REPO_start.tar` to the host.
3. Edit the files in the container. The **Diff** page (`9`) shows a file from the container, or compares two side by side.
4. `A` **Archive** copies the result to the host as `REPO_end.tar`. `P` **Copy** copies single files or directories. For a patch instead, `M` **Make Patch** writes everything that changed since the commit to `REPO.patch`, and `K` **Copy Patch** copies it to the host.
5. `U` **Push Changes** lists the changed files for you to choose from, then commits them on `main` and pushes them to origin over SSH, from the host.
6. `C` **Clean** removes the repository, the archives and the patch from the container.

Compare two files in the container — or mix **Host** and **Container** files directly using `[` and `]` (or `host:` / `container:` path prefixes) on the Diff page (`9`):

![Diff page: two versions of a C++ file side by side, with line numbers and the added and changed lines marked](images/diff.png)

![Diff page comparing Host and Container files side by side with Left: Host and Right: Container source toggles](images/diff-host.png)

Choose what to push, and edit the commit message:

![Push Changes dialog: a commit message and four changed files, one of them turned off](images/push.png)

The host needs `docker`, and for pushing also `git`, `tar` and `ssh` with a key that origin accepts. `glia_container.yaml` can hold a token in the repository URL, so don't commit it if yours does.

### Timed sips

A sip is one capability, one small targeted test and a checkout with the time it took. It keeps a task from running away: when testing takes long or keeps failing, the work is split into smaller sips. Run this in a repository that has `sorrel_checkins.md` and `sorrel_checkouts.md` in `tests/sdd/`:

```bash
sorrel sip start readme_title_sip "The README has a title" --limit 10m   # before any work
sorrel sip test --limit 30s -- grep -q "^# " README.md                   # the targeted test
sorrel sip done --artifacts "README.md"                                  # checks out with the time taken
sorrel sips                                                              # the completed sips
```

- One sip is open at a time. `sorrel sip` shows it and the time it has left.
- A test has 30 seconds unless given another limit, and is then stopped along with what it started.
- A sip has 10 minutes unless given another limit, up to 60. After that, or after 3 failed tests, it takes no more tests: end it with `sorrel sip stop REASON` and start a smaller one.
- `sorrel sip done` needs the last test to have passed. A stopped sip is checked out with `= 0`, its time and the reason.

The [specification](tests/sdd/SPECIFICATION.md#6-the-timed-sip-procedure) has the whole procedure.

### Sips panel

`$` shows the completed sips of `sorrel_checkouts.md`, as `sorrel sips` lists them, with how long each timed one took. Select one to see its completion time, observation, measurement and artifacts, and again for all of it. `r` reads the ledger again and `f` picks another. Failed sips are only counted.

![Sips page: three completed sips with the time each took, and the completion time, measurement and artifacts of the selected one](images/sips.png)

### VisionLint panel

`@`, then `l` to pick a build or test log: the panel shows what `visionlint --report` finds in it, without changing or running anything. `x` (**Try Fixes**) asks first, then has `visionlint` build each alternative in a temporary copy of the source directory (`d`), and shows which build. That runs the project's Makefile. A fix that builds isn't necessarily right.

```bash
visionlint --report build.log    # only lists the errors and warnings
visionlint build.log .           # also tries the alternatives, in copies of this directory
```

![VisionLint page: two errors and a warning from a build log, with their counts and the Log, Lint Again, Source and Try Fixes buttons](images/visionlint.png)

### TissDB plugin

File > Plugins lists **tissdb** under Built in. Turning it on and applying (`y`) installs [TissDB](https://github.com/drtamarojgreen/quanta_tissu) and keeps this repository's `data` directory in it. The installer lists its steps first, then asks:

- **Source:** Local, a quanta_tissu checkout on this computer, which is built without being changed, or Repository, cloned from GitHub into `~/.glia/tissdb/src`.
- **Port:** 9876 unless you give another. A port that something already listens on is asked again.

Then it builds the server, starts it, reads each file of `data` into records of tables of its kind (`qtl_tasks`, `qtl_symptoms` and `qtl_remediation_tasks` for `qtl.xml`, `bypasses`, `rules_commands` and the other `rules_` tables, `catalog_entries` for the translations, `text_lines` for the logs, and [more](docs/instructions.md#tissdb-plugin)), writes a first SQL backup and turns the plugin on, naming each step as it goes. While it is on, glia reads its tasks and bypasses from those records, and says so when it can't. The files stay where they are.

glia's own files are kept in TissDB too, as records, and glia and sorrel read and write them there while the plugin is on: the Taskbox's tasks, the shared plan and the repository task lists, the main workflow and its templates, the command history, saved configurations and macros, the plugin selection and the language in `~/.glia`, and the repository's `state.json` and `audit.ledger`. `rules.xml`, `~/.glia/plugins`, TissDB's own files, translations, archives and the plans' coordination files in `~/.glia/collab` stay on the disk. Turning the plugin on reads those files into TissDB, and turning it off writes them back.

Turning it off writes a SQL backup to `~/.glia/tissdb/backups`, makes the files of `data` again from the records, without the comments and spacing that records don't hold, and stops the server. Turning it on again asks whether to restore a backup or to make a new installation.

```bash
glia tissdb on                                    # the same steps, asked in the terminal
glia tissdb on --source=local --path=~/src/quanta_tissu --port=9876 --yes
glia tissdb status                                # on or off, the port, the backups and the files
glia tissdb off --yes                             # backup, export, stop
glia tissdb on --restore --yes                    # the newest backup
```

To install TissDB with glia, and have the plugin on from the start, give the installer `--with-tissdb` (`-WithTissdb` in PowerShell). It builds TissDB first, as that is what most often fails, then glia, then runs `glia tissdb on` for the checkout being installed. Run again, it runs `glia tissdb restart` instead, which keeps the records in TissDB.

```bash
sh install.sh --with-tissdb --tissdb-source ~/src/quanta_tissu --tissdb-port 9876
```

Building TissDB needs make and a C++17 compiler; the repository source also needs git. This version of TissDB doesn't keep records when its server restarts, so glia restores the newest backup into a server it had to start, and says so.

### Update Local

`U` on the Workspace, or its **Update Local** button, asks for a source directory, which needn't be a git repository, and a local repository, usually one with a remote and an upstream. It shows what would change, and after you agree it replaces the changed files, removes the deleted ones and adds new ones. Nothing is merged. Then it asks whether to commit those files.

```bash
glia update-local ~/downloads/project ~/src/project --dry-run    # only show the changes
glia update-local ~/downloads/project ~/src/project              # ask, update, ask to commit
```

- Ignored files, and compiled binaries that the local repository doesn't track, aren't copied.
- Uncommitted local changes and untracked local files are left as they are.
- Removing over half of the tracked files asks again.
- Where git checks links out as files (`core.symlinks=false`, as git for Windows does) links are left as they are, and where it ignores case (`core.ignorecase=true`) files renamed only in letter case are. Both are listed, and the rest is committed.
- Nothing is fetched, pushed or written to the source. Pull in the local repository before the source is copied from it, or the update takes out what was pulled since.

The [command reference](docs/instructions.md#update-local) has each mark of the preview and the exit codes.

![Update Local preview: one file to add, one to replace, one to remove and an ignored bin directory that isn't copied](images/update-local.png)

### Other pages

Workspace (`2`) shows the branch and state of each repository in `workspace/`:

![Workspace page: three repositories with their branch, sync status and changes, and the Update Local button](images/workspace.png)

The palette (`P`) finds a command and runs it after asking:

![Command palette: the three commands that match a search for "workspace"](images/palette.png)

There are seven color themes, including this one for light terminals:

![Container page in the light theme, with the container ID being edited](images/light-theme.png)

The screenshots use demo data: example repositories, a plan, a Taskbox, and stand-ins for `docker` and `ssh`. `python3 scripts/make_screenshots.py` makes them again from the `glia` you built, in a terminal of its own (it needs `tmux` and Pillow).

The [command reference](docs/instructions.md#dashboard) has every key and the details, and [docs/tui_enhancements.md](docs/tui_enhancements.md) records the completed TUI enhancement phases. [docs/glia_design.odt](docs/glia_design.odt) is the design of the panels, the menus, the configurations, the plugins, the macros, the file browser and the internationalization.

### Tests

| Directory | What is there | Run |
|-----------|---------------|-----|
| `tests/unit` | C++ unit tests, each a make target | such as `make test_tui_core && ./test_tui_core`, or `make run` for VisionLint's |
| `tests/e2e` | Python end-to-end tests | `python3 -m unittest discover tests/e2e/` |
| `tests/bdd` | Scenarios that drive the binaries through plain scripts and a real pseudo-terminal, with stand-ins for `docker` and `ssh` | `make && python3 -m pytest tests/bdd` (`-n auto` with pytest-xdist) |
| `tests/sdd` | The SDD cards and their facts, the SORREL card runner, and the sip ledgers | `bash tests/sdd/run_sdd_suite.sh`, which fails if a measurement doesn't match `tests/sdd/facts` |

The latest features are covered in `tests/bdd` by `test_work_panels_bdd.py` (Sips, VisionLint, Update Local), `test_sip_time_bdd.py`, `test_prune_bdd.py`, `test_config_reader_bdd.py`, `test_version_bdd.py` and `test_tool_fixes_bdd.py`. During development run the one test of the sip that is open, and the suites as a last sip.

---

## Core Purpose

QuantaGlia simulates the behavior of biological glial cells: maintaining system health by pruning unused connections, fostering the growth of productive knowledge, and dynamically reorganizing structures based on learning outcomes.

---

## Key Functions

### 1. **Repository Spawner**
> **Status:** Not yet implemented. This section describes a planned feature.

- Clones or forks new lightweight repositories based on identified gaps in knowledge.
- Automatically tags each repo with intent, utility, and dependencies.
- Supports different repo types (code, documentation, datasets).

### 2. **Pruner**
> **Status:** Archiving by age works, in `glia prune` and `scripts/pruner.py`. See [Pruning](#pruning) for the rules.

- Evaluates repositories for obsolescence by age. Judging redundancy and impact is planned, as is running periodically.
- Archives, or in the script can delete, based on configurable thresholds. Merging is planned.
- The script logs each decision with its reason.

### 3. **Semantic Annotator**
> **Status:** Not yet implemented. `glia annotate` scans the Markdown files of the knowledge base but keeps none of what it finds.

- Annotates code, scripts, and documentation with contextual tags.
- Improves discoverability and thematic coherence of the knowledge base.

### 4. **Knowledge Curator**
> **Status:** Not yet implemented. This section describes a planned feature.

- Aggregates similar repositories into unified knowledge bundles.
- Identifies contradictory or outdated knowledge and flags it for review.

### 5. **Trigger-Based Behavior**
> **Status:** Not yet implemented. This section describes a planned feature.

- Learns from agent activity (e.g., frequent command patterns, repeated questions).
- Spawns new utilities (scripts, man-page digests, analysis tools) in response.

---

## Enhancement Roadmap

### 🧠 Learning Capabilities

- Integrate reinforcement signals from QuantaSensa and QuantaEthos.
- Refine spawning/pruning thresholds using weighted ethical factors.

### 🔄 Recursive Knowledge Bootstrapping

- Enable QuantaGlia to recursively improve its own strategies by analyzing the outcomes of prior spawn/prune cycles.

### 🕸️ Distributed Pruning Clusters

- Support federated deployments where multiple QuantaGlia nodes coordinate.
- Ideal for multi-agent or distributed environments.

### ⚖️ Ethical Regulation Tuning

- Work with QuantaEthos to ensure that spawned repos align with ethical guardrails.

### 🔍 Visual Interface

- The [terminal dashboard](#️-dashboard-planning-panel-and-container-workspace) is in place, and the phases of its [completion plan](docs/tui_enhancements.md#completion-plan-placeholders-and-hard-coded-values) are recorded as completed.
- Develop a web-based dashboard to visualize pruning cycles, knowledge flows, and current repo health.

---

## System Integration

| Component    | Interaction Type    | Description                                     |
| ------------ | ------------------- | ----------------------------------------------- |
| QuantaSensa  | Learns from actions | Detects needs based on workflow patterns        |
| QuantaEthos  | Ethics enforcement  | Rejects or flags unethical knowledge branches   |
| QuantaParent | Schedules execution | Manages spawn/prune intervals and system load   |
| LLaMA.cpp    | LLM backend         | Uses internal LLM to reason about knowledge use |

---

## Pruning

`glia prune` (or `sorrel prune`) and `scripts/pruner.py` archive what is in the knowledge base once it is `age_threshold_days` old. They read that from the `config.yaml` of the directory they run in. This repository's [config.yaml](config.yaml) sets 10 years (3653 days, as ten years can have three leap days):

```yaml
pruning:
  age_threshold_days: 3653
```

```bash
glia config age_threshold_days         # the limit in use
glia prune --dry-run                   # change nothing
python3 scripts/pruner.py --dry-run    # change nothing, and show each decision
```

- **Age** is the date of the newest file, leaving out `.git` and links, or the directory's own date if it has no file. A copy that doesn't keep file dates, such as a fresh clone or harvest, counts as recent.
- **The limit** is 365 days where the key isn't set. One that can't be read prunes nothing.
- **Never archived:** an entry that another's manifest names exactly as a dependency, and one with `critical` or `protected` in its name, in any letter case.
- **A name that is in the archive already** is left and reported, and the run goes on. `glia` then exits 5 and the script 1.
- **`glia prune` takes `--dry-run` only.** Anything else is refused, with exit code 1.
- **The script** also lists younger entries for review and takes `--strategy conservative|aggressive`. Only `aggressive` may delete, which the current weights and fixed scores never reach. The [schema](docs/phase_ii_implementation.md#4-configuration-configyaml) has its other settings.

### Future Configuration Example

None of these keys is read yet.

```yaml
pruning:
  interval_minutes: 90
  min_usage_score: 3
  auto_merge_similars: true
  ethical_filter: true

spawning:
  trigger_types: ["repeated_failures", "knowledge_gap", "missing_util"]
  repo_types: ["script", "doc", "tool"]
  sandbox_only: true
```

---

## Naming Convention

- `glia-<function>-<timestamp>` for spawned utilities
- `archive-<repo>-<pruned-reason>` for pruned bundles

---

## License & Compliance

- All activity is subject to PrismQuanta's ethical and audit policies.
- Repositories are to remain in the sandbox unless human-reviewed.

---

## Final Thought

QuantaGlia is more than a tool—it's a neural helper, sustaining a logical and evolving digital ecosystem. When tuned with ethical priorities and thoughtful constraints, it ensures that only the most valuable knowledge survives and grows.

---

**Maintained by:** PrismQuanta Lab\
**Version:** 1.1.0 (Pre-Federated)

---

> "Glia is not the spark, but it feeds the fire."
