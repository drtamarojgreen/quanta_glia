# QuantaGlia: Dynamic Knowledge Pruner

> **Disclaimer:** This README describes the aspirational goals and architecture of the QuantaGlia project. The current implementation is in an early stage. Key foundational pieces like the multi-repository **bootstrapper** (`scripts/bootstrap.sh`) and an initial version of the **pruner** (`scripts/pruner.py`) are functional. However, many advanced features described below (such as repository spawning and semantic annotation) are not yet implemented.

---

## 🚀 Quickstart

Get up and running with QuantaGlia in a few simple steps.

1.  **Clone the repository:**
    ```bash
    git clone https://github.com/drtamarojgreen/quanta_glia.git
    cd quanta_glia
    ```

2.  **Run the bootstrap script:**
    Name each repository to set up. Each is cloned into `workspace/` and gets a task list (see [Repository task lists](#repository-task-lists)). The [command reference](docs/instructions.md) lists every command.
    ```bash
    bash scripts/bootstrap.sh --repo https://github.com/org/project.git
    ```

3.  **Perform a dry run of the pruner:**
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
- **CMake** (v3.16 or newer)
- **C++ Compiler** with C++17 support:
  - **Linux:** GCC (g++ 9+) or Clang (clang++ 9+)
  - **macOS:** Xcode Command Line Tools / Clang
  - **Windows:** Visual Studio 2022 (with "Desktop development with C++" workload) or MinGW-w64

---

### 💻 1. Linux & macOS Installation

You can build and install QuantaGlia using our automated bash script or manually.

#### Option A: Automated Installation (Recommended)
Run the unified C++ installer. This script compiles the executable, runs verification tests, and installs it to `$HOME/.local/bin`.

```bash
bash scripts/install.sh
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
Run the automated installation script. This script automatically detects Visual Studio or MinGW, compiles the release binaries, copies the executable to `~/.glia/bin`, and permanently registers that folder in your User `PATH` environment variable.

1. Open PowerShell as a standard user.
2. Run the batch launcher:
   ```cmd
   scripts\install.bat
   ```
   *(Or run directly via PowerShell: `powershell -ExecutionPolicy Bypass -File scripts\install.ps1`)*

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

To confirm that `glia` is installed correctly and is accessible from any terminal, open a new shell window and run:

```bash
glia --help
```
If configured correctly, this will display the QuantaGlia interactive dashboard options and available commands!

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
