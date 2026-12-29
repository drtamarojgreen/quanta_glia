# QuantaGlia Command Reference

This is the reference for every `glia` command, plus the other binaries, scripts and build targets in this repository. For an overview of the project, see the [README](../README.md).

- [Running glia](#running-glia)
- [Workflow](#workflow)
- [Repository task lists](#repository-task-lists)
- [Taskbox, review and clean](#taskbox-review-and-clean)
- [Git](#git)
- [Workspace](#workspace)
- [Code audits](#code-audits)
- [Knowledge base](#knowledge-base)
- [System](#system)
- [Other binaries](#other-binaries)
- [Scripts](#scripts)
- [Make targets](#make-targets)

## Running glia

```bash
glia <command> [arguments]
glia --help                   # usage, every command, and the dashboard's keys
glia                          # same as glia status: opens the dashboard
```

Most commands act on the current directory, so run them from the root of the repository. They read `config.yaml` from there, and write `state.json` there.

`workflow`, `taskbox`, `review` and `clean` also work outside the repository. Their files live under `~/.glia`, or wherever `GLIA_HOME` points.

### Rules

`glia` reads its commands from `~/.glia/rules.xml` (or `$GLIA_HOME/rules.xml`), so it works from any directory. Every `make` or CMake build copies `data/rules.xml` there. If your copy differs, it's saved as `rules.xml.bak` first, so make lasting changes in `data/rules.xml` and rebuild.

Plugins go in `~/.glia/plugins/*.xml`. A `data/rules.xml`, `plugins/` or `rules_path` setting in the current directory is ignored, so a repository you've cloned can't define commands. Without the rules file, only `workflow`, `taskbox`, `review` and `clean` are available.

### Bypasses

`data/rules.xml` applies to every repository, so changing a rule changes all of them. To accept a specific violation in one repository, add it to that repository's `data/bypass.xml`:

```xml
<bypasses>
  <bypass rule="Raw Pointer Management" file="src/a.cpp" contains="the new tests">
    <reason>The word is in a comment, not a new expression.</reason>
  </bypass>
  <bypass card="qprocess">
    <reason>This repository doesn't use QProcess.</reason>
  </bypass>
</bypasses>
```

- **`rule`:** a violation rule's name, or the full pattern of a `waste-scan` rule. It needs a `file`, relative to the repository root.
- **`contains`:** optional. Limits the entry to code containing this text, so new code in the file is still checked. Prefer it, because without it the entry covers the rule throughout the file.
- **`card`:** skips a whole SDD card in `sorrel_test`.
- **`<reason>`:** required. An entry without one has no effect.

`score`, `restrictions`, `verify-structure` and `waste-scan` skip covered violations and print `bypassed_violations`. `score` also prints `bypass_unused_entries`, which counts entries that no longer match anything. `sorrel_test` reviews the file before running any card, and exits 2 without running them if an entry is invalid. A repository with no `data/bypass.xml` gets the full rules.

**Exit codes**

| Code | Meaning |
|------|---------|
| 0 | Success |
| 1 | Usage error |
| 2 | Configuration error |
| 3 | Filesystem error |
| 4 | Policy denial |
| 5 | Partial success |
| 6 | Internal failure |

## Workflow

`glia workflow` tracks a staged task list in `~/.glia/workflow/workflow.md`, which is created from a C++ SDLC template if it's missing. Each line starts with `*` (done) or `-` (queued).

Tasks are referenced by stage alias and position, so `dev2` is the second development task. The default aliases are `req`, `des`, `dev`, `test` and `main`.

| Command | What it does |
|---------|--------------|
| `glia workflow` | Show status (also `status`, `show`, `list`). Offers to archive when everything is done |
| `glia workflow edit` | Step through the tasks. Type text to replace a task, Enter to keep it, `:b` to go back, `:q` to quit |
| `glia workflow edit dev2 "text"` | Replace one task. Prompts if the text is omitted |
| `glia workflow delete req1` | Delete one task (also `remove`, `rm`) |
| `glia workflow add des ["text"]` | Add a task to a stage. Prompts if the text is omitted. `add des2 "text"` inserts at that position |
| `glia workflow update` | Step through the tasks and answer `*` or `-` for each |
| `glia workflow update dev1 "*"` | Set a task's status to `*` or `-`. Omit the sign to toggle it |
| `glia workflow archive` | Archive the list to `~/.glia/archive/YYYY-MM-DD-N/` and start a fresh one |
| `glia workflow templates` | List the [repository templates](#templates) |
| `glia workflow extract ARCHIVE [DIR]` | Extract a repository archive, such as `REPO_end.tar` from the [container workspace](#container-workspace), into `DIR` or the current directory. It never overwrites. Its hooks and its git settings other than origin are left out, because they could run commands. Submodules keep theirs |
| `glia workflow ssh [DIR] [URL]` | Make the repository in `DIR` or the current directory use SSH: set origin to the SSH form of `URL`, or of the origin it has. `https://host/org/repo.git` becomes `git@host:org/repo.git` |
| `glia workflow help` | Show usage |

Quote `*` so the shell doesn't expand it.

To use stages other than the SDLC, create `~/.glia/workflow.conf` or replace the `stages` and `template` lists on the `workflow` command in [`rules.xml`](#rules):

```text
stage plan pl
stage do
task plan Define the objective
```

## Repository task lists

Add `--repo` to clone a repository and work from a task list made for it. Any workflow action above then applies to that list.

```bash
glia workflow --repo URL [--commit SHA] [--template NAME] [ACTION ...]
```

| Flag | What it does |
|------|--------------|
| `--repo URL` | Clone `URL` (or a local path) into `workspace/<name>` under the current directory. A bare `<name>` selects an existing clone |
| `--commit SHA` | Pin the checkout to `SHA` on a new branch. Also accepts a tag or branch name. Requires `--repo` |
| `--template NAME` | Choose the task list's template. Requires `--repo` |

Flags can also be written as `--repo=URL`.

```bash
# Assess a repository at its default branch
glia workflow --repo https://github.com/org/project.git

# Start a feature from a known commit
glia workflow --repo https://github.com/org/project.git --commit 1a2b3c --template feature

# Work through that list
glia workflow --repo project --template feature update dev1 "*"
```

### Pinning a commit

`--commit` checks out the commit on a new branch named `glia/<template>-<sha>`, using the first 12 characters of the SHA:

```text
glia/feature-1a2b3c4d5e6f
```

- **Without `--commit`:** the clone stays on whatever is checked out, and no branch is created.
- **Running it again:** the command switches back to the existing branch and doesn't reset it, so commits you've made there are kept.
- **Local changes:** if git would overwrite them, the checkout fails and the command reports the error.

### Templates

| Template | Use it for | Stages (aliases) |
|----------|-----------|------------------|
| `assessment` (default) | Evaluating a repository | survey (`sur`), analysis (`ana`), report (`rep`) |
| `feature` | Adding a feature | requirements (`req`), design (`des`), development (`dev`), test (`test`), release (`rel`) |
| `testing` | Improving test coverage | baseline (`base`), coverage (`cov`), implementation (`impl`), automation (`auto`) |
| `merge` | Merging a branch | preparation (`prep`), verification (`ver`), integration (`int`), cleanup (`cln`) |

**Custom templates.** Create `~/.glia/templates/<name>.conf`, then pass `--template <name>`. A file named after a built-in template replaces it. Names can use letters, digits, `_` and `-`.

```text
stage review rev
task review Audit {repo} at {commit}
task review Record the findings on {branch}
```

These tokens are filled in when the list is created:

| Token | Value |
|-------|-------|
| `{repo}` | Repository name |
| `{commit}` | The pinned commit, otherwise the current commit (12 characters) |
| `{branch}` | The checked-out branch, or `HEAD` if detached |
| `{path}` | Absolute path of the clone |

`workflow.conf` and [`rules.xml`](#rules) configure only your personal workflow, not these templates.

### Which list is used

Each repository keeps one list per template, at `~/.glia/workflow/repos/<name>/<template>.md`. Running the command again keeps the list and your progress. That also means a kept list still shows the commit it was created with, even if you later pin a different one.

Without `--template`:

| Lists for the repository | Result |
|--------------------------|--------|
| None | Creates an `assessment` list |
| One | Uses that list |
| Several | `status` summarizes them. Other actions and `--commit` fail and ask for `--template` |

### When it refuses

The command stops without changing anything in these cases:

- `workspace/<name>` is a clone with a different origin.
- `workspace/<name>` is a non-empty directory that isn't a git repository. An empty directory is cloned into.
- The template doesn't exist or defines no stages. This is checked before cloning.

If the commit can't be found, a fresh clone stays in `workspace/`, but no list or branch is created.

## Taskbox, review and clean

Wildcards and review terms are stored in `~/.glia/workflow/taskbox.env`.

| Command | What it does |
|---------|--------------|
| `glia taskbox store "*1" "~/1/out.txt"` | Store a wildcard (also `set`) |
| `glia taskbox list` | List the stored entries (also `show`). This is the default action |
| `glia taskbox compare [*1 *2]` | Diff two files or directories. Defaults to `*1` and `*2` |
| `glia taskbox search "keyword" [*1 *2]` | Show matches side by side |
| `glia taskbox context "keyword" [*1 *2]` | Show matches with surrounding lines (10 by default, set by `context_lines` in [`rules.xml`](#rules)) |
| `glia review [file\|wildcard]` | Search a file for the stored review terms. Defaults to `*1` |
| `glia review store "term1" "term2"` | Replace the review terms |
| `glia review add "term3"` | Add to the review terms |
| `glia clean` | Archive `~/.glia/workflow`, including repository task lists, then reset it. Clones in `workspace/` are not touched |

## Git

These act on the repository in the current directory.

| Command | What it does |
|---------|--------------|
| `glia add` | Ask about each modified file, and stage the ones you confirm |
| `glia add-all` | Same, including untracked files |
| `glia commit-changes ["message"]` | Ask about each modified file and stage it, then commit if a message was given |
| `glia quick-commit ["message"]` | Run `git add .` and commit. Uses `default_message` from [`rules.xml`](#rules) if no message is given |
| `glia checkout-latest` | Run `git fetch --all`, then check out the most recently committed branch |
| `glia update-repo` | Run `git fetch`, `git pull --rebase`, then `git push`. **This pushes to the remote** |
| `glia prune-current` | Ask about each untracked file. **Confirmed files are deleted** |
| `glia remove-binaries [path] [--dry-run] [--yes\|-y]` | Detect compiled binaries and build artifacts (ELF/PE/Mach-O headers and extensions configured in [`rules.xml`](#rules)) in a Git repository. Prompts per file by default (`y`/`n`/`a`/`q`), uses `git rm -f` for tracked binaries and filesystem removal for untracked ones, skips `.git/` and nested repositories, and preserves non-compiled assets such as images and PDFs |

## Workspace

These act on the git repositories in `workspace/`.

| Command | What it does |
|---------|--------------|
| `glia workspace-status` | Show each repository's branch, sync status and whether it has changes |
| `glia workspace-sync` | Run `git fetch --all` and `git pull --rebase` in each repository. Exits 5 if any fail |
| `glia workspace-mesh` | Write `graph.csv` with the header and entry set in [`rules.xml`](#rules) |
| `glia update-local [SOURCE LOCAL] [--dry-run] [--yes\|-y] [--remove-many] [--message TEXT]` | [Update a local repository](#update-local) from a source directory. Without directories it asks for them |
| `glia tissdb [status\|on\|off\|restart] [--source=local\|repository] [--path=DIR] [--port=N] [--restore\|--new] [--backup=N] [--yes]` | The [TissDB plugin](#tissdb-plugin): `status` prints it as `key = number` lines, `on` installs or restores it, `off` backs it up and exports it, and `restart` writes a backup, stops the server, puts a newer build of it in place and starts it again, with its records. Options answer the questions that they name, once each; the rest are asked |

### Update Local

`glia update-local SOURCE LOCAL`, or **Update Local** (`U`) on the dashboard's Workspace, makes the tracked files of `LOCAL` those of `SOURCE`, and then asks whether to commit.

- `SOURCE` is any directory. It needn't be a git repository, and if it is one only its files and ignore rules count.
- `LOCAL` is a git repository, given by its top directory, usually with a remote and an upstream.

It shows the changes and asks before it writes them. A list longer than the dialog scrolls with Up, Down, `PgUp`, `PgDn`, the mouse wheel, `Home` and `End`, and the dialog's bottom edge shows which lines are in view. `--dry-run` only shows them, and `--yes` answers both questions with yes. Options go after the directories. It needs git 2.25 or later.

| Mark | What happens |
|------|--------------|
| `A` | The source has a file that the local repository doesn't: it is added |
| `M` | The file differs: the source's replaces it. Nothing is merged, so committed local changes to it are replaced as well |
| `D` | The local repository tracks a file that the source doesn't have: it is removed |
| `=` | An earlier update wrote it and it wasn't committed: it is offered for the commit |
| `!` | Left, and to be looked at: it has uncommitted local changes, or something is in the way |
| `-` | Left out on purpose: see below |

What is left out:

- **Ignored files.** What the source's `.gitignore` files match isn't copied, and isn't removed from the local repository either. The local repository's `.git/info/exclude` and git's global excludes count too. For each `.gitignore` that the source lacks, the local one's rules hold.
- **Compiled files** that the local repository doesn't track, even if nothing ignores them: what `glia remove-binaries` would detect. Images and other data are copied.
- **Repositories inside** either directory, and submodules.
- **Dotfiles**, from removal, if the source has none at all, as it was then copied without them.

What protects the local repository:

- Untracked files are never removed, and uncommitted changes are never written over.
- A source without files is refused. An update that removes over half of the tracked files asks again, and with `--yes` needs `--remove-many`.
- If the source has lost every executable bit, or has it on every file, the local modes are kept.
- The changes are written all together or not at all. The commit has those files only, so anything else that was staged stays staged.
- Where git checks links out as files (`core.symlinks=false`, git for Windows' default), a link that would change is left (`!`), as git would write it as a file. Where git ignores case (`core.ignorecase=true`), so are two files whose names differ only in letter case. The other files are committed.
- Nothing is fetched or pushed, and the source is never written to. The preview says if the branch was behind its upstream at the last fetch: pull first then, as the push would be refused. Pull before the source is copied, too, or the update takes out what was pulled since, as the source doesn't have it.

Exit codes: 5 if files marked `!` were left, 1 for a usage problem.

## Code audits

The patterns these commands use are defined in [`rules.xml`](#rules).

| Command | What it does |
|---------|--------------|
| `glia waste-scan` | Find LLM-generated waste, such as TODOs and skeletal logic |
| `glia verify-structure` | Check code against the SDD structural restrictions |
| `glia restrictions` | Audit the code against the construction rules |
| `glia audit-repetition` | Find identical three-line blocks across files |
| `glia audit-commits` | Find overconfident commit messages in the last 50 commits (`log_limit`) |
| `glia score` | Combine the SDD metrics into a structural health index. Every occurrence counts, under each rule list that has the rule. Repositories in `workspace/` are skipped, and health is `1 - violations × penalty_per_violation ÷ violation_threshold × multiplier`. Below 0.5 it prints `PRUNE_TRIGGERED`, but doesn't act on it |
| `glia qtl [--filename FILE]` | Generate a task list of QTL violations from `data/qtl.xml`. Prints it, or saves it to `FILE` |
| `glia gate-check` | Check the reasoning gates. Exits 6 if any fail |
| `glia discover sdd\|facts` | Print the path of `tests/sdd` or `tests/sdd/facts` |

## Knowledge base

Locations come from `config.yaml`.

| Command | What it does |
|---------|--------------|
| `glia init` | Create the knowledge base and repository cache directories |
| `glia harvest URL [URL ...]` | Clone each repository and extract its text into the knowledge base |
| `glia annotate` | Generate semantic tags for each knowledge base entry |
| `glia report` | Show analytics for each entry and write `repository_data.csv` |
| `glia audit ["query"]` | Search the audit ledger |
| `glia prune [--dry-run]` | Score each entry that isn't a dependency, and archive it to `repo_archive/` once it is `pruning.age_threshold_days` old in `config.yaml`: 10 years (3653 days) in this repository, and a year where that isn't set. Its age is the date of its most recently changed file, leaving out `.git` and links, or the directory's own date if it has no file. An invalid limit, or a `config.yaml` that can't be read, prunes nothing. A dependency is a name that another entry's manifest has exactly. An entry with `critical` or `protected` in its name is never archived. A name that the archive has already is left and reported, and the exit code is 5. Any other option or argument, such as a mistyped `--dryrun`, is refused and prunes nothing. `--dry-run` reports the decisions and changes nothing |
| `glia genome QUERY` | Write the mock payload from [`rules.xml`](#rules) to `cache/genome_QUERY.json`. It doesn't call a real API |

## System

| Command | What it does |
|---------|--------------|
| `glia status` | Open the [interactive dashboard](#dashboard). With any extra argument, print a short status table instead |
| `glia --version` | Print the version and exit. It needs no rules and writes nothing. Also `sorrel --version`. As the first argument only |
| `glia --help` | Show usage, every command, and the dashboard's keys and features (also `-h`, `help`) |
| `glia COMMAND --help` | Show a command's arguments, without running it (also `glia help COMMAND`) |
| `glia about` | Print the application name and version |
| `glia setup-path` | Append the build directory to `PATH` in `~/.bashrc`. **Each run adds another line** |
| `glia git-version` | Print the git version |
| `glia system-check` | Show disk and memory use (`df -h /` and `free -m`) |
| `glia capabilities` | List every available command with its description |
| `glia config [SETTING]` | Show the settings in effect, from `config.yaml` over the defaults, or one setting |

### Dashboard

`glia` or `glia status` opens the dashboard. It exits on `Q`, after asking in a terminal, or at the end of input.

In a terminal, the top row has a drop-down menu for each group (File, Work, Monitor, Reference, Session, Macro) and help for the highlighted item or the field being edited stays at the bottom. The panel between them fills the terminal. Its main part scrolls, and the summary beside it stays in place. In a narrow or short terminal the summary follows the main part.

| Input | What it does |
|-------|--------------|
| Click | Open a menu or an item in it, edit a field, press a button, or run a command in a list |
| `F10` `F9`, or `Left` `Right` | Open the menus at the group of the open panel. `Left` and `Right` move between them and `Up` and `Down` within one. `Enter` opens the item, and so does its key from any menu. `Esc` closes |
| `Tab` `Shift-Tab` | Highlight a field, button or command on the page. `Enter` uses it |
| Wheel, `Up` `Down`, `PgUp` `PgDn` | Scroll the page |
| `Ctrl+O` | Open the [file browser](#file-browser) for the field or prompt, or File > Browse from a page |
| `Esc` | Cancel a prompt or an edit, or clear what is typed. The menus also work during a prompt, and cancel it. During an edit they keep the edit |

The keys below also work: type one and press `Enter`. To select text with the mouse, most terminals need `Shift` held down. When input or output isn't a terminal, glia prints each page whole and reads typed lines, without the mouse or the highlight.

| Key | What it does |
|-----|--------------|
| `0` | Open the [Shared Planning Panel](#shared-planning-panel) (`~/.glia/workflow/workflow.md`, real-time concurrent human + agent editor) |
| `1`-`9` | Dashboard, Workspace, Notifications, Audit Trail, Explorer, Commands, Changelog, History, Diff |
| `S` `A` `!` `*` | Settings, Analytics, Alerts, Benchmarks |
| `P` or `:` | Search for a command and run it |
| Any command name | Run that command, after confirming. Commands take no arguments here |
| `u` `r` | Undo or redo navigation |
| `y` `p` | Remember the current view, and return to it |
| `T` | Change to the next [theme](#themes) |
| `I` | Choose the [language](#languages), in a terminal |
| `<` `>` `[` `]` `R` `f` | On the Diff page: [view or compare Host and Container files](#viewing-and-comparing-files) |
| `B` `E` | Bookmark the view (`bmk:<id>` / `unbmk:<id>` in Palette), or export the session to a file |
| `x` `g` `G` `+` `-` `D` | Acknowledge alert on Alerts (`x`), jump to top/bottom (`g`/`G`), resize the pane (`+`/`-`), toggle dense mode (`D`), which drops the panels' shadows for a row more in each |
| `C` | Open the [container workspace](#container-workspace) |
| `$` | Sips: the completed sips, from `sorrel sips`. Then `r` reloads, `f` or `file:PATH` picks a ledger, `j` `k` or `sip:N` select, `v` shows all of one, `q` goes back |
| `@` | VisionLint: then `l` or `log:PATH` picks and lints a log, `r` lints again, `d` or `src:PATH` picks the source, `x` tries fixes after asking, `q` goes back |
| `U` | On the Workspace: [Update Local](#update-local). `update-local` starts it from any page |
| `V` | Vim mode: `j`/`k` scroll, `g`/`G` top/bottom, `1`-`5` switch views, `:` opens the palette, `i` or `q` leaves |
| `L` | Lock the session with an in-memory PIN prompted on first lock (never saved to disk) |
| `N` `H` `m` `M` | Notifications, cheat sheet, record macro (`m`), replay recorded macro (`M`). In a terminal these are the [Macro menu](#macro-menu)'s Record and Play |

The health figure is the real `glia score` result, measured when the dashboard opens and after a command runs from it, or `n/a` without the `score` command.

#### File menu: configurations

A configuration is the Container panel's four fields (container ID, repository URL, commit hash and path), four settings (color theme, time format, time zone and Dense Mode) and the selection of plugins. The language, the PIN and `config.yaml` aren't part of it.

| Item | Key in the menus | What it does |
|------|------------------|--------------|
| Browse... | `B` | Browse any file. A Glia configuration or macro loads, and any other file opens in Diff |
| Load... | `O` | Pick a configuration in the file browser, which starts at the saved ones and lists this directory's `glia_container.yaml` among its places. Asks before unsaved fields are replaced, and before a plugin is turned on. A file with an invalid value changes nothing |
| Save | `W` | Write to the configuration that was last loaded or saved. The first time, ask for a name |
| Save As... | `F` | Ask for a name. Asks before replacing another configuration |
| Plugins... | `U` | Select which [plugins](#plugins) are on |
| Clear... | `X` | After confirming, empty the fields, restore the default settings and turn every plugin on. The question names what that turns on. Saved files stay |

A name is saved as `NAME.yaml` in the folder that the browser shows, which is `~/.glia/configurations` at first. A typed path, such as `../team.yaml`, starts at that folder too. Another kind of file is never replaced. The files are readable only by you, as a repository URL can hold a token.

`glia_container.yaml` works as before: it loads the fields when glia starts in its directory, and `W` on the Container page saves them there. So after Clear, those fields come back at the next start in that directory.

#### Plugins

File > Plugins, or Plugins on the Settings page, lists each file in `~/.glia/plugins` with the commands it runs.

- `x`, `Space`, `Enter` or a click turns the highlighted plugin on or off. `a` turns all on or off. `y` applies.
- Turning one on always asks, and shows the commands in full. Turning one off doesn't ask.
- The commands of a plugin that is off aren't listed and don't run, in the dashboard or on the command line.
- The selection is kept in `~/.glia/plugins.disabled`, and in saved configurations. A repository can't change it.
- A plugin file's root element can be `<plugin>` or `<glia_rules>`. A plugin can't replace one of glia's own commands.

#### TissDB plugin

The Plugins list has **tissdb** under Built in, with whether it is on. It is on and off for the whole of glia, not for a configuration, and Clear doesn't turn it on.

Turning it on, with `y`, for the first time installs it. A dialog lists the steps, then asks:

| Question | Answers |
|----------|---------|
| TissDB: Source | Local: a quanta_tissu checkout (with `tissdb/` and `quanta_tissu/`), suggested if one is beside the repository or in your home directory. Repository: `git clone --depth 1 https://github.com/drtamarojgreen/quanta_tissu.git` into `~/.glia/tissdb/src` |
| TissDB: Port | 9876 unless you type another, from 1024 to 65535. One that something listens on is asked again |

The steps, each named on the help line and in Notifications as it starts:

1. Get the TissDB source (clone it, for the repository)
2. Build the TissDB server: `make -C SOURCE/tissdb BUILD_DIR=~/.glia/tissdb/build`, output in `~/.glia/tissdb/build.log`
3. Start the server in the background on 127.0.0.1 and the port, with its files in `~/.glia/tissdb/data`
4. Read the data directory's files into records of the database `glia`. Each kind of file has tables of its own, and each record a `position` that keeps the order:

   | Table | A record for each | Columns |
   |-------|-------------------|---------|
   | `glia_files` | file | `path`, `format`, `schema_location` |
   | `qtl_lists` | task list of `qtl.xml` | `path`, `version`, `description`, `created_at` |
   | `qtl_tasks` | task | `task_id`, `queue_index`, `status`, `created_at`, `title`, `error_description`, `category`, `priority` |
   | `qtl_symptoms` | symptom of a task | `task_id`, `symptom_id`, `text` |
   | `qtl_remediation_tasks` | remediation task of a task | `task_id`, `remediation_id`, `text` |
   | `bypasses` | bypass of `bypass.xml` | `rule`, `file`, `contains`, `card`, `reason` |
   | `rules_globals` | `extensions` and `ignored_dirs` of `rules.xml` | `name`, `value` |
   | `rules_ui_strings` | interface text | `key`, `value` |
   | `rules_commands` | command | `name`, `description`, `type`, `target` |
   | `rules_params` | param of a command | `command`, `key`, `value` |
   | `rules_list_items` | item of a command's list | `command`, `list`, `item` |
   | `catalog_entries` | translation in `locales/*.inc` | `path`, `language`, `source`, `text` |
   | `yaml_settings` | `key: value` line of a YAML file | `path`, `key`, `value`, `quoting` |
   | `xml_nodes` | element of any other XML, such as the `.xsd` files | `path`, `node_id`, `parent_id`, `name`, `attributes`, `text` |
   | `text_lines` | line of any other text, such as the sample logs | `path`, `line_number`, `text` |
   | `binary_files` | file that isn't text | `path`, `bytes`, `content_base64` |

   glia's own files go into the same database, with a key in place of the path in `data`: `~home/` and the path in `~/.glia`, or `~repo/` and the path in the repository. They are the Taskbox's tasks, plans and repository task lists, the main workflow and templates, the command history, configurations, macros, the plugin selection, the language, and the repository's `state.json` and `audit.ledger`. `rules.xml`, `plugins/`, `tissdb/`, `bin/`, `locales/`, `archive/` and `collab/` (the plans' coordination files between sessions) stay on the disk. Their tables:

   | Table | A record for each | Columns |
   |-------|-------------------|---------|
   | `taskbox_entries` | Taskbox task, and its time unit | `path`, `kind` (`task` or `unit`), `task_id`, `is_done`, `start_minute`, `end_minute`, `source`, `text` |
   | `command_runs` | command in the history | `path`, `command`, `exit_code`, `duration_ms`, `ran_at` |
   | `app_state` | key of `state.json` | `path`, `key`, `value` |
   | `workflow_entries` | stage or task of `workflow.conf` or a template | `path`, `kind` (`stage` or `task`), `name`, `value` |

   and `yaml_settings` for configurations, and `text_lines` for the plans, macros and the rest. Each write adds 1 to the file's `revision` in `glia_files`, which is how the Taskbox sees a change made by another session.

   A file that doesn't fit its kind's tables, such as a `qtl.xml` with an element the tables have no column for, is kept as `xml_nodes` or `text_lines` instead, so nothing in it is lost
5. Write a first SQL backup, `~/.glia/tissdb/backups/glia-TIME.sql`
6. Turn the plugin on, in `~/.glia/tissdb/tissdb.conf`

If a step fails the plugin stays off, the server is stopped and what went wrong is shown. While the plugin is on, glia and sorrel read and write glia's own files in the database, and after each change glia writes `~/.glia/tissdb/backups/live.sql`, the newest backup, which is what a server that glia has to start gets back. While the plugin is on, `glia qtl` reads its tasks from `qtl_tasks`, `qtl_symptoms` and `qtl_remediation_tasks`, and `score`, `restrictions`, `verify-structure` and `waste-scan` their bypasses from `bypasses`. The files in `data` are left, and aren't read. A file that the database doesn't hold isn't there. A server that isn't running is started when glia next reads them. This version of TissDB keeps no records when its server restarts, so a server that glia starts gets the newest backup, and glia says so.

Turning it off:

1. Make sure the server is running
2. Write a SQL backup to `~/.glia/tissdb/backups`
3. Make each file that the database holds again from its records, into `data`, and glia's own files into `~/.glia` and the repository. What the records don't hold, such as comments, spacing and the order of attributes, isn't kept. Files it hasn't got are left
4. Stop the server
5. Turn the plugin off

Turning it on again asks **Restore Backup**, which starts the installed server and restores one of the five newest backups, or **New Installation**, which installs it again and copies `data` as it is. The backups are kept.

`sh install.sh --with-tissdb` and `install.ps1 -WithTissdb` install TissDB before glia and turn the plugin on. The steps are those of the installer, with three more: locate the TissDB source, build TissDB into `~/.glia/tissdb/build`, and, after glia is installed, `glia tissdb on --source=local --path=SOURCE --port=PORT --yes` in the checkout being installed. When the plugin is on already they run `glia tissdb restart`, so the data directory isn't imported over records changed in TissDB. When the plugin was installed and is off, they leave it off. A port in use, or a TissDB that doesn't build, stops them before glia is built. A plugin that can't be turned on leaves glia installed, and they exit with 3. `--uninstall` turns the plugin off first, so that the data directory has the records.

`tissdb.patch`, beside the quanta_glia and quanta_tissu checkouts, fixes the TissDB bugs described in [tissdb_bugs_encountered.md](tissdb_bugs_encountered.md): records lost when the server restarts, quoted texts read as times, and a 500 for deleting a database that isn't there. Apply it with `patch -p1 < tissdb.patch` at the top of the quanta_tissu checkout.

A backup is a script of TissQL statements, a `CREATE TABLE` for each table and `INSERT`s of up to 200 of its records, each ending with `;`. `glia tissdb on --restore` runs them one at a time, as `POST /glia/_query`, with the quoted texts of each `INSERT` as parameters: TissDB reads a quoted text that looks like a time, such as `'2026-05-27'` or `'50'`, as a time, and a parameter as it is.

#### File browser

The file browser opens from the File and Macro menus, from a Browse button, and with `Ctrl+O`. Fields and prompts that take a file have it: both sides of Diff, the Container page's path, the plan file and the export file. For a Container side of Diff and for the Container path it lists the files in the container, through `docker exec`.

| Input | What it does |
|-------|--------------|
| Typing | Narrow the list when opening. Type the name when saving. A path opens that folder or file |
| `Up` `Down`, `PgUp` `PgDn`, `Home` `End`, wheel | Move through the list |
| `Enter`, or a click on what is highlighted | Open the folder or take the file |
| `Right` | Open the highlighted folder |
| `Left`, or `Backspace` with nothing typed | Go up a folder |
| `Tab` | Move to the places, such as the start folder, Home and the roots |
| `Ctrl+T` | Show all files, hidden ones and other types too |
| `Esc` | Close without changing anything |

A relative path starts at the folder shown. Names with control or direction-changing characters are shown safely and can't be taken. A folder lists at most 10000 entries.

#### Macro menu

| Item | Key in the menus | What it does |
|------|------------------|--------------|
| Load... | `G` | Pick a macro in the [file browser](#file-browser) |
| Record, Stop Recording | `m` | Record from the open panel. The menu bar shows `REC` and the number of steps |
| Play | `M` | Return to where recording started and repeat the steps. `Esc` or `F10` stops |
| Save... | `K` | Save as `NAME.macro`, in `~/.glia/macros` or the folder picked in the browser |

`m` and `M` also work when typed on the dashboard's panels, unless `config.yaml` maps them to something else. A macro holds what was chosen and entered, so it plays the same in another terminal size or language. It covers the panels, Container fields and buttons, live plan editing, the Palette, Vim mode and prompts.

- A file picked in the browser is recorded as its path. The browsing isn't recorded.
- Confirmations, dialogs and PINs are never recorded or played. Playback waits for you at each.
- A loaded macro lists all its steps before it first plays. It asks again before a Container button, a change of plan file, an edit of a plan, an export, or a file opened in Diff.
- Playback stops if the page isn't the one that was recorded.
- What is typed into fields and plans is saved in the macro as plain text. Check it before sharing one.

#### Languages

The dashboard in a terminal is in English, Spanish (`es`), French (`fr`), German (`de`), Simplified Chinese (`zh`) or Japanese (`ja`). It uses the first of these that names one of them:

1. the `GLIA_LANG` environment variable, such as `GLIA_LANG=de`;
2. the language chosen with `I`, in Settings or with `lang:CODE`, which is saved in `~/.glia/language` for every directory;
3. the language of the operating system;
4. English.

Piped sessions, `glia --help` and the output of commands are always in English.

To add a language without compiling, copy `data/locales/en.inc` to `~/.glia/locales/CODE.inc`, replace the second text of each line, and add `{"@name", "The language's name"},` for the menu. Keep positions such as `{0}` (they can move). Entries that are left out show English. A file with the code of an existing language replaces just the entries it has. To build a language in, save it in `data/locales` and list it in `src/util/i18n.cpp`.

On Windows 10 1903 and later glia takes paths and arguments as UTF-8, so file and user names in any language work.

**Terminal support (Windows, Linux, macOS):** On Linux, macOS, and Windows Virtual Terminal consoles (Windows Terminal, PowerShell 5.1/7+, modern conhost), the TUI runs interactively with full-screen redraw, mouse clicks/wheel, pop-ups, and in-place editing. When stdin/stdout is piped or redirected (scripts, CI), it automatically uses plain line-based output and commands.

### Shared Planning Panel

Press `0` in the dashboard to open the lock-free, real-time concurrent planning editor. By default it opens `~/.glia/workflow/workflow.md` (`$GLIA_HOME/workflow/workflow.md`, outside your git repository), and stores per-actor presence (`presence.<actor>.dat`) and activity logs (`ops.log`) under `~/.glia/collab/<hash>/` without creating any lockfiles.

| Key / Command | What it does |
|---------------|--------------|
| `i` or click a line | Enter live multi-line edit mode (arrows, `Enter`, `Backspace`/`Delete`, `Home`/`End`, `PgUp`/`PgDn`, `Ctrl+S` save, `Ctrl+Z`/`Ctrl+Y` undo/redo, `Esc` exit) |
| `w` | Merge and save immediately (atomic swap) |
| `r` | Pull and 3-way merge external agent edits immediately |
| `a` | Toggle real-time live sync and auto-flush (`ON` by default; polls every 80ms) |
| `f` or `file:PATH` | Open or switch to another shared plan file (blank resets to `~/.glia/workflow/workflow.md`) |
| `u` `y` | Buffer undo / redo |
| `set:N:TEXT` `ins:N:TEXT` `add:TEXT` `del:N` | Line-level edit commands for scripts and plain mode |
| `c:human` `c:agent` `c:both` | Resolve an overlapping concurrent edit (`H!` blue human lines vs `A!` orange agent lines — no `<<<<<<<` markers are ever written to the file) |
| `q` | Return to the dashboard |

Agents can collaborate concurrently from another terminal via `glia plan` (or by editing the shared file directly):

| Command | What it does |
|---------|--------------|
| `glia plan status [FILE]` | Print file path, revision, line count, conflicts, and live human/agent presence |
| `glia plan read [FILE]` | Print `REV=N` and 1-based numbered lines |
| `glia plan append [FILE] --text=LINE [--actor=NAME] [--note=MSG]` | Append a line atomically and update agent presence |
| `glia plan edit [FILE] --line=N --text=LINE [--actor=NAME]` | Replace line `N` atomically |
| `glia plan insert [FILE] --line=N --text=LINE [--actor=NAME]` | Insert a line before `N` atomically |
| `glia plan remove [FILE] --line=N [--actor=NAME]` | Remove line `N` atomically |
| `glia plan patch [FILE] --base=BASE --to=REVISED [--actor=NAME]` | Apply a 3-way LCS merge against live human edits (keeps overlapping edits cleanly color-coded without `<<<<<<<` markers) |
| `glia plan cursor [FILE] --line=N [--actor=NAME] [--note=MSG]` | Update live agent cursor line and status note visible in the TUI gutter (`>`) |

#### Themes

`T` changes to the next theme. Settings (`S`) shows a sample of each: click one, or type `theme:NAME`. The choice is remembered in the directory's `state.json`.

| Theme | Colors |
|-------|--------|
| `default` | Soft blue on slate |
| `high-contrast` | White and yellow on black |
| `colorblind-safe` | The Okabe-Ito palette on gray |
| `light` | Blue on white |
| `monochrome` | No colors, only bold, underline and reverse |
| `ocean` | Aqua on deep teal gray |
| `sunset` | Gold and violet on charcoal |

No theme uses green against red. Except in `monochrome`, success, warning and error are chosen to stay distinct with red-green color blindness. The themes use the 256-color palette, so pick `monochrome` in a terminal without it.

### Container workspace

Press `C` in the dashboard to edit a repository inside a running Docker container. glia runs on the host and needs the `docker` command there, and `git`, `tar` and `ssh` for [Push Changes](#push-changes). The container needs `sh`, `git`, `tar` and `find`. The fields and buttons are on the left, and the progress is on the right.

| Key | What it does |
|-----|--------------|
| `1` `2` `3` | Enter the container ID, repository URL and commit hash |
| `S` | Setup: in the container's home directory, clone the repository, check out the commit, create `REPO_start.tar`, and copy it to the host |
| `A` | Archive: create `REPO_end.tar` from the repository as it is now, and copy it to the host |
| `C` | Clean: after confirming, remove the repository, both archives and the patch from the container. This covers the repository in the URL field and any others set up in that container this session. Copies on the host stay |
| `M` | Make Patch: in the container, write everything that changed since the commit to `REPO.patch` in the home directory. This includes new files, deleted files and commits made there, but not ignored files. What is staged in the repository stays as it is |
| `K` | Copy Patch: copy `REPO.patch` to the host, as Make Patch last wrote it. Make it again after more edits. `git apply REPO.patch` applies it to a checkout of the commit |
| `U` | Push Changes: commit the changes in `REPO_end.tar` on `main` and push them to origin, after [choosing the files](#push-changes) |
| `W` | Save config: write the fields to `glia_container.yaml` |
| `R1` to `R4` | Revert: put back a field's value from `glia_container.yaml`. The `[Revert]` button appears when the value differs |
| `4` `P` | Enter a path in the container, and copy it to the host. A relative path starts at the home directory. For a directory, every file in it and its subdirectories is listed and copied one by one, keeping the layout. Empty subdirectories are skipped |
| `Q` | Go back to the dashboard |

Files are copied to the directory glia was started in. glia asks before overwriting anything there. An action stops at the first step that fails and shows its output. Both panels follow the width of the terminal. In a UTF-8 locale (`LC_ALL`, `LC_CTYPE` or `LANG`) the panels have a background and a shaded edge. Otherwise they have plain borders. Without a terminal, `+` and `-` in the dashboard set it.

In a terminal, text is typed into the field itself:

- Click a field to edit it. If it still has its value from the configuration, the click clears it.
- Typing on a field highlighted with `Tab` replaces its value. `Enter` edits it instead.
- `Left`, `Right`, `Home`, `End`, `Delete` and `Ctrl-U` (erase all) work while editing.
- `Enter` accepts the text and moves on. `Tab`, or a click somewhere else, also accepts it. `Esc` puts the old value back.

#### Saved configuration

If `glia_container.yaml` is in the directory glia is started in, it is loaded on start. It has the settings `container_id`, `repository_url`, `commit_hash` and `copy_path`. Only its owner can read it, but a password or token in the URL is saved as plain text, so don't commit a file that has one.

#### Viewing and comparing files

The Diff page (`9`) shows or compares text files from either the **Host** or the **Container** set on the container page (including Host-to-Container side by side).

| Key | What it does |
|-----|--------------|
| `<` `>` | Enter the file for the left and the right side. Prefix with `host:` or `container:` to switch sources inline |
| `[` `]` | Toggle the left (`[`) or right (`]`) side between **Host** and **Container** |
| `R` | Read the files again |
| `f` | Switch between whole files and only the changes, with 3 lines around each |

With one path, that file is shown on its own. With two, they are compared side by side: `-` marks a line that only the left file has or that was changed, and `+` the same for the right one. Files can be up to 1 MB. A directory or a binary file isn't shown.

#### Push Changes

Pushing is done on the host, with its SSH keys and git identity. The container doesn't need either.

1. Press `A` to archive the repository as it is now. Without a `REPO_end.tar` on the host, `U` does this itself. With one, it is used as it is, so archive again after more edits.
2. Press `U`. glia extracts the archive into a temporary directory, changes the repository URL to its SSH form, and fetches origin. It then lists the files that differ from the commit in the commit hash field, leaving out what `main` already has.
3. In the dialog, files marked `[x]` are included. `x`, `Space`, `Enter` or a click turns one on or off, `a` turns all of them on or off, and `m` edits the commit message.
4. `y` commits and pushes. `n` or `Esc` goes back, and nothing is committed or pushed.

The files become one commit on top of `main` as it is on origin. If `main` has newer commits, the dialog says so. If the changes conflict with them, nothing is pushed. glia never force-pushes. ssh can't ask for a passphrase or about an unknown host here, so use an SSH agent and connect to the host once from a shell first.

A container's repository isn't trusted on the host: its hooks, git settings and branches aren't used.

## Other binaries

Build these with `make`.

| Binary | Usage |
|--------|-------|
| `sorrel` | Same usage as `glia`, with a smaller set of commands: `about`, `init`, `capabilities`, `harvest`, `prune`, `report`, `status`, `annotate`, `audit`, `config`, `workflow`, `taskbox`, `review`, `clean`, `plan`, `update-local`, `sip`, `sips`. `sorrel sip` runs the [timed sip procedure](../tests/sdd/SPECIFICATION.md#6-the-timed-sip-procedure): `start`, `test`, `done` and `stop`, with time and failure limits. `sorrel sips [FILE\|DIRECTORY] [--porcelain]` lists the completed sips of `sorrel_checkouts.md`, by default this repository's, and writes nothing |
| `visionlint` | `./visionlint <log-file\|-> <source-dir>` tries alternatives in copies of the source, running `make` in each. `./visionlint --report <log-file\|->` only prints what the log holds. Use `-` to read the log from stdin. `config.yaml`, `resolutions.yaml`, `alternative_types.yaml` and `extraction_patterns.yaml` are read from the current directory where they exist. Without them it renames the name that a finding quotes, and inserts a debug line before it |
| `VisionLintTest` | Run the VisionLint tests |
| `sorrel_test` | Run the SDD cards and check their measurements against `tests/sdd/facts`. Exits 1 if a fact doesn't hold or nothing measures it, and lists them. Run it from the root of the repository. The cards run on a temporary copy, so the checkout and `~/.glia` aren't written to. `sorrel_test CARD` checks one card: `enhancements`, `glia_audit`, `qtl` or `workflow_commands`, or one part of a card, such as `dynamic_command` or `config_serialization`, which checks only the facts that the part measures. A `<bypass card="NAME">` in `data/bypass.xml` skips a card or a part. `tests/sdd/run_sdd_suite.sh` builds it first |
| `test_workflow`, `test_core_modules`, `test_qtl`, `test_rules`, `test_tui_core`, `test_tui_utils`, `test_remove_binaries` | Run the matching unit tests |

## Scripts

### Setup

| Command | What it does |
|---------|--------------|
| `curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.sh \| sh` | Install `glia`, `sorrel`, `visionlint` and `rules.xml` from any directory on Linux/macOS/WSL (clones automatically if run outside a checkout) |
| `irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 \| iex` | Same for Windows PowerShell |
| `sh install.sh` (or `sh scripts/install.sh`) | Build `glia`, `sorrel` and `visionlint`, install `rules.xml`, install the three to `~/.local/bin` and configure `PATH` (supports `--bin-dir`, `--prefix`, `--source`, `--repo`, `--ref`, `--with-tests`, `--no-path`, `--uninstall`, and `--with-tissdb`, `--tissdb-source`, `--tissdb-port` and `--tissdb-repository` for the [TissDB plugin](#tissdb-plugin)) |
| `powershell -ExecutionPolicy Bypass -File install.ps1` | Same for Windows. `scripts\install.bat` and `scripts/install.ps1` launch it |
| `bash scripts/bootstrap.sh --repo URL [--commit SHA] [--template NAME] [--repo URL ...]` | Run `glia workflow --repo` for each repository. See below |

For `bootstrap.sh`, `--commit` and `--template` apply to the `--repo` before them:

```bash
bash scripts/bootstrap.sh \
    --repo https://github.com/org/one.git --commit 1a2b3c --template feature \
    --repo https://github.com/org/two.git
```

- **No default repositories:** with none given, it exits 2.
- **Failures:** a repository that fails doesn't stop the others. The script exits 1 at the end if any failed.
- **Log:** output goes to `bootstrap_setup.log`.
- **Finding glia:** it uses `$GLIA_BIN`, `./glia`, `./build/glia` or `PATH`, in that order, and runs `make glia` if none of them support these flags.

### Docker

`docker build` clones only the repositories you name, as space-separated URLs:

```bash
docker build --build-arg REPOS="https://github.com/org/one.git https://github.com/org/two.git" -t quanta_glia .
docker run quanta_glia python3 scripts/quanta_glia.py workspace/one
```

### Research validators

`evaluators.py` supports these evaluation point types beyond the basic text checks. Each fails and says why if it can't run, rather than passing.

| Type | Params | Needs |
|------|--------|-------|
| `embedding` | `target`, `threshold` (default 0.8) | The `sentence-transformers` package, which downloads its model on first use |
| `json_schema` | `schema` | The `jsonschema` package |
| `code_test` | `stdout`, `exit_code`, `timeout_seconds` (at most 60) | Docker |

`code_test` runs the answer's first ```` ```python ```` block, which is untrusted model output, in a container with no network, no capabilities, a read-only filesystem, and memory, CPU and process limits. It never runs on the host: without Docker the point fails. Set the image with `GLIA_CODE_TEST_IMAGE` (default `python:3.12-slim`). Evaluation points can't change the image or flags.

### Tests

| Command | What it does |
|---------|--------------|
| `bash scripts/test_all.sh [--repo URL ...]` | Run all suites. Arguments go to `bootstrap.sh`. With none, it uses the existing workspace, and skips the workspace steps if that's empty |
| `bash scripts/test_integration.sh` | Run a self-contained integration test of `quanta_glia.py` |
| `bash scripts/test_workspace.sh` | Run the tests of every git repository in `workspace/`, using `test.sh`, pytest or `make test` |
| `bash tests/bdd/test_workflow_commands.sh` | Build `glia` with CMake and run its BDD scenarios. Requires pytest. Set `GLIA_BIN` to skip the build, `SORREL_BIN` to include the `sorrel` scenarios, and `SDD_BIN` to include those of `sorrel_test`. They need no Docker or network |
| `python3 -m unittest discover tests/e2e/` | Run the Python end-to-end tests. The C++ unit tests are in `tests/unit/`, and each is a make target |
| `make sorrel_cards && ./build/sorrel_cards/card_runner validation.fact` | Build and run the SORREL card runner ([specification](../tests/sdd/SPECIFICATION.md)) |
| `bash tests/sdd/run_sdd_suite.sh` | Build `sorrel_test` with CMake, run every SDD card, and fail if a measurement doesn't match `tests/sdd/facts` |

### Python tools

| Command | What it does |
|---------|--------------|
| `python3 scripts/quanta_glia.py [--config FILE] URL [URL ...]` | Clone repositories and copy the files matching `target_topics` into the knowledge base at their relative paths, with a `repository_analysis.json`. Also accepts local paths. A repository with no matching files stores nothing |
| `python3 scripts/harvester.py URL [URL ...]` | Run the knowledge harvester |
| `python3 scripts/reporting.py URL [URL ...]` | Generate a repository report |
| `python3 scripts/document_update_reporter.py` | Generate a report of document updates |
| `python3 scripts/quanta_ethos.py "action"` | Validate an action against the ethics rules |
| `python3 scripts/agentic.py --mode polling\|doc-create\|doc-repurpose` | Run the agentic tool. Run with `--help` for its other options |
| `python3 scripts/pruner.py [--dry-run] [--config FILE] [--strategy conservative\|aggressive] [--verbose]` | Prune the knowledge base, by the `pruning` section of the configuration ([schema](phase_ii_implementation.md#4-configuration-configyaml)). Without its weights and thresholds every repository is kept. It takes the same `age_threshold_days`, and the same age from the dates of the files. A repository that another one's manifest names, or with `critical` or `protected` in its name, is never archived or removed, and an archived one is never overwritten. `--dry-run` shows what would happen without changing anything. Exits 1 if an action fails |

## Make targets

| Target | What it builds or does |
|--------|------------------------|
| `make` or `make all` | Build everything below |
| `make install-rules` | Copy `data/rules.xml` to [`~/.glia/rules.xml`](#rules). Building `glia` does this too |
| `make glia`, `make sorrel`, `make visionlint` | Build one binary. `glia` builds the other two as well, as its panels run them |
| `make test_workflow`, `make test_core_modules`, `make test_qtl`, `make test_rules`, `make test_tui_core`, `make test_tui_utils`, `make sorrel_test` | Build one test binary |
| `make test` | Build `VisionLintTest` without running it |
| `make run` | Build and run `VisionLintTest` |
| `make clean` | Remove the build output |
