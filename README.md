# QuantaGlia: Dynamic Knowledge Pruner

> **Disclaimer:** This README describes the aspirational goals and architecture of the QuantaGlia project. The current implementation is in an early stage. Key foundational pieces like the multi-repository **bootstrapper** (`scripts/bootstrap.sh`) and an initial version of the **pruner** (`scripts/pruner.py`) are functional. However, many advanced features described below (such as repository spawning and semantic annotation) are not yet implemented.

---

## 🚀 Quickstart

Get up and running with QuantaGlia from any directory.

1.  **Install the `glia` binary (no manual clone required):**
    - **Linux / macOS / WSL / Git Bash:**
      ```bash
      curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh | sh
      ```
    - **Windows (PowerShell):**
      ```powershell
      irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
      ```
    Verify the installation with `glia --help` (see [Build and Installation](#️-build-and-installation-quantaglia-c-toolkit) for all options and local installation instructions).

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
    This command will simulate the pruning process without making any actual changes.
    ```bash
    python3 scripts/pruner.py --dry-run
    ```

---

## 🛠️ Build and Installation (QuantaGlia C++ Toolkit)

The `glia` executable is compiled natively from C++ source files, ensuring extreme performance, low resource footprints, and platform-native integration.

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

The root installer scripts (`install.sh` and `install.ps1`) handle the entire setup automatically:
1. Locate an existing local checkout (or clone QuantaGlia into a temporary directory if run outside a checkout).
2. Compile the release `glia` binary (statically linked under MinGW on Windows so it runs in any terminal).
3. Install `glia` to `$HOME/.local/bin` (Linux/macOS) or `%USERPROFILE%\.glia\bin` (Windows) and install `data/rules.xml` to `~/.glia/rules.xml`.
4. Add the install directory to your `PATH` and run a smoke check (`glia about` and `glia help`).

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

# Uninstall the installed glia binary
sh install.sh --uninstall
```

```powershell
# Piped install with custom settings via environment variables
$env:GLIA_BIN_DIR = "$HOME\bin"; $env:GLIA_REF = "main"
irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex

# Local install with CLI parameters
powershell -ExecutionPolicy Bypass -File install.ps1 -BinDir "$HOME\bin" -WithTests

# Uninstall the installed glia.exe binary
powershell -ExecutionPolicy Bypass -File install.ps1 -Uninstall
```

| `install.sh` Flag | `install.ps1` Parameter | Environment Variable | Description |
|-------------------|-------------------------|----------------------|-------------|
| `--bin-dir DIR` | `-BinDir DIR` | `GLIA_BIN_DIR` | Directory to install the `glia` binary (default: `~/.local/bin` on Unix, `~/.glia/bin` on Windows) |
| `--prefix DIR` | `-Prefix DIR` | — | Install prefix; installs the binary into `DIR/bin` |
| `--glia-home DIR` | `-GliaHome DIR` | `GLIA_HOME` | Directory for `rules.xml` and workflow data (default: `~/.glia`) |
| `--source DIR` | `-SourceDir DIR` | `GLIA_SOURCE_DIR` | Build from a specific local QuantaGlia checkout |
| `--repo URL` | `-RepoUrl URL` | `GLIA_REPO_URL` | Git repository URL to clone (default: `https://github.com/drtamarojgreen/quanta_glia.git`) |
| `--ref REF` | `-Ref REF` | `GLIA_REF` | Git branch, tag, or commit SHA to install |
| `--with-tests` | `-WithTests` | `GLIA_WITH_TESTS=1` | Build and run `sorrel_test` before installing |
| `--no-path` | `-NoPath` | `GLIA_NO_PATH=1` | Skip modifying shell profile files / User `PATH` |
| `--uninstall` | `-Uninstall` | — | Remove the installed `glia` binary (leaves `~/.glia` data untouched) |
| `-h`, `--help` | `-Help` | — | Print installer usage information |

---

### 💻 1. Linux & macOS Installation

You can build and install QuantaGlia using our automated installer or manually.

#### Option A: Automated Installation (Recommended)
Run the standalone installer from the repository (or from any working directory by passing its path). It builds the `glia` release executable, installs `rules.xml` to `~/.glia`, places `glia` in `$HOME/.local/bin`, and updates your shell `PATH`.

```bash
sh install.sh
# or via the wrapper:
sh scripts/install.sh
```

#### Option B: Manual Compilation & Path Setup
If you prefer to perform the compilation steps manually:

1. **Compile the binary:**
   ```bash
   mkdir -p build && cd build
   cmake -DCMAKE_BUILD_TYPE=Release ..
   cmake --build . --config Release -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 1)
   ```
2. **Move the executable to your local bin directory:**
   ```bash
   mkdir -p $HOME/.local/bin
   cp glia $HOME/.local/bin/glia
   chmod +x $HOME/.local/bin/glia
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
Run the automated installation script from anywhere. It compiles a standalone `glia.exe` binary, installs `rules.xml` to `~/.glia`, copies `glia.exe` to `~/.glia/bin`, and adds that folder to both your User `PATH` and current PowerShell session.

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
2. **Compile the binary:**
   ```cmd
   mkdir build
   cd build
   cmake ..
   cmake --build . --config Release
   ```
3. **Move the binary to an installation folder:**
   ```cmd
   mkdir "%USERPROFILE%\.glia\bin"
   copy Release\glia.exe "%USERPROFILE%\.glia\bin\glia.exe"
   ```
4. **Append to your User PATH environment variable:**
   ```cmd
   setx PATH "%PATH%;%USERPROFILE%\.glia\bin"
   ```
   *(Restart your command prompt or IDE for changes to take effect).*

---

### 🔍 3. Verifying the Installation

To confirm that `glia` is installed correctly and is accessible from any terminal, open a new shell window (or stay in the same PowerShell window) and run:

```bash
glia --help
```
If configured correctly, this will display the available QuantaGlia commands and the dashboard's keys. `glia COMMAND --help` shows a command's arguments without running it.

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
| `~/.glia/archive/YYYY-MM-DD-N/` | Archived workflows (N increments per date) |
| `~/.glia/rules.xml` | Command definitions, installed from `data/rules.xml` by every build |
| `data/bypass.xml` | This repository's justified exceptions to the SDD rules ([details](docs/instructions.md#bypasses)) |
| `~/.glia/workflow.conf` | Optional stage/template configuration for `workflow.md` |
| `~/.glia/templates/<name>.conf` | Custom or replacement repository templates |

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

**Tests:** `test/test_workflow.cpp` (unit, target `test_workflow`), `tests/bdd/test_workflow_commands.sh` / `tests/bdd/test_workflow_commands_bdd.py` (BDD; the same runner covers the other commands), and the `workflow_commands` SDD card (`tests/sdd/cards/WorkflowCommandsClass.cpp`, facts in `tests/sdd/facts/workflow_commands.facts`).

## 🖥️ Dashboard and Container Workspace

Run `glia` without arguments to open the dashboard. In a Linux or macOS terminal it works with the mouse and the keyboard: the top bar opens a page, the bottom line explains what is highlighted, and the page between them scrolls and follows the width of the terminal. `H` lists the keys, `T` changes the color theme, and `Q` quits after asking. On Windows, and in scripts, it prints plain pages and reads typed lines.

**Container workspace (`C`).** Edit a repository inside a running Docker container, from the host:

![Container page: fields for the container, repository URL and commit on the left, and the steps of a finished archive on the right](images/container.png)

1. Enter the container ID, the repository URL and a commit hash. `W` saves them to `glia_container.yaml`, which is loaded the next time glia starts in that directory.
2. `S` **Setup** clones the repository in the container, checks out the commit, and copies `REPO_start.tar` to the host.
3. Edit the files in the container. The **Diff** page (`9`) shows a file from the container, or compares two side by side.
4. `A` **Archive** copies the result to the host as `REPO_end.tar`. `P` **Copy** copies single files or directories. For a patch instead, `M` **Make Patch** writes everything that changed since the commit to `REPO.patch`, and `K` **Copy Patch** copies it to the host.
5. `U` **Push Changes** lists the changed files for you to choose from, then commits them on `main` and pushes them to origin over SSH, from the host.
6. `C` **Clean** removes the repository, the archives and the patch from the container.

Compare two files in the container on the Diff page:

![Diff page: two versions of a C++ file side by side, with line numbers and the added and changed lines marked](images/diff.png)

Choose what to push, and edit the commit message:

![Push Changes dialog: a commit message and four changed files, one of them turned off](images/push.png)

The host needs `docker`, and for pushing also `git`, `tar` and `ssh` with a key that origin accepts. `glia_container.yaml` can hold a token in the repository URL, so don't commit it if yours does.

**Other pages.** Workspace (`2`) shows the branch and state of each repository in `workspace/`:

![Workspace page: three repositories with their branch, sync status and changes](images/workspace.png)

The palette (`P`) finds a command and runs it after asking:

![Command palette: the three commands that match a search for "workspace"](images/palette.png)

There are seven color themes, including this one for light terminals:

![Container page in the light theme, with the container ID being edited](images/light-theme.png)

The screenshots use demo data: example repositories, and a stand-in for `docker`.

The [command reference](docs/instructions.md#dashboard) has every key and the details. Some dashboard pages still show fixed text: the [completion plan](docs/tui_enhancements.md#completion-plan-placeholders-and-hard-coded-values) lists them, and what will replace each.

**Tests:** `tests/bdd/` drives the dashboard through a real pseudo-terminal, with stand-ins for `docker` and `ssh`. The SDD cards measure it too. `tests/sdd/run_sdd_suite.sh` builds and runs them, and fails if a measurement doesn't match `tests/sdd/facts`.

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
> **Status:** An initial version of the pruner is functional. See `scripts/pruner.py`.

- Periodically evaluates repositories for redundancy, obsolescence, or low impact.
- Merges, archives, or deletes based on configurable thresholds.
- Logs all pruning decisions with justification.

### 3. **Semantic Annotator**
> **Status:** Not yet implemented. This section describes a planned feature.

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

- Finish the [terminal dashboard](#️-dashboard-and-container-workspace), following its [completion plan](docs/tui_enhancements.md#completion-plan-placeholders-and-hard-coded-values).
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

## Sample Configuration (YAML)

> **Note:** The configuration is not yet integrated into the main script. The `config.yaml` file contains the following placeholder values.

```yaml
# Configuration for QuantaGlia Pruner
pruning:
  age_threshold_days: 30
```

### Future Configuration Example

```yaml
pruning:
  interval_minutes: 90
  age_threshold_days: 30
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
**Version:** 0.9.1 (Pre-Federated)

---

> "Glia is not the spark, but it feeds the fire."
